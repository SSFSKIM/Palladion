// Kept layers (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md): a content that only moves is drawn once, on
// cells of its own space, and frames read it. One part of one is a product of the graph, engine.layer2d, whose
// parameters are all it depends on, so any frame may read what another made.
// (layer_view.h has the cells and the parts, and how a frame reads them.) The product's form is kLayerForm: one component
// of words, a word a tile of LayerPlace and what those name (layer_layout.h).
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::loop {
class ResidentSet;
class ResidentStore;
}

namespace palladion::render::coverage2d {

class FrameParts;
inline constexpr char kLayerKind[] = "engine.layer2d";
inline constexpr char kLayerForm[] = "motion.layer2d.v1";
inline constexpr char kLayerPack[] = "coverage2d.pack";

// The pictures of the layers that change in a frame (drawn_layers.h), all of them by one node of that frame. Its form has
// motion.overlay.v2's two components, one picture's tiles behind another's: a reader of a picture whose first tile is F
// gives overlayRecord `pixels + 256 F`, `tiles + F` and the picture's own width.
inline constexpr char kLayersKind[] = "engine.layers2d";
inline constexpr char kLayersForm[] = "motion.layers2d.v1";

graph::Params layer_params(const LayerName&);
LayerName layer_name(std::span<const graph::Value>);
// What the frame's graph reads (graph::build_today): of the kept layers, where there are any, and of what shaders of the package make.
std::vector<graph::LayeredStep> layered_steps(const FrameLayers&, const FrameParts* made = nullptr);
std::vector<graph::LayeredStep> shaded_steps(const scene::FrameDescription& frame, const FrameLayers* layers, const FrameParts* made, int width, int height,
                                             const CpuResources& resources);
std::vector<graph::ShaderPaint> shader_paints(std::span<const ShaderPicture>);

// What the graph asks of a part in every frame that reads it, whether or not it is made there.
struct LayerFacts {
  std::string error;  // it can't be drawn, and nothing below is set; kept for its frame alone
  LayerPlace place;
  bool packed = false;  // the front passes can't take it: the CPU draws and packs it, to `words` words
  std::string refusal;   // why, and its draws
  uint32_t draws = 0;
  bool folds = false;
  // The words that its tiles are taken to need, and the most that they can: with an edge LAYER_EDGE_WORDS and LAYER_MOST_WORDS,
  // of gradients alone LAYER_EIGHTH_WORDS and LAYER_PAIRS_WORDS (more only where a gradient has a hard step). What they
  // really need the pack pass counts (LayerStore::room).
  uint32_t words = 0, most_words = 0;
  std::vector<graph::Count> counts;
};
struct LayerInput {
  std::shared_ptr<const LayerFacts> facts;
  bin::Upload upload;  // what it is drawn from, laid out on the host
  std::shared_ptr<const LayerWords> words;  // or what it is, if it is packed there
};

// Of the contents and parts that a render's frames named, by their names, so that a frame that only reads a layer lays
// nothing out; and the threads that lay out the many parts of a frame that makes them. Shared by its workers. Bounded: once
// a table is full another starts, and what is still found is copied.
class LayerStore {
 public:
  explicit LayerStore(size_t most = 4096);
  ~LayerStore();
  std::shared_ptr<const LayerFacts> facts(const LayerName&) const;
  using Pictures = std::vector<std::shared_ptr<const PictureWords>>;
  // `Pictures`: that its paints read. They hold the package they are made from, so they are known here only while a frame has them.
  void keep(const LayerName&, std::shared_ptr<const LayerFacts>, const Pictures& = {});
  // facts(), or else what `lay_out` says, which one caller at a time runs for a name: the frames that are begun together
  // name the same new parts, and the others wait for the first one's. Nothing is kept here of what it says.
  std::shared_ptr<const LayerFacts> facts(const LayerName&, const std::function<std::shared_ptr<const LayerFacts>()>& lay_out);
  // Those of a part that may not have been made yet, for the asker to hold: for the first kBegun after it was laid out, a frame each; then none.
  Pictures begun(const LayerName&) const;
  static constexpr uint32_t kBegun = 32;  // more than the frames that a render has begun at once
  uint64_t laid_out() const;  // parts, so far
  // The words that a part is given room for: a quarter more than it is taken to need, or what others of its content were found
  // to need where that is more (`found`, which the pack pass says of a part that had too little room). It is no more than room:
  // what a frame reads of layers doesn't follow from it.
  uint64_t room(const LayerName&, const LayerFacts&) const;
  void found(const LayerName&, const LayerFacts&, uint64_t words);
  const std::shared_ptr<LayerCells>& cells() const;  // for frame_layers
  // What device draws the parts: on apple_tile the CPU draws and packs those that the front passes would take too long for
  // (LayerFacts::packed). Said by who knows it, before the first part; a store is of one device's.
  void draw_on(gpu::DeviceClass);
  std::optional<gpu::DeviceClass> device_class() const;
  // f(i) of every i below n, on threads of the store's own beside this one; alone on this one while another call has them.
  void share(size_t n, const std::function<void(size_t)>& f);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Where the pictures that paint a frame's parts are to lie: in the device's resident memory, once for all the parts and frames
// that read them, rather than with each part's upload. `parts`: those the frame reads. The others go with the part, as do
// those of a part that is made again after an eviction; the words are the same.
struct LayerResidents {
  loop::ResidentStore& store;
  uint64_t room;  // bytes of that memory they may take
  std::span<const LayerName> parts;
};

// The layers a frame may make or read. A part is laid out when its node is sized, or where the store has no facts of it.
// `from`: what others of the frame's have laid out, which this one then has too.
class LayerData {
 public:
  static std::shared_ptr<const LayerData> make(std::vector<std::shared_ptr<const scene::PictureContent>> contents,
                                               std::shared_ptr<LayerStore> store = nullptr, std::shared_ptr<bin::PathStore> paths = nullptr,
                                               std::shared_ptr<SoftStore> soft = nullptr,
                                               std::span<const std::shared_ptr<const LayerData>> from = {}, const LayerResidents* lie = nullptr);
  ~LayerData();
  std::shared_ptr<const LayerFacts> facts(const LayerName&, const CpuResources&) const;  // null: the frame has no such content
  const LayerInput* build(const LayerName&, const CpuResources&) const;  // null: the frame has no such content
  const LayerInput* find(const LayerName&) const;                        // null: not built
  // LayerStore::room as this frame first asked, so that all that is sized for it agrees; `found`: what the pack pass said of
  // the part when it had less. A part that turns out larger than its room is made again, and with it all that its unit makes.
  uint64_t room(const LayerName&, const LayerFacts&, std::optional<uint64_t> found) const;
  const std::shared_ptr<const loop::ResidentSet>& residents() const { return residents_; }  // the frame's; null: none
  // What a part is laid out as, `window` of it, for a device of that class; `known`: what is known of the part, or null.
  static LayerInput lay_out(const LayerName&, const std::shared_ptr<const scene::PictureContent>&, const CpuResources&, LayerCells&, bin::PathStore*,
                            SoftStore*, const LayerFacts* known, const LayerPlace* window = nullptr, std::optional<gpu::DeviceClass> device = {});

 private:
  struct Slot;
  LayerData();
  std::vector<std::shared_ptr<const scene::PictureContent>> contents_;
  std::shared_ptr<LayerStore> store_;
  std::shared_ptr<bin::PathStore> paths_;
  std::shared_ptr<SoftStore> soft_;
  std::shared_ptr<const loop::ResidentSet> residents_;
  ResidentPlaces resident_;
  LayerStore::Pictures begun_;  // for the frames after this one, which may make the same parts
  mutable std::mutex mutex_;
  mutable std::vector<std::shared_ptr<Slot>> slots_;
  mutable std::vector<std::pair<LayerName, uint64_t>> rooms_;
};

// What a frame reads, and what makes it. The layers that it reads take at most `most` bytes, by what they are taken to need
// (LayerFacts::words, which many together do not pass), and nearly twice that whatever their tiles hold: where it is more,
// the lowest are drawn in the frame. So what is kept still follows from the package, the frame and its size. Null where it
// reads none.
// `drawn`: the contents of those drawn. A draw of such a picture alone has no draws but its content's, which the CPU then
// makes pixels of in every frame: so a frame is described anew without them (scene::Worker::describe), and read again.
struct FrameReads {
  std::shared_ptr<const FrameLayers> layers;
  std::shared_ptr<const LayerData> data;
  std::shared_ptr<const FrameParts> parts;  // the nodes that make them, where they are made for this frame alone
  std::vector<ir::Hash> drawn = {};
};
// Of what frames share, as much as `limit` holds twice: where a camera's move gives every layer another size at once, the next
// frame's pictures have room beside this one's, and neither pushes out what the other reads.
constexpr uint64_t most_layer_bytes(uint64_t limit) { return limit / 2; }
inline constexpr uint64_t kMostLayerBytes = uint64_t(3) << 29;  // that of a 24 GB device, whose frames share an eighth of it
// `alone`: no other frame is drawn with this one, so it makes what it reads of them by itself (frame_parts.h), and it is the
// same picture; not where the front passes refuse a part.
FrameReads read_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources, const std::shared_ptr<LayerStore>& store,
                       std::shared_ptr<bin::PathStore> paths = nullptr, std::shared_ptr<SoftStore> soft = nullptr, uint64_t most = kMostLayerBytes, bool alone = false);

// The kind, its form and its members: the front passes of engine.overlay2d, for solid steps and for those that fold,
// drawing into scratch, and the pass that packs it; and for a part that they refuse, the CPU, whose words are uploaded.
void register_layer2d(graph::Registry& r, const Options& options = {});
// engine.layers2d, its form and its members: the front passes, and for what they refuse, and where the device has none of
// them, the CPU's records. The kept parts that the pictures read are its inputs (port `layers`), in the order of
// DrawnLayers::names; `layers2d_params` are its parameters.
void register_layers2d(graph::Registry& r, const Options& options = {});
graph::Params layers2d_params(const DrawnLayers&);
// kLayerForm, where the registry has it not yet: the overlay's members name it, whether or not the kind is there.
void ensure_layer_form(graph::Registry& r);

}  // namespace palladion::render::coverage2d
