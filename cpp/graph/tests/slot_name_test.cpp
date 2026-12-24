// A slot asked for by its name (RecordContext::use, address, handle, names): what a callback is given, what is refused, and
// that a recording with a refused one is never submitted. On the trace device.
#include <gtest/gtest.h>

#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::Access;
constexpr Access R = Access::Read, W = Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute;
using Ask = std::function<void(RecordContext&, gpu::PassEncoder&)>;

enum Own : std::uint32_t { There, Gone, Unnamed };
enum In : std::uint32_t { Pair, Maybe };

/// A frame whose picture is t.asks: its pass "main" reads a product of two textures, a port that is absent, and two own
/// slots, one of which this frame has none of, and asks its context what `ask` asks.
struct Asks {
  World w;
  ResolvedPreset pr;
  Graph g;
  Planned p;
  std::unique_ptr<LocalResolver> res;
  InstanceContext ctx;
  Instantiated in;
  Ask ask;
  std::string error;
  std::optional<Refusal> refusal;

  explicit Asks(Ask a) : ask(std::move(a)) {
    const auto component = [](const char* name) {
      Component c;
      c.name = name;
      c.format = gpu::Format::RGBA16Float;
      c.usage = gpu::kTexSampled | gpu::kTexStorage;
      return c;
    };
    std::string e;
    EXPECT_TRUE(w.r.add_form({"t.pair", {component("a"), component("b")}, ""}, &e)) << e;
    NodeKind make;
    make.id = "t.make";
    make.stage = Stage::Frame;
    make.inputs = {port("in", display())};
    make.output = as_port(0);
    EXPECT_TRUE(w.r.add_kind(make, &e)) << e;
    add(w.r, impl("t.make", "t.make", "", PortForms{"t.pair", "", {}}, generic));
    line(w.r, "t.make", {"t.make"});
    NodeKind k;
    k.id = "t.asks";
    k.stage = Stage::Frame;
    k.inputs = {port("pair", display()), port("maybe", display())};
    k.inputs[Maybe].optional = true;
    k.output = as_port(0);
    EXPECT_TRUE(w.r.add_kind(k, &e)) << e;
    Implementation i = impl("t.asks", "t.asks", "", PortForms{"t.rgba16", "", {{"t.pair"}, {"t.rgba16"}}},
                            [](std::span<const NodeShape>, const PlanContext&) {
                              Fragment f;
                              f.slots = {bytes("there"), bytes("gone"), bytes("unnamed")};
                              f.passes = {pass("first", gpu::PassKind::Compute, {use(SlotRef::own(There), W, kC), use(SlotRef::own(Unnamed), W, kC)}),
                                          pass("main", gpu::PassKind::Compute,
                                               {use(SlotRef::input(Pair), R, kC), use(SlotRef::input(Maybe), R, kC), use(SlotRef::own(There), R, kC),
                                                use(SlotRef::own(Gone), W, kC), use(SlotRef::output(), W, kC)})};
                              return f;
                            });
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.slots = {256, 256, 256};
      s.absent = {Gone};
      return s;
    };
    i.exec.record = [this, plain = i.exec.record](RecordContext& c) {
      if (c.template_index == 0) return plain(c);
      gpu::PassEncoder* e = c.open();
      ASSERT_NE(e, nullptr);
      ask(c, *e);
      e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    add(w.r, std::move(i));
    line(w.r, "t.asks", {"t.asks"});
    pr = w.preset();
    GraphBuilder b(*w.snapshot());
    b.picture(b.add("t.asks", {}, {{Input::of(b.add("t.make", {}, {{Input::of(b.add("t.fill", den1()))}}))}, {Input::absent()}}));
    g = built(b.build());
    p = plan_of(g, pr, w.r);
    if (!p.plan) throw std::runtime_error(p.error);
    res = std::make_unique<LocalResolver>(w.td->device(), w.td->device().derivedBudget());
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    in = instantiate(ctx);
    if (!in.instance) throw std::runtime_error(in.error);
  }
  /// Records the frame's unit once; whether it was recorded. What is refused can't be submitted either.
  bool recorded() {
    gpu::Device& dev = w.td->device();
    const Unit& u = in.instance->units.at(0);
    const gpu::Admission adm = dev.admit(dev.frameBudget(), u.reservation);
    if (!adm.frame || !prepare(*in.instance, 0, *adm.frame, ctx, &error)) throw std::runtime_error(adm.what + error);
    const auto rec = dev.record(adm.frame, u.graph, u.bindings, u.labels);
    const bool ok = record(*in.instance, 0, *rec, dev, ctx, &error, &refusal);
    bool went = true;
    for (std::uint32_t s = 0; s < rec->segments(); ++s) {
      const gpu::SegmentRef ref{rec, s};
      went &= bool(dev.submit(std::span<const gpu::SegmentRef>(&ref, 1)));
    }
    EXPECT_EQ(went, ok) << "a refused recording is submitted, or a good one is not";
    w.td->completeAll();
    return ok;
  }
};

TEST(SlotName, GivesTheUseTheAddressAndTheHandleOfWhatThePassNames) {
  Asks f([](RecordContext& c, gpu::PassEncoder& e) {
    const SlotRef there = SlotRef::own(There), pair = SlotRef::input(Pair), out = SlotRef::output();
    EXPECT_TRUE(c.names(there) && c.names(pair) && c.names(out) && c.names(SlotRef::input(Maybe)) && c.names(SlotRef::own(Gone)));
    EXPECT_FALSE(c.names(SlotRef::own(Unnamed)) || c.names(SlotRef::output(Port::Ids)) || c.names(SlotRef::input(Pair, 1)));
    EXPECT_EQ(c.use(there), c.uses[2][0]);
    EXPECT_NE(c.address(e, there), 0u);
    EXPECT_EQ(c.address(e, there), e.address(c.uses[2][0]));
    EXPECT_NE(c.handle(e, out), 0u);
    EXPECT_EQ(c.handle(e, out), e.handle(c.uses[4][0]));
    ASSERT_EQ(c.uses[0].size(), 2u);
    for (std::uint32_t part : {0u, 1u}) {
      EXPECT_EQ(c.use(pair, {.part = part}), c.uses[0][part]);
      EXPECT_EQ(c.handle(e, pair, {.part = part}), e.handle(c.uses[0][part]));
    }
    for (const SlotRef& s : {SlotRef::own(Gone), SlotRef::input(Maybe)}) {
      EXPECT_EQ(c.use(s, {.may_be_missing = true}), RecordContext::kNoUse);
      EXPECT_EQ(c.address(e, s, {.may_be_missing = true}), 0u);
      EXPECT_EQ(c.handle(e, s, {.may_be_missing = true}), 0u);
    }
    EXPECT_EQ(c.address(e, there, {.may_be_missing = true}), e.address(c.uses[2][0]));
    EXPECT_EQ(c.refusal(), "");
  });
  EXPECT_TRUE(f.recorded()) << f.error;
}

TEST(SlotName, WhatThePassDoesNotNameOrDoesNotHaveFailsTheRecordingByName) {
  const struct {
    SlotRef slot;
    SlotAsk ask;
    const char* want;
  } rows[] = {
      {SlotRef::own(Unnamed), {}, "own slot 2 'unnamed', which its pass template does not name"},
      {SlotRef::own(Unnamed), {.may_be_missing = true}, "own slot 2 'unnamed', which its pass template does not name"},
      {SlotRef::own(7), {.may_be_missing = true}, "own slot 7, which its pass template does not name"},
      {SlotRef::output(Port::Ids), {}, "its ids output, which its pass template does not name"},
      {SlotRef::input(Pair, 1), {}, "input 0 (element 1), which its pass template does not name"},
      {SlotRef::input(Pair, SlotRef::kStep), {}, "input 0 (its step's element), which its pass template does not name"},
      {SlotRef::input(Pair, 0, 1, Port::Ids), {}, "input 0's ids (component 1), which its pass template does not name"},
      {SlotRef::own(Gone), {}, "own slot 1 'gone', which this frame has none of"},
      {SlotRef::input(Maybe), {}, "input 1, which this frame has none of"},
      {SlotRef::input(Pair), {}, "input 0, which is in 2 parts, and says not which"},
      {SlotRef::input(Pair), {.may_be_missing = true}, "input 0, which is in 2 parts, and says not which"},
      {SlotRef::input(Pair), {.may_be_missing = true, .part = 2}, "input 0, which is in 2 parts, and part 2 is past them"},
      {SlotRef::own(There), {.part = 1}, "own slot 0 'there', which is in 1 parts, and part 1 is past them"},
  };
  for (const auto& row : rows)
    for (const int by : {0, 1, 2}) {
      SCOPED_TRACE(std::string(row.want) + (by == 0 ? ": use" : by == 1 ? ": address" : ": handle"));
      Asks f([&](RecordContext& c, gpu::PassEncoder& e) {
        if (by == 0) EXPECT_EQ(c.use(row.slot, row.ask), RecordContext::kNoUse);
        else EXPECT_EQ(by == 1 ? c.address(e, row.slot, row.ask) : c.handle(e, row.slot, row.ask), 0u);
        (void)c.use(SlotRef::own(9));  // the first is told
        EXPECT_NE(c.address(e, SlotRef::own(There)), 0u) << "what it has is still given";
      });
      EXPECT_FALSE(f.recorded());
      EXPECT_NE(f.error.find(std::string("it asks for ") + row.want), std::string::npos) << f.error;
      EXPECT_NE(f.error.find("main"), std::string::npos) << f.error;
      ASSERT_TRUE(f.refusal);
      EXPECT_EQ(f.refusal->kind, Refusal::Kind::Defect);
      EXPECT_EQ(f.refusal->node, node_of(f.p, "t.asks"));
    }
}

// What a refused slot gives is no use of the pass, and the layer refuses it wherever a call takes one.
TEST(SlotName, ARefusedSlotsUseIsNoIndirectArgumentsAndNoPool) {
  for (const bool pool : {false, true}) {
    Asks f([&](RecordContext& c, gpu::PassEncoder& e) {
      const std::uint32_t none = c.use(SlotRef::own(Unnamed));
      if (pool) e.bump({.use = none, .capacity = 64, .maxRequest = 1, .maxThreads = 64});
      else e.dispatchIndirect(c.pipelines[0], nullptr, 0, none, 0);
    });
    EXPECT_FALSE(f.recorded());
    EXPECT_NE(f.error.find("own slot 2 'unnamed'"), std::string::npos) << f.error;
    EXPECT_NE(f.error.find(pool ? "bump: pass" : "dispatchIndirect: pass"), std::string::npos) << f.error;
    EXPECT_NE(f.error.find(pool ? "use 4294967295 is not one of the pass's" : "its arguments' use 4294967295 is not one of the pass's"), std::string::npos)
        << f.error;
  }
}

// The callbacks can be run without a recording, to read what they would be refused.
TEST(SlotName, ACallbacksRefusalsAreReadWithoutARecording) {
  Asks good([](RecordContext& c, gpu::PassEncoder& e) { (void)c.address(e, SlotRef::own(There)); });
  EXPECT_EQ(record_refusals(*good.in.instance, good.w.td->device()), std::vector<std::string>{});
  Asks bad([](RecordContext& c, gpu::PassEncoder& e) { (void)c.address(e, SlotRef::own(Unnamed)); });
  const auto all = record_refusals(*bad.in.instance, bad.w.td->device());
  ASSERT_EQ(all.size(), 1u);
  EXPECT_NE(all[0].find("main"), std::string::npos) << all[0];
  EXPECT_NE(all[0].find("own slot 2 'unnamed', which its pass template does not name"), std::string::npos) << all[0];
}

}  // namespace
}  // namespace palladion::graph::test
