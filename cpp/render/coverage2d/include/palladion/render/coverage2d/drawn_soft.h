// The blurred pictures that a frame draws for itself on the device: engine.soft2d. A picture's cells are its content drawn
// at the size that its blur needs, a third of its width a cell or a pixel of the frame, and two passes over them (soft.h).
// A content that several of them share the cells of (CellsJob::drawn) is drawn once. A picture that stands
// is made once by the CPU and kept in the device's resident memory (KeepPictures). One that changes with every frame, a
// moving figure's shadow, would be drawn there anew each time, and is drawn here instead: every pass draws all the pictures
// of a node, by the kernels that draw a step's coverage and paints, and the blur's two follow. The cells are the CPU's to
// the bit, so it changes no picture who makes them, nor may any name say it.
//
// Not drawn here: a blur in linear light, whose cells are means in light, one of more weights than the kernels take (wide
// along one axis and none along the other), the points of 3D samples, and what the front passes refuse.
//
// A content may itself be painted by blurred pictures. Those are drawn first, by nodes that this one's node reads. And one that is made from
// a sharper one (CellsJob::sharper) is not drawn but softened from that one's cells: engine.soften2d, which reads its node.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {

inline constexpr char kSoftKind[] = "engine.soft2d", kSoftenKind[] = "engine.soften2d";

class DrawnSoft {
 public:
  // A content on its cells, and the pictures that are blurred out of it.
  struct Picture {
    struct Made {
      std::shared_ptr<const LaterCells> of;
      uint64_t first = 0;  // of its cells in the node's product, in bytes
    };
    uint32_t width = 0, height = 0;
    bin::Upload upload;  // nothing where it is softened, which is one picture alone:
    std::vector<Made> made;
    uint32_t maker = 0;  // whose product has the sharper one's cells,
    uint64_t from = 0;   // from which byte on
  };
  // A node: pictures whose content takes at most kMostSoftTiles tiles and whose lists fit the device's buffers, or one.
  struct Maker {
    std::vector<uint32_t> pictures;
    uint32_t made = 0;  // out of them all
    uint32_t reads = 0;  // how many of the makers before it, from the first on
    uint64_t bytes = 0;
    ir::Hash hash;
    bool softens = false;  // an engine.soften2d
  };
  static constexpr uint32_t kMostSoftTiles = 1 << 15;  // 128 MB of pixels
  static constexpr uint64_t kMostSoftSlot = 1 << 28;   // the bytes of a buffer of its lists: a picture of 2^24 cells, a hard light's that fills a frame at 4K
  // Those of `pictures`, each named once, that the passes can draw; null: none. `soft`: for what their contents read.
  // `most`: the bytes of a buffer that the device binds at once.
  static std::shared_ptr<const DrawnSoft> make(const std::vector<std::shared_ptr<const PictureWords>>& pictures, const CpuResources& resources,
                                               SoftStore& soft, bin::PathStore* paths, uint64_t most = UINT64_MAX);
  const std::vector<Picture>& pictures() const { return pictures_; }
  const std::vector<Maker>& makers() const { return makers_; }
  const Maker* find(const ir::Hash& hash) const;
  // Where each picture lies, a maker being the range from `ranges` on.
  void places(uint32_t ranges, ResidentPlaces& to) const;

 private:
  struct Wanted;
  struct One;
  static std::shared_ptr<DrawnSoft> lay_out(std::span<const One> all, const CpuResources& resources, SoftStore& soft, bin::PathStore* paths, uint64_t most);
  std::vector<Picture> pictures_;
  std::vector<Maker> makers_;
};

// Its nodes, for graph::build_today. The parameters: the hash of all that one draws, and for how many its passes have dispatches.
std::vector<graph::BlurredNode> soft2d_nodes(const DrawnSoft&);
// The two kinds and their members. A product has kLayerForm.
void register_soft2d(graph::Registry& r, const Options& options = {});

}  // namespace palladion::render::coverage2d
