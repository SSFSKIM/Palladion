// A synchronous Engine worker on N3 plans, against product_model.h.
// This target owns no threads. Each hook runs on the worker's stack.
#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <random>
#include <stdexcept>

#include "palladion/graph/key.h"
#include "list_kinds.h"
#include "palladion/render/loop/engine.h"
#include "made_ranges.h"
#include "no_load_guard.h"
#include "product_cases.h"
#include "residents.h"
#include "support.h"

namespace palladion::render::loop {
namespace products {

struct Plans {
  graph::test::World w;
  EngineJob job;
  std::shared_ptr<Described> desc;
  std::map<ir::Hash, unsigned> ids;
  std::array<Bytes, 4> bytes{};

  explicit Plans(bool reclaimThread = false) {
    gpu::DeviceOptions options;
    options.reclaimThread = reclaimThread;
    w.td = gpu::trace::TraceDevice::create(w.cls, gpu::trace::factsFor(w.cls), options);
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
    job.spec.window = 4;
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

// Focused fault cases force each side of the subscription hand-off.
// The full family uses whichever event the real layer delivered first.
enum class Delivery { Automatic, Room, Tick };

struct EngineTestPeer {
  // Also drive a whole failing job: both real creation tickets must
  // drain even though neither can fire until its owner's first pin drops.
  static void deviceReplay(products::Plans& plan, const products::Scenario& s,
                           bool resident = false, Mutation mutation = Mutation::None) {
    plan.bytes = s.bytes;
    auto& td = *plan.w.td;
    auto& dev = td.device();
    td.refuseAllocationsAfter(~0ull);
    dev.derivedBudget().setLimit(s.limit);
    Engine::ProductProbe hooks;
    unsigned refusals = 0;
    hooks.before = [&](Key k) { td.refuseAllocationsAfter(resident || k == 2 ? 0 : ~0ull); };
    hooks.after = [](auto&&...) {};
    hooks.posted = [&](const Event& d) {
      EXPECT_EQ(d.answer, Answer::Wait);
      EXPECT_EQ(d.obstacle, Obstacle::Device);
      EXPECT_EQ(d.productHeld, resident ? 0 : s.charge(0));
      ++refusals;
    };
    EngineOptions options;
    options.publishAll = true;  // the walks here are over published products
    options.core.mutation = mutation;
    std::unique_ptr<Engine> owner(new Engine(dev, options, &hooks));
    Engine& e = *owner;
    std::weak_ptr<Engine::Inbox> inbox = e.inbox_;
    for (const auto& [hash, i] : plan.ids) e.keys_.emplace(hash, i + 1);
    auto job = plan.job;
    job.spec.streams.front().positions = 1;
    auto desc = std::make_shared<Described>(*plan.desc);
    if (resident) desc->residents = e.residents()->request(madeRequest({{11, 256}}));
    e.seedJob(job, 0, desc);
    Event event;
    event.kind = Event::Kind::AddJob;
    event.spec = job.spec;
    e.post(event);
    unsigned rooms = 0, detached = 0;
    while (e.takePosted(event)) {
      ASSERT_LT(e.core_.processed(), 64u);
      if (event.kind == Event::Kind::Room) ++rooms;
      detached += event.detached.size();
      std::vector<Effect> out;
      e.core_.step(event, out);
      for (const auto& x : out) {
        if (x.kind == Effect::Kind::Describe || x.kind == Effect::Kind::Finish) {
          Event a;
          a.kind = x.kind == Effect::Kind::Describe ? Event::Kind::Described : Event::Kind::Finished;
          a.job = x.job;
          if (resident && x.kind == Effect::Kind::Describe) a.set = e.residents_->rangeSet(desc->residents);
          e.post(a);
        } else if (x.kind == Effect::Kind::Load) {
          e.doLoad(x);
        } else if (x.kind == Effect::Kind::Instantiate) {
          e.doInstantiate(x, false);
        } else {
          ASSERT_EQ(x.lane, Lane::Scheduler);
          e.execSched(x);
        }
      }
    }
    // The cohort may wake a first refusal immediately. Count real
    // returns, not a fixed number of retries per resolution.
    EXPECT_GE(refusals, 2u);
    EXPECT_EQ(rooms + detached, refusals);
    if (resident) EXPECT_GT(detached, 0u);
    EXPECT_EQ(e.core_.attemptRecords().size(), 2u);
    EXPECT_TRUE(e.core_.attemptRecords().uncounted().rbegin()->second.cold);
    EXPECT_EQ(e.core_.failure(1), Failure::Impossible);
    EXPECT_TRUE(e.core_.failureText(1).starts_with("the loop judged the instance final: a product creation"));
    EXPECT_EQ(e.productTicketsOutstanding(), 0u);
    EXPECT_EQ(dev.derivedBudget().used(), 0u);
    EXPECT_TRUE(e.core_.quiescent());
    owner.reset();
    if (resident) {
      ASSERT_TRUE(hooks.resident);
      if (!inbox.expired()) std::printf("[mutant] strong-product-callback -> inbox alive past teardown\n");
      EXPECT_EQ(inbox.expired(), mutation != Mutation::StrongProductCallback);
      hooks.resident->retire();
      hooks.resident.reset();
      // The range's memory let go, after shutdown. A drop frees nothing on its thread (gpu.h, "Release"): the reclaim
      // step does, and the memory's return invokes the late callback. Where the device has no reclaim thread this
      // call stands in for it; where it has one, either may make the free, so the free is waited for (nothing
      // pending, in progress included), and then the callback it calls, which is what releases the strong capture
      // of the mutant (the weak one's inbox expired at the teardown above, whatever happens here).
      dev.reclaim();
      for (int i = 0; i < 5000 && dev.outstanding().pendingFrees; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      EXPECT_EQ(dev.outstanding().pendingFrees, 0u) << "the late range was not freed";
      for (int i = 0; i < 5000 && !inbox.expired(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      EXPECT_TRUE(inbox.expired());
    }
    EXPECT_EQ(dev.errorCount(), 0u);
  }

  static products::Restart ownership(const Core& c, AttemptId producer, AttemptId winner, const auto& index) {
    // Sample while both attempts still exist. Cancellation would
    // erase exactly the obsolete memberships we need to detect.
    const auto* former = c.attempt(producer);
    const auto* head = c.attempt(winner);
    if (!former || !head) throw std::runtime_error("attempt disappeared during takeover");
    products::Restart r;
    const auto capture = [&](const auto& a, products::Generations& gens, unsigned& adopted) {
      for (auto [k, g] : a.claims) {
        if (!g || gens[index(k)]) throw std::runtime_error("invalid or duplicate claim");
        gens[index(k)] = g;
        const auto& claim = c.claims().at(k);
        r.linked &= claim.gen == g && claim.producer == a.id && claim.state == ClaimState::Claimed;
      }
      for (Key k : a.adopted) adopted |= products::bit(index(k));
    };
    capture(*former, r.former, r.adopted);
    capture(*head, r.winner, r.taken);
    r.reads = !former->reads.empty() || !former->ownReads.empty();
    for (const auto& [k, claim] : c.claims()) {
      if (claim.state == ClaimState::Claimed) {
        if (claim.producer == producer) r.linked &= r.former[index(k)] == claim.gen;
        if (claim.producer == winner) r.linked &= r.winner[index(k)] == claim.gen;
      }
      r.waiters |= std::ranges::find(claim.waiters, producer) != claim.waiters.end();
    }
    return r;
  }

  static void runReclaims(Engine& e, std::vector<Effect>& effects) {
    for (const auto& x : effects)
      if (x.kind == Effect::Kind::Reclaim) e.execSched(x);
    std::erase_if(effects, [](const Effect& x) { return x.kind == Effect::Kind::Reclaim; });
  }

  static products::Drain drain(Engine& e, const Effect& work, const Event& d, bool consumedRoom,
                               std::vector<Effect>& effects) {
    using products::Drain;
    Core& c = e.core_;
    // The subscription outlives its owner, not its Room. Tick alone
    // must leave an ownerless request until the real detach or Room.
    const auto q = work.req;
    const auto entry = c.pending_.find(q);
    const bool pending = entry != c.pending_.end();
    Drain status = Drain::Once;
    if (consumedRoom) {
      if (pending || c.ticketWaiters_ != 0) status = Drain::RoomMismatch;
    } else if (!pending || entry->second.att || !entry->second.roomWait ||
               entry->second.kind != work.kind || entry->second.onDevice != (d.obstacle == Obstacle::Device) ||
               c.ticketWaiters_ != 1) status = Drain::TickMismatch;

    // A superseded budget wait (before answer consumption) has no
    // Device detach. Grant real credit, so even a store of claimed
    // generations cannot hold the callback indefinitely.
    if (d.obstacle == Obstacle::Root) e.dev_.derivedBudget().setLimit(1 << 16);
    unsigned rooms = consumedRoom, detaches = 0;
    for (unsigned n = 0;; ++n) {
      if (n >= 16) throw std::runtime_error("subscription did not drain");
      runReclaims(e, effects);
      Event event;
      if (!e.takePosted(event)) break;
      if (event.kind == Event::Kind::Room) {
        if (event.req != q) throw std::runtime_error("foreign Room");
        ++rooms;
      }
      for (Req retired : event.detached) {
        if (event.kind != Event::Kind::Reclaimed || retired != q || d.obstacle != Obstacle::Device)
          throw std::runtime_error("foreign detach");
        ++detaches;
      }
      c.step(event, effects);
    }
    const auto& tickets = *e.productTickets_;
    if (status == Drain::Once && (rooms + detaches != 1 || c.ticketWaiters_ || c.pending_.contains(q) ||
        c.earlyRoom_.contains(q) || tickets.registered != 1 || tickets.called != rooms || tickets.detached != detaches))
      status = Drain::Unbalanced;
    return status;
  }

  static products::Path drive(products::Plans& plan, const products::Scenario& s, Mutation mutation,
                              bool winnerWalk = false, Delivery delivery = Delivery::Automatic) {
    using namespace products;
    plan.bytes = s.bytes;
    auto& td = *plan.w.td;
    auto& dev = td.device();
    auto& budget = dev.derivedBudget();
    if (budget.used()) throw std::runtime_error("charge left by previous case");
    budget.setLimit(1 << 16);
    td.refuseAllocationsAfter(~0ull);
    EngineOptions options;
    options.publishAll = true;  // the walks here are over published products
    options.core.mutation = mutation;
    Engine::ProductProbe hooks;
    Engine e(dev, options, &hooks);
    const auto pos = winnerWalk ? 0u : 1u;
    e.seedJob(plan.job, pos, plan.desc);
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
    const auto it = std::find_if(effects.begin(), effects.end(), [pos](const Effect& x) {
      return x.kind == Effect::Kind::Instantiate && x.pos == pos;
    });
    if (it == effects.end()) throw std::runtime_error("missing Instantiate");
    const auto work = *it;
    const auto winner = c.winnerAttempt();
    const auto other = c.current(1, 0, 2);
    std::array<std::weak_ptr<gpu::Product>, 4> handles;
    for (const auto& [hash, i] : plan.ids) {
      const Key key = id(i);
      e.keys_.emplace(hash, key);
      e.wants_.emplace(key, Engine::Where{1, 0, pos});  // as the demand pass leaves it: the frame evicts none of its own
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
      handles[i] = p;
      e.products_[{key, 1}] = {std::move(p), {1}, s.charge(i), 0};
    }
    budget.setLimit(s.limit);  // a lowered limit leaves previous holdings charged
    Path path;
    path.asks.reserve(s.n);
    Key first = 0, making = 0;
    std::shared_ptr<gpu::Product> tail;
    const auto arm = [](Obstacle o) {
      if (o == Obstacle::Root) return Wait::Budget;
      if (o == Obstacle::Device) return Wait::Device;
      if (o == Obstacle::None) return Wait::None;
      throw std::runtime_error("unexpected obstacle");
    };
    hooks.before = [&](Key k) {
      // This device has no reclaim thread: a drop frees nothing on its thread (gpu.h, "Release"), and the engine
      // asks for a reclaim only after an event. This call stands in for the reclaim thread, which frees what the
      // walk has dropped so far before the next creation is judged, as a drop's own free used to.
      dev.reclaim();
      if (!first) first = k;
      making = k;
      const bool refuse = int(index(k)) == s.refuse;
      td.refuseAllocationsAfter(refuse ? 0 : ~0ull);
      if (refuse && delivery == Delivery::Tick) {
        // A first refusal can wake with its cohort. Refuse an isolated
        // make first so the worker enters gated with a real charge held.
        gpu::ComponentDesc component;
        component.kind = gpu::SlotKind::Bytes;
        component.bytes = s.bytes[index(k)];
        auto prior = dev.product(budget, {component}, "gate");
        if (!prior->refused().waits()) throw std::runtime_error("gate did not refuse");
      }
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
      std::size_t pins = 0;
      for (const auto& [kg, entry] : e.products_) {
        if (entry.product.use_count() == 1) continue;
        p.pins[index(kg.first)] = kg.second;
        ++pins;
      }
      for (const auto& [k, g] : walk.pins)
        if (!g || p.pins[index(k)] != g) throw std::runtime_error("unbacked pin");
      if (pins != walk.pins.size()) throw std::runtime_error("unaccounted pin");
      path.asks.push_back(p);
      if (p.acquired && r.product) handles[p.key] = r.product;
      if (mutation == Mutation::HandlesAfterPost && r.product) tail = r.product;
      // Core lock is held across acquisition: the legal takeover is
      // between two atomic answers, never halfway through allocation.
      if (s.takeover == path.asks.size() && first && c.resolve(winner, first) != Resolved::Publish)
        throw std::runtime_error("takeover failed");
    };
    hooks.posted = [&](const Event&) {
      Event d;
      if (!e.takePosted(d) || d.kind != Event::Kind::Instantiated || d.req != work.req)
        throw std::runtime_error("missing instantiation answer");
      if (!d.text.empty() && (path.asks.empty() || !path.asks.back().never)) throw std::runtime_error(d.text);
      path.result = arm(d.obstacle);
      path.request = d.value;
      path.postedHeld = d.productHeld;
      path.postedLimit = d.productLimit;
      if ((d.answer == Answer::Wait) != (path.result != Wait::None)) throw std::runtime_error("missing ticket");
      effects.clear();
      c.step(d, effects);
      if (winnerWalk && std::ranges::none_of(effects, [&](const Effect& x) {
            return x.kind == Effect::Kind::Reclaim && x.flag && x.probe == work.req;
          })) throw std::runtime_error("D2: the Device product refusal has no matching reclaim probe");
      // Read the disposition after the real scheduler step, not the
      // worker's intent. Both a recoverable Wait and Impossible add notes.
      const auto& stages = c.positionRecords().at({1, 0, pos}).stages;
      path.noted = std::ranges::any_of(stages, [&](const StageNote& n) {
        return n.att == work.att && n.stage == StageNote::Stage::Instantiate;
      });
      const auto* a = c.attempt(work.att);
      if (c.failure(1) == Failure::Impossible) path.decision = Decision::Impossible;
      else if (c.failure(1) == Failure::Instantiation) path.decision = Decision::Never;
      else if (c.failure(1) != Failure::None || !a) throw std::runtime_error("unexpected attempt failure");
      else if (a->productWait == work.req) path.decision = Decision::Waiting;
      else if (!a->rounds.empty()) path.decision = Decision::Accepted;
      else if (a->phase == Phase::Candidate || (a->req && a->req != work.req)) path.decision = Decision::Superseded;
      else throw std::runtime_error("no disposition for the posted walk");
      const bool superseded = s.takeoverParked || s.takeover != 0;
      bool consumedRoom = false;
      if (s.takeoverParked) {
        if (path.decision != Decision::Waiting || !first || c.resolve(winner, first) != Resolved::Publish)
          throw std::runtime_error("no parked claim to take");
        // The first gated refusal can already have queued Room.
        // Honour that FIFO order, else let a scheduler tick observe it.
        if (delivery == Delivery::Room) budget.setLimit(s.limit + 256);  // a real credit return
        Event tick;
        tick.kind = Event::Kind::Tick;
        e.post(tick);  // behind any synchronous Room, ahead of the reclaim answer
        runReclaims(e, effects);
        Event next;
        if (!e.takePosted(next)) throw std::runtime_error("missing scheduler event");
        consumedRoom = next.kind == Event::Kind::Room && next.req == work.req;
        if (!consumedRoom && next.kind != Event::Kind::Tick) throw std::runtime_error("wrong ticket");
        if ((delivery == Delivery::Room && next.kind != Event::Kind::Room) ||
            (delivery == Delivery::Tick && next.kind != Event::Kind::Tick))
          throw std::runtime_error("wrong first event in the forced delivery");
        c.step(next, effects);
        const auto* former = c.attempt(work.att);
        path.retiredPark = former && !former->productWait && former->productObstacle == Obstacle::None &&
            !former->productRequest && !former->reresolve &&
            (former->phase == Phase::Candidate || (former->req && former->req != work.req));
      }
      if (superseded) path.restart = ownership(c, work.att, winner, index);
      if (superseded && d.answer == Answer::Wait) {
        path.drain = drain(e, work, d, consumedRoom, effects);
        if (delivery == Delivery::Tick && path.drain == Drain::Once && e.productTickets_->detached != 1)
          throw std::runtime_error("the forced Tick did not reach detach");
      }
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
      // A seed may still be in the store, particularly an untrusted
      // generation. Only that exact reference can survive retirement.
      for (unsigned i = 0; i < s.n; ++i) {
        const auto it = e.products_.find({id(i), 1});
        const bool stored = it != e.products_.end();
        if (s.state[i] == Availability::Hit && !stored) path.evictable |= bit(i);
        const auto& h = handles[i];
        if (stored && (h.owner_before(it->second.product) || it->second.product.owner_before(h)))
          throw std::runtime_error("store replaced the observed generation");
        if (h.use_count() != (stored ? 1 : 0) || (stored && s.state[i] == Availability::Absent)) {
          if (s.state[i] == Availability::Claimed) path.claimedStillHeld |= bit(i);
          else path.retiredStillHeld |= bit(i);
        }
      }
      tail.reset();
    };
    e.doInstantiate(work, false);
    return path;
  }

  // What the loop's own resolver adds to an instance of a long list port (pld-graph list's graph): the whole
  // instantiation of one attempt, asked `times` over, of `n` makers all held in the store (`held`), or none held, each
  // kept in the frame since no other position wants it. Microseconds.
  static std::vector<double> listCost(unsigned n, bool held, unsigned times) {
    graph::test::World w;
    w.width = 1920, w.height = 1080;
    gpu::DeviceOptions device;
    device.reclaimThread = false;
    w.td = gpu::trace::TraceDevice::create(w.cls, gpu::trace::factsFor(w.cls), device);
    graph::test::register_list_kinds(w.r);
    EngineJob job;
    job.spec.id = 1;
    job.spec.window = 1;
    job.spec.streams = {{1, 0}};
    job.registry = w.snapshot();
    job.pipelines = w.pipelines();
    job.preset = std::make_shared<graph::ResolvedPreset>(w.preset());
    job.estimateNs = 1;
    auto desc = std::make_shared<Described>();
    desc->graph = std::make_shared<graph::Graph>(graph::test::built(graph::test::list_graph(*job.registry, n, 0)));
    auto p = graph::test::plan_of(*desc->graph, *job.preset, w.r);
    if (!p.plan) throw std::runtime_error(p.error);
    desc->canonical = std::make_shared<graph::Canonical>(std::move(p.canonical));
    desc->plan = p.plan;
    auto& dev = w.td->device();
    Engine::ProductProbe hooks;
    hooks.before = [](Key) {};
    unsigned asked = 0, read = 0;  // the first instantiation's answers; the timed ones after it are not counted
    hooks.after = [&](Key, std::uint64_t, const graph::Resolution& r, auto&&...) {
      ++asked, read += r.answer == graph::Answer::Read;
    };
    hooks.posted = [](const Event&) {};
    EngineOptions options;
    Engine e(dev, options, &hooks);
    e.seedJob(job, 0, desc);
    const auto layout = graph::stored_layout("t.layer.v1", job.preset->tuning("slot_bytes_limit").value_or(0));
    for (const auto& node : desc->graph->nodes()) {
      if (node.kind->id != "t.layer") continue;
      const Key key = e.keyOf(graph::product_key(node.hash, graph::Port::Main, job.preset->key, job.renderEpoch, layout));
      e.wants_.emplace(key, Engine::Where{1, 0, 0});
      if (!held) continue;
      auto& claim = e.core_.claims_[key];
      claim.gen = 1;
      claim.state = ClaimState::Trusted;
      gpu::ComponentDesc c;
      c.kind = gpu::SlotKind::Bytes;
      c.bytes = graph::test::kLayerBytes;
      e.products_[{key, 1}] = {dev.product(dev.derivedBudget(), {c}, "stored"), {1}, graph::test::kLayerBytes, 0};
    }
    std::vector<Effect> effects;
    Event event;
    event.kind = Event::Kind::AddJob;
    event.spec = job.spec;
    e.core_.step(event, effects);
    event = {};
    event.kind = Event::Kind::Described;
    event.job = 1;
    e.core_.step(event, effects);
    const auto it = std::ranges::find(effects, Effect::Kind::Instantiate, &Effect::kind);
    if (it == effects.end()) throw std::runtime_error("missing Instantiate");
    const Effect work = *it;
    std::vector<double> us;
    for (unsigned i = 0; i <= times; ++i) {
      const auto t0 = std::chrono::steady_clock::now();
      e.doInstantiate(work, false);
      const auto t1 = std::chrono::steady_clock::now();
      Event answer;
      if (!e.takePosted(answer) || answer.kind != Event::Kind::Instantiated) throw std::runtime_error("no answer");
      if (!answer.text.empty() || answer.answer != Answer::Granted) throw std::runtime_error("refused: " + answer.text);
      // A layer that is kept never reaches the store's ask.
      if (!i && (asked != (held ? n : 0) || read != asked)) throw std::runtime_error("not the answers this row is of");
      if (!i) hooks.after = [](auto&&...) {};
      if (i) us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    std::vector<Effect> tail;
    Event cancel;
    cancel.kind = Event::Kind::Cancel;
    cancel.job = 1;
    e.core_.step(cancel, tail);
    return us;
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

// By hand (no result to pass or fail): the row of the plan's planning cost that the frame loop adds to pld-graph list.
TEST(ProductWalk, DISABLED_ListCost) {
  for (bool held : {true, false})
    for (unsigned n : {14u, 50u, 100u, 300u}) {
      auto us = EngineTestPeer::listCost(n, held, 2000);
      std::ranges::sort(us);
      std::printf("the loop's instantiation, every layer %s | N = %u | %.2f (%.2f) us\n", held ? "read" : "kept", n,
                  us[us.size() / 2], us[us.size() * 9 / 10]);
    }
}

TEST(ProductWalk, DeviceCreation) {
  Plans plan;
  auto s = flat(2);
  s.refuse = 1;
  plan.plan(s);
  const auto got = EngineTestPeer::drive(plan, s, Mutation::None, true);
  EXPECT_EQ(compare(derive(s), got), "");
  EXPECT_EQ(got.result, Wait::Device);
  EngineTestPeer::deviceReplay(plan, s);
  for (bool thread : {false, true}) {
    // A device each: the late range's free of one replay must not call a ticket of the next.
    Plans resident(thread);
    resident.plan(s);
    EngineTestPeer::deviceReplay(resident, s, true);
    Plans strong(thread);
    strong.plan(s);
    EngineTestPeer::deviceReplay(strong, s, true, Mutation::StrongProductCallback);
  }
}

TEST(ProductWalk, Divergences) {
  Plans p;
  auto check = [&](Scenario s, Mutation m, const char* name, Delivery delivery = Delivery::Automatic) {
    p.plan(s);
    const auto expected = derive(s);
    const auto actual = EngineTestPeer::drive(p, s, Mutation::None, false, delivery);
    EXPECT_EQ(compare(expected, actual), "");
    const auto error = m == Mutation::None ? compare(derive(s, true), actual)
                                           : compare(expected, EngineTestPeer::drive(p, s, m, false, delivery));
    std::printf("[mutant] %s (%s) -> %s\n", m == Mutation::None ? "stop-at-refusal" : loop::name(m), name, error.c_str());
    EXPECT_TRUE(error.starts_with(name)) << error;
  };
  auto s = flat(3);
  s.refuse = 1;
  check(s, Mutation::AcquireAfterWait, "D1");
  check(s, Mutation::None, "order");
  check(s, Mutation::ProductDeviceAsRoot, "D2");
  s.takeoverParked = true;
  check(s, Mutation::KeepParkedProduct, "D3 parked request");
  s.takeoverParked = false;
  s.takeover = 3;
  check(s, Mutation::SupersededVerdict, "D3");
  s = flat(2);
  s.state[0] = Availability::Hit;
  s.refuse = 1;
  check(s, Mutation::HandlesAfterPost, "D4");

  s.state[0] = Availability::Absent;
  check(s, Mutation::HandlesAfterPost, "D4 retired");
  s.state[0] = Availability::Claimed;
  check(s, Mutation::HandlesAfterPost, "D4 claimed");
  s.takeoverParked = true;
  check(s, Mutation::SkipSupersededRoomCount, "D3 Room", Delivery::Room);
  check(s, Mutation::EraseBeforeDetach, "D3 Tick", Delivery::Tick);

  s = flat(3);
  s.state[0] = Availability::Claimed;
  s.refuse = 2;
  s.takeoverParked = true;
  check(s, Mutation::KeepSupersededReads, "D3 reads");
  check(s, Mutation::AbandonAdoptions, "D3 ownership");
  check(s, Mutation::KeepClaimWaiter, "D3 waiters");

  // Both roots share the leaf. The first is a hit so the leaf is
  // charged but pruned; the required pair alone fits exactly.
  s = flat(3);
  s.roots = bit(1) | bit(2);
  s.inputs[1] = s.inputs[2] = bit(0);
  s.state[0] = s.state[1] = Availability::Hit;
  s.limit = 512;
  check(s, Mutation::EqualProductFinal, "finality");
  check(s, Mutation::InflateProductHeld, "posted charge");

  s = flat(3);
  s.roots = bit(1) | bit(2);
  s.inputs[1] = bit(0);
  p.plan(s);
  const auto actual = EngineTestPeer::drive(p, s, Mutation::None);
  EXPECT_EQ(compare(derive(s), actual), "");
  const auto early = derive(s, false, true);
  const auto error = compare(derive(s), early);
  std::printf("[mutant] early-publisher-inputs -> %s\n", error.c_str());
  EXPECT_TRUE(error.starts_with("order")) << error;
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
      const auto actual = EngineTestPeer::drive(plan, s, Mutation::None);
      if (auto error = compare(expected, actual); !error.empty())
        throw std::runtime_error(error + " in case " + std::to_string(ordinal) +
                                 " takeover " + std::to_string(s.takeover));
      ++count;
      return expected;
    };
    ++base;
    const auto normal = check();
    if (normal.decision == Decision::Waiting && normal.result == Wait::Device) {
      s.takeoverParked = true;
      check();
      s.takeoverParked = false;
    }
    bool owns = false;
    for (unsigned i = 0; i < normal.asks.size(); ++i) {
      owns |= normal.asks[i].acquired;
      if (!owns) continue;
      s.takeover = i + 1;
      check();
    }
  };
  if (random) {
    // Guard against unsound size-class assumptions. Draw the
    // original per-key sizes independently; do not use representatives.
    std::printf("[product] seed 0x%x\n", seed);
    std::mt19937 rng(seed);
    for (auto s : shapes())
      for (unsigned j = 0; j < 416; ++j) {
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
