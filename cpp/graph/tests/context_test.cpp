// A frame of several contexts (graph.h): what a node of one may read, which of equal nodes is kept, whose data each work
// has, and that a graph of context 0 alone is what it was.
#include <algorithm>
#include <map>
#include <optional>
#include <set>

#include "palladion/graph/instance.h"
#include "palladion/graph/key.h"
#include "palladion/graph/plan.h"
#include "support.h"

namespace palladion::graph::test {
namespace {

std::string all(const BuildResult& b) {
  std::string s;
  for (const GraphError& e : b.errors) s += e.to_string() + "\n";
  return s;
}
void refused(const GraphBuilder& b, const std::string& rule, const std::string& what) {
  const BuildResult r = b.build();
  EXPECT_FALSE(r.graph) << what;
  EXPECT_EQ(r.rules(), std::vector<std::string>{rule}) << all(r);
  EXPECT_NE(all(r).find(what), std::string::npos) << all(r);
}

// The exec kinds, and one that reads two whole pictures as t.mix reads two of its own context.
struct Pictures : World {
  explicit Pictures(const ExecOptions& o = {}) : World(false, gpu::DeviceClass::VulkanCore, o) {
    NodeKind k = *r.kind("t.mix");
    k.id = "t.pictures";
    for (PortDecl& p : k.inputs) p.other_contexts = true;
    EXPECT_TRUE(r.add_kind(k));
    std::string e;
    EXPECT_TRUE(r.add_implementation(impl("t.pictures", "t.pictures", "", r.implementation("t.mix", "t.mix")->forms, generic), &e)) << e;
    for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) EXPECT_TRUE(r.prefer("t.pictures", c, {"t.pictures"}, &e)) << e;
  }
  // The two pictures under one node of the frame's own.
  Graph both(const Graph& a, std::uint32_t ca, const Graph& b, std::uint32_t cb) const {
    GraphBuilder g(*snapshot());
    const NodeRef one = g.graft(a, ca), two = g.graft(b, cb);
    const NodeRef top = g.add("t.pictures", {}, {{Input::of(one)}, {Input::of(two)}});
    g.picture(top);
    g.root(RootKind::Output, g.add("t.encode", {}, {{Input::of(top)}}));
    return built(g.build());
  }
};

const Node& only(const Graph& g, const std::string& kind) {
  const auto is = [&](const Node& n) { return n.kind->id == kind; };
  EXPECT_EQ(std::ranges::count_if(g.nodes(), is), 1) << kind;
  return *std::ranges::find_if(g.nodes(), is);
}

// Two pictures over one equal node: it is one, of the lowest context, and every hash is the node's own; the contexts
// swapped move the shape and nothing that names a picture.
TEST(Contexts, AnEqualNodeOfTwoIsOneAndNoHashSaysWhose) {
  const Pictures w;
  const Graph a = chain(*w.snapshot(), {{"t.tint", tint(.1f)}, {"t.blur", amount(1)}});
  const Graph b = chain(*w.snapshot(), {{"t.tint", tint(.1f)}, {"t.blur", amount(2)}});
  const Graph g = w.both(a, 0, b, 1), swapped = w.both(a, 1, b, 0);
  EXPECT_EQ(only(g, "t.fill").context, 0u);
  EXPECT_EQ(only(g, "t.tint").context, 0u);
  EXPECT_EQ(only(swapped, "t.tint").context, 0u);
  const auto blur = [](const Graph& x, float radius) {
    return std::ranges::find_if(x.nodes(), [&](const Node& n) { return n.kind->id == "t.blur" && n.params[0].f[0] == radius; })->context;
  };
  EXPECT_EQ(blur(g, 1), 0u);
  EXPECT_EQ(blur(g, 2), 1u);
  EXPECT_EQ(blur(swapped, 1), 1u);
  EXPECT_EQ(blur(swapped, 2), 0u);
  for (std::size_t i = 0; i < g.nodes().size(); ++i) EXPECT_EQ(g.nodes()[i].hash, swapped.nodes()[i].hash) << i;
  EXPECT_EQ(frame_key(g), frame_key(swapped));
  EXPECT_NE(g.order_key(), swapped.order_key());
  EXPECT_NE(canonical(g).shape.hash, canonical(swapped).shape.hash);
  // Of one context both are plain, whatever the port allows.
  EXPECT_EQ(w.both(a, 0, b, 0).nodes().size(), g.nodes().size());
}

// Of equal nodes the frame and the context of one of them are kept, never the frame of one with the context of another:
// data of such a pair need not be there.
TEST(Contexts, AMergedNodeKeepsOnePair) {
  const Pictures w;
  for (const bool first : {true, false}) {
    GraphBuilder b(*w.snapshot());
    const auto source = [&](float radius, std::int32_t frame, std::uint32_t context) {
      const NodeRef under = b.add("t.fill", den1(), {}, {}, frame, context);
      return b.add("t.blur", amount(radius), {{Input::of(under)}}, "src", frame, context);
    };
    std::optional<NodeRef> before, other;  // equal: the frame before's in this context, this frame's in the other
    if (first) before = source(3, -1, 0);
    other = source(3, 0, 1);
    if (!first) before = source(3, -1, 0);
    const NodeRef own = b.add("t.temporal", amount(1), {{Input::of(source(1, 0, 0))}, {Input::frame(-1, "src", before)}, {Input::absent()}});
    b.picture(b.add("t.pictures", {}, {{Input::of(own)}, {Input::of(*other)}}));
    const Graph g = built(b.build());
    const Node& kept = g.nodes()[g.resolved(*before)];
    EXPECT_EQ(g.resolved(*other), g.resolved(*before));
    EXPECT_EQ(kept.frame, 0);
    EXPECT_EQ(kept.context, 1u);
    EXPECT_TRUE(kept.place_read);
    EXPECT_EQ(only(g, "t.fill").context, 0u);
  }
}

// Two shots may use one place name each their own way: only within a context is a node of a place the same node.
TEST(Contexts, PlacesAreOfTheirContext) {
  const Pictures w;
  for (const std::uint32_t second : {1u, 0u}) {
    GraphBuilder b(*w.snapshot());
    // In one context "a" reads "b" at an offset, and in the other "b" reads "a".
    const auto reads = [&](const std::string& here, const std::string& there, float by, std::uint32_t context) {
      const NodeRef under = b.add("t.fill", den1(), {}, {}, 0, context);
      return b.add("t.temporal", amount(by), {{Input::of(under)}, {Input::frame(-1, there, std::nullopt)}, {Input::absent()}}, here, 0, context);
    };
    const NodeRef one = reads("a", "b", 1, 0), two = reads("b", "a", 2, second);
    b.picture(b.add("t.pictures", {}, {{Input::of(one)}, {Input::of(two)}}));
    if (second) EXPECT_TRUE(b.build().graph) << all(b.build());
    else refused(b, "T10", "reached from itself");
  }
  GraphBuilder b(*w.snapshot());
  b.add("t.fill", den1(), {}, "a");
  b.add("t.fill", den1(), {}, "a", 0, 1);
  const NodeRef last = b.add("t.fill", den1(), {}, "a", 0, 1);
  b.picture(last);
  const BuildResult taken = b.build();
  EXPECT_NE(all(taken).find("place 'a' at frame 0 of context 1 is taken by node 1"), std::string::npos) << all(taken);
}

TEST(Contexts, ANodeReadsItsOwnButThroughAPortOfWholePictures) {
  const Pictures w;
  const Graph a = chain(*w.snapshot(), {{"t.tint", tint(.1f)}});
  {
    GraphBuilder b(*w.snapshot());
    b.picture(b.add("t.mix", {}, {{Input::of(b.graft(a))}, {Input::of(b.graft(a, 1))}}));
    refused(b, "wiring", "of context 1 as a node of its own context 0, and the port does not read whole pictures");
  }
  {
    GraphBuilder b(*w.snapshot());
    b.picture(b.graft(a, 1));
    refused(b, "wiring", "the picture is a node of another context");
  }
  {
    GraphBuilder b(*w.snapshot());
    b.picture(b.graft(a));
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(b.graft(a, 1))}}, {}, 0, 1));
    refused(b, "wiring", "a root on a node of another context");
  }
}

// The contexts of a grafted graph follow on the one that it is grafted at, and the size of its frame goes with its nodes.
TEST(Contexts, OnesOfAGraftedGraphFollowOn) {
  const Pictures w;
  const Graph a = chain(*w.snapshot(), {{"t.tint", tint(.1f)}});
  const Graph two = w.both(a, 0, chain(*w.snapshot(), {{"t.tint", tint(.2f)}}), 1);
  GraphBuilder b(*w.snapshot());
  b.picture(b.add("t.pictures", {}, {{Input::of(b.graft(a))}, {Input::of(b.graft(two, 1, {64, 32}))}}));
  const BuildResult r = b.build();
  ASSERT_TRUE(r.graph) << all(r);
  std::map<std::uint32_t, std::set<std::uint32_t>> widths;
  std::map<std::uint32_t, std::set<ir::Hash>> were, are;  // of the grafted ones, in their own graph
  for (const Node& n : two.nodes()) are[n.context].insert(n.hash);
  for (const Node& n : r.graph->nodes()) {
    widths[n.context].insert(n.extent[0]);
    if (!n.context) continue;
    were[n.context - 1].insert(n.was);
    EXPECT_NE(n.was, n.hash) << "its size is in it";
  }
  for (const std::uint32_t c : {0u, 1u}) EXPECT_TRUE(!were[c].empty() && std::ranges::includes(are[c], were[c])) << c;  // but for its outputs
  EXPECT_EQ(widths, (std::map<std::uint32_t, std::set<std::uint32_t>>{{0, {0}}, {1, {64}}, {2, {64}}}));
}

// What is made at a size of its own, though of the frame's own context, is another node than one of the frame's size, and is
// laid out so.
TEST(Contexts, ANodeOfTheFrameMayHaveASizeOfItsOwn) {
  Pictures w;
  GraphBuilder b(*w.snapshot());
  const auto src = [&] { return b.add("t.tint", tint(.1f), {{Input::of(b.add("t.fill", den1()))}}); };
  const NodeRef own = src();
  b.sized({64, 32});
  const NodeRef small = src(), again = src();
  b.sized({});
  b.picture(b.add("t.pictures", {}, {{Input::of(own)}, {Input::of(small)}}));
  const Graph g = built(b.build());
  EXPECT_NE(g.resolved(own), g.resolved(small));
  EXPECT_EQ(g.resolved(again), g.resolved(small));
  EXPECT_EQ(g.nodes()[g.resolved(small)].extent, (std::array<std::uint32_t, 2>{64, 32}));
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  std::set<std::uint32_t> widths;
  for (const Work& k : in.instance->works) widths.insert(k.width);
  EXPECT_TRUE(widths.contains(64) && widths.contains(pr.table.settings->output_width));
}

// Each work has its own context's data, a fused form's too; none is taken from one context into another.
TEST(Contexts, AWorkHasItsContextsData) {
  Pictures w;
  fused(w.r, "t.fuse.offset_pictures", {{"t.offset", "t.offset", 0}, {"t.pictures", "t.pictures", 1}});
  const auto shot = [&](float v) { return chain(*w.snapshot(), {{"t.blur", amount(v)}, {"t.tint", tint(v)}, {"t.offset", amount(v)}}); };
  const Graph g = w.both(shot(.1f), 0, shot(.2f), 1);
  for (const std::uint64_t unfused : {0, 1}) {
    const ResolvedPreset pr = w.preset({{"unfused", unfused}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    const auto taken = chain_ids(*p.plan);
    EXPECT_EQ(std::ranges::count(taken, "t.fuse.tint_offset"), unfused ? 0 : 2);
    EXPECT_EQ(std::ranges::count(taken, "t.fuse.offset_pictures"), 0);
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    int own = 0, other = 0;
    ctx.frame = &own;
    ctx.contexts = {{.frame = &other}};
    const Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    std::array<int, 2> works{};
    for (const Work& wk : in.instance->works)
      for (const std::uint32_t v : wk.links) {
        const std::uint32_t c = p.plan->nodes[v].context;
        ASSERT_LT(c, 2u);
        ++works[c];
        EXPECT_EQ(wk.frame, c ? static_cast<const void*>(&other) : &own) << wk.implementation;
      }
    EXPECT_EQ(works, (std::array{6, 3})) << "the fill is one, and the first shot's";

    for (const auto& [contexts, what] : std::initializer_list<std::pair<std::vector<InstanceContext::Context>, const char*>>{
             {{}, "of context 1, which the instance is given no data of"},
             {{{}}, "of context 1, which the instance is given no data of"},
             {{{.frame = &other, .width = 32, .height = 64}}, "of context 1, whose pictures are 32x64 and not of the size that the graph states"}}) {
      ctx.contexts = contexts;
      const Instantiated none = instantiate(ctx);
      EXPECT_FALSE(none.instance);
      EXPECT_NE(none.error.find(what), std::string::npos) << none.error;
    }
  }
}

// A context's neighbours are its own.
TEST(Contexts, ANeighbourIsOfItsContext) {
  const Pictures w;
  GraphBuilder b(*w.snapshot());
  const auto shot = [&](float v, std::uint32_t context) {
    const auto source = [&](std::int32_t frame) {
      return b.add("t.blur", amount(v + float(frame)), {{Input::of(b.add("t.fill", den1(), {}, {}, frame, context))}}, "src", frame, context);
    };
    const NodeRef now = source(0), before = source(-1);
    return b.add("t.temporal", amount(v), {{Input::of(now)}, {Input::frame(-1, "src", before)}, {Input::absent()}}, {}, 0, context);
  };
  const NodeRef one = shot(3, 0), two = shot(7, 1);
  const NodeRef top = b.add("t.pictures", {}, {{Input::of(one)}, {Input::of(two)}});
  b.picture(top);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(top)}}));
  const Graph g = built(b.build());
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  std::array<std::array<int, 2>, 2> data{};  // by context, then the frame before or this one
  ctx.frame = &data[0][1], ctx.frame_at = [&](std::int32_t) { return &data[0][0]; };
  ctx.contexts = {{.frame = &data[1][1]}};
  const Instantiated none = instantiate(ctx);
  EXPECT_FALSE(none.instance);
  EXPECT_NE(none.error.find("of context 1 and frame -1, and it gives no neighbour's data"), std::string::npos) << none.error;
  ctx.contexts[0].frame_at = [&](std::int32_t) { return &data[1][0]; };
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  std::set<std::pair<std::uint32_t, std::int32_t>> seen;
  for (const Work& wk : in.instance->works) {
    const PlanNode& n = p.plan->nodes[wk.node];
    seen.insert({n.context, n.frame});
    EXPECT_EQ(wk.frame, &data[n.context][n.frame == 0]) << wk.implementation;
  }
  EXPECT_EQ(seen.size(), 4u);

  // A node that is made from data of its own has that as a neighbour's too, and the neighbour's others have the neighbour's.
  int own = 0;
  const auto before = std::ranges::find_if(p.plan->nodes, [&](const PlanNode& n) { return n.context == 0 && n.frame == -1; }) - p.plan->nodes.begin();
  const ir::Hash of = g.nodes()[p.canonical.graph_node[std::size_t(before)]].hash;
  ctx.node_frame = [&](const ir::Hash& node) -> const void* { return node == of ? &own : nullptr; };
  const Instantiated with = instantiate(ctx);
  ASSERT_TRUE(with.instance) << with.error;
  int made = 0;
  for (const Work& wk : with.instance->works) {
    const PlanNode& n = p.plan->nodes[wk.node];
    const bool its = std::ptrdiff_t(wk.node) == before;
    made += its;
    EXPECT_EQ(wk.frame, its ? static_cast<const void*>(&own) : &data[n.context][n.frame == 0]) << wk.implementation;
  }
  EXPECT_EQ(made, 1);
}

// The frame before may show a picture that this one doesn't, of a size of its own.
TEST(Contexts, ANeighbourMayHaveOneMore) {
  const Pictures w;
  GraphBuilder b(*w.snapshot());
  const NodeRef now = b.add("t.blur", amount(3), {{Input::of(b.add("t.fill", den1()))}}, "src");
  const NodeRef before = b.add("t.blur", amount(2), {{Input::of(b.add("t.fill", den1(), {}, {}, -1, 1))}}, "other", -1, 1);
  const NodeRef own = b.add("t.pictures", {}, {{Input::of(before)}, {Input::of(before)}}, "src", -1);
  const NodeRef top = b.add("t.temporal", amount(1), {{Input::of(now)}, {Input::frame(-1, "src", own)}, {Input::absent()}});
  b.picture(top);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(top)}}));
  const BuildResult made = b.build();
  ASSERT_TRUE(made.graph) << (made.errors.empty() ? "" : made.errors[0].to_string());
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(*made.graph, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(*made.graph, p.canonical, *p.plan, pr, res);
  std::array<int, 3> data{};
  ctx.frame = &data[0], ctx.frame_at = [&](std::int32_t) { return &data[1]; };
  ctx.contexts = {{.frame_at = [&](std::int32_t) { return &data[2]; }, .width = 7, .height = 5}};
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  std::set<const void*> read;
  for (const Work& wk : in.instance->works) read.insert(wk.frame);
  EXPECT_TRUE(read.contains(&data[2])) << "the other picture, by the data of its own frame";
}

}  // namespace
}  // namespace palladion::graph::test
