// What the compose kernels do for each pixel of a step, counted on its records: FILE.wire or FILE.draws, at 1080p and 4K.
// And how many tiles without an edge are smooth enough to be painted at every second or fourth pixel, and straight between.
// And the runs of draws that cover a tile, between two edges or borders of groups: how many, and how long.
// By list (edged, few, many; streams.h), and in each the simple and the complex pixels: how many pixels there are, and
// for one of them on average
//   walked    the entries of its tile's record
//   drawn     the draws that reach it, which are painted, and of these those by kind of paint (images as pictures)
//   shown     of those, what is left after the last one at the bottom level, or at its own, that hides all before it
//   groups    levels begun, and of these those in which nothing reaches the pixel (`idle`)
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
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

void count(const std::string& name, const std::shared_ptr<const scene::FrameDescription>& frame, int w, int h, const CpuResources& resources) {
  CpuExecutor by(8);
  CpuFrame records(frame, w, h, resources, kCurveTolerance, Keys::Skip);
  records.sizes(0, by);
  const CpuStep& step = records.prepared(0);
  const TileLists lists = tile_lists(step);
  std::vector<uint32_t> table(stream_bytes(lists, step).paints / 4), words(stream_bytes(lists, step).words / 4), tiles(stream_bytes(lists, step).tiles / 4);
  write_streams(lists, step, std::as_writable_bytes(std::span(tiles)), std::as_writable_bytes(std::span(words)), std::as_writable_bytes(std::span(table)));
  const Cells cells = cells_of(step.view(), step.paints(), {true, false, 0});
  const auto apart = [&](uint32_t tile, uint32_t every) {  // the most that a pixel of the tile is off, of 65535
    const uint32_t tx = (uint32_t(w) + 15) / 16, x0 = tile % tx * 16, y0 = tile / tx * 16;
    const uint32_t nx = std::min(16u, uint32_t(w) - x0), ny = std::min(16u, uint32_t(h) - y0);
    float most = 0;
    for (uint32_t c = 0; c < 3; ++c)
      for (uint32_t y = 0; y < ny; ++y)
        for (uint32_t x = 0; x < nx; ++x) {
          const uint32_t xa = x / every * every, ya = y / every * every, xb = std::min(xa + every, nx - 1), yb = std::min(ya + every, ny - 1);
          const float u = xb > xa ? float(x - xa) / float(xb - xa) : 0, v = yb > ya ? float(y - ya) / float(yb - ya) : 0;
          const auto at = [&](uint32_t i, uint32_t j) { return float(cells.at(x0 + i, y0 + j, c)); };
          const float mean = (1 - v) * ((1 - u) * at(xa, ya) + u * at(xb, ya)) + v * ((1 - u) * at(xa, yb) + u * at(xb, yb));
          most = std::max(most, std::fabs(mean - at(x, y)));
        }
    return most;
  };
  std::printf("%s %dx%d: empty %u, flat %u\n", name.c_str(), w, h, lists.empty.count, lists.flat.count);
  for (const auto& [label, list] : {std::pair{"edged", lists.edged}, {"few", lists.few}, {"many", lists.many}, {"drawn", lists.drawn}, {"lit", lists.lit}, {"brush", lists.brush}, {"creased", lists.creased}}) {
    Count of[2];
    uint64_t covered = 0, smooth[2][2]{}, runs = 0, in_runs = 0, in_long = 0, of_all = 0;
    for (uint32_t t = 0; t < list.count; ++t) {
      const uint32_t* r = words.data() + tiles[list.first + 2 * t + 1];
      const uint32_t n = r[0], first = r[1] & 1 ? 10 : 2;
      bool any = false, complex_tile = false;
      for (uint32_t j = 0; j < n; ++j) any |= r[first + j] >> 31 && r[first + j] >> 30 != 3;
      covered += !any;
      for (uint32_t j = 0, length = 0; j <= n; ++j) {
        const bool draws = j < n && r[first + j] >> 30 != 3;
        of_all += draws;
        if (draws && !(r[first + j] >> 31)) ++length;
        else runs += length != 0, in_runs += length, in_long += length >= 4 ? length : 0, length = 0;
      }
      for (uint32_t k : {0, 1}) {
        const float off = any ? 1e9f : apart(tiles[list.first + 2 * t], 2 << k);
        smooth[k][0] += off <= 65535.f / 4092, smooth[k][1] += off <= 65535.f / 1023;
      }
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
          ++c.drawn, ++c.kinds[std::min(what & 15u, PAINT_PICTURE)], c.covers += cover == 1;
          if (hides) at.back().shown = 0;
          ++at.back().shown, ++at.back().drawn;
        }
        c.shown += at.back().shown;
      }
      ++of[0].tiles, of[1].tiles += complex_tile;
    }
    std::printf("  %-6s tiles %u, without an edge %llu; smooth at 2 pixels %llu, at 4 %llu; to a step of ten bits, not a quarter of one, %llu and %llu\n", label, list.count,
                (unsigned long long)covered, (unsigned long long)smooth[0][0], (unsigned long long)smooth[1][0], (unsigned long long)smooth[0][1], (unsigned long long)smooth[1][1]);
    if (list.count)
      std::printf("         runs of draws that cover it: %.2f a tile of %.2f draws each; %.0f%% of its %.2f draws lie in some, %.0f%% in one of four or more\n", double(runs) / list.count,
                  double(in_runs) / double(std::max<uint64_t>(runs, 1)), 100. * double(in_runs) / double(of_all), double(of_all) / list.count, 100. * double(in_long) / double(of_all));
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
