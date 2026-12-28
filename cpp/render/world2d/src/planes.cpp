#include "palladion/render/world2d/planes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/scene/encoder.h"
#include "palladion/scene/planes.h"

namespace palladion::render::world2d {
namespace {

using U = std::uint32_t;
U bits(double v) { return std::bit_cast<U>(float(v)); }

using Nine = std::array<double, 9>;  // by rows
Nine product(const Nine& a, const Nine& b) {
  Nine out{};
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c)
      for (std::size_t k = 0; k < 3; ++k) out[3 * r + c] += a[3 * r + k] * b[3 * k + c];
  return out;
}
/// The inverse times the determinant: a polynomial in what is given.
Nine adjoint(const Nine& m) {
  const auto minor = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t d) { return m[a] * m[d] - m[b] * m[c]; };
  return {minor(4, 5, 7, 8), -minor(1, 2, 7, 8), minor(1, 2, 4, 5), -minor(3, 5, 6, 8), minor(0, 2, 6, 8), -minor(0, 2, 3, 5), minor(3, 4, 6, 7), -minor(0, 1, 6, 7), minor(0, 1, 3, 4)};
}
double determinant(const Nine& m) { return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]); }

/// Numbers of the shutter's steps, which lie in the middles of equal parts of it, at its opening and its closing: by the
/// parabola through the first, the middle and the last.
template <std::size_t N>
std::array<std::array<double, N>, 2> at_the_ends(const std::vector<std::array<double, N>>& steps, const std::array<double, N>& middle) {
  std::array<std::array<double, N>, 2> out;
  const double h = .5 - .5 / double(steps.size());
  for (std::size_t k = 0; k < N; ++k) {
    const double a = steps.front()[k], b = steps.back()[k], along = .25 * (b - a) / h, bent = steps.size() > 2 ? (.5 * (a + b) - middle[k]) * .25 / (h * h) : 0;
    out[0][k] = middle[k] - along + bent, out[1][k] = middle[k] + along + bent;
  }
  return out;
}

/// A card's plane in the middle of the shutter: between two steps the mean of theirs, whose numbers are polynomials in time.
struct Seen {
  coverage2d::PlaneMap map;             // to the frame's pixels
  std::array<double, 3> far{}, disc{};  // PlanePicture
  std::array<Nine, 2> ways{};
  std::array<double, 3> gains{};
  std::array<double, 12> place{};  // what a pixel, by the first one's middle, comes to in the world (RUN_PLACE)
};
/// One that turns past its edge while the shutter is open, or that the eye goes through, is seen from both of its sides, and in
/// between it is a line: no map takes one of its pictures to the other. It is then what is seen of it from the side that is seen
/// for longer, as if the shutter were open meanwhile.
std::optional<Seen> seen_in_the_middle(const scene::Card& card, const scene::View& view, int width, int height) {
  const std::size_t steps = std::max(card.plane.size(), view.steps.size());
  const double unit = double(view.frame_size[1]) / height;
  // In pixels, from the first one's middle, y down.
  const auto by_pixel = [&](const scene::Linear2& f) { return std::array<double, 3>{f.x * unit, -f.y * unit, f.at(.5 * (1 - width) * unit, .5 * (height - 1) * unit)}; };
  struct Step {
    int side = 0;  // 0: from its edge
    Nine m{};
    std::array<double, 3> far{}, disc{};
  };
  std::vector<Step> all(steps);
  for (std::size_t step = 0; step < steps; ++step) {
    const auto at = scene::plane_seen(card, view, step);
    if (!at) continue;
    Step& s = all[step];
    for (std::size_t k = 0; k < 3; ++k) {
      const double w = at->to_picture[6 + k];
      s.m[k] = at->to_picture[k] / unit + .5 * (width - 1) * w, s.m[3 + k] = -at->to_picture[3 + k] / unit + .5 * (height - 1) * w, s.m[6 + k] = w;
    }
    s.side = determinant(s.m) < 0 ? -1 : 1;
    s.far = by_pixel(at->nearness), s.disc = by_pixel({at->blur.x / unit, at->blur.y / unit, at->blur.one / unit});
  }
  std::size_t first = 0, many = 0;  // the longest run from one side; of two, the later
  for (std::size_t from = 0, to; from < steps; from = to) {
    for (to = from + 1; to < steps && all[to].side == all[from].side;) ++to;
    if (all[from].side && to - from >= many) first = from, many = to - from;
  }
  if (!many) return std::nullopt;
  Nine to{};
  std::array<double, 3> third{};
  std::array<double, 12> own{};  // the drawing's x, y and 1 in the world
  Seen out;
  for (const std::size_t half : {first + (many - 1) / 2, first + many / 2}) {
    const Step& s = all[half];
    const auto& plane = card.plane[std::min(half, card.plane.size() - 1)];
    for (std::size_t k = 0; k < 9; ++k) to[k] += .5 * s.m[k];
    for (std::size_t k = 0; k < 12; ++k) own[k] += .5 * double(plane[k < 8 ? k : k + 4]);
    for (std::size_t k = 0; k < 3; ++k) third[k] += .5 * double(plane[k == 2 ? 15 : 4 * k + 3]), out.far[k] += .5 * s.far[k], out.disc[k] += .5 * s.disc[k];
  }
  const double area = determinant(to);
  if (!(area != 0) || !std::isfinite(area)) return std::nullopt;
  for (std::size_t k = 0; k < 3; ++k) out.map.x[k] = to[k] + .5 * to[6 + k], out.map.y[k] = to[3 + k] + .5 * to[6 + k], out.map.w[k] = to[6 + k];
  const Nine from = adjoint(to);  // above 0 in its third where the plane is before the eye, by the area's sign
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t k = 0; k < 4; ++k)
      for (std::size_t j = 0; j < 3; ++j) out.place[4 * c + k] += own[4 * j + k] * from[3 * j + c] / area;
  // Before the eye, as far as it may come at least, and on the side of the drawing that its layout's eye saw.
  std::array<double, 3> before;
  for (std::size_t k = 0; k < 3; ++k) before[k] = to[6 + k] - double(card.layer->nearest) * third[k];
  out.map.keep = {before, out.map.w};
  if (third[0] != 0 || third[1] != 0) out.map.keep.push_back(third);
  out.ways.fill({1, 0, 0, 0, 1, 0, 0, 0, 1});
  if (many < 2) return out;
  std::vector<Nine> back;  // by step: from the pixels to the drawing, times the determinant
  std::vector<std::array<double, 3>> fars;
  for (std::size_t k = first; k < first + many; ++k) back.push_back(adjoint(all[k].m)), fars.push_back(all[k].far);
  Nine middle = back[(many - 1) / 2];
  for (std::size_t k = 0; k < 9; ++k) middle[k] = .5 * (middle[k] + back[many / 2][k]);
  const auto ends = at_the_ends(back, middle);
  // In the middle it is the picture's own places: so by what takes it to those, for the means of two steps are no inverse of
  // one another to the last digit.
  const Nine home = adjoint(middle);
  const double scale = determinant(middle);
  for (std::size_t k = 0; k < 2; ++k) {
    out.ways[k] = product(home, ends[k]);
    for (double& v : out.ways[k]) v /= scale;
  }
  const auto far = at_the_ends(fars, out.far);
  for (std::size_t k = 0; k < 3; ++k) out.gains[k] = far[1][k] - far[0][k];
  return out;
}

/// Seen::place in the world as the lamps have it, and not from the 3D section's origin.
std::array<double, 12> in_the_world(const Seen& seen, const scene::Scene3& s) {
  std::array<double, 12> p = seen.place;
  for (std::size_t c = 0; c < 3; ++c)
    for (std::size_t k = 0; k < 3; ++k) p[4 * c + k] += s.origin[k] * p[4 * c + 3];
  return p;
}
/// The same of a card that has a plane of its own for light: by where a pixel's place is in the drawing.
std::array<double, 12> on_its_plane(const scene::Lit::Plane& plane, const coverage2d::PlaneMap& map) {
  Nine to;  // to the pixels by their middles
  for (std::size_t k = 0; k < 3; ++k) to[k] = map.x[k] - .5 * map.w[k], to[3 + k] = map.y[k] - .5 * map.w[k], to[6 + k] = map.w[k];
  const Nine from = adjoint(to);
  const double area = determinant(to);
  std::array<double, 12> out{};
  for (std::size_t c = 0; c < 3; ++c) {
    for (std::size_t k = 0; k < 3; ++k)
      for (std::size_t j = 0; j < 3; ++j) out[4 * c + k] += plane.place[j][k] * from[3 * j + c] / area;
    out[4 * c + 3] = from[6 + c] / area;
  }
  return out;
}
/// The normal of the card's plane in the middle of the shutter, on the side that the eye is on.
std::array<double, 3> facing(const scene::Card& card, const scene::View& view) {
  const auto& m = card.plane[card.plane.size() / 2];
  const auto& v = view.steps[view.steps.size() / 2].view_from_world;
  // Its two sides at a place that is there; a place's change along x is its column less the fourth number's part.
  const auto col = [&](std::size_t c, std::size_t k) { return double(m[4 * c + k]); };
  std::array<double, 3> x, y, at;
  for (std::size_t k = 0; k < 3; ++k) at[k] = col(3, k) / col(3, 3), x[k] = col(0, k) - at[k] * col(0, 3), y[k] = col(1, k) - at[k] * col(1, 3);
  std::array<double, 3> n{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
  const double size = std::hypot(n[0], n[1], n[2]);
  if (!(size > 0)) return {0, 0, 1};
  // Before the eye the plane's place less the eye, by the view's own axes.
  double side = 0;
  for (std::size_t r = 0; r < 3; ++r) {
    double seen = double(v[12 + r]), turned = 0;
    for (std::size_t k = 0; k < 3; ++k) seen += double(v[4 * k + r]) * at[k], turned += double(v[4 * k + r]) * n[k];
    side += seen * turned;
  }
  for (double& c : n) c /= side > 0 ? -size : size;
  return n;
}
/// Where a pixel looks in the middle's picture at an end of the shutter; nothing where the plane isn't seen there.
std::optional<std::array<double, 2>> looks_at(const Nine& way, double x, double y) {
  const double w = way[6] * x + way[7] * y + way[8];
  if (!(w > 1e-3)) return std::nullopt;
  return std::array<double, 2>{(way[0] * x + way[1] * y + way[2]) / w, (way[3] * x + way[4] * y + way[5]) / w};
}
/// Calls `take` with places all over the frame where the plane is seen in the middle of the shutter.
template <class Take>
void over_the_frame(const std::array<double, 3>& far, int width, int height, Take&& take) {
  for (int j = 0; j <= 8; ++j)
    for (int i = 0; i <= 8; ++i) {
      const double x = (width - 1) * i / 8., y = (height - 1) * j / 8.;
      if (far[0] * x + far[1] * y + far[2] > 0) take(x, y);
    }
}
/// Whether two drawings of one plane go the same way over the shutter, to a thirtieth of a pixel.
bool go_alike(const PlanePicture& a, const Seen& b, int width, int height) {
  bool alike = true;
  over_the_frame(a.far, width, height, [&](double x, double y) {
    for (std::size_t k = 0; k < 2; ++k) {
      const auto p = looks_at(a.ways[k], x, y), q = looks_at(b.ways[k], x, y);
      alike = alike && p.has_value() == q.has_value() && (!p || std::hypot((*p)[0] - (*q)[0], (*p)[1] - (*q)[1]) < 1. / 32);
    }
  });
  return alike;
}

/// How far a pixel at (x, y) of the frame looks for what the lens shows there, px.
double reach_at(const PlanePicture& p, double x, double y) {
  const double grows = std::hypot(p.disc[0], p.disc[1]);
  return std::min(std::fabs(p.disc[0] * x + p.disc[1] * y + p.disc[2]) / (1 - grows), p.widest);
}
/// What is drawn of a plane beside the frame, and what is blurred there: tiles to its left, above, to its right and below.
struct Around {
  std::array<std::int32_t, 4> drawn{}, shown{};
};
Around around(PlanePicture& p, int width, int height) {
  Around out;
  // Where the frame looks while the shutter is open.
  std::array<double, 4> box{0, 0, double(width - 1), double(height - 1)};
  double most = 0;
  over_the_frame(p.far, width, height, [&](double x, double y) {
    for (const auto& way : p.ways)
      if (const auto at = looks_at(way, x, y)) {
        most = std::max(most, std::hypot((*at)[0] - x, (*at)[1] - y));
        // The parabola goes past the farther of its ends by an eighth; no farther than the frame is high.
        const double dx = std::clamp(1.125 * ((*at)[0] - x), -double(height), double(height)), dy = std::clamp(1.125 * ((*at)[1] - y), -double(height), double(height));
        box = {std::min(box[0], x + dx), std::min(box[1], y + dy), std::max(box[2], x + dx), std::max(box[3], y + dy)};
      }
  });
  p.smeared = most > 1e-3;
  if (p.smeared)
    for (std::size_t i = 0; i < 4; ++i) out.shown[i] = std::max(std::int32_t(std::ceil(((i < 2 ? -box[i] : box[i] - (i == 2 ? width - 1 : height - 1)) + 2) / 16)), 0);
  out.drawn = out.shown;
  const std::array<double, 4> corner{reach_at(p, box[0], box[1]), reach_at(p, box[2], box[1]), reach_at(p, box[0], box[3]), reach_at(p, box[2], box[3])};  // it has no maximum between
  const double reach = *std::ranges::max_element(corner);
  p.blurred = reach > .02;  // less is nothing in any of its pixels
  if (!p.blurred) return out;
  while (p.levels < PLANE_MOST_LEVELS && reach > (PLANE_REACH - .5) * double(1u << p.levels)) ++p.levels;
  const std::array<double, 4> side{std::max(corner[0], corner[2]), std::max(corner[0], corner[1]), std::max(corner[1], corner[3]), std::max(corner[2], corner[3])};
  for (std::size_t i = 0; i < 4; ++i) out.drawn[i] += std::int32_t(std::ceil((side[i] + 1) / 16));
  return out;
}
std::int32_t floor_to(std::int32_t v, std::int32_t by) { return (v >= 0 ? v : v - by + 1) / by * by; }

/// A picture while its layers are found.
struct Making {
  PlanePicture p{.first = {INT32_MAX, INT32_MAX}};
  Around past;
  std::size_t first = 0;
  std::array<std::int32_t, 2> last{INT32_MIN, INT32_MIN};
  std::vector<coverage2d::LayerPlace> places;  // of its sheets, from the frame's first tile
  std::vector<ir::Hash> names;
  std::vector<LightMaker::Record> lights;
  /// Whether the frame sees any of it.
  bool finish(int width, int height);
};
bool Making::finish(int width, int height) {
  if (places.empty()) return false;
  // On a grid of the frame's for all of its levels, so that one that is moved doesn't have its cells elsewhere.
  const std::int32_t whole = p.levels > 4 ? 1 << (p.levels - 4) : 1;
  for (std::size_t i = 0; i < 2; ++i) p.first[i] = floor_to(p.first[i], whole), last[i] = -floor_to(-last[i], whole);
  for (std::size_t k = 0; k < places.size(); ++k) {
    U* const w = p.sheets.data() + SHEET_WORDS * k;
    const auto& at = places[k];
    w[SHEET_CORNER] = U(at.x - p.first[0]), w[SHEET_CORNER + 1] = U(at.y - p.first[1]), w[SHEET_ACROSS] = at.across, w[SHEET_ACROSS + 1] = at.down;
  }
  p.sheet_count = U(p.sheets.size() / SHEET_WORDS), p.lit = !lights.empty();
  p.sheets.resize((p.sheets.size() + 3) & ~std::size_t(3));
  for (U k = 0; k < p.sheet_count; ++k)
    if (U& at = p.sheets[SHEET_WORDS * k + SHEET_LIGHT]) at = U(p.sheets.size()) + LIGHT_WORDS * (at - 1);
  for (auto l : lights) {  // whose places count from the plane's first tile there
    for (std::size_t i = 0; i < 2; ++i) l[LIGHT_FIRST + i] -= U(16 / 8 * p.first[i]);
    p.sheets.insert(p.sheets.end(), l.begin(), l.end());
  }
  p.tiles = {U(last[0] - p.first[0]), U(last[1] - p.first[1])};
  p.shown_first = p.first, p.shown_tiles = p.tiles;
  scene::Encoder e("palladion.world2d.plane.v1");
  e.u32(U(width)).u32(U(height)).hashes(names).u32(p.levels);
  for (const std::int32_t n : past.drawn) e.u32(U(n));
  for (const double v : p.far) e.f32(float(v));
  if (p.blurred) {  // what the frame sees of it, blurred
    const std::array<double, 2> low{-16. * past.shown[0], -16. * past.shown[1]}, high{width + 16. * past.shown[2], height + 16. * past.shown[3]};
    double most = 0;
    for (const double x : {std::clamp(16. * p.first[0], low[0], high[0]), std::clamp(16. * last[0], low[0], high[0])})
      for (const double y : {std::clamp(16. * p.first[1], low[1], high[1]), std::clamp(16. * last[1], low[1], high[1])}) most = std::max(most, reach_at(p, x, y));
    most = std::min(most + p.widest * std::hypot(p.disc[0], p.disc[1]), p.widest);  // it may still grow outside of it
    const auto tiles = std::int32_t(std::ceil((most + 1) / 16));
    const std::array<std::int32_t, 2> frame{(width + 15) / 16, (height + 15) / 16};
    for (std::size_t i = 0; i < 2; ++i) {
      p.shown_first[i] = std::max(p.first[i] - tiles, -past.shown[i]);
      p.shown_tiles[i] = U(std::max(std::min(last[i] + tiles, frame[i] + past.shown[2 + i]) - p.shown_first[i], 0));
    }
    if (!p.shown_tiles[0] || !p.shown_tiles[1]) return false;
    for (const double v : p.disc) e.f32(float(v));
    e.f32(float(p.widest));
    for (std::size_t i = 0; i < 2; ++i) e.u32(U(p.shown_first[i])).u32(p.shown_tiles[i]);
  }
  p.name = e.done();
  return true;
}

}  // namespace

FramePlanes frame_planes(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources,
                         coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft, LightMaker* lamps) {
  FramePlanes out;
  if (!frame.scene3) return out;
  std::map<std::pair<U, U>, std::vector<const scene::Card*>> by;  // plane; or 0, and the rank of an upright layer that is one
  for (const scene::Card& c : frame.scene3->cards)
    if (c.layer) by[{c.layer->ground, c.layer->ground ? 0 : c.layer->rank}].push_back(&c);
  const auto content_of = [](const scene::Card& c) { return scene::PictureContent{.draws = c.content->draws, .groups = c.content->groups, .hash = c.content->hash}; };
  // One node draws them all, whose product a plane's picture reads: where one has groups or paints, all go through their passes.
  const bool folds = std::ranges::any_of(frame.scene3->cards, [&](const scene::Card& c) { return c.layer && coverage2d::DrawnCards::folds(content_of(c)); });
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> laid;
  for (auto& [of, cards] : by) {
    std::ranges::stable_sort(cards, {}, [](const scene::Card* c) { return c->layer->rank; });  // the runs of one that is lit in parts have one rank
    // Its distance and its disc are those of the first that is drawn, for all.
    std::optional<std::pair<std::array<double, 3>, std::array<double, 3>>> plane;
    std::array<double, 3> gains{};
    std::vector<Making> made;
    for (const scene::Card* c : cards) {
      const scene::CardLayer& l = *c->layer;
      if (!(l.opacity > 0) || c->content->draws.empty()) continue;
      const auto seen = seen_in_the_middle(*c, *frame.view, width, height);
      if (!seen) continue;
      if (!plane) plane = {seen->far, seen->disc}, gains = seen->gains;
      const auto said = [&](const std::string& what) { return std::invalid_argument("world2d: the layer of entity " + std::to_string(c->entity) + " lies on a plane, and " + what); };
      if (made.empty() || !go_alike(made.back().p, *seen, width, height)) {
        Making& m = made.emplace_back();
        m.first = drawn.size();
        m.p.far = plane->first, m.p.disc = plane->second, m.p.gains = gains, m.p.ways = seen->ways, m.p.number = of.first, m.p.leans = of.second;
        m.p.widest = scene::layer_lens(*frame.view).widest * height / double(frame.view->frame_size[1]);
        m.past = around(m.p, width, height);
      }
      Making& m = made.back();
      PlanePicture& p = m.p;
      const auto& past = m.past.drawn;
      coverage2d::PlaneMap map = seen->map;  // to the pixels from the first that is drawn on
      for (std::size_t k = 0; k < 3; ++k) map.x[k] += 16 * past[0] * map.w[k], map.y[k] += 16 * past[1] * map.w[k];
      if (std::ranges::any_of(c->content->draws, [](const scene::Draw2& d) { return scene::shader_of(d); })) throw said("a shader's paint is not drawn there yet");
      const auto card = coverage2d::plane_card(content_of(*c), map, width + 16 * (past[0] + past[2]),
                                                height + 16 * (past[1] + past[3]), resources);
      if (!card) throw said("something in it is not placed by a map of its own, which is not drawn there yet");
      if (!card->place.across) continue;
      auto in = coverage2d::DrawnCards::lay(*card, resources, paths, soft, folds);
      if (!in.upload) throw said(in.upload.refusal);
      scene::Encoder e("palladion.world2d.sheet.v1");
      e.hash(card->content->hash).u32(U(card->place.x)).u32(U(card->place.y)).u32(card->place.across).u32(card->place.down);
      for (const auto& row : card->rows) e.hash(row.content->hash).u32(U(row.place.x)).u32(U(row.place.y)).u32(row.place.drawn_across).u32(row.place.drawn_down);
      e.f32(l.opacity).f32(l.brightness).f32(l.nearest).u32(U(l.blend));
      coverage2d::LayerPlace at = card->place;
      at.x -= past[0], at.y -= past[1];
      std::optional<LightMaker::Record> light;
      if (l.lit && lamps && *lamps) {
        const std::array<double, 4> box{16. * at.x, 16. * at.y, 16. * (at.x + double(at.across)), 16. * (at.y + double(at.down))};
        light = lamps->add(*l.lit, l.lit->plane ? on_its_plane(*l.lit->plane, seen->map) : in_the_world(*seen, *frame.scene3), l.lit->plane ? l.lit->plane->toward : facing(*c, *frame.view), box);
        e.hash(lamps->name(*light));
      }
      m.names.push_back(e.done());
      p.first = {std::min(p.first[0], at.x), std::min(p.first[1], at.y)};
      m.last = {std::max(m.last[0], at.x + std::int32_t(at.across)), std::max(m.last[1], at.y + std::int32_t(at.down))};
      p.coloured = p.coloured || l.blend == schema::BlendMode::Multiply;
      m.places.push_back(at);
      p.sheets.resize(p.sheets.size() + SHEET_WORDS);
      U* const w = p.sheets.data() + p.sheets.size() - SHEET_WORDS;
      w[SHEET_FIRST] = U(drawn.size());  // the card, until all are laid out
      w[SHEET_ALPHA] = bits(l.opacity), w[SHEET_GAIN] = bits(double(l.opacity) * double(l.brightness)), w[SHEET_NEAREST] = bits(l.nearest);
      w[SHEET_FLAGS] = l.blend == schema::BlendMode::Plus ? WORLD_IS_PLUS : l.blend == schema::BlendMode::Multiply ? WORLD_IS_MULTIPLY : 0;
      if (light) w[SHEET_LIGHT] = 1 + U(m.lights.size()), m.lights.push_back(*light);
      drawn.push_back(*card), laid.push_back(std::move(in));
    }
    for (Making& m : made)
      if (m.finish(width, height)) out.pictures.push_back(std::move(m.p));
  }
  if (drawn.empty()) return out;
  out.cards = std::make_shared<const coverage2d::DrawnCards>(std::move(drawn), std::move(laid));
  if (out.cards->makers().front().bytes >> 34) throw std::invalid_argument("world2d: the layers on planes take more than sixteen gigabytes");
  for (PlanePicture& p : out.pictures)
    for (std::size_t k = 0; k < SHEET_WORDS * std::size_t(p.count()); k += SHEET_WORDS) p.sheets[k + SHEET_FIRST] = U(out.cards->laid()[p.sheets[k + SHEET_FIRST]].first / 4);
  return out;
}

std::uint32_t slot_of(const scene::FrameDescription& frame, double far, U number) {
  std::vector<scene::LayerShare> all;
  for (const scene::SeenLayer& l : frame.world) all.push_back({.nearness = 1 / double(l.z), .rank = l.rank});
  all.push_back({.nearness = far, .rank = number, .plane = number});
  const auto order = scene::order_along(all);
  return U(std::ranges::find(order, U(frame.world.size())) - order.begin());
}

}  // namespace palladion::render::world2d
