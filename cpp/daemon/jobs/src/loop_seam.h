// A test-only seam in the frame loop's requests (loop_request.cpp), exposed to their GPU tests: never set outside a test.
#pragma once
#include <functional>

#include "palladion/render/source/setup.h"

namespace palladion::daemon::jobs::detail {

/// When set, it changes what the loop's nodes are made of, so that one can fail on demand. Read when a process first
/// draws with a 2D function, so a test sets it before its first request.
using LoopPartsEdit = std::function<void(render::source::Parts&)>;
LoopPartsEdit& loop_parts_edit();

}  // namespace palladion::daemon::jobs::detail
