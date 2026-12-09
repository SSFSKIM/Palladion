// pld-cache-cost: what the frame cache costs and saves per frame (K9.c; the table that fixes the
// cache's defaults). Renders a built package in process, with validation off, its own build id
// and its own cache root, under the delegate the daemon uses, and times per frame:
//   gpu-only    every frame rendered, no read-back, no cache (the zero-copy encode's work)
//   no-cache    every frame rendered and read back, no cache (the render job with --no-cache)
//   cold        every frame rendered, read back, and written to an empty cache (workers), with
//               no cache read (so no frame of a hold is served from an entry the pass just wrote)
//   warm        every frame served from the warm cache
// and, over the warm entries one at a time, a hit's parts: reading the file, decoding it, hashing
// the pixels (the BLAKE3 a load does not recompute by default), and delivering them as the render
// job does (writing the raw frame file). Also the entries' mean size and an entry's encode alone.
// Reuse of equal frame keys stays off, so every frame is work. One JSON object on stdout.
//
//   pld-cache-cost <package> [--preset NAME] [--size WxH] [--frames N] [--level L] --scratch DIR
//
// Everything it writes is in a fresh directory of its own under DIR, removed at the end; nothing
// else under DIR is touched.
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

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
  int level = 1;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--preset") preset = next();
    else if (a == "--size") {
      const std::string v = next();
      std::sscanf(v.c_str(), "%ux%u", &w, &h);
    } else if (a == "--frames") limit = std::stoll(next());
    else if (a == "--level") level = std::stoi(next());
    else if (a == "--scratch") scratch = next();
    else package = a;
  }
  if (package.empty() || scratch.empty()) {
    std::fprintf(stderr, "usage: pld-cache-cost <package> [--preset NAME] [--size WxH] [--frames N] [--level L] "
                         "--scratch DIR\n");
    return 2;
  }
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(fs::path(package), d);
  if (!pkg) {
    std::fprintf(stderr, "pld-cache-cost: the package does not open\n");
    return 2;
  }
#ifdef __APPLE__
  auto dev = rhi::createDevice(rhi::Backend::Metal, {});
#else
  auto dev = rhi::createDevice(rhi::Backend::Vulkan, {});
#endif
  if (!dev) {
    std::fprintf(stderr, "pld-cache-cost: no device\n");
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
  // This process's own epoch (FD6: a tool that renders in process keeps its own id and root).
  const ir::Hash epoch = dl::render_epoch(ir::blake3(std::vector<std::uint8_t>{'c', 'o', 's', 't'}), dev->caps());
  std::string run_template = (fs::path(scratch) / "pld-cache-cost.XXXXXX").string();
  if (!::mkdtemp(run_template.data())) {
    std::fprintf(stderr, "pld-cache-cost: cannot make a directory under %s: %s\n", scratch.c_str(), std::strerror(errno));
    return 2;
  }
  const fs::path run = run_template;
  const fs::path root = run / "cache";
  const dl::FrameCache cache(root / "frames", epoch, level);

  auto pass = [&](const dl::FrameCache* c, bool read_pixels, bool cache_read = true) {
    dl::RenderOptions o;
    o.reuse = false;
    o.epoch = epoch;
    o.cache = c;
    o.cache_read = cache_read;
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
  const auto [cold, s2] = pass(&cache, true, false);
  const auto [warm, s3] = pass(&cache, true);
  if (s2.rendered != frames.size() || s2.cached != 0) {
    std::fprintf(stderr, "pld-cache-cost: the cold pass rendered %llu of %zu frames (%llu cached): not every frame's work\n",
                 (unsigned long long)s2.rendered, frames.size(), (unsigned long long)s2.cached);
    fs::remove_all(run);
    return 1;
  }

  // A hit's parts, entry by entry, and an entry's encode alone.
  double read = 0, decode = 0, hash = 0, deliver = 0, encode = 0, bytes = 0;
  std::size_t entries = 0;
  const fs::path raw = run / "frame.rgba";
  for (std::int64_t f : frames) {
    ir::Diagnostics dd;
    const auto snap = pkg->snapshot(f, delegate.shutter_steps(), dd);
    const ir::Hash key = ir::render_key(*ir::frame_key(*snap), delegate.preset().key, epoch);
    auto t = Clock::now();
    const std::vector<std::uint8_t> entry = read_file(cache.path_of(key));
    read += ms(Clock::now() - t);
    if (entry.empty()) continue;
    t = Clock::now();
    const auto px = dl::FrameCache::decode(entry, key, w, h);
    decode += ms(Clock::now() - t);
    if (!px) continue;
    t = Clock::now();
    const ir::Hash digest = ir::blake3(*px);
    hash += ms(Clock::now() - t);
    (void)digest;
    t = Clock::now();
    std::string werr;
    ir::write_file_atomic(raw, *px, werr);
    deliver += ms(Clock::now() - t);
    t = Clock::now();
    const auto again = cache.encode(key, w, h, *px);
    encode += ms(Clock::now() - t);
    bytes += double(entry.size());
    ++entries;
  }
  const double e = entries ? double(entries) : 1.0;
  std::printf("{\"device\": \"%s %s\", \"size\": [%u, %u], \"preset\": \"%s\", \"frames\": %zu, \"level\": %d,\n"
              " \"ms_per_frame\": {\"gpu_only\": %.3f, \"no_cache\": %.3f, \"cold_writing\": %.3f, \"warm_hits\": %.3f},\n"
              " \"cold\": {\"rendered\": %llu, \"stored\": %llu}, \"warm\": {\"rendered\": %llu, \"cached\": %llu},\n"
              " \"hit_ms\": {\"read\": %.3f, \"decode\": %.3f, \"hash\": %.3f, \"deliver_raw_file\": %.3f},\n"
              " \"entry_encode_ms\": %.3f, \"entry_bytes\": %.0f, \"raw_bytes\": %u}\n",
              rhi::backendName(dev->caps().backend), dev->caps().adapter.c_str(), w, h, preset.c_str(), frames.size(),
              level, gpu_only, no_cache, cold, warm, (unsigned long long)s2.rendered, (unsigned long long)s2.stored,
              (unsigned long long)s3.rendered, (unsigned long long)s3.cached, read / e, decode / e, hash / e,
              deliver / e, encode / e, bytes / e, w * h * 4);
  fs::remove_all(run);
  return 0;
}
