// What the compose kernels do for each pixel of a step, counted on its records: FILE.wire or FILE.draws, at 1080p and 4K.
// By list (edged, few, many; streams.h), and in each the simple and the complex pixels: how many pixels there are, and
// for one of them on average
//   walked    the entries of its tile's record
//   drawn     the draws that reach it, which are painted, and of these those by kind of paint
//   shown     of those, what is left after the last one at the bottom level, or at its own, that hides all before it
//   groups    levels begun, and of these those in which nothing reaches the pixel (`idle`)
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "draws_file.h"
#include "palladion/render/coverage2d/streams.h"
#include "wire_file.h"

namespace {
using namespace palladion;
using namespace render::coverage2d;
constexpr uint32_t kOne = 1u << 24;

struct Count {
  uint64_t tiles = 0, pixels = 0, walked = 0, drawn = 0, shown = 0, groups = 0, idle = 0, kinds[4]{}, covers = 0;
};

void runs(const TileList&, const char*, const Paints&, const std::vector<uint32_t>&, const std::vector<uint32_t>&, int);
void count(const std::string& name, const std::shared_ptr<const scene::FrameDescription>& frame, int w, int h, const CpuResources& resources) {
  CpuExecutor by(8);
  CpuFrame records(frame, w, h, resources, .05f, Keys::Skip);
  records.sizes(0, by);
  const CpuStep& step = records.prepared(0);
  const TileLists lists = tile_lists(step);
  std::vector<uint32_t> table(stream_bytes(lists, step).paints / 4), words(stream_bytes(lists, step).words / 4), tiles(stream_bytes(lists, step).tiles / 4);
  write_streams(lists, step, std::as_writable_bytes(std::span(tiles)), std::as_writable_bytes(std::span(words)), std::as_writable_bytes(std::span(table)));
  std::printf("%s %dx%d: empty %u, flat %u\n", name.c_str(), w, h, lists.empty.count, lists.flat.count);
  for (const auto& [label, list] : {std::pair{"edged", lists.edged}, {"few", lists.few}, {"many", lists.many}}) runs(list, label, step.paints(), words, tiles, w);
  for (const auto& [label, list] : {std::pair{"edged", lists.edged}, {"few", lists.few}, {"many", lists.many}}) {
    Count of[2];
    uint64_t covered = 0;
    for (uint32_t t = 0; t < list.count; ++t) {
      const uint32_t* r = words.data() + tiles[list.first + 2 * t + 1];
      const uint32_t n = r[0], first = r[1] & 1 ? 10 : 2;
      bool any = false, complex_tile = false;
      for (uint32_t j = 0; j < n; ++j) any |= r[first + j] >> 31 && r[first + j] >> 30 != 3;
      covered += !any;
      for (uint32_t q = 0; q < 256; ++q) {
        const uint32_t pair = q >> 5, bit = q & 31;
        const bool complex = r[1] & 1 && r[2 + pair] >> bit & 1;
        complex_tile |= complex;
        Count& c = of[complex];
        ++c.pixels;
        c.walked += n;
        struct Level { uint32_t shown = 0, drawn = 0; bool mask = false; };
        std::vector<Level> at(1);
        uint32_t edged = 0;
        for (uint32_t j = 0; j < n; ++j) {
          const uint32_t e = r[first + j];
          if (e >> 30 == 3) {
            const uint32_t kind = e >> 28 & 3;
            if (kind != 2) {
              at.push_back({0, 0, kind == 1});
              ++c.groups;
              continue;
            }
            uint32_t shown = 0, drawn = 0;
            const auto pop = [&] { shown += at.back().shown; drawn += at.back().drawn; at.pop_back(); };
            if (at.back().mask) pop();
            const bool nothing = !at.back().drawn;
            pop();
            c.idle += nothing;
            at.back().shown += nothing ? 0 : shown;
            at.back().drawn += drawn;
            continue;
          }
          uint32_t cover = 2;  // wholly
          if (e >> 31) {
            const uint32_t chunk = r[first + n + 8 * edged++ + pair];
            if (!chunk) continue;
            const uint32_t touched = r[chunk] >> 16 | (r[chunk + 1] & 0xffff0000u), in = (r[chunk] & 0xffff) | r[chunk + 1] << 16;
            cover = touched >> bit & 1 ? 1 : in >> bit & 1 ? 2 : 0;
          }
          if (!cover) continue;
          const uint32_t* row = table.data() + PAINT_WORDS * size_t(e & 0x3fffffff);
          const uint32_t what = row[PAINT_WHAT];
          const bool hides = cover == 2 && PAINT_BLEND(what) == BLEND_NORMAL && ((what & 15) == PAINT_SOLID ? row[3] == kOne : (what & PAINT_OPAQUE) != 0);
          ++c.drawn, ++c.kinds[what & 3], c.covers += cover == 1;
          if (hides) at.back().shown = 0;
          ++at.back().shown, ++at.back().drawn;
        }
        c.shown += at.back().shown;
      }
      ++of[0].tiles, of[1].tiles += complex_tile;
    }
    for (int k : {0, 1}) {
      const Count& c = of[k];
      if (!c.pixels) continue;
      const auto per = [&](uint64_t v) { return double(v) / double(c.pixels); };
      std::printf("  %-6s %-8s tiles %6llu pixels %8llu walked %6.1f drawn %5.2f (solid %.2f linear %.2f radial %.2f picture %.2f; at edges %.2f) shown %5.2f groups %.2f idle %.2f",
                  label, k ? "complex" : "simple", (unsigned long long)c.tiles, (unsigned long long)c.pixels, per(c.walked), per(c.drawn), per(c.kinds[0]),
                  per(c.kinds[1]), per(c.kinds[2]), per(c.kinds[3]), per(c.covers), per(c.shown), per(c.groups), per(c.idle));
      if (!k) std::printf("; tiles without an edge %llu", (unsigned long long)covered);
      std::printf("\n");
    }
  }
}
// Runs of smooth draws that cover their tile: what a tile's 4 x 4 nodes and a cubic through them would save.
struct RunCount {
  double pixels = 0, drawn = 0, solid = 0, smooth[3]{}, runs[3]{}, in[3]{}, other[3]{}, trips[3]{}, pairs = 0, plus = 0, blends = 0;
  double worst = 0;
  std::array<uint64_t, 8> errors{};
  std::array<double, 8> mode{}, pics{};
};
double cubic(const std::array<double, 16>& f, int x, int y) {
  const auto weights = [](int at) {
    const double t = at / 5.0;
    return std::array{(1 - t) * (2 - t) * (3 - t) / 6, t * (2 - t) * (3 - t) / 2, t * (t - 1) * (3 - t) / 2, t * (t - 1) * (t - 2) / 6};
  };
  const auto a = weights(x), b = weights(y);
  double r = 0;
  for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) r += b[j] * a[i] * f[4 * j + i];
  return r;
}
void runs(const TileList& list, const char* label, const Paints& paints, const std::vector<uint32_t>& words, const std::vector<uint32_t>& tiles, int w) {
  RunCount c;
  constexpr double kBounds[3] = {1. / 1024, 1. / 4096, 1. / 16384};
  const uint32_t columns = (uint32_t(w) + 15) / 16;
  std::unordered_map<uint64_t, double> known;
  for (uint32_t t = 0; t < list.count; ++t) {
    const uint32_t tile = tiles[list.first + 2 * t];
    const uint32_t* r = words.data() + tiles[list.first + 2 * t + 1];
    const uint32_t n = r[0], first = r[1] & 1 ? 10 : 2;
    const int x0 = int(tile % columns) * 16, y0 = int(tile / columns) * 16;
    c.pixels += 1;
    struct Run { uint32_t n = 0; } run[3];
    double pre[3]{}, rest[3]{}, laid[3]{};
    std::vector<uint32_t> held[3];
    const auto close = [&](int k) {
      if (held[k].size() >= 3) {
        c.runs[k] += 1, c.in[k] += held[k].size(), pre[k] += held[k].size(), laid[k] += 1;
        if (k == 1) {  // how far is the whole run from its pixels?
          const auto run_at = [&](int x, int y) {
            C4 v{};
            for (uint32_t d : held[k]) v = blend(paints[d].blend(), v, colour_at(paints[d], paints, x, y));
            return v;
          };
          std::array<std::array<double, 16>, 4> f;
          for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) { const C4 v = run_at(x0 + 5 * i, y0 + 5 * j); for (int z = 0; z < 4; ++z) f[z][4 * j + i] = v[z] * 0x1p-24; }
          double e = 0;
          for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) { const C4 v = run_at(x0 + x, y0 + y); for (int z = 0; z < 4; ++z) e = std::max(e, std::abs(v[z] * 0x1p-24 - cubic(f[z], x, y))); }
          c.worst = std::max(c.worst, e);
          int b = 0;
          while (b < 7 && e > 1. / (32768 >> b)) ++b;
          ++c.errors[b];
        }
      } else {
        rest[k] += held[k].size();
      }
      held[k].clear();
    };
    for (uint32_t j = 0; j < n; ++j) {
      const uint32_t e = r[first + j];
      if (e >> 30 == 3) {
        for (int k = 0; k < 3; ++k) close(k);
        continue;
      }
      const uint32_t d = e & 0x3fffffff;
      const Paint& p = paints[d];
      if (e >> 31) {
        for (int k = 0; k < 3; ++k) close(k), rest[k] += 1;
        c.drawn += 1;
        continue;
      }
      c.drawn += 1;
      const bool normal = p.blend() == BLEND_NORMAL || p.blend() == BLEND_SCREEN || p.blend() == BLEND_MULTIPLY || p.blend() == BLEND_PLUS;
      c.mode[p.blend()] += 1, c.pics[p.blend()] += p.kind() == PAINT_PICTURE;
      if (!normal) p.blend() == BLEND_PLUS ? c.plus += 1 : c.blends += 1;
      double error = 0;
      if (p.kind() == PAINT_SOLID) c.solid += 1;
      else {
        std::array<std::array<double, 16>, 4> f;
        for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) { const C4 v = colour_at(p, paints, x0 + 5 * i, y0 + 5 * j); for (int z = 0; z < 4; ++z) f[z][4 * j + i] = v[z] * 0x1p-24; }
        for (int y = 0; y < 16; y += 1) for (int x = y & 1; x < 16; x += 2) { const C4 v = colour_at(p, paints, x0 + x, y0 + y); for (int z = 0; z < 4; ++z) error = std::max(error, std::abs(v[z] * 0x1p-24 - cubic(f[z], x, y))); }
      }
      for (int k = 0; k < 3; ++k) {
        const bool smooth = error <= kBounds[k];
        c.smooth[k] += smooth;
        if (smooth && normal) held[k].push_back(d);
        else close(k), rest[k] += 1;
      }
    }
    for (int k = 0; k < 3; ++k) {
      close(k);
      c.other[k] += rest[k];
      c.trips[k] += std::ceil(pre[k] / 16) + rest[k] + .4 * laid[k];
    }
  }
  if (!c.pixels) return;
  std::printf("  runs %-6s tiles %6.0f: draws a tile %5.2f (solid %.2f, plus %.2f, other blends %.2f)\n", label, c.pixels, c.drawn / c.pixels, c.solid / c.pixels, c.plus / c.pixels, c.blends / c.pixels);
  std::printf("    covering, by blend (pictures):");
  for (int k = 0; k < 8; ++k) std::printf(" %.2f (%.2f)", c.mode[k] / c.pixels, c.pics[k] / c.pixels);
  std::printf("\n");
  for (int k = 0; k < 3; ++k)
    std::printf("    within 1/%-5.0f: smooth %5.2f, in runs of 3 or more %5.2f, runs %.2f, others %5.2f; about %5.2f draws' work\n", 1 / kBounds[k], c.smooth[k] / c.pixels, c.in[k] / c.pixels,
                c.runs[k] / c.pixels, c.other[k] / c.pixels, c.trips[k] / c.pixels);
  std::printf("    whole runs' errors, up to 2^-15 .. 2^-8, more:");
  for (const uint64_t e : c.errors) std::printf(" %llu", (unsigned long long)e);
  std::printf("; worst %.5f\n", c.worst);
}
}  // namespace

int main(int argc, char** argv) try {
  for (int a = 1; a < argc; ++a)
    for (const int h : {1080, 2160}) {
      const std::string file = argv[a], name = file.substr(file.rfind('/') + 1);
      if (file.ends_with(".wire")) {
        const auto wire = testing::read_wire(file);
        count(name, wire.frame, wire.width(h), h, wire.resources());
      } else {
        count(name, testing::read_draws(file, h * 16 / 9, h), h * 16 / 9, h, [](const ir::Hash&) { return std::span<const uint8_t>{}; });
      }
    }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
