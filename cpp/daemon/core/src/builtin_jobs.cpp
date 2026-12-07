// The daemon's own jobs besides `measure`: `shutdown`, and the test-only jobs behind
// palladiond --test-jobs, which K3.c's tests drive (cpp/daemon/core/tests/py/).
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/measure.h"

namespace palladion::daemon {

void register_builtin_jobs(JobRegistry& registry, bool test_jobs) {
  register_measure_job(registry);

  // Stops the daemon once its reply is sent. The queue is serial, so it runs after the
  // jobs ahead of it; the connections of jobs queued behind it are closed, and their
  // clients find the daemon gone and start it again.
  registry.add("shutdown", any_payload, [](const JobRequest&) {
    JobReply reply;
    reply.shutdown = true;
    return reply;
  });

  if (!test_jobs) return;

  // Answers with its own payload and resources.
  registry.add("test.echo", any_payload, [](const JobRequest& q) {
    JobReply reply;
    reply.payload.assign(q.payload.begin(), q.payload.end());
    reply.resources.assign(q.resources.begin(), q.resources.end());
    return reply;
  });

  // Creates "<path>.started", then runs until the file its payload names exists: a long
  // job a test ends when it chooses.
  registry.add("test.hold", any_payload, [](const JobRequest& q) {
    const std::filesystem::path release(std::string(q.payload.begin(), q.payload.end()));
    if (release.empty()) throw JobError("test.hold needs a path");
    std::ofstream(release.native() + ".started").put('\n');
    while (!std::filesystem::exists(release)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return JobReply{};
  });

  // Never returns: a hang only the client's deadline ends.
  registry.add("test.hang", any_payload, [](const JobRequest&) -> JobReply {
    for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
  });
}

}  // namespace palladion::daemon
