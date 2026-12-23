// The session build's jobs layer (src/session_build.h; C3's bake session, Y8 as amended), in
// process against a fake Session that plays the builder's turns: the canonical read record;
// tests 8 (Session.RebuildIsNamed) and 9 (Session.TagEcho) on the real codec, tag checks and
// answer mapping; the job's registration, its commit point, and test 10's two session builds
// finishing to one destination (Publish.OverlapOneDestination). The wire and the client's side
// of the same tests run against the daemon in cpp/daemon/core/tests/session.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/ir/build.h"
#include "scene_build.h"
#include "session_build.h"

namespace {

namespace d = palladion::daemon;
namespace j = palladion::daemon::jobs;
namespace W = palladion::daemon::jobs::wire;
namespace S = palladion::schema;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace fs = std::filesystem;
using d::Bytes;

// ------------------------------------------------------------------ fixtures

/// A record packed by hand, little-endian, field by field: the canonical layout.
Bytes record(std::uint32_t node, std::uint8_t channel, std::uint16_t property, std::uint32_t component,
             std::uint32_t frame) {
  Bytes b;
  auto le = [&](std::uint64_t v, int n) {
    for (int i = 0; i < n; ++i) b.push_back(std::uint8_t(v >> (8 * i)));
  };
  le(node, 4);
  le(channel, 1);
  le(property, 2);
  le(component, 4);
  le(frame, 4);
  return b;
}

/// The same fields packed big-endian: the byte order a careless encoder would use.
Bytes swapped(std::uint32_t node, std::uint8_t channel, std::uint16_t property, std::uint32_t component,
              std::uint32_t frame) {
  Bytes b;
  auto be = [&](std::uint64_t v, int n) {
    for (int i = n - 1; i >= 0; --i) b.push_back(std::uint8_t(v >> (8 * i)));
  };
  be(node, 4);
  be(channel, 1);
  be(property, 2);
  be(component, 4);
  be(frame, 4);
  return b;
}

constexpr std::uint8_t kProperty = 0, kWorld = 1, kAnchorBox = 2;
constexpr std::uint16_t kTranslation = 0, kRotation = 1;
constexpr std::uint32_t kWorldFrame = 0xFFFFFFFFu;

/// A scene of four nodes: 0 the scene, 1 a group in it, 2 a square in the group, 3 a square
/// beside the group; the squares slide for `frames` frames.
std::vector<std::uint8_t> scene_wire(std::int64_t frames = 30) {
  et::Package p;
  const std::uint32_t g = p.group(0);
  const std::uint32_t a = p.path(g, et::unit_square());
  const std::uint32_t b = p.path(0, et::unit_square());
  for (const std::uint32_t sq : {a, b}) {
    p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0}));
    p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  }
  const std::uint32_t slide = p.frames(frames, "slide");
  p.t().root = slide;
  p.tween(a, S::PropertyId::Translation, slide, et::constant({-3, 0, 0}), et::constant({3, 0, 0}));
  return p.wire();
}

/// The composition a wire's package holds, kept alive with it.
struct Wire {
  std::vector<std::uint8_t> bytes = scene_wire();
  std::optional<ir::PackageBuild> build;
  Wire() {
    ir::Diagnostics diag;
    build = ir::PackageBuild::from_wire(bytes, diag);
    if (!build) throw std::runtime_error("the test wire does not verify: " + et::messages(diag));
  }
  const S::Composition& comp() { return *build->view().composition(); }
};

std::string refusal(const Bytes& r, const S::Composition& comp) {
  auto out = j::decode_read(r, comp);
  return std::holds_alternative<std::string>(out) ? std::get<std::string>(out) : std::string();
}

/// A builder's answer, as the runner will write it.
Bytes step_answer(W::StepAnswerKind kind, std::string_view bytes) {
  flatbuffers::FlatBufferBuilder b;
  const auto v = b.CreateVector(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  b.Finish(W::CreateStepAnswer(b, kind, v));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

/// One turn of the builder's: a query, or the answer.
struct Turn {
  Bytes read;
  std::string state;
  Bytes answer;  // the answer when `read` is empty
};
Turn ask(Bytes read, std::string state) { return {std::move(read), std::move(state), {}}; }
Turn answer(Bytes bytes) { return {{}, {}, std::move(bytes)}; }

/// The builder's side, played: each call takes its script's turns in order.
class FakeSession final : public d::Session {
 public:
  std::vector<std::vector<Turn>> script;
  std::vector<Bytes> payloads, values;
  std::vector<std::uint32_t> served;
  std::chrono::milliseconds timeout{0};
  bool open = true;
  std::function<void()> at_commit;  // runs in check_open, before it judges

  Bytes call(std::span<const std::uint8_t> payload, const Serve& serve) override {
    payloads.emplace_back(payload.begin(), payload.end());
    served.push_back(0);
    if (payloads.size() > script.size()) throw d::SessionEnded("the builder has no turn for this call");
    std::uint32_t index = 0;
    for (const Turn& t : script[payloads.size() - 1]) {
      if (t.read.empty() && t.state.empty()) return t.answer;
      values.push_back(serve(d::SessionQuery{index++, t.read, t.state, {}}));
      ++served.back();
    }
    throw d::SessionEnded("the builder's script ends without an answer");
  }
  void set_call_timeout(std::chrono::milliseconds t) override { timeout = t; }
  void set_stall_bound(std::chrono::milliseconds) override {}
  std::vector<std::uint32_t> queries_per_call() const override { return served; }
  void check_open() const override {
    if (at_commit) at_commit();
    if (!open) throw d::SessionEnded("the session ended before the commit");
  }
};

/// The stage's side, played: states "before" and "after"; a World read is not servable "after"
/// (it would need frame state); a value names what it reads.
class FakeStage final : public j::StepStage {
 public:
  bool knows(std::string_view s) const override { return s == "before" || s == "after"; }
  std::optional<std::string> unservable(const j::StepRead& r, std::string_view s) const override {
    if (s == "after" && r.channel == S::ReadChannel::World) return "a World read after the step needs frame state";
    return std::nullopt;
  }
  Bytes value(const j::StepRead& r, std::string_view s) override {
    const std::string v = "value " + std::to_string(r.node) + " " + std::string(s);
    return {v.begin(), v.end()};
  }
};

std::string text(const Bytes& b) { return {b.begin(), b.end()}; }

// ------------------------------------------------------------------ the canonical read record

TEST(ReadRecord, CanonicalRecordsRoundTrip) {
  Wire w;
  const std::vector<j::StepRead> reads = {
      {2, S::ReadChannel::Property, S::PropertyId::Translation, 2, kWorldFrame},
      {2, S::ReadChannel::Property, S::PropertyId::Rotation, 3, kWorldFrame},
      {2, S::ReadChannel::World, S::PropertyId::Translation, 15, kWorldFrame},
      {2, S::ReadChannel::World, S::PropertyId::Translation, 0, 1},  // in its group's frame
      {2, S::ReadChannel::PointsBox, S::PropertyId::Translation, 5, 2},  // in its own
      {3, S::ReadChannel::AnchorBox, S::PropertyId::Translation, 0, 0},  // in the scene's
  };
  for (const j::StepRead& r : reads) {
    const auto bytes = j::encode_read(r);
    ASSERT_EQ(bytes.size(), 15u);
    auto back = j::decode_read(bytes, w.comp());
    ASSERT_TRUE(std::holds_alternative<j::StepRead>(back)) << std::get<std::string>(back);
    EXPECT_EQ(std::get<j::StepRead>(back), r);
  }
  // The layout is the record's, field by field.
  const auto bytes = j::encode_read(reads[3]);
  EXPECT_EQ(Bytes(bytes.begin(), bytes.end()), record(2, kWorld, kTranslation, 0, 1));
}

TEST(ReadRecord, WrongLengthIsRefused) {
  Wire w;
  Bytes r = record(2, kProperty, kTranslation, 0, kWorldFrame);
  Bytes shorter(r.begin(), r.end() - 1), longer = r;
  longer.push_back(0);
  EXPECT_NE(refusal(shorter, w.comp()).find("14 bytes, where the canonical record has 15"), std::string::npos);
  EXPECT_NE(refusal(longer, w.comp()).find("16 bytes, where the canonical record has 15"), std::string::npos);
  EXPECT_NE(refusal({}, w.comp()).find("0 bytes"), std::string::npos);
}

TEST(ReadRecord, AValueOutsideAnEnumIsRefused) {
  Wire w;
  EXPECT_EQ(refusal(record(2, 9, kTranslation, 0, kWorldFrame), w.comp()), "channel 9 is not one");
  EXPECT_EQ(refusal(record(2, kProperty, 999, 0, kWorldFrame), w.comp()), "property 999 is not one");
}

TEST(ReadRecord, ANormalisationFieldSetOtherwiseIsRefused) {
  Wire w;
  // A property other than Translation on a channel other than Property.
  EXPECT_EQ(refusal(record(2, kWorld, kRotation, 0, kWorldFrame), w.comp()),
            "only a Property read names a property (Translation otherwise)");
  EXPECT_EQ(refusal(record(2, kAnchorBox, kRotation, 0, 1), w.comp()),
            "only a Property read names a property (Translation otherwise)");
  // A frame on a Property read.
  EXPECT_NE(refusal(record(2, kProperty, kTranslation, 0, 1), w.comp()).find("names a frame"), std::string::npos);
  // A component outside the channel's.
  EXPECT_EQ(refusal(record(2, kProperty, kTranslation, 3, kWorldFrame), w.comp()), "component 3 of 3");
  EXPECT_EQ(refusal(record(2, kWorld, kTranslation, 16, kWorldFrame), w.comp()), "component 16 of 16");
}

TEST(ReadRecord, ANodeOrFrameThatNamesNothingIsRefused) {
  Wire w;
  EXPECT_EQ(refusal(record(4, kProperty, kTranslation, 0, kWorldFrame), w.comp()), "node 4 does not exist");
  EXPECT_EQ(refusal(record(2, kWorld, kTranslation, 0, 77), w.comp()), "its frame, node 77, does not exist");
  // A frame that exists but is neither the node nor an ancestor of it (node 3 beside the group).
  EXPECT_NE(refusal(record(2, kWorld, kTranslation, 0, 3), w.comp()).find("or an ancestor of it"), std::string::npos);
}

// A record written in the other byte order. This case is the swapped record of a valid read
// whose swapped fields fall outside the valid range, so it is refused; it shows no more than
// that (a swapped record that happened to land in range would name another read).
TEST(ReadRecord, ASwappedRecordOutsideTheRangeIsRefused) {
  Wire w;
  ASSERT_TRUE(refusal(record(2, kProperty, kTranslation, 1, kWorldFrame), w.comp()).empty());
  EXPECT_EQ(refusal(swapped(2, kProperty, kTranslation, 1, kWorldFrame), w.comp()),
            "component 16777216 of 3");
  EXPECT_EQ(refusal(swapped(2, kWorld, kTranslation, 0, kWorldFrame), w.comp()), "node 33554432 does not exist");
}

// ------------------------------------------------------------------ 9. Session.TagEcho, the jobs layer

TEST(SessionTagEcho, AnUnknownTagAnUnservableReadAndANonCanonicalReadAreRefusedByName) {
  Wire w;
  FakeStage stage;
  const Bytes r2 = record(2, kProperty, kTranslation, 0, kWorldFrame);
  auto run = [&](Turn t) {
    FakeSession s;
    s.script = {{std::move(t), answer(step_answer(W::StepAnswerKind::Writes, "w"))}};
    j::Callout c(s, w.comp(), stage);
    try {
      c.call(Bytes{1});
    } catch (const d::JobError& e) {
      return std::string(e.what());
    }
    return std::string("served");
  };
  EXPECT_EQ(run(ask(r2, "during")),
            "STEP_STATE_UNKNOWN: query 0 of call 1 names state \"during\", which is not a tag of the stage's set");
  EXPECT_EQ(run(ask(record(2, kWorld, kTranslation, 0, kWorldFrame), "after")),
            "STEP_QUERY_UNSERVABLE: query 0 of call 1 (state \"after\"): a World read after the step needs frame "
            "state");
  EXPECT_EQ(run(ask(record(9, kProperty, kTranslation, 0, kWorldFrame), "before")),
            "STEP_READ_INVALID: query 0 of call 1 names no read: node 9 does not exist");
  EXPECT_EQ(run(ask(r2, "before")), "served");
}

TEST(SessionTagEcho, ValuesAreTheStagesAndQueriesAreCountedPerCall) {
  Wire w;
  FakeStage stage;
  FakeSession s;
  const Bytes a = record(2, kProperty, kTranslation, 0, kWorldFrame), b = record(3, kWorld, kTranslation, 0, 0);
  s.script = {{ask(a, "before"), ask(a, "after"), ask(b, "before"), answer(step_answer(W::StepAnswerKind::Writes, "1"))},
              {answer(step_answer(W::StepAnswerKind::Writes, "2"))}};
  j::Callout c(s, w.comp(), stage);
  EXPECT_EQ(text(c.call(Bytes{'p', '1'})), "1");
  EXPECT_EQ(text(c.call(Bytes{'p', '2'})), "2");
  EXPECT_EQ(c.calls(), 2u);
  ASSERT_EQ(s.values.size(), 3u);
  EXPECT_EQ(text(s.values[0]), "value 2 before");
  EXPECT_EQ(text(s.values[1]), "value 2 after");
  EXPECT_EQ(text(s.values[2]), "value 3 before");
  EXPECT_EQ(s.queries_per_call(), (std::vector<std::uint32_t>{3, 0}));
}

// ------------------------------------------------------------------ 8. Session.RebuildIsNamed, the jobs layer

TEST(SessionRebuildIsNamed, TheAnswersKindsMapAsRuled) {
  auto of = [](const Bytes& a) {
    try {
      return "writes " + text(j::answer_of(a, 4));
    } catch (const j::RebuildAsked& r) {
      return "rebuild " + text(r.moves);
    } catch (const d::JobError& e) {
      return std::string(e.what());
    }
  };
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Writes, "abc")), "writes abc");
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Writes, "")), "writes ");
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Rebuild, "moves")), "rebuild moves");
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Refusal, "the step diverged")),
            "STEP_REFUSED: the builder refused call 4: the step diverged");
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Refusal, "")),
            "STEP_REPLY_INVALID: the answer to call 4 is a refusal with no name");
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::None, "x")),
            "STEP_REPLY_INVALID: the answer to call 4 is of kind 0, not writes, rebuild or a refusal");
  EXPECT_EQ(of(step_answer(static_cast<W::StepAnswerKind>(9), "x")),
            "STEP_REPLY_INVALID: the answer to call 4 is of kind 9, not writes, rebuild or a refusal");
  EXPECT_EQ(of(Bytes{'W', 'x'}), "STEP_REPLY_INVALID: the answer to call 4 is not a StepAnswer");
  EXPECT_EQ(of(Bytes{}), "STEP_REPLY_INVALID: the answer to call 4 is not a StepAnswer");
  // A refusal's name is text: not UTF-8, cut short, overlong, a surrogate, or holding a NUL
  // is not a name.
  const std::string not_text = "STEP_REPLY_INVALID: the answer to call 4 is a refusal whose name is not UTF-8 text "
                               "without NUL";
  for (const std::string_view name : {std::string_view("bad \xff name"), std::string_view("cut \xe2\x82"),
                                      std::string_view("\xc0\x80"), std::string_view("\xed\xa0\x80"),
                                      std::string_view("a\0b", 3)}) {
    EXPECT_EQ(of(step_answer(W::StepAnswerKind::Refusal, name)), not_text) << name.size();
  }
  EXPECT_EQ(of(step_answer(W::StepAnswerKind::Refusal, "diverged at \xc3\xa9tape 3")),
            "STEP_REFUSED: the builder refused call 4: diverged at \xc3\xa9tape 3");
}

// ------------------------------------------------------------------ the job

const d::JobRegistry& registry() {
  static const d::JobRegistry r = [] {
    d::JobRegistry r;
    d::run_registrars(r);
    return r;
  }();
  return r;
}

Bytes request(const fs::path& package, std::uint32_t timeout_ms = 0) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateSessionBuildRequestDirect(b, j::kJobsSchemaId, package.c_str(), 1, timeout_ms));
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

fs::path fresh_dir(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / ("pld-session-build-" + name + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

struct JobRun {
  d::Roots roots;
  std::vector<Bytes> resources;
  Bytes payload;
  std::string build_id = std::string(64, '0');
  std::uint64_t arrival = 0;
  d::JobRequest q(FakeSession& s) {
    d::JobRequest q{"session.build", roots, payload, resources, build_id, &s};
    q.arrival = arrival;
    return q;
  }
};

const W::SessionBuildReply& reply_of(const d::JobReply& r) {
  flatbuffers::Verifier v(r.payload.data(), r.payload.size());
  EXPECT_TRUE(v.VerifyBuffer<W::SessionBuildReply>(nullptr)) << "the reply is not a SessionBuildReply";
  return *flatbuffers::GetRoot<W::SessionBuildReply>(r.payload.data());
}

TEST(SessionBuildJob, IsRegisteredUnderItsOwnNameAsACallingJobThatIsNotReplayed) {
  const d::JobRegistry::Job* job = registry().find("session.build");
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(job->calls, d::Calls::Yes);
  EXPECT_EQ(job->replay, d::Replay::No);
}

TEST(SessionBuildJob, BuildsAndPublishesAtItsCommitPoint) {
  const fs::path dir = fresh_dir("builds");
  JobRun run{{}, {scene_wire()}, request(dir / "out" / "scene.pldn", 1500)};
  FakeSession s;
  bool checked = false;
  s.at_commit = [&] {
    checked = true;
    EXPECT_FALSE(fs::exists(dir / "out" / "scene.pldn")) << "published before the commit point";
  };
  const d::JobReply r = registry().find("session.build")->run(run.q(s));
  const W::SessionBuildReply& reply = reply_of(r);
  EXPECT_TRUE(checked);
  EXPECT_EQ(s.timeout, std::chrono::milliseconds(1500));
  ASSERT_NE(reply.build(), nullptr);
  EXPECT_TRUE(reply.build()->outcome()->ok());
  EXPECT_FALSE(reply.rebuild_asked());
  EXPECT_EQ(reply.build()->frames(), 30);
  EXPECT_EQ(reply.build()->typeset_calls(), 0u);  // no text: this job made none
  EXPECT_TRUE(fs::exists(dir / "out" / "scene.pldn"));
  EXPECT_TRUE(reply.queries_per_call() == nullptr || reply.queries_per_call()->size() == 0);
  fs::remove_all(dir);

  // The per-call timeout defaults to Y8's 30 s.
  FakeSession t;
  JobRun again{{}, {scene_wire()}, request(dir / "again.pldn")};
  registry().find("session.build")->run(again.q(t));
  EXPECT_EQ(t.timeout, std::chrono::milliseconds(30000));
  fs::remove_all(dir);
}

TEST(SessionBuildJob, ASessionEndedBeforeTheCommitPublishesNothing) {
  const fs::path dir = fresh_dir("ended");
  JobRun run{{}, {scene_wire()}, request(dir / "scene.pldn")};
  FakeSession s;
  s.open = false;
  // The session ends after the package is prepared: checked at the commit, the staged bytes
  // are already written whole beside the destination.
  std::size_t staged = 0;
  s.at_commit = [&] {
    for (const auto& e : fs::directory_iterator(dir)) staged += fs::file_size(e.path()) > 0;
  };
  EXPECT_THROW(registry().find("session.build")->run(run.q(s)), d::SessionEnded);
  EXPECT_EQ(staged, 1u) << "the commit was checked before the package was prepared";
  EXPECT_TRUE(fs::is_empty(dir)) << "a session over before the commit left a file";
  fs::remove_all(dir);
}

// A turn refused while the job ends otherwise (the builder answered rebuild, or the build
// failed) ends the job as that refusal: the session is checked before any outcome.
TEST(SessionBuildJob, ASessionEndedMeanwhileWinsOverEveryOutcome) {
  const fs::path dir = fresh_dir("meanwhile");
  FakeStage stage;
  {
    JobRun run{{}, {scene_wire()}, request(dir / "scene.pldn")};
    FakeSession s;
    s.script = {{answer(step_answer(W::StepAnswerKind::Rebuild, "moves"))}};
    s.open = false;  // a turn after the answer was refused
    EXPECT_THROW(j::detail::session_build(run.q(s),
                                          [&](d::Session& session, const S::ScenePackage& wire) {
                                            j::Callout c(session, *wire.composition(), stage);
                                            c.call(Bytes{'s'});
                                          }),
                 d::SessionEnded);
  }
  {
    JobRun run{{}, {Bytes{1, 2, 3}}, request(dir / "scene.pldn")};  // a wire the build refuses
    FakeSession s;
    s.open = false;
    EXPECT_THROW(registry().find("session.build")->run(run.q(s)), d::SessionEnded);
    FakeSession open;
    const d::JobReply r = registry().find("session.build")->run(run.q(open));
    EXPECT_FALSE(reply_of(r).build()->outcome()->ok());
  }
  EXPECT_TRUE(fs::is_empty(dir));
  fs::remove_all(dir);
}

// The hook stands where the step stage will call (V1, at integration): before the stages here.
TEST(SessionRebuildIsNamed, ARebuildEndsTheJobWithTheNamedOutcomeAndCommitsNothing) {
  const fs::path dir = fresh_dir("rebuild");
  JobRun run{{}, {scene_wire()}, request(dir / "scene.pldn")};
  FakeSession s;
  FakeStage stage;
  s.script = {{answer(step_answer(W::StepAnswerKind::Writes, "w1"))},
              {ask(record(2, kProperty, kTranslation, 0, kWorldFrame), "before"),
               answer(step_answer(W::StepAnswerKind::Rebuild, "moves"))}};
  std::vector<std::string> writes;
  const d::JobReply r = j::detail::session_build(run.q(s), [&](d::Session& session, const S::ScenePackage& wire) {
    j::Callout c(session, *wire.composition(), stage);
    for (int i = 0; i < 3; ++i) writes.push_back(text(c.call(Bytes{'s'})));
  });
  const W::SessionBuildReply& reply = reply_of(r);
  EXPECT_TRUE(reply.rebuild_asked());
  EXPECT_EQ(reply.build(), nullptr);
  ASSERT_NE(reply.rebuild_moves(), nullptr);
  EXPECT_EQ(std::string(reply.rebuild_moves()->begin(), reply.rebuild_moves()->end()), "moves");
  ASSERT_NE(reply.queries_per_call(), nullptr);
  EXPECT_EQ(std::vector<std::uint32_t>(reply.queries_per_call()->begin(), reply.queries_per_call()->end()),
            (std::vector<std::uint32_t>{0, 1}));
  EXPECT_EQ(writes, std::vector<std::string>{"w1"});  // the first call's writes went back to the stage
  EXPECT_TRUE(fs::is_empty(dir)) << "a rebuild committed something";
  fs::remove_all(dir);
}

TEST(SessionRebuildIsNamed, ARefusalOrADeadBuilderIsAFailureNotTheOutcome) {
  const fs::path dir = fresh_dir("refused");
  FakeStage stage;
  auto hook = [&](d::Session& session, const S::ScenePackage& wire) {
    j::Callout c(session, *wire.composition(), stage);
    c.call(Bytes{'s'});
  };
  {
    JobRun run{{}, {scene_wire()}, request(dir / "scene.pldn")};
    FakeSession s;
    s.script = {{answer(step_answer(W::StepAnswerKind::Refusal, "the step diverged"))}};
    try {
      j::detail::session_build(run.q(s), hook);
      ADD_FAILURE() << "a refusal built";
    } catch (const d::JobError& e) {
      EXPECT_STREQ(e.what(), "STEP_REFUSED: the builder refused call 1: the step diverged");
    }
  }
  {
    JobRun run{{}, {scene_wire()}, request(dir / "scene.pldn")};
    FakeSession s;  // no turn: the builder is gone mid-call
    EXPECT_THROW(j::detail::session_build(run.q(s), hook), d::SessionEnded);
  }
  EXPECT_TRUE(fs::is_empty(dir));
  fs::remove_all(dir);
}

// ------------------------------------------------------------------ 10. Publish.OverlapOneDestination

// Two session builds finishing to one destination: the first is held at its commit point until
// the second's package is staged too, and only then does the second commit. A reader sees only
// one build's whole package or the other's, the later request's stays, and no temporary is left.
TEST(Publish, TwoSessionBuildsToOneDestination) {
  const fs::path dir = fresh_dir("overlap");
  const fs::path dest = dir / "scene.pldn";
  std::vector<std::vector<std::uint8_t>> expected;
  for (const std::int64_t frames : {30, 45}) {
    ir::Diagnostics diag;
    auto built = j::build_package(scene_wire(frames), diag);
    ASSERT_TRUE(built) << et::messages(diag);
    expected.push_back(built->file);
  }
  ASSERT_NE(expected[0], expected[1]);

  std::mutex m;
  std::condition_variable cv;
  int at_commit = 0;
  bool go = false;
  auto hold = [&] {
    std::unique_lock lock(m);
    ++at_commit;
    cv.notify_all();
    cv.wait(lock, [&] { return go; });
  };
  const auto staged = [&] {
    return std::ranges::count_if(fs::directory_iterator(dir), [&](const auto& e) { return e.path() != dest; });
  };
  std::atomic<bool> stop{false};
  std::atomic<int> seen{0}, torn{0};
  std::thread reader([&] {
    while (!stop.load()) {
      std::ifstream in(dest, std::ios::binary);
      if (!in) continue;
      const std::vector<std::uint8_t> got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      ++seen;
      if (got != expected[0] && got != expected[1]) ++torn;
    }
  });
  std::vector<std::thread> builds;
  std::vector<std::string> errors(2);
  int finished = 0;
  for (int i = 0; i < 2; ++i) {
    builds.emplace_back([&, i] {
      JobRun run{{}, {scene_wire(i == 0 ? 30 : 45)}, request(dest)};
      run.arrival = 1 + i;
      FakeSession s;
      s.at_commit = hold;
      try {
        registry().find("session.build")->run(run.q(s));
      } catch (const std::exception& e) {
        errors[i] = e.what();
      }
      std::lock_guard lock(m);
      ++finished;
      cv.notify_all();
    });
    // The second builds only once the first waits at its commit; a build that ends without
    // reaching it fails the test here, not by a hang.
    std::unique_lock lock(m);
    cv.wait(lock, [&] { return at_commit == 1 || finished > 0; });
    if (finished > 0) {
      ADD_FAILURE() << "build " << i << " ended without reaching its commit point";
      break;
    }
  }
  for (int waits = 0; staged() < 2 && waits < 60000; ++waits) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  {
    std::lock_guard lock(m);
    EXPECT_EQ(at_commit, 1) << "two commits at once";
    go = true;
  }
  cv.notify_all();
  for (auto& t : builds) t.join();
  for (int spins = 0; seen.load() == 0 && fs::exists(dest) && spins < 100000; ++spins) std::this_thread::yield();
  stop = true;
  reader.join();
  EXPECT_EQ(errors, std::vector<std::string>(2));
  EXPECT_GT(seen.load(), 0) << "the reader saw no publication";
  EXPECT_EQ(torn.load(), 0) << "a reader saw a destination that is neither build's whole package";
  std::ifstream in(dest, std::ios::binary);
  const std::vector<std::uint8_t> last((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  EXPECT_TRUE(last == expected[1]) << "the later request's package";
  std::vector<fs::path> left;
  for (const auto& e : fs::directory_iterator(dir))
    if (e.path() != dest) left.push_back(e.path());
  EXPECT_TRUE(left.empty()) << "a temporary was left behind";
  fs::remove_all(dir);
}

// A session computes for as long as its client does, so an earlier request may end after a later one.
TEST(Publish, AnEarlierSessionThatEndsLaterLeavesTheLaterOnesPackage) {
  const fs::path dir = fresh_dir("order");
  const fs::path dest = dir / "scene.pldn";
  const auto build = [&](std::uint64_t arrival, std::int64_t frames, bool open = true) {
    JobRun run{{}, {scene_wire(frames)}, request(dest)};
    run.arrival = arrival;
    FakeSession s;
    s.open = open;
    return reply_of(registry().find("session.build")->run(run.q(s))).build()->package_hash()->str();
  };
  const auto held = [&] {
    std::ifstream in(dest, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ir::Diagnostics d;
    const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
    return c ? c->package_hash.hex() : "no package";
  };
  const std::string later = build(12, 20);
  EXPECT_EQ(held(), later);
  EXPECT_NE(build(11, 10), later) << "each is answered for its own";
  EXPECT_EQ(held(), later);
  EXPECT_THROW(build(11, 10, false), d::SessionEnded) << "an ended session is told so, published or not";
  EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1) << "a staged file was left";
  EXPECT_EQ(build(13, 30), held());
  fs::remove_all(dir);
}

}  // namespace
