// The daemon's own jobs besides `measure`: `shutdown`, and the test-only jobs behind
// palladiond --test-jobs, which K3.c's tests drive (cpp/daemon/core/tests/py/).
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <thread>

#if defined(__APPLE__)
#include <xpc/xpc.h>
#endif

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/measure.h"
#include "palladion/daemon/core/vector.h"

namespace palladion::daemon {
namespace {

// test.pause_store's arming: the stage to stop at, how many matching stores to let pass
// first, and the file that announces the stop (it holds the entry's path).
std::atomic<int> g_pause_stage{-1};
std::atomic<long> g_pause_after{0};
std::string g_pause_marker;  // written before g_pause_stage is armed

void pause_hook(StoreStage stage, const std::filesystem::path& entry) {
  if (static_cast<int>(stage) != g_pause_stage.load()) return;
  if (g_pause_after.fetch_sub(1) != 0) return;
  g_pause_stage.store(-1);
  {
    const std::string tmp = g_pause_marker + ".tmp";
    std::ofstream(tmp) << entry.native() << '\n';
    std::filesystem::rename(tmp, g_pause_marker);
  }
  for (;;) std::this_thread::sleep_for(std::chrono::hours(1));  // until the test kills the daemon
}

}  // namespace

void register_builtin_jobs(JobRegistry& registry, bool test_jobs) {
  register_measure_job(registry);
  register_vector_jobs(registry);

  // Stops the daemon once its reply is sent. Lane::Alone, so it runs after the jobs ahead of
  // it in every lane, patient ones aside; the connections of the jobs still queued are closed, and their
  // clients find the daemon gone and start it again. Never replayed: a client that loses
  // the daemon while it runs has what it asked for.
  registry.add("shutdown", Replay::No, any_payload, [](const JobRequest&) {
    JobReply reply;
    reply.shutdown = true;
    return reply;
  }, Calls::No, Patient::No, Lane::Alone);

  if (!test_jobs) return;

  // Answers with its own payload and resources.
  const auto echo = [](const JobRequest& q) {
    JobReply reply;
    reply.payload.assign(q.payload.begin(), q.payload.end());
    reply.resources.assign(q.resources.begin(), q.resources.end());
    return reply;
  };
  registry.add("test.echo", Replay::Yes, any_payload, echo);
  registry.add("test.processor.echo", Replay::Yes, any_payload, echo, Calls::No, Patient::No, Lane::Processor);

  // Creates "<path>.started", then runs until the file its payload names exists: a long
  // job a test ends when it chooses. test.hold_once is the same job, not replayable.
  const auto hold = [](const JobRequest& q) {
    const std::filesystem::path release(std::string(q.payload.begin(), q.payload.end()));
    if (release.empty()) throw JobError("test.hold needs a path");
    std::ofstream(release.native() + ".started").put('\n');
    while (!std::filesystem::exists(release)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return JobReply{};
  };
  registry.add("test.hold", Replay::Yes, any_payload, hold);
  registry.add("test.note", Replay::Yes, any_payload, [hold](const JobRequest& q) {
    if (q.note) (*q.note)("waits: for its release");
    return hold(q);
  });
  registry.add("test.hold_once", Replay::No, any_payload, hold);
  registry.add("test.processor.hold", Replay::Yes, any_payload, hold, Calls::No, Patient::No, Lane::Processor);
  // Answers at once and holds the worker afterwards.
  registry.add("test.hold_after", Replay::No, any_payload, [hold](const JobRequest& q) {
    JobReply reply;
    reply.after = [hold, path = Bytes(q.payload.begin(), q.payload.end()), roots = q.roots] {
      hold(JobRequest{"test.hold_after", roots, path, {}, {}});
      throw JobError("test.hold_after was released");
    };
    return reply;
  });

  // A piece of a long work that gives way, as a master's chunk: adds a line to the file its payload names, then runs
  // until another job waits or "<path>.release" exists.
  registry.add("test.patient", Replay::Yes, any_payload, [](const JobRequest& q) {
    const std::filesystem::path log(std::string(q.payload.begin(), q.payload.end()));
    std::ofstream(log, std::ios::app).put('\n');
    while ((*q.waiting)() == Waiting::Nobody && !std::filesystem::exists(log.native() + ".release"))
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return JobReply{};
  }, Calls::No, Patient::Yes);

#if defined(__APPLE__)
  // Reaches Metal's shader compiler service over XPC, as building a renderer does. A
  // process forked without exec cannot: its lookup fails ("Connection invalid").
  registry.add("test.xpc", Replay::Yes, any_payload, [](const JobRequest&) {
    xpc_connection_t c = xpc_connection_create("com.apple.MTLCompilerService", nullptr);
    xpc_connection_set_event_handler(c, ^(xpc_object_t) {
    });
    xpc_connection_resume(c);
    xpc_object_t message = xpc_dictionary_create(nullptr, nullptr, 0);
    xpc_object_t reply = xpc_connection_send_message_with_reply_sync(c, message);
    const bool invalid = reply == XPC_ERROR_CONNECTION_INVALID;
    xpc_release(reply);
    xpc_release(message);
    xpc_connection_cancel(c);
    xpc_release(c);
    if (invalid) throw JobError("com.apple.MTLCompilerService: Connection invalid (the lookup failed)");
    JobReply out;
    const std::string_view reached = "reached";
    out.payload.assign(reached.begin(), reached.end());
    return out;
  });
#endif

  // A job whose payload verifier throws, as a parser that throws on bad input would.
  registry.add(
      "test.throwing_verifier", Replay::No,
      [](std::span<const std::uint8_t>) -> bool { throw std::runtime_error("test.throwing_verifier refuses everything"); },
      [](const JobRequest&) { return JobReply{}; });

  // Arms a stop inside the cache's publication: payload "<stage> <skip> <marker>", stage
  // 0 before the temporary is written, 1 after it is written and before the rename, 2
  // after the rename. The store that reaches that stage after `skip` others have writes
  // the marker (holding the entry's path) and never returns.
  set_store_hook(pause_hook);
  registry.add("test.pause_store", Replay::No, any_payload, [](const JobRequest& q) {
    std::istringstream in(std::string(q.payload.begin(), q.payload.end()));
    int stage = -1;
    long skip = -1;
    std::string marker;
    if (!(in >> stage >> skip >> marker) || stage < 0 || stage > 2 || skip < 0) {
      throw JobError("test.pause_store takes \"<stage 0-2> <skip> <marker path>\"");
    }
    g_pause_marker = marker;
    g_pause_after.store(skip);
    g_pause_stage.store(stage);
    return JobReply{};
  });

  // Never returns: a hang only the client's deadline ends. Replay::Yes, so a test can see
  // a replayed job die with its second daemon too.
  const auto hang = [](const JobRequest&) -> JobReply {
    for (;;) std::this_thread::sleep_for(std::chrono::hours(1));
  };
  registry.add("test.hang", Replay::Yes, any_payload, hang);
  registry.add("test.processor.hang", Replay::Yes, any_payload, hang, Calls::No, Patient::No, Lane::Processor);
  // Says so itself (JobRequest::hung), as a build does whose typesetting does not end.
  registry.add("test.processor.hung", Replay::Yes, any_payload, [hang](const JobRequest& q) -> JobReply {
    (*q.hung)("test.processor.hung does not end");
    return hang(q);
  }, Calls::No, Patient::No, Lane::Processor);
}

}  // namespace palladion::daemon
