// The jobs `import_svg` and `shape` (owner C2; cpp/daemon/ipc/schema/measure.fbs has their
// messages): an SVG file's parts, and operations on filled shapes, by rust/palladion_vector. Both
// read nothing but their request, and touch no device.
#pragma once
#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

void register_vector_jobs(JobRegistry& registry);

}  // namespace palladion::daemon
