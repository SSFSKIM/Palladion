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
// image changes it. Clients obtain it by running `palladiond --print-build-id`, or reuse
// the id they remembered in the runtime directory for those same bytes: trusted only while
// the binary's stat key is the one read before and after its hash and the binary was
// settled before that hash (python/palladion/client/client.py, after build_id_of, states the
// rule both clients follow and its accepted limits).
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

// The id of the image this process runs. On Linux it reads /proc/self/exe, which is
// that image even if its path has since been rebuilt or removed. On macOS it reads the
// file at the executable's path and checks that the file is the vnode the process's
// text is mapped from; when it is not (the executable was replaced after this process
// started), it throws std::runtime_error rather than name the running code by another
// file's bytes.
BuildId build_id_of_self();

std::string to_hex(std::span<const std::uint8_t> bytes);

}  // namespace palladion::daemon
