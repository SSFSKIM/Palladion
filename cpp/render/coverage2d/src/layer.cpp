#include "palladion/render/coverage2d/layer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "node_parts.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::coverage2d {

graph::Params LayerName::params() const {
  using graph::Value;
  return {Value::of(content), Value::f32(cells), Value::i32(x), Value::i32(y)};
}
LayerName LayerName::of(std::span<const graph::Value> p) {
  if (p.size() != 4) throw std::invalid_argument("coverage2d: a layer's node has four parameters");
  return {p[0].hash, p[1].f[0], p[2].i, p[3].i};
}

float layer_cells(double rest, double zoom) {
  if (!(rest > 0 && zoom > 0 && std::isfinite(rest) && std::isfinite(zoom))) throw std::invalid_argument("coverage2d: a layer without a size");
  const int step = int(std::ceil(2 * std::log2(zoom) - 1e-6));  // the slack: a zoom of a step is that step
  return float(2 * rest * std::ldexp(step & 1 ? 1.4142135623730951 : 1., step >> 1));
}

namespace {
struct Tiles {
  int64_t x0, y0, x1, y1;  // by the layer's grid
};
Tiles tiles_of(const std::array<double, 4>& box, float cells) {
  // A cell more on each side, for what is rounded in a path's own coordinates.
  const double k = double(cells) / LAYER_TILE, out = 1. / LAYER_TILE;
  const Tiles t{int64_t(std::floor(box[0] * k - out)), int64_t(std::floor(-box[3] * k - out)), int64_t(std::ceil(box[2] * k + out)),
                int64_t(std::ceil(-box[1] * k + out))};
  if (std::max({std::abs(t.x0), std::abs(t.y0), std::abs(t.x1), std::abs(t.y1)}) > int64_t(1) << 26)
    throw std::invalid_argument("coverage2d: a layer too large for its grid");
  return t;
}
int64_t below(int64_t v, int64_t d) { return v >= 0 ? v / d : -((-v + d - 1) / d); }
}  // namespace

std::optional<LayerPlace> layer_place(const std::array<double, 4>& box, float cells, int x, int y) {
  const Tiles t = tiles_of(box, cells);
  const int64_t px = int64_t(x) * kLayerPart, py = int64_t(y) * kLayerPart;
  const int64_t x0 = std::max(t.x0, px), y0 = std::max(t.y0, py), x1 = std::min(t.x1, px + kLayerPart), y1 = std::min(t.y1, py + kLayerPart);
  if (x0 >= x1 || y0 >= y1) return std::nullopt;
  LayerPlace p;
  p.x = int32_t(x0), p.y = int32_t(y0), p.across = uint32_t(x1 - x0), p.down = uint32_t(y1 - y0);
  p.skip_x = t.x0 < x0, p.skip_y = t.y0 < y0;
  p.drawn_across = p.across + p.skip_x + (t.x1 > x1), p.drawn_down = p.down + p.skip_y + (t.y1 > y1);
  return p;
}

std::vector<std::array<int32_t, 2>> layer_parts(const std::array<double, 4>& box, float cells) {
  const Tiles t = tiles_of(box, cells);
  std::vector<std::array<int32_t, 2>> out;
  for (int64_t y = below(t.y0, kLayerPart); y * kLayerPart < t.y1; ++y)
    for (int64_t x = below(t.x0, kLayerPart); x * kLayerPart < t.x1; ++x) out.push_back({int32_t(x), int32_t(y)});
  return out;
}

CellsJob layer_job(std::shared_ptr<const scene::PictureContent> content, float cells, const LayerPlace& p) {
  const double s = cells;
  return {std::move(content), {s, 0, 0, -s, -double(LAYER_TILE) * (p.x - int32_t(p.skip_x)), -double(LAYER_TILE) * (p.y - int32_t(p.skip_y))},
          LAYER_TILE * p.drawn_across, LAYER_TILE * p.drawn_down, {true, false, 0}, {}, {}};
}

struct LayerData::Slot {
  LayerName name;
  std::shared_ptr<const scene::PictureContent> content;
  std::once_flag once;
  bool ready = false;  // under the data's mutex
  LayerInput input;
};
LayerData::LayerData() = default;
LayerData::~LayerData() = default;

std::shared_ptr<const LayerData> LayerData::make(std::vector<std::shared_ptr<const scene::PictureContent>> contents,
                                                 std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft) {
  std::shared_ptr<LayerData> out(new LayerData);
  out->contents_ = std::move(contents), out->paths_ = std::move(paths);
  out->soft_ = soft ? std::move(soft) : std::make_shared<SoftStore>();
  return out;
}

const LayerInput* LayerData::build(const LayerName& name, const CpuResources& resources) const {
  Slot* s = nullptr;
  {
    std::lock_guard lock(mutex_);
    for (const auto& have : slots_)
      if (have->name == name) s = have.get();
    if (!s) {
      const auto it = std::ranges::find_if(contents_, [&](const auto& c) { return c->hash == name.content; });
      if (it == contents_.end()) return nullptr;
      s = slots_.emplace_back(std::make_unique<Slot>()).get();
      s->name = name, s->content = *it;
    }
  }
  std::call_once(s->once, [&] {
    LayerInput& in = s->input;
    try {
      const auto box = content_box(*s->content, resources);
      const auto place = box ? layer_place(*box, name.cells, name.x, name.y) : std::nullopt;
      if (!place) throw std::invalid_argument("coverage2d: a part of a layer that shows nothing");
      in.place = *place;
      const CellsJob job = layer_job(s->content, name.cells, *place);
      in.upload = bin::build(*cells_frame(job, resources), 0, int(job.width), int(job.height), resources, tier0::kFlattenTolerance,
                             paths_.get(), true, soft_.get());
      if (!in.upload) throw std::invalid_argument("coverage2d: a layer that the front passes cannot take: " + in.upload.refusal);
      const auto& b = in.upload.bounds;
      const uint64_t tiles = place->tiles(), edges = std::min<uint64_t>(tiles, b.edge_tiles + b.edge_tiles / 4 + 16);
      in.words = uint32_t(edges * LAYER_FULL_WORDS + (tiles - edges) * LAYER_EIGHTH_WORDS);
    } catch (const std::exception& e) {
      in.upload = {};
      in.error = *e.what() ? e.what() : "coverage2d: a layer could not be laid out";
    }
    std::lock_guard lock(mutex_);
    s->ready = true;
  });
  return &s->input;
}

const LayerInput* LayerData::find(const LayerName& name) const {
  std::lock_guard lock(mutex_);
  for (const auto& s : slots_)
    if (s->name == name && s->ready) return &s->input;
  return nullptr;
}

void register_layer2d(graph::Registry& r, const Options& options) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("coverage2d: " + error);
  };
  const auto param = [](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    return p;
  };
  NodeKind k;
  k.id = kLayerKind;
  k.stage = Stage::Data;
  k.params = {param("content", ParamType::Hash), param("cells", ParamType::F32), param("part_x", ParamType::I32), param("part_y", ParamType::I32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Shared;
  require(r.add_kind(std::move(k), &error));
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  require(r.add_form({kLayerForm, {words}, ""}, &error));
  for (const bool folds : {false, true}) require(r.add_implementation(parts::layer_member(options, folds), &error));
}

}  // namespace palladion::render::coverage2d
