// Standalone legacy reference: a built .pldn through the production delegate, without
// the daemon, frame cache or C12. Write RGBA8 pixels or a paired-run result.
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>

#include "encoded.h"
#include "palladion/media/sink.h"
#include "palladion/render/delegate/delegate.h"
#include "pixels.h"
#include "rate.h"
#include "resources.h"

namespace dl = palladion::render::delegate;
namespace frame = palladion::render::frame;
namespace rate = palladion::render::source::rate;
namespace media = palladion::media;
namespace rhi = palladion::rhi;
namespace fs = std::filesystem;

namespace {

std::uint32_t number(std::string_view arg, const char* name, bool allow_zero = false) {
  std::uint32_t value = 0;
  const char* end = arg.data() + arg.size();
  const auto [next, ec] = std::from_chars(arg.data(), end, value);
  if (ec != std::errc{} || next != end || (!allow_zero && !value))
    throw std::invalid_argument(std::string("invalid ") + name + ": " + std::string(arg));
  return value;
}

// Stage beside the destination: only a complete, error-free run gets a name.
// link, not rename, refuses an existing destination even if it appeared mid-render.
class RawOutput {
 public:
  explicit RawOutput(const fs::path& path) : path_(path), stage_(path.string() + ".XXXXXX") {
    if (fs::exists(fs::symlink_status(path_))) throw std::runtime_error(path_.string() + " already exists");
    fd_ = ::mkstemp(stage_.data());
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "create staged raw output");
  }
  RawOutput(const RawOutput&) = delete;
  RawOutput& operator=(const RawOutput&) = delete;
  ~RawOutput() {
    if (fd_ >= 0) ::close(fd_);
    ::unlink(stage_.c_str());
  }

  void append(std::span<const std::uint8_t> bytes) {
    while (!bytes.empty()) {
      const auto n = ::write(fd_, bytes.data(), bytes.size());
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) throw std::system_error(n ? errno : EIO, std::generic_category(), "write raw frame");
      bytes = bytes.subspan(static_cast<std::size_t>(n));
    }
  }

  void publish() {
    if (::close(std::exchange(fd_, -1)) != 0) throw std::system_error(errno, std::generic_category(), "close raw output");
    fs::create_hard_link(stage_, path_);
  }

 private:
  fs::path path_;
  std::string stage_;
  int fd_;
};

rhi::ResolvedPreset preview(const rhi::Caps& caps, std::uint32_t width, std::uint32_t height, std::uint32_t steps) {
  const auto limit = dl::max_texture_dimension(caps);
  if (width > limit || height > limit) throw std::runtime_error("output exceeds device texture limit");
  auto preset = rhi::builtinPreset("preview", dl::registry());
  if (!preset || !preset->settings) throw std::runtime_error("no built-in preview preset");
  auto& settings = *preset->settings;
  if (settings.samples_3d != 4 || settings.view_transform != "AgX film" || settings.output_transform != "sRGB")
    throw std::runtime_error("preview no longer uses 4x AgX to sRGB");
  settings.output_width = width;
  settings.output_height = height;
  settings.shutter_steps = steps;
  std::string error;
  auto resolved = rhi::resolvePreset(*preset, dl::registry(), caps, &error);
  if (!resolved) throw std::runtime_error(error);
  return std::move(*resolved);
}

// As in the daemon: caps.validation alone misses shader-only Metal instrumentation,
// and Vulkan can't enumerate implicit layers. Only the controlled launcher excludes them.
std::string_view validation_level(const rhi::Caps& caps) {
  if (caps.backend == rhi::Backend::Metal) {
    for (const auto& [name, value] : caps.manifest)
      if (name == "validation_layers") return value;
    return "unknown";
  }
  if (caps.validation) return "on";
  const auto env = [](const char* key) -> std::string_view {
    const char* value = std::getenv(key);
    return value ? value : "";
  };
  if (!env("VK_INSTANCE_LAYERS").empty() || !env("VK_LOADER_LAYERS_ENABLE").empty() ||
      !env("VK_LOADER_LAYERS_ALLOW").empty() || env("VK_LOADER_LAYERS_DISABLE") != "~implicit~")
    return "unknown";
  return "off";
}

struct Stats {
  std::uint64_t gpu_ns = 0;   // drawing and copying
  std::uint64_t copy_ns = 0;  // copying alone; untimed copies are counted at the timed ones' mean
  std::size_t copies_timed = 0;
  std::uint32_t retries = 0;
  dl::RenderStats frames;
  rate::DriverMemory memory;  // during the measured stream
  std::string threads = "[]";
  std::vector<std::array<std::uint64_t, frame::kPassCount>> passes;  // per frame, when they are timed
  std::uint32_t passes_seen = 0;
};

// How a frame equal to the one before it is made. Every frame is delivered.
enum class Held { Drawn, Reused };

Stats stream(dl::RenderDelegate& delegate, const dl::PackageFrames& package,
             std::span<const std::int64_t> frames, rate::Capture& capture, bool profile, media::VideoFormat format,
             Held held, rate::Pixels* pixels = nullptr) {
  auto& device = delegate.device();
  const auto& settings = *delegate.preset().table.settings;
  media::RawSinkOptions options;
  if (format.width != settings.output_width || format.height != settings.output_height)
    throw std::logic_error("sink and preset sizes differ");
  options.format = format;
  options.layout = media::FrameLayout::Rgba8;
  options.buffers = 4;
  std::size_t delivered = 0;
  bool valid = true;
  options.deliver = [&](std::uint64_t position, std::span<const std::uint8_t> bytes) {
    if (!capture.deliver(position, bytes) || (pixels && !pixels->frame(bytes))) valid = false;  // RawSink's callback returns void.
    ++delivered;
  };
  std::string error;
  auto sink = media::createRawSink(device, options, &error);
  if (!sink) throw std::runtime_error("legacy RGBA8 sink: " + error);

  Stats stats;
  // The device keeps the timestamps of the last 256 submissions that wrote any. A drawn frame's
  // are read only when the delegate finishes it, after every copy of the still stretch before it.
  // So time only a stretch's first copies: the frames in flight behind it then keep theirs.
  constexpr std::size_t kTimedPerStretch = 32;
  struct Copy {
    std::size_t position;
    rhi::SubmitSerial serial;
  };
  std::deque<Copy> copies;
  std::size_t stretch = 0;  // copies since the last drawn frame, its own included
  // Only read copies drained by the sink, in batches of fewer than the device keeps.
  const auto read_copies = [&] {
    while (!copies.empty() && copies.front().position < delivered) {
      std::array<std::uint64_t, 2> ns{};
      if (!device.readTimestamps(copies.front().serial, ns) || ns[1] < ns[0])
        throw std::runtime_error("missing legacy RGBA8 copy timestamps");
      copies.pop_front();
      stats.copy_ns += ns[1] - ns[0];
      ++stats.copies_timed;
    }
  };
  std::size_t next = 0;
  const auto deliver = [&](const dl::FrameResult& f) {
    // A reused frame's output is the target of the frame it repeats: copy it
    // again, as any raw consumer of the delegate has to, but count no draw.
    const bool repeated = held == Held::Reused && f.source == dl::FrameSource::Reused && f.repeats < 0;
    if ((!f.rendered && !repeated) || next >= frames.size() || f.frame != frames[next] || !f.output || !f.output->target)
      throw std::runtime_error("unexpected legacy frame or target");
    const auto& s = f.output->stats;
    if (!repeated) stats.retries += s.renders - 1;
    if (profile && !repeated) {
      if (s.renders != 1) throw std::runtime_error("legacy profile excludes retries: frame rendered again");
      if (s.gpu_time != frame::GpuTime::Measured) throw std::runtime_error("missing legacy frame timestamps");
      stats.gpu_ns += s.gpu_ns;
      if (stats.passes.size() <= next) stats.passes.resize(next + 1);
      for (std::size_t p = 0; p < frame::kPassCount; ++p) {
        if (s.passes[p].missing) throw std::runtime_error("missing legacy pass timestamps");
        stats.passes[next][p] = s.passes[p].ns;
        if (s.passes[p].measured) stats.passes_seen |= 1u << p;
      }
    }
    stretch = repeated ? stretch + 1 : 1;
    const bool timed = profile && stretch <= kTimedPerStretch;
    auto* enc = device.beginCommands();
    if (!enc) throw std::runtime_error("legacy copy encoder unavailable");
    bool ok = false, bracket = true;
    try {
      if (timed) bracket = enc->writeTimestamp() == 0;
      ok = sink->record(*enc, *f.output->target);
      if (timed) bracket = enc->writeTimestamp() == 1 && bracket;
    } catch (...) {
      device.submit(enc);  // Only submit ends the encoder.
      throw;
    }
    const auto serial = device.submit(enc);
    if (!ok) throw std::runtime_error(sink->error());
    sink->submitted(serial);
    if (timed) {
      if (!bracket) throw std::runtime_error("legacy RGBA8 copy timestamps unavailable");
      copies.push_back({next, serial});
      if (copies.size() >= 100) read_copies();
    }
    ++next;
  };
  const auto memory = rate::driver_memory();
  const auto threads = rate::threads();
  capture.start();
  stats.frames = dl::render_frames(delegate, package, frames, deliver, /*entity=*/false, held == Held::Reused);
  if (!sink->finish()) throw std::runtime_error(sink->error());
  capture.stop();
  stats.threads = rate::threads_json(threads, rate::threads());
  const auto used = rate::driver_memory();
  stats.memory = {used.allocations - memory.allocations, used.frees - memory.frees, used.bytes - memory.bytes};
  capture.check();
  if (stats.frames.rendered + stats.frames.reused != frames.size() || stats.frames.cached)
    throw std::runtime_error("legacy frames neither drawn nor reused");
  if (!valid || next != frames.size() || delivered != frames.size())
    throw std::runtime_error("incomplete legacy RGBA8 stream");
  if (profile) {
    read_copies();
    if (!copies.empty() || !stats.copies_timed) throw std::runtime_error("unread legacy RGBA8 copy timestamps");
    const double mean = double(stats.copy_ns) / double(stats.copies_timed);
    stats.copy_ns += std::uint64_t(mean * double(frames.size() - stats.copies_timed));
    stats.gpu_ns += stats.copy_ns;
  }
  return stats;
}

// The same frames through today's encoder into a file, as the daemon's encode job makes one. A held frame goes to the
// encoder again.
struct File {
  rate::Encoded clock;
  dl::RenderStats frames;
  media::SinkStats sink;
  std::string threads = "[]";
};
File encode(dl::RenderDelegate& delegate, const dl::PackageFrames& package, std::span<const std::int64_t> frames,
            media::VideoFormat format, Held held, const fs::path& path) {
  auto& device = delegate.device();
  media::HardwareSinkOptions options;
  options.format = format;
  options.output = path.string();
  File file;
  std::string error;
  auto sink = rate::Encoded::span(file.clock.open, [&] { return media::createHardwareSink(device, options, &error); });
  if (!sink) throw std::runtime_error("legacy encoder: " + error);
  std::size_t next = 0;
  const auto deliver = [&](const dl::FrameResult& f) {
    const bool repeated = held == Held::Reused && f.source == dl::FrameSource::Reused && f.repeats < 0;
    if ((!f.rendered && !repeated) || next >= frames.size() || f.frame != frames[next] || !f.output || !f.output->target)
      throw std::runtime_error("unexpected legacy frame or target");
    auto* enc = device.beginCommands();
    if (!enc) throw std::runtime_error("legacy encoder's commands unavailable");
    bool ok = false;
    try {
      ok = sink->record(*enc, *f.output->target);
    } catch (...) {
      device.submit(enc);  // Only submit ends the encoder.
      throw;
    }
    const auto serial = device.submit(enc);
    if (!ok) throw std::runtime_error(sink->error());
    sink->submitted(serial);
    ++next;
  };
  const auto threads = rate::threads();
  file.clock.start();
  file.frames = dl::render_frames(delegate, package, frames, deliver, /*entity=*/false, held == Held::Reused);
  if (!sink->finish()) throw std::runtime_error(sink->error());
  file.clock.stop(sink->stats().afterFileNs);
  file.threads = rate::threads_json(threads, rate::threads());
  file.sink = sink->stats();
  rate::Encoded::span(file.clock.close, [&] { sink.reset(); });
  if (next != frames.size() || file.sink.frames != frames.size() || file.frames.cached)
    throw std::runtime_error("incomplete legacy file");
  return file;
}

}  // namespace

int main(int argc, char** argv) try {
  std::string mode = argc >= 9 ? argv[8] : "";
  // A row makes this a whole-video run: any frame rate, a start at frame
  // zero, and a small ring of host frames instead of all of them.
  const std::string row = argc >= 10 ? argv[9] : "";
  if (argc < 8 || argc > 11 || (argc == 11 && mode != "verify") ||
      (argc >= 9 && mode != "verify" && mode != "rate" && mode != "profile" && mode != "passes" && mode != "encode" && mode != "encode-verify") ||
      (argc >= 10 && row != "draw" && row != "reuse")) {
    std::cerr << "usage: " << argv[0]
              << " PACKAGE_PATH NEW_OUTPUT_PATH FIRST_FRAME COUNT WIDTH HEIGHT SHUTTER_STEPS [verify|rate|profile|passes|encode|encode-verify [draw|reuse [write:FD]]]\n";
    return 2;
  }
  std::optional<rate::Pixels> pixels;  // a whole video's, for the new core's program to compare
  if (argc == 11) pixels.emplace(argv[10]);
  const bool passes = mode == "passes";  // a profile with every pass timed, which itself costs GPU time
  if (passes) mode = "profile";
  const bool encoding = mode == "encode" || mode == "encode-verify";  // a finished file, OUTPUT's with .mp4
  if (encoding && row.empty()) throw std::runtime_error("a finished file is a whole video's: name its row");
  constexpr std::uint32_t warm = 6, ring = 16;
  const std::int64_t first = number(argv[3], "FIRST_FRAME", true);
  if (!mode.empty() && row.empty() && first < warm) throw std::runtime_error("need six preceding warm frames");
  const auto count = number(argv[4], "COUNT");
  const auto width = number(argv[5], "WIDTH"), height = number(argv[6], "HEIGHT");
  const auto steps = number(argv[7], "SHUTTER_STEPS");

  palladion::ir::Diagnostics diagnostics;
  auto package = dl::PackageFrames::open(fs::path(argv[1]), diagnostics);
  for (const auto& d : diagnostics.items()) std::cerr << d.to_json() << '\n';
  if (!package || diagnostics.has_errors()) throw std::runtime_error("cannot open built package");
  const auto* fps = package->container().package()->frame_rate();
  if (!fps || fps->den() <= 0 || fps->num() <= 0 || fps->num() > UINT32_MAX ||
      fps->den() > UINT32_MAX)
    throw std::runtime_error("package has no frame rate");
  if (row.empty() && (fps->num() % 30 != 0 || fps->num() / 30 != fps->den()))
    throw std::runtime_error("expected a 30 fps package");
  if (first + count > package->frame_count()) throw std::runtime_error("frame range outside package");
  std::vector<std::int64_t> frames(count);
  std::iota(frames.begin(), frames.end(), first);
  std::optional<RawOutput> output;
  if (mode.empty()) output.emplace(argv[2]);

#ifdef __APPLE__
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  std::atomic<bool> failed{false};
  rhi::DeviceOptions options;
  options.validation = mode.empty() || mode == "verify" || mode == "encode-verify";
  options.onError = [&](const char* message) {
    failed = true;
    std::fprintf(stderr, "legacy GPU error: %s\n", message);
  };
  auto device = rhi::createDevice(backend, options);
  if (!device) throw std::runtime_error(std::string("no ") + rhi::backendName(backend) + " device");
  const auto& caps = device->caps();
  const auto validation = validation_level(caps);
  const auto adapter = caps.adapter;
  std::cerr << "legacy backend=" << rhi::backendName(caps.backend) << " adapter=" << caps.adapter
            << " driver=" << caps.driverVersion << " validation=" << validation << '\n';
  if ((options.validation && !caps.validation) ||
      ((mode == "verify" || mode == "encode-verify") && caps.backend == rhi::Backend::Metal && validation != "api+shader"))
    throw std::runtime_error("full backend validation is required");
  if (!options.validation && (caps.validation || validation != "off"))
    throw std::runtime_error("timings require validation to be demonstrably off");
  if (device->errorCount() || failed) throw std::runtime_error("GPU error during device creation");

  std::optional<rate::Capture> capture;
  std::optional<File> file;
  Stats stats;
  std::uint32_t slots = 0, workers = 0;
  {
    frame::FrameOptions opts;
    opts.profile = mode == "profile";
    if (passes) opts.passes = frame::kAllPasses;
    if (opts.profile && !caps.timestamps) throw std::runtime_error("legacy GPU timestamps unsupported");
    dl::RenderDelegate delegate(*device, preview(caps, width, height, steps), opts);
    std::cerr << "package=" << package->container().package_hash.hex() << " preset=" << delegate.preset().key.hex()
              << " preview 4x AgX sRGB " << width << 'x' << height << " shutter_steps=" << steps
              << " first=" << first << " count=" << count << '\n';
    if (output) {
      std::int64_t next = first;
      const auto deliver = [&](const dl::FrameResult& frame) {
        const auto& pixels = frame.pixels();
        if (!frame.rendered || frame.frame != next || pixels.width != width || pixels.height != height ||
            pixels.rgba8.size() != std::size_t(width) * height * 4 || !pixels.entity.empty())
          throw std::runtime_error("unexpected legacy frame or readback layout");
        output->append(pixels.rgba8);
        ++next;
      };
      dl::render_frames(delegate, *package, frames, deliver, /*entity=*/false, /*reuse=*/false);
      if (next != first + count) throw std::runtime_error("incomplete legacy frame sequence");
    } else if (encoding) {
      const media::VideoFormat format{
          width, height, {static_cast<std::uint32_t>(fps->num()), static_cast<std::uint32_t>(fps->den())}};
      const auto movie = rate::movie_of(argv[2]), warming = rate::warm_of(argv[2]);
      for (const auto& path : {movie, warming})
        if (fs::exists(path)) throw std::runtime_error(path.string() + " already exists");
      encode(delegate, *package, std::span(frames).first(std::min<std::size_t>(warm, count)), format, Held::Drawn, warming);
      fs::remove(warming);
      file = encode(delegate, *package, frames, format, row == "reuse" ? Held::Reused : Held::Drawn, movie);
    } else {
      slots = delegate.slots();
      const auto& tuning = delegate.preset().table.tuning;
      workers = tuning ? tuning->worker_threads : 0;
      // Tier 0's pool includes the calling thread. Resolve its automatic
      // setting for the report only, without overriding the daemon defaults.
      if (!workers) workers = std::max(1u, std::thread::hardware_concurrency());
      // As in the loop: both captures are allocated before warm-up and live through the measured stream.
      // A whole video starts at zero: warm up on its own first frames.
      const auto warming = row.empty() ? warm : std::min<std::uint32_t>(warm, package->frame_count());
      const auto held = row == "reuse" ? Held::Reused : Held::Drawn;
      const media::VideoFormat format{
          width, height, {static_cast<std::uint32_t>(fps->num()), static_cast<std::uint32_t>(fps->den())}};
      capture.emplace(count, width, height, mode != "verify", ring);
      rate::Capture warmup(warming, width, height, false);
      std::vector<std::int64_t> preceding(warming);
      std::iota(preceding.begin(), preceding.end(), std::max<std::int64_t>(0, first - warm));
      stream(delegate, *package, preceding, warmup, false, format, Held::Drawn);
#ifndef __APPLE__
      if (!rate::driver_memory().allocations) throw std::runtime_error("driver allocations are not being counted");
#endif
      stats = stream(delegate, *package, frames, *capture, opts.profile, format, held, pixels ? &*pixels : nullptr);
    }
  }
  // Drain feedback after the renderer is gone; the callback also covers device teardown.
  const auto errors = device->errorCount();
  device.reset();
  if (errors || failed) throw std::runtime_error("GPU errors: refusing legacy frames");
  if (output)
    output->publish();
  else if (file)
    file->clock.write(argv[2], rate::movie_of(argv[2]),
                      {mode, "legacy", row, package->container().package_hash.hex(), adapter, count, width, height,
                       std::uint32_t(file->frames.rendered), file->sink.bitstreamBytes},
                      ",\"threads\":" + file->threads);
  else {
    std::string extra = ",\"driver_allocations\":" + std::to_string(stats.memory.allocations) +
                        ",\"driver_frees\":" + std::to_string(stats.memory.frees) +
                        ",\"driver_bytes\":" + std::to_string(stats.memory.bytes) + ",\"threads\":" + stats.threads;
    if (passes) {
      stats.passes.resize(count);
      extra += ",\"node_ns\":{";
      for (std::size_t p = 0; p < frame::kPassCount; ++p) {
        if (!(stats.passes_seen >> p & 1)) continue;
        if (extra.back() != '{') extra += ',';
        extra += "\"" + std::string(frame::pass_name(frame::Pass(p))) + "\":[";
        for (std::size_t i = 0; i < count; ++i) extra += (i ? "," : "") + std::to_string(stats.passes[i][p]);
        extra += ']';
      }
      extra += '}';
    }
    if (!row.empty())
      extra += ",\"row\":\"" + row + "\",\"drawn\":" + std::to_string(stats.frames.rendered) +
               ",\"reused\":" + std::to_string(stats.frames.reused) +
               ",\"copy_gpu_ns\":" + std::to_string(stats.copy_ns) +
               ",\"copies_timed\":" + std::to_string(stats.copies_timed);
    capture->write(argv[2], mode, "legacy", package->container().package_hash.hex(), adapter, slots, workers,
                   stats.gpu_ns, stats.retries, extra);
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "legacy: " << e.what() << '\n';
  return 1;
}
