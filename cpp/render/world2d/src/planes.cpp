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

/// A card's plane in the middle of the shutter: between two steps the mean of theirs, whose numbers are polynomials in time.
struct Seen {
  coverage2d::PlaneMap map;       // to the frame's pixels
  std::array<double, 3> far{}, disc{};  // PlanePicture
};
std::optional<Seen> seen_in_the_middle(const scene::Card& card, const scene::View& view, int width, int height) {
  const std::size_t steps = std::max(card.plane.size(), view.steps.size());
  scene::Map3 to{};
  std::array<double, 3> third{};
  scene::Linear2 near, blur;
  for (const std::size_t step : {(steps - 1) / 2, steps / 2}) {
    const auto at = scene::plane_seen(card, view, step);
    if (!at) return std::nullopt;  // from its edge
    const auto& plane = card.plane[std::min(step, card.plane.size() - 1)];
    for (std::size_t k = 0; k < 9; ++k) to[k] += .5 * at->to_picture[k];
    for (std::size_t k = 0; k < 3; ++k) third[k] += .5 * double(plane[k == 2 ? 15 : 4 * k + 3]);
    near.x += .5 * at->nearness.x, near.y += .5 * at->nearness.y, near.one += .5 * at->nearness.one;
    blur.x += .5 * at->blur.x, blur.y += .5 * at->blur.y, blur.one += .5 * at->blur.one;
  }
  const double unit = double(view.frame_size[1]) / height;
  Seen out;
  for (std::size_t k = 0; k < 3; ++k) {
    out.map.w[k] = to[6 + k];
    out.map.x[k] = to[k] / unit + .5 * width * to[6 + k];
    out.map.y[k] = -to[3 + k] / unit + .5 * height * to[6 + k];
  }
  // Before the eye, as far as it may come at least, and on the side of the drawing that its layout's eye saw.
  std::array<double, 3> before;
  for (std::size_t k = 0; k < 3; ++k) before[k] = to[6 + k] - double(card.layer->nearest) * third[k];
  out.map.keep = {before, out.map.w};
  if (third[0] != 0 || third[1] != 0) out.map.keep.push_back(third);
  const auto by_pixel = [&](const scene::Linear2& f) { return std::array<double, 3>{f.x * unit, -f.y * unit, f.at(.5 * (1 - width) * unit, .5 * (height - 1) * unit)}; };
  out.far = by_pixel(near), out.disc = by_pixel({blur.x / unit, blur.y / unit, blur.one / unit});
  return out;
}

/// How far a pixel at (x, y) of the frame looks for what the lens shows there, px.
double reach_at(const PlanePicture& p, double x, double y) {
  const double grows = std::hypot(p.disc[0], p.disc[1]);
  return std::min(std::fabs(p.disc[0] * x + p.disc[1] * y + p.disc[2]) / (1 - grows), p.widest);
}
/// What is drawn of the plane beside the frame: tiles to its left, above, to its right and below.
struct Around {
  std::array<std::int32_t, 4> tiles{};
};
Around around(PlanePicture& p, int width, int height) {
  Around out;
  const double w = width - 1, h = height - 1;
  std::array<double, 4> corner{reach_at(p, 0, 0), reach_at(p, w, 0), reach_at(p, 0, h), reach_at(p, w, h)};  // it has no maximum between
  const double most = *std::ranges::max_element(corner);
  p.blurred = most > .02;  // less is nothing in any of its pixels
  if (!p.blurred) return out;
  while (p.levels < PLANE_MOST_LEVELS && most > (PLANE_REACH - .5) * double(1u << p.levels)) ++p.levels;
  const std::array<double, 4> side{std::max(corner[0], corner[2]), std::max(corner[0], corner[1]), std::max(corner[1], corner[3]), std::max(corner[2], corner[3])};
  for (std::size_t i = 0; i < 4; ++i) out.tiles[i] = std::int32_t(std::ceil((side[i] + 1) / 16));
  return out;
}
std::int32_t floor_to(std::int32_t v, std::int32_t by) { return (v >= 0 ? v : v - by + 1) / by * by; }

}  // namespace

FramePlanes frame_planes(const scene::FrameDescription& frame, int width, int height, const coverage2d::CpuResources& resources,
                         coverage2d::bin::PathStore* paths, coverage2d::SoftStore* soft) {
  FramePlanes out;
  if (!frame.scene3) return out;
  std::map<U, std::vector<const scene::Card*>> by;  // plane
  for (const scene::Card& c : frame.scene3->cards)
    if (c.layer) by[c.layer->ground].push_back(&c);
  std::vector<coverage2d::DrawnCard> drawn;
  std::vector<coverage2d::DrawnCards::Input> laid;
  for (auto& [number, cards] : by) {
    std::ranges::sort(cards, {}, [](const scene::Card* c) { return c->layer->rank; });
    const std::size_t before = drawn.size();
    PlanePicture p;
    p.number = number, p.widest = scene::layer_lens(*frame.view).widest * height / double(frame.view->frame_size[1]);
    scene::Encoder e("palladion.world2d.plane.v1");
    e.u32(U(width)).u32(U(height));
    std::vector<std::pair<std::size_t, coverage2d::LayerPlace>> sheets;
    std::array<std::int32_t, 2> last{INT32_MIN, INT32_MIN};
    std::optional<Around> beside;
    p.first = {INT32_MAX, INT32_MAX};
    for (const scene::Card* c : cards) {
      const scene::CardLayer& l = *c->layer;
      if (!(l.opacity > 0) || c->content->draws.empty()) continue;
      const auto seen = seen_in_the_middle(*c, *frame.view, width, height);
      if (!seen) continue;
      const auto said = [&](const std::string& what) { return std::invalid_argument("world2d: the layer of entity " + std::to_string(c->entity) + " lies on a plane, and " + what); };
      if (!beside) {
        p.far = seen->far, p.disc = seen->disc, beside = around(p, width, height);
        for (const std::int32_t n : beside->tiles) e.u32(U(n));
      }
      const auto& past = beside->tiles;
      coverage2d::PlaneMap map = seen->map;  // to the pixels from the first that is drawn on
      for (std::size_t k = 0; k < 3; ++k) map.x[k] += 16 * past[0] * map.w[k], map.y[k] += 16 * past[1] * map.w[k];
      const auto card = coverage2d::plane_card({.draws = c->content->draws, .groups = c->content->groups, .hash = c->content->hash}, map, width + 16 * (past[0] + past[2]),
                                                height + 16 * (past[1] + past[3]), resources);
      if (!card) throw said("only fills and strokes of one colour are drawn there yet");
      if (!card->place.across) continue;
      auto in = coverage2d::DrawnCards::lay(*card, resources, paths, soft);
      if (!in.upload) throw said(in.upload.refusal);
      if (in.upload.folds) throw said("its drawing covers itself too often for one pass");
      e.hash(card->content->hash).u32(U(card->place.x)).u32(U(card->place.y)).u32(card->place.across).u32(card->place.down);
      for (const auto& row : card->rows) e.hash(row.content->hash).u32(U(row.place.x)).u32(U(row.place.y)).u32(row.place.drawn_across).u32(row.place.drawn_down);
      e.f32(l.opacity).f32(l.brightness).f32(l.nearest).u32(U(l.blend));
      coverage2d::LayerPlace at = card->place;
      at.x -= past[0], at.y -= past[1];
      p.first = {std::min(p.first[0], at.x), std::min(p.first[1], at.y)};
      last = {std::max(last[0], at.x + std::int32_t(at.across)), std::max(last[1], at.y + std::int32_t(at.down))};
      p.coloured = p.coloured || l.blend == schema::BlendMode::Multiply;
      sheets.emplace_back(drawn.size(), at);
      p.sheets.resize(p.sheets.size() + SHEET_WORDS);
      U* const w = p.sheets.data() + p.sheets.size() - SHEET_WORDS;
      w[SHEET_ALPHA] = bits(l.opacity), w[SHEET_GAIN] = bits(double(l.opacity) * double(l.brightness)), w[SHEET_NEAREST] = bits(l.nearest);
      w[SHEET_FLAGS] = l.blend == schema::BlendMode::Plus ? WORLD_IS_PLUS : l.blend == schema::BlendMode::Multiply ? WORLD_IS_MULTIPLY : 0;
      drawn.push_back(*card), laid.push_back(std::move(in));
    }
    if (sheets.empty()) continue;
    // On a grid of the frame's for all of its levels, so that one that is moved doesn't have its cells elsewhere.
    const std::int32_t whole = p.levels > 4 ? 1 << (p.levels - 4) : 1;
    for (std::size_t i = 0; i < 2; ++i) p.first[i] = floor_to(p.first[i], whole), last[i] = -floor_to(-last[i], whole);
    for (std::size_t k = 0; k < sheets.size(); ++k) {
      U* const w = p.sheets.data() + SHEET_WORDS * k;
      const auto& at = sheets[k].second;
      w[SHEET_FIRST] = U(sheets[k].first);  // the card, until all are laid out
      w[SHEET_CORNER] = U(at.x - p.first[0]), w[SHEET_CORNER + 1] = U(at.y - p.first[1]), w[SHEET_ACROSS] = at.across, w[SHEET_ACROSS + 1] = at.down;
    }
    p.tiles = {U(last[0] - p.first[0]), U(last[1] - p.first[1])};
    if (p.blurred) {  // what the frame sees of it, blurred
      const std::array<double, 4> box{16. * p.first[0], 16. * p.first[1], 16. * last[0], 16. * last[1]};
      const std::array<int, 2> frame_tiles{(width + 15) / 16, (height + 15) / 16};
      double most = 0;
      for (const double x : {std::clamp(box[0], 0., double(width)), std::clamp(box[2], 0., double(width))})
        for (const double y : {std::clamp(box[1], 0., double(height)), std::clamp(box[3], 0., double(height))}) most = std::max(most, reach_at(p, x, y));
      most = std::min(most + p.widest * std::hypot(p.disc[0], p.disc[1]), p.widest);  // it may still grow outside of it
      const auto tiles = std::int32_t(std::ceil((most + 1) / 16));
      for (std::size_t i = 0; i < 2; ++i) {
        p.shown_first[i] = std::max(p.first[i] - tiles, 0);
        p.shown_tiles[i] = U(std::max(std::min(last[i] + tiles, frame_tiles[i]) - p.shown_first[i], 0));
      }
      if (!p.shown_tiles[0] || !p.shown_tiles[1]) {
        drawn.resize(before), laid.resize(before);
        continue;
      }
      for (const double v : p.disc) e.f32(float(v));
      e.f32(float(p.widest)).u32(p.levels);
    } else {
      p.shown_first = p.first, p.shown_tiles = p.tiles;
    }
    for (const double v : p.far) e.f32(float(v));
    p.name = e.done();
    out.pictures.push_back(std::move(p));
  }
  if (drawn.empty()) return out;
  out.cards = std::make_shared<const coverage2d::DrawnCards>(std::move(drawn), std::move(laid));
  if (out.cards->bytes() >> 34) throw std::invalid_argument("world2d: the layers on planes take more than sixteen gigabytes");
  for (PlanePicture& p : out.pictures)
    for (std::size_t k = 0; k < p.sheets.size(); k += SHEET_WORDS) p.sheets[k + SHEET_FIRST] = U(out.cards->laid()[p.sheets[k + SHEET_FIRST]].first / 4);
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
