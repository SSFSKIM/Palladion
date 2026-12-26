#include "rays.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>

namespace palladion::reference {
namespace {

constexpr int kSide = 32;  // pixels along a side of what is drawn at once

double part_of(double v) { return v - std::floor(v); }

// The lens's `k`th place in the `moment`th of the shutter's moments: evenly spread in each, and beside those of the others.
P2 place(int k, int moment) {
  constexpr double kPlastic = 1.32471795724474602596;  // x^3 = x + 1: pairs of numbers whose multiples lie evenly
  const double u = part_of(0.5 + (k + 1) / kPlastic + moment * 0.61803398874989484820), v = part_of(0.5 + (k + 1) / (kPlastic * kPlastic) + moment * 0.41421356237309504880);
  // There and back from the middle to the rim, so that what is at one end of the row goes on at the other.
  const double r = std::sqrt(1 - std::fabs(2 * u - 1)), a = 2 * std::numbers::pi * v;
  return {r * std::cos(a), r * std::sin(a)};
}

}  // namespace

Rays::Rays(const World& world, const std::vector<std::vector<std::size_t>>& drawings, std::vector<std::optional<Slant::Sheet>> sheets)
    : world_(world), sheets_(std::move(sheets)) {
  std::vector<std::shared_ptr<const area::Ready>> pictures;
  const auto add = [&](std::size_t layer, std::size_t drawing, std::size_t first) {
    const Plane& plane = sheets_[layer]->plane;
    for (const Slant::Disc disc : {Slant::Disc::Sloped, Slant::Disc::Largest, Slant::Disc::Least}) {
      if (disc != Slant::Disc::Sloped && (!world.layers[layer].plane || !(plane.lens > 0) || !std::isfinite(plane.most))) continue;
      pieces_.push_back({layer, drawing, first, disc});
      pictures.push_back(sheets_[layer]->picture);
    }
  };
  for (std::size_t d = 0; d < drawings.size(); ++d)
    for (const std::size_t k : drawings[d])
      if (sheets_[k]) add(k, d, drawings[d].front());
  for (std::size_t k = 0; k < world.layers.size(); ++k)
    if (sheets_[k] && !world.layers[k].leans()) add(k, kNone, k);
  ready_ = std::make_shared<const area::Ready>(std::move(pictures));
}

std::vector<double> Rays::light(const Order& order, const std::vector<std::optional<Stance>>& stances, double s, int moment, int moments,
                                const std::vector<Pixel>& pixels, const std::array<double, 3>& behind, int halved, int more, bool first, int threads, int across) const {
  const std::size_t layers = world_.layers.size();
  const int width = world_.width, height = world_.height;
  const std::size_t to_row = std::size_t(width) * std::size_t(across);  // of `pixels`
  std::vector<double> out(pixels.size() * 3 * kParts, 0);
  // Each layer's own stance now, and of one on no plane how it lies on the frame and by how much the lens moves it.
  struct Lies {
    std::optional<Stance> own, first;
    std::array<double, 6> flat{};
    double radius = 0, large = 0;
  };
  std::vector<Lies> lies(pieces_.size());
  double focus = 1;
  for (const Piece& p : pieces_)
    if (p.drawing != kNone) focus = world_.layers[p.first].plane->focus;
  std::vector<bool> asked(layers, false);  // of those on no plane: whether any pixel has the ray meet it
  for (const Pixel& p : pixels)
    for (const std::size_t u : p.passed) asked[order.upright(u)] = true;
  for (std::size_t n = 0; n < pieces_.size(); ++n) {
    const Piece& p = pieces_[n];
    const WorldLayer& layer = world_.layers[p.layer];
    if (p.drawing == kNone && !asked[p.layer]) continue;
    if (layer.plane) {
      lies[n].own = stances[p.layer] ? stances[p.layer] : Stance::at(sheets_[p.layer]->plane, s);
      lies[n].first = p.drawing == kNone ? lies[n].own : stances[p.first];
      if (!lies[n].own || !lies[n].own->from || !lies[n].first) lies[n].own = std::nullopt;
      if (lies[n].own) lies[n].large = Slant::largest(sheets_[p.layer]->plane, *lies[n].own, width, height);
      continue;
    }
    lies[n].flat = seen_at(layer, s);
    for (std::size_t u = 0; u < order.uprights(); ++u)
      if (order.upright(u) == p.layer) lies[n].radius = (order.nearness_of(u) > 1 / focus ? -0.5 : 0.5) * layer.blur;
    lies[n].large = std::max(std::hypot(lies[n].flat[0], lies[n].flat[1]), std::hypot(lies[n].flat[2], lies[n].flat[3]));
  }
  // How many places of the lens each takes: those that lie no farther apart on the frame than what they are to tell.
  std::vector<int> many(pixels.size());
  int most = 0;
  for (std::size_t k = 0; k < pixels.size(); ++k) {
    const P2 q{(double(pixels[k].at % to_row) + 0.5) / across, (double(pixels[k].at / to_row) + 0.5) / across};
    double wide = 0;
    for (std::size_t n = 0; n < pieces_.size(); ++n) {
      if (pieces_[n].drawing != kNone && lies[n].first && !(pixels[k].of[layers + pieces_[n].drawing] == Shown{}))
        wide = std::max(wide, std::min(std::fabs(at(lies[n].first->radius, q)) + 0.71 * lies[n].first->steep(), lies[n].first->most));
      else if (pieces_[n].drawing == kNone)
        wide = std::max(wide, std::fabs(lies[n].radius));
    }
    const double places = 20 * (1 + wide) * (1 + wide);
    many[k] = wide < 1e-9 ? 1 : (kParts * std::max(1, int(std::ceil(std::min(places, 4096.0) / moments / kParts)))) << more;  // one after another a part
    most = std::max(most, first && many[k] > 1 ? many[k] / kParts : many[k]);
  }
  // Those in one square of the frame are drawn at once.
  struct Square {
    std::size_t x, y;                    // of them, by its side
    std::vector<std::size_t> inside;     // by place in `pixels`
    std::vector<std::int32_t> which = std::vector<std::int32_t>(std::size_t(kSide) * kSide, -1);  // and by place in it
  };
  std::map<std::pair<std::size_t, std::size_t>, Square> squares;
  for (std::size_t k = 0; k < pixels.size(); ++k) {
    const std::size_t x = pixels[k].at % to_row, y = pixels[k].at / to_row;
    Square& in = squares.try_emplace({y / kSide, x / kSide}, Square{x / kSide, y / kSide, {}}).first->second;
    in.inside.push_back(k), in.which[y % kSide * kSide + x % kSide] = std::int32_t(k);
  }
  std::vector<const Square*> list;
  for (const auto& [place, square] : squares) list.push_back(&square);
  static thread_local const Square* drawn = nullptr;  // by this thread now

  const auto cells_of = [&](P2 w) {
    auto stack = std::make_shared<area::Stack>();
    std::vector<std::pair<std::size_t, Row>> near;  // of the drawings in sight
    std::vector<Row> nearness(pieces_.size());
    for (std::size_t n = 0; n < pieces_.size(); ++n) {
      const Piece& p = pieces_[n];
      const Lies& at = lies[n];
      const Slant::Sheet& sheet = *sheets_[p.layer];
      area::Stack::Sheet& to = stack->sheets.emplace_back();
      const bool none = world_.layers[p.layer].plane ? !at.own : !asked[p.layer];
      if (none || (p.disc != Slant::Disc::Sloped && w.x == 0 && w.y == 0)) {
        to.lay = [](std::vector<P2>& q) { q.clear(); };
        continue;
      }
      if (world_.layers[p.layer].plane) {
        to = Slant::on_frame(sheet, *at.own, *at.first, at.large, w, p.disc);
        nearness[n] = *to.nearness;
        // All that lies in one plane has one distance.
        if (p.drawing != kNone && std::none_of(near.begin(), near.end(), [&](const auto& had) { return had.first == p.drawing && had.second == nearness[n]; })) near.push_back({p.drawing, nearness[n]});
        continue;
      }
      const auto& m = at.flat;
      const Nine forth{m[0], m[2], m[4] + w.x * at.radius, m[1], m[3], m[5] + w.y * at.radius, 0, 0, 1};
      const auto back = inverse(forth);
      if (!back) {
        to.lay = [](std::vector<P2>& q) { q.clear(); };
        continue;
      }
      to.forth = forth, to.back = *back, to.large = std::max(1.0, at.large);
      to.opacity = sheet.opacity, to.brightness = sheet.brightness, to.blend = sheet.blend;
      to.means = sheet.plus ? area::Means::LayerWithPlus : area::Means::Layer;
      to.lay = [forth](std::vector<P2>& q) {
        for (P2& p : q) p = on(forth, p);
      };
    }
    stack->divides = order.divides(near);
    stack->by_ray = [&, nearness](P2 middle, P2 q, const std::vector<area::Stack::Turn>& of) {
      const std::size_t x = std::size_t(middle.x * across) - drawn->x * kSide, y = std::size_t(middle.y * across) - drawn->y * kSide;
      const Pixel& pixel = pixels[std::size_t(drawn->which[y * kSide + x])];
      thread_local std::vector<Shown> is;
      thread_local std::vector<double> distance;
      is = pixel.of;
      distance.assign(is.size() - layers, 0);
      std::fill(is.begin() + std::ptrdiff_t(layers), is.end(), Shown{});
      for (const std::size_t u : pixel.passed) is[order.upright(u)] = {};
      for (std::size_t n = 0; n < pieces_.size(); ++n) {
        const auto& [c, t] = of[n];
        if (c == std::array<double, 3>{0, 0, 0} && t == std::array<double, 3>{1, 1, 1}) continue;
        const Piece& p = pieces_[n];
        if (p.drawing == kNone) {
          if (std::any_of(pixel.passed.begin(), pixel.passed.end(), [&](std::size_t u) { return order.upright(u) == p.layer; })) is[p.layer] = {c, t};
          continue;
        }
        Shown& to = is[layers + p.drawing];
        for (std::size_t k = 0; k < 3; ++k) to.light[k] = c[k] + t[k] * to.light[k], to.through[k] *= t[k];
        distance[p.drawing] = at(nearness[n], q);
      }
      const auto v = order.by_ray(is, distance, behind);
      return Rgba{v[0], v[1], v[2], 1};
    };
    return std::make_unique<area::Cells>(ready_, P2{1.0 / across, 1.0 / across}, area::chord_tolerance(0), area::Means::Layer, 0.5, std::move(stack), 0);
  };

  // A few places of the lens at a time, each square of the frame by itself; and summed in one order whatever the threads do.
  const int batch = threads > 0 ? 2 * threads : 16;
  const auto taken = [&](std::size_t p, int k) { return k < (first && many[p] > 1 ? many[p] / kParts : many[p]); };
  for (int from = 0; from < most; from += batch) {
    const int count = std::min(batch, most - from);
    std::vector<std::unique_ptr<area::Cells>> cells(static_cast<std::size_t>(count));
    std::vector<std::vector<double>> parts(static_cast<std::size_t>(count));
    area::parallel_for(count, threads, [&](int k) {
      cells[std::size_t(k)] = cells_of(place(from + k, moment));
      parts[std::size_t(k)].assign(out.size(), 0);
    });
    const int cells_to = 1 << halved, side = kSide * cells_to;
    area::parallel_for(count * int(list.size()), threads, [&](int task) {
      const std::size_t k = std::size_t(task) / list.size();
      const Square& square = *list[std::size_t(task) % list.size()];
      const std::vector<std::size_t>& inside = square.inside;
      std::vector<std::uint8_t> wanted(std::size_t(side) * std::size_t(side), 0);
      const auto each = [&](std::size_t p, auto&& fn) {
        const std::size_t x = pixels[p].at % to_row - square.x * kSide, y = pixels[p].at / to_row - square.y * kSide, a = std::size_t(cells_to);
        for (std::size_t c = 0; c < a * a; ++c) fn((y * a + c / a) * std::size_t(side) + x * a + c % a);
      };
      bool any = false;
      for (const std::size_t p : inside)
        if (taken(p, from + int(k))) each(p, [&](std::size_t c) { wanted[c] = 1; }), any = true;
      if (!any) return;
      area::Tile tile;
      drawn = &square;
      cells[k]->draw(tile, halved, std::int64_t(square.x) * side, std::int64_t(square.y) * side, side, wanted.data());
      for (const std::size_t p : inside)
        if (taken(p, from + int(k)))
          each(p, [&](std::size_t c) {
            const Rgba& v = tile.v.empty() ? tile.same : tile.v[c];
            const double light[3] = {v.r, v.g, v.b};
            const int part = many[p] == 1 ? 0 : (from + int(k)) / (many[p] / kParts);
            // Of a row of them those at its ends count the least, by which its mean nears the lens's by the square of their number
            // where nothing jumps, and not by the number.
            const int row = std::max(1, many[p] / kParts), at = (from + int(k)) % row;
            const double weight = row == 1 ? 1 : (1 - std::fabs((2.0 * at + 1) / row - 1)) * 2 / (row % 2 == 0 ? 1.0 : 1 + 1.0 / (double(row) * row));
            for (int to = part; to < (many[p] == 1 ? kParts : part + 1); ++to)
              for (std::size_t q = 0; q < 3; ++q)
                parts[k][(p * std::size_t(kParts) + std::size_t(to)) * 3 + q] += weight * light[q] / (double(cells_to) * cells_to * row);
          });
    });
    for (const auto& part : parts)
      for (std::size_t v = 0; v < out.size(); ++v) out[v] += part[v];
  }
  return out;
}

}  // namespace palladion::reference
