// tier0n-fxp-diff (spikes/tier0n/fxp): how far the fixed-point rule moves Tier 0's output from production's,
// and what it costs on the CPU.
//
//   tier0n-fxp-diff diff FILE.pdl [--frames LIST|--every N] [--scales LIST] [--bits F] [--float-setup]
//                   [--threads T] [--repeat R]
//       per frame and scale: production's builder and FXP's, each resolved by production's CPU mirror. Prints
//       one JSON line: mask samples that differ in MASK commands present in both (same wide tile, same command
//       word) out of all their samples; 3D-position bits that differ in matching ALPHA commands; wide tiles
//       whose command lists differ; pixels whose overlay (colour, alpha, b_s) differs; pixels whose b_s differs;
//       the largest colour difference in 8-bit codes (premultiplied overlay, each side floor(v 255 + 0.5));
//       and the builders' median times over R interleaved repeats.
//   tier0n-fxp-diff pattern [--bits F]
//       the standard 64-sample pattern before and after snapping: rows, columns and 8 x 8 cells each holding
//       one sample, the 3D positions' coordinates, and production's single-edge error measure of both.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "tier0n/fxp.h"

using namespace palladion;
using namespace palladion::render::tier0;

namespace {

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
double median(std::vector<double> v) {
  std::sort(v.begin(), v.end());
  return v.empty() ? 0 : v[v.size() / 2];
}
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
int code(float v) { return int(std::floor(std::min(1.f, std::max(0.f, v)) * 255.f + 0.5f)); }

// The commands that reach pixel (x, y), each as op:paint:coverage (MASK: samples of 64; ALPHA: byte of 255; FILL).
std::string pixel_story(const StripBuffer& b, int x, int y) {
  const int tx = x / b.wide_w, ty = y / kTileRows, lx = x % b.wide_w, ly = y % kTileRows;
  const uint32_t* tw = &b.tiles[kTileWords * (size_t(ty) * size_t(b.tiles_x) + size_t(tx))];
  std::string out = "complex4 " + std::to_string((tw[3] >> (lx / 4)) & 1) + ":";
  for (uint32_t i = 0; i < tw[1]; ++i) {
    uint32_t w0 = b.commands[2 * (tw[0] + i)], off = b.commands[2 * (tw[0] + i) + 1];
    uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63;
    if (uint32_t(lx) < x0 || uint32_t(lx) > x1) continue;
    uint32_t col = uint32_t(lx) - x0;
    char buf[64];
    if (op == kOpMask) {
      const uint32_t* m = &b.data[size_t(tw[2]) + off + (col * 4 + uint32_t(ly)) * 2];
      std::snprintf(buf, sizeof buf, " M%u:%d", w0 >> 16, __builtin_popcount(m[0]) + __builtin_popcount(m[1]));
    } else if (op == kOpAlpha) {
      uint32_t aw = b.data[size_t(tw[2]) + off + col * 2];
      std::snprintf(buf, sizeof buf, " A%u:%u", w0 >> 16, (aw >> (8 * ly)) & 255);
    } else {
      std::snprintf(buf, sizeof buf, " F%u", w0 >> 16);
    }
    out += buf;
  }
  return out;
}

struct Diff {
  uint64_t mask_samples = 0, mask_diff = 0, alpha_bits = 0, alpha_bits_diff = 0, alpha_bytes_diff = 0;
  uint64_t tiles = 0, tiles_diff = 0, pixels = 0, px_diff = 0, bs_diff = 0;
  int max_code = 0;
  std::string worst;  // the worst pixel's commands, production then FXP
};

void compare(const StripBuffer& e, const StripBuffer& a, const Overlay& oe, const Overlay& oa, Diff& d) {
  const size_t nt = size_t(e.tiles_x) * size_t(e.tiles_y);
  d.tiles += nt;
  for (size_t t = 0; t < nt; ++t) {
    const uint32_t* te = &e.tiles[kTileWords * t];
    const uint32_t* ta = &a.tiles[kTileWords * t];
    bool same = te[1] == ta[1] && te[3] == ta[3];
    for (uint32_t i = 0; same && i < te[1]; ++i) same = e.commands[2 * (te[0] + i)] == a.commands[2 * (ta[0] + i)];
    if (!same) {
      ++d.tiles_diff;
      continue;
    }
    for (uint32_t i = 0; i < te[1]; ++i) {
      uint32_t w0 = e.commands[2 * (te[0] + i)];
      uint32_t op = w0 & 15, ncol = ((w0 >> 10) & 63) - ((w0 >> 4) & 63) + 1;
      const uint32_t* de = &e.data[size_t(te[2]) + e.commands[2 * (te[0] + i) + 1]];
      const uint32_t* da = &a.data[size_t(ta[2]) + a.commands[2 * (ta[0] + i) + 1]];
      if (op == kOpMask) {
        for (uint32_t k = 0; k < ncol * 8; ++k) {
          d.mask_samples += 32;
          d.mask_diff += uint64_t(__builtin_popcount(de[k] ^ da[k]));
        }
      } else if (op == kOpAlpha) {
        for (uint32_t c = 0; c < ncol; ++c) {
          d.alpha_bits += 16;
          d.alpha_bits_diff += uint64_t(__builtin_popcount(de[2 * c + 1] ^ da[2 * c + 1]));
          for (int r = 0; r < 4; ++r) d.alpha_bytes_diff += ((de[2 * c] >> (8 * r)) & 255) != ((da[2 * c] >> (8 * r)) & 255);
        }
      }
    }
  }
  const size_t n = size_t(oe.width) * size_t(oe.height);
  d.pixels += n;
  for (size_t p = 0; p < n; ++p) {
    const bool c = std::memcmp(&oe.rgba[4 * p], &oa.rgba[4 * p], 16) != 0;
    const bool b = std::memcmp(&oe.alpha_at[4 * p], &oa.alpha_at[4 * p], 16) != 0;
    d.px_diff += c || b;
    d.bs_diff += b;
    if (c)
      for (int k = 0; k < 4; ++k) {
        int dc = std::abs(code(oe.rgba[4 * p + k]) - code(oa.rgba[4 * p + k]));
        if (dc > d.max_code) {
          d.max_code = dc;
          const int x = int(p % size_t(oe.width)), y = int(p / size_t(oe.width));
          d.worst = "(" + std::to_string(x) + "," + std::to_string(y) + ") prod [" + pixel_story(e, x, y) + "] fxp [" +
                    pixel_story(a, x, y) + "]";
        }
      }
  }
}

int cmd_diff(int argc, char** argv) {
  std::string file, frames, scales = "1";
  int every = 0, bits = 8, threads = 0, repeat = 1;
  bool fsetup = false;
  for (int i = 2; i < argc; ++i) {
    std::string s = argv[i];
    auto next = [&]() { return std::string(argv[++i]); };
    if (s == "--frames") frames = next();
    else if (s == "--every") every = std::stoi(next());
    else if (s == "--scales") scales = next();
    else if (s == "--bits") bits = std::stoi(next());
    else if (s == "--threads") threads = std::stoi(next());
    else if (s == "--repeat") repeat = std::stoi(next());
    else if (s == "--float-setup") fsetup = true;
    else file = s;
  }
  perf::pdl::File f = perf::pdl::read(file);
  std::vector<uint32_t> fr;
  if (!frames.empty())
    for (auto& x : split(frames)) fr.push_back(uint32_t(std::stoul(x)));
  else
    for (uint32_t k = 0; k < f.frame_count; k += uint32_t(std::max(1, every))) fr.push_back(k);
  if (std::getenv("TIER0N_FXP_DIAG")) tier0n::fxp::set_diagnostics(true);
  ThreadPool pool(threads);
  StripBuilder prod(pool);
  tier0n::fxp::FxpBuilder fxp(pool);
  const std::string name = file.substr(file.find_last_of('/') + 1);
  for (auto& sc : split(scales)) {
    const float scale = std::stof(sc);
    Diff d;
    std::vector<double> tp, tf;
    const uint64_t ties0 = tier0n::fxp::ties_seen(), tested0 = tier0n::fxp::samples_tested(), pieces0 = tier0n::fxp::pieces_made();
    for (uint32_t k : fr) {
      DisplayList dl = perf::pdl::frame(f, k, scale);
      StripBuffer se, sa;
      for (int r = 0; r < std::max(1, repeat); ++r) {  // interleaved, order alternating
        for (int arm = 0; arm < 2; ++arm) {
          const bool p = (arm == 0) == (r % 2 == 0);
          double t0 = now_ms();
          if (p) prod.build(dl, Config{}, se);
          else fxp.build(dl, Config{}, sa, bits, fsetup);
          (p ? tp : tf).push_back(now_ms() - t0);
        }
      }
      Overlay oe, oa;
      resolve(se, pool, oe);
      resolve(sa, pool, oa);
      compare(se, sa, oe, oa, d);
    }
    std::printf(
        "{\"workload\": \"%s\", \"scale\": %s, \"frames\": %zu, \"bits\": %d, \"float_setup\": %s, \"threads\": %d, \"mask_samples\": %llu, "
        "\"mask_samples_differing\": %llu, \"mask_fraction\": %.3e, \"alpha_3d_bits\": %llu, \"alpha_3d_bits_differing\": %llu, "
        "\"alpha_bytes_differing\": %llu, \"wide_tiles\": %llu, \"wide_tiles_structure_differs\": %llu, \"pixels\": %llu, "
        "\"pixels_differing\": %llu, \"pixel_fraction\": %.3e, \"bs_pixels_differing\": %llu, \"max_code\": %d, "
        "\"prod_ms\": %.3f, \"fxp_ms\": %.3f, \"fxp_tie_samples\": %llu, \"fxp_tested_samples\": %llu, \"pieces_per_frame\": %.0f, \"worst\": \"%s\"}\n",
        name.c_str(), sc.c_str(), fr.size(), bits, fsetup ? "true" : "false", pool.size(), (unsigned long long)d.mask_samples,
        (unsigned long long)d.mask_diff, d.mask_samples ? double(d.mask_diff) / double(d.mask_samples) : 0.0,
        (unsigned long long)d.alpha_bits, (unsigned long long)d.alpha_bits_diff, (unsigned long long)d.alpha_bytes_diff,
        (unsigned long long)d.tiles, (unsigned long long)d.tiles_diff, (unsigned long long)d.pixels,
        (unsigned long long)d.px_diff, double(d.px_diff) / double(d.pixels), (unsigned long long)d.bs_diff, d.max_code,
        median(tp), median(tf), (unsigned long long)((tier0n::fxp::ties_seen() - ties0) / uint64_t(std::max(1, repeat))),
        (unsigned long long)((tier0n::fxp::samples_tested() - tested0) / uint64_t(std::max(1, repeat))),
        double(tier0n::fxp::pieces_made() - pieces0) / double(std::max(1, repeat)) / double(fr.size()), d.worst.c_str());
    std::fflush(stdout);
  }
  return 0;
}

int cmd_pattern(int argc, char** argv) {
  int bits = 8;
  for (int i = 2; i < argc; ++i)
    if (std::string(argv[i]) == "--bits") bits = std::atoi(argv[++i]);
  const SamplePattern& p = standard_pattern();
  SamplePattern q = p;
  const double s = double(1 << bits);
  for (int k = 0; k < kSamples; ++k) {
    q.x[size_t(k)] = float(std::floor(double(p.x[size_t(k)]) * s) / s);
    q.y[size_t(k)] = float(std::floor(double(p.y[size_t(k)]) * s) / s);
  }
  auto check = [](const SamplePattern& v) {
    int rows = 0, cols = 0, cells = 0;
    bool row[64] = {}, col[64] = {}, cell[64] = {};
    for (int k = 0; k < kSamples; ++k) {
      int r = int(v.y[size_t(k)] * 64), c = int(v.x[size_t(k)] * 64), e = int(v.y[size_t(k)] * 8) * 8 + int(v.x[size_t(k)] * 8);
      rows += !row[r], cols += !col[c], cells += !cell[e];
      row[r] = col[c] = cell[e] = true;
    }
    return std::to_string(rows) + " rows, " + std::to_string(cols) + " columns, " + std::to_string(cells) + " cells";
  };
  double moved = 0;
  for (int k = 0; k < kSamples; ++k)
    moved = std::max(moved, std::max(double(p.x[size_t(k)] - q.x[size_t(k)]), double(p.y[size_t(k)] - q.y[size_t(k)])));
  bool same3d = true;
  for (int b : p.bits) same3d &= p.x[size_t(b)] == q.x[size_t(b)] && p.y[size_t(b)] == q.y[size_t(b)];
  std::printf("standard pattern: %s; single-edge error (T=256) %.5f\n", check(p).c_str(), single_edge_error(p, 256));
  std::printf("snapped to 2^-%d: %s; single-edge error (T=256) %.5f; largest move %.5f px; 3D positions unchanged: %s\n", bits,
              check(q).c_str(), single_edge_error(q, 256), moved, same3d ? "yes" : "no");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc >= 2 && std::string(argv[1]) == "diff") return cmd_diff(argc, argv);
    if (argc >= 2 && std::string(argv[1]) == "pattern") return cmd_pattern(argc, argv);
    std::fprintf(stderr, "usage: tier0n-fxp-diff diff FILE.pdl [options] | pattern [--bits F]\n");
    return 2;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-fxp-diff: %s\n", e.what());
    return 2;
  }
}
