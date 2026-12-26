// Whether NVIDIA's driver keeps what it compiles for this daemon by itself: it doesn't, for the daemon does
// (gpu.h, DeviceOptions::pipelineCache).
//
// The driver's folder serves one process of a name at a time: a second beside it gets a file of its own, empty at first. It
// holds 1 GB for all of a user's programs, so that on a machine that builds and tests a daemon's part is gone within the
// hour. And while it is on, what the daemon kept is found only in part: a first picture's 83 pipelines then took 8 to 20
// s of processors, and 0.3 to 0.6 with it off (615.71 on an L4, 2026-12-26).
#pragma once

namespace palladion::daemon {

// Has the driver keep nothing. Whoever set its variables keeps what they say. Before any other thread, and before a
// driver is opened: it reads them once in a process. Nothing on a Mac.
void no_driver_cache();

}  // namespace palladion::daemon
