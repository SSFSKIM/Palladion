// A package with external StepClips through the whole build (ir::bake_stage's step callout) and
// back through `pld-ir build --steps-record` (step_record.h): a build against a fake builder,
// recorded, rebuilds from the record alone to the same bytes; a record of another session is
// refused by name, and with no record the build refuses the external clips (the stage page,
// section 1, item 10).
#include <gtest/gtest.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tools/step_record.h"
#include "palladion/eval/step_bake.h"
#include "palladion/ir/build.h"
#include "scene_build.h"

extern char** environ;

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace fs = std::filesystem;
namespace S = palladion::schema;
using P = S::PropertyId;

namespace {

constexpr std::uint32_t kG = 3;  // G's node: after the root, the heartbeat and X
constexpr std::uint32_t kK = 4;  // K's node, after G

/// A scene's pieces, each a Marked or Unmarked StepClip on a tracker's Value with no step.
struct Wire {
  et::Package s;
  std::vector<std::uint32_t> roots;
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  std::uint32_t tracker(bool heartbeat, std::string name) {
    S::TrackerT t;
    t.heartbeat = heartbeat;
    S::NodeKindUnion k;
    k.Set(std::move(t));
    const auto n = s.add(std::move(k), 0, std::move(name));
    s.base(n, P::Value, et::constant({0, 0}));
    return n;
  }
  void piece(std::uint32_t node, std::int64_t from, std::int64_t length, S::StepSource source,
             std::vector<S::ExternalRead> reads = {}) {
    const std::uint32_t c = s.step(node, P::Value, span(from, length), {s.b.param(1).id, s.b.param(2).id}, 7);
    S::StepClipT& st = *s.track(node, P::Value).clips[c]->content.AsStepClip();
    st.step.reset();
    st.source = source;
    st.reads = std::move(reads);
  }
  std::vector<std::uint8_t> wire() {
    roots.push_back(s.frames(0));
    s.t().root = s.par(roots);
    return s.wire();
  }
};

/// A heartbeat [0, 5) [5, 10); X split at the cut, its second piece declaring G's value left; G
/// tweened to `g_end` over the scene; with `knob`, a tracker K whose value is a runtime input.
std::vector<std::uint8_t> scene(double g_end, bool knob = false) {
  Wire w;
  et::Package& s = w.s;
  const auto hb = w.tracker(true, "(bake heartbeat)"), x = w.tracker(false, "X"), g = w.tracker(false, "G");
  EXPECT_EQ(g, kG);
  if (knob) {
    const auto k = w.tracker(false, "K");
    EXPECT_EQ(k, kK);
    s.pkg->composition->nodes[k]->properties.clear();
    s.base(k, P::Value, et::expr({s.slider("knob").id, s.b.constant(0).id}));
  }
  s.tween(g, P::Value, w.span(0, 10), et::constant({0, 0}), et::constant({g_end, 0}));
  auto r = std::make_unique<S::ReadT>();
  r->node = g;
  r->channel = S::ReadChannel::Property;
  r->property = P::Value;
  s.pkg->composition->reads.push_back(std::move(r));
  w.piece(hb, 0, 5, S::StepSource::Marked);
  w.piece(hb, 5, 5, S::StepSource::Marked);
  w.piece(x, 0, 5, S::StepSource::Marked);
  w.piece(x, 5, 5, S::StepSource::Marked, {S::ExternalRead(0, S::ReadState::Left)});
  return w.wire();
}

/// The heartbeat [0, 5) [5, 10); A and B split at the cut, reading nothing: A's track made before
/// B's, or after it when `swapped`, so the two wires' sessions are the same calls.
std::vector<std::uint8_t> two_tracks(bool swapped) {
  Wire w;
  const auto hb = w.tracker(true, "(bake heartbeat)"), a = w.tracker(false, "A"), b = w.tracker(false, "B");
  w.piece(hb, 0, 5, S::StepSource::Marked);
  w.piece(hb, 5, 5, S::StepSource::Marked);
  for (const auto n : swapped ? std::vector{b, a} : std::vector{a, b}) {
    w.piece(n, 0, 5, S::StepSource::Marked);
    w.piece(n, 5, 5, S::StepSource::Marked);
  }
  return w.wire();
}

/// The fake builder: (j, 0) for the heartbeat, a value of its frame for X, a query of G at frame 3.
struct Fake final : ev::StepCallout {
  ev::StepReply call(const ev::StepRequest& r, ev::StepQuery& q) override {
    double asked = 0;
    if (r.frame == 3)
      asked = q.query({kG, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu}, ev::ReadState::Shown).value_or(-1);
    ev::StepReply reply;
    for (const auto& d : r.due)
      reply.values.push_back(d.heartbeat ? std::vector<double>{double(d.j), 0}
                                         : std::vector<double>{10.0 * double(r.frame) + asked, 0});
    return reply;
  }
};

/// Writes (j, 0) for the heartbeat and (100 track + frame, 0) for the others: a value per track.
struct PerTrack final : ev::StepCallout {
  ev::StepReply call(const ev::StepRequest& r, ev::StepQuery&) override {
    ev::StepReply reply;
    for (const auto& d : r.due)
      reply.values.push_back({d.heartbeat ? double(d.j) : 100.0 * double(d.track) + double(r.frame), 0});
    return reply;
  }
};

/// A build of `wire` against `builder`, recorded: the record, and the package's bytes (empty when
/// the build failed).
struct Recorded {
  std::vector<ir::tools::RecordedCall> calls;
  std::string package;
  ir::Diagnostics d;
};
Recorded record_build(const std::vector<std::uint8_t>& wire, ev::StepCallout& builder) {
  ir::tools::RecordingCallout recorder(builder);
  ev::ExternalOutcome outcome;
  ir::BuildOptions options;
  options.step_callout = &recorder;
  options.step_outcome = &outcome;
  Recorded r;
  if (const auto built = ir::build_package(wire, r.d, options)) r.package.assign(built->file.begin(), built->file.end());
  r.calls = recorder.calls();
  return r;
}

std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
void spit(const fs::path& p, const std::vector<std::uint8_t>& b) {
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

struct ToolRun {
  int status = -1;
  std::string package, err;
};

/// `pld-ir build` on `wire`, with `record` when given, in a directory of its own (mkdtemp).
ToolRun build_tool(const std::vector<std::uint8_t>& wire, const std::optional<std::vector<std::uint8_t>>& record) {
  std::string templ = (fs::temp_directory_path() / "pld_ir_steps_XXXXXX").string();
  if (::mkdtemp(templ.data()) == nullptr) throw std::runtime_error("mkdtemp " + templ + ": " + std::strerror(errno));
  const fs::path dir = templ;
  const fs::path in = dir / "scene.wire", rec = dir / "steps.rec", pkg = dir / "out.pldn", out = dir / "out",
                 err = dir / "err";
  spit(in, wire);
  if (record) spit(rec, *record);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 1, out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  posix_spawn_file_actions_addopen(&actions, 2, err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  std::string tool = PALLADION_PLD_IR, cmd = "build", path = in.string(), o = "-o", pkg_path = pkg.string(),
              flag = "--steps-record", rec_path = rec.string();
  std::vector<char*> argv{tool.data(), cmd.data(), path.data(), o.data(), pkg_path.data()};
  if (record) argv.insert(argv.end(), {flag.data(), rec_path.data()});
  argv.push_back(nullptr);
  ToolRun r;
  pid_t pid = 0;
  const int spawned = posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  EXPECT_EQ(spawned, 0) << argv[0];
  int status = 0;
  if (spawned == 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status)) r.status = WEXITSTATUS(status);
  if (fs::exists(pkg)) r.package = slurp(pkg);
  r.err = slurp(err);
  fs::remove_all(dir);
  return r;
}

TEST(ExternalBuild, ARecordedSessionRebuildsTheSameBytesAndAnotherIsRefused) {
  const std::vector<std::uint8_t> wire = scene(10);
  Fake fake;
  ir::tools::RecordingCallout recorder(fake);
  ev::ExternalOutcome outcome;
  ir::BuildOptions options;
  options.step_callout = &recorder;
  options.step_outcome = &outcome;
  ir::Diagnostics d;
  const auto built = ir::build_package(wire, d, options);
  ASSERT_TRUE(built) << d.items().size();
  EXPECT_EQ(outcome.kind, ev::ExternalOutcome::Kind::Baked);
  ASSERT_EQ(recorder.calls().size(), 12u);  // frames 0..10, the cut at 5 twice
  const ir::Hash digest = ir::blake3(wire);
  const std::vector<std::uint8_t> record = ir::tools::encode_record(digest, recorder.calls());
  std::string error;
  const auto decoded = ir::tools::decode_record(record, error);
  ASSERT_TRUE(decoded) << error;
  EXPECT_EQ(decoded->wire, digest);
  EXPECT_EQ(ir::tools::encode_record(decoded->wire, decoded->calls), record);

  // The record alone rebuilds the package, byte for byte.
  const ToolRun again = build_tool(wire, record);
  EXPECT_EQ(again.status, 0) << again.err;
  EXPECT_EQ(again.package, std::string(built->file.begin(), built->file.end()));

  // Another scene (G ends elsewhere) is another package: refused before any call.
  const ToolRun other = build_tool(scene(20), record);
  EXPECT_EQ(other.status, 1);
  EXPECT_NE(other.err.find("STEP_REPLY_INVALID"), std::string::npos) << other.err;
  EXPECT_NE(other.err.find("the step record is of another package"), std::string::npos) << other.err;
  EXPECT_TRUE(other.package.empty());

  // A record whose request differs from the build's (a due key's start), or whose query does.
  std::vector<ir::tools::RecordedCall> request = decoded->calls, query = decoded->calls;
  request[1].request.due[0].j += 1;
  ASSERT_EQ(query[3].queries.size(), 1u);  // frame 3's query of G
  query[3].queries[0].value += 1;
  const ToolRun by_request = build_tool(wire, ir::tools::encode_record(digest, request));
  EXPECT_EQ(by_request.status, 1);
  EXPECT_NE(by_request.err.find("at call 1: due key 0"), std::string::npos) << by_request.err;
  const ToolRun by_query = build_tool(wire, ir::tools::encode_record(digest, query));
  EXPECT_EQ(by_query.status, 1);
  EXPECT_NE(by_query.err.find("at call 3: a query of node 3"), std::string::npos) << by_query.err;

  // A record cut short of the session: a call past its last.
  const std::vector<ir::tools::RecordedCall> half(decoded->calls.begin(), decoded->calls.begin() + 6);
  const ToolRun cut = build_tool(wire, ir::tools::encode_record(digest, half));
  EXPECT_EQ(cut.status, 1);
  EXPECT_NE(cut.err.find("the record holds 6 calls"), std::string::npos) << cut.err;

  // A record longer than the session: its unused calls.
  std::vector<ir::tools::RecordedCall> more = decoded->calls;
  more.push_back(more.back());
  const ToolRun longer = build_tool(wire, ir::tools::encode_record(digest, more));
  EXPECT_EQ(longer.status, 1);
  EXPECT_NE(longer.err.find("1 recorded calls past the build's last"), std::string::npos) << longer.err;

  // No record: the external clips are refused by name.
  const ToolRun none = build_tool(wire, std::nullopt);
  EXPECT_EQ(none.status, 1);
  EXPECT_NE(none.err.find("BAKE_INPUT_UNAVAILABLE"), std::string::npos) << none.err;
  EXPECT_NE(none.err.find("no builder to call"), std::string::npos) << none.err;
}

TEST(ExternalBuild, ARecordOfTwoTracksDoesNotReplayOnTheirSwap) {
  // Swapping which track is A's and which B's leaves the session's calls the same, bit for bit (the
  // builder sees track indices alone), while the packages differ: only the record's wire digest
  // tells them apart, and a replay on the swapped wire is refused by it.
  PerTrack builder;
  const auto plain_wire = two_tracks(false), swapped_wire = two_tracks(true);
  const Recorded plain = record_build(plain_wire, builder), swapped = record_build(swapped_wire, builder);
  ASSERT_FALSE(plain.package.empty()) << plain.d.items().size();
  ASSERT_FALSE(swapped.package.empty()) << swapped.d.items().size();
  EXPECT_NE(plain.package, swapped.package);
  EXPECT_EQ(ir::tools::encode_record(ir::Hash{}, plain.calls), ir::tools::encode_record(ir::Hash{}, swapped.calls));

  const auto record = ir::tools::encode_record(ir::blake3(plain_wire), plain.calls);
  const ToolRun own = build_tool(plain_wire, record);
  EXPECT_EQ(own.status, 0) << own.err;
  EXPECT_EQ(own.package, plain.package);
  const ToolRun on_swap = build_tool(swapped_wire, record);
  EXPECT_EQ(on_swap.status, 1);
  EXPECT_NE(on_swap.err.find("STEP_REPLY_INVALID"), std::string::npos) << on_swap.err;
  EXPECT_NE(on_swap.err.find("the step record is of another package"), std::string::npos) << on_swap.err;
  EXPECT_TRUE(on_swap.package.empty());
}

TEST(ExternalBuild, ASessionWithARefusedQueryDoesNotReplay) {
  // The last call queries K, whose value is a runtime input: the stage refuses the query and the
  // build; the builder falls back (value_or) and replies writes anyway. Its record must not
  // rebuild the package: the refused call is recorded as a terminal refusal, and the replay
  // refuses there by name.
  struct Knob final : ev::StepCallout {
    Fake fake;
    ev::StepReply call(const ev::StepRequest& r, ev::StepQuery& q) override {
      if (r.frame == 10)
        (void)q.query({kK, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu}, ev::ReadState::Shown).value_or(-1);
      return fake.call(r, q);
    }
  } builder;
  const auto wire = scene(10, true);
  const Recorded live = record_build(wire, builder);
  EXPECT_TRUE(live.package.empty());
  EXPECT_TRUE(live.d.contains("RUNTIME_INPUT_IN_BAKED_SINK"));
  ASSERT_FALSE(live.calls.empty());
  EXPECT_EQ(live.calls.back().request.frame, 10);
  EXPECT_EQ(live.calls.back().reply.kind, ev::StepReply::Kind::Refusal);

  const ToolRun replayed = build_tool(wire, ir::tools::encode_record(ir::blake3(wire), live.calls));
  EXPECT_EQ(replayed.status, 1);
  EXPECT_NE(replayed.err.find("STEP_REPLY_INVALID"), std::string::npos) << replayed.err;
  EXPECT_NE(replayed.err.find("made a query the stage refused at call"), std::string::npos) << replayed.err;
  EXPECT_TRUE(replayed.package.empty());
}

TEST(ExternalBuild, ARebuildOrARefusalPublishesNothing) {
  // The builder's Rebuild and its named refusal end the build with no package, the outcome saying which.
  for (const auto kind : {ev::StepReply::Kind::Rebuild, ev::StepReply::Kind::Refusal}) {
    struct Asks final : ev::StepCallout {
      ev::StepReply::Kind kind;
      Fake fake;
      ev::StepReply call(const ev::StepRequest& r, ev::StepQuery& q) override {
        if (r.frame != 4) return fake.call(r, q);
        ev::StepReply x;
        x.kind = kind;
        x.moves = {1, 2, 3};
        x.code = "BAKE_INPUT_UNAVAILABLE";
        x.text = "the builder's own words";
        return x;
      }
    } asks;
    asks.kind = kind;
    ev::ExternalOutcome outcome;
    ir::BuildOptions options;
    options.step_callout = &asks;
    options.step_outcome = &outcome;
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(scene(10), d, options));
    if (kind == ev::StepReply::Kind::Rebuild) {
      EXPECT_EQ(outcome.kind, ev::ExternalOutcome::Kind::Rebuild);
      EXPECT_EQ(outcome.moves, (std::vector<std::uint8_t>{1, 2, 3}));
    } else {
      EXPECT_EQ(outcome.kind, ev::ExternalOutcome::Kind::Refused);
      EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE"));
    }
  }
}

}  // namespace
