#include "palladion/render/coverage2d/drawn_cards.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <iterator>
#include <stdexcept>

#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/maps.h"
#include "node_parts.h"
#include "resident_pictures.h"
#include "palladion/ir/hash.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::coverage2d {

LayerPlace drawn_place(const std::array<double, 4>& box, const std::array<double, 6>& to, int width, int height) {
  const maps::Box at = maps::widened(maps::mapped(to, box), 1, 1);
  const auto cut = [](double v, int most) { return std::clamp(v, 0., double(most)); };
  const double x0 = std::floor(cut(at[0], width) / LAYER_TILE), y0 = std::floor(cut(at[1], height) / LAYER_TILE);
  const double x1 = std::ceil(cut(at[2], width) / LAYER_TILE), y1 = std::ceil(cut(at[3], height) / LAYER_TILE);
  LayerPlace p;
  if (!(at[0] < width && at[1] < height && at[2] > 0 && at[3] > 0) || !(x0 < x1 && y0 < y1)) return p;
  p.x = int32_t(x0), p.y = int32_t(y0), p.across = uint32_t(x1 - x0), p.down = uint32_t(y1 - y0);
  // A tile more where it goes on, for the borders of those beside it.
  p.skip_x = at[0] < x0 * LAYER_TILE, p.skip_y = at[1] < y0 * LAYER_TILE;
  p.drawn_across = p.across + p.skip_x + (at[2] > x1 * LAYER_TILE), p.drawn_down = p.down + p.skip_y + (at[3] > y1 * LAYER_TILE);
  return p;
}

std::optional<DrawnCard> plane_card(const scene::PictureContent& content, const PlaneMap& map, int width, int height, const CpuResources& resources) {
  constexpr double kAround = 2 * LAYER_TILE;  // for the borders of the tiles at the picture's edge
  constexpr maps::Affine2d kSame{1, 0, 0, 1, 0, 0};
  const std::array<double, 4> window{-kAround, -kAround, width + kAround, height + kAround};
  DrawnCard out;
  out.to = kSame, out.light = true, out.strips = plane_strips(content, map, window, resources);
  const PlaneStrips& s = out.strips;
  const auto rest = plane_drawing(content, s.rest(map), window, resources);
  if (!rest) return std::nullopt;
  out.content = rest->content;
  std::optional<maps::Box> all;
  if (rest->box[0] < rest->box[2]) all = rest->box;
  for (size_t i = 0; i < s.all.size(); ++i) {
    const auto row = plane_drawing(content, s.of(map, i), {window[s.turned], 0, window[2 + s.turned], s.cells_down(i)}, resources);
    DrawnCard::Strip strip{row->content, {}};
    if (const auto& b = row->box; b[0] < b[2] && b[1] < b[3]) {
      LayerPlace& p = strip.place;
      p.x = int32_t(std::floor(b[0] / LAYER_TILE)), p.y = int32_t(std::floor(b[1] / LAYER_TILE));
      p.drawn_across = uint32_t(int32_t(std::floor(b[2] / LAYER_TILE)) + 1 - p.x), p.drawn_down = uint32_t(int32_t(std::floor(b[3] / LAYER_TILE)) + 1 - p.y);
      for (const double x : {b[0], b[2]})
        for (const double v : {b[1], b[3]}) {
          const double y = s.first(i) + v / s.all[i].cells + s.slope * x;
          maps::join(all, s.turned ? maps::Box{y, x, y, x} : maps::Box{x, y, x, y});
        }
    }
    out.rows.push_back(std::move(strip));
  }
  if (all) out.place = drawn_place(*all, kSame, width, height);
  return out;
}

graph::Params DrawnCards::Maker::params() const { return {graph::Value::of(hash), graph::Value::u32(std::bit_ceil(drawings))}; }
graph::Params LaterCards::params() const { return {graph::Value::of(hash_), graph::Value::u32(std::bit_ceil(drawings_))}; }
const DrawnCards::Maker* DrawnCards::find(const ir::Hash& hash) const {
  const auto it = std::ranges::find(makers_, hash, &Maker::hash);
  return it == makers_.end() ? nullptr : &*it;
}
std::vector<graph::Params> DrawnCards::params() const {
  std::vector<graph::Params> out;
  for (const Maker& m : makers_) out.push_back(m.params());
  return out;
}

bool DrawnCards::folds(const scene::PictureContent& a) { return parts::folds_of(a.draws, a.groups); }

DrawnCards::Input DrawnCards::lay(const DrawnCard& c, const CpuResources& resources, bin::PathStore* paths, SoftStore* soft, bool with) {
  const LayerPlace& p = c.place;
  CellsJob job{c.content, c.to, LAYER_TILE * p.drawn_across, LAYER_TILE * p.drawn_down, {true, false, 0}, {}, {}};
  job.to[4] -= double(LAYER_TILE) * (p.x - int32_t(p.skip_x)), job.to[5] -= double(LAYER_TILE) * (p.y - int32_t(p.skip_y));
  Input in;
  const bool folds = with || DrawnCards::folds(*c.content) || std::ranges::any_of(c.rows, [&](const auto& row) { return DrawnCards::folds(*row.content); });
  const auto build = [&](const CellsJob& of) {
    return bin::build(*cells_frame(of, resources), 0, int(of.width), int(of.height), resources, tier0::kFlattenTolerance, paths, true, soft, nullptr, nullptr, folds, {}, false,
                      bin::See::Never);  // no walk of runs: the cards' passes have it not (front.cpp)
  };
  in.upload = build(job);
  if (!in.upload) return in;
  uint32_t tiles = p.tiles(), edges = in.upload.bounds.edge_tiles + in.upload.bounds.shaded_tiles;
  for (const auto& row : c.rows) {
    if (!row.place.drawn_across) {
      in.rows.emplace_back();
      continue;
    }
    if (std::max(row.place.drawn_across, row.place.drawn_down) > uint32_t(kGridLimit) / LAYER_TILE) {
      in.upload.refusal = "a strip larger than the front passes' grid";
      return in;
    }
    CellsJob of{row.content, {1, 0, 0, 1, -double(LAYER_TILE) * row.place.x, -double(LAYER_TILE) * row.place.y}, LAYER_TILE * row.place.drawn_across, LAYER_TILE * row.place.drawn_down, {true, false, 0}, {}, {}};
    in.rows.push_back(build(of));
    if (!in.rows.back()) {
      in.upload.refusal = in.rows.back().refusal;
      return in;
    }
  }
  if (const PlaneStrips& s = c.strips; !s.all.empty()) {  // every tile that one of them comes near may be full
    const double reach = s.all[0].to + (.5 * LAYER_TILE + LAYER_BORDER) * (1 + std::fabs(s.slope));
    for (uint32_t j = 0; j < p.down; ++j)
      for (uint32_t i = 0; i < p.across; ++i) {
        const double x = (p.x + int32_t(i) + .5) * LAYER_TILE, y = (p.y + int32_t(j) + .5) * LAYER_TILE;
        edges += s.side * ((s.turned ? x - s.slope * y : y - s.slope * x) - s.at) < reach;
      }
  }
  edges = std::min(edges, tiles);
  in.words = edges * LAYER_FULL_WORDS + (tiles - edges) * LAYER_ONE_WORDS;
  return in;
}

DrawnCards::DrawnCards(std::vector<DrawnCard> cards, std::vector<Input> laid) : cards_(std::move(cards)), laid_(std::move(laid)) {
  std::vector<std::vector<uint8_t>> named;  // by maker what its hash is of
  for (size_t i = 0; i < laid_.size(); ++i) {
    Input& in = laid_[i];
    in.maker = uint32_t(std::ranges::find(makers_, in.upload.folds, &Maker::folds) - makers_.begin());
    if (in.maker == makers_.size()) makers_.emplace_back().folds = in.upload.folds, named.emplace_back();
    Maker& by = makers_[in.maker];
    const DrawnCard& c = cards_[i];
    in.first = by.bytes;
    by.bytes = (by.bytes + 4 * (uint64_t(c.place.first()) + in.words) + 255) & ~uint64_t(255);
    by.cards.push_back(uint32_t(i)), by.drawings += uint32_t(1 + c.rows.size());
    const auto put = [&](const auto& v) {
      const auto* at = reinterpret_cast<const uint8_t*>(&v);
      named[in.maker].insert(named[in.maker].end(), at, at + sizeof v);
    };
    put(c.content->hash);
    for (const double v : c.to) put(v);
    put(c.place);
    for (const auto& row : c.rows) put(row.content->hash), put(row.place);  // the names hold the map and what of it a strip has
  }
  for (size_t m = 0; m < named.size(); ++m) makers_[m].hash = ir::blake3({named[m].data(), named[m].size()});
}

std::vector<bool> PicturesSeen::again(const std::vector<std::shared_ptr<const PictureWords>>& now) {
  std::vector<bool> out;
  std::unordered_set<ir::Hash, NameHash> next;
  std::lock_guard lock(mutex_);
  for (const auto& p : now) out.push_back(p->drawing || last_.contains(p->name)), next.insert(p->name);
  last_ = std::move(next);
  return out;
}

void DrawnCards::each_table(auto&& visit) {
  for (uint32_t card = 0; Input& in : laid_) {
    ++card;
    visit(card, in.upload.paints);
    for (bin::Upload& row : in.rows) visit(card, row.paints);
  }
}
void DrawnCards::keep_pictures(std::span<const std::shared_ptr<DrawnCards>> of_frame, loop::ResidentStore& store, PicturesSeen& seen, uint64_t room) {
  std::vector<std::shared_ptr<const PictureWords>> all;
  std::vector<uint32_t> by;
  for (uint32_t before = 0; const auto& cards : of_frame) {
    cards->each_table([&](uint32_t card, PaintTable& t) {
      for (const auto& s : t.sources) all.push_back(s.of), by.push_back(before + card);
    });
    before += uint32_t(cards->laid().size());
  }
  const auto again = seen.again(all);
  std::vector<PaintsWith> stand;
  for (size_t i = 0; i < all.size(); ++i)
    if (again[i]) stand.push_back({all[i], 0, by[i]});
  // The large ones first: they are what a frame's stream is spared.
  std::ranges::stable_sort(stand, std::greater{}, [](const PaintsWith& p) { return lies_alone(*p.words) ? p.words->words : 0; });
  const auto kept = coverage2d::keep_pictures(store, stand, room);
  if (!kept.set) return;
  for (const auto& cards : of_frame) {
    cards->residents_ = kept.set;
    cards->each_table([&](uint32_t, PaintTable& t) { t.reside(kept.places); });
  }
}

void register_cards2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  NodeKind k;
  k.id = kCardsKind;
  k.stage = Stage::Data;
  ParamDecl p;
  p.name = "cards", p.type = ParamType::Hash;
  k.params = {p};
  p.name = kCardsRoom, p.type = ParamType::U32, p.shape = true;
  k.params.push_back(p);
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));
  ensure_layer_form(r);
  for (const bool folds : {false, true}) require(r.add_implementation(parts::cards_member(options, folds), &error));
}

}  // namespace palladion::render::coverage2d
