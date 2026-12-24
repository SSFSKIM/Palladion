// palladiond's server loop (C1 FD14, contract Y8; owner K3).
#pragma once
#include <chrono>
#include <filesystem>
#include <string>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

struct ServerOptions {
  std::filesystem::path socket;
  std::string build_id;  // the engine build id, 64 hex digits
  const JobRegistry* jobs = nullptr;
  // When >= 0, "ready <pid> idle-exit <seconds> <source>\n" is written here once the socket
  // listens, and it is closed.
  int ready_fd = -1;
  // When >= 0, a descriptor of the start lock (beside the socket) that the starter holds
  // with flock; it is closed once the socket listens, which releases the lock if the
  // starter has let go of it too. Starting thereby stays owned until the socket is
  // published or this process dies.
  int lock_fd = -1;
  // Exit after this long with no job queued or running; zero never.
  std::chrono::seconds idle_exit{3600};
  // Where idle_exit came from: "default", "--idle-exit" or "PALLADION_DAEMON_IDLE_EXIT".
  std::string idle_exit_source = "default";
  // What the daemon draws with (ipc/frame_path.h), for its start line.
  std::string frame_path = "each request's";
  // How many jobs of Lane::Processor run at once; 0 asks the machine (JobQueue::processors_here).
  std::size_t processors = 0;
};

// Serves until the `shutdown` job, SIGTERM or SIGINT, the idle limit, or the socket path
// no longer naming this daemon's socket (it was removed, or another daemon took it).
// Returns the process exit status. The socket is removed on the way out if it is still
// this daemon's.
int serve(const ServerOptions& options);

}  // namespace palladion::daemon
