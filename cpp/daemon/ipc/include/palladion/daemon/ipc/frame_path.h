// Which renderer draws: the present one, or the frame loop (C12). $PALLADION_FRAME_PATH, by command:
//
//              master, chunks, frame, sheet (jobs.fbs gives those a `renderer`)     everything else
//   unset      kLoopByDefault: the loop, and the present one for what it refuses     the present one
//   present    the present one                                                      the present one
//   loop       the loop, and what it refuses fails                                  render and keys by the loop, the rest refused
//
// Whatever is unset, a package that holds what the present renderer cannot draw (jobs' frame_keys.h, loop_only: a gradient,
// a group that shows as one, ...) is the loop's on a Mac too, and render and keys of it are the loop's everywhere.
//
// The daemon of the first two rows is one, and opens each of the two devices when a request needs it. "loop" has a daemon
// of its own, with the loop's device alone: the socket's name carries it. python/palladion/client/client.py reads the
// variable by the same rule.
#pragma once
#include <string>

namespace palladion::daemon::ipc {

inline constexpr const char* kFramePathVar = "PALLADION_FRAME_PATH";

// Whether the frame loop draws the videos, frames and sheets that name no renderer. On a Mac the present renderer does until
// the loop has been timed there, but for the pictures asked for while the loop makes a video.
#ifdef __APPLE__
inline constexpr bool kLoopByDefault = false;
#else
inline constexpr bool kLoopByDefault = true;
#endif

enum class FramePath { Any, Loop };  // a process's: each request's own, or the loop alone

// Of $PALLADION_FRAME_PATH. Throws std::invalid_argument, naming the variable, for a value other than the three above.
FramePath frame_path_from_env();
// What a client asks for by it, as jobs.fbs's `renderer`: "", "loop" or "present". Throws the same.
std::string renderer_from_env();
// Which 2D function draws a request's frames: "coverage2d", N5's, which only the frame loop has and draws with when unset;
// or "tier0", today's. A client's choice for each request (jobs.fbs's RenderSettings.overlay), never the daemon's.
inline constexpr const char* kOverlayVar = "PALLADION_2D";
inline constexpr const char* kTodaysOverlay = "tier0";
std::string overlay_from_env();

const char* name_of(FramePath);  // "each request's", "loop"

// The file name of the socket of the daemon of `build_id` on a path, in the user's runtime directory.
std::string socket_name(const std::string& build_id, FramePath);

}  // namespace palladion::daemon::ipc
