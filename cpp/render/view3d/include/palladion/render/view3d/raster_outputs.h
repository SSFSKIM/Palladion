// A one-step frame of an opaque view in two passes: the view's raster, and an output kind that composes and codes each
// texel from the raster's four samples (graph::FusedForm over engine.view3d, engine.composite and the output kind). The
// view's resolve, its stored products and the pool of edge samples, which a frame may outgrow and be drawn again, are
// not there. The bytes are those of the passes it replaces.
//
// Taken where the exposure has one step, nothing in the view is translucent and no glyph is on a card, nothing else
// reads the view or the picture, the store keeps neither, and no ids are asked for. An overlay may lie over the view.
// Otherwise loop::register_fused_outputs' forms, or the chain, run.
//
// Where something is translucent or a glyph is on a card, a second form runs under the same conditions. It fills the
// view's lists as the view does, composes the four samples of each pixel that has one into a store of its own, 64 bytes
// a pixel, and codes every other pixel from the raster. A frame whose pools overflowed is made again, as the view is.
#pragma once
#include <string>

#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

/// "view3d.raster.rgba8" and so on, with ".metal" on apple_tile.
std::string raster_output_id(loop::FusedOutput, gpu::DeviceClass);
/// The form for one device class, over the opaque member that register_view3d registers with these `counts`.
graph::FusedForm raster_output(loop::FusedOutput, gpu::DeviceClass, CountLinks counts = CountLinks::Granted);
/// The same with lists, "view3d.lists.rgba8" and so on, over the general member.
std::string list_output_id(loop::FusedOutput, gpu::DeviceClass);
graph::FusedForm list_output(loop::FusedOutput, gpu::DeviceClass, CountLinks counts = CountLinks::Granted);
/// Every form. After register_view3d, regions::register_composite and loop::register_output_kinds.
void register_raster_outputs(graph::Registry&, CountLinks counts = CountLinks::Granted);

}  // namespace palladion::render::view3d
