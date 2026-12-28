// What lies where a slot says (Fragment::holds): every pass that reads the slot counts as a reader of that too, inside the
// fragment that says it and in every work that reads the product, and what a wrong declaration is told. On the trace device.
#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::Access;
constexpr Access R = Access::Read, W = Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute, kCopy = gpu::kStageCopy, kIndirect = gpu::kStageIndirect;

using Edit = std::function<void(Fragment&)>;

std::string all_completed(const std::vector<UnitOutcome>& out) {
  if (out.empty()) return "nothing ran";
  for (const UnitOutcome& u : out)
    for (const SegmentOutcome& o : u)
      if (!o.submitted || o.outcome != gpu::Outcome::Completed || o.verdict.retry) return "a segment did not complete";
  return "";
}

/// t.fill, then t.points, then t.follow, which is the picture, under an encode root.
///   t.points  "make" writes own slot `far`, "point" reads it and the input and writes the output's component `table`,
///             "rest" the other one, `flat`.
///   t.follow  "note" reads the product's table and writes own slot `table`; "between" writes own slot `other`; "last"
///             reads the two and writes the picture.
struct Follows : World {
  enum Points : std::uint32_t { Far };
  enum Follow : std::uint32_t { Table, Other };
  std::function<void(RecordContext&, gpu::PassEncoder&)> last;  // what t.follow's last pass asks of its context
  std::vector<std::uint32_t> absent;                            // of t.follow
  bool stored_input = false;                                    // what t.points reads is of a kind that is stored

  /// `published`: t.follow's fragment where its product is stored is another, with that edit.
  explicit Follows(Edit points, Edit follow = {}, Reuse reuse = Reuse::Frame, Edit published = {}) {
    std::string e;
    const auto component = [](const char* name) {
      Component c;
      c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = 16;
      return c;
    };
    if (!r.add_form({"t.led", {component("table"), component("flat")}, ""}, &e)) throw std::runtime_error(e);
    for (const char* id : {"t.points", "t.follow"}) {
      NodeKind k;
      k.id = id, k.stage = Stage::Frame, k.inputs = {port("in", display())}, k.output = as_port(0), k.reuse = reuse;
      if (!r.add_kind(std::move(k), &e)) throw std::runtime_error(e);
    }
    add(r, impl("t.points", "t.points", "", {"t.led", "", {}}, [points](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          f.slots = {bytes("far")};
          f.passes = {pass("make", gpu::PassKind::Compute, {use(SlotRef::own(Far), W, kC)}),
                      pass("point", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(Far), R, kC), use(SlotRef::output(Port::Main, 0), W, kC)}),
                      pass("rest", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, 1), W, kC)})};
          if (points) points(f);
          return f;
        }));
    line(r, "t.points", {"t.points"});
    const auto planned = [](const Edit& edit) {
      Fragment f;
      f.slots = {bytes("table"), bytes("other")};
      f.passes = {pass("note", gpu::PassKind::Compute, {use(SlotRef::input(0, 0, 0), R, kC), use(SlotRef::own(Table), W, kC)}),
                  pass("between", gpu::PassKind::Compute, {use(SlotRef::own(Other), W, kC)}),
                  pass("last", gpu::PassKind::Compute, {use(SlotRef::own(Table), R, kC | kIndirect), use(SlotRef::own(Other), R, kC), use(SlotRef::output(), W, kC)})};
      if (edit) edit(f);
      return f;
    };
    Implementation i = impl("t.follow", "t.follow", "", {"t.rgba16", "", {{"t.led"}}}, [=](std::span<const NodeShape>, const PlanContext&) { return planned(follow); });
    if (published) i.exec.plan_published = [=](std::span<const NodeShape>, const PlanContext&) { return planned(published); };
    i.exec.sizes = [this](const SizeContext& c) {
      Sizes s;
      s.slots.assign(c.fragment.slots.size(), 256);
      s.absent = absent;
      return s;
    };
    i.exec.record = [this, plain = i.exec.record](RecordContext& c) {
      if (c.tmpl.name != "last" || !last) return plain(c);
      if (gpu::PassEncoder* const e = c.open()) last(c, *e), e->dispatch(c.pipelines[0], nullptr, 0, 1), e->end();
    };
    add(r, std::move(i));
    line(r, "t.follow", {"t.follow"});
  }
  Graph graph() const {
    GraphBuilder b(*snapshot());
    NodeRef in = b.add("t.fill", den1());
    if (stored_input) in = b.add("t.tint_shared", tint(0.5f), {{Input::of(in)}});
    const NodeRef s = b.add("t.follow", {}, {{Input::of(b.add("t.points", {}, {{Input::of(in)}}))}});
    b.picture(s);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
    return built(b.build());
  }
};

struct Case {
  ResolvedPreset preset;
  Graph graph;
  Planned planned;
  InstanceContext ctx;
  Instantiated in;
  Case(const Follows& w, Resolver& res, bool reuse = false) : preset(w.preset()), graph(w.graph()), planned(plan_of(graph, preset, w.r)) {
    if (!planned.plan) throw std::runtime_error(planned.error);
    ctx = w.context(graph, planned.canonical, *planned.plan, preset, res);
    ctx.reuse_scratch = reuse;
    in = instantiate(ctx);
    if (!in.instance) throw std::runtime_error(in.error);
  }
};

/// The uses of a pass of the instance, by the slot's label without its node's number: its access and stages.
using Uses = std::map<std::string, std::pair<Access, std::uint32_t>>;
Uses uses_of(const Instance& in, const std::string& pass) {
  Uses out;
  for (const Unit& u : in.units)
    for (std::size_t p = 0; p < u.graph.passes.size(); ++p) {
      if (!u.labels.passes[p].ends_with("." + pass)) continue;
      for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
        const gpu::UseDecl& x = u.graph.uses[u.graph.passes[p].firstUse + k];
        std::string label = u.labels.slots[x.slot];
        const std::size_t at = label.find('#');
        label.erase(at, label.find('.', at) - at);
        out[label] = {x.access, x.stages};
      }
    }
  return out;
}
/// Whether one of them is of a slot of that name.
bool reads(const Uses& uses, const std::string& slot) {
  return std::ranges::any_of(uses, [&](const auto& u) { return u.first.starts_with(slot) && u.second == std::pair(R, kC); });
}

const Edit kPointsAtInput = [](Fragment& f) { f.holds = {{SlotRef::output(Port::Main, 0), {SlotRef::input(0)}}}; };
const Edit kPointsAtOwn = [](Fragment& f) { f.holds = {{SlotRef::output(Port::Main, 0), {SlotRef::own(Follows::Far)}}}; };

// ---- Inside the fragment -------------------------------------------------------------------------------------------------

// "last" reads the table in which "note" wrote where the product's `flat` lies: it reads that too, by its kernel and not by
// what sizes its dispatch, though its template doesn't name it.
TEST(Holds, WhoReadsAHolderReadsWhatItLeadsTo) {
  for (const bool said : {false, true}) {
    Follows w({}, [&](Fragment& f) {
      f.passes[0].uses.push_back(use(SlotRef::input(0, 0, 1), R, kC));
      if (said) f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, 1)}}};
    });
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res);
    const Uses last = uses_of(*c.in.instance, "last");
    EXPECT_EQ(last.size(), said ? 4u : 3u);
    EXPECT_EQ(last.at("t.follow.table"), std::pair(R, kC | kIndirect));
    EXPECT_EQ(reads(last, "t.points.t.led.flat"), said) << c.in.instance->print();
    EXPECT_EQ(c.planned.plan->print().find("holds own0: in0[0].1") != std::string::npos, said);
    EXPECT_FALSE(reads(uses_of(*c.in.instance, "between"), "t.points"));
  }
}

// It may ask for it by its name, and finds it past its own uses, whose places stand.
TEST(Holds, AReaderMayAskForWhatAHolderLeadsTo) {
  for (const bool said : {false, true}) {
    Follows w({}, [&](Fragment& f) {
      f.passes[0].uses.push_back(use(SlotRef::input(0, 0, 1), R, kC));
      if (said) f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, 1)}}};
    });
    bool asked = false;
    w.last = [&](RecordContext& c, gpu::PassEncoder& e) {
      asked = true;
      EXPECT_EQ(c.uses.size(), 3u);
      EXPECT_EQ(c.names(SlotRef::input(0, 0, 1)), said);
      EXPECT_EQ(c.use(SlotRef::input(0, 0, 1)), said ? 3u : RecordContext::kNoUse);
      EXPECT_EQ(c.address(e, SlotRef::input(0, 0, 1)) != 0, said);
    };
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res);
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*c.in.instance, c.ctx, &e);
    EXPECT_TRUE(asked);
    EXPECT_EQ(e.find("does not name") == std::string::npos, said) << e;
    if (said) EXPECT_EQ(all_completed(out), "") << e;
  }
}

// Over holders that lead to holders, by a kernel that copies addresses and by a copy.
TEST(Holds, WhatAHolderLeadsToMayLeadOn) {
  for (const gpu::PassKind kind : {gpu::PassKind::Compute, gpu::PassKind::Copy}) {
    const bool copy = kind == gpu::PassKind::Copy;
    const std::uint32_t at = copy ? kCopy : kC;
    Follows w({}, [&](Fragment& f) {
      f.slots.push_back(bytes("second"));
      f.passes[0].uses.push_back(use(SlotRef::input(0, 0, 1), R, kC));
      f.passes.insert(f.passes.begin() + 1, pass("again", kind, {use(SlotRef::own(Follows::Table), R, at), use(SlotRef::own(2), W, at)}));
      f.passes[3].uses[0] = use(SlotRef::own(2), R, kC);
      f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, 1)}},
                 {SlotRef::own(2), {copy ? SlotRef::input(0, 0, 1) : SlotRef::own(Follows::Table)}}};
    });
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res);
    const Uses last = uses_of(*c.in.instance, "last");
    EXPECT_TRUE(reads(last, "t.follow.second"));
    EXPECT_TRUE(reads(last, "t.points.t.led.flat"));
    EXPECT_EQ(reads(last, "t.follow.table"), !copy);
    EXPECT_EQ(uses_of(*c.in.instance, "again").size(), copy ? 2u : 3u) << "a copy follows nothing";
  }
}

TEST(Holds, HoldersThatLeadToOneAnotherEnd) {
  Follows w({}, [&](Fragment& f) {
    f.passes[0].uses.push_back(use(SlotRef::own(Follows::Other), W, kC));
    f.passes[1].uses[0].access = Access::ReadWrite;
    f.holds = {{SlotRef::own(Follows::Table), {SlotRef::own(Follows::Other)}}, {SlotRef::own(Follows::Other), {SlotRef::own(Follows::Table)}}};
    f.passes[1].uses.push_back(use(SlotRef::own(Follows::Table), R, kC));
  });
  FixedResolver res(w.td->device(), Answer::Keep);
  const Case c(w, res);
  EXPECT_EQ(uses_of(*c.in.instance, "between"), (Uses{{"t.follow.other", {Access::ReadWrite, kC}}, {"t.follow.table", {R, kC}}}));
}

// A frame that has none of the holder reads nothing through it; one that has none of the target finds it empty.
TEST(Holds, AFrameWithoutTheHolderOrTheTargetReadsNothingMore) {
  for (const std::uint32_t gone : {2u, 3u}) {
    Follows w({}, [&](Fragment& f) {
      f.slots.push_back(bytes("holder")), f.slots.push_back(bytes("target"));
      f.passes[0].uses.push_back(use(SlotRef::own(3), W, kC)), f.passes[0].uses.push_back(use(SlotRef::own(2), W, kC));
      f.passes[2].uses.push_back(use(SlotRef::own(2), R, kC));
      f.holds = {{SlotRef::own(2), {SlotRef::own(3)}}};
    });
    w.absent = {gone};
    w.last = [&](RecordContext& c, gpu::PassEncoder&) {
      EXPECT_TRUE(c.names(SlotRef::own(3)));
      EXPECT_EQ(c.use(SlotRef::own(3), {.may_be_missing = true}), RecordContext::kNoUse);
    };
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res);
    const Uses last = uses_of(*c.in.instance, "last");
    EXPECT_EQ(last.contains("t.follow.holder"), gone != 2);
    EXPECT_FALSE(last.contains("t.follow.target"));
    Runner run(*w.td);
    std::string e;
    EXPECT_EQ(all_completed(run.run(*c.in.instance, c.ctx, &e)), "") << e;
  }
}

// Nor does a pass that says it follows nothing: of its fragment's own holder, or of another work's product.
TEST(Holds, APassThatFollowsNothingReadsNothingMore) {
  for (const bool said : {false, true}) {
    Follows w(kPointsAtInput, [&](Fragment& f) {
      f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, 0)}}};
      f.passes[0].uses[0].unfollowed = f.passes[2].uses[0].unfollowed = said;
    });
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res);
    EXPECT_EQ(reads(uses_of(*c.in.instance, "note"), "t.fill."), !said);
    EXPECT_EQ(reads(uses_of(*c.in.instance, "last"), "t.points."), !said);
    EXPECT_EQ(c.planned.plan->print().find("own0:R@65/unfollowed") != std::string::npos, said);
  }
}

// A pass that says it writes a slot, and reads nothing of it, is taken at its word.
TEST(Holds, APassesOwnWriteOfATargetStands) {
  Follows w({}, [&](Fragment& f) {
    f.slots.push_back(bytes("round"));
    f.passes[0].uses.push_back(use(SlotRef::own(2), W, kC));
    f.passes[2].uses.push_back(use(SlotRef::own(2), W, kC));
    f.holds = {{SlotRef::own(Follows::Table), {SlotRef::own(2)}}};
  });
  FixedResolver res(w.td->device(), Answer::Keep);
  const Case c(w, res);
  EXPECT_EQ(uses_of(*c.in.instance, "last").at("t.follow.round"), std::pair(W, kC));
}

// ---- In other works --------------------------------------------------------------------------------------------------------

// The holder is the product's table. Who reads that component, and no other, reads what lies there: an input of who made it,
// or its scratch; and so does who reads a slot that holds the table.
TEST(Holds, WhoReadsAProductThatHoldsReadsWhatItLeadsTo) {
  for (const bool input : {false, true})
    for (const std::uint32_t read : {0u, 1u}) {
      SCOPED_TRACE(std::string(input ? "an input" : "scratch") + ", by component " + std::to_string(read));
      Follows w(input ? kPointsAtInput : kPointsAtOwn, [&](Fragment& f) {
        f.passes[0].uses[0] = use(SlotRef::input(0, 0, read), R, kC);
        f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, read)}}};
      });
      FixedResolver res(w.td->device(), Answer::Keep);
      const Case c(w, res);
      const std::string there = input ? "t.fill." : "t.points.far";
      for (const char* pass : {"note", "last"}) EXPECT_EQ(reads(uses_of(*c.in.instance, pass), there), read == 0) << pass;
      EXPECT_FALSE(reads(uses_of(*c.in.instance, "between"), there));
      Runner run(*w.td);
      std::string e;
      EXPECT_EQ(all_completed(run.run(*c.in.instance, c.ctx, &e)), "") << e;
    }
}

// Such a use comes after all that the pass names, whose places its callback knows.
TEST(Holds, WhatAProductLeadsToComesAfterThePassesOwn) {
  Follows w(kPointsAtInput, [](Fragment& f) { f.passes[0].uses.push_back(use(SlotRef::own(Follows::Other), W, kC)); });
  FixedResolver res(w.td->device(), Answer::Keep);
  const Case c(w, res);
  std::size_t seen = 0;
  for (const Unit& u : c.in.instance->units)
    for (std::size_t p = 0; p < u.graph.passes.size(); ++p) {
      if (!u.labels.passes[p].ends_with(".note")) continue;
      ASSERT_EQ(u.graph.passes[p].useCount, 4u);
      const auto name = [&](std::uint32_t k) { return u.labels.slots[u.graph.uses[u.graph.passes[p].firstUse + k].slot]; };
      EXPECT_TRUE(name(2).ends_with(".other")) << name(2);
      EXPECT_TRUE(name(3).starts_with("t.fill")) << name(3);
      ++seen;
    }
  EXPECT_EQ(seen, 1u);
}

// So the memory of what lies there goes to no other slot until the last who follows is done. t.follow writes slots like `far`,
// one of which takes its memory without the declaration, while "last" still reads through the table.
TEST(Holds, ItsMemoryIsItsOwnUntilTheLastWhoFollows) {
  for (const bool said : {false, true}) {
    Follows w([&](Fragment& f) {
      f.slots[0].lifetime_local = true;
      if (said) kPointsAtOwn(f);
    }, [&](Fragment& f) {
      f.slots[1].lifetime_local = true;
      if (said) f.holds = {{SlotRef::own(Follows::Table), {SlotRef::input(0, 0, 0)}}};
    });
    FixedResolver res(w.td->device(), Answer::Keep);
    const Case c(w, res, true);
    const Unit& u = c.in.instance->units.back();
    const std::int64_t far = slot_of(u, "t.points#1.far");
    ASSERT_GE(far, 0);
    EXPECT_EQ(u.labels.slots[std::size_t(far)].find(" | t.follow#2.") != std::string::npos, !said) << c.in.instance->print();
  }
}

// ---- Stored, and carried ------------------------------------------------------------------------------------------------------

// A stored product may hold where products lie. It is asked for after them, as over them, and kept where one is.
TEST(Holds, AStoredHolderIsStoredOverProducts) {
  Follows w(kPointsAtInput, {}, Reuse::Shared);
  w.stored_input = true;
  for (const bool kept : {false, true}) {
    FixedResolver res(w.td->device(), Answer::Publish);
    const auto is = [](const ProductRequest& r, const char* form) { return r.label.starts_with(std::string(form) + "@"); };
    res.by = [&](const ProductRequest& r) { return kept && r.label.starts_with("t.rgba16@1") ? Answer::Keep : Answer::Publish; };
    const Case c(w, res);
    const auto led = std::ranges::find_if(res.asked, [&](const auto& r) { return is(r, "t.led"); });
    const ProductAnswer& a = c.in.instance->answers[*c.planned.plan->nodes[node_of(c.planned, "t.points")].main];
    EXPECT_EQ(a.names_private, kept);
    EXPECT_EQ(led == res.asked.end(), kept);
    if (led == res.asked.end()) continue;
    ASSERT_EQ(led->names.size(), 1u);
    const auto fill = std::find_if(res.asked.begin(), led, [&](const auto& r) { return res.find(r.key) == led->names[0]; });
    EXPECT_NE(fill, led) << "asked for before it";
    EXPECT_TRUE(reads(uses_of(*c.in.instance, "note"), "t.tint_shared."));
  }
}

// One that holds the scratch of who made it can't be stored, whoever would store it.
TEST(Holds, AStoredHolderOfScratchIsRefused) {
  Follows w(kPointsAtOwn, {}, Reuse::Shared);
  const Planned p = plan_of(w.graph(), w.preset(), w.r);
  defect_at(p, node_of(p, "t.points"), "t.points");
  EXPECT_NE(p.error.find("(t.points), implementation 't.points': its main output (component 0) is stored for others to read, and it holds where own slot 0 "
                         "'far' lies (Fragment::holds), which is gone with the unit that makes it"),
            std::string::npos)
      << p.error;
}

// A retry carries no holder over: what lies where it says may be made again elsewhere.
TEST(Holds, ARetryCarriesNoHolder) {
  for (const bool said : {false, true}) {
    ExecOptions o;
    o.wrap = [&](const std::string& id, Executable& x) {
      if (id != "t.tint" || !said) return;
      x.plan = [plan = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = plan(s, c);
        f.holds = {{SlotRef::output(), {SlotRef::input(0)}}};
        return f;
      };
    };
    World w(false, gpu::DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Graph g = three_segments(*w.snapshot());
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& u = in.instance->units[0];
    const JudgedSegment& second = u.judged.at(1).segment == 1 ? u.judged[1] : u.judged[0];
    Runner run(*w.td);
    run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
      if (seg == 1) run.words(rec, second.readbacks[0], gpu::BumpCounterWords{1024, 256, 500, 0});  // an overflowed pool's header
    };
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
    ASSERT_EQ(out.size(), 1u) << e;
    const Instantiated rt = retry(*in.instance, out, ctx);
    ASSERT_TRUE(rt.instance) << rt.error;
    const auto tint = [](const std::string& l) { return l.starts_with("t.tint#"); };
    const Unit& r = rt.instance->units[0];
    EXPECT_EQ(std::ranges::any_of(carried(r), tint), !said);
    EXPECT_EQ(std::ranges::any_of(r.labels.passes, tint), said);
    run.before = nullptr;
    EXPECT_EQ(all_completed(run.run(*rt.instance, ctx, &e)), "") << e;
  }
}

// ---- What is refused ------------------------------------------------------------------------------------------------------------

TEST(Holds, AWrongDeclarationIsRefusedByName) {
  const auto holds = [](SlotRef holder, SlotRef target) { return [=](Fragment& f) { f.holds = {{holder, {target}}}; }; };
  const SlotRef table = SlotRef::own(Follows::Table), other = SlotRef::own(Follows::Other), in = SlotRef::input(0, 0, 0);
  const struct {
    Edit edit;
    std::string want;
  } cases[] = {
      {holds(in, table), "it says what input 0 (component 0) holds (Fragment::holds), which who makes it says"},
      {holds(SlotRef::own(9), in), "a holder (Fragment::holds) names own slot 9"},
      {holds(table, SlotRef::input(4)), "holder own slot 0 'table' (Fragment::holds) names input port 4"},
      {holds(table, table), "holder own slot 0 'table' (Fragment::holds) is its own target"},
      {holds(table, other), "holder own slot 0 'table' (Fragment::holds) has the target own slot 1 'other', which no pass that writes it names ('note' does not)"},
      {holds(table, SlotRef::input(0, 0, 1)), "has the target input 0 (component 1), which no pass that writes it names"},
      {holds(table, SlotRef::input(0)), "has the target input 0, which no pass that writes it names"},
      {holds(table, SlotRef::input(0, SlotRef::kStep, 0)), "names the step's element of an input, input 0 (its step's element) (component 0): each is named by its number"},
      {[&](Fragment& f) {
         f.slots.push_back(bytes("spare", gpu::Memory::Stream));
         f.passes[2].uses.push_back(use(SlotRef::own(2), R, kC));
         f.holds = {{SlotRef::own(2), {other}}};
       },
       "holder own slot 2 'spare' (Fragment::holds) is written by no pass of the fragment"},
  };
  for (const auto& x : cases) {
    Follows w({}, x.edit);
    const Planned p = plan_of(w.graph(), w.preset(), w.r);
    defect_at(p, node_of(p, "t.follow"), x.want);
    EXPECT_NE(p.error.find("(t.follow), implementation 't.follow': "), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(x.want), std::string::npos) << p.error;
  }
}

// What is copied from a holder leads to the same, which is said of the copy: of the fragment's own, and of an input.
TEST(Holds, ACopyOfAHolderSaysTheSame) {
  const auto copied = [](bool input, int said) {  // said: 0 nothing, 1 the targets, 2 the copied one, 3 that nobody follows it
    return [=](Fragment& f) {
      const SlotRef table = SlotRef::own(Follows::Table), copy = SlotRef::own(Follows::Other + 1), in = SlotRef::input(0, 0, 0);
      const SlotRef from = input ? in : table;
      f.slots.push_back(bytes("copy"));
      PassTemplate p = pass("copy", gpu::PassKind::Copy, {use(from, R, kCopy), use(copy, W, kCopy)});
      p.uses[0].unfollowed = said == 3;
      f.passes.insert(f.passes.begin() + 1, std::move(p));
      f.passes.back().uses.push_back(use(copy, R, kC));
      if (!input) f.holds = {{table, {in}}};
      if (said == 1 || said == 2) f.holds.push_back({copy, {said == 1 ? in : from}});
    };
  };
  for (const bool input : {false, true})
    for (const int said : {0, 1, 2, 3}) {
      Follows w(kPointsAtInput, copied(input, said));
      const Planned p = plan_of(w.graph(), w.preset(), w.r);
      if (said) {
        EXPECT_TRUE(p.plan) << input << said << ": " << p.error;
        continue;
      }
      const std::string want = input ? "pass 'copy' copies input 0 (component 0), which holds where others lie (Fragment::holds), to own slot 2 'copy', which isn't said to hold it"
                                     : "holder own slot 0 'table' (Fragment::holds) is copied by pass 'copy' to own slot 2 'copy', which isn't said to hold input 0 (component 0) too";
      defect_at(p, node_of(p, "t.follow"), want);
      EXPECT_NE(p.error.find(want), std::string::npos) << p.error;
    }
  // Nor in the fragment that a stored product is made by.
  Follows w(kPointsAtInput, {}, Reuse::Shared, copied(true, 0));
  w.stored_input = true;
  const Planned p = plan_of(w.graph(), w.preset(), w.r);
  defect_at(p, node_of(p, "t.follow"), "pass 'copy' copies input 0 (component 0), which holds where others lie (Fragment::holds), to own slot 2 'copy', which isn't said to hold it");
}

TEST(Holds, ThePassThatFillsAHolderSaysWhatItLeadsTo) {
  using enum gpu::Access;
  Fragment f;
  f.slots = {{"table"}, {"row", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"list"}};
  PassTemplate fill{"fill"};
  fill.uses = {{SlotRef::own(1), Read, gpu::kStageCompute}, {SlotRef::own(0), ReadWrite, gpu::kStageCompute}, {SlotRef::own(2), Write, gpu::kStageCompute},
               {SlotRef::input(0, 0, 1), Read, gpu::kStageCompute}, {SlotRef::input(0, 0, 1), Read, gpu::kStageCompute}};
  hold(f, SlotRef::own(0), fill);  // all but itself and what is Stream, each once
  EXPECT_EQ(f.holds, (std::vector<Holding>{{SlotRef::own(0), {SlotRef::own(2), SlotRef::input(0, 0, 1)}}}));
  fill.uses.resize(2);
  f.holds.clear(), hold(f, SlotRef::own(0), fill);
  EXPECT_TRUE(f.holds.empty());
}

// A fragment that says nothing is planned as if there were nothing to say.
TEST(Holds, AFragmentThatSaysNothingHasNothingAdded) {
  Follows w({});
  const Planned p = plan_of(w.graph(), w.preset(), w.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_EQ(p.plan->print().find("holds"), std::string::npos);
  for (const PlanProduct& q : p.plan->products) EXPECT_TRUE(q.holds.empty());
  for (const PlanNode& n : p.plan->nodes)
    for (const Fragment& f : n.fragments)
      for (const PassTemplate& t : f.passes) EXPECT_TRUE(t.through.empty());
}

}  // namespace
}  // namespace palladion::graph::test
