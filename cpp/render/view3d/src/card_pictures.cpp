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
  std::vector<std::array<double, 3>> corners[2];  // by view: their pixels and depths; none where it may be anywhere
  bool meets(const Extent& o) const { return lo[0] < o.hi[0] && o.lo[0] < hi[0] && lo[1] < o.hi[1] && o.lo[1] < hi[1]; }
};
template <typename Clip>
Extent extent_of(const regions::Box& box, const std::array<U, 2>& steps, U width, U height, const Clip& clip) {
  Extent out{{INFINITY, INFINITY}, {-INFINITY, -INFINITY}, 1, 0, {}};
  for (std::size_t v = 0; v < 2; ++v) {
    const std::array<double, 16> m = clip(steps[v]);
    for (int corner = 0; corner < 8; ++corner) {
      const double p[3] = {(corner & 1 ? box.hi : box.lo)[0], (corner & 2 ? box.hi : box.lo)[1], (corner & 4 ? box.hi : box.lo)[2]};
      const auto row = [&](std::size_t r) { return m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r]; };
      const double w = row(3);
      if (!(w > 0)) return {};
      const double at[2] = {(row(0) / w * .5 + .5) * width, (.5 - row(1) / w * .5) * height}, z = std::clamp(row(2) / w, 0., 1.);
      for (std::size_t a = 0; a < 2; ++a) out.lo[a] = std::min(out.lo[a], at[a] - 1), out.hi[a] = std::max(out.hi[a], at[a] + 1);
      out.far = std::min(out.far, z), out.near = std::max(out.near, z);
      out.corners[v].push_back({at[0], at[1], row(2) / w});
    }
  }
  return out;
}

// One at an angle to the picture, at a step: its plane's map to the frame's pixels, and its depth there (CardPictures::Card's).
struct Leaning {
  coverage2d::PlaneMap map;
  std::array<double, 3> depth;
};
// How two drawings lie in one view: a convex outline of each in its own space, its map there and its depth.
struct Lying {
  std::array<double, 4> box;
  coverage2d::PlaneMap map;
  std::array<double, 3> depth;
};
using Outline = std::vector<std::array<double, 2>>;
// Its part where a linear function is not below 0.
template <typename Over>
Outline clipped(const Outline& at, const Over& over) {
  Outline in;
  for (std::size_t i = 0; i < at.size(); ++i) {
    const auto &a = at[i], &b = at[(i + 1) % at.size()];
    const double va = over(a), vb = over(b);
    if (va >= 0) in.push_back(a);
    if ((va < 0) != (vb < 0)) in.push_back({std::lerp(a[0], b[0], va / (va - vb)), std::lerp(a[1], b[1], va / (va - vb))});
  }
  return in;
}
// What a frame of the size, and a little more, shows of it, in pixels.
Outline outline_of(const Lying& o, U width, U height) {
  Outline at{{o.box[0], o.box[1]}, {o.box[2], o.box[1]}, {o.box[2], o.box[3]}, {o.box[0], o.box[3]}};
  std::vector<coverage2d::PlaneMap::Row> keep = o.map.keep;
  const double more = width + height;  // a card may come in within the shutter
  for (const auto& [axis, size] : {std::pair{&o.map.x, double(width)}, {&o.map.y, double(height)}}) {
    auto& low = keep.emplace_back();
    for (std::size_t k = 0; k < 3; ++k) low[k] = (*axis)[k] + more * o.map.w[k];
    auto& high = keep.emplace_back();
    for (std::size_t k = 0; k < 3; ++k) high[k] = (size + more) * o.map.w[k] - (*axis)[k];
  }
  for (const auto& row : keep) at = clipped(at, [&](const auto& p) { return row[0] * p[0] + row[1] * p[1] + row[2]; });
  for (auto& p : at) {
    const auto of = [&](const auto& row) { return row[0] * p[0] + row[1] * p[1] + row[2]; };
    const double w = of(o.map.w);
    if (!(w > 0)) return {};
    p = {of(o.map.x) / w, of(o.map.y) / w};
  }
  return at;
}
double area(const Outline& o) {
  double sum = 0;
  for (std::size_t i = 0; i < o.size(); ++i) sum += o[i][0] * o[(i + 1) % o.size()][1] - o[(i + 1) % o.size()][0] * o[i][1];
  return sum / 2;
}
// Whether there is more to see of it than a sliver a quarter of a pixel wide.
bool shows(const Outline& o) {
  double longest = 0;
  for (const auto& a : o)
    for (const auto& b : o) longest = std::max(longest, std::hypot(a[0] - b[0], a[1] - b[1]));
  return std::fabs(area(o)) > .25 * std::max(longest, 1.);
}
// Whether the one is before the other somewhere, and behind it. Neither: nowhere over one another, or in one plane, which
// `meet` tells apart. A card whose foot is hardly in the floor that it stands on is before it.
struct Order { bool before = false, behind = false, meet = false; };
Order order_of(const Lying& a, Outline at, const Lying& b, const Outline& other) {
  const double turn = area(other) < 0 ? -1 : 1;
  for (std::size_t i = 0; i < other.size() && !at.empty(); ++i) {
    const auto &p = other[i], &q = other[(i + 1) % other.size()];
    at = clipped(at, [&](const auto& o) { return turn * ((q[0] - p[0]) * (o[1] - p[1]) - (q[1] - p[1]) * (o[0] - p[0])); });
  }
  Order out;
  if (other.empty() || !shows(at)) return out;
  out.meet = true;
  const auto of = [](const std::array<double, 3>& d, const auto& p) { return d[0] * p[0] + d[1] * p[1] + d[2]; };
  double about = 0;  // so near they are one plane
  for (const auto& p : at) about = std::max(about, 4 * kPlane * std::max(std::fabs(of(a.depth, p)), std::fabs(of(b.depth, p))));
  out.before = shows(clipped(at, [&](const auto& p) { return of(a.depth, p) - of(b.depth, p) - about; }));
  out.behind = shows(clipped(at, [&](const auto& p) { return of(b.depth, p) - of(a.depth, p) - about; }));
  return out;
}
using Clip = std::array<double, 16>;
// At a moment of the shutter, 0 to 1, as at_moment has it.
Clip clip_at(const scene::FrameDescription& d, U card, U steps, double moment, U width, U height) {
  if (steps == 1) return card_clip(d, card, width, height, 0);
  if (steps == 2) return card_clip_at(d, card, width, height, 16 * moment);
  const double at = moment * steps - .5;
  const U from = std::min(U(std::max(at, 0.)), steps - 2);
  Clip a = card_clip(d, card, width, height, from);
  const Clip b = card_clip(d, card, width, height, from + 1);
  for (std::size_t k = 0; k < 16; ++k) a[k] = std::lerp(a[k], b[k], at - from);
  return a;
}
// The place in the pixels of `map` of what `m` has at a pixel, by columns, times its third; nothing where the frame's corners are
// not all well before the camera there too.
std::optional<std::array<double, 9>> bent(const coverage2d::PlaneMap& map, const Clip& m, U width, U height) {
  std::array<std::array<double, 3>, 3> row;  // x, y, w of the drawing's (x, y, 1)
  for (std::size_t k = 0; k < 3; ++k) {
    const std::size_t c = k == 2 ? 12 : 4 * k;
    row[0][k] = (m[c] + m[c + 3]) * .5 * width, row[1][k] = (m[c + 3] - m[c + 1]) * .5 * height, row[2][k] = m[c + 3];
  }
  const auto cross = [](const auto& a, const auto& b) { return std::array{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  const std::array back{cross(row[1], row[2]), cross(row[2], row[0]), cross(row[0], row[1])};  // of a pixel's x, y, 1
  const double det = row[0][0] * back[0][0] + row[0][1] * back[0][1] + row[0][2] * back[0][2];
  std::array<double, 9> out;
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t r = 0; r < 3; ++r) {
      const auto& to = r == 0 ? map.x : r == 1 ? map.y : map.w;
      out[3 * c + r] = (to[0] * back[c][0] + to[1] * back[c][1] + to[2] * back[c][2]) / det;
    }
  double least = INFINITY, most = 0;
  for (int corner = 0; corner < 4; ++corner) {
    const double w = out[2] * (corner & 1 ? width : 0) + out[5] * (corner & 2 ? height : 0) + out[8];
    least = std::min(least, w), most = std::max(most, w);
  }
  if (!(least > .25 * most) || !std::isfinite(most)) return std::nullopt;
  for (double& v : out) v /= most;
  return out;
}
// What a frame reads of it within the shutter, in the pixels that it is drawn on.
std::optional<Reach> reach_of(std::span<const std::array<double, 9>> moments, U width, U height) {
  Reach r;
  r.hi[0] = width, r.hi[1] = height;
  const auto take = [&](const std::array<double, 9>& m) {
    for (int corner = 0; corner < 4; ++corner) {
      const double x = corner & 1 ? width : 0, y = corner & 2 ? height : 0, w = m[2] * x + m[5] * y + m[8];
      if (!(w > 0)) return false;
      for (std::size_t a = 0; a < 2; ++a) {
        const double at = (m[a] * x + m[3 + a] * y + m[6 + a]) / w;
        r.lo[a] = std::min(r.lo[a], at), r.hi[a] = std::max(r.hi[a], at);
      }
    }
    return true;
  };
  const auto past = [&](std::size_t end, std::size_t before) {  // the shutter's first and its last, as moment_cards.slang goes on to them
    std::array<double, 9> m;
    for (std::size_t k = 0; k < 9; ++k) m[k] = 1.5 * moments[end][k] / moments[end][8] - .5 * moments[before][k] / moments[before][8];
    return m;
  };
  if (!std::ranges::all_of(moments, take) || !take(past(0, 1)) || !take(past(moments.size() - 1, moments.size() - 2))) return std::nullopt;
  if (r.lo[0] < -double(width) || r.lo[1] < -double(height) || r.hi[0] > 2. * width || r.hi[1] > 2. * height) return std::nullopt;
  return r;
}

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
bool one_plane(const std::array<double, 3>& a, const std::array<double, 3>& b) {  // or about one
  double most = 0, off = 0;
  for (std::size_t k = 0; k < 9; ++k) {
    const auto at = [&](const auto& z) { return z[0] * kAcross[k % 3] + z[1] * kAcross[k / 3] + z[2]; };
    most = std::max(most, std::fabs(at(a))), off = std::max(off, std::fabs(at(a) - at(b)));
  }
  return off <= kPlane * most;
}
// Those in one plane have the depth of the one that is met first, to the bit: then their order is the records'.
std::array<double, 3> depth_of(std::vector<std::array<double, 3>>& known, const std::array<double, 3>& own) {
  const auto same = std::ranges::find_if(known, [&](const auto& o) { return one_plane(o, own); });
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
  std::vector<bool> leans(n);
  if (!shutter)
    for (U c = U(n); c-- > 0;)
      if (!at[c][0].parallel) order.push_back(c), asked.push_back(c), leans[c] = true;
  if (shutter && upright < n) {
    // Those that lean go into the order one after another, each to where it is right to all that it lies over or under in
    // either view. One that goes through another has no such place, and more than the kernels take have none.
    std::vector<std::array<std::optional<std::pair<Lying, Outline>>, 2>> lying(n);
    const auto lies = [&](U c, bool up) {
      const auto& content = *d.scene3->cards[c].content;
      const auto box = cells->box({.draws = content.draws, .hash = content.hash}, resources);
      if (!box) return true;  // nowhere
      for (std::size_t v = 0; v < 2; ++v) {
        Lying o{{(*box)[0], (*box)[1], (*box)[2], (*box)[3]}, {}, {}};
        if (up) {
          const Placed& p = at[c][seen_at[v]];
          if (!p.seen) continue;
          o.map = {{p.to[0], p.to[2], p.to[4]}, {p.to[1], p.to[3], p.to[5]}, {0, 0, 1}, {}}, o.depth = {0, 0, p.depth};
        } else {
          const auto lean = leaning(d, c, seen_at[v], width, height);
          if (!lean) return false;
          o.map = lean->map, o.depth = lean->depth;
        }
        auto outline = outline_of(o, width, height);
        lying[c][v] = {std::move(o), std::move(outline)};
      }
      return true;
    };
    for (const U c : order) lies(c, true);
    for (U c = U(n); c-- > 0;) {
      if (std::ranges::all_of(at[c], &Placed::parallel) || (!barred.empty() && barred[c])) continue;
      if (order.size() - upright == CardPictures::kMostLeaning) break;
      if (!lies(c, false)) continue;
      std::size_t from = 0, to = order.size();
      bool through = false;
      for (std::size_t i = 0; i < order.size(); ++i) {
        Order both;
        for (std::size_t v = 0; v < 2; ++v) {
          const auto &a = lying[c][v], &b = lying[order[i]][v];
          if (!a || !b) continue;
          const Order one = order_of(a->first, a->second, b->first, b->second);
          both.before |= one.before, both.behind |= one.behind, both.meet |= one.meet;
        }
        if (both.meet && !both.before && !both.behind) (c > order[i] ? both.before : both.behind) = true;  // in one plane
        through = through || (both.before && both.behind);
        if (both.behind) from = i + 1;
        else if (both.before) to = std::min(to, i);
      }
      if (through || from > to) continue;
      order.insert(order.begin() + std::ptrdiff_t(from), c), asked.push_back(c), leans[c] = true;
    }
  }
  if (!ordered && !shutter) std::ranges::sort(order.begin(), order.begin() + std::ptrdiff_t(upright), std::ranges::greater{});
  std::vector<std::array<double, 3>> planes;  // the depths of those that lean, in a frame without a shutter
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> inputs;
  std::uint64_t room = 16 * std::uint64_t(width) * height;  // cells drawn for the frame; cards past it keep to their paths
  for (const U c : asked) {
    if (out->cards.size() == CardPictures::kMost) break;
    const auto& card = d.scene3->cards[c];
    if (card.domain != schema::RadiometricDomain::DisplayReferred || card.content->draws.empty() || (!barred.empty() && barred[c])) continue;
    if (leans[c]) {
      auto lean = leaning(d, c, seen_at[0], width, height);
      if (!lean) continue;
      CardPictures::Card o;
      std::array<int, 2> before{};
      int across = int(width), down = int(height);
      if (shutter) {  // drawn on the first view's pixels, as far as the frame reads it at any moment
        bool seen = true, moves = false;
        for (U k = 0; k < CardPictures::kMoments && seen; ++k) {
          const auto there = bent(lean->map, clip_at(d, c, steps, (k + .5) / CardPictures::kMoments, width, height), width, height);
          if ((seen = there.has_value())) o.bent[k] = *there, moves = moves || o.bent[k] != o.bent[0];
        }
        const auto reach = seen ? reach_of(o.bent, width, height) : std::nullopt;
        if (!reach) continue;
        const double round = moves ? 2 : -1e-6;  // as draw_for
        const auto past = [&](std::size_t a) { return int(kTile * std::ceil(std::max(0., reach->lo[a] < 0 ? round - reach->lo[a] : 0.) / kTile)); };
        before = {past(0), past(1)};
        across = int(std::ceil(reach->hi[0] + round)) + before[0], down = int(std::ceil(reach->hi[1] + round)) + before[1];
        for (std::size_t k = 0; k < 3; ++k) lean->map.x[k] += before[0] * lean->map.w[k], lean->map.y[k] += before[1] * lean->map.w[k];
        o.depth_at[0] = lean->depth;
        if (const auto later = leaning(d, c, seen_at[1], width, height)) o.depth_at[1] = later->depth;
        else continue;
      }
      const auto one = coverage2d::plane_card({.draws = card.content->draws, .groups = {}, .hash = card.content->hash}, lean->map, across, down, resources);
      if (!one) continue;
      if (one->place.across) {
        std::uint64_t cells_drawn = std::uint64_t(one->place.drawn_across) * one->place.drawn_down * LAYER_TILE * LAYER_TILE;
        for (const auto& row : one->rows) cells_drawn += std::uint64_t(row.place.drawn_across) * row.place.drawn_down * LAYER_TILE * LAYER_TILE;
        if (cells_drawn > room) continue;
        auto input = coverage2d::DrawnCards::lay(*one, resources, paths, soft);
        if (!input.upload || input.upload.folds) continue;  // the front passes don't take it
        room -= cells_drawn;
        const CardPictures::Card within = o;
        o = read_drawn(one->place, {1, 0, 0, 1, 0, 0}, before, U(drawn.size()));
        o.depth_at = within.depth_at;
        for (std::size_t k = 0; shutter && k < CardPictures::kMoments; ++k) {
          o.bent[k] = within.bent[k];  // to its own cells
          for (std::size_t at_ = 0; at_ < 3; ++at_)
            for (std::size_t a = 0; a < 2; ++a) o.bent[k][3 * at_ + a] -= o.pixels[4 + a] * o.bent[k][3 * at_ + 2];
        }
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
      auto view = out->layers.lay(content, wider, 1, coverage2d::fine_frame(width, height), across, down, resources, cells);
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
  if (!shutter) {
    // Of cards that lean in one plane all are pictures or none is: a picture's depth and that of paths don't tie to the bit.
    std::vector<std::pair<U, std::array<double, 3>>> lean;
    for (U c = 0; c < d.scene3->cards.size(); ++c)
      if (!d.scene3->cards[c].content->draws.empty() && !placed(d, c, 0, width, height).parallel)
        if (const auto at = leaning(d, c, 0, width, height)) lean.push_back({c, at->depth});
    for (const auto& [paths, plane] : lean) {
      if (out->has(paths)) continue;
      for (const auto& [c, own] : lean)
        if (out->has(c) && one_plane(plane, own)) barred.resize(d.scene3->cards.size()), barred[c] = true;
    }
    if (!barred.empty()) {
      for (const auto& [c, own] : lean)
        if (!out->has(c)) barred[c] = true;  // one that had no room before may have it now
      out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, barred);
    }
  }
  if (shutter) {
    // The views keep one sheet of what is see-through at a pixel. A card that would lie between two parts of it goes in too.
    const auto& cards = d.scene3->cards;
    const auto steps = shutter_steps(U(scene::scene3_steps(d)));
    std::vector<Extent> sheet;
    std::vector<ir::Hash> meshes;
    std::vector<U> of_meshes;
    // Where a surface given as a formula lies is known about, or it may lie anywhere.
    const auto formula = [&](U draw, const scene::Draw3& t) {
      Extent all{{INFINITY, INFINITY}, {-INFINITY, -INFINITY}, 1, 0, {}};
      for (std::size_t v = 0; v < 2; ++v) {
        const U step = steps[v];
        const auto box = about && t.kind == scene::Draw3::Kind::Kernel ? about(t.kernel, step) : std::nullopt;
        if (!box) return void(sheet.emplace_back());
        const auto& b = *box;
        const Extent one = extent_of({{b[0], b[1], b[2]}, {b[3], b[4], b[5]}}, {step, step}, width, height, [&](U s) { return draw_clip(d, draw, width, height, s); });
        for (std::size_t a = 0; a < 2; ++a) all.lo[a] = std::min(all.lo[a], one.lo[a]), all.hi[a] = std::max(all.hi[a], one.hi[a]);
        all.far = std::min(all.far, one.far), all.near = std::max(all.near, one.near);
        all.corners[v] = one.corners[v];
      }
      if (all.corners[0].empty() || all.corners[1].empty()) all = {};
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
    const std::vector<Extent> surfaces = std::move(sheet);
    struct Picture {
      U card;
      const CardPictures::Card* leans;
      Extent at;
      bool behind = false, before = false;  // some part of the sheet
    };
    // The view keeps the sheet's depth in halves, and cards that lie so little behind it are laid before it.
    constexpr double kLaid = 0x1p-9;  // twice moment_cards.slang's cardRankOf
    const double range = std::min(depth_range(*d.view, steps[0]), depth_range(*d.view, steps[1]));
    // Without one card another may lose its place in the order, so this ends when no more go.
    for (bool again = true; again;) {
      again = false;
      sheet = surfaces;
      for (U c = 0; c < cards.size(); ++c)
        if (!out->has(c) && !cards[c].content->draws.empty())
          if (const auto own = extent(c)) sheet.push_back(*own);
      std::vector<Picture> pictures;
      if (!sheet.empty())
        for (const auto& o : out->cards)
          if (const auto own = extent(o.card)) pictures.push_back({o.card, o.leans ? &o : nullptr, *own});
      for (std::size_t i = 0; i < sheet.size(); ++i) {
        const Extent part = sheet[i];
        for (auto& p : pictures) {
          if ((p.behind && p.before) || !part.meets(p.at)) continue;
          if (p.leans) {  // by which side of its plane the part is on; what stands on it is before it, but what lies on it is not
            for (std::size_t v = 0; v < 2; ++v) {
              if (part.corners[v].empty()) p.behind = p.before = true;
              bool clear = false;
              for (const auto& [x, y, z] : part.corners[v]) {
                const auto& d = p.leans->depth_at[v];
                const double there = d[0] * x + d[1] * y + d[2];
                (z >= there - 4 * kPlane * std::fabs(there) ? p.behind : p.before) = true;
                clear = clear || farther(z, kLaid, range) >= there;
              }
              p.before = p.before || !clear;
            }
          } else {
            p.behind = p.behind || part.near * (1 + 2 * kPlane) >= p.at.far, p.before = p.before || farther(part.far, kLaid, range) < p.at.near;
          }
          if (!p.behind || !p.before) continue;
          barred.resize(cards.size()), barred[p.card] = again = true;
          sheet.push_back(p.at);
        }
      }
      if (again) {
        // Those that had no room are parts of the sheet by now.
        for (U c = 0; c < cards.size(); ++c)
          if (!out->has(c)) barred[c] = true;
        out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, barred);
      }
    }
  }
  return out->cards.empty() ? nullptr : out;
}

}  // namespace palladion::render::view3d
