// The plan (C12 N3, M2): the same cold and warm, instances that differ only as L2 says, fusion's conditions, the
// roots, the 3D view's form, and the order key in front of the memo.
#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <set>
#include <type_traits>

#include "palladion/ir/self_check.h"
#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;

// ---- The plan is the same cold and warm ------------------------------------------------------------------------

/// Lowers `g` afresh (no memo) cold, then again after an instance made under each condition: the resolver answering
/// read, publish, keep and a mix; the capacity table empty and warm (and handed to the test hook t.sneaky reads); the
/// chooser picking each member. "" when every plan equals the cold one, else the first condition it differed under.
std::string same_cold_and_warm(World& w, const Graph& g, const ResolvedPreset& pr) {
  LocalCapacityTable cold_table;
  sneaky_table = &cold_table;
  const Planned ref = plan_of(g, pr, w.r);
  if (!ref.plan) return "the cold lowering failed: " + ref.error;
  const char* names[] = {"read", "publish", "keep", "a mix"};
  std::string out;
  for (int a = 0; a < 4 && out.empty(); ++a)
    for (int warm = 0; warm < 2 && out.empty(); ++warm)
      for (std::uint32_t pick = 0; pick < 2 && out.empty(); ++pick) {
        FixedResolver res(w.td->device(), a == 0 ? Answer::Read : a == 1 ? Answer::Publish : Answer::Keep);
        if (a == 3) res.by = [](const ProductRequest& q) { return Answer(q.key.bytes[0] % 3); };
        PickChooser ch(pick);
        LocalCapacityTable table;
        const InstanceContext ctx = w.context(g, ref.canonical, *ref.plan, pr, res, &ch, &table);
        if (warm) {
          const Instantiated first = instantiate(ctx);
          if (!first.instance) return std::string("instantiating cold with ") + names[a] + ": " + first.error;
          for (const CapacityId& id : first.instance->capacities) table.learn(id, 1u << 20);
        }
        sneaky_table = &table;
        const Instantiated in = instantiate(ctx);
        const Planned again = plan_of(g, pr, w.r);
        sneaky_table = &cold_table;
        if (!in.instance) out = std::string("instantiating with ") + names[a] + ": " + in.error;
        else if (!again.plan || !(*again.plan == *ref.plan))
          out = std::string("the plan differs with the resolver answering ") + names[a] +
                (warm ? ", the capacity table warm" : ", the capacity table empty") + ", the chooser picking member " +
                std::to_string(pick);
      }
  sneaky_table = nullptr;
  return out;
}

Graph shared_chain(const RegistrySnapshot& r) { return chain(r, {{"t.tint_shared", tint(0.2f)}, {"t.blur", amount(1)}}); }

/// The ids of the matches an instance took.
std::vector<std::string> taken(const Instance& I, const Plan& P) {
  std::vector<std::string> out;
  for (std::uint32_t c : I.chains) out.push_back(P.chains[c].id);
  return out;
}

std::size_t elided(const Instance& I) {
  return std::size_t(std::count_if(I.answers.begin(), I.answers.end(), [](const ProductAnswer& a) { return a.elided; }));
}

/// The instance of `g` under one answer for every product (or `by`).
Instantiated instance_of(World& w, const Graph& g, const Planned& p, const ResolvedPreset& pr, Answer a,
                         std::function<Answer(const ProductRequest&)> by = {}) {
  FixedResolver res(w.td->device(), a);
  res.by = std::move(by);
  return instantiate(w.context(g, p.canonical, *p.plan, pr, res));
}
Graph pool_chain(const RegistrySnapshot& r) {
  return chain(r, {{"t.pool", seed(1)}, {"t.pool_shared", seed(2)}, {"t.offset", amount(0.5f)}});
}

TEST(GraphPlan, SameColdAndWarmForEveryTestGraph) {
  World w;
  const ResolvedPreset pr = w.preset();
  const std::vector<std::pair<std::string, Graph>> graphs = {
      {"test graph of 40", built(test_graph(*w.snapshot(), 40))},
      {"shared chain", shared_chain(*w.snapshot())},
      {"pools", pool_chain(*w.snapshot())},
      {"three segments", three_segments(*w.snapshot())},
  };
  for (const auto& [name, g] : graphs) EXPECT_EQ(same_cold_and_warm(w, g, pr), "") << name;

  World s(true);
  const ResolvedPreset p2 = s.preset();
  EXPECT_EQ(same_cold_and_warm(s, built(today_2d(*s.snapshot())), p2), "") << "today's 2D frame";
  const ResolvedPreset p3 = s.preset({}, 4);
  EXPECT_EQ(same_cold_and_warm(s, built(today_3d(*s.snapshot(), 4)), p3), "") << "today's 3D frame";
}

TEST(GraphPlan, TheChooserPicksMembersWithOtherPassesAndScratch) {
  // The arm above runs every pick over t.grade, whose two members differ: the instances show they were taken.
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = built(test_graph(*w.snapshot(), 40));
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  std::size_t passes[2], slots[2];
  for (std::uint32_t pick = 0; pick < 2; ++pick) {
    PickChooser ch(pick);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res, &ch));
    ASSERT_TRUE(in.instance) << in.error;
    passes[pick] = in.instance->units.back().graph.passes.size();
    slots[pick] = in.instance->units.back().graph.slots.size();
  }
  EXPECT_GT(passes[1], passes[0]);
  EXPECT_GT(slots[1], slots[0]);
}

TEST(GraphPlan, ShuffledInsertionGivesTheSamePlan) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g0 = built(test_graph(*w.snapshot(), 60, 0));
  const Planned p0 = plan_of(g0, pr, w.r);
  ASSERT_TRUE(p0.plan) << p0.error;
  for (std::uint32_t shuffle = 1; shuffle <= 4; ++shuffle) {
    const Graph g = built(test_graph(*w.snapshot(), 60, shuffle));
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(p.canonical.shape.hash, p0.canonical.shape.hash) << shuffle;
    EXPECT_EQ(*p.plan, *p0.plan) << shuffle;
    EXPECT_EQ(p.plan->hash(), p0.plan->hash()) << shuffle;
  }
}

// A long chain of one kind is lowered as its first links are, and says of each link what it would by itself.
TEST(GraphPlan, NodesOfOneShapeAreLoweredOnce) {
  World w;
  const ResolvedPreset pr = w.preset();
  std::vector<std::pair<std::string, Params>> links;
  for (int k = 0; k < 12; ++k) links.emplace_back("t.tint_shared", tint(0.05f * float(k)));
  links.emplace_back("t.blur", amount(1));
  const Planned p = plan_of(chain(*w.snapshot(), links), pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  Plan each = *p.plan;
  std::size_t like = 0;
  for (PlanNode& n : each.nodes) {
    if (!n.like) continue;
    const PlanNode& first = each.nodes[*n.like];
    EXPECT_FALSE(first.like);
    EXPECT_EQ(n.shape, first.shape);
    EXPECT_EQ(n.fragments, first.fragments);
    n.like.reset(), ++like;
  }
  EXPECT_GE(like, 10u);
  EXPECT_EQ(each.print(), p.plan->print());
}
// And after a plan of the same preset it takes what that has of its shapes: the same plan. A memo with room for so many nodes lets go of
// the plans that were asked for longest ago.
TEST(GraphPlan, APlanTakesFragmentsFromTheOneBefore) {
  World w;
  const ResolvedPreset pr = w.preset();
  const auto of = [&](int tints) {
    std::vector<std::pair<std::string, Params>> links;
    for (int k = 0; k < tints; ++k) links.emplace_back("t.tint_shared", tint(0.05f * float(k)));
    links.emplace_back("t.blur", amount(1));
    return chain(*w.snapshot(), links);
  };
  const auto reg = w.snapshot();
  PlanMemo memo(40);
  std::set<std::string> hashes;
  for (int k = 1; k < 12; ++k) {
    const Graph g = of(k);
    const Planned alone = plan_of(g, pr, w.r);
    ASSERT_TRUE(alone.plan) << alone.error;
    const Planned before = plan_of(of(k - 1), pr, w.r);
    const Lowered after = lower(alone.canonical.shape, pr, *reg, before.plan.get());
    ASSERT_TRUE(after.plan) << after.error;
    EXPECT_EQ(*after.plan, *alone.plan);
    EXPECT_EQ(after.plan->hash(), alone.plan->hash());
    if (k > 1) EXPECT_EQ(after.plan->nodes.back().fragments.begin(), before.plan->nodes.back().fragments.begin()) << "not made again";
    const ShapedPlan kept = memo.get(g, pr, *reg);
    ASSERT_TRUE(kept.plan) << kept.error;
    EXPECT_EQ(*kept.plan, *alone.plan);
    EXPECT_EQ(memo.get(g, pr, *reg).plan, kept.plan);
    EXPECT_TRUE(hashes.insert(kept.plan->hash().hex()).second);
  }
  EXPECT_LT(memo.size(), 5u);
  EXPECT_GE(memo.size(), 2u);
  EXPECT_EQ(memo.misses(), 11u);
}

TEST(GraphPlan, TheArmFailsForAFragmentThatReadsTheCapacityTable) {
  // t.sneaky's fragment reads the capacity table through a test hook: the same arm catches it.
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.pool", seed(1)}, {"t.sneaky", {}}});
  const std::string why = same_cold_and_warm(w, g, pr);
  EXPECT_NE(why, "");
  EXPECT_NE(why.find("the capacity table warm"), std::string::npos) << why;
}

TEST(GraphPlan, InstancesDifferOnlyAsL2Says) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = shared_chain(*w.snapshot());
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const auto shared = std::count_if(p.plan->products.begin(), p.plan->products.end(),
                                    [](const PlanProduct& q) { return q.storage == Storage::Shared; });
  ASSERT_EQ(shared, 1);

  FixedResolver res(w.td->device(), Answer::Publish);
  const Instantiated pub = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  res.answer = Answer::Read;
  const Instantiated read = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  res.answer = Answer::Keep;
  const Instantiated keep = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(pub.instance && read.instance && keep.instance) << pub.error << read.error << keep.error;

  // Published: a producer's unit (the fill and the shared tint), then the frame's, which reads the product.
  ASSERT_EQ(pub.instance->units.size(), 2u);
  const Unit& producer = pub.instance->units[0];
  const Unit& host = pub.instance->units[1];
  EXPECT_EQ(producer.kind, Unit::Kind::Producer);
  EXPECT_EQ(host.after, std::vector<std::uint32_t>{0});

  // Read: the published instance less the producer's unit.
  ASSERT_EQ(read.instance->units.size(), 1u);
  EXPECT_EQ(read.instance->units[0].graph, host.graph);
  EXPECT_EQ(read.instance->units[0].labels.passes, host.labels.passes);
  EXPECT_EQ(read.instance->units[0].bindings.slots.size(), host.bindings.slots.size());

  // Kept: no unit of its own; the producer's passes in the host's recording, writing a frame-local slot.
  ASSERT_EQ(keep.instance->units.size(), 1u);
  const Unit& k = keep.instance->units[0];
  std::multiset<std::string> both(producer.labels.passes.begin(), producer.labels.passes.end());
  both.insert(host.labels.passes.begin(), host.labels.passes.end());
  EXPECT_EQ(std::multiset<std::string>(k.labels.passes.begin(), k.labels.passes.end()), both);
  const std::int64_t s = slot_of(k, "t.tint_shared#");
  ASSERT_GE(s, 0);
  EXPECT_EQ(k.graph.slots[std::size_t(s)].own, gpu::Ownership::FrameLocal);
  for (const gpu::SlotDecl& d : k.graph.slots) EXPECT_NE(d.own, gpu::Ownership::SharedDerived);
}

// ---- Fusion's conditions -----------------------------------------------------------------------------------------

TEST(Fusion, AChainFusesAndTheLongestWins) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  // The plan holds both matches, longest first; the instance takes the longest.
  EXPECT_EQ(chain_ids(*p.plan), (std::vector<std::string>{"t.fuse.fill_tint_offset", "t.fuse.tint_offset"}));
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(taken(*in.instance, *p.plan), std::vector<std::string>{"t.fuse.fill_tint_offset"});
  EXPECT_EQ(elided(*in.instance), 2u);
  // And its instance runs: one pass for the three links.
  Runner run(*w.td);
  std::string e;
  EXPECT_FALSE(run.run(*in.instance, ctx, &e).empty()) << e;
}

TEST(Fusion, OfEqualLengthTheLexicallyFirstWins) {
  World w;
  fused(w.r, "t.fuse.aa_tint_offset", {{"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}});
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.blur", amount(1)}, {"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const Instantiated in = instance_of(w, g, p, pr, Answer::Keep);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(taken(*in.instance, *p.plan), std::vector<std::string>{"t.fuse.aa_tint_offset"});
}

TEST(Fusion, AcrossASharedProductOnlyWhereTheResolverKeepsIt) {
  World w;
  const ResolvedPreset pr = w.preset();
  // (A blur after the offset, so that offset -> encode is no chain either.)
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.1f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  // One plan for all three answers: it holds the match, with the shared product it elides, and every node's fragments.
  ASSERT_EQ(chain_ids(*p.plan), std::vector<std::string>{"t.fuse.tintshared_offset"});
  ASSERT_EQ(p.plan->chains[0].shared.size(), 1u);
  const std::uint32_t q = p.plan->chains[0].shared[0];
  EXPECT_EQ(p.plan->products[q].storage, Storage::Shared);
  for (const PlanNode& n : p.plan->nodes) EXPECT_FALSE(n.fragments.empty()) << n.shape.kind;
  struct Case {
    Answer a;
    bool fused;
  };
  for (const Case c : {Case{Answer::Keep, true}, Case{Answer::Read, false}, Case{Answer::Publish, false}}) {
    const Instantiated in = instance_of(w, g, p, pr, c.a);
    ASSERT_TRUE(in.instance) << name(c.a) << ": " << in.error;
    EXPECT_EQ(taken(*in.instance, *p.plan).size(), c.fused ? 1u : 0u) << name(c.a);
    EXPECT_EQ(in.instance->answers[q].elided, c.fused) << name(c.a);
    const Unit& host = in.instance->units.back();
    EXPECT_EQ(slot_of(host, "t.tint_shared#") >= 0, !c.fused) << name(c.a);
    const Planned again = plan_of(g, pr, w.r);
    EXPECT_EQ(*again.plan, *p.plan) << name(c.a);
  }
}

TEST(Fusion, OfTwoSharedProductsTheLongestMatchWhoseSharedProductsAreAllKept) {
  World w;
  fused(w.r, "t.fuse.ts_ts_offset", {{"t.tint_shared", "t.tint_shared", 0}, {"t.tint_shared", "t.tint_shared", 0},
                                     {"t.offset", "t.offset", 0}});
  const ResolvedPreset pr = w.preset();
  const Graph g = chain(*w.snapshot(), {{"t.tint_shared", tint(0.1f)}, {"t.tint_shared", tint(0.2f)}, {"t.offset", amount(0.5f)},
                              {"t.blur", amount(1)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  ASSERT_EQ(chain_ids(*p.plan), (std::vector<std::string>{"t.fuse.ts_ts_offset", "t.fuse.tintshared_offset"}));
  ASSERT_EQ(p.plan->chains[0].shared.size(), 2u);
  const std::uint32_t first = p.plan->chains[0].shared[0], second = p.plan->chains[0].shared[1];
  const auto key_of = [&](const Instantiated& in, std::uint32_t q) { return in.instance->answers[q].key; };
  const Instantiated probe = instance_of(w, g, p, pr, Answer::Keep);
  ASSERT_TRUE(probe.instance) << probe.error;
  const ir::Hash k1 = key_of(probe, first), k2 = key_of(probe, second);
  struct Case {
    Answer a1, a2;
    std::vector<std::string> want;
  };
  const std::vector<Case> cases = {
      {Answer::Keep, Answer::Keep, {"t.fuse.ts_ts_offset"}},
      {Answer::Read, Answer::Keep, {"t.fuse.tintshared_offset"}},
      {Answer::Publish, Answer::Keep, {"t.fuse.tintshared_offset"}},
      {Answer::Keep, Answer::Read, {}},
      {Answer::Keep, Answer::Publish, {}},
  };
  for (const Case& c : cases) {
    const Instantiated in = instance_of(w, g, p, pr, Answer::Keep, [&](const ProductRequest& r) {
      return r.key == k1 ? c.a1 : r.key == k2 ? c.a2 : Answer::Keep;
    });
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(taken(*in.instance, *p.plan), c.want) << name(c.a1) << " " << name(c.a2);
  }
}

TEST(Fusion, NotAcrossAProductWithTwoConsumers) {
  World w;
  const ResolvedPreset pr = w.preset();
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef t = b.add("t.tint", tint(0.1f), {{Input::of(f)}});
  const NodeRef o = b.add("t.offset", amount(0.5f), {{Input::of(t)}});
  const NodeRef m = b.add("t.mix", {}, {{Input::of(o)}, {Input::of(t)}});
  b.picture(m);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(m)}}));
  const Planned p = plan_of(built(b.build()), pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_TRUE(p.plan->chains.empty());
}

// offset -> encode elides the picture, with a cache write as without one: the cache write roots the encoded output
// (`roots`), which is the chain's last link, so no root's main product is ever an elided link's (an output kind is read
// by nothing, T8). Before output kinds the cache write rooted the picture and kept it.
TEST(Fusion, ACacheWriteRootsTheOutputAndKeepsNoPicture) {
  World w;
  const ResolvedPreset pr = w.preset();
  for (bool cache : {false, true}) {
    const Planned p = plan_of(chain(*w.snapshot(), {{"t.blur", amount(1)}, {"t.offset", amount(0.5f)}}, cache), pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(chain_ids(*p.plan), std::vector<std::string>{"t.fuse.offset_encode"}) << "cache " << cache;
  }
}

// Read through a port of whole pictures (PortDecl::other_contexts), a product of a kind that shares nothing is asked of
// the store, and no form takes it from its reader. Through any other port both plans are as they were.
TEST(Fusion, NeverThroughAPortThatReadsWholePictures) {
  for (bool apart : {false, true}) {
    World w;
    NodeKind over = *w.r.kind("t.offset");
    over.id = "t.over";
    over.inputs[0].other_contexts = apart;
    ASSERT_TRUE(w.r.add_kind(over));
    std::string e;
    ASSERT_TRUE(w.r.add_implementation(impl("t.over", "t.over", "", w.r.implementation("t.offset", "t.offset")->forms, generic), &e)) << e;
    for (DeviceClass c : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) ASSERT_TRUE(w.r.prefer("t.over", c, {"t.over"}, &e)) << e;
    fused(w.r, "t.fuse.tint_over", {{"t.tint", "t.tint", 0}, {"t.over", "t.over", 0}});
    const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.over", amount(0.5f)}}), w.preset(), w.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(std::ranges::count(chain_ids(*p.plan), "t.fuse.tint_over"), apart ? 0 : 1);
    const PlanNode& tinted = p.plan->nodes[node_of(p, "t.tint")];
    EXPECT_EQ(p.plan->products[*tinted.main].storage, apart ? Storage::Shared : Storage::Local);
  }
}

/// fill -> tint (at "tinted") -> offset -> t.temporal, which reads "tinted" at -1 when `other`: the previous frame's tint,
/// a node of this graph at frame -1 (with its own fill), of colour `prev` (equal to this frame's in a still scene).
Graph read_by_other_frame(const RegistrySnapshot& r, bool other, float prev = 0.7f) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef t = b.add("t.tint", tint(0.1f), {{Input::of(f)}}, "tinted");
  const NodeRef o = b.add("t.offset", amount(0.5f), {{Input::of(t)}});
  std::optional<NodeRef> earlier;
  if (other) earlier = b.add("t.tint", tint(prev), {{Input::of(b.add("t.fill", den1(), {}, {}, -1))}}, "tinted", -1);
  const Input in_prev = other ? Input::frame(-1, "tinted", earlier) : Input::absent();
  const NodeRef tm = b.add("t.temporal", amount(0.5f), {{Input::of(o)}, {in_prev}, {Input::absent()}});
  b.picture(tm);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(tm)}}));
  return built(b.build());
}

TEST(Fusion, NeverAcrossAProductReachedThroughAPortWithAnOffset) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph alone_g = read_by_other_frame(*w.snapshot(), false);
  const Planned alone = plan_of(alone_g, pr, w.r);
  ASSERT_TRUE(alone.plan) << alone.error;
  const Instantiated a = instance_of(w, alone_g, alone, pr, Answer::Keep);
  ASSERT_TRUE(a.instance) << a.error;
  EXPECT_EQ(taken(*a.instance, *alone.plan), std::vector<std::string>{"t.fuse.fill_tint_offset"});

  const Graph g = read_by_other_frame(*w.snapshot(), true);
  const Planned read = plan_of(g, pr, w.r);
  ASSERT_TRUE(read.plan) << read.error;
  // The previous frame's tint: an ordinary node of the plan at frame -1, reached through a port with an offset, so
  // asked of the resolver and in no match's elided products.
  std::optional<std::uint32_t> neighbour, host;
  for (std::uint32_t i = 0; i < read.plan->nodes.size(); ++i)
    if (read.plan->nodes[i].shape.kind == "t.tint") (read.plan->nodes[i].frame == -1 ? neighbour : host) = i;
  ASSERT_TRUE(neighbour && host);
  const PlanProduct& np = read.plan->products[*read.plan->nodes[*neighbour].main];
  EXPECT_TRUE(np.offset_read);
  EXPECT_EQ(np.storage, Storage::Shared);
  for (const PlanChain& c : read.plan->chains)
    EXPECT_EQ(std::count(c.elides.begin(), c.elides.end(), *read.plan->nodes[*neighbour].main), 0) << c.id;
  // This frame's tint, whose place another frame reads: asked too, and fused across only where it is kept.
  const PlanProduct& hp = read.plan->products[*read.plan->nodes[*host].main];
  EXPECT_FALSE(hp.offset_read);
  EXPECT_TRUE(hp.place_read);
  EXPECT_EQ(hp.storage, Storage::Shared);
  const Instantiated kept = instance_of(w, g, read, pr, Answer::Keep);
  const Instantiated published = instance_of(w, g, read, pr, Answer::Publish);
  ASSERT_TRUE(kept.instance && published.instance) << kept.error << published.error;
  // (The previous frame's tint reads the same fill, so the fill has two reads and only the tint and the offset fuse.)
  EXPECT_EQ(taken(*kept.instance, *read.plan), std::vector<std::string>{"t.fuse.tint_offset"});
  EXPECT_TRUE(taken(*published.instance, *read.plan).empty());
  // N4 is told, per product it is asked for, whether a port with an offset reaches it.
  FixedResolver res(w.td->device(), Answer::Keep);
  ASSERT_TRUE(instantiate(w.context(g, read.canonical, *read.plan, pr, res)).instance);
  std::size_t offset_read = 0;
  for (const ProductRequest& q : res.asked) {
    offset_read += q.offset_read;
    if (q.offset_read) EXPECT_EQ(q.frame, -1);
  }
  EXPECT_EQ(offset_read, 1u);
}

TEST(Fusion, AStillSceneCollapsesItsWindowAndItsReadersAgree) {
  // In a still scene the previous frame's tint is this frame's: one node, read by the offset (no offset) and by the
  // temporal kind (an offset). Both count as reads, and the port with an offset keeps it from being elided, so the two
  // never disagree about its consumers or its fusion.
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph still = read_by_other_frame(*w.snapshot(), true, 0.1f), moving = read_by_other_frame(*w.snapshot(), true, 0.7f);
  std::size_t tints = 0;
  for (const Node& n : still.nodes()) tints += n.kind->id == "t.tint";
  EXPECT_EQ(tints, 1u);
  const Planned ps = plan_of(still, pr, w.r), pm = plan_of(moving, pr, w.r);
  ASSERT_TRUE(ps.plan && pm.plan) << ps.error << pm.error;
  EXPECT_EQ(ps.plan->nodes.size() + 1, pm.plan->nodes.size());  // a tint fewer (the fill is one node in both)
  for (const PlanNode& n : ps.plan->nodes) {
    if (n.shape.kind != "t.tint") continue;
    const PlanProduct& q = ps.plan->products[*n.main];
    EXPECT_EQ(n.frame, 0);
    EXPECT_EQ(q.reads, 2u);
    EXPECT_TRUE(q.offset_read);
    for (const PlanChain& c : ps.plan->chains) EXPECT_EQ(std::count(c.elides.begin(), c.elides.end(), *n.main), 0) << c.id;
  }
  for (Answer a : {Answer::Keep, Answer::Publish}) {
    const Instantiated is = instance_of(w, still, ps, pr, a), im = instance_of(w, moving, pm, pr, a);
    ASSERT_TRUE(is.instance && im.instance) << is.error << im.error;
    EXPECT_TRUE(taken(*is.instance, *ps.plan).empty()) << name(a);
    EXPECT_EQ(taken(*im.instance, *pm.plan).size(), a == Answer::Keep ? 1u : 0u) << name(a);
    // Run, the still frame produces its one tint once.
    FixedResolver res(w.td->device(), a);
    const InstanceContext ctx = w.context(still, ps.canonical, *ps.plan, pr, res);
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    std::size_t tint_passes = 0;
    for (const Unit& u : in.instance->units)
      for (const std::string& l : u.labels.passes) tint_passes += l.rfind("t.tint#", 0) == 0;
    EXPECT_EQ(tint_passes, 1u) << name(a);
    Runner run(*w.td);
    std::string e;
    EXPECT_FALSE(run.run(*in.instance, ctx, &e).empty()) << name(a) << ": " << e;
    run.release();
  }
}

TEST(Fusion, NotAcrossAFormWithNoRoundingFunction) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Planned p =
      plan_of(chain(*w.snapshot(), {{"t.rawtint", tint(0.1f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}}), pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_TRUE(p.plan->chains.empty());
}

// A one-element shutter list must not force a full overlay and picture between the resolve and output.
TEST(Fusion, SingletonCompositeReachesSinkOnlyWhenKept) {
  for (auto cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    World w(true, cls);
    std::string e;
    ASSERT_TRUE(fused(w.r, "direct", {{"engine.overlay2d", "standin.tier0", 0},
                                       {"engine.composite", "standin.composite", 1},
                                       {"engine.out.rgba8", "standin.encode", 0}}, true, &e)) << e;
    // A single overlay held across the shutter still passes through the running sum eight
    // times. A singleton kernel is not an implementation of that arithmetic.
    const Graph still = built(today_2d(*w.snapshot()));
    const ResolvedPreset exposure = w.preset({}, 8);
    const Planned held = plan_of(still, exposure, w.r);
    ASSERT_TRUE(held.plan) << held.error;
    EXPECT_TRUE(held.plan->chains.empty());
    const Instantiated broadcast = instance_of(w, still, held, exposure, Answer::Keep);
    ASSERT_TRUE(broadcast.instance) << broadcast.error;
    unsigned added = 0;
    for (const auto& label : broadcast.instance->units.back().labels.passes)
      if (label.find(".composite[") != std::string::npos) ++added;
    EXPECT_EQ(added, 8u);
    const ResolvedPreset pr = w.preset();
    for (bool ids : {false, true})
      for (bool cache : {false, true}) {
        const Graph g = built(today_2d(*w.snapshot(), ids, cache));
        const Planned p = plan_of(g, pr, w.r);
        ASSERT_TRUE(p.plan) << p.error;
        for (auto answer : {Answer::Keep, Answer::Read, Answer::Publish}) {
          const Instantiated in = instance_of(w, g, p, pr, answer);
          ASSERT_TRUE(in.instance) << in.error;
          // The cache write roots the encoded output, not the picture, so it keeps no picture: kept, the frame takes
          // the direct form with a cache write as without one. The ids root stays on the picture node, so where ids
          // are asked for the picture is still made (by the ids shadow), beside the direct form.
          const bool direct = answer == Answer::Keep && !ids;
          const Unit& host = in.instance->units.back();
          EXPECT_EQ(elided(*in.instance), answer == Answer::Keep ? 2u : 0u) << "ids " << ids << " cache " << cache;
          EXPECT_EQ(slot_of(host, "t.overlay.") < 0, direct) << "ids " << ids << " cache " << cache;
          EXPECT_EQ(slot_of(host, "t.picture.") < 0, direct) << "ids " << ids << " cache " << cache;
          EXPECT_GE(slot_of(host, "t.readback8."), 0);
        }
      }
  }
}

TEST(Fusion, OneReadPerViewDoesNotMakeAShutterAChain) {
  World w(true);
  std::string e;
  ASSERT_TRUE(fused(w.r, "view-step", {{"engine.view3d", "standin.abuf", 0},
                                        {"engine.composite", "standin.composite", 0}}, true, &e)) << e;
  for (unsigned steps : {1u, 2u, 8u}) {
    const ResolvedPreset pr = w.preset({}, steps);
    const Graph g = built(today_3d(*w.snapshot(), steps));
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    const Instantiated in = instance_of(w, g, p, pr, Answer::Keep);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& host = in.instance->units.back();
    EXPECT_EQ(elided(*in.instance), steps == 1 ? 1u : 0u);
    EXPECT_GE(slot_of(host, "t.overlay."), 0);  // the other port remains an input
    EXPECT_EQ(slot_of(host, "y10.v1.") < 0, steps == 1);
  }
}

// A reduction owns all sibling producers or none. Its callback must still be able
// to read the overlay, and its result must leave through the consumer's own slot.
FusedForm view_fold(unsigned steps) {
  FusedForm f;
  f.id = "test.view_fold";
  f.chain = {{"engine.view3d", "standin.abuf", 0}, {"engine.composite", "standin.composite", 0}};
  f.reduction_steps = steps;
  f.classes = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
  f.exec.plan = [steps](std::span<const NodeShape> links, const PlanContext&) {
    EXPECT_EQ(links.size(), steps + 1);
    Fragment result;
    result.passes = {pass("fold", gpu::PassKind::Compute,
                          {use(SlotRef::input(1, SlotRef::kStep, SlotRef::kAll, Port::Main, steps), gpu::Access::Read, gpu::kStageCompute),
                           use(SlotRef::output(Port::Main, SlotRef::kAll, steps), gpu::Access::Write, gpu::kStageCompute, 0, true)},
                          Axis::Step)};
    return result;
  };
  runs(f.exec, module("test.fold"));
  return f;
}

TEST(Fusion, OrderedReductionIsAtomicAcrossAllItsInputs) {
  World w(true);
  std::string e;
  ASSERT_TRUE(w.r.add_fused(view_fold(8), &e)) << e;
  const auto g = built(today_3d(*w.snapshot(), 8));
  const auto pr = w.preset({}, 8);
  const auto p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  ASSERT_EQ(p.plan->chains.size(), 1u);
  for (const auto answer : {Answer::Keep, Answer::Read, Answer::Publish}) {
    unsigned views = 0;
    const auto in = instance_of(w, g, p, pr, Answer::Keep, [&](const ProductRequest& req) {
      return req.label.starts_with("y10.") && ++views == 4 ? answer : Answer::Keep;
    });
    ASSERT_TRUE(in.instance) << in.error;
    const auto& u = in.instance->units.back();
    EXPECT_EQ(views, 8u);
    EXPECT_EQ(elided(*in.instance), answer == Answer::Keep ? 8u : 0u);
    EXPECT_EQ(slot_of(u, "y10.v1.") < 0, answer == Answer::Keep);
    EXPECT_GE(slot_of(u, "t.overlay."), 0);
    EXPECT_GE(slot_of(u, "t.picture."), 0);
  }
  const auto short_run = plan_of(built(today_3d(*w.snapshot(), 2)), w.preset({}, 2), w.r);
  ASSERT_TRUE(short_run.plan) << short_run.error;
  EXPECT_TRUE(short_run.plan->chains.empty());
}

TEST(Fusion, AReductionNeedsAnOrderedListAndItsExactArity) {
  World w(true);
  std::string e;
  EXPECT_FALSE(w.r.add_fused(view_fold(1), &e));
  auto f = view_fold(8);
  f.id = "scalar";
  f.chain = {{"engine.composite", "standin.composite", 0}, {"engine.out.rgba8", "standin.encode", 0}};
  EXPECT_FALSE(w.r.add_fused(std::move(f), &e));
}

// ---- A link's own step count (ChainLink::steps) --------------------------------------------------------------

/// The ids of the plan's chains of fused form `id`.
std::size_t chains_of(const Plan& P, const std::string& id) {
  std::size_t n = 0;
  for (const PlanChain& c : P.chains) n += c.id == id;
  return n;
}

// A composite -> output form written for one step does not match an eight-step composite (encode reads the picture
// through a single port, so the list guard never saw it): the plan holds the unfused lowering there, and the form at
// one step. A form with steps 0 matches at both.
TEST(Fusion, ALinksStepsMatchItsOwnShapesSteps) {
  for (std::uint32_t form_steps : {1u, 0u}) {
    World w(true);
    fused(w.r, "t.fuse.composite_out", {{"engine.composite", "standin.composite", 0, form_steps},
                                        {"engine.out.rgba8", "standin.encode", 0}});
    const Graph g = built(today_2d(*w.snapshot()));
    for (std::uint32_t steps : {1u, 8u}) {
      const Planned p = plan_of(g, w.preset({}, steps), w.r);
      ASSERT_TRUE(p.plan) << p.error;
      const bool match = form_steps == 0 || form_steps == steps;
      EXPECT_EQ(chains_of(*p.plan, "t.fuse.composite_out"), match ? 1u : 0u)
          << "a form for " << form_steps << " step(s), at " << steps;
    }
  }
}

// The registry's content hash covers a link's steps when it is not 0, and a fused form's item is as before at 0.
TEST(Fusion, ALinksStepsEnterTheRegistrysHashWhenNotZero) {
  const auto content = [](std::uint32_t steps) {
    World w(true);
    fused(w.r, "t.fuse.composite_out", {{"engine.composite", "standin.composite", 0, steps},
                                        {"engine.out.rgba8", "standin.encode", 0}});
    return w.r.content_hash();
  };
  EXPECT_NE(content(1), content(0));
  EXPECT_NE(content(8), content(1));
}

// A link whose kind can never have more than one step (no list port, no composite exposure) refuses steps above 1.
TEST(Fusion, AStepsAboveOneOnASingleStepKindIsRefusedByName) {
  World w(true);
  std::string e;
  EXPECT_FALSE(fused(w.r, "t.fuse.composite_out8", {{"engine.composite", "standin.composite", 0},
                                                    {"engine.out.rgba8", "standin.encode", 0, 8}}, true, &e));
  EXPECT_NE(e.find("link 1"), std::string::npos) << e;
  EXPECT_NE(e.find("engine.out.rgba8"), std::string::npos) << e;
  EXPECT_NE(e.find("8 steps"), std::string::npos) << e;
  EXPECT_TRUE(fused(w.r, "t.fuse.composite_out1", {{"engine.composite", "standin.composite", 0, 8},
                                                   {"engine.out.rgba8", "standin.encode", 0, 1}}, true, &e)) << e;
}

// A link names a kind and the group it replaces: another kind whose group has the same name, and the same kind resolved
// to another group, are neither.
TEST(Fusion, ALinkHoldsOnlyItsKindInItsGroup) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint" && kind != "t.rawtint") return std::nullopt;
    return impl(kind, kind + ".one", "same", {"t.rgba16", "", {}}, generic);
  };
  World w(false, DeviceClass::VulkanCore, o);
  add(w.r, impl("t.tint", "t.tint.two", "other", {"t.rgba16", "", {}}, generic));
  fused(w.r, "t.fuse.same", {{"t.tint", "same", 0}, {"t.offset", "t.offset", 0}});
  fused(w.r, "t.fuse.other", {{"t.tint", "other", 0}, {"t.offset", "t.offset", 0}});
  const auto ids = [&](const std::string& first) {
    const Planned p = plan_of(chain(*w.snapshot(), {{first, tint(0.1f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}}),
                              w.preset(), w.r);
    EXPECT_TRUE(p.plan) << p.error;
    return p.plan ? chain_ids(*p.plan) : std::vector<std::string>{"no plan"};
  };
  EXPECT_EQ(ids("t.tint"), std::vector<std::string>{"t.fuse.same"});
  EXPECT_EQ(ids("t.rawtint"), std::vector<std::string>{});
}

// ---- A link's absent inputs (ChainLink::absent), and an input no form may ignore ---------------------------------

/// Today's frame over the stand-ins with these views and overlays (by step selector; none: absent), an output root and
/// an ids root on the composite when asked. Graphs of it are alike but for the elements given.
Graph frame_of(const RegistrySnapshot& r, const std::vector<std::optional<std::uint32_t>>& views,
               const std::vector<std::optional<std::uint32_t>>& overlays, bool ids = false) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  std::map<std::uint32_t, NodeRef> view, overlay;  // one node a selector
  std::vector<Input> vs, os;
  for (const auto& k : overlays)
    if (k && !overlay.contains(*k))
      overlay.emplace(*k, b.add("engine.overlay2d", {Value::of(section("overlay " + std::to_string(*k))), Value::f32s(size), Value::f32s(std::array<float, 2>{})}));
  for (const auto& k : views)
    if (k && !view.contains(*k))
      view.emplace(*k, b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(*k)}, {{}}));
  for (const auto& k : views) vs.push_back(k ? Input::of(view.at(*k)) : Input::absent());
  for (const auto& k : overlays) os.push_back(k ? Input::of(overlay.at(*k)) : Input::absent());
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(vs), std::move(os)});
  b.picture(comp);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
  if (ids) b.root(RootKind::Ids, comp);
  return built(b.build());
}

/// A fused form whose one pass, on `repeat`, writes the last link's product (and each link's ids where they are
/// demanded) and names the input uses `reads` gives for the shapes.
FusedForm reading(std::string id, std::vector<ChainLink> chain,
                  std::function<std::vector<SlotRef>(std::span<const NodeShape>)> reads, Axis repeat = Axis::None) {
  FusedForm f;
  f.id = std::move(id);
  f.chain = std::move(chain);
  f.classes = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
  f.ids = true;
  f.exec.plan = [reads = std::move(reads), repeat](std::span<const NodeShape> s, const PlanContext&) {
    std::vector<UseTemplate> uses;
    for (const SlotRef& r : reads(s)) uses.push_back(use(r, gpu::Access::Read, gpu::kStageCompute));
    uses.push_back(use(SlotRef::output(Port::Main, SlotRef::kAll, std::uint32_t(s.size() - 1)), gpu::Access::Write,
                       gpu::kStageCompute, 0, repeat == Axis::Step));
    for (std::uint32_t l = 0; l < s.size(); ++l)
      if (s[l].ids)
        uses.push_back(use(SlotRef::output(Port::Ids, SlotRef::kAll, l), gpu::Access::Write, gpu::kStageCompute, 0,
                           repeat == Axis::Step));
    Fragment out;
    out.passes = {pass("main", gpu::PassKind::Compute, std::move(uses), repeat)};
    return out;
  };
  runs(f.exec, module("t.module." + f.id));
  return f;
}
SlotRef main_of(std::uint32_t link, std::uint32_t port, std::int32_t element = 0) {
  return SlotRef::input(port, element, SlotRef::kAll, Port::Main, link);
}
std::vector<SlotRef> nothing(std::span<const NodeShape>) { return {}; }

/// The whole flat frame, overlay to output, with the ports its composite needs absent.
std::vector<ChainLink> flat_chain(std::vector<std::uint32_t> absent) {
  return {{"engine.overlay2d", "standin.tier0", 0, 0, {0, 1, 2, 3, 4}},
          {"engine.composite", "standin.composite", 1, 1, std::move(absent)},
          {"engine.out.rgba8", "standin.encode", 0}};
}

void put(World& w, FusedForm f) {
  std::string e;
  ASSERT_TRUE(w.r.add_fused(std::move(f), &e)) << e;
}

/// A refusal of the unread input `port` of link `link` by the fused form `id`, on its last link's node.
void unread(const Planned& p, const std::string& id, std::uint32_t link, const std::string& element, const std::string& port,
            const std::string& last, bool with_ids = false) {
  defect_at(p, node_of(p, last), id);
  for (const std::string& part : {"fused form '" + id + "'", "no read of element " + element + " of port '" + port + "'",
                                  "of link " + std::to_string(link)})
    EXPECT_NE(p.error.find(part), std::string::npos) << part << " in: " << p.error;
  EXPECT_EQ(p.error.find(" with ids: ") != std::string::npos, with_ids) << p.error;
}

// N5's flat form reads no 3D view and says so: it matches the frame with none, and the same frame with a view wired in
// plans exactly as in a registry that lacks the form.
TEST(AbsentInputs, AFlatFormMatchesOnlyTheFrameWithNoView) {
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    World w(true, cls), without(true, cls);
    put(w, reading("t.flat", flat_chain({0}), nothing));
    for (const bool ids : {false, true}) {
      const Planned flat = plan_of(frame_of(*w.snapshot(), {std::nullopt}, {0}, ids), w.preset(), w.r);
      ASSERT_TRUE(flat.plan) << flat.error;
      ASSERT_EQ(chain_ids(*flat.plan), std::vector<std::string>{"t.flat"}) << "ids " << ids;
      EXPECT_EQ(flat.plan->chains[0].with_ids, ids);
      const Planned with = plan_of(frame_of(*w.snapshot(), {0}, {0}, ids), w.preset(), w.r);
      ASSERT_TRUE(with.plan) << with.error;
      EXPECT_TRUE(with.plan->chains.empty()) << "ids " << ids;
      const Planned as = plan_of(frame_of(*without.snapshot(), {0}, {0}, ids), without.preset(), without.r);
      ASSERT_TRUE(as.plan) << as.error;
      EXPECT_EQ(with.plan->print(), as.plan->print()) << "ids " << ids;
    }
  }
}

TEST(AbsentInputs, AFormThatWritesIdsIsNotWithoutThem) {
  World w(true);
  FusedForm f = reading("t.flat", flat_chain({0}), nothing);
  ASSERT_TRUE(f.ids);
  f.without_ids = true;
  std::string e;
  EXPECT_FALSE(w.r.add_fused(std::move(f), &e));
  EXPECT_NE(e.find("without_ids"), std::string::npos) << e;
}

// A form that says so is matched only where no link's ids are asked for: made beside it, they would run its first
// links' work a second time.
TEST(AbsentInputs, AFormWithoutIdsIsNoMatchWhereALinksIdsAreDemanded) {
  for (const bool without : {false, true}) {
    World w(true);
    FusedForm f = reading("t.flat", flat_chain({0}), nothing);
    f.ids = false;
    f.without_ids = without;
    put(w, std::move(f));
    for (const bool ids : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "without_ids " << without << " ids " << ids);
      const Planned p = plan_of(frame_of(*w.snapshot(), {std::nullopt}, {0}, ids), w.preset(), w.r);
      ASSERT_TRUE(p.plan) << p.error;
      EXPECT_EQ(chain_ids(*p.plan), without && ids ? std::vector<std::string>{} : std::vector<std::string>{"t.flat"});
    }
  }
}

// Every element of a listed port must be absent, wherever the present one is; an empty list has none present. The link
// is the chain's first, whose `port` (0, unused) is the listed one.
TEST(AbsentInputs, AListPortWithSomeElementsPresentDoesNotMatch) {
  World w(true);
  fused(w.r, "t.fuse.flat_out", {{"engine.composite", "standin.composite", 0, 0, {0}}, {"engine.out.rgba8", "standin.encode", 0}});
  using Views = std::vector<std::optional<std::uint32_t>>;
  for (const auto& [views, match] : std::vector<std::pair<Views, bool>>{{{std::nullopt, std::nullopt}, true},
                                                                        {{}, true},
                                                                        {{std::nullopt, 0}, false},
                                                                        {{0, std::nullopt}, false},
                                                                        {{0, 1}, false}}) {
    const Planned p = plan_of(frame_of(*w.snapshot(), views, {0, 1}), w.preset({}, 2), w.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(p.plan->chains.size(), match ? 1u : 0u) << views.size() << " views";
  }
}

/// fill -> two t.temporal nodes, the second's `prev` reading frame -1 of place "src" (inside the scene or not) -> t.stack.
Graph temporals(const RegistrySnapshot& r, bool present) {
  GraphBuilder b(r);
  std::optional<NodeRef> before;
  if (present) before = b.add("t.fill", den1(), {}, "src", -1);
  const NodeRef now = b.add("t.fill", den1(), {}, "src");
  const NodeRef one = b.add("t.temporal", amount(0.25f), {{Input::of(now)}, {Input::absent()}, {Input::absent()}});
  const NodeRef two = b.add("t.temporal", amount(0.5f), {{Input::of(now)}, {Input::frame(-1, "src", before)}, {Input::absent()}});
  const NodeRef sum = b.add("t.stack", {}, {{Input::of(one), Input::of(two)}});
  b.picture(sum);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(sum)}}));
  return built(b.build());
}

// An element of another frame outside the scene's is absent; one inside is present. In a reduction the list holds of
// every producer (one that has the input keeps the whole match away) and of the consumer.
TEST(AbsentInputs, AReductionMatchesOnlyWhereEveryLinksListHolds) {
  World w;
  FusedForm f = reading("t.fold.temporal", {{"t.temporal", "t.temporal", 0, 0, {2, 1}}, {"t.stack", "t.stack", 0}},
                        [](std::span<const NodeShape>) { return std::vector<SlotRef>{main_of(0, 0), main_of(1, 0)}; });
  f.reduction_steps = 2;
  put(w, std::move(f));
  for (const bool present : {false, true}) {
    const Planned p = plan_of(temporals(*w.snapshot(), present), w.preset(), w.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(p.plan->chains.size(), present ? 0u : 1u) << present;
  }
  World s(true);
  FusedForm fold = view_fold(8);
  fold.chain[1].absent = {1};
  put(s, std::move(fold));
  for (const bool overlay : {false, true}) {
    std::vector<std::optional<std::uint32_t>> views, overlays(8);
    for (std::uint32_t k = 0; k < 8; ++k) views.push_back(k);
    if (overlay) overlays[5] = 0;
    const Planned p = plan_of(frame_of(*s.snapshot(), views, overlays), s.preset({}, 8), s.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(p.plan->chains.size(), overlay ? 0u : 1u) << overlay;
  }
}

TEST(AbsentInputs, TheRegistryRefusesAPortThatCannotBeListed) {
  World w(true);
  const auto refused = [&](std::vector<ChainLink> chain, const std::vector<std::string>& says) {
    std::string e;
    EXPECT_FALSE(fused(w.r, "t.fuse.bad", std::move(chain), true, &e));
    for (const std::string& part : says) EXPECT_NE(e.find(part), std::string::npos) << part << " in: " << e;
  };
  refused(flat_chain({2}), {"'t.fuse.bad'", "link 1", "port 2", "'engine.composite'", "has not"});
  refused(flat_chain({0, 1}), {"link 1", "port 1", "'overlay'", "reads the previous link on"});
  refused({{"engine.composite", "standin.composite", 0}, {"engine.out.rgba8", "standin.encode", 0, 0, {1}}},
          {"link 1", "port 1", "'engine.out.rgba8'", "has not"});
  FusedForm fold = view_fold(8);
  fold.chain[1].absent = {0};
  std::string e;
  EXPECT_FALSE(w.r.add_fused(std::move(fold), &e));
  EXPECT_NE(e.find("'view3d', the port it reads the previous link on"), std::string::npos) << e;
  World t;
  EXPECT_FALSE(fused(t.r, "t.fuse.bad", {{"t.tint", "t.tint", 0, 0, {0}}, {"t.offset", "t.offset", 0}}, true, &e));
  EXPECT_NE(e.find("link 0 needs port 0 of kind 't.tint' absent, 'in', which cannot be absent"), std::string::npos) << e;
}

// The list is the form's identity: it enters the registry's content hash, by link and by port, and a form that lists
// none keeps its item (its bytes are pinned by FirstSame.TheShapeHashMemoKeyAndPlanHashAreAsBefore, whose registry
// holds six fused forms).
TEST(AbsentInputs, TheListEntersTheRegistrysHash) {
  const auto content = [](std::vector<ChainLink> chain) {
    World w(true);
    fused(w.r, "t.fuse.f", std::move(chain));
    return w.r.content_hash();
  };
  const auto pair = [](std::uint32_t steps, std::vector<std::uint32_t> absent) {
    return std::vector<ChainLink>{{"engine.composite", "standin.composite", 0, steps, std::move(absent)},
                                  {"engine.out.rgba8", "standin.encode", 0}};
  };
  const std::vector<ir::Hash> all{content(pair(0, {})), content(pair(0, {0})), content(pair(0, {1})),
                                  content(pair(0, {0, 1})), content(pair(1, {})), content(pair(1, {0}))};
  EXPECT_EQ(std::set<ir::Hash>(all.begin(), all.end()).size(), all.size());
  // The same port on the other link.
  const auto temporal = [](std::vector<std::uint32_t> first, std::vector<std::uint32_t> second) {
    World w;
    fused(w.r, "t.fuse.f", {{"t.temporal", "t.temporal", 0, 0, std::move(first)}, {"t.temporal", "t.temporal", 0, 0, std::move(second)}});
    return w.r.content_hash();
  };
  EXPECT_NE(temporal({1}, {}), temporal({}, {1}));
}

// A form that draws a frame without its view, and lists nothing, is refused by name where a view is wired in. Naming the
// view lifts it, listing the port keeps the form away, and the frame with no view was never refused.
TEST(AbsentInputs, AFormThatIgnoresAPresentInputIsRefusedByName) {
  const auto view = [](std::span<const NodeShape>) { return std::vector<SlotRef>{main_of(1, 0)}; };
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const bool ids : {false, true}) {
      World bad(true, cls), good(true, cls);
      put(bad, reading("t.flat", flat_chain({}), nothing));
      put(good, reading("t.flat", flat_chain({}), view));
      unread(plan_of(frame_of(*bad.snapshot(), {0}, {0}, ids), bad.preset(), bad.r), "t.flat", 1, "0", "view3d",
             "engine.out.rgba8");
      for (World* w : {&bad, &good}) {
        const Planned p = plan_of(frame_of(*w->snapshot(), {std::nullopt}, {0}, ids), w->preset(), w->r);
        ASSERT_TRUE(p.plan) << p.error;
        EXPECT_EQ(p.plan->chains.size(), 1u);
      }
      const Planned p = plan_of(frame_of(*good.snapshot(), {0}, {0}, ids), good.preset(), good.r);
      ASSERT_TRUE(p.plan) << p.error;
      EXPECT_EQ(p.plan->chains.size(), 1u);
    }
}

// The fragment that writes ids is held to it as the other is, and an input's ids alone are no use of it.
TEST(AbsentInputs, TheFragmentWithIdsReadsEveryInputToo) {
  for (const bool ids_only : {false, true}) {
    World w(true);
    put(w, reading("t.flat", flat_chain({}), [ids_only](std::span<const NodeShape> s) {
          if (!s[1].ids) return std::vector<SlotRef>{main_of(1, 0)};
          if (!ids_only) return std::vector<SlotRef>{};
          return std::vector<SlotRef>{SlotRef::input(0, 0, SlotRef::kAll, Port::Ids, 1)};
        }));
    const Planned plain = plan_of(frame_of(*w.snapshot(), {0}, {0}, false), w.preset(), w.r);
    EXPECT_TRUE(plain.plan) << plain.error;
    unread(plan_of(frame_of(*w.snapshot(), {0}, {0}, true), w.preset(), w.r), "t.flat", 1, "0", "view3d",
           "engine.out.rgba8", true);
  }
}

// A write of an input is no read of it.
TEST(AbsentInputs, AWriteOfAnInputIsNoReadOfIt) {
  for (const gpu::Access access : {gpu::Access::Write, gpu::Access::ReadWrite}) {
    World w(true);
    FusedForm f = reading("t.flat", flat_chain({}), nothing);
    f.exec.plan = [plan = f.exec.plan, access](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment out = plan(s, c);
      out.passes[0].uses.push_back(use(main_of(1, 0), access, gpu::kStageCompute));
      return out;
    };
    put(w, std::move(f));
    const Planned p = plan_of(frame_of(*w.snapshot(), {0}, {0}), w.preset(), w.r);
    if (access == gpu::Access::Write) unread(p, "t.flat", 1, "0", "view3d", "engine.out.rgba8");
    else EXPECT_TRUE(p.plan) << p.error;
  }
}

// Every present element of a list is an input: one a form leaves out is refused, but for one with the producer of an
// element it reads (InputShape::first_same); and a use on the Step axis reads what its pass repeats over, the last
// link's steps, which is one step of a two-step composite fused into its output.
TEST(AbsentInputs, EveryPresentElementOfAListIsRead) {
  const std::vector<ChainLink> chain{{"engine.composite", "standin.composite", 0}, {"engine.out.rgba8", "standin.encode", 0}};
  const auto first = [](std::span<const NodeShape>) { return std::vector<SlotRef>{main_of(0, 1, 0)}; };
  const auto step = [](std::span<const NodeShape>) { return std::vector<SlotRef>{main_of(0, 1, SlotRef::kStep)}; };
  World w(true), s(true), once(true);
  put(w, reading("t.first", chain, first));
  put(s, reading("t.step", chain, step, Axis::Step));
  put(once, reading("t.once", chain, step));
  const std::vector<std::optional<std::uint32_t>> none{std::nullopt, std::nullopt};
  const auto plan = [&](World& x, std::vector<std::optional<std::uint32_t>> overlays) {
    return plan_of(frame_of(*x.snapshot(), none, std::move(overlays)), x.preset({}, 2), x.r);
  };
  for (const auto& [x, id] : {std::pair<World*, std::string>{&w, "t.first"}, {&s, "t.step"}, {&once, "t.once"}}) {
    unread(plan(*x, {0, 1}), id, 0, "1", "overlay", "engine.out.rgba8");
    unread(plan(*x, {std::nullopt, 1}), id, 0, "1", "overlay", "engine.out.rgba8");
    for (const auto& overlays : {std::vector<std::optional<std::uint32_t>>{0, 0}, {0, std::nullopt}, none}) {
      const Planned p = plan(*x, overlays);
      ASSERT_TRUE(p.plan) << id << ": " << p.error;
      EXPECT_EQ(p.plan->chains.size(), 1u) << id;
    }
  }
}

// A reduction's inputs are its producers' and the consumer's other ports; an input shared with another producer is
// each one's own, since the fragment cannot know that they are one.
TEST(AbsentInputs, AReductionReadsEveryProducersInputs) {
  const auto fold = [](std::vector<SlotRef> reads) {
    FusedForm f = reading("t.fold.temporal", {{"t.temporal", "t.temporal", 0}, {"t.stack", "t.stack", 0}},
                          [reads](std::span<const NodeShape>) { return reads; });
    f.reduction_steps = 2;
    return f;
  };
  World one, both, all;
  put(one, fold({main_of(0, 0)}));
  put(both, fold({main_of(0, 0), main_of(1, 0)}));
  put(all, fold({main_of(0, 0), main_of(1, 0), main_of(1, 1)}));
  unread(plan_of(temporals(*one.snapshot(), false), one.preset(), one.r), "t.fold.temporal", 1, "0", "in", "t.stack");
  EXPECT_TRUE(plan_of(temporals(*both.snapshot(), false), both.preset(), both.r).plan);
  unread(plan_of(temporals(*both.snapshot(), true), both.preset(), both.r), "t.fold.temporal", 1, "0", "prev", "t.stack");
  EXPECT_TRUE(plan_of(temporals(*all.snapshot(), true), all.preset(), all.r).plan);
  World s(true);
  FusedForm f = reading("t.fold.view", {{"engine.view3d", "standin.abuf", 0}, {"engine.composite", "standin.composite", 0}},
                        nothing);
  f.reduction_steps = 2;
  put(s, std::move(f));
  unread(plan_of(frame_of(*s.snapshot(), {0, 1}, {0, 0}), s.preset({}, 2), s.r), "t.fold.view", 2, "0", "overlay",
         "engine.composite");
  // The consumer is the last link here, so a pass on the Step axis reads every step's overlay.
  World steps(true);
  put(steps, view_fold(2));
  const Planned p = plan_of(frame_of(*steps.snapshot(), {0, 1}, {0, 1}), steps.preset({}, 2), steps.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_EQ(p.plan->chains.size(), 1u);
}

// The check without a graph (check_declared_costs) names such a form too, hands a form that lists the port a shape with
// none on it, and finds nothing in one that reads the input.
TEST(AbsentInputs, TheCheckOfEveryDeclarationNamesAFormThatIgnoresAnInput) {
  const auto view = [](std::span<const NodeShape> s) {
    EXPECT_TRUE(s[1].inputs[0][0].type);
    return std::vector<SlotRef>{main_of(1, 0)};
  };
  const auto absent = [](std::span<const NodeShape> s) {
    EXPECT_FALSE(s[1].inputs[0][0].type);
    return std::vector<SlotRef>{};
  };
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    World bad(true, cls), good(true, cls), listed(true, cls);
    put(bad, reading("t.flat", flat_chain({}), nothing));
    put(good, reading("t.flat", flat_chain({}), view));
    put(listed, reading("t.flat", flat_chain({0}), absent));
    const std::vector<std::string> found = check_declared_costs(*bad.snapshot(), cls);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_NE(found[0].find("fused form 't.flat': it names no read of element 0 of port 'view3d' of link 1"), std::string::npos)
        << found[0];
    EXPECT_EQ(check_declared_costs(*good.snapshot(), cls), std::vector<std::string>{});
    EXPECT_EQ(check_declared_costs(*listed.snapshot(), cls), std::vector<std::string>{});
  }
}

TEST(Fusion, NotWhenUnfusedIsOn) {
  World w;
  const ResolvedPreset pr = w.preset({{"unfused", 1}});
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}}), pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_TRUE(p.plan->chains.empty());
}

TEST(Fusion, AModuleWithoutTheContractionMarkIsRefused) {
  {
    World w;
    std::string e;
    EXPECT_FALSE(fused(w.r, "t.fuse.unmarked", {{"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}}, false, &e));
    EXPECT_NE(e.find("noContract"), std::string::npos) << e;
  }
  {
    // A member of a group it replaces lacks the mark.
    ExecOptions o;
    o.replace = [](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.tint") return std::nullopt;
      return impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, generic, false);
    };
    World w(false, DeviceClass::VulkanCore, o);
    std::string e;
    EXPECT_FALSE(fused(w.r, "t.fuse.tint_offset", {{"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}}, true, &e));
    EXPECT_NE(e.find("noContract"), std::string::npos) << e;
    EXPECT_TRUE(fused(w.r, "t.fuse.fill_blur", {{"t.fill", "t.fill", 0}, {"t.blur", "t.blur", 0}}, true, &e)) << e;
  }
}

// What a driver makes of a module without the mark follows from its code and the entry it is made from. So a form may
// run one that the member it names runs too, and only that very code, by content: a module's name is no claim.
TEST(Fusion, AnUnmarkedModuleIsAdmittedOnlyWhereTheNamedMemberRunsTheSameCode) {
  const auto code = [](const std::string& id, std::uint8_t word) {
    auto m = std::make_shared<gpu::ShaderModule>(*module(id, false));
    m->spirv = {word, 0, 0, 0};
    m->msl = std::string(1, char('a' + word));
    return std::shared_ptr<const gpu::ShaderModule>(m);
  };
  const auto other_metal = [&] {
    auto m = std::make_shared<gpu::ShaderModule>(*code("t.raster", 1));
    m->msl += " ";
    return std::shared_ptr<const gpu::ShaderModule>(m);
  };
  const auto also_runs = [](Executable& x, const std::shared_ptr<const gpu::ShaderModule>& m, const std::string& entry, gpu::Constants constants) {
    x.modules.push_back(m);
    gpu::ComputePipelineDesc p{m, entry, m->id + "." + entry};
    p.constants = std::move(constants);
    x.pipelines.push_back(std::move(p));
  };
  const auto raster = code("t.raster", 1);
  struct Case {
    const char* what;
    std::string named;  // the member the first link names
    std::shared_ptr<const gpu::ShaderModule> module;
    std::string entry;
    bool admitted;
    gpu::Constants constants = {{"kWide", 1}};
  };
  const Case cases[] = {{"the member's module", "tint.raster", raster, "main", true},
                        {"a copy of its code under another name", "tint.raster", code("t.copy", 1), "main", true},
                        {"other code under its name", "tint.raster", code("t.raster", 2), "main", false},
                        {"other Metal code alone", "tint.raster", other_metal(), "main", false},
                        {"another entry of it", "tint.raster", raster, "second", false},
                        {"another value of its constant", "tint.raster", raster, "main", false, {{"kWide", 0}}},
                        {"no module of the member's", "tint.raster", module("t.raster", false), "main", false},
                        {"a link that names no member", "", raster, "main", false},
                        {"a link that names another", "t.tint", raster, "main", false}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    World w;
    Implementation member = impl("t.tint", "tint.raster", "own", {"t.rgba16", "", {}}, generic);
    also_runs(member.exec, raster, "main", {{"kWide", 1}});
    Implementation plain = impl("t.tint", "tint.plain", "own", {"t.rgba16", "", {}}, generic, false);
    add(w.r, member);
    add(w.r, plain);  // no link stands in for it, so its own module is no matter
    std::string e;
    const std::string group = c.named == "t.tint" ? "t.tint" : "own";
    const bool ok = fused(w.r, "t.fuse.raster", {{"t.tint", group, 0, 0, {}, c.named}, {"t.offset", "t.offset", 0}}, true, &e,
                          false, false, [&](const std::string&, Executable& x) { also_runs(x, c.module, c.entry, c.constants); });
    EXPECT_EQ(ok, c.admitted) << e;
    if (!c.admitted) EXPECT_NE(e.find("noContract"), std::string::npos) << e;
  }
}

// The other side of it: an unmarked module of the member that the form does not run is arithmetic the form replaces.
TEST(Fusion, AMemberTheFormNamesNeedsTheMarkOnWhatTheFormDoesNotRun) {
  for (const bool form_first : {false, true}) {
    SCOPED_TRACE(form_first);
    World w;
    std::string e;
    const auto member = [](const std::string& id, bool marked) { return impl("t.tint", id, "own", {"t.rgba16", "", {}}, generic, marked); };
    const auto form = [&](const std::string& id, const std::string& named) {
      return fused(w.r, id, {{"t.tint", "own", 0, 0, {}, named}, {"t.offset", "t.offset", 0}}, true, &e);
    };
    if (form_first) {
      EXPECT_TRUE(form("t.fuse.marked", "tint.marked")) << e;
      EXPECT_TRUE(form("t.fuse.unmarked", "tint.unmarked")) << e;
    }
    EXPECT_TRUE(w.r.add_implementation(member("tint.marked", true), &e)) << e;
    EXPECT_TRUE(w.r.add_implementation(member("tint.other", false), &e)) << e;
    EXPECT_EQ(w.r.add_implementation(member("tint.unmarked", false), &e), !form_first);
    if (!form_first) {
      EXPECT_TRUE(form("t.fuse.marked", "tint.marked")) << e;
      EXPECT_FALSE(form("t.fuse.unmarked", "tint.unmarked"));
    }
    EXPECT_NE(e.find("noContract"), std::string::npos) << e;
  }
}

// ---- Roots ----------------------------------------------------------------------------------------------------

/// The labels of the passes of the frame's unit from which the picture's main slot is reached through main products: a
/// read of an ids product or of a shadow production's slot is not followed, since ids feed only ids.
std::set<std::string> reaching_picture(const Instance& I, const Plan& P) {
  const Unit& u = I.units.back();
  const std::uint32_t q = *P.nodes[P.picture].main;
  const auto ids_side = [&](std::uint32_t s) {
    const SlotSite& x = u.slots[s];
    return x.role == SlotSite::Role::Product && (x.shadow || P.products[x.index].port == Port::Ids);
  };
  std::set<std::uint32_t> want;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == q) want.insert(s);
  std::set<std::string> out;
  for (std::size_t p = u.graph.passes.size(); p-- > 0;) {
    const gpu::PassDecl& d = u.graph.passes[p];
    bool reaches = false;
    for (std::uint32_t k = 0; k < d.useCount; ++k) {
      const gpu::UseDecl& use = u.graph.uses[d.firstUse + k];
      if (use.access != gpu::Access::Read && want.count(use.slot)) reaches = true;
    }
    if (!reaches) continue;
    out.insert(u.labels.passes[p]);
    for (std::uint32_t k = 0; k < d.useCount; ++k) {
      const gpu::UseDecl& use = u.graph.uses[d.firstUse + k];
      if (use.access != gpu::Access::Write && !ids_side(use.slot)) want.insert(use.slot);
    }
  }
  return out;
}

std::size_t shadow_passes(const Instance& I) {
  std::size_t n = 0;
  for (const Unit& u : I.units)
    for (const std::string& l : u.labels.passes) n += l.find(".shadow.") != std::string::npos;
  return n;
}

TEST(Roots, TheIdsAndCacheRootsLeaveThePicturesPassesUnchangedUnderEveryAnswer) {
  World s(true);
  const ResolvedPreset pr = s.preset({}, 2);
  for (Answer a : {Answer::Keep, Answer::Publish, Answer::Read}) {
    std::optional<std::set<std::string>> base;
    for (int ids = 0; ids < 2; ++ids)
      for (int cache = 0; cache < 2; ++cache) {
        const Graph g = built(today_3d(*s.snapshot(), 2, ids, cache));
        const Planned p = plan_of(g, pr, s.r);
        ASSERT_TRUE(p.plan) << p.error;
        const Instantiated in = instance_of(s, g, p, pr, a);
        ASSERT_TRUE(in.instance) << in.error;
        const std::set<std::string> passes = reaching_picture(*in.instance, *p.plan);
        EXPECT_FALSE(passes.empty());
        if (!base) base = passes;
        else EXPECT_EQ(passes, *base) << name(a) << ", ids " << ids << ", cache " << cache;
      }
  }
}

/// fill -> t.ids_shared (A) -> t.ids_offset (B) -> blur (the picture) -> encode, with an ids root on B when asked: a
/// chain that fuses across A, a `shared` product, where A is kept.
Graph ids_chain(const RegistrySnapshot& r, bool ids) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(f)}});
  const NodeRef o = b.add("t.ids_offset", amount(0.5f), {{Input::of(a)}});
  const NodeRef bl = b.add("t.blur", amount(1), {{Input::of(o)}});
  b.picture(bl);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(bl)}}));
  if (ids) b.root(RootKind::Ids, o);
  return built(b.build());
}

TEST(Roots, AnIdsDemandNeverChangesHowTheMainProductsAreLowered) {
  for (bool fused_ids : {false, true}) {
    ExecOptions o;
    o.fused_ids = fused_ids;
    World w(false, DeviceClass::VulkanCore, o);
    const ResolvedPreset pr = w.preset();
    const Graph plain = ids_chain(*w.snapshot(), false), with = ids_chain(*w.snapshot(), true);
    const Planned pp = plan_of(plain, pr, w.r), pw = plan_of(with, pr, w.r);
    ASSERT_TRUE(pp.plan && pw.plan) << pp.error << pw.error;
    // A, whose ids are demanded, is asked of the resolver as without the root.
    for (const PlanNode& n : pw.plan->nodes)
      if (n.shape.kind == "t.ids_shared") {
        EXPECT_TRUE(n.shape.ids);
        EXPECT_EQ(pw.plan->products[*n.main].storage, Storage::Shared);
      }
    for (Answer a : {Answer::Keep, Answer::Publish, Answer::Read}) {
      const std::string where = std::string(name(a)) + (fused_ids ? ", the fused form writes ids" : "");
      const Instantiated ip = instance_of(w, plain, pp, pr, a), iw = instance_of(w, with, pw, pr, a);
      ASSERT_TRUE(ip.instance && iw.instance) << where << ": " << ip.error << iw.error;
      EXPECT_EQ(reaching_picture(*iw.instance, *pw.plan), reaching_picture(*ip.instance, *pp.plan)) << where;
      // The fusion decision reads the shape and the answer only.
      EXPECT_EQ(taken(*iw.instance, *pw.plan), taken(*ip.instance, *pp.plan)) << where;
      EXPECT_EQ(taken(*iw.instance, *pw.plan).size(), a == Answer::Keep ? 1u : 0u) << where;
      // Ids need one more production of each node whose main product was read, published or elided by a fused form
      // that does not write ids, and of the inputs those read that the frame does not hold.
      const std::size_t shadows = shadow_passes(*iw.instance);
      if (a == Answer::Keep) EXPECT_EQ(shadows, fused_ids ? 0u : 2u) << where;  // B's ids and A's elided product
      else EXPECT_EQ(shadows, 2u) << where;  // A's and the fill's (A is read or published, so the fill is not here)
      EXPECT_EQ(shadow_passes(*ip.instance), 0u) << where;
      if (a == Answer::Read) continue;  // nothing produced the products read
      FixedResolver res(w.td->device(), a);
      const InstanceContext ctx = w.context(with, pw.canonical, *pw.plan, pr, res);
      const Instantiated in = instantiate(ctx);
      ASSERT_TRUE(in.instance) << where << ": " << in.error;
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
      EXPECT_FALSE(out.empty()) << where << ": " << e;
      run.release();
    }
  }
}

TEST(Roots, ANodeAskedForIdsIsAskedOfTheResolverAndItsIdsAreFrameLocal) {
  World s(true);
  const ResolvedPreset pr = s.preset({}, 2);
  const Graph g = built(today_3d(*s.snapshot(), 2, true, false));
  const Planned p = plan_of(g, pr, s.r);
  ASSERT_TRUE(p.plan) << p.error;
  for (std::size_t i = 0; i < p.plan->nodes.size(); ++i) {
    const PlanNode& n = p.plan->nodes[i];
    if (n.shape.kind != "engine.view3d" && n.shape.kind != "engine.overlay2d") continue;
    // The composite reads the ids of its first step's view alone (IdsRead, below).
    if (n.shape.kind == "engine.view3d" && g.nodes()[p.canonical.graph_node[i]].params[2].u != 0) {
      EXPECT_FALSE(n.shape.ids);
      continue;
    }
    EXPECT_TRUE(n.shape.ids) << n.shape.kind;
    ASSERT_TRUE(n.main && n.ids) << n.shape.kind;
    EXPECT_EQ(p.plan->products[*n.main].storage, Storage::Shared) << n.shape.kind;
    EXPECT_EQ(p.plan->products[*n.ids].storage, Storage::Local) << n.shape.kind;
  }
  // Asked to read everything, the resolver is asked for the views and the overlay; their main products are read, and
  // their ids made by shadow productions in the frame, into frame-local slots.
  FixedResolver res(s.td->device(), Answer::Read);
  const Instantiated in = instantiate(s.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(res.asked.size(), 3u);
  ASSERT_EQ(in.instance->units.size(), 1u);
  const Unit& u = in.instance->units[0];
  for (const char* part : {"engine.view3d#0.ids.v1.entity", "engine.overlay2d#2.ids.v1.entity"}) {
    const std::int64_t sl = slot_of(u, part);
    ASSERT_GE(sl, 0) << part;
    EXPECT_EQ(u.graph.slots[std::size_t(sl)].own, gpu::Ownership::FrameLocal) << part;
  }
  const std::int64_t main = slot_of(u, "engine.view3d#0.y10.v1.ow");
  ASSERT_GE(main, 0);
  EXPECT_EQ(u.graph.slots[std::size_t(main)].own, gpu::Ownership::SharedDerived);
  EXPECT_GE(slot_of(u, "engine.view3d#0.shadow.y10.v1.ow"), 0);
  EXPECT_GT(shadow_passes(*in.instance), 0u);
}

// ---- Which elements' ids a node reads ------------------------------------------------------------------------

/// The hash of a plan's print without what a plan lowered before them did not print: the tuning fields `band_bytes`
/// (L8), `dispatch_ns` and `abreast_bytes`, and each pass's estimate and cut axis (Cost, CutAxis), printed at the end of its line. With
/// no regional implementation registered and no bound on vulkan_core, nothing else of a plan changes with them.
std::string hash_before_band_bytes(const Plan& p) {
  std::string s = p.print();
  for (const char* field : {" band_bytes=", " dispatch_ns=", " abreast_bytes="}) {
    const std::size_t at = s.find(field);
    if (at != std::string::npos) s.erase(at, s.find_first_of(" \n", at + 1) - at);
  }
  for (const char* tail : {" cost ", " cut "})
    for (std::size_t at = s.find(tail); at != std::string::npos; at = s.find(tail, at)) s.erase(at, s.find('\n', at) - at);
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}).hex().substr(0, 16);
}

/// The shape's hash and the plan's hash of each graph whose kinds read every element's ids, or whose ports read one
/// element each: pinned at the commit before a kind could declare which elements' ids it reads. A compatibility test,
/// which passes there as here (the plan's hash taken without band_bytes, dispatch_ns, abreast_bytes and the
/// estimates, which came later).
/// Re-pinned when engine.view3d gained its list of surfaces: the hashes of a view, and of what reads one, moved. Re-pinned when
/// engine.overlay2d gained its list of kept layers: the same for the overlay. And when it gained the pictures that a frame draws for itself.
TEST(IdsRead, EveryGraphWhoseKindsReadEveryElementPlansAsBefore) {
  std::vector<std::string> got;
  const auto pin = [&](const std::string& name, World& w, const Graph& g, const ResolvedPreset& pr) {
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << name << ": " << p.error;
    got.push_back(name + " " + p.canonical.shape.hash.hex().substr(0, 16) + " " + hash_before_band_bytes(*p.plan));
  };
  World w;
  const ResolvedPreset pr = w.preset();
  pin("test graph of 40", w, built(test_graph(*w.snapshot(), 40)), pr);
  pin("shared chain", w, shared_chain(*w.snapshot()), pr);
  pin("three segments", w, three_segments(*w.snapshot()), pr);
  pin("ids chain", w, ids_chain(*w.snapshot(), true), pr);
  World s(true);
  const ResolvedPreset p1 = s.preset();
  pin("today 2d with ids", s, built(today_2d(*s.snapshot(), true, true)), p1);
  pin("today 3d at one step with ids", s, built(today_3d(*s.snapshot(), 1, true, true)), p1);
  EXPECT_EQ(got, (std::vector<std::string>{
                     "test graph of 40 c94c6b4e293885f2 08cb4cd8f404bb5f",
                     "shared chain b4f12bb5d40e48c7 5312d87bf6c7aa74",
                     "three segments 68709ffa32e753d0 44fecbb00034b26e",
                     "ids chain 3efcb2e2dcb0784a be5a17a46cbd6c4f",
                     "today 2d with ids 86c015f4ede1da5a b0218ceb73eda023",
                     "today 3d at one step with ids 775e01bdd509d1f4 232078a4a6443272",
                 }));
  // At eight steps with no ids asked for, the plan is as before too. Every value here is main's own, printed by the
  // same graphs at main without this change (3885a2a97): the plan print's tuning line carries main's stream_steps. Re-pinned
// with output kinds (engine.encode became engine.out.rgba8, and the cache write roots it): the kind ids and roots in the
// plan print changed, and the shape hashes of graphs holding that node with them.
  const Planned eight = plan_of(built(today_3d(*s.snapshot(), 8)), s.preset({}, 8), s.r);
  ASSERT_TRUE(eight.plan) << eight.error;
  EXPECT_EQ(hash_before_band_bytes(*eight.plan), "45a39db1c5730625");
}

// A slot declared lifetime-local (SlotTemplate::lifetime_local) is marked in the plan's print, so the plan's hash
// moves for a graph whose fragments declare one and for no other: today's 2D frame holds no view and plans as before
// when the stand-in view's "heads" is declared; today's 3D frame, which holds views, prints the mark.
TEST(LifetimeLocal, ThePlanPrintMarksADeclaredSlotAndOnlyGraphsThatHoldOneMove) {
  World plain(true);
  ExecOptions o;
  o.wrap = lifetime_local("standin.abuf", 5);
  World flagged(true, gpu::DeviceClass::VulkanCore, o);
  const ResolvedPreset a = plain.preset(), b = flagged.preset();
  const Planned d2a = plan_of(built(today_2d(*plain.snapshot())), a, plain.r);
  const Planned d2b = plan_of(built(today_2d(*flagged.snapshot())), b, flagged.r);
  const Planned d3a = plan_of(built(today_3d(*plain.snapshot(), 1)), a, plain.r);
  const Planned d3b = plan_of(built(today_3d(*flagged.snapshot(), 1)), b, flagged.r);
  for (const Planned* p : {&d2a, &d2b, &d3a, &d3b}) ASSERT_TRUE(p->plan) << p->error;
  EXPECT_EQ(d2a.plan->print(), d2b.plan->print());
  EXPECT_EQ(d2a.plan->hash(), d2b.plan->hash());
  EXPECT_EQ(d3a.plan->print().find("lifetime-local"), std::string::npos);
  const std::string printed = d3b.plan->print();
  EXPECT_NE(printed.find("slot 5 heads bytes mem 0 lifetime-local\n"), std::string::npos) << printed;
  EXPECT_EQ(printed.find("slot 6 nodes bytes mem 0 lifetime-local"), std::string::npos) << "only the declared slot";
  EXPECT_NE(d3a.plan->hash(), d3b.plan->hash());
}

/// The ids products of the plan's nodes of `kind`.
std::size_t ids_products(const Plan& P, std::string_view kind) {
  std::size_t n = 0;
  for (const PlanProduct& q : P.products) n += q.port == Port::Ids && P.nodes[q.node].shape.kind == kind;
  return n;
}

// engine.composite composites ids at the shutter's first step only and declares the first element of each port: at
// eight distinct views, one view's ids are demanded, not eight.
TEST(IdsRead, AtEightStepsOnlyElementZerosNodesAreDemanded) {
  World s(true);
  const Graph g = built(today_3d(*s.snapshot(), 8, true, true));
  const Canonical c = canonical(g);
  EXPECT_EQ(demanded_views(g, c), (std::set<std::uint32_t>{0}));
  EXPECT_TRUE(demanded(c, "engine.overlay2d"));
  EXPECT_TRUE(demanded(c, "engine.composite"));
  const Planned p = plan_of(g, s.preset({}, 8), s.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_EQ(ids_products(*p.plan, "engine.view3d"), 1u);
  EXPECT_EQ(ids_products(*p.plan, "engine.overlay2d"), 1u);
  EXPECT_EQ(ids_products(*p.plan, "engine.composite"), 1u);
}

TEST(IdsRead, AnIdsRootOnAnotherStepsViewIsStillDemanded) {
  World s(true);
  const Graph both = views(*s.snapshot(), 8, {}, {3});
  EXPECT_EQ(demanded_views(both, canonical(both)), (std::set<std::uint32_t>{0, 3}));
  // With no ids root on the composite, the view the root names and nothing the composite reads.
  const Graph alone = views(*s.snapshot(), 8, {}, {3}, false);
  const Canonical c = canonical(alone);
  EXPECT_EQ(demanded_views(alone, c), (std::set<std::uint32_t>{3}));
  EXPECT_FALSE(demanded(c, "engine.overlay2d"));
  EXPECT_FALSE(demanded(c, "engine.composite"));
  for (const Graph* g : {&both, &alone}) {
    const Planned p = plan_of(*g, s.preset({}, 8), s.r);
    EXPECT_TRUE(p.plan) << p.error;
  }
}

TEST(IdsRead, ABroadcastNodeIsDemandedOnceThroughTheElementThatReachesIt) {
  World s(true);
  // The overlay on every step: demanded through element 0, one ids product.
  const Graph every = views(*s.snapshot(), 8);
  EXPECT_TRUE(demanded(canonical(every), "engine.overlay2d"));
  const Planned p = plan_of(every, s.preset({}, 8), s.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_EQ(ids_products(*p.plan, "engine.overlay2d"), 1u);
  // The overlay on every step but the first: no element the composite reads the ids of reaches it.
  std::vector<bool> on(8, true);
  on[0] = false;
  const Graph late = views(*s.snapshot(), 8, on);
  EXPECT_FALSE(demanded(canonical(late), "engine.overlay2d"));
  const Planned q = plan_of(late, s.preset({}, 8), s.r);
  ASSERT_TRUE(q.plan) << q.error;
  EXPECT_EQ(ids_products(*q.plan, "engine.overlay2d"), 0u);
}

// ---- The plan memo tells declarations apart -----------------------------------------------------------------

constexpr IdsRead first_ids() { return IdsRead::First; }
constexpr IdsRead all_ids() { return IdsRead::All; }

/// Registers `id`: a kind with an ids port and two list ports, `a` and `b`, declared `on_a` and `on_b`, whose one
/// implementation reads the ids of exactly the elements its node's kind declares.
void add_selector(Registry& r, const std::string& id, IdsRead on_a, IdsRead on_b) {
  NodeKind k;
  k.id = id;
  k.stage = Stage::Frame;
  PortDecl a = port("a", display()), b = port("b", display());
  a.list = b.list = true;
  a.ids_reads = on_a;
  b.ids_reads = on_b;
  k.inputs = {a, b};
  k.output = as_port(0);
  k.ids = true;
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  add(r, impl(id, id, "", {"t.rgba16", "t.ids", {}}, [](std::span<const NodeShape> s, const PlanContext&) {
    const NodeShape& n = s[0];
    std::vector<UseTemplate> uses;
    for (std::uint32_t p = 0; p < n.inputs.size(); ++p)
      for (std::uint32_t x = 0; x < n.inputs[p].size(); ++x) {
        uses.push_back(use(SlotRef::input(p, std::int32_t(x)), gpu::Access::Read, gpu::kStageCompute));
        if (n.ids && n.inputs[p][x].ids_read)
          uses.push_back(use(SlotRef::input(p, std::int32_t(x), SlotRef::kAll, Port::Ids), gpu::Access::Read,
                             gpu::kStageCompute));
      }
    uses.push_back(use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute));
    if (n.ids) uses.push_back(use(SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute));
    Fragment f;
    f.passes.push_back(pass("main", gpu::PassKind::Compute, std::move(uses)));
    return f;
  }));
  line(r, id, {id});
}

/// fill -> four t.ids_offset nodes, two on each of `kinds`' ports, every one under an ids root of its own, so that
/// whatever a port declares, the demanded ids are the same; the first kind is the picture, each under an ids root.
Graph selected(const RegistrySnapshot& r, const std::vector<std::string>& kinds) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  std::vector<NodeRef> in;
  for (int k = 0; k < 4; ++k) in.push_back(b.add("t.ids_offset", amount(0.125f * float(k + 1)), {{Input::of(f)}}));
  std::vector<NodeRef> sel;
  for (const std::string& kind : kinds)
    sel.push_back(b.add(kind, {}, {{Input::of(in[0]), Input::of(in[1])}, {Input::of(in[2]), Input::of(in[3])}}));
  b.picture(sel[0]);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(sel[0])}}));
  for (NodeRef n : in) b.root(RootKind::Ids, n);
  for (NodeRef n : sel) b.root(RootKind::Ids, n);
  return built(b.build());
}

/// The plan of `g` from a memo, beside its cold lowering under the same registry: both, or a failure.
struct MemoAndCold {
  ShapedPlan memo;
  Planned cold;
};
MemoAndCold memo_and_cold(PlanMemo& memo, World& w, const Graph& g) {
  const ResolvedPreset pr = w.preset();
  return {memo.get(g, pr, *w.snapshot()), plan_of(g, pr, w.r)};
}

// Two registries that differ only in which elements' ids one port reads share one memo: each gets its own plan, the
// one a cold lowering under it gives.
TEST(IdsRead, TwoRegistriesThatDifferOnlyInOnePortsDeclarationGetTheirOwnPlans) {
  World a, b;
  add_selector(a.r, "t.select", first_ids(), all_ids());
  add_selector(b.r, "t.select", all_ids(), all_ids());
  PlanMemo memo;
  const Graph ga = selected(*a.snapshot(), {"t.select"}), gb = selected(*b.snapshot(), {"t.select"});
  const MemoAndCold pa = memo_and_cold(memo, a, ga), pb = memo_and_cold(memo, b, gb);
  ASSERT_TRUE(pa.memo.plan && pb.memo.plan && pa.cold.plan && pb.cold.plan) << pa.memo.error << pb.memo.error;
  EXPECT_EQ(pa.memo.canonical->shape.hash, pb.memo.canonical->shape.hash) << "the same demanded ids";
  EXPECT_FALSE(*pa.memo.plan == *pb.memo.plan);
  EXPECT_TRUE(*pa.memo.plan == *pa.cold.plan);
  EXPECT_TRUE(*pb.memo.plan == *pb.cold.plan);
}

// The advisor's case: First on port a and All on b, against the swap. The demanded nodes are the same under both; only
// which uses may bind ids differs, so only the memo key can tell them apart.
TEST(IdsRead, TwoRegistriesThatSwapTwoPortsDeclarationsGetTheirOwnPlans) {
  World a, b;
  add_selector(a.r, "t.select", first_ids(), all_ids());
  add_selector(b.r, "t.select", all_ids(), first_ids());
  PlanMemo memo;
  const Graph ga = selected(*a.snapshot(), {"t.select"}), gb = selected(*b.snapshot(), {"t.select"});
  const MemoAndCold pa = memo_and_cold(memo, a, ga), pb = memo_and_cold(memo, b, gb);
  ASSERT_TRUE(pa.memo.plan && pb.memo.plan && pa.cold.plan && pb.cold.plan) << pa.memo.error << pb.memo.error;
  EXPECT_EQ(pa.memo.canonical->shape.hash, pb.memo.canonical->shape.hash) << "the same demanded ids";
  EXPECT_FALSE(*pa.memo.plan == *pb.memo.plan);
  EXPECT_TRUE(*pa.memo.plan == *pa.cold.plan);
  EXPECT_TRUE(*pb.memo.plan == *pb.cold.plan);
  // The uses that may bind ids: port a's first element and both of b's under A; a's both and b's first under B.
  const auto read = [](const Plan& P) {
    std::vector<int> out;
    for (const PlanNode& n : P.nodes)
      if (n.shape.kind == "t.select")
        for (const auto& port : n.shape.inputs)
          for (const InputShape& in : port) out.push_back(in.ids_read);
    return out;
  };
  EXPECT_EQ(read(*pa.memo.plan), (std::vector<int>{1, 0, 1, 1}));
  EXPECT_EQ(read(*pb.memo.plan), (std::vector<int>{1, 1, 1, 0}));
}

// Inside one registry, two kinds that differ only in that declaration, on one graph: each node reads as its kind says.
TEST(IdsRead, TwoKindsThatDifferOnlyInOnePortsDeclarationKeepTheirOwnInOneGraph) {
  World w;
  add_selector(w.r, "t.select.first", first_ids(), all_ids());
  add_selector(w.r, "t.select.all", all_ids(), all_ids());
  PlanMemo memo;
  const Graph g = selected(*w.snapshot(), {"t.select.first", "t.select.all"});
  const MemoAndCold p = memo_and_cold(memo, w, g);
  ASSERT_TRUE(p.memo.plan && p.cold.plan) << p.memo.error << p.cold.error;
  EXPECT_TRUE(*p.memo.plan == *p.cold.plan);
  for (const PlanNode& n : p.memo.plan->nodes)
    if (n.shape.kind.rfind("t.select", 0) == 0)
      EXPECT_EQ(n.shape.inputs[0][1].ids_read, n.shape.kind == "t.select.all") << n.shape.kind;
}

// ---- Which earlier element of a port has the same producer -----------------------------------------------------

constexpr std::uint32_t kNone = ~0u;

/// Today's 3D frame at `view_of.size()` steps over the stand-ins, wired per step: step k reads view `view_of[k]` and
/// overlay `overlay_of[k]` (kNone: absent), each distinct number one node, so a number repeated is one node held over
/// those steps; the composite, an encode root.
Graph wired(const RegistrySnapshot& r, const std::vector<std::uint32_t>& view_of, const std::vector<std::uint32_t>& overlay_of) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  std::map<std::uint32_t, NodeRef> views, overlays;
  std::vector<Input> vs, os;
  for (std::size_t k = 0; k < view_of.size(); ++k) {
    const std::uint32_t v = view_of[k], o = overlay_of[k];
    if (!views.contains(v))
      views.emplace(v, b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(v)}, {{}}));
    if (o != kNone && !overlays.contains(o))
      overlays.emplace(o, b.add("engine.overlay2d", {Value::of(section("overlay " + std::to_string(o))), Value::f32s(size), Value::f32s(std::array<float, 2>{})}));
    vs.push_back(Input::of(views.at(v)));
    os.push_back(o == kNone ? Input::absent() : Input::of(overlays.at(o)));
  }
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(vs), std::move(os)});
  b.picture(comp);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
  return built(b.build());
}

/// The graphs below, under the presets they are planned at.
struct FirstSameCase {
  std::string name;
  std::function<Graph(const RegistrySnapshot&)> graph;
  std::uint32_t steps;
  bool standins = true;  // today's kinds' stand-ins; the t.* kinds otherwise
};
std::vector<FirstSameCase> first_same_cases() {
  const std::vector<std::uint32_t> eight{0, 1, 2, 3, 4, 5, 6, 7}, one(8, 0);
  return {
      {"moving overlay, one view", [=](const RegistrySnapshot& r) { return wired(r, one, eight); }, 8},
      {"today 3d at eight steps", [](const RegistrySnapshot& r) { return built(today_3d(r, 8)); }, 8},
      {"partial repeat", [](const RegistrySnapshot& r) { return wired(r, {0, 1, 2, 2, 2, 5, 6, 7}, {0, 0, kNone, kNone, 0, 1, 1, 0}); }, 8},
      {"other frames, still", [](const RegistrySnapshot& r) { return built(temporal_frame(r, 0, 2, SceneFrames{0, 10}, true)); }, 1, false},
  };
}

/// The shape's hash, the plan's memo key and the plan's hash of each graph here: pinned at the commit before
/// InputShape::first_same (99f3e6a18), which enters none of them. A compatibility test, which passes there as here.
/// Re-pinned with output kinds: the three graphs over today's kinds hold engine.out.rgba8 where they held engine.encode
/// (their shape hash, plan hash, and the memo key's preset part, whose test line names the output kind, moved), and
/// the registry's content changed in both worlds (the memo key's registry part).
/// Re-pinned when engine.view3d gained its list of surfaces: the hashes of a view, and of what reads one, moved. And the same when
/// engine.overlay2d gained its list of kept layers, and its views.
/// Re-pinned with engine.out.surface10: the registry's content alone.
/// Schema 39 moved the preset part.
/// Re-pinned with the look film as the presets' own view transform: the memo key's preset part moved, nothing else.
/// Again with the look the frame's own, the presets' empty, and a parameter of engine.composite: the preset and the
/// registry parts moved.
/// And with y10.v3, a form more: the registry part alone.
/// And with a fifth port of engine.overlay2d (`soft`): all but the preset and tuning parts, where there is an overlay.
/// And with a fourth port of engine.layers2d (`soft`) beside its views: the registry part alone.
TEST(FirstSame, TheShapeHashMemoKeyAndPlanHashAreAsBefore) {
  std::vector<std::string> got;
  for (const FirstSameCase& c : first_same_cases()) {
    World s(c.standins);
    const ResolvedPreset pr = s.preset({}, c.steps);
    const Planned p = plan_of(c.graph(*s.snapshot()), pr, s.r);
    ASSERT_TRUE(p.plan) << c.name << ": " << p.error;
    const PlanKey k = plan_key(p.canonical.shape, pr, *s.snapshot());
    got.push_back(c.name + " " + p.canonical.shape.hash.hex().substr(0, 16) + " key " + k.shape.hex().substr(0, 8) +
                  k.preset.hex().substr(0, 8) + k.tuning.hex().substr(0, 8) + k.registry.hex().substr(0, 8) + " " +
                  hash_before_band_bytes(*p.plan));
  }
  // Merged with #387 (runs of regional nodes): `band_bytes` joined the tuning (the memo key's tuning part moved, and
  // the plan print's tuning line, so the plan hash is taken as before band_bytes) and the runs kinds joined the
  // registry (its part moved). The shape hashes and preset parts hold. Merged with the bound on one dispatch:
  // `dispatch_ns` joined the tuning and the registry's tuning names (the memo key's tuning and registry parts moved);
  // the plan hash is taken without it and without the passes' estimates, and holds, as do the shape and preset parts.
  // `abreast_bytes` joined the tuning the same way.
  // `engine.view3d`'s stored view without its depth is another form of the registry (its part moved).
  // So is the one that begins with the light of its tiles.
  EXPECT_EQ(got, (std::vector<std::string>{
                     "moving overlay, one view f724fece5c3e98c6 key f724fecef5002531a4681a60e87ed881 e3ac3424efa4dfdb",
                     "today 3d at eight steps 2be61626e9139c0d key 2be61626f5002531a4681a60e87ed881 45a39db1c5730625",
                     "partial repeat 6708521a72d1ecf2 key 6708521af5002531a4681a60e87ed881 74508cc40b7d2991",
                     "other frames, still 373907566b37022b key 373907565368d06ea4681a60f848a93c 839c7032862f8dd7",
                 }));
}

/// Each port's first_same of the plan's node of `kind`, per port, per element.
std::vector<std::vector<std::uint32_t>> first_same(const Plan& P, std::string_view kind) {
  std::vector<std::vector<std::uint32_t>> out;
  for (const PlanNode& n : P.nodes)
    if (n.shape.kind == kind)
      for (const auto& port : n.shape.inputs) {
        out.emplace_back();
        for (const InputShape& in : port) out.back().push_back(in.first_same);
      }
  return out;
}

/// first_same of each case's node that reads the lists, as a cold plan and the memo give it.
std::vector<std::vector<std::uint32_t>> first_same_of(const FirstSameCase& c, std::string_view kind) {
  World s(c.standins);
  const ResolvedPreset pr = s.preset({}, c.steps);
  const Graph g = c.graph(*s.snapshot());
  const Planned p = plan_of(g, pr, s.r);
  PlanMemo memo;
  const ShapedPlan m = memo.get(g, pr, *s.snapshot());
  if (!p.plan || !m.plan) {
    ADD_FAILURE() << c.name << ": " << p.error << m.error;
    return {};
  }
  EXPECT_TRUE(*p.plan == *m.plan) << c.name;
  return first_same(*p.plan, kind);
}

// A view held over all eight steps under a moving overlay: every element of the view port names element 0; the eight
// overlays are distinct, each its own.
TEST(FirstSame, OneViewUnderAMovingOverlayNamesElementZeroEightTimes) {
  const std::vector<std::vector<std::uint32_t>> want{{0, 0, 0, 0, 0, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7}};
  EXPECT_EQ(first_same_of(first_same_cases()[0], "engine.composite"), want);
}

// Today's 3D frame at eight steps: eight distinct views, each its own; the one overlay names element 0 eight times.
TEST(FirstSame, VaryingViewsAreEachTheirOwn) {
  const std::vector<std::vector<std::uint32_t>> want{{0, 1, 2, 3, 4, 5, 6, 7}, {0, 0, 0, 0, 0, 0, 0, 0}};
  EXPECT_EQ(first_same_of(first_same_cases()[1], "engine.composite"), want);
}

// A view held over steps 2 to 4 while the others vary; an overlay that returns after absent steps and after another
// overlay names its first element; an absent element is its own.
TEST(FirstSame, APartialRepeatNamesItsFirstElement) {
  const std::vector<std::vector<std::uint32_t>> want{{0, 1, 2, 2, 2, 5, 6, 7}, {0, 0, 2, 3, 0, 5, 5, 0}};
  EXPECT_EQ(first_same_of(first_same_cases()[2], "engine.composite"), want);
}

// Other frames' elements, still (one node across them), and absent ones outside the scene: each its own.
TEST(FirstSame, OtherFrameAndAbsentElementsAreTheirOwn) {
  const std::vector<std::vector<std::uint32_t>> want{{0}, {0, 1, 2, 3}};
  EXPECT_EQ(first_same_of(first_same_cases()[3], "t.window"), want);
}

// ---- What the plan is a function of ---------------------------------------------------------------------------

TEST(GraphPlan, ThePlanHoldsEveryMemberOfTheClassWhateverTheDevicesFacts) {
  ExecOptions o;
  o.grade_two_need = Need{"subgroup32", [](const gpu::DeviceFacts& f) { return f.subgroupSize == 32; }};
  World w(false, DeviceClass::VulkanCore, o);
  gpu::DeviceFacts meets = gpu::trace::factsFor(w.cls), lacks = meets;
  meets.subgroupSize = 32;
  lacks.subgroupSize = 64;
  std::string e;
  const std::optional<ResolvedPreset> pm = preset_for(w.r, w.cls, {}, 1, 64, 64, &e, &meets);
  ASSERT_TRUE(pm) << e;
  const std::optional<ResolvedPreset> pl = preset_for(w.r, w.cls, {}, 1, 64, 64, &e, &lacks);
  ASSERT_TRUE(pl) << e;
  EXPECT_EQ(pm->key, pl->key);
  const Graph g = built(test_graph(*w.snapshot(), 40));
  const Planned a = plan_of(g, *pm, w.r), b = plan_of(g, *pl, w.r);
  ASSERT_TRUE(a.plan && b.plan) << a.error << b.error;
  EXPECT_EQ(*a.plan, *b.plan);
  EXPECT_EQ(plan_key(a.canonical.shape, *pm, *w.snapshot()), plan_key(b.canonical.shape, *pl, *w.snapshot()));
  std::optional<std::uint32_t> grade;
  for (std::uint32_t i = 0; i < a.plan->nodes.size(); ++i)
    if (a.plan->nodes[i].shape.kind == "t.grade") grade = i;
  ASSERT_TRUE(grade);
  EXPECT_EQ(a.plan->nodes[*grade].members, (std::vector<std::string>{"grade.one", "grade.two", "grade.need"}));
  // The chooser picks among the members whose needs hold: asked for the last, it gets grade.need where its need holds,
  // and grade.two where it does not; never a member that cannot run.
  PickChooser last(2);
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated im = instantiate(w.context(g, a.canonical, *a.plan, *pm, res, &last));
  const Instantiated il = instantiate(w.context(g, b.canonical, *b.plan, *pl, res, &last));
  ASSERT_TRUE(im.instance && il.instance) << im.error << il.error;
  EXPECT_EQ(a.plan->nodes[*grade].members[im.instance->picks[*grade]], "grade.need");
  EXPECT_EQ(b.plan->nodes[*grade].members[il.instance->picks[*grade]], "grade.two");
  for (const Work& wk : il.instance->works) EXPECT_NE(wk.implementation, "grade.need");
}

TEST(GraphPlan, APresetWhoseClassTheLayerDoesNotNameIsRefused) {
  World w;
  ResolvedPreset pr = w.preset();
  pr.table.device_class = schema::DeviceClass::unset;
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), pr, w.r);
  EXPECT_FALSE(p.plan);
  EXPECT_NE(p.error.find("names no class of the layer"), std::string::npos) << p.error;
}

// Lowering refusals are typed Defect, whatever the text: a preset of no class (no node), a kind the registry does not
// hold, and an input arriving in a form its group does not read (each naming its node).
TEST(LoweringRefusals, PresetKindAndFormRefusalsAreDefects) {
  {
    World w;
    ResolvedPreset pr = w.preset();
    pr.table.device_class = schema::DeviceClass::unset;
    defect_at(plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), pr, w.r), Refusal::kUnknown, "no class");
  }
  {
    // Built against a registry that holds t.extra, lowered against one that does not.
    World with, without;
    NodeKind k = *with.r.kind("t.tint");
    k.id = "t.extra";
    with.r.add_kind(k);
    const Graph g = chain(*with.snapshot(), {{"t.extra", tint(0.1f)}});
    const Planned p = plan_of(g, without.preset(), without.r);
    defect_at(p, node_of(p, "t.extra"), "an unregistered kind");
  }
  {
    // t.offset's group reads only t.r32f, and t.tint writes t.rgba16.
    ExecOptions o;
    o.replace = [](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.offset") return std::nullopt;
      return impl("t.offset", "t.offset", "", {"t.rgba16", "", {{"t.r32f"}}}, generic);
    };
    World w(false, DeviceClass::VulkanCore, o);
    const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}}), w.preset(), w.r);
    defect_at(p, node_of(p, "t.offset"), "an input in a form its group does not read");
  }
}

TEST(Registry, TheContentHashCoversAKindsWholeDeclaration) {
  const auto hash_of = [](const std::function<void(NodeKind&)>& edit) {
    Registry r;
    NodeKind k;
    k.id = "t.probe";
    k.stage = Stage::Frame;
    k.inputs = {port("in", display())};
    k.params = {f32("gain")};
    k.output = as_port(0);
    edit(k);
    std::string e;
    EXPECT_TRUE(r.add_kind(std::move(k), &e)) << e;
    return r.content_hash();
  };
  const ir::Hash base = hash_of([](NodeKind&) {});
  const std::vector<std::pair<const char*, std::function<void(NodeKind&)>>> edits = {
      {"reuse", [](NodeKind& k) { k.reuse = Reuse::Shared; }},
      {"ids", [](NodeKind& k) { k.ids = true; }},
      {"a list port", [](NodeKind& k) { k.inputs[0].list = true; }},
      {"an optional port", [](NodeKind& k) { k.inputs[0].optional = true; }},
      {"a port that reads other frames", [](NodeKind& k) { k.inputs[0].other_frames = k.inputs[0].optional = true; }},
      {"a port that reads whole pictures", [](NodeKind& k) { k.inputs[0].other_contexts = true; }},
      {"which elements' ids a port reads", [](NodeKind& k) { k.inputs[0].ids_reads = IdsRead::First; }},
      {"a shape parameter", [](NodeKind& k) { k.params[0].shape = true; }},
      {"a parameter's name", [](NodeKind& k) { k.params[0].name = "gain2"; }},
      {"a parameter's type", [](NodeKind& k) { k.params[0] = u32("gain"); }},
      {"the conversion", [](NodeKind& k) { k.conversion = Conversion::Composite; }},
      {"the stage", [](NodeKind& k) { k.stage = Stage::Layer; }},
  };
  for (const auto& [what, edit] : edits) EXPECT_NE(hash_of(edit), base) << what;
}

TEST(Registry, AMemberJoiningAGroupAFusedFormReplacesNeedsTheContractionMark) {
  World w;  // t.fuse.tint_offset and t.fuse.fill_tint_offset replace group t.tint
  std::string e;
  EXPECT_FALSE(w.r.add_implementation(impl("t.tint", "t.tint.unmarked", "t.tint", {"t.rgba16", "", {}}, generic, false), &e));
  EXPECT_NE(e.find("noContract"), std::string::npos) << e;
  EXPECT_NE(e.find("which fused form 't.fuse."), std::string::npos) << e;
  EXPECT_TRUE(w.r.add_implementation(impl("t.tint", "t.tint.marked", "t.tint", {"t.rgba16", "", {}}, generic, true), &e)) << e;
}

// ---- Other frames' nodes in the shape ---------------------------------------------------------------------------

TEST(OtherFrames, ARunOfFramesAtAWindowOfKLowersOneShapeInsideAndKAtEachEnd) {
  World w;
  const ResolvedPreset pr = w.preset();
  const SceneFrames scene{0, 12};
  for (std::uint32_t k : {0u, 1u, 3u})
    for (bool still : {false, true}) {
      PlanMemo memo;
      std::optional<ir::Hash> inside;
      for (std::int64_t f = 0; f < scene.count; ++f) {
        const Graph g = built(temporal_frame(*w.snapshot(), f, k, scene, still));
        const ShapedPlan sp = memo.get(g, pr, *w.r.freeze());
        ASSERT_TRUE(sp.plan) << sp.error;
        if (f >= std::int64_t(k) && f + std::int64_t(k) < scene.count) {
          if (!inside) inside = sp.canonical->shape.hash;
          EXPECT_EQ(sp.canonical->shape.hash, *inside) << "frame " << f << ", window " << k;
        }
      }
      EXPECT_EQ(memo.misses(), 2 * k + 1) << "window " << k << (still ? ", still" : ", moving");
    }
}

// ---- The 3D view's form ---------------------------------------------------------------------------------------------

TEST(Forms, Y10IsTier1sY10) {
  // cpp/render/tier1/include/palladion/render/tier1/tier1.h, "Y10, per pixel of the output size (textures
  // single-sample, sampled and storage, copy source)": ow RGBA16Float, s RGBA16Float, edge R32Uint, entity R32Uint,
  // depth R32Float, store a storage buffer of 64 bytes per unresolved pixel; every value a half rounded to nearest even.
  // Read from the header's text by the test's author; nothing links cpp/render/.
  World s(true);
  const Form* y10 = s.r.form("y10.v1");
  const Form* ids = s.r.form("ids.v1");
  ASSERT_TRUE(y10 && ids);
  struct Want {
    const char* name;
    gpu::SlotKind kind;
    gpu::Format format;
    std::uint32_t record;
  };
  const Want want[] = {{"ow", gpu::SlotKind::Texture, gpu::Format::RGBA16Float, 0},
                       {"s", gpu::SlotKind::Texture, gpu::Format::RGBA16Float, 0},
                       {"edge", gpu::SlotKind::Texture, gpu::Format::R32Uint, 0},
                       {"depth", gpu::SlotKind::Texture, gpu::Format::R32Float, 0},
                       {"store", gpu::SlotKind::Bytes, gpu::Format::Undefined, 64}};
  ASSERT_EQ(y10->components.size(), std::size(want));
  const std::uint32_t usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  for (std::size_t c = 0; c < std::size(want); ++c) {
    const Component& x = y10->components[c];
    EXPECT_EQ(x.name, want[c].name);
    EXPECT_EQ(x.kind, want[c].kind) << x.name;
    if (x.kind == gpu::SlotKind::Texture) {
      EXPECT_EQ(x.format, want[c].format) << x.name;
      EXPECT_EQ(x.usage, usage) << x.name;
    } else {
      EXPECT_EQ(x.record_bytes, want[c].record) << x.name;
    }
  }
  EXPECT_EQ(y10->rounding, "roundHalf");
  ASSERT_EQ(ids->components.size(), 1u);
  EXPECT_EQ(ids->components[0].name, "entity");
  EXPECT_EQ(ids->components[0].format, gpu::Format::R32Uint);
  EXPECT_EQ(ids->components[0].usage, usage);
  // Together, Y10's six.
  std::set<std::string> names;
  for (const Component& c : y10->components) names.insert(c.name);
  names.insert(ids->components[0].name);
  EXPECT_EQ(names, (std::set<std::string>{"ow", "s", "edge", "entity", "depth", "store"}));
}

// ---- The order key in front of the memo -------------------------------------------------------------------------

TEST(OrderKey, EqualBuildOrderIsServedWithoutTheWalk) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g1 = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.blur", amount(1)}});
  const Graph g2 = chain(*w.snapshot(), {{"t.tint", tint(0.9f)}, {"t.blur", amount(1)}});
  EXPECT_EQ(g1.order_key(), g2.order_key());
  EXPECT_NE(g1.picture().hash, g2.picture().hash);
  PlanMemo memo;
  const ShapedPlan a = memo.get(g1, pr, *w.r.freeze());
  const ShapedPlan b = memo.get(g2, pr, *w.r.freeze());
  ASSERT_TRUE(a.plan && b.plan) << a.error << b.error;
  EXPECT_EQ(memo.order_hits(), 1u);
  EXPECT_EQ(a.plan, b.plan);
  EXPECT_EQ(a.canonical, b.canonical);
  const Canonical walked = canonical(g2);
  EXPECT_EQ(walked.shape, b.canonical->shape);
  EXPECT_EQ(walked.graph_node, b.canonical->graph_node);
  // The served mapping instantiates g2 with g2's values.
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g2, *b.canonical, *b.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  bool found = false;
  for (const Work& wk : in.instance->works)
    for (const Node* n : wk.nodes)
      if (n->kind->id == "t.tint") {
        found = true;
        EXPECT_EQ(n->params[0].f[0], 0.9f);
        EXPECT_GE(n, g2.nodes().data());
        EXPECT_LT(n, g2.nodes().data() + g2.nodes().size());
      }
  EXPECT_TRUE(found);
}

TEST(OrderKey, OtherOrdersMeetAtTheShape) {
  World w;
  const ResolvedPreset pr = w.preset();
  const Graph g0 = built(test_graph(*w.snapshot(), 40, 0));
  const Graph g3 = built(test_graph(*w.snapshot(), 40, 3));
  EXPECT_NE(g0.order_key(), g3.order_key());
  PlanMemo memo;
  const ShapedPlan a = memo.get(g0, pr, *w.r.freeze());
  const ShapedPlan b = memo.get(g3, pr, *w.r.freeze());
  ASSERT_TRUE(a.plan && b.plan) << a.error << b.error;
  EXPECT_EQ(memo.order_hits(), 0u);
  EXPECT_EQ(memo.hits(), 1u);  // by the shape's hash
  EXPECT_EQ(a.plan, b.plan);
  EXPECT_EQ(a.canonical->shape.hash, b.canonical->shape.hash);
  EXPECT_NE(a.canonical->graph_node, b.canonical->graph_node);
  // Through the key, and afresh with no memo, the plans are equal.
  const ShapedPlan c = memo.get(g3, pr, *w.r.freeze());
  EXPECT_EQ(memo.order_hits(), 1u);
  EXPECT_EQ(c.plan, a.plan);
  const Planned fresh = plan_of(g3, pr, w.r);
  ASSERT_TRUE(fresh.plan) << fresh.error;
  EXPECT_EQ(*fresh.plan, *a.plan);
}

// One plan met in more orders than the memo has room for: they are forgotten, and it isn't.
TEST(OrderKey, OrdersOfOnePlanDoNotPileUp) {
  World w;
  const ResolvedPreset pr = w.preset();
  const auto reg = w.snapshot();
  std::vector<Graph> orders;
  for (std::uint32_t k = 0; k < 8; ++k) orders.push_back(built(test_graph(*reg, 40, k)));
  const std::size_t nodes = canonical(orders[0]).shape.nodes.size();
  PlanMemo memo(3 * nodes);
  const ShapedPlan first = memo.get(orders[0], pr, *reg);
  ASSERT_TRUE(first.plan) << first.error;
  EXPECT_EQ(memo.get(orders[0], pr, *reg).plan, first.plan);
  EXPECT_EQ(memo.order_hits(), 1u);
  for (const Graph& g : orders) EXPECT_EQ(memo.get(g, pr, *reg).plan, first.plan);
  const std::uint64_t hits = memo.order_hits();
  EXPECT_EQ(memo.get(orders[1], pr, *reg).plan, first.plan);
  EXPECT_EQ(memo.order_hits(), hits) << "held still";
  EXPECT_EQ(memo.misses(), 1u);
}

/// Registers a kind whose fragment follows from `level`, which no shape, module or id says; `says`: its implementation does.
void add_leveled(Registry& r, int level, bool says) {
  NodeKind k;
  k.id = "t.leveled";
  k.stage = Stage::Frame;
  k.inputs = {port("picture", display())};
  k.output = as_port(0);
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  Implementation i = impl("t.leveled", "t.leveled", "", {"t.rgba16", "", {}}, [level](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes.push_back(pass("level " + std::to_string(level), gpu::PassKind::Compute,
                            {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute), use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)}));
    return f;
  });
  if (says) i.exec.plan_reads = "level " + std::to_string(level);
  add(r, std::move(i));
  line(r, "t.leveled", {"t.leveled"});
}
Graph leveled(const RegistrySnapshot& r) {
  GraphBuilder b(r);
  const NodeRef n = b.add("t.leveled", {}, {{Input::of(b.add("t.fill", den1()))}});
  b.picture(n);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(n)}}));
  return built(b.build());
}

// A memo that a daemon keeps outlives the registry of one scene. What a fragment callback reads of the scene is in the
// registry's hash because the implementation says it; where one doesn't, a program that checks itself finds it.
TEST(PlanMemo, TellsApartRegistriesByWhatTheirFragmentsRead) {
  World a, b;
  add_leveled(a.r, 1, true), add_leveled(b.r, 2, true);
  PlanMemo memo;
  const MemoAndCold pa = memo_and_cold(memo, a, leveled(*a.snapshot())), pb = memo_and_cold(memo, b, leveled(*b.snapshot()));
  ASSERT_TRUE(pa.memo.plan && pb.memo.plan && pa.cold.plan && pb.cold.plan) << pa.memo.error << pb.memo.error;
  EXPECT_FALSE(*pa.memo.plan == *pb.memo.plan);
  EXPECT_TRUE(*pa.memo.plan == *pa.cold.plan);
  EXPECT_TRUE(*pb.memo.plan == *pb.cold.plan);

  World c, d;
  add_leveled(c.r, 1, false), add_leveled(d.r, 2, false);
  const auto of_c = c.r.freeze(), of_d = d.r.freeze();
  const ResolvedPreset pr = c.preset();
  const bool was = ir::self_check();
  ir::set_self_check(true);
  EXPECT_TRUE(memo.get(leveled(*of_c), pr, *of_c).plan);
  EXPECT_THROW((void)memo.get(leveled(*of_d), pr, *of_d), std::logic_error);
  // Each registry's first ask is compared, by the built graph's order and by the shape alone, and a second ask of one is not.
  const auto same = c.r.freeze();
  const std::uint64_t before = memo.compared();
  EXPECT_TRUE(memo.get(leveled(*same), pr, *same).plan);
  EXPECT_TRUE(memo.get(leveled(*same), pr, *same).plan);
  EXPECT_EQ(memo.compared(), before + 1);
  EXPECT_TRUE(memo.get(canonical(leveled(*of_c)).shape, pr, *of_c).plan);
  EXPECT_EQ(memo.compared(), before + 2);
  EXPECT_THROW((void)memo.get(leveled(*of_d), pr, *of_d), std::logic_error) << "again: one that differs has not been compared";
  // One made where another lay is another.
  for (int k = 0; k < 8; ++k) EXPECT_TRUE(memo.get(leveled(*of_c), pr, *c.r.freeze()).plan);
  EXPECT_EQ(memo.compared(), before + 10);
  ir::set_self_check(was);
}

TEST(OrderKey, AShapeParameterChangesIt) {
  World s(true);
  NodeKind shaped;  // a stage 6 kind over the picture with a shape parameter
  shaped.id = "t.shaped";
  shaped.stage = Stage::Frame;
  shaped.inputs = {port("in", display())};
  ParamDecl mode = u32("mode");
  mode.shape = true;
  shaped.params = {mode};
  shaped.output = as_port(0);
  ASSERT_TRUE(s.r.add_kind(std::move(shaped)));
  const auto make = [&](std::uint32_t m) {
    GraphBuilder b(*s.snapshot());
    const std::array<float, 2> size{64, 64};
    const NodeRef ov = b.add("engine.overlay2d", {Value::of(ir::blake3({})), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
    const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                               {{Input::absent()}, {Input::of(ov)}});
    const NodeRef pic = b.add("t.shaped", {Value::u32(m)}, {{Input::of(comp)}});
    b.picture(pic);
    b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(pic)}}));
    return built(b.build());
  };
  const Graph a = make(0), b = make(2);
  EXPECT_NE(a.order_key(), b.order_key());
  EXPECT_NE(canonical(a).shape.hash, canonical(b).shape.hash);
}


// ---- Cost provenance (exec.h, Cost::Provenance) and the guard over a plan (Plan::provisional_costs) ---------------

/// fill -> t.tint -> encode, t.tint's implementation replaced by a regional one whose one pass carries `cost` (none:
/// no Cost), on `cls` under `tuning`: the world, the plan and an instance of it.
struct Costed {
  /// With `edit`, the replaced fragment is edited after its one pass's Cost is set.
  using Edit = std::function<void(Fragment&)>;
  std::unique_ptr<World> w;
  Graph g;
  ResolvedPreset pr;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  Instantiated in;
  Costed(DeviceClass cls, std::optional<Cost> cost, const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {},
         Edit edit = {}) {
    ExecOptions o;
    o.replace = [cost, edit](const std::string& kind) -> std::optional<Implementation> {
      if (kind != "t.tint") return std::nullopt;
      Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [cost, edit](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        f.passes = {pass("tint", gpu::PassKind::Compute,
                         {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute),
                          use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
        f.passes[0].cost = cost;
        if (edit) edit(f);
        return f;
      });
      i.exec.regional = !edit;
      return i;
    };
    w = std::make_unique<World>(false, cls, o);
    g = chain(*w->snapshot(), {{"t.tint", tint(0.1f)}});
    pr = w->preset(tuning);
    p = plan_of(g, pr, w->r);
    if (!p.plan) return;
    res = std::make_unique<FixedResolver>(w->td->device(), Answer::Keep);
    in = instantiate(w->context(g, p.canonical, *p.plan, pr, *res));
  }
  std::uint32_t tint_node() const { return node_of(p, "t.tint"); }
  /// The guard's entries for t.tint's node.
  std::vector<ProvisionalCost> tint_entries() const {
    std::vector<ProvisionalCost> out;
    for (const ProvisionalCost& c : p.plan->provisional_costs())
      if (c.node == tint_node()) out.push_back(c);
    return out;
  }
};

// Old positional rows in picoseconds must fail to compile, not silently charge a thousandth of their price.
template <class Row>
concept TakesUntaggedPrices =
    requires { Row{1, 2, {}}; } || requires { Row{.fixed = 1}; } || requires { Row{.unit = 1}; } ||
    requires { Row{.counts = {{"px", 1}}}; } || requires { Row{{1}, {2}, {}}; } ||
    std::is_constructible_v<typename decltype(Row::counts)::value_type, std::string, std::uint64_t>;
static_assert(!TakesUntaggedPrices<Cost> && !TakesUntaggedPrices<Cost::Terms>);

template <class Row>
concept DirectUntagged = requires { Row{.fixed{5}}; } || requires { Row{.unit{5}}; };
template <class Term>
concept BareCount = requires { Term{.name = "px", .price{5}}; };
template <class Row>
concept AssignBare = requires(Row r) { r.fixed.value = 5; } || requires(Row r) { r.fixed.value_ = 5; } ||
                     requires(Row r) { r.fixed.value() = 5; } || requires(Row r) { r.fixed = 5; };
static_assert(!DirectUntagged<Cost> && !DirectUntagged<Cost::Terms>);
static_assert(!BareCount<Cost::CountPrice>);
static_assert(!AssignBare<Cost> && !AssignBare<Cost::Terms>);
static_assert(!std::is_constructible_v<Cost::Fs, std::uint64_t>);

Cost tint_cost(Cost::Provenance prov) {
  Cost c{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};  // 1 us and 1 us a row
  c.provenance = prov;
  // A Calibrated Cost carries its swept ranges, run range and provisional figure (check_swept): here every chunk of
  // the 64 rows is inside them, and the provisional figure is the row's own.
  if (prov == Cost::Provenance::Calibrated) {
    c.swept = {{"fixed", 1, 1}, {"unit", 1, 64}};
    c.swept_run = Cost::RunRange{1, 64};
    c.provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};
  }
  return c;
}

/// t.tint's Calibrated row at 1 us and 1 ns a row, swept over `unit` rows a chunk, its provisional figure 1 us and
/// 1 us a row.
Cost ranged_tint(std::uint64_t unit_min, std::uint64_t unit_max) {
  Cost c{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000), {}};
  c.provenance = Cost::Provenance::Calibrated;
  c.swept = {{"fixed", 1, 1}, {"unit", unit_min, unit_max}};
  c.swept_run = Cost::RunRange{1, 36};
  c.provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};
  return c;
}

/// t.tint's work sites in `in`, in pass order: (rows, estimate, status, note).
std::vector<std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>> tint_sites(const Instantiated& in) {
  std::vector<std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>> out;
  if (!in.instance) return out;
  for (const Unit& u : in.instance->units)
    for (const PassSite& s : u.passes)
      if (s.kind == PassSite::Kind::Work && s.estimated && in.instance->works[s.work].implementation == "t.tint")
        out.push_back({s.units, s.estimate_ps, s.provenance, s.cost_note});
  return out;
}

// The guard lists each (node, implementation, pass) whose lowered Cost is provisional, on a class that holds the bound:
// a planted provisional pass is listed, and once its declaration claims Calibrated it is not. The other nodes' passes
// (the test kinds' placeholder Costs, provisional) are listed either way.
TEST(CostProvenance, AProvisionalPassIsListedAndACalibratedOneIsNot) {
  const Costed provisional(DeviceClass::AppleTile, tint_cost(Cost::Provenance::Provisional));
  const Costed calibrated(DeviceClass::AppleTile, tint_cost(Cost::Provenance::Calibrated));
  ASSERT_TRUE(provisional.p.plan && calibrated.p.plan) << provisional.p.error << calibrated.p.error;
  const std::vector<ProvisionalCost> listed = provisional.tint_entries();
  ASSERT_EQ(listed.size(), 1u);
  EXPECT_EQ(listed[0], (ProvisionalCost{provisional.tint_node(), "t.tint", false, 0, "tint"}));
  EXPECT_TRUE(calibrated.tint_entries().empty());
  EXPECT_EQ(provisional.p.plan->provisional_costs().size(), calibrated.p.plan->provisional_costs().size() + 1);
  EXPECT_FALSE(calibrated.p.plan->provisional_costs().empty()) << "fill's and encode's placeholders are provisional";
  // vulkan_core holds the bound only where dispatch_ns is set.
  const Costed free(DeviceClass::VulkanCore, tint_cost(Cost::Provenance::Provisional));
  ASSERT_TRUE(free.p.plan) << free.p.error;
  EXPECT_TRUE(free.p.plan->provisional_costs().empty());
  const Costed bounded(DeviceClass::VulkanCore, tint_cost(Cost::Provenance::Provisional), {{"dispatch_ns", 1'000'000}});
  ASSERT_TRUE(bounded.p.plan) << bounded.p.error;
  EXPECT_EQ(bounded.tint_entries().size(), 1u);
}

// Lowering treats the two alike: provenance itself is in no print or hash, and cuts nothing differently (here t.tint,
// 1 us and 1 us a row over 64 rows, cut by rows under 20 us on apple_tile). The Calibrated declaration's print is the
// Provisional one's with its swept ranges, run range and provisional figure after the cost, so its hash moves.
TEST(CostProvenance, ProvenanceMovesNoPrintHashOrCut) {
  const Costed provisional(DeviceClass::AppleTile, tint_cost(Cost::Provenance::Provisional), {{"dispatch_ns", 20'000}});
  const Costed calibrated(DeviceClass::AppleTile, tint_cost(Cost::Provenance::Calibrated), {{"dispatch_ns", 20'000}});
  ASSERT_TRUE(provisional.p.plan && calibrated.p.plan) << provisional.p.error << calibrated.p.error;
  std::string want = provisional.p.plan->print();
  const std::string cost = " cost fs 1000000000+1000000000/unit";
  const std::size_t at = want.find(cost);
  ASSERT_NE(at, std::string::npos) << want;
  want.insert(at + cost.size(), " swept fixed[1,1] swept unit[1,64] swept run[1,64] provisional fs 1000000000+1000000000/unit");
  EXPECT_EQ(calibrated.p.plan->print(), want);
  EXPECT_NE(provisional.p.plan->hash(), calibrated.p.plan->hash()) << "the ranges and the provisional figure enter it";
  ASSERT_TRUE(provisional.in.instance && calibrated.in.instance) << provisional.in.error << calibrated.in.error;
  // The instance print shows each chunk of a ranged Cost's status at its rows; less that, the two are the same.
  std::string ranged = calibrated.in.instance->print();
  EXPECT_NE(ranged.find(" cost{calibrated, 19 units}"), std::string::npos) << ranged;
  for (std::size_t at = ranged.find(" cost{"); at != std::string::npos; at = ranged.find(" cost{"))
    ranged.erase(at, ranged.find('}', at) - at + 1);
  EXPECT_EQ(provisional.in.instance->print(), ranged);
  EXPECT_FALSE(provisional.in.instance->units.back().runs.empty()) << "t.tint is cut by rows";
}

// The guard lists a compute pass with no Cost, as such, where the bound is held and the lowering lets it through:
// vulkan_core with dispatch_ns set lowers it uncut and reports it (apple_tile refuses it when lowered).
TEST(CostProvenance, TheGuardListsAComputePassWithNoCost) {
  const Costed bounded(DeviceClass::VulkanCore, std::nullopt, {{"dispatch_ns", 1'000'000}});
  ASSERT_TRUE(bounded.p.plan) << bounded.p.error;
  const std::vector<ProvisionalCost> listed = bounded.tint_entries();
  ASSERT_EQ(listed.size(), 1u);
  ProvisionalCost want{bounded.tint_node(), "t.tint", false, 0, "tint"};
  want.no_cost = true;
  EXPECT_EQ(listed[0], want);
  // Where no bound is held, nothing is listed.
  const Costed free(DeviceClass::VulkanCore, std::nullopt);
  ASSERT_TRUE(free.p.plan) << free.p.error;
  EXPECT_TRUE(free.tint_entries().empty());
}

// The guard skips Copy and Fill templates, whose Cost instantiation never reads, with a Cost or without; a render pass
// with a provisional Cost stays listed.
TEST(CostProvenance, TheGuardSkipsCopyAndFillPasses) {
  const Costed filled(DeviceClass::AppleTile, tint_cost(Cost::Provenance::Calibrated), {}, [](Fragment& f) {
    f.slots = {bytes("scratch")};
    PassTemplate clear = pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)});
    clear.cost = tint_cost(Cost::Provenance::Provisional);
    PassTemplate bare = pass("bare", gpu::PassKind::Fill, {use(SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy)});
    bare.cost.reset();
    f.passes.insert(f.passes.begin(), {clear, bare});
    f.passes.back().uses.push_back(use(SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute));
  });
  ASSERT_TRUE(filled.p.plan) << filled.p.error;
  EXPECT_TRUE(filled.tint_entries().empty()) << filled.tint_entries()[0].name;
}

// Past its swept maximum a chunk is priced at the larger of the row and the provisional figure, Provisional, and cut on
// it, with the reason: t.tint's row (1 us and 1 ns a row) swept 1 to 16 rows would hold its 64 rows whole under 20 us,
// but a chunk of 17 rows or more is priced at the provisional 1 us and 1 us a row, so the cut holds chunks of 19 rows
// (20 us). The remainder (7 rows) is inside and stays Calibrated, with no special case. The instance's guard lists the
// pass once, with the reason.
TEST(CostRanges, PastTheSweptMaximumTheProvisionalFigurePricesAndCuts) {
  const Costed c(DeviceClass::AppleTile, ranged_tint(1, 16), {{"dispatch_ns", 20'000}});
  ASSERT_TRUE(c.p.plan) << c.p.error;
  ASSERT_TRUE(c.in.instance) << c.in.error;
  const std::string why = "outside the row's swept range: unit 19 units a chunk, swept 1 to 16";
  using Site = std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>;
  EXPECT_EQ(tint_sites(c.in), (std::vector<Site>{{19, 20'000'000, Cost::Provenance::Provisional, why},
                                                 {19, 20'000'000, Cost::Provenance::Provisional, why},
                                                 {19, 20'000'000, Cost::Provenance::Provisional, why},
                                                 {7, 1'007'000, Cost::Provenance::Calibrated, ""}}));
  const std::string print = c.in.instance->print();
  EXPECT_NE(print.find(" cost{provisional, 19 units, " + why + "}"), std::string::npos) << print;
  EXPECT_NE(print.find(" cost{calibrated, 7 units}"), std::string::npos) << print;
  const std::vector<ProvisionalCost> plan_only = c.p.plan->provisional_costs();
  const std::vector<ProvisionalCost> listed = c.p.plan->provisional_costs(*c.in.instance);
  ASSERT_EQ(listed.size(), plan_only.size() + 1);
  ProvisionalCost want{c.tint_node(), "t.tint", false, 0, "tint"};
  want.outside = why;
  EXPECT_EQ(listed.back(), want);
}

// Inside every range the row prices the chunk and it stays Calibrated: swept 1 to 64 rows, the 64 rows whole (1.064 us).
TEST(CostRanges, InsideTheRangesTheRowStaysCalibrated) {
  const Costed c(DeviceClass::AppleTile, ranged_tint(1, 64), {{"dispatch_ns", 20'000}});
  ASSERT_TRUE(c.in.instance) << c.p.error << c.in.error;
  using Site = std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>;
  EXPECT_EQ(tint_sites(c.in), (std::vector<Site>{{64, 1'064'000, Cost::Provenance::Calibrated, ""}}));
  EXPECT_EQ(c.p.plan->provisional_costs(*c.in.instance).size(), c.p.plan->provisional_costs().size());
}

// Below a term's minimum the term is taken at the minimum and the chunk stays Calibrated, the clamp named: swept 100 to
// 200 rows, the 64 rows priced as 100 (1.1 us).
TEST(CostRanges, BelowTheMinimumTheTermIsClampedAndStaysCalibrated) {
  const Costed c(DeviceClass::AppleTile, ranged_tint(100, 200), {{"dispatch_ns", 20'000}});
  ASSERT_TRUE(c.in.instance) << c.p.error << c.in.error;
  using Site = std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>;
  EXPECT_EQ(tint_sites(c.in),
            (std::vector<Site>{{64, 1'100'000, Cost::Provenance::Calibrated, "clamped: unit 64 units a chunk up to 100"}}));
  // The instantiated print names the status and the clamp at the chunk's rows.
  const std::string print = c.in.instance->print();
  EXPECT_NE(print.find(" cost{calibrated, 64 units, clamped: unit 64 units a chunk up to 100}"), std::string::npos)
      << print;
}

// The fixed term's range is in dispatches a chunk, so its minimum clamps the chunk's total alone: one dispatch is
// charged the fixed term exactly once. A Calibrated pass of two dispatches a chunk, swept at exactly 2, with a 5 ms
// fixed term: its chunk is 10 ms and its single dispatch 5 ms, so apple_tile's default 8 ms bound holds it whole.
TEST(CostRanges, AFixedMinimumAboveOneClampsTheChunkNotTheDispatch) {
  PassCut c;
  c.axis = PassCut::Axis::Rows;
  c.extent = 64;
  c.fixed = Cost::Fs::fs(5'000'000'000'000);
  c.unit = Cost::Fs::fs(1'000'000);
  c.dispatches = 2;
  c.swept = {{true, 2, 2}, {true, 1, 64}};
  c.provisional = PassCut::Provisional{Cost::Fs::fs(5'000'000'000'000), Cost::Fs::fs(1'000'000), {}};
  EXPECT_EQ(c.at(64), 10'000'064'000u);
  EXPECT_EQ(c.single(64), 5'000'064'000u);
  EXPECT_EQ(c.single(1), 5'000'001'000u);
  Cost x = ranged_tint(1, 64);
  x.fixed = Cost::Fs::fs(5'000'000'000'000);
  x.dispatches = 2;
  x.swept = {{"fixed", 2, 2}, {"unit", 1, 64}};
  const Costed costed(DeviceClass::AppleTile, x);
  ASSERT_TRUE(costed.in.instance) << costed.p.error << costed.in.error;
  using Site = std::tuple<std::uint64_t, std::uint64_t, Cost::Provenance, std::string>;
  EXPECT_EQ(tint_sites(costed.in), (std::vector<Site>{{64, 10'000'064'000, Cost::Provenance::Calibrated, ""}}));
}

// An instance's outside sites are listed on a class that holds no bound too (vulkan_core with no dispatch_ns), where
// the declarations' list is empty: t.tint swept 1 to 16 rows, its 64 rows whole and outside.
TEST(CostRanges, AnUnboundedClassStillListsItsOutsideSites) {
  const Costed c(DeviceClass::VulkanCore, ranged_tint(1, 16));
  ASSERT_TRUE(c.in.instance) << c.p.error << c.in.error;
  EXPECT_TRUE(c.p.plan->provisional_costs().empty());
  ProvisionalCost want{c.tint_node(), "t.tint", false, 0, "tint"};
  want.outside = "outside the row's swept range: unit 64 units a chunk, swept 1 to 16";
  EXPECT_EQ(c.p.plan->provisional_costs(*c.in.instance), std::vector<ProvisionalCost>{want});
}

// Every declaration of the test kinds' registry lowers on both trace classes (check_declared_costs); a Calibrated
// Cost lacking its swept ranges, planted on t.tint, is named.
TEST(CostRanges, EveryTestKindDeclarationLowersOnEveryTraceClass) {
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    World w(false, cls);
    EXPECT_EQ(check_declared_costs(*w.snapshot(), cls), std::vector<std::string>{});
  }
  Cost bare = ranged_tint(1, 16);
  bare.swept.clear();
  const Costed planted(DeviceClass::AppleTile, bare);
  const std::vector<std::string> found = check_declared_costs(*planted.w->snapshot(), DeviceClass::AppleTile);
  ASSERT_EQ(found.size(), 1u);
  EXPECT_NE(found[0].find("implementation 't.tint' of 't.tint'"), std::string::npos) << found[0];
  EXPECT_NE(found[0].find("is Calibrated with no swept ranges (Cost::swept)"), std::string::npos) << found[0];
}

// The estimate never decreases as any counted term grows, across both edges of every range: the fixed term (dispatches
// a chunk), the unit term (rows) and two counts (one per dispatch), each swept past its minimum and its maximum with
// the others held; and in the units, which move every column at once (the cut's halving search relies on it).
TEST(CostRanges, TheEstimateNeverDecreasesAcrossARangesEdges) {
  PassCut c;
  c.axis = PassCut::Axis::Rows;
  c.extent = 1'000;
  c.fixed = Cost::Fs::fs(100'000);
  c.unit = Cost::Fs::fs(10'000);
  c.terms = {{Cost::Fs::fs(7'000), 1'000'000, 50, false}, {Cost::Fs::fs(3'000), 40, 40, true}};
  c.swept = {{true, 1, 2}, {true, 5, 20}, {true, 300, 600}, {true, 10, 30}};
  c.provisional = PassCut::Provisional{Cost::Fs::fs(1'000'000), Cost::Fs::fs(100'000),
                                       {{Cost::Fs::fs(50'000), 1'000'000, 50, false}, {{}, 40, 40, true}}};
  // Inside (depth at 20): the row, each term below its minimum taken at it.
  PassCut in = c;
  in.terms[1] = {Cost::Fs::fs(3'000), 20, 20, true};
  EXPECT_FALSE(in.fit(6).outside);
  EXPECT_EQ(in.at(6), 100 + 10 * 6 + 7 * 300 + 3 * 20);
  EXPECT_EQ(in.at(1), 100 + 10 * 5 + 7 * 300 + 3 * 20) << "unit 1 and the count's 50 taken at 5 and 300";
  EXPECT_EQ(in.fit(1).clamped, (std::vector<std::pair<std::uint32_t, std::uint64_t>>{{1, 1}, {2, 50}}));
  // Outside (depth 40 above 30): the larger of the row and the provisional figure.
  EXPECT_TRUE(c.fit(6).outside);
  EXPECT_EQ(c.fit(6).term, 3u);
  EXPECT_EQ(c.at(6), std::max<std::uint64_t>(100 + 10 * 6 + 7 * 300 + 3 * 40, 1'000 + 100 * 6 + 50 * 300));
  const auto non_decreasing = [](PassCut x, auto set, std::uint64_t from, std::uint64_t to, std::uint64_t units,
                                 const char* what) {
    std::uint64_t last = 0;
    for (std::uint64_t v = from; v <= to; ++v) {
      set(x, v);
      const std::uint64_t at = x.at(units), single = x.single(units);
      EXPECT_GE(at, last) << what << " " << v;
      EXPECT_LE(single, at) << what << " " << v;
      last = at;
    }
  };
  non_decreasing(in, [](PassCut& x, std::uint64_t v) { x.dispatches = std::uint32_t(v); }, 1, 4, 6, "dispatches");
  std::uint64_t last = 0;
  for (std::uint64_t units = 1; units <= 40; ++units) {
    EXPECT_GE(in.at(units), last) << "units " << units;
    EXPECT_GE(in.single(units), last) << "units " << units << " (one dispatch)";
    last = in.at(units);
  }
  non_decreasing(in, [](PassCut& x, std::uint64_t v) { x.terms[0].per_unit = v; }, 290, 610, 1, "count");
  non_decreasing(in, [](PassCut& x, std::uint64_t v) { x.terms[1].total = x.terms[1].per_unit = v; }, 7, 33, 6, "depth");
}

// A Calibrated Cost lacking its ranges, run range or provisional figure, a range naming a term the Cost does not have,
// a charged term with no range, a provisional figure whose counts are not the Cost's, and a Provisional Cost carrying
// any of the three are each refused by name when lowered. The provisional figure's values are never checked.
TEST(CostRanges, EachRegistrationDefectIsRefusedByName) {
  const auto refused = [](Cost cost, const std::string& why) {
    const Costed c(DeviceClass::AppleTile, cost);
    EXPECT_FALSE(c.p.plan) << why;
    ASSERT_TRUE(c.p.refusal) << why;
    EXPECT_EQ(c.p.refusal->kind, Refusal::Kind::Defect) << why;
    EXPECT_NE(c.p.error.find(why), std::string::npos) << c.p.error;
  };
  Cost x = ranged_tint(1, 16);
  x.swept.clear();
  refused(x, "is Calibrated with no swept ranges (Cost::swept)");
  x = ranged_tint(1, 16);
  x.swept_run.reset();
  refused(x, "is Calibrated with no swept run range (Cost::swept_run)");
  x = ranged_tint(1, 16);
  x.provisional.reset();
  refused(x, "is Calibrated with no provisional figure (Cost::provisional)");
  x = ranged_tint(1, 16);
  x.swept.push_back({"taps", 1, 2});
  refused(x, "has a swept range for term 'taps', which its Cost does not have");
  x = ranged_tint(1, 16);
  x.swept = {{"fixed", 1, 1}};
  refused(x, "is Calibrated and charges term 'unit', which has no swept range");
  x = ranged_tint(1, 16);
  x.swept = {{"unit", 1, 16}};
  refused(x, "is Calibrated and charges term 'fixed', which has no swept range");
  x = ranged_tint(1, 16);
  x.provisional->counts = {{"taps", Cost::Fs::fs(1000)}};
  refused(x, "names work count 'taps' in its provisional figure, which its Cost does not count");
  x = ranged_tint(1, 16);
  x.counts = {{"texels", Cost::Fs::fs(1000)}};
  x.swept.push_back({"texels", 1, 1'000'000});
  refused(x, "leaves work count 'texels' out of its provisional figure");
  Cost p = tint_cost(Cost::Provenance::Provisional);
  p.swept = {{"fixed", 1, 1}};
  refused(p, "is Provisional and carries swept ranges (Cost::swept)");
  p = tint_cost(Cost::Provenance::Provisional);
  p.swept_run = Cost::RunRange{1, 36};
  refused(p, "is Provisional and carries a swept run range (Cost::swept_run)");
  p = tint_cost(Cost::Provenance::Provisional);
  p.provisional = Cost::Terms{Cost::Fs::fs(1'000), Cost::Fs::fs(1'000), {}};
  refused(p, "is Provisional and carries a provisional figure (Cost::provisional)");
}

// A missing Cost is still refused by name on a class that holds the bound; provenance is no way around it.
TEST(CostProvenance, AMissingCostIsStillRefused) {
  const Costed none(DeviceClass::AppleTile, std::nullopt);
  EXPECT_FALSE(none.p.plan);
  ASSERT_TRUE(none.p.refusal);
  EXPECT_EQ(none.p.refusal->kind, Refusal::Kind::Defect);
  EXPECT_NE(none.p.error.find("is a compute dispatch with no estimate (Cost)"), std::string::npos) << none.p.error;
}

// The lowering reads each tuning key through the preset's own accessor (ResolvedPreset::tuning), so the two never
// disagree: a table holding dispatch_ns twice (8 ms, then 0), which admission refuses, still lowers with the entry the
// accessor gives, never the smallest.
TEST(Tuning, TheLoweringReadsATuningKeyAsThePresetsAccessorDoes) {
  World w(false, DeviceClass::AppleTile);
  ResolvedPreset pr = w.preset();
  std::erase_if(pr.table.tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
  for (const std::uint64_t v : {std::uint64_t(8'000'000), std::uint64_t(0)}) {
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = "dispatch_ns";
    e->value = v;
    pr.table.tuning->entries.push_back(std::move(e));
  }
  ASSERT_EQ(pr.tuning("dispatch_ns"), std::optional<std::uint64_t>(8'000'000));
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}}), pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  EXPECT_EQ(p.plan->context.tuning_value("dispatch_ns"), 8'000'000u);
  std::size_t entries = 0;
  for (const auto& [name, value] : p.plan->context.tuning) entries += name == "dispatch_ns";
  EXPECT_EQ(entries, 1u);
}

}  // namespace
}  // namespace palladion::graph
