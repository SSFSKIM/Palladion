// palladiond's `solve` job (C3 V3 B9): the timing solve alone of a wire container, the answer
// `pld-ir solve <wire>` prints. The wire (resource 0) is verified by the build's first stage
// (PackageBuild::from_wire), then eval::solve_timing runs on it; no other stage runs, so a wire
// the build refuses later (validation, a bake) still solves. Its payloads are SolveRequest and
// SolveReply in schema/jobs.fbs.
//
// This job sits in K9's path on leave, under conditions that bind: it touches no device, no
// renderer and no frame state, uses none of the render path's worker threads and takes no lock
// a frame takes. Three things hold that, each for what it shows and no more:
//   - The link proof: its library, pld_daemon_solve_job, links only the IR build, eval and the
//     daemon's core, and solve_job_test links it alone, so a reference that needs the renderer,
//     RHI or render-frame libraries, which that test does not link, fails that link.
//   - A tripwire: its #includes are the exact list solve_job_test names, so a new include means
//     editing that list where a reviewer sees it.
//   - The contract, held by reading this handler and by no test: it runs eval::solve_timing
//     after the first-stage verification and no other stage, starts no thread, and keeps off
//     other frame APIs (pld_eval's evaluator links, and the handler does not call it).
// It is linked into pld_daemon_jobs as objects, so palladiond's whole-archive link of that
// library carries its registration.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/eval/timing.h"
#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::jobs {
namespace {

namespace W = palladion::daemon::jobs::wire;
namespace ir = palladion::ir;
namespace ev = palladion::eval;

JobReply solve_job(const JobRequest& q) {
  const W::SolveRequest& r = *flatbuffers::GetRoot<W::SolveRequest>(q.payload.data());
  const std::string_view id = r.jobs_schema() ? r.jobs_schema()->string_view() : std::string_view();
  if (id != kJobsSchemaId)  // the refusal every job of this schema gives (jobs.cpp's request())
    throw JobError("the request was written for jobs schema " + std::string(id.empty() ? "(none)" : id) +
                   "; this daemon reads " + std::string(kJobsSchemaId) +
                   ": the client's source tree and the daemon come from different builds");
  if (q.resources.size() != 1) throw JobError("solve takes the wire container as its one resource");

  ir::Diagnostics d;
  std::optional<ev::SolvedTiming> solved;
  std::int64_t num = 0, den = 0;
  if (std::optional<ir::PackageBuild> build = ir::PackageBuild::from_wire(q.resources[0], d)) {
    const schema::ScenePackage& pkg = build->view();
    if (const schema::Rational* rate = pkg.frame_rate()) {
      num = rate->num();
      den = rate->den();
    }
    solved = ev::solve_timing(pkg, d);
  }

  flatbuffers::FlatBufferBuilder fbb;
  std::vector<std::string> diagnostics;
  for (const ir::Diagnostic& x : d.items()) diagnostics.push_back(x.to_json());
  // ok as `pld-ir solve` exits 0: a solve, and no error beside it.
  const auto outcome = W::CreateOutcome(fbb, solved && !d.has_errors(), fbb.CreateVectorOfStrings(diagnostics));
  flatbuffers::Offset<flatbuffers::Vector<const W::SolvedFrames*>> intervals;
  if (solved) {
    std::vector<W::SolvedFrames> v;
    v.reserve(solved->intervals.size());
    for (const schema::SolvedInterval& i : solved->intervals) v.emplace_back(i.start(), i.end());
    intervals = fbb.CreateVectorOfStructs(v);
  }
  W::SolveReplyBuilder b(fbb);
  b.add_outcome(outcome);
  if (solved) {
    b.add_intervals(intervals);
    b.add_frames(solved->duration);
    b.add_rate_num(num);
    b.add_rate_den(den);
  }
  fbb.Finish(b.Finish());
  JobReply reply;
  reply.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  return reply;
}

void register_solve_job(JobRegistry& registry) {
  // Yes: it writes nothing, so running it again leaves what running it once leaves.
  registry.add_flatbuffer<W::SolveRequest>("solve", Replay::Yes, solve_job, Lane::Processor);
}

}  // namespace

PALLADION_DAEMON_JOBS(register_solve_job);

}  // namespace palladion::daemon::jobs
