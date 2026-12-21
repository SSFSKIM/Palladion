// A synchronous Engine worker on N3 plans, against product_model.h.
// This target owns no threads. Each hook runs on the worker's stack.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <random>
#include <stdexcept>

#include "palladion/graph/key.h"
#include "palladion/render/loop/engine.h"
#include "product_cases.h"
#include "support.h"

namespace palladion::render::loop {
namespace products {

struct Plans {
  graph::test::World w;
  EngineJob job;
  std::shared_ptr<Described> desc;
  std::map<ir::Hash, unsigned> ids;
  std::array<Bytes, 4> bytes{};

  Plans() {
    using namespace graph;
    using namespace graph::test;
    NodeKind k;
    k.id = "t.test_product";
    k.stage = Stage::Frame;
    auto layers = port("inputs", display());
    layers.list = true;
    k.inputs = {layers};
    k.params = {u32("id")};
    k.output = [](const TypeArgs&) { return display(); };
    k.reuse = Reuse::Shared;
    w.r.add_kind(k);
    Component component;
    component.kind = gpu::SlotKind::Bytes;
    component.name = "pixels";
    component.record_bytes = 1;
    component.memory = gpu::Memory::Scratch;
    w.r.add_form({"t.test_bytes", {component}, "roundHalf", false});
    auto x = impl(k.id, k.id, "", {"t.test_bytes", "", {}}, generic);
    x.exec.outputs = [this](const SizeContext& c) {
      return std::vector<std::vector<Bytes>>{{bytes.at(c.nodes.front()->params.front().u)}};
    };
    add(w.r, std::move(x));
    for (auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) w.r.prefer(k.id, c, {k.id});
    job.spec.id = 1;
    job.spec.streams = {{3, 0}};
    job.registry = w.snapshot();
    job.pipelines = w.pipelines();
    job.preset = std::make_shared<ResolvedPreset>(w.preset());
    job.estimateNs = 1;
  }

  void plan(const Scenario& s) {
    using namespace graph;
    GraphBuilder b(*job.registry);
    const auto fill = b.add("t.fill", test::den1());
    std::vector<NodeRef> nodes;
    std::vector<Input> roots;
    for (unsigned i = 0; i < s.n; ++i) {
      std::vector<Input> inputs;
      for (unsigned j = 0; j < i; ++j)
        if (s.inputs[i] & bit(j)) inputs.push_back(Input::of(nodes[j]));
      if (inputs.empty()) inputs.push_back(Input::of(fill));
      nodes.push_back(b.add("t.test_product", test::seed(i), {inputs}));
      if (s.roots & bit(i)) roots.push_back(Input::of(nodes.back()));
    }
    const auto pic = b.add("t.stack", {}, {roots});
    b.picture(pic);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(pic)}}));
    desc = std::make_shared<Described>();
    desc->graph = std::make_shared<Graph>(test::built(b.build()));
    auto p = test::plan_of(*desc->graph, *job.preset, w.r);
    if (!p.plan) throw std::runtime_error(p.error);
    desc->canonical = std::make_shared<Canonical>(std::move(p.canonical));
    desc->plan = p.plan;
    ids.clear();
    const auto layout = stored_layout("t.test_bytes", job.preset->tuning("slot_bytes_limit").value_or(0));
    for (const auto& node : desc->graph->nodes())
      if (node.kind->id == "t.test_product")
        ids.emplace(product_key(node.hash, Port::Main, job.preset->key, job.renderEpoch, layout), node.params.front().u);
    if (ids.size() != s.n) throw std::runtime_error("missing shared node");
  }
};
}  // namespace products

struct EngineTestPeer {
  static products::Path drive(products::Plans& plan, const products::Scenario& s, Mutation mutation) {
    using namespace products;
    plan.bytes = s.bytes;
    auto& td = *plan.w.td;
    auto& dev = td.device();
    auto& budget = dev.derivedBudget();
    if (budget.used()) throw std::runtime_error("charge left by previous case");
    budget.setLimit(1 << 16);
    td.refuseAllocationsAfter(~0ull);
    EngineOptions options;
    options.core.mutation = mutation;
    Engine::ProductProbe hooks;
    Engine e(dev, options, &hooks);
    e.seedJob(plan.job, 1, plan.desc);
    auto& c = e.core_;
    const auto id = [&](unsigned i) -> Key { return s.reverse ? s.n - i : i + 1; };
    const auto index = [&](Key k) -> unsigned {
      if (k < 1 || k > s.n) throw std::runtime_error("unknown dense id");
      return s.reverse ? s.n - k : k - 1;
    };
    std::vector<Effect> effects;
    Event job;
    job.kind = Event::Kind::AddJob;
    job.spec = plan.job.spec;
    c.step(job, effects);
    for (unsigned i = 0; i < 3; ++i) {
      Event d;
      d.kind = Event::Kind::Described;
      d.job = 1;
      d.pos = i;
      c.step(d, effects);
    }
    const auto it = std::find_if(effects.begin(), effects.end(), [](const Effect& x) {
      return x.kind == Effect::Kind::Instantiate && x.pos == 1;
    });
    if (it == effects.end()) throw std::runtime_error("missing Instantiate");
    const auto work = *it;
    const auto winner = c.winnerAttempt();
    const auto other = c.current(1, 0, 2);
    for (const auto& [hash, i] : plan.ids) {
      const Key key = id(i);
      e.keys_.emplace(hash, key);
      if (s.state[i] == Availability::Absent) continue;
      auto& claim = c.claims_[key];
      claim.gen = 1;
      claim.state = s.state[i] == Availability::Hit ? ClaimState::Trusted : ClaimState::Claimed;
      claim.producer = s.state[i] == Availability::Hit ? 0 : other;
      gpu::ComponentDesc component;
      component.kind = gpu::SlotKind::Bytes;
      component.bytes = s.bytes[i];
      auto p = dev.product(budget, {component}, "prior");
      if (p->state() == gpu::ProductState::Refused) throw std::runtime_error(p->refusal());
      e.products_[{key, 1}] = {std::move(p), {1}};
    }
    budget.setLimit(s.limit);  // a lowered limit leaves previous holdings charged
    Path path;
    Key first = 0, making = 0;
    std::shared_ptr<gpu::Product> tail;
    const auto arm = [](Obstacle o) {
      if (o == Obstacle::Root) return Wait::Budget;
      if (o == Obstacle::Device) return Wait::Device;
      if (o == Obstacle::None) return Wait::None;
      throw std::runtime_error("unexpected obstacle");
    };
    hooks.before = [&](Key k) {
      if (!first) first = k;
      making = k;
      td.refuseAllocationsAfter(int(index(k)) == s.refuse ? 0 : ~0ull);
    };
    hooks.after = [&](Key key, std::uint64_t gen, const graph::Resolution& r,
                      const ProductWalk& walk, const gpu::RoomTicket& t) {
      Point p;
      p.key = index(key);
      if (p.key >= s.n || gen > 1) throw std::runtime_error("unexpected key or generation");
      p.generation = gen;
      p.reply = r.answer == graph::Answer::Keep ? Reply::Keep :
                r.answer == graph::Answer::Read ? Reply::Read : Reply::Publish;
      p.acquired = making == key;
      making = 0;
      p.used = budget.used();
      p.held = walk.held;
      p.never = walk.never;
      if (t.obstacle() == gpu::RoomObstacle::Budget) p.ticket = Wait::Budget;
      else if (t.obstacle() == gpu::RoomObstacle::Device) p.ticket = Wait::Device;
      else if (t.obstacle() != gpu::RoomObstacle::None) throw std::runtime_error("unexpected ticket");
      p.arm = arm(walk.obstacle);
      p.request = t.bytes();
      if (p.request != walk.request || bool(t) != walk.waiting) throw std::runtime_error("ticket changed");
      for (const auto& [kg, entry] : e.products_)
        if (entry.first.use_count() > 1) p.pins.emplace(index(kg.first), kg.second);
      for (const auto& [k, g] : walk.pins)
        if (!p.pins.contains({index(k), g})) throw std::runtime_error("unbacked pin");
      if (p.pins.size() != walk.pins.size()) throw std::runtime_error("unaccounted pin");
      path.asks.push_back(p);
      if (mutation == Mutation::HandlesAfterPost && r.product) tail = r.product;
      // Core lock is held across acquisition: the legal takeover is
      // between two atomic answers, never halfway through allocation.
      if (s.takeover == path.asks.size() && first && c.resolve(winner, first) != Resolved::Publish)
        throw std::runtime_error("takeover failed");
    };
    hooks.posted = [&](const Event& d) {
      if (!d.text.empty() && (path.asks.empty() || !path.asks.back().never)) throw std::runtime_error(d.text);
      path.result = arm(d.obstacle);
      path.request = d.value;
      if ((d.answer == Answer::Wait) != (path.result != Wait::None)) throw std::runtime_error("missing ticket");
      effects.clear();
      c.step(d, effects);
      const auto& stages = c.positionRecords().at({1, 0, 1}).stages;
      path.verdict = std::ranges::any_of(stages, [&](const StageNote& n) {
        return n.att == work.att && n.stage == StageNote::Stage::Instantiate;
      });
      // The scheduler can retire the runtime immediately at publication.
      // A worker-local reference beyond this frontier prevents eviction.
      Event cancel;
      cancel.kind = Event::Kind::Cancel;
      cancel.job = 1;
      const auto outstanding = std::move(effects);
      c.step(cancel, effects);
      // A successful instance may already have emitted admissions, a
      // superseded one a fresh Instantiate. Return these cancelled leases.
      for (const auto& x : outstanding) {
        if (x.att != work.att) continue;
        Event back;
        back.req = x.req;
        back.att = x.att;
        if (x.kind == Effect::Kind::Admit) {
          back.kind = Event::Kind::Admitted;
          back.answer = Answer::Never;
        } else if (x.kind == Effect::Kind::Instantiate) back.kind = Event::Kind::Instantiated;
        else continue;
        c.step(back, effects);
      }
      if (c.needsInstance(work.att)) throw std::runtime_error("instance still leased at eviction");
      e.evictProducts();
      for (unsigned i = 0; i < s.n; ++i)
        if (s.state[i] == Availability::Hit && !e.products_.contains({id(i), 1})) path.evictable |= bit(i);
      tail.reset();
    };
    e.doInstantiate(work, false);
    return path;
  }
};

namespace products {
namespace {
Scenario flat(unsigned n) {
  Scenario s;
  s.n = n;
  s.roots = bit(n) - 1;
  s.bytes.fill(256);
  s.limit = n * 256;
  return s;
}

TEST(ProductWalk, Divergences) {
  Plans p;
  auto check = [&](Scenario s, Mutation m, const char* name) {
    p.plan(s);
    const auto expected = derive(s);
    const auto actual = EngineTestPeer::drive(p, s, Mutation::None);
    EXPECT_EQ(compare(expected, actual), "");
    const auto error = m == Mutation::None ? compare(derive(s, true), actual)
                                           : compare(expected, EngineTestPeer::drive(p, s, m));
    std::printf("[mutant] %s -> %s\n", name, error.c_str());
    EXPECT_TRUE(error.starts_with(name)) << error;
  };
  auto s = flat(3);
  s.refuse = 1;
  check(s, Mutation::AcquireAfterWait, "D1");
  check(s, Mutation::None, "order");
  check(s, Mutation::ProductDeviceAsRoot, "D2");
  s.takeover = 3;
  check(s, Mutation::SupersededVerdict, "D3");
  s = flat(2);
  s.state[0] = Availability::Hit;
  s.refuse = 1;
  check(s, Mutation::HandlesAfterPost, "D4");
}
// Every distinct legal barrier for this real walk. Only the scenario
// and insertion point go into derive(), never an observed key or order.
void runCases(unsigned shard, bool random, bool pilot, unsigned seed = 0x588455u) {
  Plans plan;
  Scenario last;
  std::uint64_t count = 0, base = 0, ordinal = 0;
  auto run = [&](Scenario s) {
    if (ordinal++ % 4 != shard || (pilot && (ordinal / 4) % 200 != 0)) return;
    if (s.n != last.n || s.roots != last.roots || s.inputs != last.inputs) {
      plan.plan(s);
      last = s;
    }
    const auto check = [&]() {
      const auto expected = derive(s);
      auto actual = EngineTestPeer::drive(plan, s, Mutation::None);
      if (auto error = compare(expected, actual); !error.empty())
        throw std::runtime_error(error + " in case " + std::to_string(ordinal) +
                                 " takeover " + std::to_string(s.takeover));
      ++count;
      return actual;
    };
    ++base;
    const auto normal = check();
    bool owns = false;
    for (unsigned i = 0; i < normal.asks.size(); ++i) {
      owns |= normal.asks[i].acquired;
      if (!owns) continue;
      s.takeover = i + 1;
      check();
    }
  };
  if (random) {
    // Manual guard against unsound size-class assumptions. Draw the
    // original per-key sizes independently; do not use representatives.
    std::printf("[product] seed 0x%x\n", seed);
    std::mt19937 rng(seed);
    for (auto s : shapes())
      for (unsigned j = 0; j < 704; ++j) {
        for (unsigned i = 0; i < s.n; ++i) {
          s.bytes[i] = 256 * (1 + rng() % 3);
          s.state[i] = Availability(rng() % 3);
        }
        s.refuse = int(rng() % (s.n + 1)) - 1;
        s.reverse = rng() % 2;
        limits(s, rng() % 3);
        run(s);
      }
  } else {
    representatives(run);
  }
  std::printf("[product] shard %u: %llu baseline, %llu including takeovers\n",
              shard, (unsigned long long)base, (unsigned long long)count);
  EXPECT_GT(count, base);
}

#define PRODUCT_SHARD(n) \
  TEST(ProductWalk, Sample##n) { runCases(n, true, false); } \
  TEST(ProductWalk, Pilot##n) { runCases(n, false, true); } \
  TEST(ProductWalk, Exhaustive##n) { runCases(n, false, false); }
PRODUCT_SHARD(0)
PRODUCT_SHARD(1)
PRODUCT_SHARD(2)
PRODUCT_SHARD(3)
#undef PRODUCT_SHARD

TEST(ProductWalk, DISABLED_ManualSample) {
  const char* value = std::getenv("PLD_LOOP_PRODUCT_SEED");
  const auto seed = value ? unsigned(std::stoul(value, nullptr, 0)) : std::random_device{}();
  for (unsigned i = 0; i < 4; ++i) runCases(i, true, false, seed);
}
}  // namespace
}  // namespace products
}  // namespace palladion::render::loop
