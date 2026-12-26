// driver_cache.h.
#include "palladion/daemon/core/driver_cache.h"

#include <cstdlib>

namespace palladion::daemon {

void no_driver_cache() {
#ifndef __APPLE__
  if (!std::getenv("__GL_SHADER_DISK_CACHE_PATH")) ::setenv("__GL_SHADER_DISK_CACHE", "0", 0);
#endif
}

}  // namespace palladion::daemon
