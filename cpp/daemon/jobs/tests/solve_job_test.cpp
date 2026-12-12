// palladiond's `solve` job (src/solve.cpp) in process, registered the way palladiond registers it
// (run_registrars): on the wires `pld-ir solve`'s test uses (cpp/ir/tests/solve_cli_test.cpp), its
// intervals and frame count are what eval::solve_timing gives on the verified wire and what the
// full build writes into `baked.solved`; it answers on a wire validation refuses; it replies
// ok=false with the solve's TIMING_CONFLICT and the first stage's PACKAGE_INVALID; it refuses a
// request of another jobs schema as every job does.
//
// The link proof: this binary links pld_daemon_solve_job, the daemon's core and the IR's build
// stages, and not the renderer, RHI or render-frame libraries, so a reference from solve.cpp that
// needs them fails this link (pld_eval's frame evaluation does link: keeping off it is the
// handler's contract, held by reading). The last test is a tripwire on solve.cpp's #includes, not a proof.
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/eval/timing.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace {

namespace d = palladion::daemon;
namespace W = palladion::daemon::jobs::wire;
namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace S = palladion::schema;
using palladion::eval::kFlicksPerSecond;

struct Reply {
  d::Bytes bytes;
  const W::SolveReply* operator->() const { return flatbuffers::GetRoot<W::SolveReply>(bytes.data()); }
};

const d::JobRegistry& registry() {
  static const d::JobRegistry r = [] {
    d::JobRegistry r;
    d::run_registrars(r);
    return r;
  }();
  return r;
}

d::Bytes request(const char* schema = palladion::daemon::jobs::kJobsSchemaId) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateSolveRequestDirect(b, schema));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

/// Runs the registered `solve` job on `resources`, verifying the request and the reply.
Reply solve(std::vector<d::Bytes> resources, const d::Bytes& payload = request()) {
  const d::JobRegistry::Job* job = registry().find("solve");
  if (job == nullptr) throw std::runtime_error("no solve job is registered");
  EXPECT_TRUE(job->verify(payload));
  const d::Roots roots;
  const std::string build_id(64, '0');
  const d::JobRequest q{"solve", roots, payload, resources, build_id};
  Reply r{job->run(q).payload};
  flatbuffers::Verifier v(r.bytes.data(), r.bytes.size());
  EXPECT_TRUE(v.VerifyBuffer<W::SolveReply>(nullptr)) << "the reply is not a SolveReply";
  return r;
}

std::string diagnostics(const W::Outcome* o) {
  std::string s;
  for (std::uint32_t i = 0; o && o->diagnostics() && i < o->diagnostics()->size(); ++i)
    s += o->diagnostics()->Get(i)->str() + "\n";
  return s;
}

using Frames = std::vector<std::pair<std::int64_t, std::int64_t>>;

Frames frames_of(const Reply& r) {
  Frames out;
  for (std::uint32_t i = 0; r->intervals() && i < r->intervals()->size(); ++i)
    out.emplace_back(r->intervals()->Get(i)->start(), r->intervals()->Get(i)->end());
  return out;
}

/// What the full build wrote: `baked.solved`, and the root's end.
std::pair<Frames, std::int64_t> baked(const et::Built& built) {
  const S::ScenePackage& pkg = *built.container->package();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  Frames out;
  for (std::uint32_t i = 0; solved && i < solved->size(); ++i)
    out.emplace_back(solved->Get(i)->start(), solved->Get(i)->end());
  const std::int64_t end = solved && solved->size() ? solved->Get(pkg.composition()->timing()->root())->end() : 0;
  return {out, end};
}

/// What eval::solve_timing gives on the wire the build's first stage verified.
std::pair<Frames, std::int64_t> direct(const std::vector<std::uint8_t>& wire) {
  ir::Diagnostics diag;
  auto build = ir::PackageBuild::from_wire(wire, diag);
  EXPECT_TRUE(build) << et::messages(diag);
  if (!build) return {};
  const auto solved = ev::solve_timing(build->view(), diag);
  EXPECT_TRUE(solved) << et::messages(diag);
  if (!solved) return {};
  Frames out;
  for (const S::SolvedInterval& i : solved->intervals) out.emplace_back(i.start(), i.end());
  return {out, solved->duration};
}

/// solve_cli_test.cpp's timeline: elastic leaves off the frame grid, a parallel group whose
/// branches differ, and (with a cue) a leaf pinned to a cue between frames.
void timeline(et::Package& p, bool with_cue) {
  const auto a = p.elastic(kFlicksPerSecond * 7 / 10, "a");
  const auto b = p.frames(5, "b");
  const auto c = p.elastic(kFlicksPerSecond * 13 / 10, "c", 2.0);
  const auto g = p.par({b, c}, "g");
  const auto dd = p.elastic(kFlicksPerSecond / 3, "d");
  p.t().root = p.seq({a, g, dd}, "scene");
  if (with_cue) {
    p.cue("beat", kFlicksPerSecond * 2537 / 1000);
    p.constrain(et::cue_at(0), et::start(dd), 0, 0, "on the beat");
  }
  const auto n = p.group();
  p.tween(n, S::PropertyId::Opacity, a, et::constant({0.0}), et::constant({1.0}));
}

TEST(SolveJob, RegistersReplayable) {
  const auto names = registry().replayable_names();
  EXPECT_NE(std::find(names.begin(), names.end(), "solve"), names.end());
  const d::JobRegistry::Job* job = registry().find("solve");
  ASSERT_NE(job, nullptr);
  const std::vector<std::uint8_t> junk = {1, 2, 3};
  EXPECT_FALSE(job->verify(junk));
}

class SolveJobParity : public ::testing::TestWithParam<std::int64_t> {};

TEST_P(SolveJobParity, IntervalsAreTheSolvesAndTheBuilds) {
  std::vector<Frames> seen;
  for (const bool with_cue : {false, true}) {
    et::Package p(GetParam());
    timeline(p, with_cue);
    const auto built = et::build(p);
    ASSERT_TRUE(built);
    const std::vector<std::uint8_t> wire = p.wire();
    const Reply r = solve({wire});
    ASSERT_TRUE(r->outcome());
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    const auto [want, frames] = baked(*built);
    EXPECT_EQ(frames_of(r), want) << "cue " << with_cue;
    EXPECT_EQ(r->frames(), frames);
    const auto [solved, duration] = direct(wire);
    EXPECT_EQ(frames_of(r), solved);
    EXPECT_EQ(r->frames(), duration);
    EXPECT_GT(r->frames(), 0) << "an empty timeline proves nothing";
    const auto* rate = built->container->package()->frame_rate();
    ASSERT_NE(rate, nullptr);
    EXPECT_EQ(r->rate_num(), rate->num());
    EXPECT_EQ(r->rate_den(), rate->den());
    EXPECT_EQ(r->rate_num(), GetParam());
    seen.push_back(frames_of(r));
  }
  EXPECT_NE(seen[0], seen[1]) << "the cue moves no interval";
}

INSTANTIATE_TEST_SUITE_P(FrameRates, SolveJobParity, ::testing::Values(24, 60));

TEST(SolveJob, AWireValidationRefusesStillSolves) {
  // solve_cli_test.cpp's spring whose target reads another node: validation refuses it, the solve
  // does not run validation, and the frames are the full build's on the timing without it.
  const auto scene = [](et::Package& p, bool refused) {
    timeline(p, true);
    if (!refused) return;
    const auto source = p.group(), target = p.group();
    auto read = std::make_unique<S::ReadT>();
    read->node = source;
    read->channel = S::ReadChannel::Property;
    read->property = S::PropertyId::Opacity;
    p.pkg->composition->reads.push_back(std::move(read));
    const auto e = p.b.read(std::uint32_t(p.pkg->composition->reads.size() - 1));
    p.spring(target, S::PropertyId::Opacity, 0, et::expr({e.id}), 100, 10);
  };
  et::Package accepted(30), refused(30);
  scene(accepted, false);
  scene(refused, true);
  const auto built = et::build(accepted);
  ASSERT_TRUE(built);
  const std::vector<std::uint8_t> wire = refused.wire();
  ir::Diagnostics diag;
  EXPECT_FALSE(ir::build_package(wire, diag));
  EXPECT_TRUE(diag.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << et::messages(diag);

  const Reply r = solve({wire});
  EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
  const auto [want, frames] = baked(*built);
  EXPECT_EQ(frames_of(r), want);
  EXPECT_EQ(r->frames(), frames);
}

TEST(SolveJob, ATimingConflictRepliesNotOk) {
  et::Package p(60);
  const auto a = p.fixed(kFlicksPerSecond, "intro"), b = p.fixed(kFlicksPerSecond, "proof");
  p.t().root = p.seq({a, b}, "chapter");
  p.constrain(et::start(a), et::end(b), et::kUnboundedLo, 3 * kFlicksPerSecond / 2, "tight", 42);
  const Reply r = solve({p.wire()});
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_NE(diagnostics(r->outcome()).find("\"TIMING_CONFLICT\""), std::string::npos) << diagnostics(r->outcome());
  EXPECT_EQ(r->intervals(), nullptr);
  EXPECT_EQ(r->frames(), 0);
}

TEST(SolveJob, AWireTheBuildsFirstStageRefusesRepliesNotOk) {
  et::Package p(60);
  timeline(p, false);
  const auto built = et::build(p);
  ASSERT_TRUE(built);
  const Reply r = solve({built->file});
  EXPECT_FALSE(r->outcome()->ok());
  EXPECT_NE(diagnostics(r->outcome()).find("\"PACKAGE_INVALID\""), std::string::npos) << diagnostics(r->outcome());
  EXPECT_EQ(r->intervals(), nullptr);
}

template <class F>
void expect_refused(F&& f, const std::string& what) {
  try {
    f();
    ADD_FAILURE() << "not refused: expected a JobError holding \"" << what << "\"";
  } catch (const d::JobError& e) {
    EXPECT_NE(std::string(e.what()).find(what), std::string::npos) << e.what();
  }
}

TEST(SolveJob, AnotherJobsSchemaOrNoWireIsRefused) {
  et::Package p(24);
  timeline(p, false);
  const std::vector<std::uint8_t> wire = p.wire();
  expect_refused([&] { solve({wire}, request(std::string(64, 'a').c_str())); },
                 "the client's source tree and the daemon come from different builds");
  expect_refused([&] { solve({wire}, request("")); }, "jobs schema (none)");
  expect_refused([&] { solve({}); }, "solve takes the wire container as its one resource");
  expect_refused([&] { solve({wire, wire}); }, "solve takes the wire container as its one resource");
}

// A tripwire, not a proof: solve.cpp's #includes are exactly this list, read with comments
// stripped, so a new include means editing the list here, where a reviewer sees it. What keeps
// the job off the renderer, RHI and render-frame libraries is the link proof (this test target
// links pld_daemon_solve_job alone); what keeps it to the timing solve alone, and off pld_eval's
// frame evaluation, is its contract, held by reading the handler.
TEST(SolveJob, IncludesExactlyTheTripwireList) {
  std::ifstream in(PALLADION_SOLVE_JOB_SOURCE);
  ASSERT_TRUE(in) << PALLADION_SOLVE_JOB_SOURCE;
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  text = std::regex_replace(text, std::regex(R"(/\*[\s\S]*?\*/)"), " ");  // block comments
  text = std::regex_replace(text, std::regex(R"(//[^\n]*)"), "");             // line comments
  const std::set<std::string> expected = {
      "<cstdint>", "<optional>", "<string>", "<string_view>", "<vector>",
      "\"palladion/daemon/core/jobs.h\"", "\"palladion/daemon/jobs/schema_id.h\"",
      "\"palladion/daemon/jobs/wire/jobs_generated.h\"", "\"palladion/eval/timing.h\"",
      "\"palladion/ir/build.h\"", "\"palladion/ir/diagnostics.h\""};
  std::set<std::string> found;
  const std::regex include(R"(^[ \t]*#[ \t]*(include|import)[ \t]*(\S+))");
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    std::smatch m;
    if (std::regex_search(line, m, include)) found.insert(m[2].str());
  }
  EXPECT_EQ(found, expected) << "solve.cpp's #includes changed: edit this list where a reviewer sees it";
}

}  // namespace
