#include "palladion/render/view3d/card_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <ranges>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/plane_place.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/shutter.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using Affine = scene::Affine2d;
constexpr double kNearer = 0x1p-20;  // of a depth: more than the raster's rounding of one
constexpr double kPlane = 0x1p-17;   // of a depth: cards no further apart lie in one plane, of matrices in floats
constexpr double kTile = LAYER_TILE;
constexpr std::array<double, 3> kAcross{0, 1000, 4000};  // px

// Where a card lies in a view.
struct Placed {
  Affine to{};       // its space, y up, to the view's pixels
  double depth = 0;  // everywhere on it
  bool parallel = false, seen = false;  // to the picture; between the near and the far plane
};
Affine to_pixels(const std::array<double, 16>& m, U width, U height) {
  const double w = m[15];
  return {m[0] / w * .5 * width, m[1] / w * -.5 * height, m[4] / w * .5 * width, m[5] / w * -.5 * height,
          (m[12] / w * .5 + .5) * width, (.5 - m[13] / w * .5) * height};
}
bool between_planes(const std::array<double, 16>& m) { return m[15] > 0 && m[14] >= 0 && m[14] <= m[15] && m[0] * m[5] != m[1] * m[4]; }
Placed placed(const scene::FrameDescription& d, U card, U step, U width, U height) {
  const auto m = card_clip(d, card, width, height, step);
  const double w = m[15];
  Placed p;
  // A pixel's place on it is right to a few thousandths everywhere in the frame with one w; and its depth is one, which
  // without perspective the w says nothing of.
  if (std::max(std::fabs(m[3]), std::fabs(m[7])) > 2e-6 * std::min(std::hypot(m[0], m[1]), std::hypot(m[4], m[5]))) return p;
  const auto at = [step](const auto& all) -> const auto& { return all[std::min<std::size_t>(step, all.size() - 1)]; };
  const auto& view = at(d.view->steps).view_from_world;
  const auto& plane = at(d.scene3->cards[card].plane);
  for (const std::size_t a : {0u, 4u}) {
    const double away = double(view[2]) * plane[a] + double(view[6]) * plane[a + 1] + double(view[10]) * plane[a + 2];
    if (std::fabs(away) > 1e-5 * std::hypot(plane[a], plane[a + 1], plane[a + 2])) return p;
  }
  p.parallel = true;
  p.depth = m[14] / w;
  p.seen = between_planes(m);
  p.to = to_pixels(m, width, height);
  return p;
}
// The place at a moment of the shutter, 0 to 1. Step s stands at (s + 1/2) / steps; before the first and after the last it
// goes on as between the two there. A frame described at two moments says itself where the card is at any other, which may
// be behind the camera, or nearer or farther than it sees: then nothing.
std::optional<Affine> at_moment(const scene::FrameDescription& d, U card, std::span<const Placed> steps, double moment, U width, U height) {
  if (steps.size() < 2) return steps[0].to;
  if (steps.size() == 2) {
    const auto m = card_clip_at(d, card, width, height, 16 * moment);
    if (!between_planes(m)) return std::nullopt;
    return to_pixels(m, width, height);
  }
  const double at = moment * double(steps.size()) - .5;
  const std::size_t from = std::min(std::size_t(std::max(at, 0.)), steps.size() - 2);
  Affine out;
  for (std::size_t k = 0; k < 6; ++k) out[k] = std::lerp(steps[from].to[k], steps[from + 1].to[k], at - double(from));
  return out;
}
// Puts cards in the order of a step, the nearest first; of those in one plane, or about one, the later before the earlier.
void put_in_order(std::vector<U>& cards, std::span<const std::vector<Placed>> at, std::size_t step) {
  const auto depth = [&](U c) { return at[c][step].depth; };
  std::ranges::sort(cards, [&](U a, U b) { return depth(a) != depth(b) ? depth(a) > depth(b) : a > b; });
  for (std::size_t i = 0, end; i < cards.size(); i = end) {
    for (end = i + 1; end < cards.size() && depth(cards[i]) - depth(cards[end]) <= kPlane * std::fabs(depth(cards[i]));) ++end;
    std::ranges::sort(cards.begin() + std::ptrdiff_t(i), cards.begin() + std::ptrdiff_t(end), std::ranges::greater{});
  }
}

void put(coverage2d::LayerView& v, std::size_t at, double x) { v.place[at] = std::bit_cast<U>(float(x)); }

// What the frame shows of a card within the shutter, in the pixels that it lies on as `to` has it: from which, up to which.
struct Reach { double lo[2] = {0, 0}, hi[2] = {0, 0}; };
std::optional<Reach> reach_of(const Affine& to, std::span<const Affine> moments, U width, U height) {
  Reach r;
  r.hi[0] = width, r.hi[1] = height;
  for (const Affine& m : moments) {
    const auto back = coverage2d::maps::inverse(m);
    if (!back) return std::nullopt;
    const Affine there = coverage2d::maps::after(to, *back);
    for (int corner = 0; corner < 4; ++corner) {
      const double x = corner & 1 ? width : 0, y = corner & 2 ? height : 0;
      for (std::size_t a = 0; a < 2; ++a) {
        const double at = there[a] * x + there[2 + a] * y + there[4 + a];
        r.lo[a] = std::min(r.lo[a], at), r.hi[a] = std::max(r.hi[a], at);
      }
    }
  }
  if (!(std::max({-r.lo[0], -r.lo[1], r.hi[0], r.hi[1]}) < 0x1p15)) return std::nullopt;
  return r;
}

// A card drawn for the frame, with one cell a pixel of `to`.
struct Drawn {
  coverage2d::DrawnCard card;
  std::array<int, 2> before{};  // px of the grid that it is drawn in, before the frame's
};
Drawn draw_for(const std::shared_ptr<const scene::PictureContent>& content, const std::array<double, 4>& box, const Affine& to, const Reach& reach, bool moves) {
  Drawn out;
  const double round = moves ? 2 : 0;  // what is read between cells takes those round the place
  for (std::size_t a = 0; a < 2; ++a) out.before[a] = int(kTile * std::ceil(std::max(0., round * (reach.lo[a] < 0) - reach.lo[a]) / kTile));
  Affine at = to;
  at[4] += out.before[0], at[5] += out.before[1];
  out.card = {content, at, coverage2d::drawn_place(box, at, int(std::ceil(reach.hi[0] + round)) + out.before[0], int(std::ceil(reach.hi[1] + round)) + out.before[1])};
  return out;
}

// How the frame reads it; `product`: its number among those drawn.
CardPictures::Card read_drawn(const coverage2d::LayerPlace& at, const Affine& to, const std::array<int, 2>& before, U product) {
  CardPictures::Card o;
  o.drawn = true;
  const U across = (at.across + LAYER_PART - 1) / LAYER_PART, down = (at.down + LAYER_PART - 1) / LAYER_PART;
  auto view = std::make_shared<coverage2d::LayerView>(across * down);
  if (!view->parts.empty()) {
    const double x0 = double(at.x) * kTile - before[0], y0 = double(at.y) * kTile - before[1];
    put(*view, LAYER_TURN, 1), put(*view, LAYER_TURN + 3, 1), put(*view, LAYER_FROM, .5 - x0), put(*view, LAYER_FROM + 1, .5 - y0);
    put(*view, LAYER_WIDE, 1), put(*view, LAYER_PER, 1), put(*view, LAYER_REACH, 1), put(*view, LAYER_REACH + 1, 1), put(*view, LAYER_AXES, 1);
    view->place[LAYER_ACROSS] = across, view->place[LAYER_ACROSS + 1] = down;
    for (auto& part : view->parts) part.at = at, part.product = product;  // each names all of it
    o.plane = {float(1 / to[0]), float(1 / to[3]), float((x0 - to[4]) / to[0]), float((y0 - to[5]) / to[3])};
    o.pixels = {1, 0, 0, 1, x0, y0};
    o.shown.push_back({product, 0, 0, at.across, at.down, at.across, 0, 0});
  }
  o.view = std::move(view);
  return o;
}

// A kept one, of a view in a frame of this size; `to`: to the pixels that all else is counted in.
CardPictures::Card read_kept(std::shared_ptr<const coverage2d::LayerView> view, const Affine& to, U width, U height) {
  CardPictures::Card o;
  if (!view->parts.empty()) {
    const double kx = view->cells[0], ky = view->cells[1];
    constexpr double kPart = kTile * LAYER_PART;
    o.plane = {float(1 / kx), float(-1 / ky), float(view->first[0] * kPart / kx), float(-view->first[1] * kPart / ky)};
    const double x0 = view->first[0] * kPart / kx, y0 = -view->first[1] * kPart / ky;
    o.pixels = {to[0] / kx, to[1] / kx, -to[2] / ky, -to[3] / ky, to[0] * x0 + to[2] * y0 + to[4], to[1] * x0 + to[3] * y0 + to[5]};
    // The cells that the view shows, from the corners' pixels.
    const auto real = [&](std::size_t k) { return double(std::bit_cast<float>(view->place[k])); };
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int corner = 0; corner < 4; ++corner)
      for (std::size_t a = 0; a < 2; ++a) {
        const double x = corner & 1 ? width : 0, y = corner & 2 ? height : 0;
        const double at = real(LAYER_TURN + a) * (x - .5) + real(LAYER_TURN + 2 + a) * (y - .5) + real(LAYER_FROM + a);
        lo[a] = std::min(lo[a], at), hi[a] = std::max(hi[a], at);
      }
    for (const auto& p : view->parts) {
      if (!p.at.across) continue;
      CardPictures::Shown s;
      s.product = p.product, s.across = p.at.across, s.x = U(p.x), s.y = U(p.y);
      const auto cut = [](double v, std::int32_t first, U n) { return U(std::clamp(v - first, 0., double(n))); };
      s.x0 = cut(std::floor(lo[0] / kTile), p.x, p.at.across), s.x1 = cut(std::ceil(hi[0] / kTile), p.x, p.at.across);
      s.y0 = cut(std::floor(lo[1] / kTile), p.y, p.at.down), s.y1 = cut(std::ceil(hi[1] / kTile), p.y, p.at.down);
      if (s.x0 < s.x1 && s.y0 < s.y1) o.shown.push_back(s);
    }
  }
  o.view = std::move(view);
  return o;
}

// A depth of a view that is by so much of its distance farther than `z` (draw_code.slang's keptDepth and depthOf).
double farther(double z, double by, double range) {
  if (!(range > 0)) return z * (1 - by);
  return 1 - ((1 + (1 - z) * range) / (1 - by) - 1) / range;
}

// Where a box lies in some of a frame's views: its pixels, and the depths between which it is, of which the greater is the
// nearer. All of them where it reaches behind the camera, and from the start.
struct Extent {
  double lo[2] = {-INFINITY, -INFINITY}, hi[2] = {INFINITY, INFINITY}, far = 0, near = 1;
  bool meets(const Extent& o) const { return lo[0] < o.hi[0] && o.lo[0] < hi[0] && lo[1] < o.hi[1] && o.lo[1] < hi[1]; }
};
template <typename Clip>
Extent extent_of(const regions::Box& box, const std::array<U, 2>& steps, U width, U height, const Clip& clip) {
  Extent out{{INFINITY, INFINITY}, {-INFINITY, -INFINITY}, 1, 0};
  for (const U step : steps) {
    const std::array<double, 16> m = clip(step);
    for (int corner = 0; corner < 8; ++corner) {
      const double p[3] = {(corner & 1 ? box.hi : box.lo)[0], (corner & 2 ? box.hi : box.lo)[1], (corner & 4 ? box.hi : box.lo)[2]};
      const auto row = [&](std::size_t r) { return m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r]; };
      const double w = row(3);
      if (!(w > 0)) return {};
      const double at[2] = {(row(0) / w * .5 + .5) * width, (.5 - row(1) / w * .5) * height}, z = std::clamp(row(2) / w, 0., 1.);
      for (std::size_t a = 0; a < 2; ++a) out.lo[a] = std::min(out.lo[a], at[a] - 1), out.hi[a] = std::max(out.hi[a], at[a] + 1);
      out.far = std::min(out.far, z), out.near = std::max(out.near, z);
    }
  }
  return out;
}

// One at an angle to the picture, at a step: its plane's map to the frame's pixels, and its depth there (CardPictures::Card's).
struct Leaning {
  coverage2d::PlaneMap map;
  std::array<double, 3> depth;
};
std::optional<Leaning> leaning(const scene::FrameDescription& d, U card, U step, U width, U height) {
  const PlanePlace p = plane_place(d, card, width, height, step);
  const auto m = card_clip(d, card, width, height, step);
  const auto& steps = d.scene3->cards[card].plane;
  const auto& plane = steps[std::min<std::size_t>(step, steps.size() - 1)];
  Leaning out;
  std::array<double, 3> near, far;  // what the camera sees
  for (std::size_t k = 0; k < 3; ++k) {
    const std::size_t c = k == 2 ? 12 : 4 * k;
    const double x = m[c], y = m[c + 1], z = m[c + 2], w = m[c + 3];
    out.map.x[k] = (x + w) * .5 * width, out.map.y[k] = (w - y) * .5 * height, out.map.w[k] = w;
    near[k] = w - z, far[k] = z;
    out.depth[k] = p.depth[k] / p.det;
  }
  if (!std::ranges::all_of(out.depth, [](double v) { return std::isfinite(v); })) return std::nullopt;  // edge on
  out.map.keep = {near, far, out.map.w};
  if (plane[3] != 0 || plane[7] != 0) out.map.keep.push_back({plane[3], plane[7], plane[15]});
  return out;
}
// Those in one plane, or about one, have the depth of the one that is met first, to the bit: then their order is the records'.
std::array<double, 3> depth_of(std::vector<std::array<double, 3>>& known, const std::array<double, 3>& own) {
  const auto same = std::ranges::find_if(known, [&](const auto& o) {
    double most = 0, off = 0;
    for (std::size_t k = 0; k < 9; ++k) {
      const auto at = [&](const auto& z) { return z[0] * kAcross[k % 3] + z[1] * kAcross[k / 3] + z[2]; };
      most = std::max(most, std::fabs(at(o))), off = std::max(off, std::fabs(at(o) - at(own)));
    }
    return off <= kPlane * most;
  });
  if (same != known.end()) return *same;
  known.push_back(own);
  return own;
}

using Barred = std::vector<bool>;  // those drawn from their paths whatever they are
std::shared_ptr<CardPictures> read_cards(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                                         const std::shared_ptr<coverage2d::LayerCells>& cells, coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft,
                                         bool ordered, bool shutter, const Barred& barred) {
  const std::size_t n = d.scene3->cards.size();
  const U steps = U(scene::scene3_steps(d));
  auto out = std::make_shared<CardPictures>();
  out->ordered = ordered, out->shutter = shutter;
  out->pictured.resize(n), out->nearer.assign(n, 1);
  const std::array<U, 2> seen_at = shutter ? shutter_steps(steps) : std::array<U, 2>{0, 0};
  std::vector<std::vector<Placed>> at(n);  // by card, then by step
  std::vector<U> order;                    // those parallel to the picture throughout
  for (U c = 0; c < n; ++c) {
    for (U s = 0; s < (shutter ? steps : 1); ++s) at[c].push_back(placed(d, c, s, width, height));
    if (std::ranges::all_of(at[c], &Placed::parallel)) order.push_back(c);
  }
  std::array<std::vector<double>, 2> depths;  // by view and card, of one plane or about one each a hair nearer than those under it
  for (std::size_t v = 2; v-- > 0;) {
    put_in_order(order, at, seen_at[v]);
    depths[v].resize(n);
    double behind = 0;
    for (const U c : order | std::views::reverse) {
      const Placed& p = at[c][seen_at[v]];
      if (!p.seen || !(p.depth > 0)) continue;
      depths[v][c] = behind = std::max(p.depth, behind) * (1 + kNearer);
      if (!v) out->nearer[c] = behind / p.depth;
    }
  }
  std::vector<U> asked = order;
  const std::size_t upright = order.size();
  if (!shutter)
    for (U c = U(n); c-- > 0;)
      if (!at[c][0].parallel) order.push_back(c), asked.push_back(c);
  if (!ordered) std::ranges::sort(order.begin(), order.begin() + std::ptrdiff_t(upright), std::ranges::greater{});
  std::vector<std::array<double, 3>> planes;  // the depths of those that lean
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> inputs;
  std::uint64_t room = 16 * std::uint64_t(width) * height;  // cells drawn for the frame; cards past it keep to their paths
  for (const U c : asked) {
    if (out->cards.size() == CardPictures::kMost) break;
    const auto& card = d.scene3->cards[c];
    if (card.domain != schema::RadiometricDomain::DisplayReferred || card.content->draws.empty() || (!barred.empty() && barred[c])) continue;
    if (!at[c][0].parallel) {
      const auto lean = leaning(d, c, 0, width, height);
      if (!lean) continue;
      const auto one = coverage2d::plane_card({.draws = card.content->draws, .groups = {}, .hash = card.content->hash}, lean->map, int(width), int(height), resources);
      if (!one) continue;
      CardPictures::Card o;
      if (one->place.across) {
        std::uint64_t cells_drawn = std::uint64_t(one->place.drawn_across) * one->place.drawn_down * LAYER_TILE * LAYER_TILE;
        for (const auto& row : one->rows) cells_drawn += std::uint64_t(row.place.drawn_across) * row.place.drawn_down * LAYER_TILE * LAYER_TILE;
        if (cells_drawn > room) continue;
        auto input = coverage2d::DrawnCards::lay(*one, resources, paths, soft);
        if (!input.upload || input.upload.folds) continue;  // the front passes don't take it
        room -= cells_drawn;
        o = read_drawn(one->place, {1, 0, 0, 1, 0, 0}, {}, U(drawn.size()));
        const auto depth = depth_of(planes, lean->depth);
        for (std::size_t k = 0; k < 3; ++k) o.plane[k] = float(depth[k]);
        o.card = c, o.leans = true;
        for (const auto& s : o.shown) out->tiles += std::uint64_t(s.x1 - s.x0) * (s.y1 - s.y0);
        drawn.push_back(*one), inputs.push_back(std::move(input));
        out->cards.push_back(std::move(o));
      }
      out->pictured[c] = true;
      continue;
    }
    if (std::ranges::none_of(at[c], &Placed::seen)) {  // behind the camera, nearer or farther than it sees, or without a size
      out->pictured[c] = true;
      continue;
    }
    const Affine& to = at[c][seen_at[0]].to;
    std::vector<Affine> moments;  // and then the shutter's first and its last, as moment_cards.slang goes on to them
    bool seen = std::ranges::all_of(at[c], &Placed::seen);
    for (U k = 0; shutter && seen && k < CardPictures::kMoments; ++k) {
      const auto m = at_moment(d, c, at[c], (k + .5) / CardPictures::kMoments, width, height);
      seen = m.has_value();
      moments.push_back(m.value_or(to));
    }
    if (shutter && seen)
      for (const auto& [end, before] : {std::pair<std::size_t, std::size_t>{0, 1}, {CardPictures::kMoments - 1, CardPictures::kMoments - 2}}) {
        Affine m;
        for (std::size_t a = 0; a < 6; ++a) m[a] = 1.5 * moments[end][a] - .5 * moments[before][a];
        moments.push_back(m);
      }
    const bool moves = std::ranges::any_of(moments, [&](const Affine& m) { return m != to; });
    const auto reach = seen ? reach_of(to, moments, width, height) : std::nullopt;
    if (!reach) continue;
    auto content = std::make_shared<scene::PictureContent>();
    content->draws = card.content->draws, content->hash = card.content->hash;
    const auto box = cells->box(*content, resources);
    CardPictures::Card o;
    // One that shrinks to less than two thirds within the shutter would need more cells than are drawn for a pixel.
    const bool upright = std::ranges::all_of(at[c], [&](const Placed& p) { return std::fabs(p.to[1]) + std::fabs(p.to[2]) == 0; }) &&
                         std::ranges::all_of(moments, [&](const Affine& m) { return std::min(m[0] / to[0], m[3] / to[3]) > 1 / 1.5; });
    if (!box) {
      o = read_drawn({}, to, {}, 0);
    } else if (!card.still && upright) {
      const Drawn one = draw_for(content, *box, to, *reach, moves);
      const coverage2d::LayerPlace& place = one.card.place;
      if (place.across) {
        const std::uint64_t cells_drawn = std::uint64_t(place.drawn_across) * place.drawn_down * LAYER_TILE * LAYER_TILE;
        if (cells_drawn > room) continue;
        auto input = coverage2d::DrawnCards::lay(one.card, resources, paths, soft);
        if (!input.upload || input.upload.folds) continue;  // the front passes don't take it
        room -= cells_drawn;
        o = read_drawn(place, to, one.before, U(drawn.size()));
        drawn.push_back(one.card), inputs.push_back(std::move(input));
      } else {
        o = read_drawn({}, to, {}, 0);
      }
    } else {
      // The parts that show within the shutter are those of a larger frame.
      const int before[2] = {int(std::ceil(-reach->lo[0])), int(std::ceil(-reach->lo[1]))};
      Affine wider = to;
      wider[4] += before[0], wider[5] += before[1];
      const int across = int(std::ceil(reach->hi[0])) + before[0], down = int(std::ceil(reach->hi[1])) + before[1];
      auto view = out->layers.lay(content, wider, 1, across, down, resources, cells);
      if (!view) continue;
      if (!view->parts.empty()) out->contents.push_back(content);
      o = read_kept(std::move(view), to, U(across), U(down));
    }
    out->pictured[c] = true;
    o.card = c, o.depth = float(depths[0][c]), o.depths = {float(depths[0][c]), float(depths[1][c])};
    if (shutter && !o.shown.empty())
      if (const auto cells_from = coverage2d::maps::inverse(to))
        for (U k = 0; k < CardPictures::kMoments; ++k) o.moments[k] = coverage2d::maps::after(moments[k], coverage2d::maps::after(*cells_from, o.pixels));
    for (const auto& s : o.shown) out->tiles += std::uint64_t(s.x1 - s.x0) * (s.y1 - s.y0);
    out->cards.push_back(std::move(o));
  }
  std::vector<U> place(n);
  for (U i = 0; i < order.size(); ++i) place[order[i]] = i;
  std::ranges::sort(out->cards, {}, [&](const CardPictures::Card& o) { return place[o.card]; });
  const auto kept = U(out->layers.names.size());
  for (CardPictures::Card& o : out->cards) {
    while (out->words.size() % 4) out->words.push_back(0);  // the place is read by fours
    o.table = U(out->words.size());
    if (!o.leans) ++out->upright;
    auto table = o.view->table();
    if (o.drawn) {  // the kept ones' products go before theirs
      for (std::size_t k = 0; k < o.view->parts.size(); ++k) table[LAYER_PLACE_WORDS + k * LAYER_PART_WORDS + PART_PRODUCT] += kept;
      for (auto& s : o.shown) s.product += kept;
    }
    out->words.insert(out->words.end(), table.begin(), table.end());
  }
  if (!drawn.empty()) out->drawn = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), std::move(inputs));
  return out;
}
}  // namespace

std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                                                  const std::shared_ptr<coverage2d::LayerCells>& cells, std::shared_ptr<coverage2d::bin::PathStore> paths,
                                                  std::shared_ptr<coverage2d::SoftStore> soft, bool ordered, bool shutter, loop::ResidentStore* store,
                                                  const FormulaBox& about) {
  if (!d.scene3 || d.scene3->cards.empty() || (!shutter && scene::scene3_steps(d) != 1)) return nullptr;
  Barred barred;
  auto out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, barred);
  if (shutter) {
    // The views keep one sheet of what is see-through at a pixel. A card that would lie between two parts of it goes in too.
    const auto& cards = d.scene3->cards;
    const auto steps = shutter_steps(U(scene::scene3_steps(d)));
    std::vector<Extent> sheet;
    std::vector<ir::Hash> meshes;
    std::vector<U> of_meshes;
    // Where a surface given as a formula lies is known about, or it may lie anywhere.
    const auto formula = [&](U draw, const scene::Draw3& t) {
      Extent all{{INFINITY, INFINITY}, {-INFINITY, -INFINITY}, 1, 0};
      for (const U step : steps) {
        const auto box = about && t.kind == scene::Draw3::Kind::Kernel ? about(t.kernel, step) : std::nullopt;
        if (!box) return void(sheet.emplace_back());
        const auto& b = *box;
        const Extent one = extent_of({{b[0], b[1], b[2]}, {b[3], b[4], b[5]}}, {step, step}, width, height, [&](U s) { return draw_clip(d, draw, width, height, s); });
        for (std::size_t a = 0; a < 2; ++a) all.lo[a] = std::min(all.lo[a], one.lo[a]), all.hi[a] = std::max(all.hi[a], one.hi[a]);
        all.far = std::min(all.far, one.far), all.near = std::max(all.near, one.near);
      }
      sheet.push_back(all);
    };
    d.scene3->each_draw([&](U draw, const scene::Draw3& t) {
      if (!t.translucent) return;
      if (t.kind == scene::Draw3::Kind::Mesh && store) meshes.push_back(t.mesh), of_meshes.push_back(draw);
      else formula(draw, t);
    });
    if (!meshes.empty()) {
      const auto set = resident_meshes(*store, std::move(meshes), resources);
      for (std::size_t i = 0; i < of_meshes.size(); ++i)
        sheet.push_back(extent_of(packed_mesh(set->layout(set->place(i))).bounds, steps, width, height, [&](U step) { return draw_clip(d, of_meshes[i], width, height, step); }));
    }
    const auto extent = [&](U c) -> std::optional<Extent> {
      const auto box = cells->box({.draws = cards[c].content->draws, .hash = cards[c].content->hash}, resources);
      if (!box) return std::nullopt;
      const auto& b = *box;
      return extent_of({{float(b[0]), float(b[1]), 0}, {float(b[2]), float(b[3]), 0}}, steps, width, height, [&](U step) { return card_clip(d, c, width, height, step); });
    };
    for (U c = 0; c < cards.size(); ++c)
      if (!out->has(c) && !cards[c].content->draws.empty())
        if (const auto own = extent(c)) sheet.push_back(*own);
    struct Picture {
      U card;
      Extent at;
      bool behind = false, before = false;  // some part of the sheet
    };
    std::vector<Picture> pictures;
    if (!sheet.empty())
      for (const auto& o : out->cards)
        if (const auto own = extent(o.card)) pictures.push_back({o.card, *own});
    // The view keeps the sheet's depth in halves, and cards that lie so little behind it are laid before it.
    constexpr double kLaid = 0x1p-9;  // twice moment_cards.slang's cardRankOf
    const double range = std::min(depth_range(*d.view, steps[0]), depth_range(*d.view, steps[1]));
    for (std::size_t i = 0; i < sheet.size(); ++i) {
      const Extent part = sheet[i];
      for (auto& p : pictures) {
        if ((p.behind && p.before) || !part.meets(p.at)) continue;
        p.behind = p.behind || part.near * (1 + 2 * kPlane) >= p.at.far, p.before = p.before || farther(part.far, kLaid, range) < p.at.near;
        if (!p.behind || !p.before) continue;
        barred.resize(cards.size()), barred[p.card] = true;
        sheet.push_back(p.at);
      }
    }
    if (!barred.empty()) {
      // Those that had no room are parts of the sheet by now.
      for (U c = 0; c < cards.size(); ++c)
        if (!out->has(c)) barred[c] = true;
      out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, barred);
    }
  }
  return out->cards.empty() ? nullptr : out;
}

}  // namespace palladion::render::view3d
