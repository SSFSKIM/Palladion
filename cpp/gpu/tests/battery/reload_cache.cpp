#include "reload_cache.h"

#include <array>
#include <system_error>
#include <unistd.h>

namespace palladion::gpu::battery {

namespace fs = std::filesystem;

namespace {

// The entries Apple's caches write in a program's folder, by exact name (N3's graph-cost-coldcache list, from what its
// folder held on the mini).
constexpr std::array<std::string_view, 3> kAppleEntries{"com.apple.metal", "com.apple.metalfe",
                                                        "com.apple.gpuarchiver"};

bool appleEntry(const std::string& name) {
    for (std::string_view e : kAppleEntries)
        if (name == e) return true;
    return false;
}

FolderEmptied refuse(std::string why) {
    FolderEmptied r;
    r.refusal = std::move(why) + "; nothing removed";
    return r;
}

}  // namespace

fs::path userCacheRoot() {
#if defined(__APPLE__)
    char b[1024] = {};
    const size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, b, sizeof b);
    if (n == 0 || n > sizeof b) return {};
    std::error_code ec;
    fs::path p = fs::canonical(b, ec);  // physical: /private/var where confstr says /var
    return ec ? fs::path() : p;
#else
    return {};
#endif
}

FolderEmptied emptyCacheFolder(const fs::path& root, std::string_view identifier) {
    if (identifier.rfind("com.apple.", 0) == 0)
        return refuse("asked to remove " + std::string(identifier) + ", a shared entry of Apple's cache root");
    if (identifier != kReloadChildIdentifier)
        return refuse("asked to remove " + std::string(identifier) + ", not the reload child's identifier");
    std::error_code ec;
    if (root.empty() || !root.is_absolute()) return refuse("the cache root is not an absolute path");
    const fs::file_status rs = fs::symlink_status(root, ec);
    if (ec || !fs::exists(rs)) return refuse("the cache root does not exist");
    if (fs::is_symlink(rs) || !fs::is_directory(rs)) return refuse("the cache root is not a real directory");
    const fs::path physical = fs::canonical(root, ec);
    if (ec || physical != root) return refuse("the cache root is not in its physical form");
    const fs::path folder = root / std::string(identifier);
    const fs::file_status fst = fs::symlink_status(folder, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return refuse("the folder could not be read");
    FolderEmptied out;
    if (!fs::exists(fst)) {
        out.ok = true;
        return out;
    }
    if (fs::is_symlink(fst) || !fs::is_directory(fst)) return refuse("the folder is not a real directory");
    const fs::path resolved = fs::canonical(folder, ec);
    if (ec || resolved.parent_path() != root || resolved.filename() != std::string(identifier))
        return refuse("the folder does not resolve to itself under the cache root");
    // Every top-level entry by name; the listing must succeed (a failed one is no evidence of what else is there).
    uint64_t n = 0;
    std::string refused;
    fs::directory_iterator it(folder, ec);
    if (ec) return refuse("the folder could not be listed");
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) return refuse("the folder could not be listed");
        const std::string name = it->path().filename().string();
        const fs::file_status es = fs::symlink_status(it->path(), ec);
        if (ec || !appleEntry(name) || fs::is_symlink(es) || !fs::is_directory(es))
            refused += (refused.empty() ? "" : ", ") + name;
        ++n;
    }
    if (ec) return refuse("the folder could not be listed");
    if (!refused.empty()) return refuse("the folder holds entries that are not Apple's cache directories: " + refused);
    fs::remove_all(folder, ec);  // links below the checked entries are removed as links, never followed
    if (ec) {
        FolderEmptied partway;
        partway.existed = true, partway.entries = n;
        partway.refusal = "the removal failed partway (what it removed was inside the checked folder)";
        return partway;
    }
    out.ok = true, out.existed = true, out.entries = n;
    return out;
}

}  // namespace palladion::gpu::battery
