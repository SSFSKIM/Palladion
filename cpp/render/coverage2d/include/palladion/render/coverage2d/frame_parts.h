// The parts of kept layers that one frame reads, made for it alone: engine.parts2d. A part is a product that many frames
// share (engine.layer2d), drawn whole, by a run of the front passes of its own. A picture that no other frame is drawn with
// wants none of that: here each pass draws all the parts of a node, and of each only the tiles that the frame reads
// (FrameLayers::windows). They are the same drawing on the same cells, so every tile holds what the part's own does, and
// the frame is the same picture. The product's form is kLayerForm: one window's words after another's.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/layer.h"

namespace palladion::render::coverage2d {

inline constexpr char kPartsKind[] = "engine.parts2d";

class FrameParts {
 public:
  struct Part {
    LayerPlace window;
    bin::Upload upload;
    uint64_t first = 0;  // of its words in the product, in bytes
    uint32_t words = 0;  // after its tiles'
  };
  // A node: parts of one sort, whose pixels take at most kMostMakerTiles tiles and whose lists fit the device's buffers and one pass, or one part.
  struct Maker {
    std::vector<uint32_t> parts;
    bool folds = false;
    uint64_t bytes = 0;
    ir::Hash hash;
    graph::Params params() const;  // the hash of all that it draws, and kCardsRoom
  };
  static constexpr uint32_t kMostMakerTiles = 1 << 16;  // 256 MB of pixels
  static constexpr uint64_t kMostMakerSlot = 1 << 27;   // the bytes of a buffer of its lists: what the least of the devices binds at once
  // `inputs`: by window of the frame's layers what it is drawn from. Tells every step where its parts are made.
  static std::shared_ptr<const FrameParts> make(FrameLayers& frame, std::vector<LayerInput> inputs);
  const std::vector<Part>& parts() const { return parts_; }
  const std::vector<Maker>& makers() const { return makers_; }
  const Maker* find(const ir::Hash& hash) const;

 private:
  std::vector<Part> parts_;
  std::vector<Maker> makers_;
};

void register_parts2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
