// The motion composite's folds as the programs register them.
#pragma once

#include "palladion/gpu/device_class.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::source::test {

// Every fold on Vulkan, and the frame loop picks the one with the most views that fits the job's memory. On Apple's
// class only the fold of one view, until the others have been timed on a Mac: they work there.
inline void register_folds(graph::Registry& r, gpu::DeviceClass cls, regions::ViewReads reads = regions::ViewReads::Whole) {
  regions::register_composite(r, reads);
  if (cls != gpu::DeviceClass::AppleTile) regions::register_composite_views(r, reads);
}

}  // namespace palladion::render::source::test
