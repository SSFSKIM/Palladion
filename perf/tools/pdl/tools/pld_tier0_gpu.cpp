// pld-tier0-gpu: PDL display lists through Tier 0's GPU resolve (C1 K5.b).
//   check   the resolve against the CPU mirror within FD15, every wide-tile width against every
//           other bit for bit, under the backend's validation with zero errors; writes the frames
//           the cross-backend comparison reads
//   replay  timing: CPU strip time, GPU time at a sustained clock (repeated submission) and the
//           pipelined rate (strip builds overlapping the GPU through frame slots), per mode, width,
//           scale and flattening tolerance; validation off
// Exit 0: done and passed; 1: a check failed; 2: usage, input or device error. What it prints is
// numbers and identifiers; no input path (the repository is public, C1 FD2).
#include <blake3.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/rhi/frames.h"

using namespace palladion;
using namespace palladion::render::tier0;
namespace fs = std::filesystem;

namespace {

const char* kUsage = R"(usage:
  pld-tier0-gpu check FILE.pdl... --out DIR [--frames LIST] [--scales LIST] [--modes LIST]
                      [--widths LIST] [--threads N] [--backend metal|vulkan]
      per file, frame, scale and mode: the GPU resolve at every width against the CPU mirror
      (colour within one code, b_s and entity identical) and against the first width (every bit);
      writes DIR/frames/<stem>_f<frame>_s<scale>_<mode>.png (colour, premultiplied, 8-bit) and
      _bs.png (b_s), and DIR/exact.tsv (BLAKE3 of each case's b_s and entity words), and prints
      one JSON summary line.
  pld-tier0-gpu replay FILE.pdl [--frames LIST] [--scales LIST] [--modes LIST] [--widths LIST]
                      [--tolerances LIST] [--threads N] [--slots K] [--sustain R] [--samples S]
                      [--entity] [--backend metal|vulkan]
      one JSON line per scale, tolerance, mode and width: the median and mean CPU strip time over
      the frames, segment and pixel counts, the GPU time of the resolve at a sustained clock (each
      of S sampled frames submitted R times back to back, the median of the later half), the
      pipelined rate over every frame (strip build, upload and resolve with K frames in flight),
      the device's upload staging pool after the sustained and after the pipelined loop (chunks
      allocated, freed and held, bytes held), and the load average. --entity also writes the entity buffer, which FD5 renders on request.
defaults: --frames all, --scales 1, --modes hybrid64,analytic,mask64, --widths 8,16,32,64,
          --tolerances 0.05, --threads 0 (hardware), --slots 3, --sustain 20, --samples 12,
          --backend metal on macOS, vulkan elsewhere
)";

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    if (b > a) out.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  return out;
}

std::vector<uint32_t> parse_frames(const std::string& s, uint32_t count) {
  std::vector<uint32_t> out;
  if (s.empty()) {
    for (uint32_t f = 0; f < count; ++f) out.push_back(f);
    return out;
  }
  for (const auto& part : split(s)) {
    size_t dash = part.find('-');
    uint32_t a = uint32_t(std::stoul(part.substr(0, dash))), b = dash == std::string::npos ? a : uint32_t(std::stoul(part.substr(dash + 1)));
    for (uint32_t f = a; f <= b; ++f) {
      if (f >= count) throw std::runtime_error("no frame " + std::to_string(f));
      out.push_back(f);
    }
  }
  return out;
}

Mode parse_mode(const std::string& s) {
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64})
    if (s == mode_name(m)) return m;
  throw std::runtime_error("unknown mode " + s + " (hybrid64, analytic, mask64)");
}

std::string fmt(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", v);
  return b;
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

double mean(const std::vector<double>& v) {
  double s = 0;
  for (double x : v) s += x;
  return v.empty() ? 0 : s / double(v.size());
}

std::string load_average() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  return "[" + fmt(l[0]) + ", " + fmt(l[1]) + ", " + fmt(l[2]) + "]";
}

// 8-bit RGBA PNG, zlib-compressed.
void write_png(const fs::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
  std::vector<uint8_t> raw;
  raw.reserve(size_t(h) * (size_t(w) * 4 + 1));
  for (uint32_t y = 0; y < h; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), rgba.begin() + std::ptrdiff_t(size_t(y) * w * 4), rgba.begin() + std::ptrdiff_t(size_t(y + 1) * w * 4));
  }
  uLongf zl = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zl);
  if (compress2(z.data(), &zl, raw.data(), uLong(raw.size()), 6) != Z_OK) throw std::runtime_error("zlib");
  z.resize(zl);
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  auto be32 = [&](std::vector<uint8_t>& v, uint32_t x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s));
  };
  auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
    be32(png, uint32_t(data.size()));
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    be32(png, uint32_t(crc32(0, body.data(), uInt(body.size()))));
  };
  std::vector<uint8_t> ihdr;
  be32(ihdr, w);
  be32(ihdr, h);
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
  chunk("IHDR", ihdr);
  chunk("IDAT", z);
  chunk("IEND", {});
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write a frame");
  bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  ok &= std::fclose(f) == 0;
  if (!ok) throw std::runtime_error("cannot write a frame");
}

uint8_t code(float v) { return uint8_t(std::floor(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f)); }

std::string blake3_hex(const void* a, size_t na, const void* b, size_t nb) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, a, na);
  blake3_hasher_update(&h, b, nb);
  uint8_t out[32];
  blake3_hasher_finalize(&h, out, 32);
  std::string s;
  char c[3];
  for (uint8_t x : out) {
    std::snprintf(c, sizeof c, "%02x", x);
    s += c;
  }
  return s;
}

// Inputs are named by position, never by path (a job's output is public; perf::pdl::read's own
// message names the path). Parse errors name only byte offsets and record indices.
perf::pdl::File read_input(const std::string& path, size_t index) {
  const std::string which = "input " + std::to_string(index + 1);
  std::vector<uint8_t> bytes;
  std::error_code ec;  // the throwing overload's message would name the path (a symlink loop, say)
  std::FILE* fp = fs::is_regular_file(path, ec) && !ec ? std::fopen(path.c_str(), "rb") : nullptr;
  if (!fp) throw std::runtime_error(which + " is not a readable file");
  uint8_t tmp[1 << 16];
  for (size_t k; (k = std::fread(tmp, 1, sizeof tmp, fp)) > 0;) bytes.insert(bytes.end(), tmp, tmp + k);
  const bool bad = std::ferror(fp);
  std::fclose(fp);
  if (bad) throw std::runtime_error(which + " cannot be read");
  try {
    return perf::pdl::parse(bytes);
  } catch (const std::exception& e) {
    throw std::runtime_error(which + ": " + e.what());
  }
}

struct Args {
  std::vector<std::string> files;
  std::string out, frames, scales = "1", modes = "hybrid64,analytic,mask64", widths = "8,16,32,64", tolerances = "0.05";
  int threads = 0, slots = 3, sustain = 20, samples = 12;
  bool entity = false;  // replay: the entity buffer is rendered on request (FD5), not per frame
  std::string backend;
};

rhi::Backend parse_backend(const std::string& s) {
  if (s.empty()) {
#ifdef __APPLE__
    return rhi::Backend::Metal;
#else
    return rhi::Backend::Vulkan;
#endif
  }
  if (s == "metal") return rhi::Backend::Metal;
  if (s == "vulkan") return rhi::Backend::Vulkan;
  throw std::runtime_error("unknown backend " + s);
}

std::unique_ptr<rhi::Device> make_device(const Args& a, bool validation) {
  rhi::DeviceOptions o;
  o.validation = validation;
  // Backend messages can name local paths: they are counted (Device::errorCount, which is
  // printed) and shown only with PLD_TIER0_VERBOSE=1, for a local run.
  const bool verbose = std::getenv("PLD_TIER0_VERBOSE") && std::string(std::getenv("PLD_TIER0_VERBOSE")) == "1";
  o.onError = [verbose](const char* m) {
    if (verbose) std::fprintf(stderr, "backend: %s\n", m);
  };
  auto dev = rhi::createDevice(parse_backend(a.backend), o);
  if (!dev) throw std::runtime_error("no device");
  if (validation && !dev->caps().validation) throw std::runtime_error("validation is not active");
  return dev;
}

// The resolve of one frame, read back.
struct Frame {
  std::vector<uint32_t> overlay, entity;
};

Frame resolve_on_gpu(rhi::Device& dev, GpuResolve& gpu, const StripBuffer& sb) {
  rhi::CommandEncoder* enc = dev.beginCommands();
  const StripBuffer* steps[] = {&sb};
  GpuOutput out = gpu.record(*enc, 0, steps, true);  // the check compares entity (FD15)
  if (out.steps == 0) {  // an empty overlay (Y5): every record and entity zero
    dev.wait(dev.submit(enc));
    return {std::vector<uint32_t>(size_t(sb.width) * size_t(sb.height) * 4, 0u), std::vector<uint32_t>(size_t(sb.width) * size_t(sb.height), 0u)};
  }
  uint64_t ob = uint64_t(out.width) * out.height * kY5RecordBytes, eb = uint64_t(out.width) * out.height * 4;
  rhi::Buffer* ro = dev.createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "check.overlay"});
  rhi::Buffer* re = dev.createBuffer({eb, rhi::kBufReadback | rhi::kBufCopyDst, "check.entity"});
  if (!ro || !re) throw std::runtime_error("cannot allocate readback buffers");
  enc->copyBufferToBuffer(out.overlay, 0, ro, 0, ob);
  enc->copyBufferToBuffer(out.entity, 0, re, 0, eb);
  dev.wait(dev.submit(enc));
  Frame f;
  f.overlay.resize(ob / 4);
  f.entity.resize(eb / 4);
  std::memcpy(f.overlay.data(), dev.mapRead(ro), ob);
  std::memcpy(f.entity.data(), dev.mapRead(re), eb);
  dev.destroy(ro);
  dev.destroy(re);
  return f;
}

int cmd_check(const Args& a) {
  if (a.files.empty() || a.out.empty()) throw std::runtime_error("check needs FILE.pdl... and --out");
  std::vector<perf::pdl::File> inputs;  // read before any device work: a bad input stops at once
  for (size_t i = 0; i < a.files.size(); ++i) inputs.push_back(read_input(a.files[i], i));
  auto dev = make_device(a, true);
  GpuResolve gpu(*dev);
  ThreadPool pool(a.threads);
  StripBuilder builder(pool);
  fs::create_directories(fs::path(a.out) / "frames");
  FILE* exact = std::fopen((fs::path(a.out) / "exact.tsv").c_str(), "w");
  if (!exact) throw std::runtime_error("cannot write exact.tsv");
  std::vector<int> widths;
  for (const auto& w : split(a.widths)) widths.push_back(std::stoi(w));
  uint64_t cases = 0, failed = 0, width_diffs = 0, bs_mismatch = 0, entity_mismatch = 0, over_one = 0, pixels = 0, invalid = 0;
  int max_code = 0;
  for (size_t fi = 0; fi < a.files.size(); ++fi) {
    const perf::pdl::File& file = inputs[fi];
    const std::string stem = fs::path(a.files[fi]).stem().string();
    for (const auto& s : split(a.scales)) {
      float scale = std::stof(s);
      for (uint32_t fr : parse_frames(a.frames, file.frame_count)) {
        DisplayList dl = perf::pdl::frame(file, fr, scale);
        for (const auto& ms : split(a.modes)) {
          Mode m = parse_mode(ms);
          Frame first;
          bool ok = true;
          for (size_t wi = 0; wi < widths.size(); ++wi) {
            StripBuffer sb;
            builder.build(dl, {m, widths[wi], nullptr}, sb);
            Frame g = resolve_on_gpu(*dev, gpu, sb);
            if (wi == 0) {
              Overlay o;
              resolve(sb, pool, o);
              MirrorDiff d = compare_with_mirror(o, g.overlay.data(), g.entity.data());
              max_code = std::max(max_code, d.max_code);
              over_one += d.over_one_code;
              bs_mismatch += d.bs_mismatch;
              entity_mismatch += d.entity_mismatch;
              invalid += d.invalid;
              pixels += d.pixels;
              ok &= d.within_fd15();
              first = std::move(g);
              // A frame with a value outside Y5's range (NaN, inf, beyond [0, 1]) has no artifact:
              // its case fails and is counted, and tier0-xbackend then misses its frames.
              if (d.invalid) continue;
              const std::string base = stem + "_f" + std::to_string(fr) + "_s" + fmt(scale) + "_" + ms;
              std::vector<uint8_t> rgba(size_t(o.width) * size_t(o.height) * 4), bs(rgba.size());
              for (size_t i = 0; i < size_t(o.width) * size_t(o.height); ++i)
                for (int k = 0; k < 4; ++k) {
                  rgba[4 * i + size_t(k)] = code(from_half(uint16_t(first.overlay[4 * i + size_t(k) / 2] >> (16 * (k % 2)))));
                  bs[4 * i + size_t(k)] = code(from_half(uint16_t(first.overlay[4 * i + 2 + size_t(k) / 2] >> (16 * (k % 2)))));
                }
              write_png(fs::path(a.out) / "frames" / (base + ".png"), uint32_t(o.width), uint32_t(o.height), rgba);
              write_png(fs::path(a.out) / "frames" / (base + "_bs.png"), uint32_t(o.width), uint32_t(o.height), bs);
              std::vector<uint32_t> bsw(first.overlay.size() / 2);
              for (size_t i = 0; i < bsw.size() / 2; ++i) {
                bsw[2 * i] = first.overlay[4 * i + 2];
                bsw[2 * i + 1] = first.overlay[4 * i + 3];
              }
              std::fprintf(exact, "%s\t%s\n", base.c_str(),
                           blake3_hex(bsw.data(), bsw.size() * 4, first.entity.data(), first.entity.size() * 4).c_str());
            } else if (g.overlay != first.overlay || g.entity != first.entity) {
              ++width_diffs;
              ok = false;
            }
          }
          ++cases;
          failed += !ok;
          if (!ok) std::fprintf(stderr, "%s frame %u scale %s %s: outside FD15 or width-dependent\n", stem.c_str(), fr, fmt(scale).c_str(), ms.c_str());
        }
      }
    }
  }
  if (std::fclose(exact) != 0) throw std::runtime_error("cannot write exact.tsv");
  const rhi::Caps& c = dev->caps();
  std::printf(
      "{\"backend\": \"%s\", \"adapter\": \"%s\", \"validation\": %s, \"cases\": %llu, \"failed\": %llu, \"pixels\": %llu, "
      "\"max_code\": %d, \"pixels_over_one_code\": %llu, \"bs_mismatch\": %llu, \"entity_mismatch\": %llu, "
      "\"invalid_pixels\": %llu, \"width_differences\": %llu, \"widths\": \"%s\", \"backend_errors\": %u}\n",
      rhi::backendName(c.backend), c.adapter.c_str(), c.validation ? "true" : "false", (unsigned long long)cases,
      (unsigned long long)failed, (unsigned long long)pixels, max_code, (unsigned long long)over_one,
      (unsigned long long)bs_mismatch, (unsigned long long)entity_mismatch, (unsigned long long)invalid,
      (unsigned long long)width_diffs,
      a.widths.c_str(), dev->errorCount());
  return failed || dev->errorCount() ? 1 : 0;
}

// The device's upload staging pool as its counters show it (rhi::SyncCounters): chunks allocated and freed so far,
// and the chunks and bytes it holds now.
std::string staging_state(rhi::Device& d) {
  const rhi::SyncCounters k = d.syncCounters();
  char b[200];
  std::snprintf(b, sizeof b, "{\"chunks_allocated\": %llu, \"chunks_freed\": %llu, \"chunks_held\": %llu, \"bytes_held\": %llu}",
                (unsigned long long)k.stagingChunks, (unsigned long long)k.stagingChunksFreed,
                (unsigned long long)(k.stagingChunks - k.stagingChunksFreed), (unsigned long long)k.stagingBytesHeld);
  return b;
}

int cmd_replay(const Args& a) {
  if (a.files.size() != 1) throw std::runtime_error("replay needs one FILE.pdl");
  perf::pdl::File file = read_input(a.files[0], 0);
  auto dev = make_device(a, false);
  if (!dev->caps().timestamps) throw std::runtime_error("the device has no timestamps that bracket work");
  const std::vector<uint32_t> frames = parse_frames(a.frames, file.frame_count);
  ThreadPool pool(a.threads);
  StripBuilder builder(pool);
  const uint32_t slots_n = uint32_t(std::max(1, a.slots));
  GpuResolve gpu(*dev, slots_n);
  for (const auto& s : split(a.scales)) {
    const float scale = std::stof(s);
    for (const auto& ts : split(a.tolerances)) {
      const float tol = std::stof(ts);
      for (const auto& ms : split(a.modes)) {
        const Mode m = parse_mode(ms);
        for (const auto& ws : split(a.widths)) {
          const int ww = std::stoi(ws);
          const Config cfg{m, ww, nullptr, tol};
          // CPU: every frame's strip build.
          std::vector<double> cpu;
          double segments = 0, mask_px = 0, self_mask_px = 0, alpha_px = 0, fill_px = 0, complex4 = 0, commands = 0;
          StripBuffer sb;
          int W = 0, H = 0;
          for (uint32_t fr : frames) {
            DisplayList dl = perf::pdl::frame(file, fr, scale);
            builder.build(dl, cfg, sb);
            W = sb.width;
            H = sb.height;
            cpu.push_back(sb.stats.total_ms);
            segments += double(sb.stats.segments);
            mask_px += double(sb.stats.mask_px);
            self_mask_px += double(sb.stats.self_mask_px);
            alpha_px += double(sb.stats.alpha_px);
            fill_px += double(sb.stats.fill_px);
            complex4 += double(sb.stats.complex_tiles4);
            commands += double(sb.stats.commands);
          }
          const double nf = double(frames.size());
          // GPU at a sustained clock: sampled frames, each submitted `sustain` times back to back.
          std::vector<double> gpu_ms;
          const size_t samples = std::min(frames.size(), size_t(std::max(1, a.samples)));
          for (size_t k = 0; k < samples; ++k) {
            uint32_t fr = frames[k * frames.size() / samples];
            builder.build(perf::pdl::frame(file, fr, scale), cfg, sb);
            std::vector<rhi::SubmitSerial> serials;
            const StripBuffer* steps[] = {&sb};
            for (int r = 0; r < std::max(2, a.sustain); ++r) {
              rhi::CommandEncoder* enc = dev->beginCommands();
              enc->writeTimestamp();
              gpu.record(*enc, uint32_t(r) % slots_n, steps, a.entity);
              enc->writeTimestamp();
              serials.push_back(dev->submit(enc));
            }
            dev->wait(serials.back());
            std::vector<double> t;
            for (size_t r = serials.size() / 2; r < serials.size(); ++r) {
              uint64_t ns[2];
              if (!dev->readTimestamps(serials[r], ns)) throw std::runtime_error("timestamps unreadable");
              t.push_back(double(ns[1] - ns[0]) * 1e-6);
            }
            gpu_ms.push_back(median(t));
          }
          const std::string staging_sustain = staging_state(*dev);
          // Pipelined: build, upload and resolve every frame with `slots` frames in flight.
          rhi::FrameSlots fs_slots(*dev, slots_n);
          double t0 = now_ms();
          for (uint32_t fr : frames) {
            builder.build(perf::pdl::frame(file, fr, scale), cfg, sb);
            uint32_t slot = fs_slots.acquire();
            rhi::CommandEncoder* enc = dev->beginCommands();
            const StripBuffer* steps[] = {&sb};
            gpu.record(*enc, slot, steps, a.entity);
            fs_slots.release(slot, dev->submit(enc));
          }
          fs_slots.drain();
          const double wall = now_ms() - t0;
          const std::string staging_pipelined = staging_state(*dev);
          std::printf(
              "{\"width\": %d, \"height\": %d, \"scale\": %s, \"tolerance\": %s, \"mode\": \"%s\", \"wide\": %d, "
              "\"frames\": %zu, \"cpu_ms_median\": %.3f, \"cpu_ms_mean\": %.3f, \"segments_mean\": %.0f, "
              "\"commands_mean\": %.0f, \"mask_px_mean\": %.0f, \"self_mask_px_mean\": %.0f, \"alpha_px_mean\": %.0f, "
              "\"fill_px_mean\": %.0f, \"complex_tiles4_mean\": %.0f, \"gpu_ms_median\": %.4f, \"gpu_ms_mean\": %.4f, "
              "\"pipelined_fps\": %.1f, \"pipelined_ms\": %.3f, \"slots\": %u, \"threads\": %d, \"entity\": %s, "
              "\"staging_after_sustain\": %s, \"staging_after_pipelined\": %s, \"load\": %s}\n",
              W, H, fmt(scale).c_str(), fmt(tol).c_str(), ms.c_str(), ww, frames.size(), median(cpu), mean(cpu),
              segments / nf, commands / nf, mask_px / nf, self_mask_px / nf, alpha_px / nf, fill_px / nf, complex4 / nf,
              median(gpu_ms), mean(gpu_ms), nf * 1000.0 / wall, wall / nf, slots_n, pool.size(), a.entity ? "true" : "false",
              staging_sustain.c_str(), staging_pipelined.c_str(), load_average().c_str());
          std::fflush(stdout);
        }
      }
    }
  }
  const rhi::Caps& c = dev->caps();
  std::printf("{\"backend\": \"%s\", \"adapter\": \"%s\", \"validation\": %s, \"backend_errors\": %u}\n", rhi::backendName(c.backend),
              c.adapter.c_str(), c.validation ? "true" : "false", dev->errorCount());
  return dev->errorCount() ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    std::vector<std::string> v(argv + 1, argv + argc);
    if (v.empty() || v[0] == "-h" || v[0] == "--help") {
      std::fputs(kUsage, v.empty() ? stderr : stdout);
      return v.empty() ? 2 : 0;
    }
    Args a;
    std::string cmd = v[0];
    for (size_t i = 1; i < v.size(); ++i) {
      const std::string& s = v[i];
      auto next = [&]() -> const std::string& {
        if (i + 1 >= v.size()) throw std::runtime_error(s + " needs a value");
        return v[++i];
      };
      if (s == "--out") a.out = next();
      else if (s == "--frames") a.frames = next();
      else if (s == "--scales") a.scales = next();
      else if (s == "--modes") a.modes = next();
      else if (s == "--widths") a.widths = next();
      else if (s == "--tolerances") a.tolerances = next();
      else if (s == "--threads") a.threads = std::stoi(next());
      else if (s == "--slots") a.slots = std::stoi(next());
      else if (s == "--sustain") a.sustain = std::stoi(next());
      else if (s == "--samples") a.samples = std::stoi(next());
      else if (s == "--backend") a.backend = next();
      else if (s == "--entity") a.entity = true;
      else if (!s.empty() && s[0] == '-') throw std::runtime_error("unknown option " + s);
      else a.files.push_back(s);
    }
    if (cmd == "check") return cmd_check(a);
    if (cmd == "replay") return cmd_replay(a);
    throw std::runtime_error("unknown command " + cmd);
  } catch (const std::exception& e) {
    // Messages name no path: the tool's own, and read_input's, which names inputs by position.
    std::fprintf(stderr, "pld-tier0-gpu: stopped (%s)\n", e.what());
    return 2;
  }
}
