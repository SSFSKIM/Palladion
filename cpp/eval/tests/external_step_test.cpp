// The external step stage (step_bake.h, "the external step"; the stage page, section 4) against a
// scripted fake builder, on packages built through K1's stages whose StepClips are taken as
// external by a plan given by hand (until main's schema version step gives StepClip its fields):
// the cuts and their two callouts, the call at j = 0, start values, the four states, read identity
// and queries, the refusals by name, the replies, and a replay.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/step_bake.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using Kind = StepRequest::Kind;

/// A scene of trackers whose Value tracks carry StepClips, placed by their first frame.
struct Ext {
  Package s;
  std::vector<std::uint32_t> roots;
  bool finished = false;
  std::uint32_t span(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  std::uint32_t instant(std::int64_t from) {
    const std::uint32_t iv = s.frames(0);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total = 0) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
    finished = true;
  }
  std::uint32_t tracker(double v = 0, std::string name = "Tracker") {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto n = s.add(std::move(k), 0, std::move(name));
    s.base(n, P::Value, constant({v, 0}));
    return n;
  }
  std::uint32_t read_index(std::uint32_t node, bool captured = false) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node;
    r->channel = S::ReadChannel::Property;
    r->property = P::Value;
    r->component = 0;
    r->captured = captured;
    s.pkg->composition->reads.push_back(std::move(r));
    return std::uint32_t(s.pkg->composition->reads.size() - 1);
  }
  /// A declared read of `k`.
  std::uint32_t declare(const ReadKey& k) {
    auto r = std::make_unique<S::ReadT>();
    r->node = k.node;
    r->channel = k.channel;
    r->property = k.property;
    r->component = k.component;
    r->frame = k.frame;
    s.pkg->composition->reads.push_back(std::move(r));
    return std::uint32_t(s.pkg->composition->reads.size() - 1);
  }
  E read(std::uint32_t index) { return s.b.read(index); }
  /// A tracker's base value set to the expression `v` (its first component; the second 0).
  void follow(std::uint32_t node, E v) {
    auto& props = s.pkg->composition->nodes[node]->properties;
    std::erase_if(props, [](const auto& p) { return p->id == P::Value; });
    s.base(node, P::Value, expr({v.id, s.b.constant(0).id}));
  }
  /// A piece: a StepClip on `node`'s Value over [from, from + length), its step never evaluated.
  std::uint32_t piece(std::uint32_t node, std::int64_t from, std::int64_t length) {
    return s.step(node, P::Value, span(from, length), {s.b.param(1).id, s.b.param(2).id}, 7);
  }
  /// The compile's heartbeat: a Tracker marked `heartbeat`, under `parent` (the root by default).
  std::uint32_t heartbeat(std::uint32_t parent = 0) {
    S::TrackerT t;
    t.heartbeat = true;
    S::NodeKindUnion k;
    k.Set(std::move(t));
    const auto n = s.add(std::move(k), parent, "(bake heartbeat)");
    s.base(n, P::Value, constant({0, 0}));
    return n;
  }
  /// A real external piece: `source` set, no step, `reads` declared.
  std::uint32_t source_piece(std::uint32_t node, std::int64_t from, std::int64_t length, S::StepSource source,
                             std::vector<S::ExternalRead> reads = {}, std::uint32_t order = 7) {
    const std::uint32_t c = s.step(node, P::Value, span(from, length), {s.b.param(1).id, s.b.param(2).id}, order);
    S::StepClipT& st = *s.track(node, P::Value).clips[c]->content.AsStepClip();
    st.step.reset();
    st.source = source;
    st.reads = std::move(reads);
    return c;
  }
  std::uint32_t track(std::uint32_t node) {
    auto& tracks = s.pkg->composition->tracks;
    for (std::uint32_t t = 0; t < tracks.size(); ++t)
      if (tracks[t]->node == node && tracks[t]->property == P::Value) return t;
    ADD_FAILURE() << "no track";
    return 0;
  }
};

std::unique_ptr<Built> before_steps(Ext& f) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  EXPECT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
  if (!pb) return nullptr;
  auto so_far = pb->closed_so_far(d);
  EXPECT_TRUE(so_far) << messages(d);
  if (!so_far) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(so_far->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  EXPECT_TRUE(out->container) << messages(d);
  return out->container ? std::move(out) : nullptr;
}

std::optional<SceneEvaluator> stage_evaluator(const Built& b) {
  ir::Diagnostics d;
  EvaluatorOptions o;
  o.defer_missing_bakes = true;
  o.step_stage = true;
  auto e = SceneEvaluator::create(*b.container, d, {}, o);
  EXPECT_TRUE(e) << messages(d);
  return e;
}

/// The external plan: every StepClip of the package, marked unless named in `unmarked`, the
/// heartbeat node's pieces flagged, `reads` and `entry` per (track, clip).
struct Marks {
  explicit Marks(std::uint32_t hb) : heartbeat(hb) {}
  std::uint32_t heartbeat = 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> unmarked, entry;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::pair<std::uint32_t, ReadState>>> reads;
};
std::vector<ExternalClipPlan> external_plan(const Built& b, const Marks& m) {
  std::vector<ExternalClipPlan> out;
  for (const StepClipPlan& p : plan_steps(*b.container->package())) {
    ExternalClipPlan x;
    x.clip = p;
    const std::pair key{p.track, p.clip};
    x.marked = std::find(m.unmarked.begin(), m.unmarked.end(), key) == m.unmarked.end();
    x.entry_calls = std::find(m.entry.begin(), m.entry.end(), key) != m.entry.end();
    x.heartbeat = p.node == m.heartbeat;
    if (auto it = m.reads.find(key); it != m.reads.end()) x.reads = it->second;
    out.push_back(std::move(x));
  }
  return out;
}

/// The fake builder: records each request and answers (j, 0) for the heartbeat and
/// `value(request, due)` for every other key, unless `answer` overrides the whole reply.
struct Fake final : StepCallout {
  std::vector<StepRequest> requests;
  std::vector<StepReply> replies;
  std::function<std::optional<StepReply>(const StepRequest&, StepQuery&)> answer;
  std::function<double(const StepRequest&, const StepRequest::Due&)> value = [](const StepRequest& r,
                                                                                 const StepRequest::Due& d) {
    return 1000.0 * d.track + 10.0 * double(r.frame) + (r.kind == Kind::Ending ? 1 : 0);
  };
  StepReply call(const StepRequest& r, StepQuery& q) override {
    requests.push_back(r);
    std::optional<StepReply> a = answer ? answer(r, q) : std::nullopt;
    StepReply reply;
    if (a)
      reply = std::move(*a);
    else
      for (const StepRequest::Due& d : r.due) reply.values.push_back({d.heartbeat ? double(d.j) : value(r, d), 0});
    replies.push_back(reply);
    return reply;
  }
};

/// A bake's samples.
std::vector<double> samples(const ExternalOutcome& o, std::uint32_t track, std::uint32_t clip) {
  for (const Bake& b : o.bakes)
    if (b.track == track && b.clip == clip) {
      const auto* data = flatbuffers::GetRoot<S::BakedTrackData>(b.data.data());
      return {data->values()->begin(), data->values()->end()};
    }
  ADD_FAILURE() << "no bake for " << track << ", " << clip;
  return {};
}

bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// The cut scene: a heartbeat [0, 5) and [5, 11), X split at the cut ([0, 5) and [5, 8)), Y
/// marked from frame 2 ([2, 4)): frames 9 to 11 have only the heartbeat due.
struct CutScene {
  Ext f;
  std::uint32_t hb = 0, x = 0, y = 0, rx = 0;
  CutScene() {
    hb = f.tracker(0, "Heartbeat");
    x = f.tracker(3, "X");
    y = f.tracker(0, "Y");
    rx = f.read_index(x);
    f.piece(hb, 0, 5);
    f.piece(hb, 5, 6);
    f.piece(x, 0, 5);
    f.piece(x, 5, 3);
    f.piece(y, 2, 2);
  }
};

struct Stage {
  std::unique_ptr<Built> b;
  std::optional<SceneEvaluator> e;
  std::vector<ExternalClipPlan> plan;
  ir::Diagnostics d;
  ExternalOutcome o;
  void go(Ext& f, Marks m, StepCallout& c, std::function<void(std::vector<ExternalClipPlan>&)> edit = {}) {
    if (!f.finished) f.finish();
    b = before_steps(f);
    ASSERT_TRUE(b);
    e = stage_evaluator(*b);
    ASSERT_TRUE(e);
    plan = external_plan(*b, m);
    if (edit) edit(plan);
    o = run_external_steps(*e, plan, c, d);
  }
  bool refused_with(const std::string& code, const std::vector<std::string>& facts) const {
    if (o.kind != ExternalOutcome::Kind::Refused || !o.bakes.empty()) return false;
    for (const ir::Diagnostic& x : d.items())
      if (code == x.code->code) {
        bool all = true;
        for (const std::string& s : facts) all &= x.message.find(s) != std::string::npos;
        if (all) return true;
      }
    return false;
  }
};

// ------------------------------------------------------------------ 1. the cuts

TEST(ExternalStep, ACutGetsTwoCalloutsTheEndingFirstAndEveryFrameOne) {
  CutScene s;
  Fake fake;
  Stage r;
  r.go(s.f, Marks(s.hb), fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  std::vector<std::pair<std::int64_t, Kind>> got;
  for (const StepRequest& q : fake.requests) got.push_back({q.frame, q.kind});
  std::vector<std::pair<std::int64_t, Kind>> want{{0, Kind::Starting}};
  for (std::int64_t k = 1; k <= 4; ++k) want.push_back({k, Kind::Ordinary});
  want.push_back({5, Kind::Ending});
  want.push_back({5, Kind::Starting});
  for (std::int64_t k = 6; k <= 11; ++k) want.push_back({k, Kind::Ordinary});
  EXPECT_EQ(got, want);
  // The due sets: (track, j) per callout.
  const std::uint32_t th = s.f.track(s.hb), tx = s.f.track(s.x), ty = s.f.track(s.y);
  auto due = [&](std::size_t i) {
    std::vector<std::pair<std::uint32_t, std::int64_t>> v;
    for (const auto& d : fake.requests[i].due) v.push_back({d.track, d.j});
    return v;
  };
  using V = std::vector<std::pair<std::uint32_t, std::int64_t>>;
  EXPECT_EQ(due(0), (V{{th, 0}, {tx, 0}}));
  EXPECT_EQ(due(2), (V{{th, 2}, {tx, 2}, {ty, 0}}));  // Y marked at an ordinary frame: j = 0
  EXPECT_EQ(due(5), (V{{th, 5}, {tx, 5}}));            // the ending callout: sample N
  EXPECT_EQ(due(6), (V{{th, 0}, {tx, 0}}));            // the starting callout: sample 0
  EXPECT_EQ(due(9), (V{{th, 3}, {tx, 3}}));            // frame 8: X's last
  EXPECT_EQ(due(10), (V{{th, 4}}));                    // frame 9: the heartbeat alone
  EXPECT_EQ(due(12), (V{{th, 6}}));                    // frame 11, the last
  // Every piece is baked, its samples the replies.
  EXPECT_EQ(r.o.bakes.size(), 5u);
  const std::vector<double> x1 = samples(r.o, tx, 0);
  ASSERT_EQ(x1.size(), 12u);
  EXPECT_EQ(x1[0], 1000.0 * tx);                 // frame 0's reply
  EXPECT_EQ(x1[10], 1000.0 * tx + 50 + 1);       // frame 5, the ending callout
  EXPECT_EQ(samples(r.o, tx, 1)[0], 1000.0 * tx + 50);  // frame 5, the starting callout
}

// ------------------------------------------------------------------ 2. unsplit across a cut

TEST(ExternalStep, AnExternalClipAcrossACutUnsplitIsAnEngineDefect) {
  Ext f;
  const auto hb = f.tracker(0, "Heartbeat"), x = f.tracker(0, "X");
  f.piece(hb, 0, 5);
  f.piece(hb, 5, 5);
  f.piece(x, 3, 4);
  Fake fake;
  Stage r;
  r.go(f, Marks(hb), fake);
  EXPECT_TRUE(r.refused_with("BUILD_INTERNAL", {"X.value", "spans the cut at frame 5 unsplit"})) << messages(r.d);
  EXPECT_TRUE(fake.requests.empty());
}

// ------------------------------------------------------------------ 3. the call at j = 0

TEST(ExternalStep, AMarkedPieceIsCalledAtJZeroAndAnUnmarkedOneStartsFromItsStart) {
  Ext f;
  const auto hb = f.tracker(0, "Heartbeat"), z = f.tracker(7, "Z"), m = f.tracker(0, "M");
  f.piece(hb, 0, 10);
  f.piece(z, 2, 4);
  f.piece(m, 3, 2);
  Fake fake;
  Stage r;
  const std::uint32_t tz = f.track(z), tm = f.track(m);
  Marks mk(hb);
  mk.unmarked = {{tz, 0}};
  r.go(f, mk, fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  auto find = [&](std::int64_t k, std::uint32_t t) -> const StepRequest::Due* {
    for (const StepRequest& q : fake.requests)
      if (q.frame == k)
        for (const auto& d : q.due)
          if (d.track == t) return &d;
    return nullptr;
  };
  EXPECT_FALSE(find(2, tz));  // unmarked: not called at its first frame
  const auto* z1 = find(3, tz);
  ASSERT_TRUE(z1);
  EXPECT_EQ(z1->j, 1);
  EXPECT_TRUE(z1->has_start);
  EXPECT_EQ(z1->start, (std::vector<double>{7, 0}));
  const auto* m0 = find(3, tm);
  ASSERT_TRUE(m0);
  EXPECT_EQ(m0->j, 0);
  EXPECT_TRUE(m0->has_start);
  EXPECT_EQ(m0->start, (std::vector<double>{0, 0}));
  EXPECT_FALSE(find(4, tm)->has_start);
  const std::vector<double> zs = samples(r.o, tz, 0), ms = samples(r.o, tm, 0);
  EXPECT_EQ(zs[0], 7);  // sample 0 is the start
  EXPECT_EQ(zs[2], 1000.0 * tz + 30);
  EXPECT_EQ(ms[0], 1000.0 * tm + 30);  // sample 0 is the reply at j = 0
  // The evaluator reads the marked piece's sample 0 back from the samples.
  EXPECT_EQ(r.e->evaluate(r.e->grid().frame_start(3)).nodes[m][P::Value][0], 1000.0 * tm + 30);
}

// ------------------------------------------------------------------ 4. start values

TEST(ExternalStep, AStartValueIsTheEndingReplyOrTheAnimationsEnd) {
  CutScene s;
  const auto w = s.f.tracker(0, "W");
  s.f.s.tween(w, P::Value, s.f.span(0, 5), constant({0, 0}), constant({4, 0}));
  s.f.piece(w, 5, 5);
  Fake fake;
  Stage r;
  r.go(s.f, Marks(s.hb), fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  const StepRequest& start = fake.requests[6];
  ASSERT_EQ(start.kind, Kind::Starting);
  const std::uint32_t tx = s.f.track(s.x), tw = s.f.track(w);
  for (const auto& d : start.due) {
    if (d.track == tx) EXPECT_EQ(d.start, (std::vector<double>{1000.0 * tx + 51, 0}));  // (b): after the ending reply
    if (d.track == tw) EXPECT_EQ(d.start, (std::vector<double>{4, 0}));
  }
}

// ------------------------------------------------------------------ 5. the four states

TEST(ExternalStep, EachStateServesItsOwnValue) {
  CutScene s;
  const auto g = s.f.tracker(0, "G"), q = s.f.tracker(0, "Q");
  s.f.s.tween(g, P::Value, s.f.span(0, 5), constant({0, 0}), constant({5, 0}));
  const std::uint32_t at = s.f.instant(5);
  s.f.s.tween(g, P::Value, at, constant({100, 0}), constant({100, 0}));
  s.f.s.tween(g, P::Value, s.f.span(5, 5), constant({200, 0}), constant({300, 0}));
  const auto rg = s.f.read_index(g);
  s.f.piece(q, 5, 3);
  Fake fake;
  Stage r;
  const std::uint32_t tq = s.f.track(q);
  Marks mk(s.hb);
  mk.reads[{tq, 0}] = {{rg, ReadState::Left}, {rg, ReadState::Capture}, {rg, ReadState::Shown}, {rg, ReadState::ShownBefore}};
  r.go(s.f, mk, fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  const StepRequest& start = fake.requests[6];
  ASSERT_EQ(start.frame, 5);
  ASSERT_EQ(start.reads.size(), 4u);
  std::map<ReadState, double> v;
  for (const auto& x : start.reads) v[x.state] = x.value;
  EXPECT_EQ(v[ReadState::Left], 5);
  EXPECT_EQ(v[ReadState::Capture], 100);
  EXPECT_EQ(v[ReadState::Shown], 200);
  EXPECT_EQ(v[ReadState::ShownBefore], 4);
}

// ------------------------------------------------------------------ 6. identity and queries

struct QueryScene {
  CutScene s;
  std::uint32_t g = 0, q = 0, rg = 0, tq = 0;
  QueryScene() {
    g = s.f.tracker(0, "G");
    q = s.f.tracker(0, "Q");
    s.f.s.tween(g, P::Value, s.f.span(0, 10), constant({0, 0}), constant({10, 0}));
    rg = s.f.read_index(g);
    s.f.piece(q, 5, 3);
  }
  ReadKey key() const { return {g, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu}; }
};

TEST(ExternalStep, AQueryEqualsTheDeclaredReadOfItsTripleAndIsRecorded) {
  QueryScene w;
  w.tq = w.s.f.track(w.q);
  std::vector<double> asked;
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
    if (r.frame == 6) asked.push_back(*q.query(w.key(), ReadState::ShownBefore));
    return std::nullopt;
  };
  Stage r;
  Marks mk(w.s.hb);
  mk.reads[{w.tq, 0}] = {{w.rg, ReadState::ShownBefore}};
  r.go(w.s.f, mk, fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  ASSERT_EQ(asked.size(), 1u);
  const StepRequest& at6 = fake.requests[7];
  ASSERT_EQ(at6.frame, 6);
  ASSERT_EQ(at6.reads.size(), 1u);
  EXPECT_TRUE(same_bits(asked[0], at6.reads[0].value));
  EXPECT_EQ(asked[0], 5);
  ASSERT_EQ(r.o.queries.size(), 1u);
  EXPECT_EQ(r.o.queries[0].frame, 6);
  EXPECT_EQ(r.o.queries[0].state, ReadState::ShownBefore);
  EXPECT_EQ(r.o.queries[0].read, w.key());
}

TEST(ExternalStep, ARepeatedTripleAnUnknownTagAndAMalformedReadAreRefused) {
  for (int how : {0, 1, 2, 3, 4}) {
    SCOPED_TRACE(how);
    QueryScene w;
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
      if (r.frame != 3) return std::nullopt;
      if (how == 0) {
        q.query(w.key(), ReadState::Shown);
        q.query(w.key(), ReadState::Shown);
      } else if (how == 1) {
        q.query(w.key(), ReadState(9));
      } else {
        // An undeclared read is served (AnUndeclaredReadIsServedAsTheSameReadDeclared), but one
        // no package could declare is refused by name: a component past its channel's, a node
        // that does not exist, the heartbeat.
        ReadKey other = w.key();
        other.node = w.q;
        if (how == 2) other.component = 99;
        if (how == 3) other.node = 4000;
        if (how == 4) other.node = w.s.hb;
        q.query(other, ReadState::Shown);
      }
      return std::nullopt;
    };
    Stage r;
    r.go(w.s.f, Marks(w.s.hb), fake);
    const char* facts[] = {"queried twice in one call", "state tag 9", "component 99 of", "node 4000 does not exist",
                           "reads the heartbeat"};
    EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"frame 3", facts[how]})) << messages(r.d);
  }
}

TEST(ExternalStep, AnUndeclaredReadIsServedAsTheSameReadDeclared) {
  // The scene of EachStateServesItsOwnValue, and a node M moving: G's value in each state and
  // M's world translation, queried at the cut, with the reads declared and without them.
  struct Got {
    std::vector<double> values;
    std::size_t declared = 0;
  };
  auto run = [](bool declare) {
    CutScene s;
    const auto g = s.f.tracker(0, "G"), q = s.f.tracker(0, "Q"), m = s.f.tracker(0, "M");
    s.f.s.tween(g, P::Value, s.f.span(0, 5), constant({0, 0}), constant({5, 0}));
    const std::uint32_t at = s.f.instant(5);
    s.f.s.tween(g, P::Value, at, constant({100, 0}), constant({100, 0}));
    s.f.s.tween(g, P::Value, s.f.span(5, 5), constant({200, 0}), constant({300, 0}));
    s.f.s.tween(m, P::Translation, s.f.span(0, 10), constant({0, 0, 0}), constant({10, 0, 0}));
    const ReadKey value{g, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu};
    const ReadKey world{m, S::ReadChannel::World, P::Translation, 12, 0xFFFFFFFFu};
    if (declare) {
      s.f.declare(value);
      s.f.declare(world);
    }
    s.f.piece(q, 5, 3);
    Got got;
    got.declared = s.f.s.pkg->composition->reads.size();
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& qy) -> std::optional<StepReply> {
      if (r.frame != 5 || r.kind != Kind::Starting) return std::nullopt;
      for (ReadState st : {ReadState::Left, ReadState::Capture, ReadState::Shown, ReadState::ShownBefore})
        got.values.push_back(qy.query(value, st).value_or(-1));
      got.values.push_back(qy.query(world, ReadState::Shown).value_or(-1));
      got.values.push_back(qy.query(world, ReadState::ShownBefore).value_or(-1));
      return std::nullopt;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
    return got;
  };
  const Got declared = run(true), undeclared = run(false);
  EXPECT_EQ(declared.declared, undeclared.declared + 2);
  ASSERT_EQ(declared.values.size(), 6u);
  ASSERT_EQ(undeclared.values.size(), 6u);
  EXPECT_EQ(declared.values, (std::vector<double>{5, 100, 200, 4, 5, 4}));
  for (std::size_t i = 0; i < 6; ++i) EXPECT_TRUE(same_bits(declared.values[i], undeclared.values[i])) << i;
}

TEST(ExternalStep, AnUndeclaredReadIsHeldToRefusal1) {
  // Y's value at frame 3, which that callout writes, asked for without a declared read.
  CutScene s;
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
    if (r.frame == 3) q.query({s.y, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu}, ReadState::Shown);
    return std::nullopt;
  };
  Stage r;
  r.go(s.f, Marks(s.hb), fake);
  EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 1", "Y (node ", "(a query's read)", "frame 3"}))
      << messages(r.d);
}

TEST(ExternalStep, AFramedBoxQueryAgreesWithTheDeclaredReadUnderATranslationOutOfRange) {
  // reads_test's curve under a translation that leaves the range after frame 0 (its world's
  // linear columns not finite), scaled 64 by the view: its box in the view's coordinates follows
  // the stretch a box read in a frame gives (in_framed_box), declared or queried.
  auto run = [](bool declare) {
    CutScene s;
    auto& p = s.f.s;
    const auto top = p.group();
    p.base(top, P::Translation, expr({(p.b.time() * 1e308 * 1e308).id, p.b.constant(0).id, p.b.constant(0).id}));
    const auto view = p.group(top);
    p.base(view, P::Scale, constant({64, 64, 1}));
    const E t = p.b.param(0);
    const auto plot = p.curve(view, t, sin(t * 37.0), 0, 2);
    std::vector<ReadKey> keys;
    for (std::uint32_t c = 0; c < 6; ++c) keys.push_back({plot, S::ReadChannel::PointsBox, P::Translation, c, view});
    if (declare)
      for (const ReadKey& k : keys) s.f.declare(k);
    std::vector<double> got;
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
      if (r.frame != 3) return std::nullopt;
      // Its world box first, which runs its geometry in that state before the framed read
      // marks it: the framed read's value is then taken from the geometry run again.
      q.query({plot, S::ReadChannel::PointsBox, P::Translation, 0, 0xFFFFFFFFu}, ReadState::Shown);
      for (const ReadKey& k : keys) got.push_back(q.query(k, ReadState::Shown).value_or(-1));
      return std::nullopt;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
    // The flag itself, as the declared read sets it (its stretch is the value's, above).
    EXPECT_TRUE(impl_of(*r.e).framed_box(plot));
    EXPECT_EQ(impl_of(*r.e).nodes[plot].in_framed_box, declare);
    return got;
  };
  const std::vector<double> declared = run(true), queried = run(false);
  ASSERT_EQ(declared.size(), 6u);
  ASSERT_EQ(queried.size(), 6u);
  for (std::size_t i = 0; i < 6; ++i) EXPECT_TRUE(same_bits(declared[i], queried[i])) << i;
}

TEST(ExternalStep, AQueryIsHeldToTheRulesADeclaredReadIs) {
  // validate_expressions' rules (read_rule): a Choice only of a Glyph (how 0); under the view
  // group, a World read of a node under it unframed (1), a box of a node holding it (2); the same
  // World read framed at the group is served (3).
  for (int how : {0, 1, 2, 3}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto top = s.f.s.group(), vg = s.f.s.group(top);
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto u = s.f.s.add(std::move(k), vg, "U");
    s.f.s.pkg->composition->view_group = vg;
    const std::vector<ReadKey> keys = {
        {s.y, S::ReadChannel::Property, P::Choice, 0, 0xFFFFFFFFu},
        {u, S::ReadChannel::World, P::Translation, 12, 0xFFFFFFFFu},
        {top, S::ReadChannel::PointsBox, P::Translation, 0, 0xFFFFFFFFu},
        {u, S::ReadChannel::World, P::Translation, 12, vg},
    };
    std::optional<double> got;
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
      if (r.frame == 3) got = q.query(keys[std::size_t(how)], ReadState::ShownBefore);
      return std::nullopt;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    const char* facts[] = {"not a Glyph", "framed outside the group", "holds the view group"};
    if (how < 3) {
      EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"frame 3", "no read a package could declare", facts[how]}))
          << messages(r.d);
    } else {
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
      EXPECT_EQ(got, std::optional<double>(0));
    }
  }
}

TEST(ExternalStep, ADeclaredReadInAStateTheStageDoesNotKnowIsRefused) {
  CutScene s;
  const auto g = s.f.tracker(0, "G");
  const auto rg = s.f.read_index(g);
  Marks mk(s.hb);
  mk.reads[{s.f.track(s.x), 0}] = {{rg, ReadState(9)}};
  Fake fake;
  Stage r;
  r.go(s.f, mk, fake);
  EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"frame 0", "is declared in state tag 9"})) << messages(r.d);
  EXPECT_TRUE(fake.requests.empty());
}

// ------------------------------------------------------------------ 7. refusals by name

TEST(ExternalStep, Refusal1AReadThatReachesAValueThisCalloutWrites) {
  // Directly, and through an expression that follows the written key.
  for (int how : {0, 1}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto h = s.f.tracker(0, "H"), b = s.f.tracker(0, "B");
    s.f.follow(h, s.f.read(s.rx) * s.f.s.b.constant(2));
    const auto rh = s.f.read_index(h);
    s.f.piece(b, 1, 3);
    Fake fake;
    Stage r;
    const std::uint32_t tb = s.f.track(b);
    Marks m(s.hb);
    m.reads[{tb, 0}] = {{how == 0 ? s.rx : rh, ReadState::Shown}};
    r.go(s.f, m, fake);
    EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED",
                               {"refusal 1", how == 0 ? "X (node " : "H (node ", "(read ", "frame 1", "X.value"}))
        << messages(r.d);
  }
}

TEST(ExternalStep, Refusal1AShownBeforeReadAtFrameZero) {
  CutScene s;
  const auto g = s.f.tracker(0, "G");
  const auto rg = s.f.read_index(g);
  Marks mk(s.hb);
  mk.reads[{s.f.track(s.x), 0}] = {{rg, ReadState::ShownBefore}};
  Fake fake;
  Stage r;
  r.go(s.f, mk, fake);
  EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED",
                             {"refusal 1 (no state holds the read)", "G (node ", "shown_before at frame 0"}))
      << messages(r.d);
}

TEST(ExternalStep, Refusal1InTheEndingCalloutCoversThePieceTheStartingCalloutWrites) {
  CutScene s;
  Fake fake;
  Stage r;
  const std::uint32_t th = s.f.track(s.hb);
  Marks m(s.hb);
  m.reads[{th, 0}] = {{s.rx, ReadState::Shown}};
  // The heartbeat's first piece is due from frame 0 and X is due with it at every frame, so the
  // read is refused at frame 0 already: it reaches X's own piece.
  r.go(s.f, m, fake);
  EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 1", "frame 0", "X (node ", "X.value"})) << messages(r.d);
  // A key due only in the starting callout at the cut, read in the ending callout in shown.
  CutScene t;
  const auto late = t.f.tracker(0, "Late");
  const auto rl = t.f.read_index(late);
  t.f.piece(late, 5, 3);
  Fake fake2;
  Stage r2;
  const std::uint32_t th2 = t.f.track(t.hb);
  Marks m2(t.hb);
  m2.reads[{th2, 0}] = {{rl, ReadState::Shown}};
  r2.go(t.f, m2, fake2);
  EXPECT_TRUE(r2.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 1", "frame 5", "Late (node ", "ending callout"}))
      << messages(r2.d);
}

TEST(ExternalStep, Refusal3AnAnimationsEndReadsAValueTheEndingCalloutChanged) {
  for (bool changed : {true, false}) {
    SCOPED_TRACE(changed);
    CutScene s;
    const auto t = s.f.tracker(0, "T");
    s.f.s.tween(t, P::Value, s.f.span(0, 5), constant({0, 0}), expr({s.f.read(s.rx).id, s.f.s.b.constant(0).id}));
    Fake fake;
    const std::uint32_t tx = s.f.track(s.x);
    fake.value = [&](const StepRequest& r, const StepRequest::Due& d) {
      if (d.track == tx && r.frame >= 4 && r.frame <= 5 && r.kind != Kind::Starting)
        return changed && r.kind == Kind::Ending ? 9.0 : 8.0;
      return 1.0;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    if (changed)
      EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 3", "frame 5", "X.value", "scene.py"}))
          << messages(r.d);
    else
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  }
}

TEST(ExternalStep, Refusal4ALeftSideValueWithNoEndingPiece) {
  // M's animation starts at 5 from N's value there. Refused when N's piece at 5 takes left-side
  // calls and nothing on N's track ends at 5; served with an ending piece there (how 1), or
  // when the piece takes no left-side calls (how 2).
  for (int how : {0, 1, 2}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto n = s.f.tracker(0, "N"), m = s.f.tracker(0, "M");
    const auto rn = s.f.read_index(n);
    s.f.follow(m, s.f.read(rn));
    s.f.s.tween(m, P::Value, s.f.span(5, 3), from_current(), constant({1, 0}));
    if (how == 1) s.f.piece(n, 0, 5);
    s.f.piece(n, 5, 3);
    Fake fake;
    Stage r;
    const std::uint32_t tn = s.f.track(n);
    Marks mk(s.hb);
    if (how != 2) mk.entry = {{tn, how == 1 ? 1u : 0u}};
    r.go(s.f, mk, fake);
    if (how == 0)
      EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 4", "frame 5", "N.value", "scene.py"}))
          << messages(r.d);
    else
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  }
}

TEST(ExternalStep, Refusal5AnAdditiveLayerUnderAnExternalClip) {
  // An additive layer in force at any of a piece's samples [f0, f1]: over its span (how 0), ended
  // before it without release, still adding its end value (1), written at its last sample alone
  // (2). A released one that ended before it (3) is not in force there.
  for (int how : {0, 1, 2, 3}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto add = [&](std::uint32_t node, std::uint32_t iv) {
      return s.f.s.tween(node, P::Value, iv, constant({0, 0}), constant({1, 0}), S::ClipMode::Additive);
    };
    if (how == 0) add(s.x, s.f.span(1, 2));
    if (how == 1 || how == 3) {
      const std::uint32_t c = add(s.y, s.f.span(0, 1));
      if (how == 3) s.f.s.track(s.y, P::Value).clips[c]->release = true;
    }
    if (how == 2) add(s.y, s.f.instant(4));
    Fake fake;
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    if (how == 3) {
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
      continue;
    }
    const char* at[] = {"frame 1", "frame 2", "frame 4"};
    EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED", {"refusal 5", at[how], how == 0 ? "X.value" : "Y.value",
                                                         "scene.py"}))
        << messages(r.d);
    EXPECT_TRUE(fake.requests.empty());
  }
}

TEST(ExternalStep, AnExternalTrackMixesItsSamplesAsATweenAndHoldsADiscreteOne) {
  // The StepClip contract, the same as a traced clip's: inside a frame, a numeric property mixes
  // v[i] and v[i + 1] at the frame's fraction as a Tween mixes it (X's value, its sample 0 the
  // marked piece's reply at j = 0 and its sample N the ending reply); a discrete one holds v[i]
  // (V's visibility).
  CutScene s;
  const auto v = s.f.tracker(0, "V");
  s.f.s.step(v, P::Visible, s.f.span(1, 4), {s.f.s.b.param(1).id}, 7);
  const std::uint32_t tx = s.f.track(s.x);
  std::uint32_t tv = 0;
  for (std::uint32_t t = 0; t < s.f.s.pkg->composition->tracks.size(); ++t)
    if (s.f.s.pkg->composition->tracks[t]->node == v) tv = t;
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery&) -> std::optional<StepReply> {
    StepReply reply;
    for (const StepRequest::Due& d : r.due)
      reply.values.push_back(d.heartbeat     ? std::vector<double>{double(d.j), 0}
                             : d.track == tv ? std::vector<double>{double(r.frame % 2)}
                                             : std::vector<double>{fake.value(r, d), 0});
    return reply;
  };
  Stage r;
  r.go(s.f, Marks(s.hb), fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  const std::int64_t F = r.e->grid().frame_start(1);
  auto at = [&](std::int64_t frame, std::int64_t num, std::int64_t den, std::uint32_t node, S::PropertyId p) {
    return r.e->evaluate(frame * F + F * num / den).nodes[node][p][0];
  };
  const double base = 1000.0 * tx;
  EXPECT_EQ(at(0, 1, 2, s.x, P::Value), base + 5);     // sample 0 (the reply at j = 0) and 1
  EXPECT_EQ(at(2, 1, 4, s.x, P::Value), base + 22.5);  // samples 2 and 3, a quarter of the way
  EXPECT_EQ(at(4, 1, 2, s.x, P::Value), base + 45.5);  // sample 4 and the ending reply, 51
  EXPECT_EQ(at(2, 1, 2, v, P::Visible), 0);            // V's sample at frame 2 (frame % 2), held
  EXPECT_EQ(at(3, 3, 4, v, P::Visible), 1);
}

TEST(ExternalStep, AReadThatCarriesARuntimeInputIsRefusedInEveryState) {
  // G follows a slider. A declared read of it (how 0); a query in shown_before of K, which follows
  // G's read (1, through it); K following a constant instead is served (2);
  // a selected live chain through both bases (3) must not bake the default.
  for (int how : {0, 1, 2, 3}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto g = s.f.tracker(0, "G"), k = s.f.tracker(0, "K");
    s.f.follow(g, s.f.s.slider("knob"));
    const auto rg = s.f.read_index(g);
    s.f.follow(k, how == 2 ? s.f.s.b.constant(3) : s.f.read(rg) * s.f.s.b.constant(2));
    Marks mk(s.hb);
    if (how == 0) mk.reads[{s.f.track(s.y), 0}] = {{rg, ReadState::Shown}};
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
      const ReadKey key{k, S::ReadChannel::Property, P::Value, 0, kWorldFrame};
      if (how == 3 && r.frame == 3) {
        const std::vector<std::uint8_t> cut{1, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0};
        q.query(key, "selected", cut);
      } else if (how != 0 && r.frame == 3) {
        q.query(key, ReadState::ShownBefore);
      }
      return std::nullopt;
    };
    Stage r;
    r.go(s.f, mk, fake);
    if (how == 2) {
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
      continue;
    }
    EXPECT_TRUE(r.refused_with("RUNTIME_INPUT_IN_BAKED_SINK",
                               {how == 0 ? "G (node " : "K (node ", "depends on a runtime input", "frame "}))
        << messages(r.d);
  }
}

/// A Morph under `parent` between two unit squares at the root, its progress tweened over `iv`:
/// its bake is made after the step stage (step_bake_test's).
std::uint32_t morph_under(Package& s, std::uint32_t parent, std::uint32_t iv) {
  const auto from = s.path(0, unit_square()), to = s.path(0, unit_square());
  S::MorphT m;
  m.source = from;
  m.target = to;
  m.interval = iv;
  S::Path2DT path;
  path.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(path));
  const auto n = s.add(std::move(k), parent, "Morph");
  s.tween(n, P::MorphProgress, iv, constant({0}), constant({1}));
  return n;
}

TEST(ExternalStep, AReadOfABakeMadeAfterTheStageIsRefusedBeforeItsValue) {
  // A declared World read of a Morph (how 0); a query of the box of a group holding one (1); a
  // query of a StepTrail's box over X's track (2); a piece whose start reads a Morph (3); a piece
  // on a node under a group placed by a Morph (4: its node's reach, not its start's); a piece whose
  // start reads the StepTrail's box (5: its start's, which a node's reach leaves out).
  for (int how : {0, 1, 2, 3, 4, 5}) {
    SCOPED_TRACE(how);
    CutScene s;
    auto& p = s.f.s;
    const auto holder = p.group();
    const auto morph = morph_under(p, holder, s.f.span(0, 11));
    std::uint32_t trail = 0;
    if (how == 2 || how == 5) {
      S::StepTrailT st;
      st.track = s.f.track(s.x);
      S::Path2DT path;
      path.source.Set(std::move(st));
      S::NodeKindUnion k;
      k.Set(std::move(path));
      trail = p.add(std::move(k), 0, "TracedPath");
      p.base(trail, P::StrokeColor, constant({1, 1, 0}));
      p.base(trail, P::StrokeOpacity, constant({1}));
      p.base(trail, P::StrokeWidth, constant({0.04}));
    }
    const std::uint32_t rm = s.f.declare({morph, S::ReadChannel::World, P::Translation, 12, kWorldFrame});
    Marks mk(s.hb);
    if (how == 0) mk.reads[{s.f.track(s.y), 0}] = {{rm, ReadState::Shown}};
    if (how == 3) s.f.follow(s.y, s.f.read(rm));
    if (how == 4) {
      const auto placed = p.group();
      p.base(placed, P::Translation, expr({s.f.read(rm).id, p.b.constant(0).id, p.b.constant(0).id}));
      S::NodeKindUnion k;
      k.Set(S::TrackerT{});
      const auto w = p.add(std::move(k), placed, "W");
      p.base(w, P::Value, constant({0, 0}));
      s.f.piece(w, 1, 3);
    }
    if (how == 5)
      s.f.follow(s.y, s.f.read(s.f.declare({trail, S::ReadChannel::PointsBox, P::Translation, 0, kWorldFrame})));
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
      if (r.frame != 3) return std::nullopt;
      if (how == 1) q.query({holder, S::ReadChannel::PointsBox, P::Translation, 0, kWorldFrame}, ReadState::Shown);
      if (how == 2) q.query({trail, S::ReadChannel::PointsBox, P::Translation, 0, kWorldFrame}, ReadState::Shown);
      return std::nullopt;
    };
    Stage r;
    r.go(s.f, mk, fake);
    const std::vector<std::vector<std::string>> facts = {
        {"reaches a bake made after the step stage"}, {"reaches a bake made after the step stage"},
        {"the StepTrail"}, {"Y.value"}, {"the external StepClip on W", "reaches a bake made after the step stage"},
        {"the start of Y.value", "the StepTrail"}};
    EXPECT_TRUE(r.refused_with("BAKE_INPUT_UNAVAILABLE", facts[std::size_t(how)])) << messages(r.d);
    if (how >= 3) EXPECT_TRUE(fake.requests.empty());
  }
}

TEST(ExternalStep, AMarkedStartThatReachesAPieceThisCalloutWritesIsRefusedByName) {
  // X written over [0, 6]; Y, marked, starts at 2 with no predecessor from its base value, which
  // reads X: at frame 2 X's sample 2 is the builder's to write in that same callout.
  Ext f;
  const auto hb = f.tracker(0, "Heartbeat"), x = f.tracker(0, "X"), y = f.tracker(0, "Y");
  const auto rx = f.read_index(x);
  f.follow(y, f.read(rx));
  f.piece(hb, 0, 10);
  f.piece(x, 0, 6);
  f.piece(y, 2, 3);
  Fake fake;
  Stage r;
  r.go(f, Marks(hb), fake);
  EXPECT_TRUE(r.refused_with("STEP_EXTERNAL_REFUSED",
                             {"refusal 1 (a start", "the start of Y.value", "at frame 2", "reaches X.value"}))
      << messages(r.d);
  EXPECT_EQ(fake.requests.size(), 2u);  // frames 0 and 1
}

TEST(ExternalStep, AReadOfATieTheStateHoldsIsRefused) {
  // Two zero-length writes of G at 5 (0.2 and 0.6) under a tween that starts there from an
  // explicit value: no frame shows them, but the capture state at 5 holds both (how 0). The
  // shown state takes the tween (1).
  for (int how : {0, 1}) {
    SCOPED_TRACE(how);
    CutScene s;
    const auto g = s.f.tracker(0, "G");
    s.f.s.tween(g, P::Value, s.f.instant(5), constant({0.2, 0}), constant({0.2, 0}));
    s.f.s.tween(g, P::Value, s.f.instant(5), constant({0.6, 0}), constant({0.6, 0}));
    s.f.s.tween(g, P::Value, s.f.span(5, 3), constant({1, 0}), constant({2, 0}));
    const auto rg = s.f.read_index(g);
    Marks mk(s.hb);
    mk.reads[{s.f.track(s.x), 1}] = {{rg, how == 0 ? ReadState::Capture : ReadState::Shown}};
    Fake fake;
    Stage r;
    r.go(s.f, mk, fake);
    if (how == 1) {
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
      continue;
    }
    EXPECT_TRUE(r.refused_with("AMBIGUOUS_PREDECESSOR", {"G (node ", "in state capture at frame 5", "G.value",
                                                          "neither before the other"}))
        << messages(r.d);
  }
}

TEST(ExternalStep, TheHeartbeatIsAValueChainToTheScenesEnd) {
  // A heartbeat that stops short of the scene's end (how 0: another clip runs to frame 14); one
  // on another property (1, a plan edited as a compile defect would write it).
  for (int how : {0, 1}) {
    SCOPED_TRACE(how);
    CutScene s;
    if (how == 0) s.f.s.tween(s.y, P::Translation, s.f.span(0, 14), constant({0, 0, 0}), constant({1, 0, 0}));
    Fake fake;
    Stage r;
    r.go(s.f, Marks(s.hb), fake, [&](std::vector<ExternalClipPlan>& plan) {
      if (how == 1)
        for (ExternalClipPlan& x : plan)
          if (x.heartbeat) x.clip.property = P::Opacity;
    });
    const char* facts[] = {"ends at frame 11, not at the scene's end, frame 14", "is a heartbeat piece on opacity"};
    EXPECT_TRUE(r.refused_with("BUILD_INTERNAL", {facts[how]})) << messages(r.d);
    EXPECT_TRUE(fake.requests.empty());
  }
}

TEST(ExternalStep, AQueryOnAPlanOverTracedClipsWithNoReadGraphIsRefusedByName) {
  // A hand plan over traced clips in a package that declares no read builds no read graph: a
  // query of an undeclared read there is refused, not served from an empty one.
  Ext f;
  const auto hb = f.tracker(0, "Heartbeat"), g = f.tracker(0, "G"), q = f.tracker(0, "Q");
  f.s.tween(g, P::Value, f.span(0, 6), constant({0, 0}), constant({6, 0}));
  f.piece(hb, 0, 6);
  f.piece(q, 2, 2);
  ASSERT_TRUE(f.s.pkg->composition->reads.empty());
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery& qy) -> std::optional<StepReply> {
    if (r.frame == 3) qy.query({g, S::ReadChannel::Property, P::Value, 0, kWorldFrame}, ReadState::Shown);
    return std::nullopt;
  };
  Stage r;
  r.go(f, Marks(hb), fake);
  EXPECT_TRUE(r.refused_with("BUILD_INTERNAL", {"has no read graph to serve it from"})) << messages(r.d);
}

TEST(ExternalStep, Refusal6AKeyWrittenAtOneInstantIsAnEngineDefect) {
  CutScene s;
  Fake fake;
  Stage r;
  const std::uint32_t ty = s.f.track(s.y);
  r.go(s.f, Marks(s.hb), fake, [&](std::vector<ExternalClipPlan>& plan) {
    for (auto& x : plan)
      if (x.clip.track == ty) x.clip.f1 = x.clip.f0;
  });
  EXPECT_TRUE(r.refused_with("BUILD_INTERNAL", {"Y.value", "frame 2 only"})) << messages(r.d);
}

// ------------------------------------------------------------------ 8. replies

TEST(ExternalStep, AReplyThatDoesNotFitTheCalloutIsRefused) {
  for (int how : {0, 1, 2, 3}) {
    SCOPED_TRACE(how);
    CutScene s;
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery&) -> std::optional<StepReply> {
      if (r.frame != 2) return std::nullopt;
      StepReply x;
      for (const auto& d : r.due) x.values.push_back({d.heartbeat ? double(d.j) : 1.0, 0});
      if (how == 0) x.values.pop_back();                 // a key missing
      if (how == 1) x.values.push_back({1, 0});          // a key not due
      if (how == 2) x.values.back() = {1};               // a wrong count
      if (how == 3) x.values.front() = {double(r.due.front().j) + 1, 0};  // the heartbeat not (j, 0)
      return x;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    const char* fact = how == 0 ? "2 values for 3 due keys" : how == 1 ? "4 values for 3 due keys"
                       : how == 2                         ? "has 1 components, not 2"
                                                          : "the heartbeat's value is not (2, 0)";
    EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"frame 2", fact})) << messages(r.d);
  }
}

TEST(ExternalStep, AReplyOfAnUnknownKindIsRefused) {
  // A kind byte that names none of the three (off the wire, or a record's), with values that would
  // otherwise fit: refused, not read as writes.
  CutScene s;
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery&) -> std::optional<StepReply> {
    if (r.frame != 2) return std::nullopt;
    StepReply x;
    x.kind = StepReply::Kind(7);
    for (const StepRequest::Due& d : r.due) x.values.push_back({d.heartbeat ? double(d.j) : 1.0, 0});
    return x;
  };
  Stage r;
  r.go(s.f, Marks(s.hb), fake);
  EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"frame 2", "reply is of kind 7"})) << messages(r.d);
}

TEST(ExternalStep, ANonFiniteValueIsRefusedAtItsFrame) {
  // An infinite value; and two finite ones whose change overflows, which a mix cannot take.
  for (int how : {0, 1}) {
    SCOPED_TRACE(how);
    CutScene s;
    Fake fake;
    const std::uint32_t tx = s.f.track(s.x);
    fake.value = [&](const StepRequest& r, const StepRequest::Due& d) {
      if (d.track != tx) return 1.0;
      if (how == 0) return r.frame == 3 ? std::numeric_limits<double>::infinity() : 1.0;
      return r.frame == 2 ? 1e308 : r.frame == 3 ? -1e308 : 1.0;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    EXPECT_TRUE(r.refused_with("STEP_NOT_FINITE", {"X.value", "at frame 3 (step 3 of 5)",
                                                   how == 0 ? "component 0 is" : "the change between them overflows"}))
        << messages(r.d);
  }
}

TEST(ExternalStep, ANamedRefusalPassesThroughAndRebuildPublishesNothing) {
  for (int how : {0, 1, 2}) {
    SCOPED_TRACE(how);
    CutScene s;
    Fake fake;
    fake.answer = [&](const StepRequest& r, StepQuery&) -> std::optional<StepReply> {
      if (r.frame != 4) return std::nullopt;
      StepReply x;
      x.kind = how == 2 ? StepReply::Kind::Rebuild : StepReply::Kind::Refusal;
      x.code = how == 0 ? "BAKE_INPUT_UNAVAILABLE" : "NO_SUCH_CODE";
      x.text = "the builder's own words";
      x.moves = {1, 2, 3};
      return x;
    };
    Stage r;
    r.go(s.f, Marks(s.hb), fake);
    if (how == 0) EXPECT_TRUE(r.refused_with("BAKE_INPUT_UNAVAILABLE", {"the builder's own words"})) << messages(r.d);
    if (how == 1)
      EXPECT_TRUE(r.refused_with("STEP_REPLY_INVALID", {"unregistered code NO_SUCH_CODE", "frame 4"})) << messages(r.d);
    if (how == 2) {
      EXPECT_EQ(r.o.kind, ExternalOutcome::Kind::Rebuild);
      EXPECT_EQ(r.o.moves, (std::vector<std::uint8_t>{1, 2, 3}));
      EXPECT_TRUE(r.o.bakes.empty());
      EXPECT_TRUE(r.d.items().empty()) << messages(r.d);
    }
  }
}

// ------------------------------------------------------------------ 10. replay

/// Answers from a recorded run, checking each request equals the recorded one.
struct Replay final : StepCallout {
  const std::vector<StepRequest>* requests = nullptr;
  const std::vector<StepReply>* replies = nullptr;
  std::size_t at = 0;
  bool same = true;
  StepReply call(const StepRequest& r, StepQuery&) override {
    const StepRequest& w = (*requests)[at];
    same &= r.frame == w.frame && r.kind == w.kind && r.due.size() == w.due.size() && r.reads.size() == w.reads.size();
    for (std::size_t i = 0; same && i < r.due.size(); ++i) {
      same &= r.due[i].track == w.due[i].track && r.due[i].clip == w.due[i].clip && r.due[i].j == w.due[i].j &&
              r.due[i].start.size() == w.due[i].start.size();
      for (std::size_t c = 0; same && c < r.due[i].start.size(); ++c) same &= same_bits(r.due[i].start[c], w.due[i].start[c]);
    }
    for (std::size_t i = 0; same && i < r.reads.size(); ++i) same &= same_bits(r.reads[i].value, w.reads[i].value);
    return (*replies)[at++];
  }
};

TEST(ExternalStep, AReplayOfTheRecordedRepliesGivesTheSameBytes) {
  QueryScene w;
  w.tq = w.s.f.track(w.q);
  Marks m(w.s.hb);
  m.reads[{w.tq, 0}] = {{w.rg, ReadState::Left}, {w.rg, ReadState::ShownBefore}};
  Fake fake;
  Stage r;
  r.go(w.s.f, m, fake);
  ASSERT_EQ(r.o.kind, ExternalOutcome::Kind::Baked) << messages(r.d);
  Replay replay;
  replay.requests = &fake.requests;
  replay.replies = &fake.replies;
  Stage again;
  again.go(w.s.f, m, replay);
  ASSERT_EQ(again.o.kind, ExternalOutcome::Kind::Baked) << messages(again.d);
  EXPECT_TRUE(replay.same);
  EXPECT_EQ(replay.at, fake.requests.size());
  ASSERT_EQ(again.o.bakes.size(), r.o.bakes.size());
  for (std::size_t i = 0; i < r.o.bakes.size(); ++i) EXPECT_EQ(again.o.bakes[i].data, r.o.bakes[i].data);
}

// ------------------------------------------------------------------ the schema (StepClip.source, reads)

/// The validation stage's diagnostics for `f`'s package.
std::string validated(Ext& f) {
  if (!f.finished) f.finish();
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = f.s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (pb) ir::validate_stage(*pb, d);
  return messages(d);
}

/// A real external scene: a heartbeat [0, 5) [5, 10) and X split at the cut, X's second piece
/// declaring G's value left and shown before.
struct RealScene {
  Ext f;
  std::uint32_t hb = 0, x = 0, g = 0, rg = 0;
  RealScene() {
    hb = f.heartbeat();
    x = f.tracker(3, "X");
    g = f.tracker(0, "G");
    f.s.tween(g, P::Value, f.span(0, 10), constant({0, 0}), constant({10, 0}));
    rg = f.read_index(g);
    f.source_piece(hb, 0, 5, S::StepSource::Marked);
    f.source_piece(hb, 5, 5, S::StepSource::Marked);
    f.source_piece(x, 0, 5, S::StepSource::Marked);
    f.source_piece(x, 5, 3, S::StepSource::MarkedWithEntryCalls,
                   {S::ExternalRead(rg, S::ReadState::Left), S::ExternalRead(rg, S::ReadState::ShownBefore)});
  }
};

TEST(ExternalStepSchema, ARealPackagesPiecesFeedTheStage) {
  RealScene w;
  EXPECT_EQ(validated(w.f), "");
  auto b = before_steps(w.f);
  ASSERT_TRUE(b);
  EXPECT_TRUE(plan_steps(*b->container->package()).empty());
  const std::vector<ExternalClipPlan> plan = plan_external(*b->container->package());
  ASSERT_EQ(plan.size(), 4u);
  const std::uint32_t th = w.f.track(w.hb), tx = w.f.track(w.x);
  EXPECT_TRUE(plan[0].heartbeat && plan[0].marked && plan[0].clip.track == th && plan[0].clip.f1 == 5);
  EXPECT_TRUE(plan[1].heartbeat && plan[1].clip.f0 == 5 && plan[1].clip.f1 == 10);
  EXPECT_TRUE(!plan[2].heartbeat && plan[2].marked && !plan[2].entry_calls && plan[2].clip.track == tx);
  EXPECT_TRUE(plan[3].marked && plan[3].entry_calls && plan[3].clip.f0 == 5);
  using R = std::vector<std::pair<std::uint32_t, ReadState>>;
  EXPECT_EQ(plan[3].reads, (R{{w.rg, ReadState::Left}, {w.rg, ReadState::ShownBefore}}));
  // The stage runs on it, the evaluator never compiling a step for an external piece.
  auto e = stage_evaluator(*b);
  ASSERT_TRUE(e);
  Fake fake;
  ir::Diagnostics d;
  const ExternalOutcome o = run_external_steps(*e, plan, fake, d);
  ASSERT_EQ(o.kind, ExternalOutcome::Kind::Baked) << messages(d);
  EXPECT_EQ(o.bakes.size(), 4u);
  const StepRequest& at5 = fake.requests[6];
  ASSERT_EQ(at5.kind, Kind::Starting);
  ASSERT_EQ(at5.reads.size(), 2u);
  EXPECT_EQ(at5.reads[0].value, 5);  // G left at 5
  EXPECT_EQ(at5.reads[1].value, 4);  // G shown at 4
}

TEST(ExternalStepSchema, AQueryIsServedInAPackageThatDeclaresNoRead) {
  // Every read goes as a query: the evaluator holds the read graph for a package with none.
  Ext f;
  const auto hb = f.heartbeat();
  const auto g = f.tracker(0, "G"), q = f.tracker(0, "Q");
  f.s.tween(g, P::Value, f.span(0, 6), constant({0, 0}), constant({6, 0}));
  f.source_piece(hb, 0, 6, S::StepSource::Marked);
  f.source_piece(q, 2, 2, S::StepSource::External);
  ASSERT_TRUE(f.s.pkg->composition->reads.empty());
  EXPECT_EQ(validated(f), "");
  auto b = before_steps(f);
  ASSERT_TRUE(b);
  auto e = stage_evaluator(*b);
  ASSERT_TRUE(e);
  std::vector<double> got;
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery& qy) -> std::optional<StepReply> {
    if (r.frame == 3)
      got.push_back(qy.query({g, S::ReadChannel::Property, P::Value, 0, 0xFFFFFFFFu}, ReadState::Shown).value_or(-1));
    return std::nullopt;
  };
  ir::Diagnostics d;
  const ExternalOutcome o = run_external_steps(*e, plan_external(*b->container->package()), fake, d);
  ASSERT_EQ(o.kind, ExternalOutcome::Kind::Baked) << messages(d);
  EXPECT_EQ(got, std::vector<double>{3});
}

TEST(ExternalStepSchema, ASelectedReadCannotTakeTheUnpublishedZeroSampleThroughALiveInput) {
  Ext f;
  const auto hb = f.heartbeat(), input = f.tracker(11), proxy = f.tracker();
  f.follow(proxy, 2.0 * f.read(f.read_index(input)));
  f.source_piece(input, 0, 2, S::StepSource::Marked);
  f.source_piece(hb, 0, 2, S::StepSource::Marked);
  f.finish();
  auto b = before_steps(f);
  ASSERT_TRUE(b);
  auto e = stage_evaluator(*b);
  ASSERT_TRUE(e);
  Fake fake;
  fake.answer = [&](const StepRequest& r, StepQuery& q) -> std::optional<StepReply> {
    EXPECT_EQ(r.frame, 0);
    const ReadKey read{proxy, S::ReadChannel::Property, P::Value};
    EXPECT_EQ(q.query(read, ReadState::Capture), 22.0);
    // One start, (track 0, clip 0), no bindings.
    const std::vector<std::uint8_t> cut{1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    EXPECT_FALSE(q.query(read, "selected", cut));
    return std::nullopt;
  };
  ir::Diagnostics d;
  auto o = run_external_steps(*e, plan_external(*b->container->package()), fake, d);
  EXPECT_EQ(o.kind, ExternalOutcome::Kind::Refused);
  EXPECT_TRUE(o.bakes.empty());
  EXPECT_TRUE(d.contains("BAKE_ANIMATED_READ")) << messages(d);
  EXPECT_NE(messages(d).find("sample 0 is not published"), std::string::npos) << messages(d);
}

TEST(ExternalStepSchema, TheBuildWithNoBuilderRefusesAnExternalPiece) {
  RealScene w;
  w.f.finish();
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = w.f.s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
  EXPECT_FALSE(ir::bake_stage(*pb, d, 1));
  EXPECT_NE(messages(d).find("BAKE_INPUT_UNAVAILABLE"), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("no builder to call"), std::string::npos) << messages(d);
}

TEST(ExternalStepSchema, ValidationRefusesEachMalformedExternalForm) {
  struct Case {
    const char* name;
    std::function<void(RealScene&)> edit;
    const char* want;
  };
  auto clip0 = [](RealScene& w, std::uint32_t node, std::uint32_t c) -> S::StepClipT& {
    return *w.f.s.track(node, P::Value).clips[c]->content.AsStepClip();
  };
  const std::vector<Case> cases{
      {"a traced clip with reads",
       [&](RealScene& w) {
         const auto y = w.f.tracker(0, "Y");
         w.f.piece(y, 1, 2);
         clip0(w, y, 0).reads = {S::ExternalRead(w.rg, S::ReadState::Shown)};
       },
       "a traced StepClip declares no reads"},
      {"an external clip with a step",
       [&](RealScene& w) {
         clip0(w, w.x, 0).step = std::make_unique<S::ExprRefT>();
         clip0(w, w.x, 0).step->outputs = {w.f.s.b.param(1).id, w.f.s.b.param(2).id};
       },
       "an external StepClip has no step"},
      {"an unknown source", [&](RealScene& w) { clip0(w, w.x, 0).source = S::StepSource(9); }, "9, not a member of StepSource"},
      {"an unknown state",
       [&](RealScene& w) { clip0(w, w.x, 1).reads = {S::ExternalRead(w.rg, S::ReadState(7))}; },
       "7, not a member of ReadState"},
      {"two orders", [&](RealScene& w) { clip0(w, w.x, 0).order = 8; }, "every external StepClip is one group"},
      {"traced beside external",
       [&](RealScene& w) { w.f.piece(w.f.tracker(0, "Y"), 1, 2); },
       "an external StepClip beside a traced one"},
      {"a read past the reads",
       [&](RealScene& w) {  // the first index past them
         const auto past = std::uint32_t(w.f.s.pkg->composition->reads.size());
         clip0(w, w.x, 1).reads = {S::ExternalRead(past, S::ReadState::Left)};
       },
       "past its"},
      {"a captured read",
       [&](RealScene& w) {
         const auto rc = w.f.read_index(w.g, true);
         clip0(w, w.x, 1).reads = {S::ExternalRead(rc, S::ReadState::Left)};
       },
       "names a captured read"},
      {"reads out of order",
       [&](RealScene& w) {
         clip0(w, w.x, 1).reads = {S::ExternalRead(w.rg, S::ReadState::Shown), S::ExternalRead(w.rg, S::ReadState::Left)};
       },
       "is out of order or repeated"},
      {"a repeated read",
       [&](RealScene& w) {
         clip0(w, w.x, 1).reads = {S::ExternalRead(w.rg, S::ReadState::Left), S::ExternalRead(w.rg, S::ReadState::Left)};
       },
       "is out of order or repeated"},
      {"two heartbeats", [&](RealScene& w) { w.f.heartbeat(); }, "is a second heartbeat"},
      {"a heartbeat under a group",
       [&](RealScene& w) {
         S::NodeKindUnion k;
         k.Set(S::GroupT{});
         const auto g = w.f.s.add(std::move(k), 0, "Group");
         // Move the heartbeat's role to a new node under the group.
         w.f.s.pkg->composition->nodes[w.hb]->kind.AsTracker()->heartbeat = false;
         w.f.heartbeat(g);
       },
       "is not a child of a root"},
      {"a read of the heartbeat", [&](RealScene& w) { w.f.read_index(w.hb); }, "reads the heartbeat"},
      {"no heartbeat",
       [&](RealScene& w) { w.f.s.pkg->composition->nodes[w.hb]->kind.AsTracker()->heartbeat = false; },
       "an external StepClip in a scene with no heartbeat"},
      {"an unmarked heartbeat piece", [&](RealScene& w) { clip0(w, w.hb, 1).source = S::StepSource::External; },
       "the heartbeat's clip is not a marked external StepClip"},
      {"a heartbeat track off Value",
       [&](RealScene& w) {
         w.f.s.tween(w.hb, P::Translation, w.f.span(0, 2), constant({0, 0, 0}), constant({1, 0, 0}));
       },
       "its pieces are on its Value track"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    RealScene w;
    c.edit(w);
    const std::string got = validated(w.f);
    EXPECT_NE(got.find("PACKAGE_INVALID"), std::string::npos) << got;
    EXPECT_NE(got.find(c.want), std::string::npos) << got;
  }
  // A heartbeat with no external StepClip.
  Ext f;
  f.heartbeat();
  const std::string got = validated(f);
  EXPECT_NE(got.find("is a heartbeat in a scene with no external StepClip"), std::string::npos) << got;
}

TEST(ExternalStepSchema, AZeroLengthExternalClipIsRefusal6AtResolution) {
  // An external clip written at one frame is the compile's defect (refusal 6), named so at
  // resolution; a traced one keeps the author's diagnostic.
  for (const bool external : {true, false}) {
    SCOPED_TRACE(external);
    RealScene w;  // traced: a scene of its own, as no traced clip stands beside an external one
    Ext traced;
    Ext& f = external ? w.f : traced;
    const auto z = f.tracker(0, "Z");
    if (external)
      f.source_piece(z, 3, 0, S::StepSource::External);
    else
      f.s.step(z, P::Value, f.span(3, 0), {f.s.b.param(1).id, f.s.b.param(2).id});
    f.finish();
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = f.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb);
    const bool ok = ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d);
    EXPECT_FALSE(ok);
    const std::string got = messages(d);
    if (external) {
      EXPECT_NE(got.find("BUILD_INTERNAL"), std::string::npos) << got;
      EXPECT_NE(got.find("refusal 6"), std::string::npos) << got;
    } else {
      EXPECT_NE(got.find("solves to zero length: it takes no step"), std::string::npos) << got;
    }
  }
}

/// Main's check of the struct's padding: a StepClip with reads has one encoding, the C++ object
/// API's here and the Python builder's (python/palladion/ir/tests/test_external_read_bytes.py),
/// both against these bytes, its three padding bytes per ExternalRead zero.
constexpr const char* kStepClipWithReads =
    "100000000c0010000000080007000c000c0000000000000207000000040000000200000003000000020000000500000003000000";

TEST(ExternalStepSchema, AStepClipWithReadsHasOneEncoding) {
  S::StepClipT t;
  t.order = 7;
  t.source = S::StepSource::Marked;
  t.reads = {S::ExternalRead(3, S::ReadState::Shown), S::ExternalRead(5, S::ReadState::ShownBefore)};
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::StepClip::Pack(fbb, &t));
  std::string hex;
  for (std::size_t i = 0; i < fbb.GetSize(); ++i) {
    char b[3];
    std::snprintf(b, sizeof b, "%02x", fbb.GetBufferPointer()[i]);
    hex += b;
  }
  EXPECT_EQ(hex, kStepClipWithReads);
  // The padding: each ExternalRead is (read u32, state u8, 3 bytes) in the vector.
  const auto* root = flatbuffers::GetRoot<S::StepClip>(fbb.GetBufferPointer());
  ASSERT_TRUE(root->reads() && root->reads()->size() == 2);
  for (std::uint32_t i = 0; i < 2; ++i) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(root->reads()->Get(i));
    EXPECT_EQ(bytes[5], 0);
    EXPECT_EQ(bytes[6], 0);
    EXPECT_EQ(bytes[7], 0);
  }
}

}  // namespace
}  // namespace palladion::eval::test
