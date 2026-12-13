// The reload child's own folder of Apple's caches, emptied before PipelineCache.ReloadsAcrossProcesses's first process
// so its cold figure starts from a known state (the plan's M3 item "What a cut costs": the cold figures moved with the
// state of Apple's cache). Test code of the battery, never the layer's: the layer deletes nothing of Apple's.
//
// The one removal: <the user's cache root as the system reports it>/org.palladion.gpu-reload-child, and only that.
// It is refused by name, deleting nothing, unless the identifier is exactly the reload child's, the root is an absolute
// real directory already in its physical form (no link, no "." or ".."), the folder is a real directory (not a link)
// whose parent is exactly that root, and every entry in it is one of Apple's cache entries by exact name and a real
// directory. The shared entries at the top of the root (com.apple.metal, com.apple.gpuarchiver, any com.apple.*) are
// refused by name. Nothing is matched by pattern, nothing above the folder is walked, and no path is built from HOME or
// the environment. Its answer names no path: whether the folder existed, and how many entries it held.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace palladion::gpu::battery {

// The reload child's bundle identifier (its Info.plist section, cpp/gpu/tests/CMakeLists.txt): used by it alone.
inline constexpr std::string_view kReloadChildIdentifier = "org.palladion.gpu-reload-child";

struct FolderEmptied {
    bool ok = false;           // emptied, or absent
    bool existed = false;      // the folder was there
    uint64_t entries = 0;      // its top-level entries before the removal
    std::string refusal;       // why nothing was removed (ok false); names no path
};

// The user's cache root as confstr(_CS_DARWIN_USER_CACHE_DIR) gives it, in its physical form (empty off macOS, or when
// the system gives none).
std::filesystem::path userCacheRoot();

// Removes root/identifier under the checks above.
FolderEmptied emptyCacheFolder(const std::filesystem::path& root, std::string_view identifier);

}  // namespace palladion::gpu::battery
