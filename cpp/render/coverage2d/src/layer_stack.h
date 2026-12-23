// Which of a step's kept layers lie under or over all of its other draws (layer_view.h).
#pragma once
#include "palladion/render/coverage2d/layer_view.h"

namespace palladion::render::coverage2d {
std::shared_ptr<const LayerStack> layer_stack(const std::shared_ptr<const scene::OverlayStep>& step, const StepLayers& layers);
}
