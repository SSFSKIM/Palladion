#include "palladion/render/view3d/card_pictures.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <optional>
#include <ranges>

#include "card_order.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/plane_place.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/scene/moments.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using Affine = scene::Affine2d;
constexpr double kNearer = 0x1p-20;  // of a depth: more than the raster's rounding of one
using card_order::kPlane;
using card_order::Depth;
constexpr U kMoments = CardPictures::kMoments;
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
// Puts cards in the order of a step, the nearest first; of those in one plane, or about one, the later before the earlier. Those that
// the camera doesn't see then come last: the depth of one that stands in its plane is no number.
void put_in_order(std::vector<U>& all, std::span<const std::vector<Placed>> at, std::size_t step) {
  std::ranges::sort(all);
  const std::span<U> cards(all.begin(), std::ranges::stable_partition(all, [&](U c) { return at[c][step].seen; }).begin());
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
using Bent = std::array<double, 9>;
// The place in the pixels of `map` of what `m` has at a pixel, by columns, times its third, which is below 0 where the one of
// them is behind the camera and the other is not. Nothing where the frame's corners are not all well before it in both; or
// with `any` zeros where none is, as of a card that isn't there.
std::optional<Bent> bent(const coverage2d::PlaneMap& map, const Clip& m, U width, U height, bool any, Bent& drawing, Depth& depth) {
  std::array<std::array<double, 3>, 3> row;  // x, y, w of the drawing's (x, y, 1)
  for (std::size_t k = 0; k < 3; ++k) {
    const std::size_t c = k == 2 ? 12 : 4 * k;
    row[0][k] = (m[c] + m[c + 3]) * .5 * width, row[1][k] = (m[c + 3] - m[c + 1]) * .5 * height, row[2][k] = m[c + 3];
  }
  const auto cross = [](const auto& a, const auto& b) { return std::array{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  const std::array back{cross(row[1], row[2]), cross(row[2], row[0]), cross(row[0], row[1])};  // of a pixel's x, y, 1
  const double det = row[0][0] * back[0][0] + row[0][1] * back[0][1] + row[0][2] * back[0][2];
  Bent out;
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
  const bool finite = std::ranges::all_of(out, [](double v) { return std::isfinite(v); });
  if (any && !(finite && most > 0)) return Bent{};
  if (!finite || (!any && !(least > .25 * most))) return std::nullopt;
  for (std::size_t c = 0; c < 3; ++c) {
    depth[c] = (m[2] * back[c][0] + m[6] * back[c][1] + m[14] * back[c][2]) / det;
    for (std::size_t r = 0; r < 3; ++r) drawing[3 * c + r] = back[c][r] / det / most;
  }
  for (double& v : out) v /= most;
  return out;
}
// What a frame reads of it within the shutter, in the pixels that it is drawn on; with `any` no farther than a picture's size
// beyond it, and otherwise nothing where that would be more.
std::optional<Reach> reach_of(std::span<const Bent> moments, U width, U height, bool any) {
  const std::array<double, 2> size{double(width), double(height)};
  Reach r;
  r.hi[0] = width, r.hi[1] = height;
  const auto take = [&](const Bent& m) {
    if (m == Bent{}) return true;
    for (int corner = 0; corner < 4; ++corner) {
      const double x = corner & 1 ? width : 0, y = corner & 2 ? height : 0, w = m[2] * x + m[5] * y + m[8];
      if (!(w > 0)) {
        if (!any) return false;
        for (std::size_t a = 0; a < 2; ++a) r.lo[a] = -size[a], r.hi[a] = 2 * size[a];
        continue;
      }
      for (std::size_t a = 0; a < 2; ++a) {
        const double at = (m[a] * x + m[3 + a] * y + m[6 + a]) / w;
        r.lo[a] = std::min(r.lo[a], at), r.hi[a] = std::max(r.hi[a], at);
      }
    }
    return true;
  };
  const auto past = [&](std::size_t end, std::size_t before) {  // the shutter's first and its last, as moment_cards.slang goes on to them
    Bent m;
    for (std::size_t k = 0; k < 9; ++k) m[k] = 1.5 * moments[end][k] - .5 * moments[before][k];
    return m;
  };
  if (!std::ranges::all_of(moments, take) || !take(past(0, 1)) || !take(past(moments.size() - 1, moments.size() - 2))) return std::nullopt;
  for (std::size_t a = 0; a < 2; ++a) {
    if (!any && (r.lo[a] < -size[a] || r.hi[a] > 2 * size[a])) return std::nullopt;
    r.lo[a] = std::max(r.lo[a], -size[a]), r.hi[a] = std::min(r.hi[a], 2 * size[a]);
  }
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

scene::PictureContent content_of(const scene::Card& c) { return {.draws = c.content->draws, .groups = c.content->groups, .hash = c.content->hash}; }

// The pieces' bits (CardPictures::Plane), of `cards` in their order. A plane past those that have one each shares that of
// planes which are nowhere near it in the picture; and where there is none, of the one that is most like it.
void put_planes(CardPictures& p, double away) {
  p.planes.clear();
  struct Plane { U bit; std::array<std::array<double, 3>, 2> depth; std::vector<std::array<double, 4>> boxes; };
  std::vector<Plane> planes;
  std::map<U, U> known;  // the bit, by card
  // Whether no other plane with the bit has a card where this one is.
  const auto free = [&](U bit, const Plane* own, const std::array<double, 4>& box) {
    return std::ranges::all_of(planes, [&](const Plane& o) {
      return o.bit != bit || &o == own || std::ranges::all_of(o.boxes, [&](const auto& a) { return a[0] > box[2] || box[0] > a[2] || a[1] > box[3] || box[1] > a[3]; });
    });
  };
  for (CardPictures::Card& c : p.cards) {
    if (!c.leans) continue;
    if (const auto it = known.find(c.card); it != known.end()) {
      c.behind = it->second;
      continue;
    }
    auto box = c.sweep;
    for (std::size_t a = 0; a < 2; ++a) box[a] -= away, box[2 + a] += away;
    auto own = std::ranges::find_if(planes, [&](const Plane& o) { return one_plane(o.depth[0], c.depth_at[0]) && one_plane(o.depth[1], c.depth_at[1]) && free(o.bit, &o, box); });
    if (own == planes.end()) {
      U bit = U(planes.size());
      if (bit >= CardPictures::kPlaneBits)
        for (bit = 0; bit < CardPictures::kPlaneBits && !free(bit, nullptr, box);) ++bit;
      if (bit < CardPictures::kPlaneBits) {
        own = planes.insert(planes.end(), {bit, c.depth_at, {}});
      } else {
        const double x = .5 * (box[0] + box[2]), y = .5 * (box[1] + box[3]);
        own = std::ranges::min_element(planes, {}, [&](const Plane& o) {
          double by = 0;
          for (std::size_t v = 0; v < 2; ++v) by += std::fabs((o.depth[v][0] - c.depth_at[v][0]) * x + (o.depth[v][1] - c.depth_at[v][1]) * y + o.depth[v][2] - c.depth_at[v][2]);
          return by;
        });
      }
    }
    own->boxes.push_back(box);
    known[c.card] = c.behind = own->bit;
  }
  for (const Plane& o : planes) {
    if (std::ranges::count(planes, o.bit, &Plane::bit) == 1) p.planes.push_back({.bit = o.bit, .depth = o.depth});  // asked anywhere
    else
      for (const auto& box : o.boxes) p.planes.push_back({.bit = o.bit, .depth = o.depth, .box = box});
  }
}

// Those of the pictures that stand in light, as a sharp frame shows them.
void put_sheets(CardPictures& p, const scene::FrameDescription& d, U width, U height) {
  const scene::Scene3& s = *d.scene3;
  const auto in_light = [&](const CardPictures::Card& c) { return s.cards[c.card].domain == schema::RadiometricDomain::SceneReferred; };
  if (std::ranges::none_of(p.cards, in_light)) return;
  const SurfaceCamera camera = surface_camera(d.view->steps[0], width, height);
  for (const CardPictures::Card& c : p.cards) {
    CardPictures::Sheet& to = p.sheets.emplace_back();
    if (!in_light(c)) continue;
    const auto& plane = s.cards[c.card].plane[0];
    // What is square to its two ways and to its middle, each a place over its fourth number.
    const auto minor = [&](std::size_t a, std::size_t b, std::size_t c3) {
      const auto at = [&](std::size_t column, std::size_t row) { return double(plane[column + row]); };
      return at(0, a) * (at(4, b) * at(12, c3) - at(4, c3) * at(12, b)) - at(0, b) * (at(4, a) * at(12, c3) - at(4, c3) * at(12, a)) + at(0, c3) * (at(4, a) * at(12, b) - at(4, b) * at(12, a));
    };
    const std::array<double, 4> n{minor(1, 2, 3), -minor(0, 2, 3), minor(0, 1, 3), -minor(0, 1, 2)};
    const double size = std::hypot(n[0], n[1], n[2]);
    if (!(size > 0) || !std::isfinite(size)) continue;
    double off = -n[3] / size;
    for (std::size_t a = 0; a < 3; ++a) to.normal[a] = float(n[a] / size), off -= n[a] / size * double(camera.origin[a]);
    to.off = float(off);
    // The pixels over which its picture's tiles lie.
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (const auto& t : c.shown)
      for (int corner = 0; corner < 4; ++corner) {
        const double at[2] = {double(kTile) * (t.x + (corner & 1 ? t.x1 : t.x0)), double(kTile) * (t.y + (corner & 2 ? t.y1 : t.y0))};
        for (std::size_t a = 0; a < 2; ++a) {
          const double v = c.pixels[a] * at[0] + c.pixels[2 + a] * at[1] + c.pixels[4 + a];
          lo[a] = std::min(lo[a], v - 1), hi[a] = std::max(hi[a], v + 1);
        }
      }
    const std::array<double, 2> frame{double(width), double(height)};
    std::array<U, 2> from{}, up_to{};
    for (std::size_t a = 0; a < 2; ++a) {
      from[a] = U(std::clamp(lo[a], 0., frame[a])) / CardPictures::kSheetTile;
      up_to[a] = (U(std::ceil(std::clamp(hi[a], 0., frame[a]))) + CardPictures::kSheetTile - 1) / CardPictures::kSheetTile;
    }
    if (!(lo[0] <= hi[0]) || from[0] >= up_to[0] || from[1] >= up_to[1]) continue;
    const U across = up_to[0] - from[0], down = up_to[1] - from[1];
    to.places = p.sheet_places, to.tiles = p.sheet_tiles, to.corner = from[0] | from[1] << 16, to.size = across | down << 16;
    p.sheet_places += (across + 1) * (down + 1), p.sheet_tiles += across * down;
  }
  if (!p.sheet_places) p.sheets.clear();  // none of them shows
}

struct Ball {
  std::array<double, 3> at{};
  double radius = 0;
};
// About a box in a draw's own space, at some steps.
void grow(std::optional<Ball>& all, const regions::Box& box, const scene::Mat4& m) {
  Ball b;
  const auto place = [&](double x, double y, double z) { return std::array{m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]}; };
  b.at = place(.5 * (box.lo[0] + double(box.hi[0])), .5 * (box.lo[1] + double(box.hi[1])), .5 * (box.lo[2] + double(box.hi[2])));
  const auto away = [](const auto& a, const auto& c) { return std::hypot(a[0] - c[0], a[1] - c[1], a[2] - c[2]); };
  for (int k = 0; k < 8; ++k) b.radius = std::max(b.radius, away(place((k & 1 ? box.hi : box.lo)[0], (k & 2 ? box.hi : box.lo)[1], (k & 4 ? box.hi : box.lo)[2]), b.at));
  if (!all) return void(all = b);
  const double far = away(all->at, b.at);
  if (far + b.radius <= all->radius) return;
  if (far + all->radius <= b.radius) return void(all = b);
  const double radius = .5 * (far + all->radius + b.radius);
  for (std::size_t a = 0; a < 3; ++a) all->at[a] += (b.at[a] - all->at[a]) * (radius - all->radius) / far;
  all->radius = radius;
}
bool caster_rests(const scene::Draw3& t) {
  const auto alike = [&](const scene::Pose& m) { return m == t.model[0]; };
  return std::ranges::all_of(t.model, alike) && !t.copied && t.cut_by.empty() && !(t.shader && t.cut > 0) && (t.kind != scene::Draw3::Kind::Kernel || t.kernel.steps() < 2) && (!t.shape || t.shape->at.size() < 2);
}
// Where what casts shadows and is another at another moment of the shutter ever is in it; or nothing, where one may be anywhere.
std::optional<std::vector<Ball>> moving_casters(const scene::FrameDescription& d, loop::ResidentStore* store, const coverage2d::CpuResources& resources, const FormulaBox& about) {
  const scene::Scene3& s = *d.scene3;
  std::vector<Ball> out;
  std::vector<ir::Hash> meshes;
  std::vector<const scene::Draw3*> of_meshes;
  bool anywhere = false;
  // With all of the places at which rays meet it: of two that are known, a frame's rays go on beyond both (rays::Places).
  const auto grow_all = [&](std::optional<Ball>& all, const regions::Box& box, const scene::Draw3& t) {
    if (t.model.size() != 2 && !(s.middle && t.model.size() == 3)) return void(std::ranges::for_each(t.model, [&](const scene::Pose& m) { grow(all, box, scene::seen_from(m, s.origin)); }));
    const auto wide = [&](const scene::Pose& m) { std::array<double, 16> o; std::ranges::copy(scene::seen_from(m, s.origin), o.begin()); return o; };
    const scene::Between between(wide(t.model.front()), wide(t.model.back()));
    for (U k = 0; k < CardPictures::kMoments; ++k) {
      scene::Mat4 m;
      std::ranges::transform(between.at(16 * (k + .5) / CardPictures::kMoments), m.begin(), [](double v) { return float(v); });
      grow(all, box, m);
    }
  };
  s.each_draw([&](U, const scene::Draw3& t) {
    if (anywhere || !t.casts_shadows || t.domain != schema::RadiometricDomain::SceneReferred || caster_rests(t)) return;
    if (t.kind == scene::Draw3::Kind::Mesh && store && !t.copied) return void((meshes.push_back(t.mesh), of_meshes.push_back(&t)));
    std::optional<Ball> all;
    for (U k = 0; k < t.kernel.steps() && !anywhere; ++k) {
      const auto box = about && t.kind == scene::Draw3::Kind::Kernel && !t.copied ? about(t.kernel, k) : std::nullopt;
      if (!box) return void(anywhere = true);
      const auto& b = *box;
      grow_all(all, {{b[0], b[1], b[2]}, {b[3], b[4], b[5]}}, t);
    }
    if (all) out.push_back(*all);
  });
  if (anywhere) return std::nullopt;
  if (meshes.empty()) return out;
  const auto set = resident_meshes(*store, std::move(meshes), resources);
  for (std::size_t i = 0; i < of_meshes.size(); ++i) {
    std::optional<Ball> all;
    grow_all(all, packed_mesh(set->layout(set->place(i))).bounds, *of_meshes[i]);
    if (all) out.push_back(*all);
  }
  return out;
}
// The cards on which the light is the same all along the shutter, wherever the camera goes: they, the lamps and all that may stand between the two rest.
// A lamp that grows a little brighter meanwhile has the strength of the shutter's middle.
std::vector<bool> alike_lit(const scene::FrameDescription& d, const std::function<std::optional<std::vector<Ball>>()>& moving, const std::function<std::optional<std::array<double, 4>>(U card)>& box) {
  const scene::Scene3& s = *d.scene3;
  std::vector<bool> out(s.cards.size());
  for (const scene::Lamp& l : s.lamps)
    for (const auto& v : l.value.values) {
      const auto& o = l.value.values[0];
      if (v.direction != o.direction || v.place != o.place || v.at != o.at || v.radius != o.radius || v.angle != o.angle || v.softness != o.softness || v.specular != o.specular || v.diffuse != o.diffuse) return out;
      for (std::size_t a = 0; a < 3; ++a)
        if (const double x = double(v.color[a]) * v.strength, y = double(o.color[a]) * o.strength; std::fabs(x - y) > .1 * std::max(x, y)) return out;
    }
  std::optional<std::vector<Ball>> casters;
  bool known = false;
  for (U c = 0; c < s.cards.size(); ++c) {
    const scene::Card& card = s.cards[c];
    if (card.domain != schema::RadiometricDomain::SceneReferred || std::ranges::any_of(card.plane, [&](const auto& m) { return m != card.plane[0]; })) continue;
    if (!known) casters = moving(), known = true;
    if (!casters) return out;
    const auto b = casters->empty() ? std::nullopt : box(c);
    std::optional<Ball> sheet;
    if (b) grow(sheet, {{float((*b)[0]), float((*b)[1]), 0}, {float((*b)[2]), float((*b)[3]), 0}}, card.plane[0]);
    const auto in_way = [&](const Ball& o) {
      if (!sheet) return true;
      return std::ranges::any_of(s.lamps, [&](const scene::Lamp& l) {
        if (!l.casts_shadows) return false;
        const auto& v = l.value.values[0];
        const std::array<double, 3> off{o.at[0] - sheet->at[0], o.at[1] - sheet->at[1], o.at[2] - sheet->at[2]};
        // Along the axis from the sheet, and off it.
        const auto place = [&](const std::array<double, 3>& way) {
          const double t = off[0] * way[0] + off[1] * way[1] + off[2] * way[2];
          return std::array{std::hypot(off[0] - t * way[0], off[1] - t * way[1], off[2] - t * way[2]), t};
        };
        if (l.kind == schema::LightKind::Directional) {
          const double half = .5 * l.angular_size;
          if (half > 1.4) return true;
          const auto [aside, t] = place({v.direction[0], v.direction[1], v.direction[2]});
          return (aside - std::max(t, 0.) * std::tan(half)) * std::cos(half) <= sheet->radius + o.radius;
        }
        const bool ball = l.kind == schema::LightKind::Ball;
        const auto side = [&](std::size_t k) { return std::hypot(v.place[k], v.place[k + 1], v.place[k + 2]); };
        const double radius = ball ? v.radius : .5 * std::hypot(l.width * side(0), l.height * side(4));
        std::array<double, 3> way{};
        for (std::size_t a = 0; a < 3; ++a) way[a] = (ball ? v.at[a] : v.place[12 + a]) - sheet->at[a];
        const double far = std::hypot(way[0], way[1], way[2]), steep = (sheet->radius - radius) / far;
        if (!(std::fabs(steep) < .999)) return true;  // the one is in the other
        for (double& w : way) w /= far;
        // How far it is from all that lies between two balls.
        const auto [aside, t] = place(way);
        const double slope = std::sqrt(1 - steep * steep), along = slope * t - steep * aside;
        const double apart = along < 0 ? std::hypot(aside, t) - sheet->radius : along > slope * far ? std::hypot(aside, t - far) - radius : slope * aside + steep * t - sheet->radius;
        return apart <= o.radius;
      });
    };
    out[c] = std::ranges::none_of(*casters, in_way);
  }
  return out;
}

// Whether a sheet shows the same side to all of a shutter's eyes, and to none of them its edge.
bool one_side(const scene::Mat4& m, const std::vector<std::array<double, 4>>& eyes) {
  const std::array<double, 3> n{double(m[1]) * m[6] - double(m[2]) * m[5], double(m[2]) * m[4] - double(m[0]) * m[6], double(m[0]) * m[5] - double(m[1]) * m[4]};
  const double size = std::hypot(n[0], n[1], n[2]);
  double least = INFINITY, most = -INFINITY;
  for (const auto& e : eyes) {
    std::array<double, 3> way{e[0], e[1], e[2]};
    for (std::size_t a = 0; a < 3 && e[3] != 0; ++a) way[a] -= m[12 + a];
    const double up = (n[0] * way[0] + n[1] * way[1] + n[2] * way[2]) / (size * std::hypot(way[0], way[1], way[2]));
    least = std::min(least, up), most = std::max(most, up);
  }
  constexpr double kEdge = 1e-3;
  return least > kEdge || most < -kEdge;
}

// The same over a shutter: at each moment where the frame's pixels lie on each card's plane. `alike`, by card: alike_lit's.
// `held`: cards of a frame with more sheets than there is room for at each moment, asked at the middle of the shutter alone.
void put_swept(CardPictures& p, const scene::FrameDescription& d, U width, U height, const std::function<std::vector<bool>()>& alike, const std::vector<bool>& held = {}) {
  const scene::Scene3& s = *d.scene3;
  const auto in_light = [&](const CardPictures::Card& c) { return s.cards[c.card].domain == schema::RadiometricDomain::SceneReferred; };
  if (std::ranges::none_of(p.cards, in_light)) return;
  const U steps = U(scene::scene3_steps(d));
  using D4 = std::array<double, 4>;
  const auto between = [&](const auto& all, double moment, const auto& of) {  // as clip_at has it
    const auto at = [&](std::size_t k) { return of(all[std::min(k, all.size() - 1)]); };
    auto a = at(0);
    if (steps < 2 || all.size() < 2) return a;
    const double x = moment * steps - .5;
    const std::size_t from = std::min(std::size_t(std::max(x, 0.)), std::size_t(steps - 2));
    a = at(from);
    const auto b = at(from + 1);
    for (std::size_t k = 0; k < a.size(); ++k) a[k] = std::lerp(a[k], b[k], x - double(from));
    return a;
  };
  std::vector<D4> eyes;
  const auto place_of = [](const auto& m) { std::array<double, 16> o; std::ranges::copy(m, o.begin()); return o; };
  const std::optional<scene::EyeBetween> two = steps == 2 ? std::optional<scene::EyeBetween>(d.view->steps) : std::nullopt;
  for (U k = 0; k < CardPictures::kMoments; ++k) {
    const double moment = (k + .5) / CardPictures::kMoments;
    if (two) {
      const auto m = two->world_from_view(16 * moment);
      const bool perspective = d.view->steps[0].projection == schema::Projection::Perspective;
      eyes.push_back(perspective ? D4{m[12], m[13], m[14], 1} : D4{-m[8], -m[9], -m[10], 0});
      continue;
    }
    eyes.push_back(between(d.view->steps, moment, [&](const scene::CameraStep& c) {
      const SurfaceCamera eye = surface_camera(c, width, height);
      const auto& v = eye.perspective != 0 ? eye.origin : eye.ahead;
      return D4{v[0], v[1], v[2], eye.perspective};
    }));
  }
  for (U k = 0; k < CardPictures::kMoments; ++k)
    for (std::size_t a = 0; a < 4; ++a) p.eyes[k][a] = float(eyes[k][a]);
  const std::vector<bool> once = alike();
  std::map<U, CardPictures::Swept> known;
  for (const CardPictures::Card& c : p.cards) {
    CardPictures::Swept& to = p.swept.emplace_back();
    if (!in_light(c) || c.shown.empty()) continue;
    if (const auto it = known.find(c.card); it != known.end()) {
      to = it->second;
      continue;
    }
    std::array<CardPictures::Then, CardPictures::kMoments> thens;
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    // Takes in the pixels over which its picture's tiles lie with this map to its cells. Of one that leans the cells are pixels of another
    // moment: wherever it goes.
    const auto lies = [&](const CellsAt& to_cells) {
      const auto& t = to_cells.turn;
      const double det = double(t[0]) * t[3] - double(t[1]) * t[2];
      if (c.leans || !(std::fabs(det) > 0)) return void((lo[0] = c.sweep[0] - 2, lo[1] = c.sweep[1] - 2, hi[0] = c.sweep[2] + 2, hi[1] = c.sweep[3] + 2));
      for (const auto& s : c.shown)
        for (int corner = 0; corner < 4; ++corner) {
          const double x = kTile * (s.x + (corner & 1 ? s.x1 : s.x0)) - to_cells.from[0], y = kTile * (s.y + (corner & 2 ? s.y1 : s.y0)) - to_cells.from[1];
          const double at[2] = {(t[3] * x - t[2] * y) / det + .5, (t[0] * y - t[1] * x) / det + .5};
          for (std::size_t a = 0; a < 2; ++a) lo[a] = std::min(lo[a], at[a] - 1), hi[a] = std::max(hi[a], at[a] + 1);
        }
    };
    // Before the first moment and after the last a reader goes on by half of what lies between two (moment_cards.slang's MomentPlace).
    const auto beyond = [&](U end, U next) {
      CellsAt to_cells = cells_at(c, end);
      const CellsAt by = cells_at(c, next);
      for (std::size_t a = 0; a < 4; ++a) to_cells.turn[a] += .5f * (to_cells.turn[a] - by.turn[a]);
      for (std::size_t a = 0; a < 2; ++a) to_cells.from[a] += .5f * (to_cells.from[a] - by.from[a]);
      lies(to_cells);
    };
    beyond(0, 1), beyond(CardPictures::kMoments - 1, CardPictures::kMoments - 2);
    for (U k = 0; k < CardPictures::kMoments; ++k) {
      const double moment = (k + .5) / CardPictures::kMoments;
      CardPictures::Then& then = thens[k];
      const CellsAt cells = cells_at(c, k);
      std::ranges::copy(cells.turn, then.turn), std::ranges::copy(cells.from, then.cells), std::ranges::copy(cells.bend, then.bend);
      if (!c.leans) then.bend[2] = 1;
      for (std::size_t a = 0; a < 4; ++a) then.eye[a] = float(eyes[k][a]);
      const Clip m = clip_at(d, c.card, steps, moment, width, height);
      const auto& plane = s.cards[c.card].plane;
      const std::array<double, 16> world = two && plane.size() > 1 ? place_of(scene::Between(place_of(plane.front()), place_of(plane.back())).at(16 * moment)) : between(plane, moment, place_of);
      // Of a pixel (x, y, 1) the card's own (x, y, 1), over how far ahead that is.
      std::array<std::array<double, 3>, 3> row;
      for (std::size_t a = 0; a < 3; ++a) {
        const std::size_t c3 = a == 2 ? 12 : 4 * a;
        row[0][a] = (m[c3] + m[c3 + 3]) * .5 * width, row[1][a] = (m[c3 + 3] - m[c3 + 1]) * .5 * height, row[2][a] = m[c3 + 3];
      }
      const auto cross = [](const auto& a, const auto& b) { return std::array{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
      const std::array back{cross(row[1], row[2]), cross(row[2], row[0]), cross(row[0], row[1])};
      const double det = row[0][0] * back[0][0] + row[0][1] * back[0][1] + row[0][2] * back[0][2];
      std::array<D4, 3> of{};
      double most = 0;
      for (std::size_t x = 0; x < 3; ++x) {
        for (std::size_t r = 0; r < 3; ++r) of[x][r] = (world[r] * back[x][0] + world[4 + r] * back[x][1] + world[12 + r] * back[x][2]) / det;
        of[x][3] = back[x][2] / det;
      }
      for (int corner = 0; corner < 4; ++corner) most = std::max(most, of[0][3] * (corner & 1 ? width : 0) + of[1][3] * (corner & 2 ? height : 0) + of[2][3]);
      const bool there = most > 0 && std::isfinite(most);  // else edge on, or behind the camera: nobody asks
      for (std::size_t r = 0; r < 4 && there; ++r) then.across[r] = float(of[0][r] / most), then.down[r] = float(of[1][r] / most), then.from[r] = float(of[2][r] / most);
      lies(cells);
    }
    if (!(lo[0] <= hi[0])) continue;
    const std::array<double, 2> frame{double(width), double(height)};
    std::array<U, 2> from{}, up_to{};
    to.moments = CardPictures::kMoments;
    double beside = 0;  // where the first pixel lies among the tiles
    const bool still = once[c.card], holds = !still && !held.empty() && held[c.card];
    if ((still || holds) && one_side(s.cards[c.card].plane[0], eyes)) {
      CardPictures::Then then = thens[CardPictures::kMoments / 2];
      // How far a place of the sheet that the frame shows goes.
      using D3 = std::array<double, 3>;
      const auto rows = [](const CardPictures::Then& t) { return std::array<D3, 3>{{{t.turn[0], t.turn[1], t.bend[0]}, {t.turn[2], t.turn[3], t.bend[1]}, {t.cells[0], t.cells[1], t.bend[2]}}}; };
      const auto back_of = [&](const CardPictures::Then& t) {
        const auto m = rows(t);
        const auto cross = [](const D3& a, const D3& b) { return D3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
        const std::array<D3, 3> r{cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1])};
        const double det = m[0][0] * r[0][0] + m[0][1] * r[0][1] + m[0][2] * r[0][2];
        std::array<D3, 3> o{};  // by columns: of a cell's x, its y and 1
        for (std::size_t a = 0; a < 3; ++a)
          for (std::size_t b = 0; b < 3; ++b) o[a][b] = r[b][a] / det;
        return o;
      };
      const auto through = [](const std::array<D3, 3>& m, double x, double y) { D3 o; for (std::size_t a = 0; a < 3; ++a) o[a] = m[0][a] * x + m[1][a] * y + m[2][a]; return o; };
      auto back = back_of(then);
      double goes = 0;
      const auto gone = [&](const CardPictures::Then& at_) {
        for (int corner = 0; corner < 4; ++corner) {
          const double x = std::clamp((corner & 1 ? hi : lo)[0], 0., frame[0]), y = std::clamp((corner & 2 ? hi : lo)[1], 0., frame[1]);
          const D3 cell = through(rows(at_), x, y), at = through(back, cell[0] / cell[2], cell[1] / cell[2]);
          const double by = std::max(std::fabs(at[0] / at[2] - x), std::fabs(at[1] / at[2] - y));
          goes = std::max(goes, cell[2] > 0 && at[2] > 0 && std::isfinite(by) ? by : INFINITY);
        }
      };
      std::ranges::for_each(thens, gone);
      for (const auto [end, next] : {std::array<std::size_t, 2>{0, 1}, {CardPictures::kMoments - 1, CardPictures::kMoments - 2}}) {  // as SheetThen::before
        CardPictures::Then t = thens[end];
        for (std::size_t a = 0; a < 4; ++a) t.turn[a] += .5f * (t.turn[a] - thens[next].turn[a]), t.cells[a] += .5f * (t.cells[a] - thens[next].cells[a]), t.bend[a] += .5f * (t.bend[a] - thens[next].bend[a]);
        gone(t);
      }
      // One that goes by faster is asked at each moment: the tiles would have to reach far past the frame.
      constexpr double kFarthest = 512;
      if (goes + 8 <= kFarthest && std::isfinite(back[0][0] + back[1][1] + back[2][2])) {
        beside = std::ceil((goes + 8) / CardPictures::kSheetTile) * CardPictures::kSheetTile;
        for (std::size_t a = 0; a < 4; ++a) then.from[a] -= float(beside * (double(then.across[a]) + then.down[a]));
        for (std::size_t a = 0; a < 2; ++a) then.cells[a] -= float(beside * (double(then.turn[a]) + then.turn[2 + a]));
        then.bend[2] -= float(beside * (double(then.bend[0]) + then.bend[1]));
        thens[0] = then, to.moments = 1, to.held = holds;
        for (std::size_t a = 0; a < 3; ++a) {
          const D3 o{back[a][0] + beside * back[a][2], back[a][1] + beside * back[a][2], back[a][2]};
          for (std::size_t b = 0; b < 3; ++b) to.back[a][b] = float(o[b]);
        }
      }
    }
    for (std::size_t a = 0; a < 2; ++a) {
      const double most = frame[a] + 2 * beside;
      from[a] = U(std::clamp(lo[a], 0., most)) / CardPictures::kSheetTile;
      up_to[a] = (U(std::ceil(std::clamp(hi[a] + 2 * beside, 0., most))) + CardPictures::kSheetTile - 1) / CardPictures::kSheetTile;
    }
    if (from[0] >= up_to[0] || from[1] >= up_to[1]) continue;
    const U across = up_to[0] - from[0], down = up_to[1] - from[1];
    to.places = p.sheet_places, to.tiles = p.sheet_tiles, to.corner = from[0] | from[1] << 16, to.size = across | down << 16;
    to.first = U(p.thens.size()), to.table = c.table;
    p.sheet_places += to.moments * (across + 1) * (down + 1), p.sheet_tiles += to.moments * across * down;
    p.thens.insert(p.thens.end(), thens.begin(), thens.begin() + to.moments);
    known[c.card] = to;
  }
  if (p.thens.empty()) p.swept.clear();  // none of them shows
}
// Where they are more than one list has: of those that show least the light of the shutter's middle, until the rest fit.
void put_swept_in_room(CardPictures& p, const scene::FrameDescription& d, U width, U height, const std::function<std::vector<bool>()>& alike) {
  put_swept(p, d, width, height, alike);
  if (p.sheet_places <= kMostAsked) return;
  std::map<U, std::uint64_t> asks;
  for (std::size_t k = 0; k < p.swept.size(); ++k)
    if (const auto& w = p.swept[k]; w.moments > 1) asks[p.cards[k].card] = std::uint64_t(w.across() + 1) * (w.down() + 1);
  std::vector<std::pair<std::uint64_t, U>> least;
  for (const auto& [card, places] : asks) least.push_back({places, card});
  std::ranges::sort(least);
  std::vector<bool> held(d.scene3->cards.size());
  std::uint64_t left = p.sheet_places;
  for (const auto& [places, card] : least) {
    if (left <= kMostAsked) break;
    held[card] = true, left -= places * (CardPictures::kMoments - 1);
  }
  p.swept.clear(), p.thens.clear(), p.sheet_places = p.sheet_tiles = 0;
  put_swept(p, d, width, height, alike, held);
}

// It has no other form: no paths have its paints, or the shadows that fall on it.
bool picture_alone(const scene::Card& c, bool lit) {
  return (lit && c.domain == schema::RadiometricDomain::SceneReferred) || only_as_picture(c.content->draws, c.content->groups);
}
using Barred = std::vector<bool>;  // those drawn from their paths whatever they are
std::shared_ptr<CardPictures> read_cards(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                                         const std::shared_ptr<coverage2d::LayerCells>& cells, coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft,
                                         bool ordered, bool shutter, bool lit, const Barred& barred, U step, const std::function<std::vector<bool>()>& alike) {
  const auto& scene_cards = d.scene3->cards;
  const std::size_t n = scene_cards.size();
  const U steps = U(scene::scene3_steps(d));
  auto out = std::make_shared<CardPictures>();
  out->ordered = ordered, out->shutter = shutter;
  out->pictured.resize(n), out->nearer.assign(n, 1);
  const std::array<U, 2> seen_at = shutter ? shutter_steps(steps) : std::array<U, 2>{0, 0};
  std::vector<std::vector<Placed>> at(n);  // by card, then by step
  std::vector<bool> leans(n), alone(n);    // not as one parallel to the picture; one that is a picture or nothing
  std::vector<U> order;                    // the others
  // Where one that is parallel to the picture lies at the shutter's moments, then at its first and its last, as
  // moment_cards.slang goes on to them; nothing where it isn't between what the camera sees throughout.
  const auto moments_of = [&](U c) -> std::optional<std::vector<Affine>> {
    std::vector<Affine> moments;
    if (!std::ranges::all_of(at[c], &Placed::seen)) return std::nullopt;
    for (U k = 0; shutter && k < CardPictures::kMoments; ++k) {
      const auto m = at_moment(d, c, at[c], (k + .5) / CardPictures::kMoments, width, height);
      if (!m) return std::nullopt;
      moments.push_back(*m);
    }
    if (shutter)
      for (const auto& [end, before] : {std::pair<std::size_t, std::size_t>{0, 1}, {CardPictures::kMoments - 1, CardPictures::kMoments - 2}}) {
        Affine m;
        for (std::size_t a = 0; a < 6; ++a) m[a] = 1.5 * moments[end][a] - .5 * moments[before][a];
        moments.push_back(m);
      }
    return moments;
  };
  const auto shown = [&](U c, const std::vector<Affine>& moments) { return reach_of(at[c][seen_at[0]].to, moments, width, height); };
  for (U c = 0; c < n; ++c) {
    alone[c] = (lit || scene_cards[c].domain == schema::RadiometricDomain::DisplayReferred) && picture_alone(scene_cards[c], lit);
    for (U s = 0; s < (shutter ? steps : 1); ++s) at[c].push_back(placed(d, c, shutter ? s : step, width, height));
    leans[c] = !std::ranges::all_of(at[c], &Placed::parallel);
    if (!leans[c] && shutter && alone[c]) {  // it has no other form
      const auto moments = moments_of(c);
      leans[c] = !moments || !shown(c, *moments) || !between_planes(clip_at(d, c, steps, 0, width, height)) || !between_planes(clip_at(d, c, steps, 1, width, height));
    }
    if (const Placed& p = at[c][seen_at[0]]; !leans[c] && alone[c] && p.seen) leans[c] = !scene::reads_kept(p.to);  // turned and stretched: no kept layer is read so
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
  const auto takes = [&](U c) {
    const auto& card = scene_cards[c];
    return (lit || card.domain == schema::RadiometricDomain::DisplayReferred) && !card.content->draws.empty() && (barred.empty() || !barred[c]);
  };
  // The chain of ranks must hold throughout, even for a card that comes forward and goes back
  // between the two views. One that breaks it has a plane bit and may be cut. A card that flies by the camera has no
  // picture (below) and no place in the chain, where nothing would lie behind it.
  std::vector<card_order::Sweep> lying(shutter ? n : 0);
  if (shutter) {
    std::optional<U> last;
    for (const U c : order) {
      if (leans[c] || !takes(c) || !moments_of(c)) continue;
      auto& sweep = lying[c];
      for (U k = 0; k < kMoments; ++k) {
        const auto m = clip_at(d, c, steps, (k + .5) / kMoments, width, height);
        sweep.depth[k + 1][2] = m[14] / m[15];
      }
      sweep.extend();
      if (last) {
        for (std::size_t v = 0; v < 2; ++v) leans[c] = leans[c] || depths[v][c] > depths[v][*last];
        for (std::size_t i = 0; i < sweep.depth.size(); ++i) {
          const double z = lying[*last].depth[i][2];
          if (sweep.depth[i][2] > z + (c > *last ? -1 : 1) * kPlane * std::fabs(z)) leans[c] = true;  // one that lands on it is before it too
        }
      }
      if (!leans[c]) last = c;
    }
  }
  std::erase_if(order, [&](U c) { return bool(leans[c]); });
  // One of these that is parallel to the picture all the same keeps its place among those that are read as such.
  const auto leaning_at = [&](U c, std::size_t v) {
    auto lean = leaning(d, c, shutter ? seen_at[v] : step, width, height);
    if (lean && depths[v][c] > 0) lean->depth = {0, 0, depths[v][c]};
    return lean;
  };
  struct Motion {
    std::optional<Leaning> reference;
    std::array<Depth, 2> views;
    std::array<Bent, kMoments> bent{};
    std::vector<CardPictures::Cut> clips;
    bool refused = false;
  };
  std::vector<std::optional<Motion>> motion(shutter ? n : 0);
  const auto sweep = [&](U c, const std::array<double, 4>& box) {
    std::array<Bent, kMoments> back{};
    if (!leans[c]) {
      const auto moments = moments_of(c);
      if (!moments) return;
      for (U k = 0; k < kMoments; ++k) {
        const auto m = coverage2d::maps::inverse((*moments)[k]);
        if (!m) return;
        back[k] = {(*m)[0], (*m)[1], 0, (*m)[2], (*m)[3], 0, (*m)[4], (*m)[5], 1};
      }
    } else {
      auto& moving = motion[c].emplace();
      auto a = leaning_at(c, 0), b = leaning_at(c, 1);
      if ((!a || !b) && !alone[c]) return void(moving.refused = true);
      for (U s = 0; s < steps && !a && !b; ++s) b = leaning(d, c, s, width, height);
      if (!a && !b) return;
      moving.views = {(a ? a : b)->depth, (b ? b : a)->depth};
      const auto least = [&](const Depth& row) {
        return row[2] + row[0] * box[row[0] < 0 ? 2 : 0] + row[1] * box[row[1] < 0 ? 3 : 1];
      };
      // Whether the frame shows some of it at a step, between the camera's planes.
      const auto shows = [&](const Leaning& l, U at_step) {
        std::array<Bent, kMoments> there;
        Depth unused;
        if (!bent(l.map, card_clip(d, c, width, height, at_step), width, height, true, there[0], unused)) return false;
        std::ranges::fill(there, Bent(there[0]));
        return std::ranges::all_of(l.map.keep, [&](const Depth& r) { return least({-r[0], -r[1], -r[2]}) <= 0; }) && !card_order::swept(box, there, width, height).empty();
      };
      moving.reference = a ? a : b;
      if (alone[c] && !(a && shows(*a, seen_at[0]))) {  // it is drawn once, so where it can be seen
        bool found = b && shows(*b, seen_at[1]);
        if (found) moving.reference = b;
        for (U s = 0; s < steps && !found; ++s)
          if (const auto l = leaning(d, c, s, width, height); l && shows(*l, s)) moving.reference = l, found = true;
      }
      auto& map = moving.reference->map;
      std::array<bool, 2> changes{}, outside{};
      for (U k = 0; k < kMoments; ++k) {
        const Clip m = clip_at(d, c, steps, (k + .5) / kMoments, width, height);
        const auto there = bent(map, m, width, height, alone[c], back[k], lying[c].depth[k + 1]);
        if (!there) return void(moving.refused = true);
        moving.bent[k] = *there;
        const Depth near{m[3] - m[2], m[7] - m[6], m[15] - m[14]}, far{m[2], m[6], m[14]};
        for (std::size_t i = 0; i < 2; ++i) {
          const Depth& row = i ? far : near;
          changes[i] |= row != map.keep[i];
          outside[i] |= least(row) < 0 || least(map.keep[i]) < 0;
        }
      }
      lying[c].extend();
      // Draw all that any moment can see. A moving near or far edge cuts that drawing when it is read,
      // just as another card does. A fixed edge keeps the drawing's own coverage.
      for (std::size_t i = 2; i-- > 0;) {
        if (!changes[i]) continue;
        CardPictures::Cut cut;
        auto line = lying[c].depth;
        if (!i)
          for (auto& r : line) r = {-r[0], -r[1], 1 - r[2]};
        cut.first = line.front(), cut.last = line.back();
        cut.moments.assign(line.begin() + 1, line.end() - 1);
        const auto past = [&](const Depth& r) { return r[2] + std::min(0., r[0] * width) + std::min(0., r[1] * height) < 0; };
        if (!outside[i] && !past(cut.first) && !past(cut.last)) continue;
        map.keep.erase(map.keep.begin() + std::ptrdiff_t(i));
        moving.clips.push_back(std::move(cut));
      }
    }
    lying[c].at = card_order::swept(box, back, width, height);
  };
  std::vector<U> asked = order;
  for (U c = U(n); c-- > 0;)
    if (leans[c]) asked.push_back(c);
  // How often each is there, in the order of the pictures.
  std::vector<card_order::Piece> pieces;
  if (!shutter) {
    if (!ordered) std::ranges::sort(order, std::ranges::greater{});
    for (const U c : order) pieces.push_back({.card = c});
    for (U c = U(n); c-- > 0;)
      if (leans[c]) pieces.push_back({.card = c, .leans = true});
  } else {
    std::vector<U> leaning_ones;
    for (U c = U(n); c-- > 0;)
      if (leans[c] && takes(c)) leaning_ones.push_back(c);
    if (!leaning_ones.empty())
      for (const U c : asked) {
        if (!takes(c)) continue;
        if (const auto box = cells->box(content_of(scene_cards[c]), resources)) sweep(c, *box);
      }
    const std::size_t others = std::size_t(std::ranges::count_if(order, [&](U c) { return !takes(c); }));  // no pictures
    pieces = card_order::arrange(lying, order, leaning_ones, width, height, CardPictures::kMost + others);
  }
  std::ranges::stable_partition(asked, [&](U c) { return bool(alone[c]); });  // what has no other form has room first
  std::vector<U> parts(n);  // pieces of each
  for (const auto& p : pieces) ++parts[p.card];

  std::vector<std::array<double, 3>> planes;  // the depths of those that lean, in a frame without a shutter
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> inputs;
  std::vector<std::optional<CardPictures::Card>> made(n);
  std::size_t taken = 0;
  // Cells drawn for the frame; cards past it keep to their paths, and those that have none may take as much again.
  std::int64_t room = 16 * std::int64_t(width) * height;
  const auto fits = [&](U c, std::int64_t count) { return count <= room + (alone[c] ? 16 * std::int64_t(width) * height : 0); };
  const auto put = [&](U c, CardPictures::Card o) {
    for (const auto& s : o.shown) out->tiles += parts[c] * std::uint64_t(s.x1 - s.x0) * (s.y1 - s.y0);
    taken += parts[c];
    made[c] = std::move(o);
  };
  // One at an angle to the picture, as far as it is seen. False: it isn't read as a picture.
  const auto lean_one = [&](U c) {
    const auto& card = scene_cards[c];
    if (shutter && !motion[c]) return true;
    if (shutter && motion[c]->refused) return false;
    auto lean = shutter ? motion[c]->reference : leaning_at(c, 0);
    if (!lean) return true;  // edge on: nothing to see
    CardPictures::Card o;
    std::array<int, 2> before{};
    int across = int(width), down = int(height);
    if (shutter) {  // drawn on the first view's pixels, as far as the frame reads it at any moment
      o.bent = motion[c]->bent;
      const bool moves = std::ranges::any_of(o.bent, [&](const Bent& m) { return m != o.bent[0]; });
      const auto reach = reach_of(o.bent, width, height, alone[c]);
      if (!reach) return false;
      const double round = moves ? 2 : -1e-6;  // as draw_for
      const auto past = [&](std::size_t a) { return int(kTile * std::ceil(std::max(0., reach->lo[a] < 0 ? round - reach->lo[a] : 0.) / kTile)); };
      before = {past(0), past(1)};
      across = int(std::ceil(reach->hi[0] + round)) + before[0], down = int(std::ceil(reach->hi[1] + round)) + before[1];
      for (std::size_t k = 0; k < 3; ++k) lean->map.x[k] += before[0] * lean->map.w[k], lean->map.y[k] += before[1] * lean->map.w[k];
    }
    const auto one = coverage2d::plane_card(content_of(card), lean->map, across, down, resources);
    if (!one) return false;
    if (!one->place.across) return true;
    std::int64_t cells_drawn = std::int64_t(one->place.drawn_across) * one->place.drawn_down * LAYER_TILE * LAYER_TILE;
    for (const auto& row : one->rows) cells_drawn += std::int64_t(row.place.drawn_across) * row.place.drawn_down * LAYER_TILE * LAYER_TILE;
    if (!fits(c, cells_drawn)) return false;
    auto input = coverage2d::DrawnCards::lay(*one, resources, paths, soft);
    if (!input.upload) return false;  // the front passes don't take it
    room -= cells_drawn;
    const auto bent_ = o.bent;
    o = read_drawn(one->place, {1, 0, 0, 1, 0, 0}, before, U(drawn.size()));
    if (shutter) {
      o.depth_at = motion[c]->views;
      o.cuts = std::move(motion[c]->clips);
      for (const auto& q : lying[c].at)
        for (std::size_t a = 0; a < 2; ++a) o.sweep[a] = std::min(o.sweep[a], q[a]), o.sweep[2 + a] = std::max(o.sweep[2 + a], q[a]);
      if (lying[c].at.empty()) o.sweep = {0, 0, double(width), double(height)};
    }
    for (std::size_t k = 0; shutter && k < CardPictures::kMoments; ++k) {
      o.bent[k] = bent_[k];  // to its own cells
      for (std::size_t c3 = 0; c3 < 3; ++c3)
        for (std::size_t a = 0; a < 2; ++a) o.bent[k][3 * c3 + a] -= o.pixels[4 + a] * o.bent[k][3 * c3 + 2];
    }
    const auto depth = depth_of(planes, lean->depth);
    for (std::size_t k = 0; k < 3; ++k) o.plane[k] = float(depth[k]);
    o.card = c, o.leans = true;
    drawn.push_back(*one), inputs.push_back(std::move(input));
    put(c, std::move(o));
    return true;
  };
  for (const U c : asked) {
    if (!takes(c)) continue;
    const auto& card = scene_cards[c];
    if (taken + std::max(parts[c], 1u) > CardPictures::kMost) continue;
    if (leans[c]) {
      out->pictured[c] = lean_one(c);
      continue;
    }
    if (std::ranges::none_of(at[c], &Placed::seen)) {  // behind the camera, nearer or farther than it sees, or without a size
      out->pictured[c] = true;
      continue;
    }
    const Affine& to = at[c][seen_at[0]].to;
    const auto moments = moments_of(c);
    if (!moments) continue;
    const bool moves = std::ranges::any_of(*moments, [&](const Affine& m) { return m != to; });
    const auto reach = shown(c, *moments);
    if (!reach) continue;
    const auto content = std::make_shared<const scene::PictureContent>(content_of(card));
    const auto box = cells->box(*content, resources);
    CardPictures::Card o;
    // One that shrinks to less than two thirds within the shutter would need more cells than are drawn for a pixel.
    const bool upright = std::ranges::all_of(at[c], [&](const Placed& p) { return std::fabs(p.to[1]) + std::fabs(p.to[2]) == 0; }) &&
                         std::ranges::all_of(*moments, [&](const Affine& m) { return std::min(m[0] / to[0], m[3] / to[3]) > 1 / 1.5; });
    if (!box) {
      o = read_drawn({}, to, {}, 0);
    } else if (!card.still && upright) {
      const Drawn one = draw_for(content, *box, to, *reach, moves);
      const coverage2d::LayerPlace& place = one.card.place;
      if (place.across) {
        const std::int64_t cells_drawn = std::int64_t(place.drawn_across) * place.drawn_down * LAYER_TILE * LAYER_TILE;
        if (!fits(c, cells_drawn)) continue;
        auto input = coverage2d::DrawnCards::lay(one.card, resources, paths, soft);
        if (!input.upload) continue;  // the front passes don't take it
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
        for (U k = 0; k < CardPictures::kMoments; ++k) o.moments[k] = coverage2d::maps::after((*moments)[k], coverage2d::maps::after(*cells_from, o.pixels));
    put(c, std::move(o));
  }
  if (const auto it = std::ranges::find(out->pictured, true); !taken && it != out->pictured.end()) {  // none that shows anything: one that says so
    const U c = U(it - out->pictured.begin());
    CardPictures::Card o = read_drawn({}, {1, 0, 0, 1, 0, 0}, {}, 0);
    o.card = c, made[c] = std::move(o), pieces = {{.card = c}};
  }
  const auto kept = U(out->layers.names.size());
  for (auto& o : made) {
    if (!o) continue;
    while (out->words.size() % 4) out->words.push_back(0);  // the place is read by fours
    o->table = U(out->words.size());
    auto table = o->view->table();
    if (o->drawn) {  // the kept ones' products go before theirs
      for (std::size_t k = 0; k < o->view->parts.size(); ++k) table[LAYER_PLACE_WORDS + k * LAYER_PART_WORDS + PART_PRODUCT] += kept;
      for (auto& s : o->shown) s.product += kept;
    }
    out->words.insert(out->words.end(), table.begin(), table.end());
  }
  for (auto& p : pieces) {
    if (!made[p.card]) continue;
    CardPictures::Card& o = out->cards.emplace_back(*made[p.card]);
    o.cuts.insert(o.cuts.end(), p.cuts.begin(), p.cuts.end());
    if (!o.leans) ++out->upright;
  }
  if (shutter) allow_lookup(*out, 0);
  if (lit) shutter ? put_swept_in_room(*out, d, width, height, alike) : put_sheets(*out, d, width, height);
  if (!drawn.empty()) out->drawn = std::make_shared<coverage2d::DrawnCards>(std::move(drawn), std::move(inputs));
  return out;
}
}  // namespace

std::vector<std::uint64_t> CardPictures::addresses(const std::function<std::uint64_t(std::size_t maker)>& at) const {
  std::vector<std::uint64_t> to;
  const std::size_t kept = layers.names.size();
  for (std::size_t i = 0; i < kept; ++i) to.push_back(at(i));
  if (drawn)
    for (const auto& card : drawn->laid()) to.push_back(at(kept + card.maker) + card.first);
  return to;
}
CellsAt cells_at(const CardPictures::Card& c, U k) {
  CellsAt to;
  if (c.leans) {
    auto cells = c.bent[k];
    for (std::size_t r = 0; r < 3; ++r) {
      cells[6 + r] += .5 * (cells[r] + cells[3 + r]);
      to.bend[r] = float(cells[3 * r + 2]);
    }
    for (std::size_t a = 0; a < 2; ++a) to.turn[a] = float(cells[a]), to.turn[2 + a] = float(cells[3 + a]), to.from[a] = float(cells[6 + a]);
  } else if (!c.shown.empty()) {
    if (const auto cells = coverage2d::maps::inverse(c.moments[k])) {
      for (std::size_t a = 0; a < 4; ++a) to.turn[a] = float((*cells)[a]);
      for (std::size_t a = 0; a < 2; ++a) to.from[a] = float(.5 * ((*cells)[a] + (*cells)[2 + a]) + (*cells)[4 + a]);
    }
  }
  return to;
}
void allow_lookup(CardPictures& p, double pixels) { put_planes(p, pixels + 4); }  // cubic read and the card's own border

std::shared_ptr<const CardPictures> card_pictures(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                                                  const std::shared_ptr<coverage2d::LayerCells>& cells, std::shared_ptr<coverage2d::bin::PathStore> paths,
                                                  std::shared_ptr<coverage2d::SoftStore> soft, bool ordered, bool shutter, loop::ResidentStore* store,
                                                  const FormulaBox& about, U step, bool lit) {
  if (lit && (!d.view || d.view->steps.empty())) throw std::invalid_argument("cards that stand in light are read as pictures of a view alone");
  if (!d.scene3 || d.scene3->cards.empty()) return nullptr;
  Barred barred;
  std::optional<std::vector<bool>> known_alike;
  const auto alike = [&] {
    if (!known_alike) known_alike = alike_lit(d, [&] { return moving_casters(d, store, resources, about); }, [&](U c) -> std::optional<std::array<double, 4>> {
      const auto box = cells->box(content_of(d.scene3->cards[c]), resources);
      if (!box) return std::nullopt;
      return std::array<double, 4>{(*box)[0], (*box)[1], (*box)[2], (*box)[3]};
    });
    return *known_alike;
  };
  auto out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, lit, barred, step, alike);
  if (!shutter) {
    // Of cards that lean in one plane all are pictures or none is: a picture's depth and that of paths don't tie to the bit.
    std::vector<std::pair<U, std::array<double, 3>>> lean;
    for (U c = 0; c < d.scene3->cards.size(); ++c)
      if (!d.scene3->cards[c].content->draws.empty() && !placed(d, c, step, width, height).parallel)
        if (const auto at = leaning(d, c, step, width, height)) lean.push_back({c, at->depth});
    for (const auto& [paths, plane] : lean) {
      if (out->has(paths)) continue;
      for (const auto& [c, own] : lean)
        if (out->has(c) && !picture_alone(d.scene3->cards[c], lit) && one_plane(plane, own)) barred.resize(d.scene3->cards.size()), barred[c] = true;
    }
    if (!barred.empty()) {
      for (const auto& [c, own] : lean)
        if (!out->has(c)) barred[c] = true;  // one that had no room before may have it now
      out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, lit, barred, step, alike);
    }
  }
  // The pixels that ask for themselves always have room (sheet_table.slang's takePlaces); the corners of more than a hundred cards that each
  // fill a picture of 3840 x 2160 don't. Drawn from their paths they would all lose their shadows, from one frame to the next.
  if (lit && out && out->sheet_places > kMostAsked)
    throw std::invalid_argument("the cards that stand in the scene's light cover more than " + std::to_string(std::uint64_t(kMostAsked) * CardPictures::kSheetTile * CardPictures::kSheetTile / (std::uint64_t(width) * height)) +
                                " whole pictures of this size in one frame, which is more than their light is asked for: show fewer of them at once, or make a picture of those that lie behind the others");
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
      const auto box = cells->box(content_of(cards[c]), resources);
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
      std::vector<bool> known(cards.size());  // one may have several pieces
      if (!sheet.empty())
        for (const auto& o : out->cards) {
          if (known[o.card] || picture_alone(cards[o.card], lit)) continue;
          known[o.card] = true;
          if (const auto own = extent(o.card)) pictures.push_back({o.card, o.leans ? &o : nullptr, *own});
        }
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
        out = read_cards(d, width, height, resources, cells, paths.get(), soft.get(), ordered, shutter, lit, barred, step, alike);
      }
    }
  }
  return out->cards.empty() ? nullptr : out;
}

CardFrames card_frames(const scene::FrameDescription& d, U width, U height, const coverage2d::CpuResources& resources,
                       const std::shared_ptr<coverage2d::LayerCells>& cells, std::shared_ptr<coverage2d::bin::PathStore> paths,
                       std::shared_ptr<coverage2d::SoftStore> soft, bool ordered, graph::Views views, loop::ResidentStore* store,
                       const FormulaBox& about, bool lit) {
  CardFrames out;
  if (!d.scene3 || d.scene3->cards.empty()) return out;
  // The drawing is the frame's. When only other things move there is just one set to prepare.
  const bool moves = d.view->steps.size() > 1 || std::ranges::any_of(d.scene3->cards, [](const auto& c) { return c.plane.size() > 1; });
  const U count = views == graph::Views::Each && moves ? U(scene::scene3_steps(d)) : 1;
  for (U k = 0; k < count; ++k)
    out.steps.push_back(card_pictures(d, width, height, resources, cells, paths, soft, ordered, views == graph::Views::Two, store, about, k, lit && views != graph::Views::Each));
  if (std::ranges::all_of(out.steps, [](const auto& p) { return !p; })) out.steps.clear();
  return out;
}

U CardFrames::chunks() const {
  U count = 0;
  for (const auto& p : steps)
    if (p) count = std::max(count, U(p->cards.size()));
  return count;
}

std::vector<std::shared_ptr<const scene::PictureContent>> CardFrames::contents() const {
  std::vector<std::shared_ptr<const scene::PictureContent>> all;
  for (const auto& p : steps)
    if (p) all.insert(all.end(), p->contents.begin(), p->contents.end());
  return all;
}

void CardFrames::inputs(graph::TodayRoots& roots, std::vector<graph::Params>& kept, std::vector<graph::Params>& drawn) const {
  if (steps.size() > 1) roots.card_steps.resize(steps.size());
  for (std::size_t k = 0; k < steps.size(); ++k) {
    if (!steps[k]) continue;
    auto& names = steps.size() > 1 ? roots.card_steps[k].kept : kept;
    std::ranges::transform(steps[k]->layers.names, std::back_inserter(names), coverage2d::layer_params);
    if (steps[k]->drawn) (steps.size() > 1 ? roots.card_steps[k].drawn : drawn) = steps[k]->drawn->params();
  }
}

}  // namespace palladion::render::view3d
