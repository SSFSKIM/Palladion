// The engine build id (C1 FD14, FD6's render epoch; owner K3).
//
// The engine build id is BLAKE3-256 of the bytes of the palladiond executable, written
// as 64 lowercase hex digits. Two builds whose daemons are byte-identical share it;
// anything that changes the daemon's bytes (a source, a flag, the compiler, a linked
// library, the dependency install, whose path names the lock hash) changes it. The
// daemon computes it from its own executable at start; everyone else asks the binary
// (`palladiond --print-build-id`) or hashes its file with build_id_of_file().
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

// The running executable's: on Linux the image this process was started from, even if
// its path has since been rebuilt or removed; on macOS the file at its path.
BuildId build_id_of_self();

std::string to_hex(std::span<const std::uint8_t> bytes);

}  // namespace palladion::daemon
