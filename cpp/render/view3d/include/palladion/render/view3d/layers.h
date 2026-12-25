// What lies over surfaces, a coat and a sheen, and a gloss drawn out one way (scene::SurfaceLayers), is drawn by modules of their own,
// in the places of those that light surfaces with images (shaders/light/layers.slang): a frame of a package that states none
// has the engine's registry and reads nothing of it.
#pragma once
#include "palladion/graph/registry.h"

namespace palladion::render::view3d {

/// The registry's implementations that light a surface, with that code. For a package that may have such a surface
/// (scene::OpenedScene::may_layer), once.
void light_layers(graph::Registry&);

}  // namespace palladion::render::view3d
