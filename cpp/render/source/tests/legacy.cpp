// Standalone legacy reference: a built .pldn through the production delegate, without
// the daemon, frame cache or C12. One tightly packed, top-row-first RGBA8 stream.
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <unistd.h>

#include "palladion/render/delegate/delegate.h"

namespace dl = palladion::render::delegate;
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
  if (settings.samples_3d != 4 || settings.view_transform != "AgX" || settings.output_transform != "sRGB")
    throw std::runtime_error("preview no longer uses 4x AgX to sRGB");
  settings.output_width = width;
  settings.output_height = height;
  settings.shutter_steps = steps;
  std::string error;
  auto resolved = rhi::resolvePreset(*preset, dl::registry(), caps, &error);
  if (!resolved) throw std::runtime_error(error);
  return std::move(*resolved);
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc != 8) {
    std::cerr << "usage: " << argv[0] << " PACKAGE_PATH NEW_RAW_PATH FIRST_FRAME COUNT WIDTH HEIGHT SHUTTER_STEPS\n";
    return 2;
  }
  const std::int64_t first = number(argv[3], "FIRST_FRAME", true);
  const auto count = number(argv[4], "COUNT");
  const auto width = number(argv[5], "WIDTH"), height = number(argv[6], "HEIGHT");
  const auto steps = number(argv[7], "SHUTTER_STEPS");

  palladion::ir::Diagnostics diagnostics;
  auto package = dl::PackageFrames::open(fs::path(argv[1]), diagnostics);
  for (const auto& d : diagnostics.items()) std::cerr << d.to_json() << '\n';
  if (!package || diagnostics.has_errors()) throw std::runtime_error("cannot open built package");
  const auto* rate = package->container().package()->frame_rate();
  if (!rate || rate->den() <= 0 || rate->num() % 30 != 0 || rate->num() / 30 != rate->den())
    throw std::runtime_error("expected a 30 fps package");
  if (first + count > package->frame_count()) throw std::runtime_error("frame range outside package");
  std::vector<std::int64_t> frames(count);
  std::iota(frames.begin(), frames.end(), first);
  RawOutput output(argv[2]);

#ifdef __APPLE__
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  std::atomic<bool> failed{false};
  rhi::DeviceOptions options;
  options.validation = true;
  options.onError = [&](const char* message) {
    failed = true;
    std::fprintf(stderr, "legacy GPU error: %s\n", message);
  };
  auto device = rhi::createDevice(backend, options);
  if (!device) throw std::runtime_error(std::string("no ") + rhi::backendName(backend) + " device");
  const auto& caps = device->caps();
  std::string validation = caps.validation ? "on" : "off";
  for (const auto& [name, value] : caps.manifest)
    if (name == "validation_layers") validation = value;
  std::cerr << "legacy backend=" << rhi::backendName(caps.backend) << " adapter=" << caps.adapter
            << " driver=" << caps.driverVersion << " validation=" << validation << '\n';
  if (!caps.validation) throw std::runtime_error("full backend validation is required");
  if (device->errorCount() || failed) throw std::runtime_error("GPU error during device creation");

  {
    dl::RenderDelegate delegate(*device, preview(caps, width, height, steps));
    std::cerr << "package=" << package->container().package_hash.hex() << " preset=" << delegate.preset().key.hex()
              << " preview 4x AgX sRGB " << width << 'x' << height << " shutter_steps=" << steps
              << " first=" << first << " count=" << count << '\n';
    std::int64_t next = first;
    const auto deliver = [&](const dl::FrameResult& frame) {
      const auto& pixels = frame.pixels();
      if (!frame.rendered || frame.frame != next || pixels.width != width || pixels.height != height ||
          pixels.rgba8.size() != std::size_t(width) * height * 4 || !pixels.entity.empty())
        throw std::runtime_error("unexpected legacy frame or readback layout");
      output.append(pixels.rgba8);
      ++next;
    };
    dl::render_frames(delegate, *package, frames, deliver, /*entity=*/false, /*reuse=*/false);
    if (next != first + count) throw std::runtime_error("incomplete legacy frame sequence");
  }
  // Drain feedback after the renderer is gone; the callback also covers device teardown.
  const auto errors = device->errorCount();
  device.reset();
  if (errors || failed) throw std::runtime_error("GPU errors: refusing legacy frames");
  output.publish();
  return 0;
} catch (const std::exception& e) {
  std::cerr << "legacy: " << e.what() << '\n';
  return 1;
}
