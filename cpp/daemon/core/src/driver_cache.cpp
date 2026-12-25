// driver_cache.h.
#include "palladion/daemon/core/driver_cache.h"

#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace palladion::daemon {

void own_driver_cache() {
#ifndef __APPLE__
  constexpr const char *kSwitch = "__GL_SHADER_DISK_CACHE", *kPath = "__GL_SHADER_DISK_CACHE_PATH",
                       *kSize = "__GL_SHADER_DISK_CACHE_SIZE";
  if (std::getenv(kSwitch) || std::getenv(kPath)) return;
  const auto set = [](const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? v : nullptr;
  };
  std::filesystem::path dir;
  if (const char* cache = set("XDG_CACHE_HOME")) dir = cache;
  else if (const char* home = set("HOME")) dir = std::filesystem::path(home) / ".cache";
  else return;
  dir /= "palladion/driver";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return;  // the driver's own place, then
  ::setenv(kPath, dir.c_str(), 1);
  ::setenv(kSize, "4294967296", 0);
#endif
}

}  // namespace palladion::daemon
