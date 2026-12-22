#pragma once
#include "palladion/graph/exec.h"

namespace palladion::render::view3d {
// The guarded pool must declare the largest request a single allocation
// can make, not just the size of an individual link.
void record_view(graph::RecordContext&, bool requested, std::uint32_t max_node_words, bool image_heads = false);
}
