// Which renderer a daemon draws with: the present one, or the frame loop (C12). One daemon opens one of the two
// devices, so the choice is the process's, from its environment, and a client reaches only a daemon of its own choice:
// the socket's name carries it. python/palladion/client/client.py reads the variable by the same rule.
#pragma once
#include <string>

namespace palladion::daemon::ipc {

inline constexpr const char* kFramePathVar = "PALLADION_FRAME_PATH";

enum class FramePath { Present, Loop };

// $PALLADION_FRAME_PATH: unset or empty is the present renderer, "loop" the frame loop. Throws std::invalid_argument,
// naming the variable, for anything else.
FramePath frame_path_from_env();
// Which 2D function draws a request's frames, by its name in the frame loop; empty is today's. A client's choice for each
// request, and so in the request (jobs.fbs's RenderSettings.overlay), never the daemon's. Only the frame loop has another.
inline constexpr const char* kOverlayVar = "PALLADION_2D";
std::string overlay_from_env();

const char* name_of(FramePath);  // "present", "loop"

// The file name of the socket of the daemon of `build_id` on a path, in the user's runtime directory.
std::string socket_name(const std::string& build_id, FramePath);

}  // namespace palladion::daemon::ipc
