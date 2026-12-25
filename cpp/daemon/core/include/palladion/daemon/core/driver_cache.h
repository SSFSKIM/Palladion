// Where NVIDIA's driver keeps what it compiles for this daemon.
//
// By default all of a user's programs share one folder of 1 GB (the driver's README, "OpenGL Shader Disk Cache"; it holds
// for Vulkan too), with one file for each program's name, and past that size the driver throws files out. A build's
// pipelines are 160 MB, so on a machine that builds and tests the daemon's file goes with the others. Without it the
// driver takes the device's own cache (gpu.h, DeviceOptions::pipelineCache) and yet finds nothing in it, and the next
// daemon compiles everything again: 150 s of two processors beside its first films, in place of 2 s (615.71 on an L4).
#pragma once

namespace palladion::daemon {

// Names the driver a folder of the daemon's own, ${XDG_CACHE_HOME:-~/.cache}/palladion/driver, with room for some 25
// builds. Whoever set the driver's variables keeps what they say. Before any other thread, and before a driver is
// opened: it reads them once in a process. Nothing on a Mac.
void own_driver_cache();

}  // namespace palladion::daemon
