// Which of two requests that write one file has it in the end: the later one, whichever job ends first.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>

namespace palladion::daemon::jobs {

/// Runs `publish`, which puts the file of the request of this `arrival` (JobRequest::arrival) at `path`, unless a later
/// request's is there; then returns false. One publication runs at a time in the process. One that throws leaves the
/// path as it was.
bool publish_in_order(std::uint64_t arrival, const std::filesystem::path& path, const std::function<void()>& publish);

/// A name of this process's own for a file beside `out`, which is renamed to it when it's whole: so the rename stays on one file system.
std::filesystem::path staging_path(const std::filesystem::path& out);

}  // namespace palladion::daemon::jobs
