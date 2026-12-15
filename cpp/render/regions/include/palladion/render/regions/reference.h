// Test only. Call instead of register_composite after the engine kinds and
// forms. The overlay producer may already have registered Y5. A different
// layout is an error. This control must match the legacy picture exactly.
#pragma once

namespace palladion::graph { class Registry; }

namespace palladion::render::regions::testing {

void default_contraction(graph::Registry&);

}  // namespace palladion::render::regions::testing
