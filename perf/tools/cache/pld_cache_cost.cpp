// pld-cache-cost: what the frame cache costs and saves per frame (K9.c; the table that fixes the
// cache's defaults). Renders a built package in process, with validation off, its own build id
// and its own cache root, under the delegate the daemon uses, and times per frame:
//   gpu-only    every frame rendered, no read-back, no cache (the zero-copy encode's work)
//   no-cache    every frame rendered and read back, no cache (the render job with --no-cache)
//   cold        every frame rendered, read back, and written to an empty cache (workers), with
//               no cache read (so no frame of a hold is served from an entry the pass just wrote)
//   warm        every frame served from the warm cache, with cache writes off (checked: nothing
//               rendered, every frame a hit)
// and, over the warm entries one at a time, a hit's parts: reading the file, decoding it, hashing
// the pixels (the BLAKE3 a load does not recompute by default), and delivering them as the render
// job does (writing the raw frame file); every requested frame's entry must read, decode and be
// delivered, or the tool fails. Also the entries' mean size and an entry's encode alone.
// Reuse of equal frame keys stays off, so every frame is work. One JSON object on stdout.
//
//   pld-cache-cost <package> [--preset NAME] [--size WxH] [--frames N] [--levels L,...] [--writers N,...]
//                  [--validation] --scratch DIR
//
// Validation is off, as every timed run's (FD2), and the JSON says what the device had; `--validation`
// turns the device's validation on (on Vulkan the Khronos and synchronisation layers; on Metal it also
// needs the debug layer from the environment, and the tool fails where it is not active), for a row to
// set beside one taken that way. Until C1's recomposition the
// tool made its device with the default options, which have it on: the Vulkan rows before that carry the
// layers' cost.
//
// The cold pass runs once per (level, writer count): `--levels` are zstd levels (negative ones
// are its fast levels; default 3), `--writers` the writer threads (0: the default; default 0).
// Each cold row also says where the writes spent their time: the recording thread's waits in
// push (writers behind, or the bound on outstanding entries), its publication, its wait for the
// last writes, and per entry the writers' BLAKE3, zstd and file write. The warm pass and a
// hit's parts use the first level.
//
// Everything it writes is in a fresh directory of its own under DIR, removed at the end; nothing
// else under DIR is touched.
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "palladion/daemon/core/build_id.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/rhi/rhi.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

std::vector<std::uint8_t> read_file(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

int main(int argc, char** argv) {
  std::string package, preset = "preview", scratch;
  std::uint32_t w = 1920, h = 1080;
  std::int64_t limit = 0;
  std::vector<int> levels{3};
  std::vector<unsigned> writers{0};
  bool validation = false;
  auto ints = [](const std::string& v) {
    std::vector<int> out;
    std::size_t at = 0;
    while (at <= v.size()) {
      const std::size_t comma = v.find(',', at);
      out.push_back(std::stoi(v.substr(at, comma == std::string::npos ? std::string::npos : comma - at)));
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
    return out;
  };
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--preset") preset = next();
    else if (a == "--size") {
      const std::string v = next();
      std::sscanf(v.c_str(), "%ux%u", &w, &h);
    } else if (a == "--frames") limit = std::stoll(next());
    else if (a == "--levels" || a == "--level") levels = ints(next());
    else if (a == "--writers") {
      writers.clear();
      for (int n : ints(next())) writers.push_back(unsigned(std::max(0, n)));
    }
    else if (a == "--scratch") scratch = next();
    else if (a == "--validation") validation = true;
    else package = a;
  }
  if (package.empty() || scratch.empty()) {
    std::fprintf(stderr, "usage: pld-cache-cost <package> [--preset NAME] [--size WxH] [--frames N] [--levels L,...] "
                         "[--writers N,...] [--validation] --scratch DIR\n");
    return 2;
  }
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(fs::path(package), d);
  if (!pkg) {
    std::fprintf(stderr, "pld-cache-cost: the package does not open\n");
    return 2;
  }
  rhi::DeviceOptions options;
  options.validation = validation;
#ifdef __APPLE__
  auto dev = rhi::createDevice(rhi::Backend::Metal, options);
#else
  auto dev = rhi::createDevice(rhi::Backend::Vulkan, options);
#endif
  if (!dev) {
    std::fprintf(stderr, "pld-cache-cost: no device\n");
    return 2;
  }
  if (validation && !dev->caps().validation) {  // the layer is not installed, or Metal's is not in the environment
    std::fprintf(stderr, "pld-cache-cost: --validation asked, and the device's validation is not active\n");
    return 2;
  }
  std::string error;
  auto resolved = dl::resolve_builtin(preset, dev->caps(), w, h, &error);
  if (!resolved) {
    std::fprintf(stderr, "pld-cache-cost: %s\n", error.c_str());
    return 2;
  }
  dl::RenderDelegate delegate(*dev, std::move(*resolved));
  std::vector<std::int64_t> frames;
  for (std::int64_t f = 0; f < pkg->frame_count() && (limit == 0 || f < limit); ++f) frames.push_back(f);
  const double n = double(frames.size());
  // This process's own epoch (FD6: a tool that renders in process keeps its own id, its image's,
  // and its own root).
  ir::Hash self;
  try {
    const palladion::daemon::BuildId id = palladion::daemon::build_id_of_self();
    std::copy(id.begin(), id.end(), self.bytes.begin());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-cache-cost: no build id of its own: %s\n", e.what());
    return 2;
  }
  const ir::Hash epoch = dl::render_epoch(self, dev->caps());
  std::string run_template = (fs::path(scratch) / "pld-cache-cost.XXXXXX").string();
  if (!::mkdtemp(run_template.data())) {
    std::fprintf(stderr, "pld-cache-cost: cannot make a directory under %s: %s\n", scratch.c_str(), std::strerror(errno));
    return 2;
  }
  const fs::path run = run_template;
  const fs::path root = run / "cache";
  // The run's scratch (the kept cold cache can be large) goes on every return from here.
  struct RemoveRun {
    fs::path dir;
    ~RemoveRun() {
      std::error_code ec;
      fs::remove_all(dir, ec);
    }
  } remove_run{run};

  auto pass = [&](const dl::FrameCache* c, bool read_pixels, bool cache_read = true, unsigned threads = 0,
                  bool cache_write = true) {
    dl::RenderOptions o;
    o.cache_writers = threads;
    o.reuse = false;
    o.epoch = epoch;
    o.cache = c;
    o.cache_read = cache_read;
    o.cache_write = cache_write;
    std::uint64_t sink = 0;
    const auto t0 = Clock::now();
    const dl::RenderStats s = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& r) {
      if (read_pixels) sink += r.pixels().rgba8[0];
    }, o);
    const double total = ms(Clock::now() - t0);
    (void)sink;
    return std::make_pair(total / n, s);
  };
  pass(nullptr, false);  // warms the pipelines and the device
  const auto [gpu_only, s0] = pass(nullptr, false);
  const auto [no_cache, s1] = pass(nullptr, true);
  // One cold pass per (level, writers), each into an empty cache of its own. The first one's
  // cache is kept: it is the warm pass's and the hit parts', and its row is the headline.
  std::string cold_rows;
  const dl::FrameCache cache(root / "frames", epoch, levels.front());
  double cold = 0;
  dl::RenderStats s2;
  bool first = true;
  for (int level : levels)
    for (unsigned threads : writers) {
      const fs::path croot = run / ("cold-" + std::to_string(level) + "-" + std::to_string(threads));
      const dl::FrameCache c(croot / "frames", epoch, level);
      double per_frame = 0;
      dl::RenderStats s;
      try {
        std::tie(per_frame, s) = pass(first ? &cache : &c, true, false, threads);
      } catch (const std::exception& e) {  // returned, not let out of main, so remove_run runs
        std::fprintf(stderr, "pld-cache-cost: a cold pass (level %d, %u writers) failed: %s\n", level, threads,
                     e.what());
        return 1;
      }
      if (s.rendered != frames.size() || s.cached != 0 || s.stored != frames.size()) {
        std::fprintf(stderr, "pld-cache-cost: a cold pass (level %d, %u writers) rendered %llu of %zu frames (%llu "
                     "cached) and stored %llu: not every frame's work%s%s\n", level, threads,
                     (unsigned long long)s.rendered, frames.size(), (unsigned long long)s.cached,
                     (unsigned long long)s.stored, s.store_error.empty() ? "" : "; ", s.store_error.c_str());
        return 1;
      }
      if (first) {
        cold = per_frame;
        s2 = s;
      }
      const auto& wc = s.cache_writes;
      const double st = s.stored ? double(s.stored) : 1.0;
      char row[640];
      std::snprintf(row, sizeof row,
                    "%s  {\"level\": %d, \"writers\": %u, \"ms_per_frame\": %.3f, \"stored\": %llu, "
                    "\"recording_thread_ms_per_frame\": {\"push_wait\": %.3f, \"publish\": %.3f, \"finish_wait\": %.3f}, "
                    "\"writer_ms_per_entry\": {\"blake3\": %.3f, \"zstd\": %.3f, \"file\": %.3f}}",
                    cold_rows.empty() ? "" : ",\n", level, wc.threads, per_frame, (unsigned long long)s.stored,
                    wc.push_wait_ms / n, wc.publish_ms / n, wc.finish_wait_ms / n, wc.writers.hash_ms / st,
                    wc.writers.zstd_ms / st, wc.writers.write_ms / st);
      cold_rows += row;
      fs::remove_all(croot);
      first = false;
    }
  const int level = levels.front();
  // Every frame from the cache the first cold pass wrote, writing nothing.
  double warm = 0;
  dl::RenderStats s3;
  try {
    std::tie(warm, s3) = pass(&cache, true, true, 0, false);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-cache-cost: the warm pass failed: %s\n", e.what());
    return 1;
  }
  if (s3.rendered != 0 || s3.cached != frames.size() || s3.stored != 0) {
    std::fprintf(stderr, "pld-cache-cost: the warm pass rendered %llu and served %llu of %zu frames from the cache "
                 "(stored %llu): not every frame a hit\n", (unsigned long long)s3.rendered,
                 (unsigned long long)s3.cached, frames.size(), (unsigned long long)s3.stored);
    return 1;
  }

  // A hit's parts, entry by entry, and an entry's encode alone.
  double read = 0, decode = 0, hash = 0, deliver = 0, encode = 0, bytes = 0;
  dl::FrameCache::WriteCost entry_cost;
  std::size_t entries = 0;
  const fs::path raw = run / "frame.rgba";
  for (std::int64_t f : frames) {
    ir::Diagnostics dd;
    const auto snap = pkg->snapshot(f, delegate.shutter_steps(), dd);
    const auto fkey = snap ? ir::frame_key(*snap) : std::nullopt;
    if (!fkey) {
      std::fprintf(stderr, "pld-cache-cost: frame %lld has no snapshot or frame key\n", (long long)f);
      return 1;
    }
    const ir::Hash key = ir::render_key(*fkey, delegate.preset().key, epoch);
    auto t = Clock::now();
    const std::vector<std::uint8_t> entry = read_file(cache.path_of(key));
    read += ms(Clock::now() - t);
    if (entry.empty()) {
      std::fprintf(stderr, "pld-cache-cost: frame %lld's entry %s does not read\n", (long long)f,
                   cache.path_of(key).c_str());
      return 1;
    }
    t = Clock::now();
    const auto px = dl::FrameCache::decode(entry, key, w, h);
    decode += ms(Clock::now() - t);
    if (!px) {
      std::fprintf(stderr, "pld-cache-cost: frame %lld's entry %s does not decode\n", (long long)f,
                   cache.path_of(key).c_str());
      return 1;
    }
    t = Clock::now();
    const ir::Hash digest = ir::blake3(*px);
    hash += ms(Clock::now() - t);
    (void)digest;
    t = Clock::now();
    std::string werr;
    const bool delivered = ir::write_file_atomic(raw, *px, werr);
    deliver += ms(Clock::now() - t);
    if (!delivered) {
      std::fprintf(stderr, "pld-cache-cost: delivering frame %lld to %s failed: %s\n", (long long)f, raw.c_str(),
                   werr.c_str());
      return 1;
    }
    t = Clock::now();
    const auto again = cache.encode(key, w, h, *px, &entry_cost);
    encode += ms(Clock::now() - t);
    bytes += double(entry.size());
    ++entries;
  }
  const double e = entries ? double(entries) : 1.0;
  std::printf("{\"device\": \"%s %s\", \"validation\": %s, \"size\": [%u, %u], \"preset\": \"%s\", \"frames\": %zu, "
              "\"level\": %d,\n"
              " \"ms_per_frame\": {\"gpu_only\": %.3f, \"no_cache\": %.3f, \"cold_writing\": %.3f, \"warm_hits\": %.3f},\n"
              " \"cold\": {\"rendered\": %llu, \"stored\": %llu}, \"warm\": {\"rendered\": %llu, \"cached\": %llu},\n"
              " \"hit_ms\": {\"read\": %.3f, \"decode\": %.3f, \"hash\": %.3f, \"deliver_raw_file\": %.3f},\n"
              " \"entry_encode_ms\": %.3f, \"entry_encode_split_ms\": {\"blake3\": %.3f, \"zstd\": %.3f},"
              " \"entry_bytes\": %.0f, \"raw_bytes\": %u,\n"
              " \"hardware_threads\": %u, \"cold_rows\": [\n%s]}\n",
              rhi::backendName(dev->caps().backend), dev->caps().adapter.c_str(), dev->caps().validation ? "true" : "false", w, h,
              preset.c_str(), frames.size(),
              level, gpu_only, no_cache, cold, warm, (unsigned long long)s2.rendered, (unsigned long long)s2.stored,
              (unsigned long long)s3.rendered, (unsigned long long)s3.cached, read / e, decode / e, hash / e,
              deliver / e, encode / e, entry_cost.hash_ms / e, entry_cost.zstd_ms / e, bytes / e, w * h * 4,
              std::thread::hardware_concurrency(), cold_rows.c_str());
  return 0;
}
