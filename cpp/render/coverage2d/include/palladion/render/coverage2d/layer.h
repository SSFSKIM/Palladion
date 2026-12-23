// Kept layers (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md): a content that only moves is drawn once, on
// cells of its own space, and frames read it. One part of one is a product of the graph, engine.layer2d, whose
// parameters are all it depends on, so any frame may read what another made.
//
// The cells are counted from the origin of the content's space, x to the right and y down, in tiles of 16 x 16, and cut
// into parts of kLayerPart tiles each way, which are drawn alone. How many there are to a unit goes in steps of the
// square root of 2 as a layer comes nearer (layer_cells), so that a long zoom makes few. The product's form is kLayerForm: one component of words, a word a tile of LayerPlace and what those name (layer_layout.h).
#pragma once
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/layer_layout.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

inline constexpr char kLayerKind[] = "engine.layer2d";
inline constexpr char kLayerForm[] = "motion.layer2d.v1";
inline constexpr char kLayerPack[] = "coverage2d.pack";
// One less than two tiles short of what the front passes take at once: 65535 tiles, one more than a part on each side.
inline constexpr int kLayerPart = 253;

struct LayerName {
  ir::Hash content;
  float cells = 0;       // to a unit
  int32_t x = 0, y = 0;  // the part
  graph::Params params() const;
  static LayerName of(std::span<const graph::Value>);
  bool operator==(const LayerName&) const = default;
};
// The cells a unit of a layer shown `zoom` times as large as at rest, where a unit is `rest` pixels: twice as many as
// pixels at rest, and then the first of the ladder at which a pixel is at least two cells wide.
float layer_cells(double rest, double zoom);

// Where a part shows anything: its tiles, by the layer's grid, and those drawn for them, one more beside each that is
// cut off there.
struct LayerPlace {
  int32_t x = 0, y = 0;
  uint32_t across = 0, down = 0;
  uint32_t skip_x = 0, skip_y = 0;
  uint32_t drawn_across = 0, drawn_down = 0;
  uint32_t tiles() const { return across * down; }
  uint32_t first() const { return (tiles() + 3) & ~3u; }  // the word that the tiles' own words start at
};
// `box`: content_box of the content. Nullopt: the part shows nothing.
std::optional<LayerPlace> layer_place(const std::array<double, 4>& box, float cells, int x, int y);
std::vector<std::array<int32_t, 2>> layer_parts(const std::array<double, 4>& box, float cells);  // that show something
CellsJob layer_job(std::shared_ptr<const scene::PictureContent> content, float cells, const LayerPlace& place);

// What the graph asks of a part in every frame that reads it, whether or not it is made there.
struct LayerFacts {
  std::string error;  // it can't be drawn, and nothing below is set
  LayerPlace place;
  bool folds = false;
  // The words that its tiles can take, by the tiles that an edge can lie in or beside, or a paint in: a first size, which
  // the pack pass's own count corrects.
  uint32_t words = 0;
  std::vector<graph::Count> counts;
};
struct LayerInput {
  std::shared_ptr<const LayerFacts> facts;
  bin::Upload upload;  // what it is drawn from, laid out on the host
};

// Of the contents and parts that a render's frames named, by their names, so that a frame that only reads a layer lays
// nothing out. Shared by its workers. Bounded: once a table is full another starts, and what is still found is copied.
class LayerStore {
 public:
  explicit LayerStore(size_t most = 4096);
  ~LayerStore();
  std::optional<std::array<double, 4>> box(const scene::PictureContent&, const CpuResources&);  // content_box
  std::shared_ptr<const LayerFacts> facts(const LayerName&) const;
  void keep(const LayerName&, std::shared_ptr<const LayerFacts>);
  uint64_t laid_out() const;  // parts, so far

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// The layers a frame may make or read. A part is laid out when its node is sized, or where the store has no facts of it.
class LayerData {
 public:
  static std::shared_ptr<const LayerData> make(std::vector<std::shared_ptr<const scene::PictureContent>> contents,
                                               std::shared_ptr<LayerStore> store = nullptr, std::shared_ptr<bin::PathStore> paths = nullptr,
                                               std::shared_ptr<SoftStore> soft = nullptr);
  ~LayerData();
  std::shared_ptr<const LayerFacts> facts(const LayerName&, const CpuResources&) const;  // null: the frame has no such content
  const LayerInput* build(const LayerName&, const CpuResources&) const;  // null: the frame has no such content
  const LayerInput* find(const LayerName&) const;                        // null: not built

 private:
  struct Slot;
  LayerData();
  std::vector<std::shared_ptr<const scene::PictureContent>> contents_;
  std::shared_ptr<LayerStore> store_;
  std::shared_ptr<bin::PathStore> paths_;
  std::shared_ptr<SoftStore> soft_;
  mutable std::mutex mutex_;
  mutable std::vector<std::unique_ptr<Slot>> slots_;
};

// The kind, its form and its two members: the front passes of engine.overlay2d, for solid steps and for those that fold,
// drawing into scratch, and the pass that packs it.
void register_layer2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
