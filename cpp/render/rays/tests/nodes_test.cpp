// The scene's nodes in a graph, on the trace device: what is built, kept, read and built again, what each key follows,
// and that a pass which asks the scene reads all that the scene names.
#include "scenes.h"

namespace palladion::render::rays::test {
namespace {

struct Traced : ::testing::Test {
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::unique_ptr<World> w;
  void open(U steps, bool with_rays = true, gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore) {
    gpu::DeviceOptions o;
    o.rays = with_rays;
    td = gpu::trace::TraceDevice::create(cls, o);
    w = std::make_unique<World>(td->device(), td.get(), steps);
  }
  void ask(const std::shared_ptr<const scene::FrameDescription>& d, U camera = 0) {
    w->ask->rays.resize(1);
    w->frame(d, resources(), formulas(d), camera);
    EXPECT_EQ(td->device().errorCount(), 0u);
  }
  /// The implementations that the last attempt ran, with how many passes each; and whether in a unit of its own.
  std::multiset<std::string> ran(bool published) const {
    std::multiset<std::string> out;
    for (const Unit& u : w->attempts.back().units)
      if ((u.kind == Unit::Kind::Producer) == published)
        for (const PassSite& s : u.passes)
          if (s.kind == PassSite::Kind::Work) out.insert(w->attempts.back().works[s.work].implementation);
    return out;
  }
};

using Names = std::multiset<std::string>;

TEST_F(Traced, WhatIsPublishedIsBuiltOnceAndReadByTheNextFrame) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  const auto d = frame({draw(meshes().cube, {at(0)}), draw(meshes().hills, {at(1)}), draw(meshes().cube, {at(2)})});
  ASSERT_NO_FATAL_FAILURE(ask(d));
  Names first{"scene_rays", "scene_rays", "scene_rays"};
  for (int k = 0; k < 8; ++k) first.insert("mesh_rays");
  EXPECT_EQ(ran(true), first);
  EXPECT_EQ(w->judged, 2u);
  ASSERT_NO_FATAL_FAILURE(ask(d, 1));
  EXPECT_EQ(ran(true), Names{});
  EXPECT_EQ(ran(false), (Names{"cast", "cast"}));
  // Another frame's scene over the same meshes builds the scene alone.
  ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().hills, {at(4)}), draw(meshes().cube, {at(0)})})));
  EXPECT_EQ(ran(true), (Names{"scene_rays", "scene_rays", "scene_rays"}));
}

TEST_F(Traced, WhatIsKeptIsBuiltInTheFramesOwnGraphAndIsNeverMeasured) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  w->resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().cube, {at(0)}), draw(meshes().hills, {at(1)})})));
  EXPECT_EQ(ran(true), Names{});
  EXPECT_EQ(ran(false), (Names{"cast", "cast", "mesh_rays", "mesh_rays", "scene_rays", "scene_rays", "scene_rays"}));
  EXPECT_EQ(w->judged, 0u);
}

// A device builds several structures in about the time of one where none of them waits on another.
TEST_F(Traced, WhatAFrameBuildsForItselfIsBuiltTogether) {
  open(8);
  ASSERT_NO_FATAL_FAILURE(w->open());
  w->resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  w->apart = true;
  std::vector<scene::Mat4> moving;
  for (U s = 0; s < 8; ++s) moving.push_back(at(.1f * float(s)));
  ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().cube, moving), draw(meshes().hills, {at(1)}, true), draw(meshes().fan, {at(2)}), ring(8)})));
  const Unit& u = w->attempts.back().units.back();
  std::map<std::string, std::vector<std::size_t>> at_pass;  // where a kind's pass of each number is
  std::map<std::string, std::size_t> works;
  std::set<U> had;
  for (std::size_t p = 0; p < u.passes.size(); ++p) {
    if (u.passes[p].kind != PassSite::Kind::Work) continue;
    const std::string& of = w->attempts.back().works[u.passes[p].work].implementation;
    at_pass[of + std::to_string(u.passes[p].tmpl)].push_back(p);
    if (had.insert(u.passes[p].work).second) ++works[of];
  }
  EXPECT_EQ(works["scene_rays"], 2u);
  EXPECT_EQ(works["mesh_rays"], 3u);
  const auto together = [&](const std::string& pass, std::size_t many) {
    const auto& all = at_pass[pass];
    ASSERT_EQ(all.size(), many) << pass;
    EXPECT_EQ(all.back() - all.front() + 1, many) << pass << ": others lie between";
  };
  for (const char* pass : {"scene_rays0", "scene_rays1", "scene_rays2"}) together(pass, works["scene_rays"]);
  together("mesh_rays0", works["mesh_rays"]);
}

/// The structures that the pass which asks reads: one use of the scene is all its fragment names.
std::set<std::string> asked(const World& w) {
  std::set<std::string> out;
  const Unit& u = w.attempts.back().units.back();
  for (U p = 0; p < u.passes.size(); ++p) {
    if (u.passes[p].kind != PassSite::Kind::Work || w.attempts.back().works[u.passes[p].work].implementation != "cast" || u.passes[p].tmpl) continue;
    for (U i = u.graph.passes[p].firstUse; i < u.graph.passes[p].firstUse + u.graph.passes[p].useCount; ++i) {
      const U s = u.graph.uses[i].slot;
      if (u.graph.slots[s].kind == gpu::SlotKind::Structure) out.insert(u.labels.slots[s].substr(0, u.labels.slots[s].find('#')));
    }
  }
  return out;
}

TEST_F(Traced, ThePassThatAsksTheSceneReadsAllItNames) {
  open(4);
  ASSERT_NO_FATAL_FAILURE(w->open());
  const auto d = frame({draw(meshes().cube, {at(0)}), ring(4)});
  const std::set<std::string> all{kSceneRays, kMeshRays, kSurfaceRays};
  ASSERT_NO_FATAL_FAILURE(ask(d));  // published
  EXPECT_EQ(asked(*w), all);
  ASSERT_NO_FATAL_FAILURE(ask(d, 1));  // read
  EXPECT_EQ(asked(*w), all);
  w->resolver.forget();
  w->resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  ASSERT_NO_FATAL_FAILURE(ask(d));  // kept
  EXPECT_EQ(asked(*w), all);
}

// A record is the device's own: 64 bytes on Vulkan, 72 on Metal (shaders/gpu/palladion/gpu/rays.slang).
TEST_F(Traced, TheRecordsTakeWhatTheDeviceReads) {
  for (const auto& [cls, each] : {std::pair{gpu::DeviceClass::VulkanCore, 64u}, std::pair{gpu::DeviceClass::AppleTile, 72u}}) {
    w.reset();
    open(1, true, cls);
    ASSERT_NO_FATAL_FAILURE(w->open());
    ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().cube, {at(0)}), draw(meshes().cube, {at(1)}), draw(meshes().hills, {at(2)})})));
    std::uint64_t records = 0;
    for (const Unit& u : w->attempts.back().units)
      for (U s = 0; s < u.slots.size(); ++s)
        if (u.labels.slots[s].ends_with(".records")) records = u.graph.slots[s].bytes;
    EXPECT_EQ(records, 3 * each);
  }
}

TEST_F(Traced, ASceneOverWhatIsKeptIsKept) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  w->resolver.policy = [](const ProductRequest& r) { return r.label.starts_with(kPartForm) ? Answer::Keep : Answer::Publish; };
  ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().cube, {at(0)})})));
  EXPECT_EQ(ran(true), Names{});
  EXPECT_EQ(asked(*w), (std::set<std::string>{kSceneRays, kMeshRays}));
  // The addresses are written as the scene is recorded, for that recording alone; where the casters are, before.
  const Unit& u = w->attempts.back().units.back();
  std::map<std::string, bool> streams;
  for (U s = 0; s < u.slots.size(); ++s)
    if (u.graph.slots[s].memory == gpu::Memory::Stream) streams[u.labels.slots[s].substr(u.labels.slots[s].rfind('.') + 1)] = u.graph.slots[s].recorded;
  EXPECT_TRUE(streams.at("named"));
  EXPECT_FALSE(streams.at("placed"));
}

TEST_F(Traced, ASceneWhoseMeshIsBuiltAgainIsBuiltAgain) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  const auto d = frame({draw(meshes().cube, {at(0)}), draw(meshes().hills, {at(1)})});
  ASSERT_NO_FATAL_FAILURE(ask(d));
  const Instance& i = w->attempts.back();
  for (const ProductAnswer& a : i.answers)
    if (a.product && a.product->label().find(kMeshRays) == std::string::npos && a.product->label().starts_with(kPartForm)) {
      w->resolver.forget(a.key);  // the first of the two meshes
      break;
    }
  ASSERT_NO_FATAL_FAILURE(ask(d, 1));
  EXPECT_EQ(ran(true), (Names{"mesh_rays", "mesh_rays", "mesh_rays", "mesh_rays", "scene_rays", "scene_rays", "scene_rays"}));
}

TEST_F(Traced, AMeshIsStoredAtTheSizeItIsFoundToTake) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  const auto d = frame({draw(meshes().hills, {at(0)}), draw(meshes().cube, {at(1)})});
  // As World::frame has it, but for what the first attempt is told, whose submission was rejected with another's.
  U told = 0;
  w->change = [&](InstanceContext& c) {
    if (told) return;
    Instantiated in = instantiate(c);
    ASSERT_TRUE(in.instance) << in.error;
    std::vector<UnitOutcome> outcomes;
    const Unit* mesh = nullptr;
    for (const Unit& u : in.instance->units) {
      outcomes.emplace_back(u.graph.segments.size());
      if (u.judged.empty() || told) continue;
      const Work& work = in.instance->works[u.works[0]];
      ASSERT_EQ(work.capacities.size(), 1u);
      EXPECT_EQ(in.instance->capacities[work.capacities[0]].node, work.nodes[0]->hash);
      if (work.nodes[0]->params[0].hash != meshes().hills) continue;
      mesh = &u;
      Verdict& v = outcomes.back()[u.judged[0].segment].verdict;
      ASSERT_EQ(u.judged[0].product, u.product);
      v.retry = v.reject = true, v.smaller = {{*u.product, work.capacities[0], 100'001}};
      ++told;
    }
    ASSERT_TRUE(mesh);
    w->resolver.forget();
    const Instantiated again = retry(*in.instance, outcomes, c);
    ASSERT_TRUE(again.instance) << again.error;
    U found = 0;
    for (const Unit& u : again.instance->units)
      for (U s = 0; s < u.slots.size(); ++s)
        if (u.graph.slots[s].own == gpu::Ownership::SharedDerived && u.graph.slots[s].produced && u.graph.slots[s].bytes == 100'096) ++found;
    EXPECT_EQ(found, 1u) << "the hills' alone, at the size they were found to take";
    w->resolver.forget();
  };
  ASSERT_NO_FATAL_FAILURE(ask(d));
  EXPECT_EQ(told, 1u);
}

// What a mesh's judge says of the words that its passes left: the size the device found, and the room it was made in.
TEST_F(Traced, AMeshStoredAsBuiltIsRightAndToldToBeSmaller) {
  open(1);
  ASSERT_NO_FATAL_FAILURE(w->open());
  ASSERT_NO_FATAL_FAILURE(ask(frame({draw(meshes().hills, {at(0)}), draw(meshes().cube, {at(1)})})));
  const Instance& i = w->attempts.back();
  U large = 0, small = 0;
  for (const Unit& u : i.units) {
    if (u.judged.empty()) continue;
    const Work& work = i.works[u.judged[0].work];
    const std::uint64_t made = i.answers[*u.product].product->component(0).bytes;
    const auto judged = [&](std::uint64_t size, std::uint32_t room) {
      const std::array<std::span<const std::byte>, 2> words{std::as_bytes(std::span(&size, 1)), std::as_bytes(std::span(&room, 1))};
      return work.exec->judge(0, words);
    };
    const std::uint32_t room = std::uint32_t(work.sizes.counts.at(0).total);
    const Judgement less = judged(made / 2, room), same = judged(made, room);
    EXPECT_TRUE(less.fits() && same.fits());
    EXPECT_EQ(less.needs[0].demand, made / 2);
    EXPECT_FALSE(same.less);
    // A small one is not worth it: it is stored as built, for good.
    const bool worth = made > kCompactFrom;
    EXPECT_EQ(less.less.has_value(), worth);
    if (less.less) EXPECT_EQ(less.less->demand, made / 2);
    // At a size it was found to take, it takes it: more is a wrong promise.
    const std::uint32_t found = std::uint32_t(made / 512);
    EXPECT_TRUE(judged(found * 256ull, found).fits() && !judged(found * 256ull, found).less);
    EXPECT_TRUE(judged(found * 256ull + 1, found).broken);
    ++(worth ? large : small);
  }
  EXPECT_EQ(large, 1u);
  EXPECT_EQ(small, 1u);
}

/// A kind that asks the scene as a 3D view would: Shared, with ids, and judged after each of its two passes.
void register_looked(Registry& r) {
  NodeKind k = *r.kind(kCast);
  k.id = "check.looked", k.ids = true, k.reuse = Reuse::Shared;
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "entity", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4;
  ASSERT_TRUE(r.add_form({"check.ids", {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = "check.looked", i.id = "looked";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {"check.hits", "check.ids", {{kSceneForm}, {exprnodes::kForm}, {kSceneForm}}};
  i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
    using enum gpu::Access;
    Fragment f;
    f.slots = {{"probe"}, {"early", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"late", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
    for (U k = 0; k < 2; ++k) {
      PassTemplate p, q;
      p.name = "ask";
      p.uses = {{SlotRef::input(0), Read, gpu::kStageCompute}, {SlotRef::own(0), Write, gpu::kStageCompute}};
      if (k) p.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
      if (k && n[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
      q.name = "tell", q.kind = gpu::PassKind::Copy;
      q.uses = {{SlotRef::own(0), Read, gpu::kStageCopy}, {SlotRef::own(1 + k), Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(p)), f.passes.push_back(std::move(q));
      f.judged.push_back({k ? "late" : "early", {1 + k}});
    }
    f.capacities = {"probe"};
    return f;
  };
  i.exec.sizes = [](const SizeContext&) {
    Sizes s;
    s.slots = {256, 4, 4};
    return s;
  };
  i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
  i.exec.record = [](RecordContext& c) {
    if (c.tmpl.kind == gpu::PassKind::Copy) c.list.copy(c.pass, 0, 0, 4);
    else if (auto* e = c.open()) (void)e->handle(c.uses[0].at(0)), e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer("check.looked", gpu::DeviceClass::VulkanCore, {"looked"}, &why)) << why;
}

// Ids asked of a view that the store holds: the view, the scene and its meshes are made again, privately, for them.
TEST_F(Traced, IdsOfAStoredViewAreAskedOfAPrivateScene) {
  open(1);
  w->also = register_looked;
  ASSERT_NO_FATAL_FAILURE(w->open());
  w->asker = "check.looked";
  const auto d = frame({draw(meshes().cube, {at(0)}), draw(meshes().hills, {at(1)})});
  ASSERT_NO_FATAL_FAILURE(ask(d));
  for (const CapacityId& c : w->attempts.back().capacities)
    if (!c.node.is_zero()) w->capacities.learn(c, 100'001);  // so that a published one is laid out at less than it is built in
  for (const bool meshes_kept : {true, false}) {
    w->ids = true;
    ASSERT_NO_FATAL_FAILURE(ask(d));
    EXPECT_EQ(ran(true), Names{});
    EXPECT_EQ(ran(false).count("scene_rays"), 3u);
    EXPECT_EQ(ran(false).count("mesh_rays"), 2u);
    EXPECT_EQ(ran(false).count("looked"), 4u);
    if (meshes_kept)
      for (const ProductAnswer& a : w->attempts.back().answers)
        if (a.product && a.product->label().find("check.hits") == std::string::npos) w->resolver.forget(a.key);
  }
}

// A frame made again after its scene was built carries what it kept, and not the scene: a mesh that it names may have
// been made anew meanwhile.
TEST_F(Traced, ARetryBuildsAPrivateSceneAgain) {
  open(1);
  w->also = register_looked;
  ASSERT_NO_FATAL_FAILURE(w->open());
  w->asker = "check.looked";
  w->resolver.policy = [](const ProductRequest& r) { return r.label.starts_with(kPartForm) ? Answer::Publish : Answer::Keep; };
  const auto d = frame({draw(meshes().cube, {at(0)}), draw(meshes().hills, {at(1)})});
  U told = 0;
  w->change = [&](InstanceContext& c) {
    const Instantiated in = instantiate(c);
    ASSERT_TRUE(in.instance) << in.error;
    const Unit& of = in.instance->units.back();
    ASSERT_EQ(of.graph.segments.size(), 2u);
    std::vector<UnitOutcome> outcomes;
    for (const Unit& u : in.instance->units) outcomes.emplace_back(u.graph.segments.size());
    for (const JudgedSegment& j : of.judged)
      if (j.segment == 1) {
        Verdict& v = outcomes.back()[1].verdict;
        v.retry = true, v.demands = {{in.instance->works[j.work].capacities[0], 512}}, ++told;
      }
    w->resolver.forget();  // the meshes'
    const Instantiated again = retry(*in.instance, outcomes, c);
    ASSERT_TRUE(again.instance) << again.error;
    const Unit& u = again.instance->units.back();
    U scenes = 0;
    for (U s = 0; s < u.slots.size(); ++s)
      if (u.graph.slots[s].kind == gpu::SlotKind::Structure && u.graph.slots[s].own == gpu::Ownership::FrameLocal) {
        ++scenes;
        EXPECT_FALSE(u.graph.slots[s].carried) << u.labels.slots[s];
      }
    EXPECT_EQ(scenes, 1u);
    w->resolver.forget();
  };
  ASSERT_NO_FATAL_FAILURE(ask(d));
  EXPECT_EQ(told, 1u);
}

TEST_F(Traced, ASurfaceIsRefittedOrRebuiltFromStepToStep) {
  open(8);
  ASSERT_NO_FATAL_FAILURE(w->open());
  const auto d = frame({ring(8)});
  ASSERT_NO_FATAL_FAILURE(ask(d));
  EXPECT_EQ(ran(true).count(kRefitted), 3u);
  w->resolver.forget();
  w->chooser.name = kRebuilt;
  ASSERT_NO_FATAL_FAILURE(ask(d));
  EXPECT_EQ(ran(true).count(kRebuilt), 1u);
  w->resolver.forget();
  w->chooser.name = {};
  ASSERT_NO_FATAL_FAILURE(ask(frame({ring(1)})));  // still in the shutter
  EXPECT_EQ(ran(true).count(kRefitted), 1u);
}

ir::Hash key(const World& w, const std::shared_ptr<const scene::FrameDescription>& d, U camera = 0) {
  GraphBuilder b(*w.registry);
  const auto c = Casters::of(d, w.steps);
  if (!c) return {};
  b.picture(b.add(kCast, {Value::u32(camera)}, {{Input::of(add_scene(b, *c))}, {}, {}}));
  const auto g = b.build();
  EXPECT_TRUE(g.graph);
  for (const Node& n : g.graph->nodes())
    if (n.kind->id == kSceneRays) return n.hash;
  return {};
}

TEST_F(Traced, TheScenesKeyFollowsWhatItHoldsAndNothingElse) {
  open(8);
  ASSERT_NO_FATAL_FAILURE(w->open());
  std::vector<scene::Mat4> moving;
  for (U s = 0; s < 8; ++s) moving.push_back(at(.1f * float(s)));
  const std::vector<scene::Draw3> draws{draw(meshes().cube, moving), draw(meshes().hills, {at(1)}, true), ring(8)};
  const ir::Hash k = key(*w, frame(draws));
  EXPECT_FALSE(k.is_zero());
  EXPECT_EQ(key(*w, frame(draws), 1), k);
  EXPECT_EQ(key(*w, frame(draws, {.camera = 2})), k);
  EXPECT_EQ(key(*w, frame(draws, {.fill = .7f})), k);
  const auto with = [&](std::size_t which, auto&& change) {
    auto other = draws;
    change(other[which]);
    return key(*w, frame(std::move(other)));
  };
  EXPECT_EQ(with(0, [](auto& d) { d.material.base_color = {1, 0, 0, 1}; }), k);
  EXPECT_EQ(with(1, [](auto& d) { d.material.base_color[3] = .9f; }), k) << "how much light passes is the kernel's to read";
  EXPECT_EQ(with(1, [](auto& d) { d.double_sided = true; }), k);
  EXPECT_NE(with(0, [](auto& d) { d.model[3].at[0] += .01f; }), k);
  EXPECT_NE(with(0, [](auto& d) { d.mesh = meshes().fan; }), k);
  EXPECT_NE(with(1, [](auto& d) { d.translucent = false; }), k);
  EXPECT_NE(with(1, [](auto& d) { d.casts_shadows = false; }), k);
  EXPECT_NE(with(2, [](auto& d) { d.kernel.params[5] += .01f; }), k);
}

TEST_F(Traced, ADeviceWithoutRaysIsRefusedByName) {
  open(1, false);
  Registry r;
  register_engine_forms(r);
  exprnodes::register_kind(r);
  exprnodes::register_tape(r);
  register_rays(r);
  std::string why;
  const auto registry = r.freeze(&why);
  ASSERT_TRUE(registry) << why;
  const auto p = builtin_preset("preview", *registry);
  ASSERT_TRUE(p);
  EXPECT_FALSE(resolve_preset(*p, *registry, td->device().deviceClass(), td->device().facts(), &why));
  EXPECT_NE(why.find("needs rays"), std::string::npos) << why;
}

}  // namespace
}  // namespace palladion::render::rays::test
