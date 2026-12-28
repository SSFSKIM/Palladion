// An instance of chosen products alone (InstanceContext::only): what it makes, asks and leaves out, against the frame's
// own instance, and its retry. On the trace device.
#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "palladion/graph/key.h"
#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::DeviceClass;
using Products = std::vector<std::uint32_t>;
constexpr DeviceClass kBoth[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};

/// A frame that reads what other frames read too, all from one fill. "a" is a t.tint_shared; "b" a t.pool_shared of a
/// t.pool of a's, the frame's own; "c" a t.pool_shared of a t.tint; "e" a t.ids_shared, which a fused form elides under
/// the t.ids_offset over it where it isn't published; "d" a t.pool_shared of that. The picture mixes b, c and d, under an
/// encoder's surface and an ids root on the t.ids_offset.
struct Frame {
  World w;
  ResolvedPreset pr = w.preset();
  Graph g;
  Planned p;
  LocalResolver res{w.td->device(), w.td->device().derivedBudget()};
  InstanceContext ctx;
  std::uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;  // products of the plan
  std::vector<ProductRequest> asked;                // each question to the resolver
  std::set<ir::Hash> keep;                          // answered Keep

  static ExecOptions options() {
    ExecOptions o;
    o.fused_ids = true;
    return o;
  }
  explicit Frame(DeviceClass cls = DeviceClass::VulkanCore) : w(false, cls, options(), false) {  // the graph's own reuse is measured
    GraphBuilder x(*w.snapshot());
    const NodeRef f = x.add("t.fill", den1());
    const NodeRef na = x.add("t.tint_shared", tint(0.1f), {{Input::of(f)}});
    const NodeRef nb = x.add("t.pool_shared", seed(1), {{Input::of(x.add("t.pool", seed(7), {{Input::of(na)}}))}});
    const NodeRef nc = x.add("t.pool_shared", seed(2), {{Input::of(x.add("t.tint", tint(0.4f), {{Input::of(f)}}))}});
    const NodeRef offset = x.add("t.ids_offset", amount(0.5f), {{Input::of(x.add("t.ids_shared", tint(0.6f), {{Input::of(f)}}))}});
    const NodeRef nd = x.add("t.pool_shared", seed(3), {{Input::of(offset)}});
    const NodeRef picture = x.add("t.mix", {}, {{Input::of(x.add("t.mix", {}, {{Input::of(nb)}, {Input::of(nc)}}))}, {Input::of(nd)}});
    x.picture(picture);
    x.root(RootKind::Output, x.add("t.encode_surface", {}, {{Input::of(picture)}}));
    x.root(RootKind::Ids, offset);
    g = built(x.build());
    p = plan_of(g, pr, w.r);
    if (!p.plan) throw std::runtime_error(p.error);
    a = q("t.tint_shared"), e = q("t.ids_shared");
    b = q("t.pool_shared", 1), c = q("t.pool_shared", 2), d = q("t.pool_shared", 3);
    ctx = w.context(g, p.canonical, *p.plan, pr, res);
    res.own_unit = [](const ProductRequest&) { return false; };
    res.policy = [this](const ProductRequest& r) { return keep.contains(r.key) ? Answer::Keep : Answer::Publish; };
  }
  std::uint32_t q(const std::string& kind, std::uint32_t seeded = 0) const {
    for (std::uint32_t v = 0; v < p.plan->nodes.size(); ++v) {
      const Node& n = g.nodes()[p.canonical.graph_node[v]];
      if (p.plan->nodes[v].shape.kind == kind && (!seeded || n.params[0].u == seeded)) return *p.plan->nodes[v].main;
    }
    throw std::runtime_error("no " + kind);
  }
  ir::Hash key(std::uint32_t q) const {
    const PlanProduct& x = p.plan->products[q];
    return product_key(g.nodes()[p.canonical.graph_node[x.node]].hash, x.port, pr.key, ctx.render_epoch,
                       stored_layout(x.form, pr.tuning("slot_bytes_limit").value_or(0)));
  }
  Instantiated make(Products only) {
    ctx.only = std::move(only);
    Watch watch(*this);
    ctx.resolver = &watch;
    Instantiated in = instantiate(ctx);
    ctx.resolver = &res;
    return in;
  }
  Instantiated again(const Instance& prev, const std::vector<UnitOutcome>& out) {
    Watch watch(*this);
    ctx.resolver = &watch;
    Instantiated in = retry(prev, out, ctx);
    ctx.resolver = &res;
    return in;
  }
  bool stored(std::uint32_t q) const {
    const auto x = res.find(key(q));
    return x && x->state() == gpu::ProductState::Complete;
  }

 private:
  struct Watch final : Resolver {
    explicit Watch(Frame& f) : f(f) { f.asked.clear(); }
    Resolution resolve(const ProductRequest& r) override {
      f.asked.push_back(r);
      return f.res.resolve(r);
    }
    Frame& f;
  };
};

std::vector<UnitOutcome> ran(Frame& f, const Instance& in, Runner& run) {
  std::string e;
  const std::vector<UnitOutcome> out = run.run(in, f.ctx, &e);
  EXPECT_EQ(out.size(), in.units.size()) << e;
  EXPECT_EQ(f.w.td->device().errorCount(), 0u);
  return out;
}
bool all_completed(const std::vector<UnitOutcome>& out) {
  return std::ranges::none_of(out, [](const UnitOutcome& u) { return cutoff(u).has_value(); });
}
/// The kinds of a unit's works, sorted ("fused" for a match's).
std::vector<std::string> kinds(const Instance& in, const Plan& p, const Unit& u) {
  std::vector<std::string> out;
  for (std::uint32_t w : u.works) out.push_back(in.works[w].chain >= 0 ? "fused" : p.nodes[in.works[w].node].shape.kind);
  std::ranges::sort(out);
  return out;
}
Products sorted(Products v) {
  std::ranges::sort(v);
  return v;
}

/// Overflows the judged segment of `node`'s pool once.
void overflow(Runner& run, const Instance& in, std::uint32_t node) {
  run.before = [&run, &in, node, once = true](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) mutable {
    for (const JudgedSegment& j : in.units[ui].judged) {
      if (!once || j.segment != seg || in.works[j.work].node != node) continue;
      once = false;
      gpu::BumpCounterWords over;
      over.used = 1024, over.capacity = 256;
      run.words(rec, j.readbacks[0], over);
    }
  };
}

// ---- What it makes ----------------------------------------------------------------------------------------------------

// Three products and what they are made from, in one unit with one verdict: under the keys the frame's own instance asks
// for, by the passes it makes them with, sharing one unit's scratch. Neither the picture nor a root nor ids are made, and
// no surface is needed. The frame then finds them in the store and makes none of it.
TEST(Only, APackIsOneUnitThatMakesWhatTheFrameWouldUnderItsKeys) {
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    Frame f(cls);
    const Instantiated none = f.make({});
    EXPECT_FALSE(none.instance) << "the frame needs its surface";
    f.ctx.surfaces = f.w.td->surfaces(gpu::Format::RGBA8Unorm, f.w.width, f.w.height, 1);
    const Instantiated whole = f.make({});
    ASSERT_TRUE(whole.instance) << whole.error;
    EXPECT_FALSE(whole.instance->only);
    EXPECT_EQ(whole.instance->print().find("alone"), std::string::npos);
    std::map<ir::Hash, ProductRequest> frame;
    for (const ProductRequest& r : f.asked) frame.emplace(r.key, r);
    EXPECT_EQ(frame.size(), 5u);
    f.res.forget();

    f.ctx.surfaces.clear();
    const Instantiated in = f.make({f.d, f.b, f.c, f.b});
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(), 1u);
    const Unit& u = in.instance->units[0];
    EXPECT_EQ(u.kind, Unit::Kind::Frame);
    EXPECT_EQ(u.graph.segments.size(), 1u);
    EXPECT_EQ(u.products, sorted({f.a, f.b, f.c, f.d, f.e}));
    EXPECT_EQ(kinds(*in.instance, *f.p.plan, u),
              (std::vector<std::string>{"t.fill", "t.ids_offset", "t.ids_shared", "t.pool", "t.pool_shared", "t.pool_shared",
                                        "t.pool_shared", "t.tint", "t.tint_shared"}));
    for (std::uint32_t x : u.works) EXPECT_FALSE(in.instance->works[x].ids || in.instance->works[x].shadow);
    EXPECT_EQ(check_unit(u, cls), "");
    EXPECT_EQ(f.asked.size(), 5u);
    for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(f.asked[k].key, f.key(Products{f.d, f.b, f.c}[k])) << "named ones first";
    for (const ProductRequest& r : f.asked) {
      ASSERT_TRUE(frame.contains(r.key)) << r.label;
      EXPECT_TRUE(std::ranges::equal(r.components, frame.at(r.key).components, [](const gpu::ComponentDesc& a, const gpu::ComponentDesc& b) {
        return a.kind == b.kind && a.bytes == b.bytes && a.texture == b.texture;
      })) << r.label;
      EXPECT_EQ(r.split, frame.at(r.key).split) << r.label;
    }
    // Each pass as the frame's own instance has it, but for the slots' numbers: its uses, chunk and estimate.
    const Unit& own = whole.instance->units.back();
    const auto sites = [](const Unit& u) {
      std::map<std::string, std::vector<std::string>> out;
      for (std::size_t p = 0; p < u.passes.size(); ++p) {
        std::vector<std::string>& uses = out[u.labels.passes[p]];
        for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
          const gpu::UseDecl& x = u.graph.uses[u.graph.passes[p].firstUse + k];
          uses.push_back(std::to_string(int(x.access)) + "/" + std::to_string(x.stages));
        }
        uses.push_back(std::to_string(u.passes[p].estimate_ps));
      }
      return out;
    };
    const auto all = sites(own);
    for (const auto& [label, uses] : sites(u)) {
      if (label.find("t.ids_") != std::string::npos) continue;  // the frame's own writes ids there
      ASSERT_TRUE(all.contains(label)) << label;
      EXPECT_EQ(all.at(label), uses) << label;
    }
    // The pools of works that need not live at once are one slot.
    f.ctx.reuse_scratch = false;
    const Instantiated apart = f.make({f.b, f.c, f.d});
    ASSERT_TRUE(apart.instance) << apart.error;
    EXPECT_LT(u.reservation.scratch, apart.instance->units[0].reservation.scratch);
    f.ctx.reuse_scratch = true;

    Runner run(*f.w.td);
    EXPECT_TRUE(all_completed(ran(f, *in.instance, run)));
    run.release();
    for (std::uint32_t q : {f.a, f.b, f.c, f.d, f.e}) EXPECT_TRUE(f.stored(q));
    f.ctx.surfaces = f.w.td->surfaces(gpu::Format::RGBA8Unorm, f.w.width, f.w.height, 1);
    const Instantiated reads = f.make({});
    ASSERT_TRUE(reads.instance) << reads.error;
    ASSERT_EQ(reads.instance->units.size(), 1u);
    for (std::uint32_t q : {f.b, f.c, f.d}) EXPECT_EQ(reads.instance->answers[q].answer, Answer::Read);
    EXPECT_TRUE(reads.instance->units[0].products.empty());
    EXPECT_TRUE(all_completed(ran(f, *reads.instance, run)));
    run.release();
  }
}

// What is named is never asked for as elidable, by whichever way it is come to; what is not named is, where a match under
// a named one can elide it.
TEST(Only, ANamedProductIsNotAskedForAsElidable) {
  Frame f;
  const auto elidable = [&](Products only) {
    EXPECT_TRUE(f.make(std::move(only)).instance);
    f.res.forget();
    for (const ProductRequest& r : f.asked)
      if (r.key == f.key(f.e)) return r.elidable;
    ADD_FAILURE() << "not asked for";
    return false;
  };
  EXPECT_TRUE(elidable({f.d}));
  EXPECT_FALSE(elidable({f.e}));
  EXPECT_FALSE(elidable({f.d, f.e}));
  EXPECT_FALSE(elidable({f.e, f.d}));
  // And no match beyond what is made bears on the answer: with b alone nothing asks for it.
  EXPECT_TRUE(f.make({f.b}).instance);
  EXPECT_TRUE(std::ranges::none_of(f.asked, [&](const ProductRequest& r) { return r.key == f.key(f.e); }));
}

// ---- What it leaves out -------------------------------------------------------------------------------------------------

TEST(Only, WhatTheStoreHasIsLeftOutAndNoneLeftIsNoUnit) {
  Frame f;
  Runner run(*f.w.td);
  const Instantiated first = f.make({f.b});
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_TRUE(all_completed(ran(f, *first.instance, run)));
  run.release();
  const Instantiated in = f.make({f.b, f.c});
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 1u);
  EXPECT_EQ(in.instance->units[0].products, Products{f.c});
  EXPECT_EQ(in.instance->answers[f.b].answer, Answer::Read);
  EXPECT_FALSE(in.instance->answers[f.a].asked) << "nothing under what is read";
  EXPECT_TRUE(all_completed(ran(f, *in.instance, run)));
  run.release();
  const Instantiated none = f.make({f.b, f.c});
  ASSERT_TRUE(none.instance) << none.error;
  EXPECT_TRUE(none.instance->units.empty() && none.instance->works.empty());
  const Instantiated still = f.again(*none.instance, {});
  ASSERT_TRUE(still.instance) << still.error;
  EXPECT_TRUE(still.instance->units.empty()) << "and not the frame's own";
}

// One answered Keep is no start: the others are made; where one of them is made from it, it is made there once, in the
// frame's memory, and published by no one. All answered Keep is no unit.
TEST(Only, OneAnsweredKeepIsMadeOnlyForAnotherThatReadsIt) {
  Frame f;
  Runner run(*f.w.td);
  f.keep = {f.key(f.c)};
  const Instantiated two = f.make({f.b, f.c, f.d});
  ASSERT_TRUE(two.instance) << two.error;
  ASSERT_EQ(two.instance->units.size(), 1u);
  EXPECT_EQ(two.instance->units[0].products, sorted({f.a, f.b, f.d, f.e}));
  EXPECT_EQ(two.instance->answers[f.c].answer, Answer::Keep);
  EXPECT_LT(slot_of(two.instance->units[0], "t.tint#"), 0) << "nor what it alone is made from";
  EXPECT_TRUE(all_completed(ran(f, *two.instance, run)));
  run.release();
  EXPECT_TRUE(f.stored(f.b) && f.stored(f.d) && !f.res.find(f.key(f.c)));
  f.res.forget();

  // The same where what it is made from is not named: a stored input that the store keeps out is the pack's own.
  f.keep = {f.key(f.a)};
  for (const Products& only : {Products{f.a, f.b}, Products{f.b}}) {
    SCOPED_TRACE(only.size());
    const Instantiated under = f.make(only);
    ASSERT_TRUE(under.instance) << under.error;
    ASSERT_EQ(under.instance->units.size(), 1u);
    const Unit& u = under.instance->units[0];
    EXPECT_EQ(u.kind, Unit::Kind::Frame);
    EXPECT_EQ(u.products, Products{f.b});
    EXPECT_EQ(under.instance->answers[f.a].answer, Answer::Keep);
    std::size_t made = 0;
    for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
      if (u.slots[s].role != SlotSite::Role::Product || u.slots[s].index != f.a) continue;
      ++made;
      EXPECT_EQ(u.graph.slots[s].own, gpu::Ownership::FrameLocal);
    }
    EXPECT_EQ(made, 1u);
    EXPECT_EQ(std::ranges::count(kinds(*under.instance, *f.p.plan, u), "t.tint_shared"), 1);
    EXPECT_TRUE(all_completed(ran(f, *under.instance, run)));
    run.release();
    EXPECT_TRUE(f.stored(f.b) && !f.res.find(f.key(f.a)));
    f.res.forget();
  }

  // A match may elide it, as any product that is kept.
  f.keep = {f.key(f.e)};
  const Instantiated fused = f.make({f.e, f.d});
  ASSERT_TRUE(fused.instance) << fused.error;
  EXPECT_TRUE(fused.instance->answers[f.e].elided);
  EXPECT_EQ(kinds(*fused.instance, *f.p.plan, fused.instance->units[0]),
            (std::vector<std::string>{"fused", "t.fill", "t.pool_shared"}));
  f.res.forget();

  f.keep = {f.key(f.b), f.key(f.c)};
  for (const bool bracket : {false, true}) {
    f.ctx.empty_bracket = bracket;
    const Instantiated none = f.make({f.b, f.c});
    ASSERT_TRUE(none.instance) << none.error;
    EXPECT_TRUE(none.instance->units.empty()) << "not even one of a bracket's timestamps";
  }
}

// The elements of one port may lie in different forms: a pass that names one of them is held to the form of that one alone.
TEST(Only, APassNamesAComponentOfTheElementItReads) {
  World w(false, DeviceClass::VulkanCore, Frame::options());
  std::string e;
  for (const bool two : {false, true}) {
    Component c;
    c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
    Form f{two ? "t.of_two" : "t.of_one", {c}, ""};
    if (two) c.name = "more", f.components.push_back(c);
    ASSERT_TRUE(w.r.add_form(std::move(f), &e)) << e;
    NodeKind k;
    k.id = two ? "t.two" : "t.one", k.stage = Stage::Data;
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    ASSERT_TRUE(w.r.add_kind(k, &e)) << e;
    Implementation i = impl(k.id, k.id, "", PortForms{two ? "t.of_two" : "t.of_one", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("make", gpu::PassKind::Compute, {use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
      return f;
    });
    i.exec.outputs = [two](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{std::vector<std::uint64_t>(two ? 2 : 1, 64)}; };
    add(w.r, std::move(i));
    line(w.r, k.id, {k.id});
  }
  for (const std::int32_t element : {0, 1}) {
    const std::string id = "t.reads" + std::to_string(element);
    NodeKind k;
    k.id = id, k.stage = Stage::Frame, k.output = as_port(0);
    PortDecl both;
    both.name = "both", both.domain = Domain::Data, both.structure = Structure::Records, both.list = true;
    k.inputs = {port("in", display()), both};
    ASSERT_TRUE(w.r.add_kind(k, &e)) << e;
    add(w.r, impl(id, id, "", PortForms{"t.rgba16", "", {{}, {"t.of_two", "t.of_one"}}}, [element](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          f.passes = {pass("read", gpu::PassKind::Compute, {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute),
                                                            use(SlotRef::input(1, element, 1), gpu::Access::Read, gpu::kStageCompute),
                                                            use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
          return f;
        }));
    line(w.r, id, {id});
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add(id, {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add("t.two", {}, {})), Input::of(b.add("t.one", {}, {}))}});
    b.picture(x);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
    const Planned p = plan_of(built(b.build()), w.preset(), w.r);
    if (element == 0) EXPECT_TRUE(p.plan) << p.error;
    else EXPECT_NE(p.error.find("names component 1 of form 't.of_one'"), std::string::npos) << p.error;
  }
}

// Structures that name their inputs' (Form::names_inputs) are decided by what those inputs are, so these are asked for
// first; and named where the frame keeps one of those, they are left out as if answered Keep, and no one is asked.
TEST(Only, StructuresThatNameTheirInputsAskForThoseFirst) {
  World w(false, DeviceClass::VulkanCore, Frame::options());
  gpu::DeviceOptions o;
  o.rays = true;
  w.td = gpu::trace::TraceDevice::create(w.cls, o);
  for (const bool whole : {false, true}) {
    Component c;
    c.name = "structures", c.kind = gpu::SlotKind::Structure;
    Form f{whole ? "t.whole" : "t.part", {c}, ""};
    f.names_inputs = whole;
    std::string e;
    ASSERT_TRUE(w.r.add_form(std::move(f), &e)) << e;
    NodeKind k;
    k.id = whole ? "t.rays.whole" : "t.rays.part";
    k.stage = Stage::Data;
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Shared;
    if (whole) {
      PortDecl in;
      in.name = "parts", in.domain = Domain::Data, in.structure = Structure::Records, in.list = true;
      k.inputs = {in};
    } else {
      k.inputs = {port("in", display())};
      k.conversion = Conversion::RenderToTexture;
      k.params = {u32("seed")};
    }
    ASSERT_TRUE(w.r.add_kind(k, &e)) << e;
    Implementation i = impl(k.id, k.id, "", whole ? PortForms{"t.whole", "", {{"t.part"}}} : PortForms{"t.part", "", {{"t.rgba16"}}},
                            [](std::span<const NodeShape> s, const PlanContext&) {
                              Fragment f;
                              f.passes = {pass("build", gpu::PassKind::BuildStructures, {use(SlotRef::output(), gpu::Access::Write, gpu::kStageStructure)})};
                              if (!s[0].inputs.empty())
                                for (std::uint32_t n = 0; n < s[0].inputs[0].size(); ++n)
                                  f.passes[0].uses.push_back(use(SlotRef::input(0, std::int32_t(n)), gpu::Access::Read, gpu::kStageStructure));
                              return f;
                            });
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{4096}}; };
    add(w.r, std::move(i));
    line(w.r, k.id, {k.id});
  }
  NodeKind lit;
  lit.id = "t.lit", lit.stage = Stage::Frame, lit.output = as_port(0);
  lit.reuse = Reuse::Shared;
  lit.inputs = {port("in", display())};
  PortDecl rays;
  rays.name = "rays", rays.domain = Domain::Data, rays.structure = Structure::Records;
  lit.inputs.push_back(rays);
  std::string e;
  ASSERT_TRUE(w.r.add_kind(lit, &e)) << e;
  add(w.r, impl("t.lit", "t.lit", "", PortForms{"t.rgba16", "", {{}, {"t.whole"}}}, [](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.passes = {pass("lit", gpu::PassKind::Compute, {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute),
                                                         use(SlotRef::input(1), gpu::Access::Read, gpu::kStageCompute),
                                                         use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
        return f;
      }));
  line(w.r, "t.lit", {"t.lit"});
  GraphBuilder b(*w.snapshot());
  // The first part is of a product that a match elides where it is kept.
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef elided = b.add("t.ids_offset", amount(0.5f), {{Input::of(b.add("t.ids_shared", tint(0.6f), {{Input::of(f)}}))}});
  const NodeRef p1 = b.add("t.rays.part", seed(1), {{Input::of(elided)}}), p2 = b.add("t.rays.part", seed(2), {{Input::of(f)}});
  const NodeRef top = b.add("t.rays.whole", {}, {{Input::of(p1), Input::of(p2)}});
  const NodeRef x = b.add("t.lit", {}, {{Input::of(f)}, {Input::of(top)}});
  b.picture(x);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
  const Graph g = built(b.build());
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const auto main_of = [&](const std::string& kind) {
    std::vector<std::uint32_t> out;
    for (const PlanNode& n : p.plan->nodes)
      if (n.shape.kind == kind) out.push_back(*n.main);
    return out;
  };
  const std::uint32_t whole = main_of("t.rays.whole").at(0), shown = main_of("t.lit").at(0);
  const std::vector<std::uint32_t> part_of = main_of("t.rays.part");

  struct Asked final : Resolver {
    explicit Asked(LocalResolver& r) : r(r) {}
    Resolution resolve(const ProductRequest& q) override {
      labels.push_back(q.label.substr(0, q.label.find('@')) + (q.elidable ? " elidable" : ""));
      const std::optional<Resolution> x = other ? other(q) : std::nullopt;
      return x ? *x : r.resolve(q);
    }
    LocalResolver& r;
    std::function<std::optional<Resolution>(const ProductRequest&)> other;
    std::vector<std::string> labels;
  };
  for (const bool kept : {false, true})
    for (const bool own : {false, true}) {
      SCOPED_TRACE(std::string(kept ? "a part kept" : "both published") + (own ? ", in units of their own" : ""));
      LocalResolver res(w.td->device(), w.td->device().derivedBudget());
      std::size_t parts = 0;
      res.policy = [&](const ProductRequest& q) {
        if (q.label.starts_with("t.rgba16")) return Answer::Keep;
        return kept && parts++ ? Answer::Keep : Answer::Publish;
      };
      res.own_unit = [&](const ProductRequest&) { return own; };
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      Asked asked(res);
      ctx.resolver = &asked;
      ctx.only = {whole};
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << in.error;
      const ProductAnswer& a = in.instance->answers[whole];
      if (kept) {
        EXPECT_EQ(asked.labels, (std::vector<std::string>{"t.part", "t.part", "t.rgba16 elidable"}));
        EXPECT_TRUE(a.names_private && a.answer == Answer::Keep);
        ASSERT_EQ(in.instance->units.size(), 1u) << "the other part, promised to the store";
        EXPECT_EQ(in.instance->units[0].kind, Unit::Kind::Producer);
        const std::optional<std::uint32_t> part = in.instance->units[0].product;
        // It fails: the retry makes it again, and not what was left out, though nothing is kept by then.
        std::vector<UnitOutcome> failed(1, UnitOutcome(in.instance->units[0].graph.segments.size()));
        failed[0][0].submitted = false;
        res.policy = {};
        asked.labels.clear();
        const Instantiated rt = retry(*in.instance, failed, ctx);
        ASSERT_TRUE(rt.instance) << rt.error;
        EXPECT_TRUE(rt.instance->only && rt.instance->only->empty());
        EXPECT_EQ(asked.labels, std::vector<std::string>{"t.part"}) << "a match elides the other, as before";
        ASSERT_EQ(rt.instance->units.size(), 1u);
        EXPECT_EQ(rt.instance->units[0].product, part);
        continue;
      }
      EXPECT_EQ(asked.labels, (std::vector<std::string>{"t.part", "t.part", "t.whole", "t.rgba16 elidable"}));
      EXPECT_EQ(a.answer, Answer::Publish);
      ASSERT_EQ(in.instance->units.size(), own ? 3u : 1u);
      EXPECT_EQ(in.instance->units.back().products.size(), own ? 1u : 3u);
    }

  // A part another frame is making still (its Read is not trusted). Where a unit reads structures that name it, that unit
  // asks rays of the part too: it is read, and nothing is hosted. Where they dropped out, no unit reads it.
  const auto with = [&](bool stored, std::vector<std::uint32_t> only) {
    LocalResolver res(w.td->device(), w.td->device().derivedBudget());
    res.own_unit = [](const ProductRequest&) { return false; };
    Asked asked(res);
    std::size_t parts = 0;
    asked.other = [&](const ProductRequest& q) -> std::optional<Resolution> {
      const bool part = q.label.starts_with("t.part"), first = part && !parts++;
      if (part && !first && !stored) return Resolution{Answer::Keep, nullptr, {}};
      if (!part && (!q.label.starts_with("t.whole") || !stored)) return std::nullopt;
      return Resolution{Answer::Read, w.td->device().product(w.td->device().derivedBudget(), q.components, q.label), {}, true, !first};
    };
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.resolver = &asked;
    ctx.only = std::move(only);
    Instantiated in = instantiate(ctx);
    EXPECT_TRUE(in.instance) << in.error;
    return in;
  };
  const Instantiated reads = with(true, {shown});
  ASSERT_TRUE(reads.instance);
  EXPECT_EQ(reads.instance->answers[whole].answer, Answer::Read);
  for (std::uint32_t q : {part_of[0], part_of[1], whole}) EXPECT_FALSE(reads.instance->answers[q].left_out) << q;
  ASSERT_EQ(reads.instance->units.size(), 1u);
  EXPECT_EQ(reads.instance->units[0].kind, Unit::Kind::Producer);
  ASSERT_EQ(reads.instance->reports.size(), 1u);
  EXPECT_NE(reads.instance->reports[0].find("not trusted yet"), std::string::npos) << reads.instance->reports[0];
  const Instantiated dropped = with(false, {whole});
  ASSERT_TRUE(dropped.instance);
  EXPECT_TRUE(dropped.instance->answers[whole].names_private);
  EXPECT_NE(dropped.instance->answers[part_of[0]].left_out, dropped.instance->answers[part_of[1]].left_out) << "the one read";
  EXPECT_TRUE(dropped.instance->units.empty());
}

// ---- The hosting rules ----------------------------------------------------------------------------------------------------

// One is made from a product that is not trusted yet: nothing is hosted, so each has a unit of its own, and the instance
// has no other.
TEST(Only, AnUntrustedReadGivesEachAUnitOfItsOwn) {
  Frame f;
  Runner run(*f.w.td);
  const Instantiated first = f.make({f.a});
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_TRUE(all_completed(ran(f, *first.instance, run)));
  run.release();
  f.res.trusted = [&](const ProductRequest& r) { return r.key != f.key(f.a); };
  const Instantiated in = f.make({f.b, f.c});
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u);
  for (const Unit& u : in.instance->units) {
    EXPECT_EQ(u.kind, Unit::Kind::Producer);
    EXPECT_EQ(u.products.size(), 1u);
  }
  ASSERT_EQ(in.instance->reports.size(), 2u);
  for (const std::string& r : in.instance->reports) EXPECT_NE(r.find("not trusted yet"), std::string::npos) << r;
  EXPECT_TRUE(all_completed(ran(f, *in.instance, run)));
  run.release();
  EXPECT_TRUE(f.stored(f.b) && f.stored(f.c));
  // Named too, it is read all the same.
  f.res.forget(f.key(f.b));
  const Instantiated named = f.make({f.a, f.b});
  ASSERT_TRUE(named.instance) << named.error;
  EXPECT_EQ(named.instance->units.at(0).kind, Unit::Kind::Producer);
  EXPECT_FALSE(named.instance->answers[f.a].left_out);
}

// One that is not trusted yet and that nothing here is made from takes nothing from the others: it is left out, and says
// so, for a caller to wait for none of it.
TEST(Only, AnUntrustedOneThatNothingReadsLeavesThePackWhole) {
  Frame f;
  Runner run(*f.w.td);
  const Instantiated first = f.make({f.c});
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_TRUE(all_completed(ran(f, *first.instance, run)));
  run.release();
  f.res.trusted = [&](const ProductRequest& r) { return r.key != f.key(f.c); };
  const auto handles = [&] { return f.res.find(f.key(f.c)).use_count(); };
  const long before = handles();
  const Instantiated in = f.make({f.b, f.c, f.d});
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(handles(), before) << "the store may let it go";
  EXPECT_FALSE(in.instance->answers[f.c].product);
  ASSERT_EQ(in.instance->units.size(), 1u);
  EXPECT_EQ(in.instance->units[0].kind, Unit::Kind::Frame);
  EXPECT_EQ(in.instance->units[0].products, sorted({f.a, f.b, f.d, f.e}));
  EXPECT_TRUE(in.instance->reports.empty());
  for (std::uint32_t q = 0; q < in.instance->answers.size(); ++q) EXPECT_EQ(in.instance->answers[q].left_out, q == f.c) << q;
  EXPECT_NE(in.instance->print().find("product " + std::to_string(f.c) + " read left-out"), std::string::npos);
  overflow(run, *in.instance, f.p.plan->products[f.b].node);
  const std::vector<UnitOutcome> out = ran(f, *in.instance, run);
  EXPECT_FALSE(all_completed(out));
  const Instantiated rt = f.again(*in.instance, out);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(handles(), before);
  EXPECT_EQ(rt.instance->units.at(0).products, in.instance->units[0].products);
  EXPECT_TRUE(all_completed(ran(f, *rt.instance, run)));
  run.release();
  // The frame reads it.
  f.ctx.surfaces = f.w.td->surfaces(gpu::Format::RGBA8Unorm, f.w.width, f.w.height, 1);
  const Instantiated frame = f.make({});
  ASSERT_TRUE(frame.instance) << frame.error;
  for (const ProductAnswer& a : frame.instance->answers) EXPECT_FALSE(a.left_out);
}

// ---- A retry ----------------------------------------------------------------------------------------------------------------

// One of a pack overflows: the unit is rejected whole, and the retry makes the pack again with the demand, whatever the
// caller's list says by then.
TEST(Only, ARetryMakesThePackAgain) {
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    Frame f(cls);
    Runner run(*f.w.td);
    const Instantiated in = f.make({f.b, f.c, f.d});
    ASSERT_TRUE(in.instance) << in.error;
    overflow(run, *in.instance, f.p.plan->products[f.c].node);
    const std::vector<UnitOutcome> out = ran(f, *in.instance, run);
    EXPECT_FALSE(all_completed(out));
    EXPECT_FALSE(f.stored(f.b));
    f.ctx.only.clear();
    const Instantiated rt = f.again(*in.instance, out);
    ASSERT_TRUE(rt.instance) << rt.error;
    EXPECT_EQ(rt.instance->demands.size(), 1u);
    ASSERT_EQ(rt.instance->units.size(), 1u);
    EXPECT_EQ(rt.instance->units[0].products, in.instance->units[0].products);
    EXPECT_EQ(kinds(*rt.instance, *f.p.plan, rt.instance->units[0]), kinds(*in.instance, *f.p.plan, in.instance->units[0]));
    EXPECT_TRUE(all_completed(ran(f, *rt.instance, run)));
    run.release();
    EXPECT_TRUE(f.stored(f.b) && f.stored(f.c) && f.stored(f.d));
  }
}

// What an attempt left out stays out, whatever the store would answer by then: one it kept, and one it read. One that was
// kept for another is asked for again as that one's input, and may be published.
TEST(Only, ARetryLeavesOutWhatTheAttemptBeforeItLeftOut) {
  Frame f;
  Runner run(*f.w.td);
  const Instantiated first = f.make({f.d});
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_TRUE(all_completed(ran(f, *first.instance, run)));
  run.release();
  f.keep = {f.key(f.a), f.key(f.c)};
  const Instantiated in = f.make({f.a, f.b, f.c, f.d});
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->units.at(0).products, Products{f.b});
  overflow(run, *in.instance, f.p.plan->products[f.b].node);
  const std::vector<UnitOutcome> out = ran(f, *in.instance, run);
  EXPECT_FALSE(all_completed(out));
  f.keep.clear();
  f.res.forget(f.key(f.d));
  const Instantiated rt = f.again(*in.instance, out);
  ASSERT_TRUE(rt.instance) << rt.error;
  EXPECT_EQ(*rt.instance->only, Products{f.b});
  ASSERT_EQ(rt.instance->units.size(), 1u);
  EXPECT_EQ(rt.instance->units[0].products, sorted({f.a, f.b}));
  EXPECT_TRUE(all_completed(ran(f, *rt.instance, run)));
  run.release();
  EXPECT_FALSE(f.res.find(f.key(f.c)) || f.res.find(f.key(f.d)));
}

// With units of their own, one that overflowed is made again and the others are read, however often it takes.
TEST(Only, ARetryOfUnitsOfTheirOwnMakesOnlyTheOneThatFailed) {
  Frame f;
  f.res.own_unit = [](const ProductRequest&) { return true; };
  Runner run(*f.w.td);
  Instantiated in = f.make({f.b, f.c});
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->units.size(), 3u) << "a, b and c";
  for (std::uint32_t demand : {1u, 2u}) {
    SCOPED_TRACE(demand);
    overflow(run, *in.instance, f.p.plan->products[f.c].node);
    const std::vector<UnitOutcome> out = ran(f, *in.instance, run);
    Instantiated rt = f.again(*in.instance, out);
    ASSERT_TRUE(rt.instance) << rt.error;
    ASSERT_EQ(rt.instance->units.size(), 1u) << rt.instance->print();
    EXPECT_EQ(rt.instance->units[0].product, f.c);
    in = std::move(rt);
  }
  run.before = nullptr;
  EXPECT_TRUE(all_completed(ran(f, *in.instance, run)));
  run.release();
  EXPECT_TRUE(f.stored(f.a) && f.stored(f.b) && f.stored(f.c));
}

// Once the pack's own unit has completed, what it made is done with: a later retry asks for none of it, whatever the store
// has by then.
TEST(Only, ARetryAsksForNothingOfAPackThatCompleted) {
  Frame f;
  f.res.own_unit = [&](const ProductRequest& r) { return r.key == f.key(f.c); };
  Runner run(*f.w.td);
  Instantiated in = f.make({f.b, f.c});
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->units.size(), 2u) << "c's, and that of a and b";
  for (std::uint32_t demand : {1u, 2u}) {
    SCOPED_TRACE(demand);
    overflow(run, *in.instance, f.p.plan->products[f.c].node);
    const std::vector<UnitOutcome> out = ran(f, *in.instance, run);
    f.res.forget(f.key(f.b));
    Instantiated rt = f.again(*in.instance, out);
    ASSERT_TRUE(rt.instance) << rt.error;
    EXPECT_EQ(*rt.instance->only, Products{f.c});
    ASSERT_EQ(f.asked.size(), 1u);
    EXPECT_EQ(f.asked[0].key, f.key(f.c));
    ASSERT_EQ(rt.instance->units.size(), 1u) << rt.instance->print();
    in = std::move(rt);
  }
  run.release();
}

// Of units of their own that failed beside a pack that completed, one that another frame is making by now is left out of the
// retry: no unit is made for it, and it holds nothing of it.
TEST(Only, ARetryLeavesOutWhatAnotherFrameMakesByThen) {
  Frame f;
  f.res.own_unit = [&](const ProductRequest& r) { return r.key == f.key(f.c) || r.key == f.key(f.d); };
  Runner run(*f.w.td);
  const Instantiated in = f.make({f.b, f.c, f.d});
  ASSERT_TRUE(in.instance) << in.error;
  std::vector<UnitOutcome> out = ran(f, *in.instance, run);
  std::size_t failed = 0;
  for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui)
    if (const auto& q = in.instance->units[ui].product; q == f.c || q == f.d) out[ui][0].submitted = false, ++failed;
  ASSERT_EQ(failed, 2u);
  f.res.forget(f.key(f.d));
  f.res.trusted = [&](const ProductRequest& r) { return r.key != f.key(f.c); };
  const Instantiated rt = f.again(*in.instance, out);
  ASSERT_TRUE(rt.instance) << rt.error;
  ASSERT_EQ(rt.instance->units.size(), 1u) << rt.instance->print();
  EXPECT_EQ(rt.instance->units[0].product, f.d);
  EXPECT_EQ(rt.instance->answers[f.c].answer, Answer::Read);
  EXPECT_TRUE(rt.instance->answers[f.c].left_out && !rt.instance->answers[f.c].product);
  EXPECT_FALSE(rt.instance->answers[f.e].left_out);
  run.release();
}

// ---- What is refused --------------------------------------------------------------------------------------------------------

TEST(Only, WhatThePlanDoesNotStoreIsRefusedByName) {
  Frame f;
  const std::uint32_t picture = *f.p.plan->nodes[f.p.plan->picture].main, past = std::uint32_t(f.p.plan->products.size());
  for (const auto& [q, node, want] : {std::tuple{picture, f.p.plan->picture, std::string("which the plan does not store")},
                                      std::tuple{past, Refusal::kUnknown, "and the plan has " + std::to_string(past)}}) {
    const Instantiated in = f.make({f.b, q});
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal);
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
    EXPECT_EQ(in.refusal->node, node);
    EXPECT_NE(in.error.find("product " + std::to_string(q) + " alone (InstanceContext::only), " + want), std::string::npos) << in.error;
    EXPECT_TRUE(f.asked.empty()) << "before anything is asked for";
  }
}

}  // namespace
}  // namespace palladion::graph::test
