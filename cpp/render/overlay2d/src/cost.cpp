#include "palladion/render/overlay2d/cost.h"

#include <algorithm>
#include <cmath>

namespace palladion::render::overlay2d {

namespace {

TileWork tile_work(const tier0::StripBuffer& s, std::uint32_t tile) {
  TileWork w;
  const std::uint32_t start = s.tiles[std::size_t(tile) * tier0::kTileWords];
  const std::uint32_t count = s.tiles[std::size_t(tile) * tier0::kTileWords + 1];
  w.commands = count;
  for (std::uint32_t k = 0; k < count; ++k) {
    const std::uint32_t w0 = s.commands[2 * std::size_t(start + k)];
    const std::uint32_t op = w0 & 15u, x0 = (w0 >> 4) & 63u, x1 = (w0 >> 10) & 63u;
    const std::uint64_t cols = x1 >= x0 ? x1 - x0 + 1 : 0;
    if (op == tier0::kOpMask) w.data_words += cols * tier0::kTileRows * 2;
    else if (op == tier0::kOpAlpha) w.data_words += cols * 2;
  }
  return w;
}

ListWork list_work(const tier0::StripBuffer& s, const std::vector<std::uint32_t>& list) {
  ListWork l;
  l.tiles = std::uint32_t(list.size());
  for (std::uint32_t t : list) {
    const TileWork w = tile_work(s, t);
    l.heaviest.commands = std::max(l.heaviest.commands, w.commands);
    l.heaviest.data_words = std::max(l.heaviest.data_words, w.data_words);
  }
  return l;
}

}  // namespace

Work work_of(const tier0::StripBuffer& s) {
  Work w;
  w.tiles_per_group = std::max(1, 64 / std::max(1, s.wide_w));
  w.simple = list_work(s, s.simple);
  w.complex = list_work(s, s.complex);
  return w;
}

double cost_ns(const Coefficients& c, const ListWork& l, std::uint32_t tiles, bool complex) {
  const int k = complex ? 1 : 0;
  const double per = c.per_tile_ns[k] + c.per_command_ns[k] * double(l.heaviest.commands) +
                     c.per_data_word_ns[k] * double(l.heaviest.data_words);
  return c.fixed_ns + per * double(tiles);
}

CutPlan cut(const ListWork& l, std::uint32_t tpg, Cut how, const Coefficients& c, bool complex, double bound_ns) {
  CutPlan p;
  if (l.tiles == 0) return p;
  tpg = std::max<std::uint32_t>(1, tpg);
  std::uint64_t step = l.tiles;
  if (how == Cut::Finest) {
    step = tpg;
  } else if (how == Cut::Bound) {
    if (cost_ns(c, l, std::min(tpg, l.tiles), complex) > bound_ns) {
      p.error = std::string("the overlay resolve's ") + (complex ? "complex" : "simple") +
                " dispatch is estimated over the bound on one dispatch at its finest chunk (" +
                std::to_string(std::min(tpg, l.tiles)) + " tiles)";
      return p;
    }
    const double per = cost_ns(c, l, 1, complex) - c.fixed_ns;
    std::uint64_t fit = per > 0 ? std::uint64_t(std::floor((bound_ns - c.fixed_ns) / per)) : l.tiles;
    fit = std::max<std::uint64_t>(tpg, fit / tpg * tpg);
    step = std::min<std::uint64_t>(fit, l.tiles);
  }
  for (std::uint64_t first = 0; first < l.tiles; first += step)
    p.ranges.push_back({std::uint32_t(first), std::uint32_t(std::min<std::uint64_t>(step, l.tiles - first))});
  return p;
}

Grid grid(std::uint32_t tiles, std::uint32_t tpg) {
  const std::uint32_t groups = (tiles + tpg - 1) / tpg;
  return {std::min(groups, 65535u), (groups + 65534u) / 65535u};
}

}  // namespace palladion::render::overlay2d
