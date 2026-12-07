// The engine build id (C1 FD14, FD6's render epoch; owner K3).
//
// The engine build id is BLAKE3-256 of the executable image of the process that renders,
// written as 64 lowercase hex digits. In production that process is palladiond (the
// native `palladion` command is always a client of the daemon and never renders in
// process). A test or tool that renders in its own process (a fixture runner, a replay
// tool) takes its own id from build_id_of_self() applied to its own image, and uses its
// own cache root. Every library whose code can change a frame is linked statically into
// that executable, or its identity enters the id: the system's C and C++ runtimes are
// the only dynamic libraries palladiond links.
//
// Two builds whose images are byte-identical share an id; anything that changes the
// image changes it. Clients read it without hashing from the sidecar the build writes
// beside palladiond (`palladiond.build-id`: the id, then the size, mtime and ctime in
// nanoseconds, device and inode of the file it was computed from), trusted only while
// all five match the file, and otherwise run `palladiond --print-build-id`. Nothing can
// set a file's ctime, so a file replaced in place, or by another, no longer matches;
// write_build_id_sidecar makes sure no later change can share the recorded ctime.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace palladion::daemon {

using BuildId = std::array<std::uint8_t, 32>;

// BLAKE3-256 of the file's bytes; throws std::runtime_error when it cannot be read.
BuildId build_id_of_file(const std::filesystem::path& path);

// The id of the image this process runs, with the stat of the file it was read from.
// On Linux it reads /proc/self/exe, which is that image even if its path has since been
// rebuilt or removed. On macOS it reads the file at the executable's path and checks
// that the file is the vnode the process's text is mapped from; when it is not (the
// executable was replaced after this process started), it throws std::runtime_error
// rather than name the running code by another file's bytes.
struct SelfImage {
  BuildId id;
  std::uint64_t size = 0;
  std::uint64_t mtime_ns = 0;
  std::uint64_t ctime_ns = 0;
  std::uint64_t dev = 0;
  std::uint64_t inode = 0;
  bool same_file_state(const SelfImage& o) const {
    return size == o.size && mtime_ns == o.mtime_ns && ctime_ns == o.ctime_ns && dev == o.dev && inode == o.inode;
  }
};
SelfImage self_image();

inline BuildId build_id_of_self() { return self_image().id; }

// Writes the sidecar for this executable at `path`, by rename of a finished file. It
// first waits until the file's ctime is older than any file system clock's tick (it
// reads the image again once it is, and again if that read differs), so that a change
// after the recorded read cannot leave the ctime as recorded.
void write_build_id_sidecar(const std::filesystem::path& path);

std::string to_hex(std::span<const std::uint8_t> bytes);

}  // namespace palladion::daemon
