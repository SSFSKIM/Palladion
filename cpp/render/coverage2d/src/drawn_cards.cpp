#include "palladion/render/coverage2d/drawn_cards.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "maps.h"
#include "node_parts.h"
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

graph::Params DrawnCards::params() const {
  std::vector<uint8_t> all;
  const auto put = [&](const auto& v) {
    const auto* at = reinterpret_cast<const uint8_t*>(&v);
    all.insert(all.end(), at, at + sizeof v);
  };
  for (const DrawnCard& c : cards_) {
    put(c.content->hash);
    for (const double v : c.to) put(v);
    put(c.place);
  }
  return {graph::Value::of(ir::blake3({all.data(), all.size()})), graph::Value::u32(uint32_t(std::bit_ceil(cards_.size())))};
}

const DrawnCards::Laid& DrawnCards::laid() const {
  std::call_once(once_, [&] {
    try {
      for (const DrawnCard& c : cards_) {
        const LayerPlace& p = c.place;
        CellsJob job{c.content, c.to, LAYER_TILE * p.drawn_across, LAYER_TILE * p.drawn_down, {true, false, 0}, {}, {}};
        job.to[4] -= double(LAYER_TILE) * (p.x - int32_t(p.skip_x)), job.to[5] -= double(LAYER_TILE) * (p.y - int32_t(p.skip_y));
        Input in;
        in.upload = bin::build(*cells_frame(job, resources_), 0, int(job.width), int(job.height), resources_, tier0::kFlattenTolerance, paths_.get(), true, soft_.get());
        if (!in.upload) throw std::invalid_argument("coverage2d: a card that the front passes cannot take: " + in.upload.refusal);
        const uint32_t tiles = p.tiles(), edges = std::min(tiles, in.upload.bounds.edge_tiles + in.upload.bounds.shaded_tiles);
        in.words = edges * LAYER_FULL_WORDS + (tiles - edges) * LAYER_ONE_WORDS;
        in.first = laid_.bytes;
        laid_.bytes = (in.first + 4 * (uint64_t(p.first()) + in.words) + 255) & ~uint64_t(255);
        laid_.cards.push_back(std::move(in));
      }
    } catch (const std::exception& e) {
      laid_.error = *e.what() ? e.what() : "coverage2d: a card could not be laid out";
    }
  });
  return laid_;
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
  require(r.add_implementation(parts::cards_member(options), &error));
}

}  // namespace palladion::render::coverage2d
