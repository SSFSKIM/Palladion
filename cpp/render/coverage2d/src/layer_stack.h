// How a step with kept layers is cut into its runs and what is laid about them (layer_view.h's LayerStack).
#pragma once
#include "palladion/render/coverage2d/layer_view.h"

namespace palladion::render::coverage2d {

// A draw of a step that a layer's view is read for, if any is, and the parts that it names, by their places in the view.
struct Seen {
  std::shared_ptr<LayerView> view;
  std::vector<std::pair<uint32_t, LayerName>> names;
  TileRange need{};  // the tiles that hold its pixels' middles
};
// `node` reads them: a view is of one node, which numbers its parts.
void read_by(StepLayers& node, const scene::Draw2& d, Seen& seen);

// The step's runs, or the step as it is where no layer can be laid or it isn't to be cut, on the end of `drawn` and `read`; `out` has the rest.
void cut_step(const std::shared_ptr<const scene::OverlayStep>& step, std::vector<Seen>& seen, bool cut, FrameLayers::Step& out,
              scene::FrameDescription& drawn, std::vector<StepLayers>& read);

}  // namespace palladion::render::coverage2d
