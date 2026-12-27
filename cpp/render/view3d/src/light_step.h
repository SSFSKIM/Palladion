// What a node does for the brightest light of each tile of the view that it stores (graph/forms.h, y10.v3; palladion/tile_light.slang):
// a pass before all others makes the words zero, its pixels raise them, and its pixels' own records begin after them.
#pragma once
#include "palladion/graph/exec.h"
#include "palladion/graph/forms.h"

namespace palladion::render::view3d::light_step {
using U = std::uint32_t;
inline constexpr U kStore = 3;  // of y10.v3

inline graph::PassTemplate clear(U store = kStore) {
  return {"clear light", gpu::PassKind::Fill, 0, graph::Axis::None, {{graph::SlotRef::output(graph::Port::Main, store), gpu::Access::Write, gpu::kStageCopy}}, {}, {}};
}
inline void record_clear(graph::RecordContext& c, U width, U height) { c.list.fill(c.pass, 0, graph::light_words(width, height) * 4, 0); }
/// The first pass that raises them: it writes the rest of the view, and these it finds cleared.
inline graph::UseTemplate raised(U stage, U store = kStore) { return {graph::SlotRef::output(graph::Port::Main, store), gpu::Access::ReadWrite, stage}; }
/// The pool of the pixels' records, whose first the words have.
inline gpu::BumpCounterWords pool(U width, U height, std::uint64_t store_bytes) { return {U(graph::light_records(width, height) * 16), U(store_bytes / 4)}; }

}  // namespace palladion::render::view3d::light_step
