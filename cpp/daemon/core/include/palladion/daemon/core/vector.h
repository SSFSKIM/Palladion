// The jobs `import_svg`, `trace_picture` and `shape` (owner C2; cpp/daemon/ipc/schema/measure.fbs has their
// messages): an SVG file's parts, a picture as shapes, and operations on filled shapes, by rust/palladion_vector. They
// read nothing but their request, and touch no device. A file, or a large shape, is worked on in a process of its own
// (alone.h).
#pragma once
#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

void register_vector_jobs(JobRegistry& registry);

// That process, started with kAloneOption for the job `name`: its exit status.
int run_vector_job_alone(const char* name);

}  // namespace palladion::daemon
