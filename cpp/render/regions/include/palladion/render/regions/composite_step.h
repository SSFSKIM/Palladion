// The composite of a one-step exposure inside a kernel that goes on to do something else with each pixel: a fused form
// (graph::FusedForm) whose first link is engine.composite, one step. The kernel includes
// shaders/regions/compose_step.slang and gets the composite's own pixels; the form's callbacks take from here what that
// file reads, so neither the arithmetic nor its inputs are written twice.
#pragma once
#include <span>

#include "palladion/graph/exec.h"
#include "palladion/render/regions/regions.h"

namespace palladion::render::regions { class CompositeFrame; }
namespace palladion::render::regions::composite_step {

/// Each context's first node is the composite: a form with links before it hands a copy without them.
///
/// An own slot of the form: the background and the view transforms' tables, which `upload` writes.
graph::SlotTemplate tables();
/// The first uses of the pass that composes, `tables` being own slot `slot`, for the form's first link as lowered: how
/// many there are depends on the overlay's form. `inputs` reads them by position, so the form's own come after them.
std::vector<graph::UseTemplate> uses(U slot, const graph::NodeShape& composite);
/// The same for a form that draws the view itself and stores none: `raster` in the view's place, the composite being
/// link `link` of the form. `raster_inputs` reads them.
std::vector<graph::UseTemplate> raster_uses(U slot, graph::SlotRef raster, const graph::NodeShape& composite, U link);
/// The bytes of that one slot, or why this frame cannot be composed.
graph::Sizes sizes(const graph::SizeContext&);
/// The bytes of that slot for this frame's view transform, where a kernel that has one adds up the exposure itself.
std::uint64_t table_bytes(const CompositeFrame&);
/// The tables of a view transform (CompositeFrame::view), which follow the background there; none for one that has none.
std::span<const float> look_tables(U view);
/// The form's CPU work. `spare`: bytes at the slot's end that the form added to it, for itself.
void upload(const graph::CpuContext&, U slot, std::uint64_t spare = 0);
/// The values the kernel's push block holds (compose_step.slang says which it names).
struct Inputs {
  std::uint64_t tables = 0, samples = 0, overlay = 0, overlay_tiles = 0;
  U records = 0, flags = 0;
  std::uint64_t ow = 0, s = 0, edge = 0;
};
Inputs inputs(const graph::RecordContext&, const gpu::PassEncoder&);
Inputs inputs_from(const graph::RecordContext&, const gpu::PassEncoder&, U first);  // of a pass whose uses from `first` on are the tables and the overlay
Inputs raster_inputs(const graph::RecordContext&, const gpu::PassEncoder&);  // `ow` is the raster
/// The composite's own estimate of a texel of one step.
graph::Cost::Fs price(gpu::DeviceClass);

}  // namespace palladion::render::regions::composite_step
