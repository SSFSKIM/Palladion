// The render job's frame files, exposed to its tests (jobs.cpp).
#pragma once
#include <cstdint>
#include <filesystem>
#include <span>

namespace palladion::daemon::jobs::detail {

/// `path` becomes another name of `existing`'s file: a hard link made beside it and renamed over
/// it, so a reader never sees a partial or missing file, and nothing when `path` already is that
/// file (a frame listed twice). Where the link cannot be made (a filesystem without hard links,
/// the per-inode link limit), `bytes`, the frame's own, are written atomically instead.
void link_frame(const std::filesystem::path& existing, const std::filesystem::path& path,
                std::span<const std::uint8_t> bytes);

}  // namespace palladion::daemon::jobs::detail
