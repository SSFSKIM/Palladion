// palladiond's jobs that K9 registers (C1 FD14, contract Y8 extended): build, render, sheet, keys,
// lint, dump and blobs, with the payloads of schema/jobs.fbs. Each registers through
// PALLADION_DAEMON_JOBS, so linking this library into palladiond is all it takes; register_jobs
// lets a test drive the same functions in process.
//
// The GPU device is the daemon's, created on the first job that needs it (render, sheet, keys)
// and kept with the renderers it built, one per resolved preset, the two most recently used:
// that is what an edit loop finds warm. Every request that names a package names its hash
// too, and a file that holds another package is refused (PACKAGE_CHANGED). A daemon that only builds or measures never opens a device. Validation follows
// the environment the daemon was started in: PALLADION_GPU_VALIDATION=1 turns on Vulkan
// validation, or on Metal the debug layer that MTL_DEBUG_LAYER and MTL_SHADER_VALIDATION
// already enabled at process start; the replies count backend errors either way.
#pragma once
#include <string_view>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon::jobs {

/// SHA-256 of schema/jobs.fbs, as 64 lowercase hex digits: what every request's
/// `jobs_schema` must carry.
std::string_view jobs_schema_id() noexcept;

void register_jobs(JobRegistry& registry);

}  // namespace palladion::daemon::jobs
