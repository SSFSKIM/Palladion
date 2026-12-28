// The pictures of the layers that change in a frame (engine.layers2d; C4's layers in the world), each on cells of its
// own and all of them in one run of the front passes. A picture's bytes are those that engine.overlay2d gives the same
// step alone at that size, but that its colours don't stop at white: where one may pass it (scene::may_pass_white), all of the
// frame's pictures are held as CpuFrame's `above` has it, which moves no colour up to white by more than 2^-16. Kept pictures among a layer's draws are read from their parts.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer_view.h"

namespace palladion::render::coverage2d {

struct LayerPicture {
  // As a step of a frame of width x height cells, of which `unit` are a unit: y up, 0 the picture's middle.
  std::shared_ptr<const scene::OverlayStep> step;
  uint32_t width = 0, height = 0;
  float unit = 1;
};
// A content in its own space (y up), whose draws are Direct, as `to_cells` lays it: the transform to cells, y down, from
// the picture's corner, and what multiplies the width of a stroke. `unit`: cells, of a unit of the space that
// scene::PictureUse::kept is told in, so that the kept pictures in it are read from the parts that a frame reads whose unit
// has as many pixels.
LayerPicture layer_picture(const scene::OverlayStep& content, const scene::OverlayHeader& to_cells, uint32_t width, uint32_t height, float unit = 1);

class DrawnLayers {
 public:
  struct Picture {
    std::shared_ptr<const scene::FrameDescription> frame;  // whose one step it is
    std::shared_ptr<const FrameLayers> layers;             // that it reads; null: none
    uint32_t width = 0, height = 0;
    uint64_t tile = 0;            // the first of its tiles in the product, one picture's behind another's
    std::vector<uint32_t> reads;  // by layer that it reads, its place in names()
    const StepLayers* read() const { return layers ? &layers->read[0] : nullptr; }
  };
  // `cells`: null, and kept pictures are drawn on the pictures' own cells; `anew`: contents that are drawn there all the
  // same. Throws std::invalid_argument for a picture without a size.
  static std::shared_ptr<const DrawnLayers> make(const std::vector<LayerPicture>& pictures, const CpuResources& resources,
                                                 const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> anew = {});
  const std::vector<Picture>& pictures() const { return pictures_; }
  uint64_t tiles() const { return tiles_; }  // of all
  // The kept parts that they read, once each, in the order of the node's inputs; and of what contents they are.
  const std::vector<LayerName>& names() const { return names_; }
  const std::vector<std::shared_ptr<const scene::PictureContent>>& contents() const { return contents_; }
  // What shaders of the package make for their draws, each once, in the order of the node's inputs.
  const std::vector<ShaderPicture>& shaders() const { return shaders_; }
  bool folds() const { return folds_; }  // whether a picture has groups or paints: then all go through the passes for those
  bool above() const { return above_; }  // whether a colour of a picture may pass white
  const ir::Hash& hash() const { return hash_; }

 private:
  std::vector<Picture> pictures_;
  std::vector<LayerName> names_;
  std::vector<ShaderPicture> shaders_;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents_;
  uint64_t tiles_ = 0;
  bool folds_ = false, above_ = false;
  ir::Hash hash_;
};

}  // namespace palladion::render::coverage2d
