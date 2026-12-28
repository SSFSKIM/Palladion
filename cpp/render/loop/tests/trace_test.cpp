// The frame loop end to end on the trace device (C12 N4, the frame loop plan, M1's "The trace device"): the same core
// the model checks, driven by the engine's threads against the layer and N3's stand-in kinds, with the test playing the
// GPU. Forced schedules: shuffled completion, a forced retry, the two-holds control, a counted error at k, a timeout at
// k and every later timeout of k; and the sink's ring with each consumer (eager, withholding until drained, never).
// Each run asserts the committed positions are a prefix in order, the job's end, and the record's fields. These are the
// concurrency tests the thread-sanitize job runs (ci/jobs.d/n4-loop.toml).
#include <gtest/gtest.h>
#include <pthread.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <limits>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#if defined(__linux__)
#include <sched.h>
#endif

#include "capacities.h"
#include "frame_context.h"
#include "made_ranges.h"
#include "no_load_guard.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/pipelines_ahead.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/view3d/prepare.h"
#include "residents.h"
#include "support.h"

namespace palladion::render::loop {

// CPU time: this thread's, or another's by its clock.
std::uint64_t cpuNs(clockid_t clock) {
  timespec t{};
  clock_gettime(clock, &t);
  return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
}
std::uint64_t threadCpuNs() { return cpuNs(CLOCK_THREAD_CPUTIME_ID); }

// The engine's test seams: refusal evidence, ticket lifetimes and the gap after a commit check.
struct EngineTestPeer {
  static bool reclaimFreed(const gpu::Reclaimed& r) { return Engine::reclaimFreed(r); }
  static void slowThreads(Engine& e, std::chrono::microseconds post, std::chrono::microseconds letGo, std::chrono::microseconds room = {}) {
    e.slowThreads(post, letGo, room);
  }
  static void handoff(Engine& e, const gpu::RoomTicket& ticket) {
    e.registerPlacement({}, ticket);
    Event a;
    a.kind = Event::Kind::Recorded;
    a.refusal = Refusal::Bind;
    a.flag = true;
    e.post(a);
  }
  static void probe(Engine& e) {
    Effect x;
    x.kind = Effect::Kind::Reclaim;
    x.flag = true;
    e.execSched(x);
  }
  // The pool's tasks waiting for a thread: those that go first, and the rest.
  static std::pair<std::size_t, std::size_t> queued(Engine& e) {
    std::lock_guard l(e.pM_);
    return {e.pq_[0].size(), e.pq_[1].size()};
  }
  static std::size_t aheadQueued(Engine& e) {  // positions still to be laid out ahead
    std::lock_guard l(e.pM_);
    return e.ahead_.size();
  }
  static std::size_t overQueued(Engine& e) {  // what is over and waits for a thread to destroy it
    std::lock_guard l(e.pM_);
    std::size_t n = 0;
    for (const Engine::Over& o : e.over_) n += o.size();
    return n;
  }
  // Something that is over, whose destruction runs `first` and then lets go of every product in the store; `taken`: they
  // have left the store for it. `here`: this thread destroys it, not the pool.
  static void queueOver(Engine& e, std::function<void()> first, bool taken = false, bool here = false) {
    Engine::Over o;
    {
      std::lock_guard cl(e.coreM_);
      std::lock_guard l(e.eM_);
      std::vector<std::shared_ptr<gpu::Product>> store;
      for (const auto& [which, p] : e.products_) {
        store.push_back(p.product);
        if (taken) e.core_.evictProduct(which.first, which.second);
      }
      // One entry holds them all: the order in which a vector destroys its elements is the library's.
      o.products.emplace_back(static_cast<gpu::Product*>(nullptr),
                              [first = std::move(first), store = std::move(store)](gpu::Product*) mutable {
                                first();
                                store.clear();
                              });
      if (taken) e.products_.clear();
      e.dropping_ += o.size();
      std::lock_guard pl(e.pM_);
      if (!here) e.over_.push_back(std::exchange(o, {}));
    }
    e.pCv_.notify_one();
    if (here) e.destroy(std::move(o));
  }
  static void evict(Engine& e) { e.evictProducts(); }
  /// The stored products of chains that are for later (graph::Form::for_later) and wanted by a described position: how many of its chain
  /// were made before each, and whether somebody holds it.
  static std::map<std::uint32_t, bool> chained(Engine& e) {
    std::lock_guard l(e.eM_);
    std::map<std::uint32_t, bool> out;
    for (const auto& [which, p] : e.products_)
      if (const auto w = e.wants_.find(which.first); w != e.wants_.end() && w->second.chain) out[w->second.before] = p.product.use_count() != 1;
    return out;
  }
  static std::shared_ptr<gpu::ResidentRange> resident(Engine& e, const ResidentSet& set, std::uint32_t place) {
    return e.residents_->range(set, place);
  }
  static Residents::Counts storeCounts(Engine& e) { return e.residents_->counts(); }
  static std::uint64_t schedulerCpuNs(Engine& e) {  // 0 where the platform has no clock for another thread's time
#ifdef __linux__
    clockid_t clock;
    if (pthread_getcpuclockid(e.scheduler_.native_handle(), &clock) == 0) return cpuNs(clock);
#endif
    (void)e;
    return 0;
  }
  static std::uint64_t productTicketsOutstanding(const Engine& e) { return e.productTicketsOutstanding(); }
  static std::map<FrameId, std::shared_ptr<gpu::Frame>> frames(const Engine& e) {
    std::lock_guard l(e.eM_);
    return e.frames_;
  }
  // What the core judged each frame's admission by before it was asked: its first unit's UnitSpec::bytes.
  static std::map<FrameId, std::uint64_t> askedBytes(const Core& c) {
    std::map<FrameId, std::uint64_t> out;
    for (const auto& [id, a] : c.attempts_)
      for (const auto& round : a.rounds)
        for (const auto& u : round.units)
          if (u.frame && u.spec.continues < 0) out[u.frame] = u.spec.bytes;
    return out;
  }
  static void onCommitChecked(Engine& e, std::function<void(std::uint32_t, AttemptId, CommitResult)> f) {
    e.onCommitChecked_ = std::move(f);
  }
  static void learn(Engine& e, std::string_view sizedAs, JobId job, const graph::CapacityId& id, std::uint64_t demand) {
    e.capacities_->learn(sizedAs, job, id, demand);
  }
  // An engine without threads, its events, effects and tasks taken one at a time in a fixed order.
  struct Sync {
    Engine::ProductProbe probe{[](Key) {}, [](auto&&...) {}, [](const Event&) {}, {}};
    std::unique_ptr<Engine> engine;
    std::deque<Effect> pool, stream;
    std::function<void(const Event&)> stepped;  // after each step of the core
    // What the scheduler thread does, by its parts: this thread's CPU time, and of the core's past the entries its
    // reclaim walked, claims and streams.
    struct Cost {
      std::uint64_t stepNs = 0, reclaimNs = 0, admitNs = 0, otherNs = 0, events = 0, reclaimClaims = 0, reclaimStreams = 0;
    };
    Cost* cost = nullptr;
    std::uint32_t reclaimEvery = 1, steps = 0;  // steps
    Sync(gpu::Device& dev, EngineOptions o) : engine(new Engine(dev, std::move(o), &probe)) {}
    const Core& core() const { return engine->core_; }
    void learn(const graph::CapacityId& id, std::uint64_t demand) { EngineTestPeer::learn(*engine, "", 1, id, demand); }
    void reclaim() { engine->reclaim(); }
    void beforeProduct(std::function<void()> f) { probe.before = [f = std::move(f)](Key) { f(); }; }
    void run(const Effect& x) {
      if (x.lane == Lane::Stream) engine->execStream(*engine->streams_.at(x.stream), x);
      else engine->execPool(x);
    }
    // next(), or what comes from outside it: a completion, or an event the device's own reclaim thread posts at any moment.
    // False after ten seconds with neither.
    bool go(gpu::trace::TraceDevice& td) {
      for (int i = 0; i < 10'000; ++i) {
        if (next() || td.complete()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      return false;
    }
    // One event or, when there is none, one task: false when neither is left, so only the GPU can go on.
    bool next() {
      Event ev;
      if (engine->takePosted(ev)) {
        std::uint64_t at = cost ? threadCpuNs() : 0;
        const auto spent = [&](std::uint64_t Cost::*part) {
          if (!cost) return;
          const std::uint64_t now = threadCpuNs();
          cost->*part += now - std::exchange(at, now);
        };
        engine->readCharge(ev);
        engine->learnTiming(ev);
        spent(&Cost::otherNs);
        std::vector<Effect> out;
        engine->core_.step(ev, out);
        spent(&Cost::stepNs);
        if (stepped) stepped(ev);
        for (Effect& x : out)
          if (x.lane == Lane::Scheduler) {
            engine->execSched(x);
            spent(x.kind == Effect::Kind::Admit ? &Cost::admitNs : &Cost::otherNs);
          } else {
            (x.lane == Lane::Pool ? pool : stream).push_back(std::move(x));
          }
        const Visits before = cost ? engine->core_.visits() : Visits{};
        spent(&Cost::otherNs);
        if (++steps % reclaimEvery == 0) engine->reclaim();
        spent(&Cost::reclaimNs);
        if (cost) {
          const Visits now = engine->core_.visits();
          ++cost->events;
          cost->reclaimClaims += now.claims - before.claims;
          cost->reclaimStreams += now.streams - before.streams;
        }
        return true;
      }
      std::deque<Effect>& q = stream.empty() ? pool : stream;
      if (q.empty()) return false;
      const Effect x = std::move(q.front());
      q.pop_front();
      run(x);
      return true;
    }
  };
};
namespace {

using namespace std::chrono_literals;
using graph::test::World;

// Treating permission, pressure, a parked free or a speculative rollback as progress can prevent the pool
// fallback forever. A step can also finish an older free without starting a new one.
TEST(TraceLoop, ReclaimCountsOnlyCompletedReturns) {
  gpu::Reclaimed r;
  r.allowed = true;
  EXPECT_FALSE(EngineTestPeer::reclaimFreed(r));
  r.pressure = true;
  r.deferredBytes[0] = 64;
  EXPECT_FALSE(EngineTestPeer::reclaimFreed(r));
  r.pressure = false;
  r.deferredBytes[0] = 0;
  r.speculativeBytes = 64;
  r.frameChunks = 1;
  EXPECT_FALSE(EngineTestPeer::reclaimFreed(r));
  r.retiredBytes = 32;
  EXPECT_TRUE(EngineTestPeer::reclaimFreed(r));
}

TEST(TraceLoopDeathTest, ReclaimRefusedIsASchedulerDefect) {
  EXPECT_DEATH_IF_SUPPORTED(EngineTestPeer::reclaimFreed(gpu::Reclaimed{}), "reclaim");
}

constexpr JobId kJob = 1;

// ---- The sink -------------------------------------------------------------------------------------------------------

enum class Consumer { Eager, Withhold, Never };

class TestSink final : public Sink {
 public:
  TestSink(std::uint32_t ring, Consumer c) : ring_(ring), consumer_(c) {}
  std::uint32_t ring() const override { return ring_; }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }  // the ring's surfaces are tokens
  void onRelease(std::function<void(std::uint32_t)> wake) override {
    std::lock_guard l(m_);
    wake_ = std::move(wake);
  }
  void commit(const Output& o) override {
    std::function<void(const Output&)> during;
    {
      std::lock_guard l(m_);
      during = during_;
    }
    if (during) during(o);  // the commit's I/O (a test may hold it)
    std::function<void(std::uint32_t)> wake;
    {
      std::lock_guard l(m_);
      for (std::uint32_t k = 0; k < o.count; ++k) {
        committed_.push_back(o.position + k);
        keys_.push_back(o.frameKey);
      }
      if (o.surface >= 0) {
        if (consumer_ == Consumer::Eager) wake = wake_;
        else held_.push_back(std::uint32_t(o.surface));
      }
    }
    if (wake) wake(std::uint32_t(o.surface));  // released at once, proved by the consumer
  }
  bool drain() override {
    std::vector<std::uint32_t> held;
    std::function<void(std::uint32_t)> wake;
    {
      std::lock_guard l(m_);
      ++drains_;
      if (consumer_ == Consumer::Never) return false;
      held.swap(held_);
      wake = wake_;
    }
    for (std::uint32_t i : held) wake(i);
    return !held.empty();
  }
  std::uint32_t finish() override {
    std::lock_guard l(m_);
    finished_ = true;
    return std::uint32_t(committed_.size());
  }
  void during(std::function<void(const Output&)> f) {
    std::lock_guard l(m_);
    during_ = std::move(f);
  }
  std::vector<std::uint32_t> committed() const {
    std::lock_guard l(m_);
    return committed_;
  }
  std::vector<std::uint64_t> keys() const {
    std::lock_guard l(m_);
    return keys_;
  }
  bool finished() const {
    std::lock_guard l(m_);
    return finished_;
  }
  std::uint32_t drains() const {
    std::lock_guard l(m_);
    return drains_;
  }

 private:
  mutable std::mutex m_;
  std::uint32_t ring_;
  Consumer consumer_;
  std::function<void(std::uint32_t)> wake_;
  std::function<void(const Output&)> during_;
  std::vector<std::uint32_t> committed_, held_;
  std::vector<std::uint64_t> keys_;
  std::uint32_t drains_ = 0;
  bool finished_ = false;
};

// ---- The positions ------------------------------------------------------------------------------------------------

// Every position is today's 3D frame at one step (N3's stand-ins: the view, the overlay, the composite, the encode
// root), so every position reads one product key: the first attempt to resolve it publishes it, the rest read it.
class TodaySource final : public JobSource {
 public:
  TodaySource(std::shared_ptr<const graph::Graph> g, std::shared_ptr<const graph::Canonical> c,
         std::shared_ptr<const graph::Plan> p, std::shared_ptr<const ResidentSet> residents = {})
      : g_(std::move(g)), c_(std::move(c)), p_(std::move(p)), residents_(std::move(residents)) {}
  std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
    auto d = std::make_shared<Described>();
    d->contexts = {test::frame_context(pos)};
    d->graph = g_;
    d->canonical = c_;
    d->plan = p_;
    d->frameKey = 1000 + pos;
    d->residents = residents_;  // what every position reads (nothing by default)
    return d;
  }

 private:
  std::shared_ptr<const graph::Graph> g_;
  std::shared_ptr<const graph::Canonical> c_;
  std::shared_ptr<const graph::Plan> p_;
  std::shared_ptr<const ResidentSet> residents_;
};

// ---- The GPU, played by the test ----------------------------------------------------------------------------------

struct Decision {
  bool fail = false;   // the device's verdict: failed, counted against this submission
  bool raise = false;  // a validation message on no recording thread: counted against every outstanding submission
  std::string what;
  bool overflow = false;  // its judged readbacks report a pool that overflowed
  std::uint32_t scale = 1;  // an overflow's words scaled by this (a later retry that needs more again)
  // Or what its pools were found to use, and what they held: a clean frame says what it needed, too.
  std::uint32_t used = 0, held = 0;
};

class Gpu {
 public:
  explicit Gpu(gpu::trace::TraceDevice& td, std::uint32_t jitterUs = 0, std::uint32_t seed = 1)
      : td_(td), jitter_(jitterUs), rng_(seed) {}
  ~Gpu() { stop(); }
  std::function<Decision(const std::vector<SubmittedSegment>&)> decide;
  void submitted(gpu::Serial s, const std::vector<SubmittedSegment>& segs) {
    std::lock_guard l(m_);
    subs_[s] = segs;
  }
  void start() {
    th_ = std::thread([this] { run(); });
  }
  void stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
  }

 private:
  void run() {
    while (!stop_) {
      const std::vector<gpu::Serial> p = td_.pending();
      if (p.empty()) {
        std::this_thread::sleep_for(20us);
        continue;
      }
      std::vector<SubmittedSegment> segs;
      bool known = false;
      {
        std::lock_guard l(m_);
        auto it = subs_.find(p.front());
        known = it != subs_.end();
        if (known) segs = it->second;  // none: a flush of copies alone
      }
      if (!known) {  // made, and its maker has not yet said what it carries
        std::this_thread::sleep_for(10us);
        continue;
      }
      // What the GPU would have written: every judged readback zeroed (no overflow), unless the schedule says so.
      const Decision d = decide && !segs.empty() ? decide(segs) : Decision{};
      for (const SubmittedSegment& s : segs)
        for (std::uint32_t slot : s.readbacks) {
          std::span<std::byte> b = td_.bytes(*s.recording, slot);
          std::memset(b.data(), 0, b.size());
          if (d.overflow && b.size() >= sizeof(gpu::BumpCounterWords)) {
            const gpu::BumpCounterWords w{1024 * d.scale, 256, 64 * d.scale, 0};  // used past its capacity, more refused
            std::memcpy(b.data(), &w, sizeof w);
          } else if (d.used && b.size() >= sizeof(gpu::BumpCounterWords)) {
            const gpu::BumpCounterWords w{d.used, d.held, 0, 0};
            std::memcpy(b.data(), &w, sizeof w);
          }
        }
      if (d.raise) td_.raise(d.what);
      td_.complete(p.front(), d.fail, d.what);
      if (jitter_) std::this_thread::sleep_for(std::chrono::microseconds(rng_() % jitter_));
    }
  }
  gpu::trace::TraceDevice& td_;
  std::uint32_t jitter_;
  std::mt19937 rng_;
  std::mutex m_;
  std::map<gpu::Serial, std::vector<SubmittedSegment>> subs_;
  std::atomic<bool> stop_{false};
  std::thread th_;
};

bool carries(const std::vector<SubmittedSegment>& segs, std::uint32_t pos) {
  for (const SubmittedSegment& s : segs)
    if (s.pos == pos) return true;
  return false;
}

// ---- The rig --------------------------------------------------------------------------------------------------------

struct Rig {
  World w;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Graph> g;
  std::shared_ptr<const graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::unique_ptr<Gpu> gpu;
  std::shared_ptr<TestSink> sink;
  std::unique_ptr<Engine> engine;
  std::shared_ptr<JobSource> source;  // the positions' source (today's frame when unset)

  // `derived`: the device's derived budget (0: the default); `graph`: the positions' graph (today's 3D frame at one
  // step when unset).
  // `device`: the device's options (its budgets and reclaim thread) when they are not the default.
  // `exec`: how the stand-in kinds are registered (a test wraps their calls).
  explicit Rig(std::uint32_t jitterUs = 0, std::uint64_t shuffle = 0, std::uint32_t threads = 3, std::uint64_t derived = 0,
               std::function<graph::BuildResult(const graph::RegistrySnapshot&)> build = {}, bool transferQueue = false,
               std::optional<gpu::DeviceOptions> device = {}, const graph::test::ExecOptions& exec = {},
               std::uint64_t maxAllocation = 0)
      : w(true, gpu::DeviceClass::VulkanCore, exec) {
    if (derived || transferQueue || device) {
      gpu::DeviceOptions o = device.value_or(gpu::DeviceOptions{});
      o.budgets.derived = derived ? derived : o.budgets.derived;
      o.transferQueue = transferQueue || o.transferQueue;
      gpu::DeviceFacts f = gpu::trace::factsFor(w.cls);
      f.transferQueue = transferQueue;
      if (maxAllocation) f.limits.maxSlotBytes = maxAllocation;
      w.td = gpu::trace::TraceDevice::create(w.cls, f, o);  // before anything is made on the default one
    }
    preset = std::make_shared<const graph::ResolvedPreset>(w.preset());
    g = std::make_shared<const graph::Graph>(graph::test::built(
        build ? build(*w.snapshot()) : graph::test::today_3d(*w.snapshot(), 1, false, false)));
    graph::test::Planned p = graph::test::plan_of(*g, *preset, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    canonical = std::make_shared<const graph::Canonical>(std::move(p.canonical));
    plan = p.plan;
    gpu = std::make_unique<Gpu>(*w.td, jitterUs, 7);
    EngineOptions o;
    o.publishAll = true;
    o.poolThreads = threads;
    o.shuffleSeed = shuffle;
    o.onSubmitted = [this](gpu::Serial s, const std::vector<SubmittedSegment>& segs) { gpu->submitted(s, segs); };
    engine = std::make_unique<Engine>(w.td->device(), std::move(o));
  }
  // The engine made again with options tuned by `f` (before any job is added). Like the constructor's, it publishes every
  // product unless `f` says otherwise: most tests here are about units that make and read one another's products, which a
  // master's frame of its own has none of.
  void reopen(const std::function<void(EngineOptions&)>& f) {
    engine.reset();
    EngineOptions o;
    o.publishAll = true;
    o.poolThreads = 4;
    o.onSubmitted = [this](gpu::Serial s, const std::vector<SubmittedSegment>& segs) { gpu->submitted(s, segs); };
    f(o);
    engine = std::make_unique<Engine>(w.td->device(), std::move(o));
  }
  ~Rig() {
    // Every job over and every submission delivered before the engine goes, then the device.
    if (engine) engine->settle(10s);
    gpu->stop();
    w.td->completeAll();
    engine.reset();
  }
  // The sink is made and configured (`configure`) before the job is added and the GPU starts.
  void start(std::uint32_t positions, std::uint32_t window, std::uint32_t ring = 0, Consumer c = Consumer::Eager,
             const std::function<void(TestSink&)>& configure = {}, bool open = false) {
    sink = std::make_shared<TestSink>(ring, c);
    if (configure) configure(*sink);
    gpu->start();
    engine->add(job(kJob, Class::Master, StreamSpec{positions, ring, open}, window, sink));
  }
  EngineJob job(JobId id, Class cls, StreamSpec stream, std::uint32_t window, std::shared_ptr<Sink> to) {
    EngineJob j;
    j.spec.id = id;
    j.spec.cls = cls;
    j.spec.window = window;
    j.spec.streams.push_back(stream);
    j.source = source ? source : std::make_shared<TodaySource>(g, canonical, plan);
    j.registry = w.snapshot();
    j.preset = preset;
    j.pipelines = w.pipelines();
    j.sinks.push_back(std::move(to));
    return j;
  }
  Failure end() {
    EXPECT_TRUE(engine->wait(kJob, 30s)) << "the job did not end within its bound";
    const Failure f = engine->failure(kJob);
    engine->read([&](const Core& c) {
      if (f == Failure::None) return;
      std::set<std::string> reasons;  // a failed run says why each stage it refused was refused, once each
      for (const auto& [k, pr] : c.positionRecords())
        for (const StageNote& n : pr.stages)
          if (!n.done && !n.reason.empty()) reasons.insert(n.reason.substr(0, 300));
      for (const std::string& why : reasons) std::printf("[trace] refused: %s\n", why.c_str());
    });
    return f;
  }
  std::string failureText() { return engine->failureText(kJob); }
};

// The engine's set of contents a test makes up.
std::shared_ptr<const ResidentSet> residents(Rig& r, const std::vector<Made>& of,
                                             std::shared_ptr<const ResidentLoader> loader = nullptr) {
  return r.engine->residents()->request(madeRequest(of, std::move(loader)));
}

// The committed positions are a prefix of the stream, in order; and the record of each says so with two timestamps
// kept apart (the GPU queue's completion of its last submission, its sink's completion), a source, and an attempt.
void checkCommitted(Rig& r, std::uint32_t expected) {
  const std::vector<std::uint32_t> got = r.sink->committed();
  ASSERT_EQ(got.size(), expected);
  for (std::uint32_t i = 0; i < got.size(); ++i) EXPECT_EQ(got[i], i) << "committed out of order";
  r.engine->read([&](const Core& c) {
    EXPECT_EQ(c.committed(kJob, 0), expected);
    for (std::uint32_t p = 0; p < expected; ++p) {
      auto it = c.positionRecords().find(Core::positionKey(kJob, 0, p));
      ASSERT_NE(it, c.positionRecords().end()) << "position " << p;
      const PositionRecord& pr = it->second;
      EXPECT_EQ(pr.source, Source::Produced);
      EXPECT_EQ(pr.end, End::Delivered) << "position " << p;
      EXPECT_NE(pr.by, 0u);
      EXPECT_GT(pr.gpuDoneNs, 0u) << "position " << p;
      EXPECT_GT(pr.commitNs, 0u);
      EXPECT_GE(pr.sinkDoneNs, pr.commitNs);
      EXPECT_LE(pr.gpuDoneNs, pr.commitNs);
      ASSERT_TRUE(c.attemptRecords().count(pr.by));
      const AttemptRecord& ar = c.attemptRecords().at(pr.by);
      EXPECT_EQ(ar.pos, p);
      EXPECT_EQ(ar.job, kJob);
      EXPECT_EQ(ar.cause, Cause::None);
    }
    for (std::uint32_t p = expected; p < 64; ++p) {
      auto it = c.positionRecords().find(Core::positionKey(kJob, 0, p));
      if (it != c.positionRecords().end()) EXPECT_TRUE(it->second.end == End::None || it->second.end == End::Abandoned);
    }
  });
  EXPECT_TRUE(r.sink->finished());
}

// One line per run: what the schedule made happen (the report's evidence that each schedule was reached).
void summary(Rig& r, const char* name) {
  r.engine->read([&](const Core& c) {
    const Core::Counters& k = counters(c);
    std::uint32_t most = 0;
    for (const ReaderCount& rc : c.readers()) most = std::max(most, rc.consumers);
    std::printf("[trace] %-34s attempts %llu retries %llu cold %llu commits %llu drains %llu failClosed %llu "
                "takeovers %llu readers/gen %u errors %llu attributed %llu events %llu submitted %zu end %s\n",
                name, (unsigned long long)k.attempts, (unsigned long long)k.retries, (unsigned long long)k.cold,
                (unsigned long long)k.commits, (unsigned long long)k.drains, (unsigned long long)k.failClosedStops,
                (unsigned long long)k.takeovers, most, (unsigned long long)r.w.td->device().errorCount(),
                (unsigned long long)c.attributed(), (unsigned long long)c.processed(), r.w.td->submitted().size(),
                loop::name(c.failure(kJob)));
    std::map<std::string, std::uint32_t> causes;
    for (const auto& [id, ar] : c.attemptRecords()) ++causes[std::string(loop::name(ar.cause)) + (ar.cold ? "/cold" : "")];
    std::set<std::string> reasons;  // why a stage was skipped or refused, once each
    for (const auto& [k2, pr] : c.positionRecords())
      for (const StageNote& n : pr.stages)
        if (!n.done && !n.reason.empty()) reasons.insert(n.reason.substr(0, 240));
    for (const std::string& why : reasons) std::printf("[trace] %-34s refused: %s\n", name, why.c_str());
    std::printf("[trace] %-34s causes:", name);
    for (const auto& [k2, n] : causes) std::printf(" %s=%u", k2.c_str(), n);
    std::printf("\n");
  });
}


// Once settled, the engine holds nothing for gone attempts, committed positions or passed generations.
void checkLetGo(Rig& r) {
  ASSERT_TRUE(r.engine->settle(10s));
  const Engine::Holding h = r.engine->holding();
  EXPECT_EQ(h.attempts, 0u);
  EXPECT_EQ(h.frames, 0u);
  EXPECT_EQ(h.described, 0u);
  std::size_t live = 0;  // the store's current generations: one per key whose claim neither failed nor was abandoned
  r.engine->read([&](const Core& c) {
    for (const auto& [k, cl] : c.claims()) live += cl.state != ClaimState::Failed && cl.state != ClaimState::Abandoned;
  });
  EXPECT_GE(live, 1u);
  EXPECT_LE(h.products, live);
}

// ---- The schedules ------------------------------------------------------------------------------------------------

TEST(TraceLoop, ShuffledCompletion) {
  const char* const kName = "ShuffledCompletion";
  Rig r(/*jitterUs=*/300, /*shuffle=*/11, /*threads=*/4);
  r.start(8, 3);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  checkCommitted(r, 8);
  checkLetGo(r);
  // One product generation, read across instances: the store counts its distinct consumers, not a list's arity.
  std::uint32_t most = 0;
  r.engine->read([&](const Core& c) {
    for (const ReaderCount& rc : c.readers()) most = std::max(most, rc.consumers);
  });
  EXPECT_GE(most, 2u);
}

TEST(TraceLoop, ForcedRetry) {
  const char* const kName = "ForcedRetry";
  Rig r;
  std::atomic<bool> forced{false};
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    for (const SubmittedSegment& s : segs)
      if (s.producer && !s.readbacks.empty() && !forced.exchange(true)) d.overflow = true;
    return d;
  };
  r.start(4, 2);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  EXPECT_TRUE(forced.load());
  checkCommitted(r, 4);
  checkLetGo(r);
  r.engine->read([&](const Core& c) {
    EXPECT_EQ(counters(c).retries, 1u);
    EXPECT_EQ(counters(c).cold, 0u);  // the retry's own frame is the one delivered
  });
}

// The two-holds control: position 0's commit I/O is held while position 1 completes and holds its own output; position
// 1 waits behind it on the stream and commits after it, in order.
TEST(TraceLoop, TwoHoldsControl) {
  const char* const kName = "TwoHoldsControl";
  // The barrier is shared with the sink's callback, so it outlives the stream thread on every exit; the opener below
  // (declared after the rig, so destroyed before it) opens it on every exit, an early failure's included.
  struct Barrier {
    std::mutex m;
    std::condition_variable cv;
    bool inside = false, open = false;
    void release() {
      {
        std::lock_guard l(m);
        open = true;
      }
      cv.notify_all();
    }
  };
  auto b = std::make_shared<Barrier>();
  Rig r;
  struct Opener {
    std::shared_ptr<Barrier> b;
    ~Opener() { b->release(); }
  } opener{b};
  std::vector<std::uint32_t> seenDuring;
  r.start(4, 3, 0, Consumer::Eager, [b](TestSink& sink) {
    sink.during([b](const Output& o) {
      if (o.position != 0) return;
      std::unique_lock l(b->m);
      b->inside = true;
      b->cv.notify_all();
      b->cv.wait_for(l, 10s, [&] { return b->open; });
    });
  });
  {
    std::unique_lock l(b->m);
    ASSERT_TRUE(b->cv.wait_for(l, 20s, [&] { return b->inside; })) << "position 0 never reached its commit";
  }
  // While position 0's I/O is held: position 1 completes and holds its output (eligible, or its commit queued).
  bool twoHolds = false;
  for (int i = 0; i < 2000 && !twoHolds; ++i) {
    r.engine->read([&](const Core& c) {
      const AttemptId a1 = c.current(kJob, 0, 1);
      const Phase ph = a1 ? c.phase(a1) : Phase::Gone;
      auto p0 = c.positionRecords().find(Core::positionKey(kJob, 0, 0));
      twoHolds = (ph == Phase::Eligible || ph == Phase::Committing) && p0 != c.positionRecords().end() &&
                 p0->second.end == End::Committed;
    });
    if (!twoHolds) std::this_thread::sleep_for(5ms);
  }
  seenDuring = r.sink->committed();
  b->release();
  EXPECT_TRUE(twoHolds) << "position 1 never held its output while position 0's commit was in its I/O";
  EXPECT_TRUE(seenDuring.empty()) << "a position reached the sink while position 0's I/O was held";
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  checkCommitted(r, 4);
}

// A counted error at position k (a validation message while k's submission is outstanding): the job stops by the
// incident; nothing at or after k is committed.
TEST(TraceLoop, CountedErrorAtK) {
  const char* const kName = "CountedErrorAtK";
  Rig r;
  constexpr std::uint32_t k = 2;
  std::atomic<bool> raised{false};
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    if (carries(segs, k) && !raised.exchange(true)) {
      d.raise = true;
      d.what = "a validation message (the test's)";
    }
    return d;
  };
  r.start(6, 2);
  EXPECT_EQ(r.end(), Failure::Incident);
  summary(r, kName);
  EXPECT_TRUE(raised.load());
  const std::uint32_t n = std::uint32_t(r.sink->committed().size());
  EXPECT_LE(n, k);
  checkCommitted(r, n);
  checkLetGo(r);
  r.engine->read([&](const Core& c) { EXPECT_EQ(c.attributed(), r.w.td->device().errorCount()); });
}

// A timeout at k (a device verdict on k's submission): interim, every counted error is terminal (S8's retriable timeout
// waits for N2's incident record), so the job fails at the first, k is never produced again, and nothing at or after k
// is committed. Every later submission of k would time out too: none is made.
TEST(TraceLoop, TimeoutAtKAndAgain) {
  const char* const kName = "TimeoutAtKAndAgain";
  Rig r;
  constexpr std::uint32_t k = 1;
  std::atomic<std::uint32_t> timeouts{0};
  std::atomic<AttemptId> timedOut{0};  // the first attempt of k whose submission timed out
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    for (const SubmittedSegment& s : segs)
      if (s.pos == k) {
        d.fail = true;
        d.what = "the command queue timed out (the test's)";
        AttemptId none = 0;
        timedOut.compare_exchange_strong(none, s.att);
      }
    if (d.fail) ++timeouts;
    return d;
  };
  r.start(5, 2);
  EXPECT_EQ(r.end(), Failure::Incident) << r.failureText();
  summary(r, kName);
  EXPECT_GE(timeouts.load(), 1u);
  const std::uint32_t n = std::uint32_t(r.sink->committed().size());
  EXPECT_LE(n, k);
  checkCommitted(r, n);
  // Interim: a timeout is terminal, never retried: no attempt of k starts after the one that timed out.
  r.engine->read([&](const Core& c) {
    EXPECT_EQ(counters(c).retries, 0u);
    for (const auto& [id, ar] : c.attemptRecords())
      if (ar.job == kJob && ar.pos == k) EXPECT_LE(id, timedOut.load()) << "position " << k << " was produced again";
  });
}

// A stop that lands while a commit is in flight: position 0's check passes and its answer is held while position 1,
// described only once that check has run, times out and stops the job. The hold is between the check and the answer,
// not on the sink's I/O as TwoHoldsControl holds it: doCommit posts the Done answer before the sink's I/O runs, so a
// held I/O finds position 0 already committed in the core. The core takes the stop before the answer. The commit
// cannot be recalled, so the stop leaves its attempt alone: position 0 is delivered by an attempt with no cause, and the
// job ends by the incident.
TEST(TraceLoop, TimeoutWhileCommitInFlight) {
  const char* const kName = "TimeoutWhileCommitInFlight";
  constexpr std::uint32_t k = 1;
  // Shared with the hook (which outlives the test's frame on a failure's exit); opened on every exit.
  struct Hold {
    std::mutex m;
    std::condition_variable cv;
    bool checked = false, open = false;
    void release() {
      {
        std::lock_guard l(m);
        open = true;
      }
      cv.notify_all();
    }
  };
  auto h = std::make_shared<Hold>();
  std::atomic<bool> stopSeen{false}, held{false}, ranOut{false};  // before the rig: its threads use them until it goes
  Rig r;
  struct Opener {
    std::shared_ptr<Hold> h;
    ~Opener() { h->release(); }
  } opener{h};
  // Set before the job is added (no commit runs before it).
  EngineTestPeer::onCommitChecked(*r.engine, [&r, h, &stopSeen, &held](std::uint32_t pos, AttemptId, CommitResult res) {
    if (pos != 0 || res != CommitResult::Done || held.exchange(true)) return;
    {
      std::lock_guard l(h->m);
      h->checked = true;
    }
    h->cv.notify_all();
    // The answer waits until the core has taken position k's timeout and stopped the job.
    for (int i = 0; i < 4000 && !stopSeen; ++i) {
      r.engine->read([&](const Core& c) { stopSeen = c.failure(kJob) != Failure::None; });
      if (!stopSeen) std::this_thread::sleep_for(5ms);
    }
  });
  // Position k's work ends only once position 0's check has run.
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    if (carries(segs, k)) {
      std::unique_lock l(h->m);
      if (!h->cv.wait_for(l, 20s, [&] { return h->checked || h->open; })) ranOut = true;
      d.fail = true;
      d.what = "the command queue timed out (the test's)";
    }
    return d;
  };
  r.start(3, 2);
  EXPECT_EQ(r.end(), Failure::Incident) << r.failureText();
  summary(r, kName);
  EXPECT_FALSE(ranOut.load());
  EXPECT_TRUE(held.load()) << "position 0's check never passed";
  EXPECT_TRUE(stopSeen.load()) << "the core never stopped the job while position 0's answer was held";
  checkCommitted(r, 1);  // position 0 delivered, by an attempt with no cause
  r.engine->read([&](const Core& c) {
    auto it = c.positionRecords().find(Core::positionKey(kJob, 0, k));
    ASSERT_NE(it, c.positionRecords().end());
    EXPECT_EQ(it->second.end, End::Abandoned) << "position " << k;
  });
}

// The sink's ring (S7's sinks): a consumer that releases at once, one that releases only when drained, and one that
// never releases (the stream fails by name).
TEST(TraceLoop, RingEagerConsumer) {
  const char* const kName = "RingEagerConsumer";
  Rig r;
  r.start(5, 2, /*ring=*/2, Consumer::Eager);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  checkCommitted(r, 5);
  EXPECT_EQ(r.sink->drains(), 0u);
}

TEST(TraceLoop, RingWithholdingConsumerIsDrained) {
  const char* const kName = "RingWithholdingConsumerIsDrained";
  Rig r;
  r.start(5, 2, /*ring=*/2, Consumer::Withhold);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  checkCommitted(r, 5);
  EXPECT_GE(r.sink->drains(), 1u);
}

TEST(TraceLoop, RingConsumerThatNeverReleases) {
  const char* const kName = "RingConsumerThatNeverReleases";
  Rig r;
  r.start(5, 2, /*ring=*/2, Consumer::Never);
  EXPECT_EQ(r.end(), Failure::DrainFailed) << r.failureText();
  summary(r, kName);
  const std::uint32_t n = std::uint32_t(r.sink->committed().size());
  EXPECT_LE(n, 2u);
  checkCommitted(r, n);
}

}  // namespace
}  // namespace palladion::render::loop

namespace palladion::render::loop {
namespace {

// A plan with nodes of other frames whose data the description doesn't bring is refused by name (S11): rendered with this
// frame's data under a neighbour's key it would be wrong.
TEST(TraceLoop, OffsetPlanRefusedByName) {
  Rig r(0, 0, 3, 0, [](const graph::RegistrySnapshot& s) {
    return graph::test::today_3d_window(s, 1, 2, 1, graph::SceneFrames{0, 10});
  });
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("frame offset"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.sink->committed().empty());
}

// A product the derived budget can never hold is never bound: the instantiation fails by its name (the layer's size
// Never, on the first creation already).
TEST(TraceLoop, RefusedProductFailsByName) {
  Rig r(0, 0, 3, /*derived=*/256);
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("refused"), std::string::npos) << r.failureText();
  EXPECT_FALSE(r.engine->faulted(kJob));  // what the job asked for ended it
  EXPECT_TRUE(r.sink->committed().empty());
}

// The position that ended a job is told apart from those beside it, in an engine that had other jobs before; a job that
// ended well has none.
TEST(TraceLoop, AFailedJobNamesItsPosition) {
  struct Refusing final : JobSource {
    explicit Refusing(std::shared_ptr<JobSource> s) : inner(std::move(s)) {}
    std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) override {
      auto d = inner->describe(stream, pos);
      if (pos != 3) return d;
      auto no = std::make_shared<Described>(*d);
      no->refusal = "no such picture";
      return no;
    }
    std::shared_ptr<JobSource> inner;
  };
  Rig r(0, 0, 3, 0);
  r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  r.start(6, 4);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  EXPECT_EQ(r.engine->failedAt(kJob), std::nullopt);
  EngineJob j;
  j.spec.id = kJob + 1;
  j.spec.window = 4;
  j.spec.streams.push_back(StreamSpec{6, 0});
  j.source = std::make_shared<Refusing>(r.source);
  j.registry = r.w.snapshot();
  j.preset = r.preset;
  j.pipelines = r.w.pipelines();
  j.sinks.push_back(std::make_shared<TestSink>(0, Consumer::Eager));
  r.engine->add(std::move(j));
  ASSERT_TRUE(r.engine->wait(kJob + 1, 30s));
  EXPECT_EQ(r.engine->failure(kJob + 1), Failure::Instantiation);
  EXPECT_EQ(r.engine->failedAt(kJob + 1), 3u);
}

// An admission and a resident range's allocation larger than the device's budget can ever hold, with the core's own
// limit configured above the device's: each ends its job by name (the frame limit clamped to the device's, the core's
// size check; the allocation, which no core check guards, the layer's size Never, which needs no lineage).
gpu::DeviceOptions budgetsOf(std::uint64_t frame, std::uint64_t resident) {
  gpu::DeviceOptions o;
  o.budgets.frame = frame;
  o.budgets.resident = resident;
  return o;
}
TEST(TraceLoop, TooLargeAdmissionEndsByName) {
  Rig r(0, 0, 3, 0, {}, false, budgetsOf(/*frame=*/4096, 0));
  r.reopen([](EngineOptions& o) { o.core.frameLimit = std::uint64_t(1) << 40; });
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Impossible);
  EXPECT_NE(r.failureText().find("ever hold"), std::string::npos) << r.failureText();
  EXPECT_FALSE(r.engine->faulted(kJob));
  EXPECT_EQ(r.engine->failedAt(kJob), 0u);
  EXPECT_TRUE(r.sink->committed().empty());
}
TEST(TraceLoop, TooLargeAllocationEndsByName) {
  constexpr std::uint64_t kSmall = 1 << 20, kLarge = std::uint64_t(1) << 32;
  for (const auto& [budget, limit] : {std::pair{kSmall, kLarge}, std::pair{kLarge, kSmall}}) {
    SCOPED_TRACE(limit == kSmall ? "the core's limit" : "the budget");
    Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, budget));
    r.reopen([&](EngineOptions& o) { o.core.residentLimit = limit; });
    r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, {{1, 16 << 20}}));
    r.start(2, 1);
    EXPECT_EQ(r.end(), Failure::Impossible);
    EXPECT_NE(r.failureText().find("over the resident limit"), std::string::npos) << r.failureText();
    EXPECT_NE(r.failureText().find("test.made content 1 of 16777216 bytes"), std::string::npos) << r.failureText();
    EXPECT_TRUE(r.sink->committed().empty());
  }
}
// A staged range (2 MiB, not mappable) that fits the resident budget (3 MiB) while its staging beside it never can.
// The layer answers that staging Wait, not Never: the range's own allocation is the obstacle, and its owner can retire
// it. The core's own guard ends it by name before anything is staged (its peak, the range and its staging, exceeds the
// resident limit), with the limit the device's (0 configured) or configured above it (the engine clamps it to the
// device's: above, the guard would be off and the job would wait for ever). No stage answer can depend on its lineage
// (the range it stages is held memory that can come back: N2), so its carriage, through the same per-range map as the
// allocation's, is checked there (DeviceRefusalEndsByName).
TEST(TraceLoop, ImpossibleStagingEndsByName) {
  for (std::uint64_t configured : {std::uint64_t(0), std::uint64_t(1) << 40}) {
    Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, /*resident=*/3 << 20));
    r.reopen([&](EngineOptions& o) { o.core.residentLimit = configured, o.stageResident = true; });
    r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, {{1, 2 << 20}}));
    r.start(2, 1);
    EXPECT_EQ(r.end(), Failure::Impossible) << "configured " << configured;
    EXPECT_NE(r.failureText().find("over the resident limit"), std::string::npos) << r.failureText();
    EXPECT_TRUE(r.sink->committed().empty());
  }
}

// Use a real root ticket to drive the placement handoff in isolation. An immediate callback
// must not run ahead of Recorded; two registrations on a live ticket must deliver only one Room.
TEST(TraceLoop, PlacementWakeOrder) {
  for (bool early : {false, true}) {
    Rig r(0, 0, 3, 0, {}, false, budgetsOf(4096, 0));
    r.reopen([](EngineOptions& o) { o.core.log = true; });
    auto& d = r.w.td->device();
    gpu::Reservation ask;
    ask.scratch = 4096;
    auto holder = d.admit(d.frameBudget(), ask);
    ASSERT_TRUE(holder.frame);
    const auto wait = d.admit(d.frameBudget(), ask);
    ASSERT_TRUE(wait.refused.waits());
    if (early) holder.frame->release();
    EngineTestPeer::handoff(*r.engine, wait.refused.ticket());
    if (!early) {
      EngineTestPeer::probe(*r.engine);
      holder.frame->release();
    }
    ASSERT_TRUE(r.engine->settle(5s));
    std::vector<Event::Kind> order;
    r.engine->read([&](const Core& c) {
      for (const auto& e : c.log())
        if (e.kind == Event::Kind::Recorded || e.kind == Event::Kind::Room) order.push_back(e.kind);
    });
    EXPECT_EQ(order, (std::vector{Event::Kind::Recorded, Event::Kind::Room})) << "early=" << early;
  }
}

// A physical refusal on a multi-unit instance. A sibling frame cannot be returned before the
// refusing unit records; no serial can release it. The cold no-loan round must end by name.
TEST(TraceLoop, JointDevicePlacementEndsByName) {
  Rig r;
  r.w.td->refuseTexturePlacementsAfter(0);
  r.start(1, 1);
  const bool ended = r.engine->wait(kJob, 1s);
  r.engine->read([&](const Core& c) {
    std::printf("[trace] joint ended %d attempts %zu refusals %llu reclaims %llu failure %s: %s\n%s",
                int(c.jobDone(kJob)), c.attemptRecords().size(), (unsigned long long)counters(c).bindRefusals,
                (unsigned long long)counters(c).reclaims, name(c.failure(kJob)), c.failureText(kJob).c_str(),
                c.describe().c_str());
  });
  if (!ended) r.engine->cancel(kJob);
  ASSERT_TRUE(ended);
  EXPECT_EQ(r.end(), Failure::Impossible);
  const std::string reason = r.failureText();
  EXPECT_TRUE(reason.starts_with("the loop judged the instance final:")) << reason;
  r.engine->read([&](const Core& c) {
    const auto& stages = c.positionRecords().at(Core::positionKey(kJob, 0, 0)).stages;
    EXPECT_TRUE(std::ranges::any_of(stages, [&](const StageNote& n) { return !n.done && n.reason == reason; }));
  });
  EXPECT_NE(r.failureText().find("sibling"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.w.td->submitted().empty());
}

// A frame of no products: the composite's background alone.
graph::BuildResult loneComposite(const graph::RegistrySnapshot& s) {
  graph::GraphBuilder b(s);
  const std::array<float, 2> size{64, 64};
  const graph::NodeRef comp =
      b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0.1f, 0.1f, 0.1f}), graph::Value::f32s(size), graph::Value::u32(0)},
            {{graph::Input::absent()}, {graph::Input::absent()}});
  b.picture(comp);
  b.root(graph::RootKind::Output, b.add("engine.out.rgba8", {}, {{graph::Input::of(comp)}}));
  return b.build();
}

// The lineage carried (gpu.h, the gate form): the device refuses every make, with nothing else held on the device. The
// first call is refused and puts the device under pressure (Wait), the second makes a gated entry and is refused again
// (Wait, handing back a lineage), and the third, presenting that lineage with nothing moved, gets the standing refusal:
// Never, since nothing the device holds can come back. Without the lineage the third is an arrival, refused at a fresh
// gated entry and answered Wait again, and so on for ever: the end's bound fails the test. One test each for the entries
// a retry presents a lineage to: a derived product (today's graph, whose first make is one), an admission (a graph of
// no products, whose first make is the frame's) and a resident range's allocation (made before instantiation).
TEST(TraceLoop, DeviceRefusalEndsByName) {
  struct Site {
    const char* name;
    Failure expected;
    std::function<graph::BuildResult(const graph::RegistrySnapshot&)> build;
    std::vector<Made> contents;
  };
  const std::vector<Site> sites = {
      {"product", Failure::Instantiation, {}, {}},
      {"admission", Failure::Impossible, loneComposite, {}},
      {"allocation", Failure::Impossible, {}, {{1, 1 << 20}}},
  };
  for (const Site& site : sites) {
    Rig r(0, 0, 3, 0, site.build);
    if (!site.contents.empty())
      r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, site.contents));
    r.w.td->refuseAllocationsAfter(0);
    r.start(1, 1);
    EXPECT_EQ(r.end(), site.expected) << site.name << ": " << r.failureText();
    EXPECT_NE(r.failureText().find("nothing the device holds can come back"), std::string::npos)
        << site.name << ": " << r.failureText();
    EXPECT_TRUE(r.sink->committed().empty()) << site.name;
  }
}

// The device refuses a frame's admission (its chunks are made there) while something no return of a frame can free is
// held: the loop's own published range, or a range a store outside the loop made. The layer answers Wait for ever, since
// a budget is in use, so the owner's judgement ends the job by name. Every count of allocations let through before the
// device is full, up to the one that is enough for the job, for a frame of no products and for today's 3D frame. The
// latter's products are made before its chunks; the refused admission has them evicted, and it is their remaking the
// job ends by.
struct RefusedAdmission {
  bool ended = false;
  Failure failure = Failure::None;
  std::string text;
  std::uint64_t refusals = 0;  // admissions the device refused
};
RefusedAdmission refusedAdmission(bool products, bool outside, std::uint64_t allowed, Mutation m = Mutation::None) {
  Rig r(0, 0, 3, 0, products ? std::function<graph::BuildResult(const graph::RegistrySnapshot&)>{} : loneComposite);
  if (m != Mutation::None) r.reopen([m](EngineOptions& o) { o.core.mutation = m; });
  std::shared_ptr<gpu::ResidentRange> store;
  if (outside) store = r.w.td->device().allocate(r.w.td->device().residentBudget(), 1 << 20, "outside store", {});
  else r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, {{1, 1 << 20}}));
  r.w.td->refuseAllocationsAfter(allowed);
  r.start(1, 1);
  RefusedAdmission out;
  out.ended = r.engine->wait(kJob, m == Mutation::None ? 10s : 1500ms);
  r.engine->read([&](const Core& c) { out.refusals = counters(c).deviceAdmitWaits; });
  if (out.ended) {
    out.failure = r.engine->failure(kJob);
    out.text = r.failureText();
  } else {
    r.engine->cancel(kJob);
  }
  return out;
}
TEST(TraceLoop, RefusedAdmissionEndsByName) {
  for (const bool products : {false, true})
    for (const bool outside : {false, true}) {
      std::uint64_t refused = 0;
      bool enough = false;
      for (std::uint64_t allowed = 0; allowed < 64 && !enough; ++allowed) {
        const RefusedAdmission a = refusedAdmission(products, outside, allowed);
        const std::string at = std::string(products ? "today's frame" : "no products") + (outside ? ", outside store" : ", own range") +
                               ", allowed " + std::to_string(allowed) + ": ";
        std::printf("[trace] refused admission: %s%s, %llu admissions refused, %s\n", at.c_str(),
                    a.ended ? name(a.failure) : "WAITING", (unsigned long long)a.refusals, a.text.substr(0, 200).c_str());
        EXPECT_TRUE(a.ended) << at << "still waiting";
        enough = a.ended && a.failure == Failure::None;
        if (!a.ended || !a.refusals || enough) continue;
        ++refused;
        EXPECT_EQ(a.failure, Failure::Impossible) << at << a.text;
        EXPECT_NE(a.text.find(products ? "a product creation of " : "an admission of "), std::string::npos) << at << a.text;
        EXPECT_EQ(a.text.find("resident bytes that are not the loop's") != std::string::npos, outside) << at << a.text;
      }
      EXPECT_TRUE(enough);
      EXPECT_GT(refused, 0u) << (products ? "today's frame" : "no products") << (outside ? ", outside store" : ", own range");
    }
}
TEST(TraceLoop, RefusedAdmissionAsRoomWaitsForEver) {
  EXPECT_FALSE(refusedAdmission(false, true, 0, Mutation::DeviceAdmitAsRoom).ended);
}

// Others hold most of the card, so the system leaves the process less than a frame needs: new frames are held to an
// estimate's bound, far below the frame budget. A frame of several units has one of them, and the bound refuses the
// next, with nothing else to wait for. The estimate refuses nothing for good (gpu.h): the job delivers whatever is left
// it, and no position starts over and over.
TEST(TraceLoop, AFrameOfSeveralUnitsIsMadeWhereTheSystemLeavesLessThanItNeeds) {
  std::uint64_t most = 0;
  {
    Rig r;
    r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      most = std::max(most, r.w.td->framePool().bytes);
      return Decision{};
    };
    r.start(3, 1);
    ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  }
  ASSERT_GT(most, 0u);
  bool held = false;
  for (int eighths = 1; eighths <= 16; ++eighths) {
    Rig r;
    const std::uint64_t left = most * std::uint64_t(eighths) / 8;
    r.w.td->memoryBudget(left);
    r.w.td->device().reclaim();
    held |= r.w.td->device().frameBudget().bound() < most;
    r.start(3, 2);
    const bool ended = r.engine->wait(kJob, 5s);
    std::uint64_t cold = 0, unwinds = 0;
    r.engine->read([&](const Core& c) { cold = counters(c).cold, unwinds = counters(c).selfUnwinds; });
    std::printf("[trace] %d/8 of a frame left, bound %llu: %s, %llu cold, %llu unwound\n", eighths,
                (unsigned long long)r.w.td->device().frameBudget().bound(), ended ? name(r.engine->failure(kJob)) : "WAITING",
                (unsigned long long)cold, (unsigned long long)unwinds);
    EXPECT_TRUE(ended) << eighths << "/8 of a frame left: still at it after " << cold << " cold attempts";
    if (!ended) {
      r.engine->cancel(kJob);
      continue;
    }
    EXPECT_EQ(r.engine->failure(kJob), Failure::None) << r.failureText();
    EXPECT_LE(cold, 12u) << eighths << "/8";
  }
  EXPECT_TRUE(held);
}

// The device refuses a resident range, or the staging copy of one it granted, beside a range a store outside the loop
// made: the layer answers Wait for ever, and no attempt holds anything another could give back. The owner's judgement
// ends the job by name, and no request outlives it.
TEST(TraceLoop, RefusedRangeEndsByName) {
  for (const bool staging : {false, true})
    for (const Mutation m : {Mutation::None, Mutation::LoadRefusedAsBudget}) {
      Rig r;
      r.reopen([m](EngineOptions& o) { o.core.mutation = m, o.stageResident = true; });
      gpu::Device& device = r.w.td->device();
      const auto store = device.allocate(device.residentBudget(), 1 << 20, "outside store", {});
      r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, {{1, 1 << 20}}));
      r.w.td->refuseAllocationsAfter(staging ? 1 : 0);
      r.start(1, 1);
      const bool ended = r.engine->wait(kJob, m == Mutation::None ? 10s : 1500ms);
      EXPECT_EQ(ended, m == Mutation::None) << r.failureText();
      if (!ended) r.engine->cancel(kJob);
      const Failure end = r.end();
      if (m != Mutation::None) continue;
      std::printf("[trace] refused %s: %s\n", staging ? "staging copy" : "range", r.failureText().c_str());
      EXPECT_EQ(end, Failure::Impossible);
      EXPECT_NE(r.failureText().find("test.made content 1"), std::string::npos) << r.failureText();
      ASSERT_TRUE(r.engine->settle(10s));
      EXPECT_EQ(EngineTestPeer::productTicketsOutstanding(*r.engine), 0u);
    }
}

TEST(TraceLoopDeathTest, PoolTaskCannotWait) {
  EXPECT_DEATH({
    class BlockingSource final : public JobSource {
     public:
      explicit BlockingSource(Engine& e) : engine(e) {}
      std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t) override {
        engine.wait(kJob, 1ms);
        return {};
      }
      Engine& engine;
    };
    Rig r;
    r.source = std::make_shared<BlockingSource>(*r.engine);
    r.start(1, 1);
    r.engine->wait(kJob, 2s);
  }, "pool task must not block");
}

// Measure the real components (including texture alignment) in the trace graph.
// Either generation fits alone, their union fits exactly, but one quantum less
// must fail by the owner's name rather than sleep on the other generation.
TEST(TraceLoop, JointDerivedLimit) {
  Rig probe;
  probe.start(1, 1);
  ASSERT_EQ(probe.end(), Failure::None);
  ASSERT_TRUE(probe.engine->settle(5s));
  const auto need = probe.w.td->device().derivedBudget().used();
  ASSERT_GT(need, 256u);
  ASSERT_GT(probe.engine->holding().products, 1u);
  for (const auto limit : {need, need - 256}) {
    Rig r(0, 0, 3, limit);
    r.start(1, 1);
    const bool ended = r.engine->wait(kJob, 3s);
    std::printf("[trace] JointDerivedLimit %llu/%llu ended %d %s\n",
                (unsigned long long)limit, (unsigned long long)need, int(ended), r.failureText().c_str());
    if (!ended) {
      r.engine->cancel(kJob);
      r.w.td->device().derivedBudget().setLimit(need);
    }
    ASSERT_TRUE(ended);
    EXPECT_EQ(r.end(), limit == need ? Failure::None : Failure::Impossible);
    if (limit < need) EXPECT_TRUE(r.failureText().starts_with("the loop judged the instance final:"));
    ASSERT_TRUE(r.engine->settle(5s));
    EXPECT_EQ(EngineTestPeer::productTicketsOutstanding(*r.engine), 0u);
  }
}

// Two products of one instantiation under a device that refuses every make (today's 3D frame: the view's and the
// overlay's). Each round one product presents its lineage and is answered Never while its sibling, an arrival, waits:
// the instantiation fails by the Never's name and does not wait on the sibling, whose next try would make the refused
// product an arrival again and the two trade the Never for ever (ProductNeverIgnored, the red arm). Nothing registered
// for the failed instantiation outlives it: every product ticket the engine registered has been called (a late call
// would find no waiting attempt: a stale Room), and the engine holds nothing once the job has ended.
TEST(TraceLoop, ProductNeverEndsThoughSiblingWaits) {
  {
    Rig r;
    r.w.td->refuseAllocationsAfter(0);
    r.start(1, 1);
    EXPECT_EQ(r.end(), Failure::Instantiation) << r.failureText();
    EXPECT_NE(r.failureText().find("nothing the device holds can come back"), std::string::npos) << r.failureText();
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(EngineTestPeer::productTicketsOutstanding(*r.engine), 0u);
    const Engine::Holding h = r.engine->holding();
    EXPECT_EQ(h.attempts + h.products + h.frames, 0u) << h.attempts << " " << h.products << " " << h.frames;
  }
  {
    Rig r;
    r.reopen([](EngineOptions& o) { o.core.mutation = Mutation::ProductNeverIgnored; });
    r.w.td->device().reclaim();  // what the engine's opening let go: its return, amid the trade, can end it
    r.w.td->refuseAllocationsAfter(0);
    r.start(1, 1);
    EXPECT_FALSE(r.engine->wait(kJob, 3s)) << "the red arm ended: " << r.failureText();
    r.engine->cancel(kJob);
    EXPECT_TRUE(r.engine->wait(kJob, 10s));
  }
}

// A device that has room for a range and none for its staging copy beside it, over and over: the range that goes with
// each refusal is no return that the next try could use, so the job ends by name after a few tries, not never.
TEST(TraceLoop, StagingNeverFitsBesideItsRange) {
  Rig r;
  r.reopen([](EngineOptions& o) { o.stageResident = true; });
  const auto set = residents(r, {{1, 1 << 20}});
  r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, set);
  r.w.td->capMemory(r.w.td->liveBytes() + (3 << 19));
  r.start(1, 1);
  EXPECT_EQ(r.end(), Failure::Impossible);
  EXPECT_NE(r.failureText().find("test.made content 1"), std::string::npos) << r.failureText();
  r.engine->read([](const Core& c) {
    EXPECT_GE(counters(c).loadRefusals, 1u);
    EXPECT_LE(counters(c).loadTasks, 8u);
  });
}

// Another's memory in the resident budget leaves room for a range and none for its staging copy beside it, for a while. The
// wait is one, not a try after another, and the job goes on when that memory has gone.
TEST(TraceLoop, StagingWaitsForMemoryOfAnother) {
  Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, 3 << 20));
  r.reopen([](EngineOptions& o) { o.stageResident = true; });
  r.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan, residents(r, {{1, 1 << 20}}));
  gpu::Device& d = r.w.td->device();
  auto another = d.allocate(d.residentBudget(), 3 << 19, "another's");
  ASSERT_EQ(another->state(), gpu::RangeState::Allocated);
  r.start(1, 1);
  const auto loads = [&] {
    std::pair<std::uint64_t, std::uint64_t> n;
    r.engine->read([&](const Core& c) { n = {counters(c).loadRefusals, counters(c).loadTasks}; });
    return n;
  };
  for (int i = 0; i < 10'000 && !loads().first; ++i) std::this_thread::sleep_for(1ms);
  EXPECT_GE(loads().first, 1u);
  std::this_thread::sleep_for(20ms);
  EXPECT_LE(loads().second, 8u) << "asked again with nothing changed";
  another->retire();
  another.reset();
  EXPECT_EQ(r.end(), Failure::None) << r.failureText();
  EXPECT_LE(loads().second, 16u);
}

// A description with no plan fails its instantiation by name, before anything reads the plan.
TEST(TraceLoop, MissingPlanFailsByName) {
  struct NoPlan final : JobSource {
    std::shared_ptr<const graph::Graph> g;
    std::shared_ptr<const graph::Canonical> c;
    std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
      auto d = std::make_shared<Described>();
      d->contexts = {test::frame_context(pos)};
      d->graph = g;
      d->canonical = c;
      d->frameKey = 1000 + pos;
      return d;
    }
  };
  Rig r;
  auto src = std::make_shared<NoPlan>();
  src->g = r.g;
  src->c = r.canonical;
  r.source = src;
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("no graph, canonical form or plan"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.engine->faulted(kJob));
  EXPECT_TRUE(r.sink->committed().empty());
}

EngineJob jobAt(Rig& r, JobId id, Class cls, std::uint32_t side, std::uint32_t positions, std::uint32_t window,
                std::shared_ptr<TestSink> sink);

// ---- The frame context and the worker's scratch (S11, S12) ---------------------------------------------------------

// A kind that takes a lease in each of its calls and reads its frame's context back: what each call saw, in order.
struct LeaseLog {
  enum class Call { Describe, Sizes, Cpu, Record };
  struct Seen {
    std::string implementation;
    Call call;
    std::uint32_t pos;  // the position its frame's context names
    std::thread::id thread;
    const tier0::StripBuilder* strips;
    const view3d::ShapeCache* shapes;
    const coverage2d::CpuExecutor* coverage;
  };
  std::mutex m;
  std::condition_variable cv;
  std::vector<Seen> seen;
  std::set<std::thread::id> threads, sizing;  // that prepared; that sized
  std::size_t want = 1;         // a preparing call waits, at most 10 s in all, until this many threads prepared
  std::size_t want_sizing = 1;  // a sizing one, until this many threads sized

  void take(const std::string& id, Call call, const void* frame) {
    const regions::WorkerLease lease;
    const std::uint32_t pos = test::position_of(regions::FrameContext::from(frame));
    // The builder is used, so that ThreadSanitizer sees one that two threads share.
    if (tier0::StripBuilder* strips = lease.strips()) {
      curve::Path p;
      p.move_to({8, 8}).line_to({40, 12}).line_to({20, 50}).close();
      tier0::DisplayList list{64, 64, {}};
      list.draws.push_back({&p, {}, {1, 1, 1, 1}});
      tier0::StripBuffer out;
      strips->build(list, {}, out);
      EXPECT_FALSE(out.commands.empty());
    }
    std::unique_lock l(m);
    seen.push_back({id, call, pos, std::this_thread::get_id(), lease.strips(), lease.shapes(), lease.coverage()});
    if (call == Call::Record) return;
    threads.insert(std::this_thread::get_id());
    if (call == Call::Sizes) sizing.insert(std::this_thread::get_id());
    cv.notify_all();
    const auto met = [&] { return threads.size() >= want && (call != Call::Sizes || sizing.size() >= want_sizing); };
    if (!cv.wait_until(l, deadline, met)) want = want_sizing = 0;  // the test reports the shortfall
  }
  graph::test::ExecOptions options() {
    graph::test::ExecOptions o;
    o.wrap = [this](const std::string& id, graph::Executable& x) {
      x.plan = [inner = x.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
        graph::Fragment f = inner(s, c);
        f.cpu = true;
        return f;
      };
      if (x.sizes)
        x.sizes = [this, id, inner = x.sizes](const graph::SizeContext& c) {
          take(id, Call::Sizes, c.frame);
          return inner(c);
        };
      x.cpu = [this, id, inner = x.cpu](const graph::CpuContext& c) {
        take(id, Call::Cpu, c.frame);
        if (inner) inner(c);
      };
      x.record = [this, id, inner = x.record](graph::RecordContext& c) {
        take(id, Call::Record, c.frame);
        inner(c);
      };
    };
    return o;
  }
  std::size_t count(const std::string& id, Call call, std::uint32_t pos) const {
    return std::size_t(std::ranges::count_if(
        seen, [&](const Seen& s) { return s.implementation == id && s.call == call && s.pos == pos; }));
  }
  std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + 10s;
};

// A source that takes a lease while it describes, as one that prepares a frame's data in its context does; at `bad` it
// throws with the lease held.
struct LeasingSource final : JobSource {
  LeaseLog& log;
  std::shared_ptr<JobSource> rest;
  std::uint32_t bad;
  LeasingSource(LeaseLog& l, std::shared_ptr<JobSource> r, std::uint32_t b = ~0u) : log(l), rest(std::move(r)), bad(b) {}
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    std::shared_ptr<const Described> d = rest->describe(s, pos);
    log.take("source", LeaseLog::Call::Describe, d->contexts[0]->context());
    if (pos != bad) return d;
    const regions::WorkerLease lease;
    EXPECT_NE(lease.strips(), nullptr);
    throw std::runtime_error("the source gave up");
  }
};

// Every preparing call had all three builders, always the same on one thread and never the same on two; no record call
// had any.
void checkLeases(const LeaseLog& log) {
  using Own = std::array<const void*, 3>;
  std::map<std::thread::id, Own> own;
  std::size_t records = 0;
  for (const LeaseLog::Seen& s : log.seen) {
    if (s.call == LeaseLog::Call::Record) {
      ++records;
      EXPECT_EQ(s.strips, nullptr) << s.implementation;
      EXPECT_EQ(s.shapes, nullptr) << s.implementation;
      EXPECT_EQ(s.coverage, nullptr) << s.implementation;
      continue;
    }
    ASSERT_NE(s.strips, nullptr) << s.implementation;
    ASSERT_NE(s.shapes, nullptr) << s.implementation;
    ASSERT_NE(s.coverage, nullptr) << s.implementation;
    const Own all{s.strips, s.shapes, s.coverage};
    EXPECT_EQ(own.emplace(s.thread, all).first->second, all) << s.implementation << ": a thread's builders changed";
  }
  EXPECT_GE(records, 1u);
  std::set<const void*> strips, shapes, coverage;
  for (const auto& [thread, all] : own) {
    strips.insert(all[0]);
    shapes.insert(all[1]);
    coverage.insert(all[2]);
  }
  EXPECT_EQ(strips.size(), own.size()) << "two threads shared a strip builder";
  EXPECT_EQ(shapes.size(), own.size()) << "two threads shared a shape cache";
  EXPECT_EQ(coverage.size(), own.size()) << "two threads shared a coverage executor";
}

// One position whose view overflows once, on one pool thread: describe, instantiate, retry and prepare each lease the
// builders.
TEST(TraceLoop, PreparationLeasesTheWorkersBuilders) {
  using Call = LeaseLog::Call;
  LeaseLog log;
  Rig r(0, 0, /*threads=*/1, 0, {}, false, {}, log.options());
  std::atomic<bool> forced{false};
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    for (const SubmittedSegment& s : segs)
      if (s.producer && !s.readbacks.empty() && !forced.exchange(true)) d.overflow = true;
    return d;
  };
  r.source = std::make_shared<LeasingSource>(log, std::make_shared<TodaySource>(r.g, r.canonical, r.plan));
  r.start(1, 1);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  ASSERT_TRUE(r.engine->settle(10s));
  r.engine->read([&](const Core& c) { EXPECT_GE(counters(c).retries, 1u); });
  checkCommitted(r, 1);
  checkLeases(log);
  EXPECT_EQ(log.threads.size(), 1u);
  EXPECT_EQ(log.count("source", Call::Describe, 0), 1u);
  // The view was sized and prepared in the first round and again in the retry's.
  EXPECT_GE(log.count("standin.abuf", Call::Sizes, 0), 2u);
  EXPECT_GE(log.count("standin.abuf", Call::Cpu, 0), 2u);
}

// Two pool threads, each made to prepare: each has its own builders, and every position's calls read its own context.
TEST(TraceLoop, EachThreadLeasesItsOwnBuilders) {
  LeaseLog log;
  log.want = 2;
  constexpr std::uint32_t kPositions = 6;
  Rig r(/*jitterUs=*/100, /*shuffle=*/3, /*threads=*/2, 0, {}, false, {}, log.options());
  r.source = std::make_shared<LeasingSource>(log, std::make_shared<TodaySource>(r.g, r.canonical, r.plan));
  r.reopen([](EngineOptions& o) { o.poolThreads = 2, o.narrowStart = false; });  // the two wait for each other at the start
  r.start(kPositions, 3);
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  ASSERT_TRUE(r.engine->settle(10s));
  checkCommitted(r, kPositions);
  checkLeases(log);
  EXPECT_EQ(log.threads.size(), 2u) << "one thread prepared everything";
  for (std::uint32_t k = 0; k < kPositions; ++k) {
    EXPECT_GE(log.count("standin.encode", LeaseLog::Call::Cpu, k), 1u) << "position " << k;
    EXPECT_GE(log.count("standin.encode", LeaseLog::Call::Record, k), 1u) << "position " << k;
  }
}

// Two edits' frames are sized at the same moment: one has the engine's wide builder of coverage, and the other does not
// wait for it but has its thread's own, as every other call has.
TEST(TraceLoop, OneEditHasTheWideBuilder) {
  using Call = LeaseLog::Call;
  LeaseLog log;
  log.want = log.want_sizing = 2;
  Rig r(0, 0, /*threads=*/2, 0, {}, false, {}, log.options());
  r.source = std::make_shared<LeasingSource>(log, std::make_shared<TodaySource>(r.g, r.canonical, r.plan));
  r.reopen([](EngineOptions& o) { o.poolThreads = 2, o.narrowStart = false; });  // the two wait for each other
  r.sink = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  for (const JobId id : {kJob + 1, kJob}) {
    EngineJob j = r.job(id, Class::Edit, StreamSpec{1, 0}, 1, id == kJob ? r.sink : std::make_shared<TestSink>(0, Consumer::Eager));
    j.renderEpoch = ir::blake3(std::span(reinterpret_cast<const std::uint8_t*>(&id), sizeof id));  // neither has the other's products
    r.engine->add(std::move(j));
  }
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  ASSERT_TRUE(r.engine->wait(kJob + 1, 10s));
  EXPECT_EQ(r.engine->failure(kJob + 1), Failure::None) << r.engine->failureText(kJob + 1);
  ASSERT_TRUE(r.engine->settle(10s));
  checkCommitted(r, 1);
  EXPECT_EQ(log.want_sizing, 2u) << "the two were never sized together";
  std::map<std::thread::id, const void*> own;
  for (const LeaseLog::Seen& s : log.seen)
    if (s.call == Call::Describe || s.call == Call::Cpu) EXPECT_EQ(own.emplace(s.thread, s.coverage).first->second, s.coverage);
  std::set<const void*> wide;
  std::set<std::thread::id> narrow;
  for (const LeaseLog::Seen& s : log.seen) {
    if (s.call != Call::Sizes) continue;
    ASSERT_NE(s.coverage, nullptr);
    if (s.coverage == own.at(s.thread)) narrow.insert(s.thread);
    else wide.insert(s.coverage);
  }
  EXPECT_EQ(wide.size(), 1u);
  EXPECT_FALSE(narrow.empty());
}

// A node's code that throws, wherever the loop calls it on its threads, ends that job as a fault, with the name of
// the position, here one of a second stream. The process, a job in the same call at the same time and one after it go on; of the unit that threw nothing is submitted or kept.
struct ThrowingNode : ::testing::TestWithParam<LeaseLog::Call> {};
TEST_P(ThrowingNode, EndsItsJobAlone) {
  using Call = LeaseLog::Call;
  // As the frames' contexts number the positions: the bad job's streams from 0 and from 50, the other jobs' from 100.
  constexpr std::uint32_t kStream = 50, kOthers = 100, kBad = kStream + 3;
  struct Numbered final : JobSource {
    std::shared_ptr<JobSource> rest;
    std::uint32_t from;
    Numbered(std::shared_ptr<JobSource> r, std::uint32_t f) : rest(std::move(r)), from(f) {}
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      auto d = std::make_shared<Described>(*rest->describe(s, from + s * kStream + pos));
      d->name = "shot " + std::to_string(s) + ", frame " + std::to_string(pos);
      return d;
    }
  };
  std::mutex m;
  std::condition_variable cv;
  bool bad = false, other = false;
  const auto call = [&](const void* frame) {
    const std::uint32_t pos = test::position_of(regions::FrameContext::from(frame));
    std::unique_lock l(m);
    if (pos == kBad) {
      bad = true, cv.notify_all();
      EXPECT_TRUE(cv.wait_for(l, 10s, [&] { return other; })) << "no other job was in the call";
      l.unlock();
      throw std::runtime_error("the node gave up");
    }
    if (pos < kOthers || other) return;
    if (cv.wait_for(l, 10s, [&] { return bad; })) other = true, cv.notify_all();
  };
  graph::test::ExecOptions o;
  o.wrap = [call](const std::string& id, graph::Executable& x) {
    if (id != "standin.encode") return;
    x.plan = [inner = x.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
      graph::Fragment f = inner(s, c);
      f.cpu = true;
      return f;
    };
    if (GetParam() == Call::Sizes)
      x.sizes = [call, inner = x.sizes](const graph::SizeContext& c) { return call(c.frame), inner ? inner(c) : graph::Sizes{}; };
    x.cpu = [call, inner = x.cpu](const graph::CpuContext& c) {
      if (GetParam() == Call::Cpu) call(c.frame);
      if (inner) inner(c);
    };
    if (GetParam() == Call::Record) x.record = [call, inner = x.record](graph::RecordContext& c) { inner(c), call(c.frame); };
  };
  Rig r(0, 0, /*threads=*/4, 0, {}, false, {}, o);
  std::atomic<int> submitted{0};
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    for (const SubmittedSegment& s : segs) submitted += s.job == kJob && s.pos == 3 && !s.producer;
    return Decision{};
  };
  const auto job = [&](JobId id, const std::shared_ptr<TestSink>& sink, std::uint32_t from = kOthers) {
    EngineJob j = jobAt(r, id, Class::Master, 64, 6, 3, sink);
    j.source = std::make_shared<Numbered>(j.source, from);
    return j;
  };
  const auto one = std::make_shared<TestSink>(0, Consumer::Eager), two = std::make_shared<TestSink>(0, Consumer::Eager);
  const auto beside = std::make_shared<TestSink>(0, Consumer::Eager), after = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob first = job(kJob, one, 0), second = job(kJob + 1, beside), third = job(kJob + 2, after);
  first.spec.streams = {StreamSpec{3, 0}, StreamSpec{6, 0}};  // only the second has a position 3
  first.sinks.push_back(two);
  first.spec.cls = Class::Edit;  // an author's, beside a master that runs
  r.gpu->start();
  r.engine->add(std::move(second));
  r.engine->add(std::move(first));
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("position 3 (shot 1, frame 3): "), std::string::npos) << r.failureText();
  EXPECT_NE(r.failureText().find("the node gave up"), std::string::npos) << r.failureText();
  r.engine->read([&](const Core& c) { EXPECT_EQ(c.failedAt(kJob), std::pair(1u, 3u)); });
  EXPECT_TRUE(r.engine->faulted(kJob));  // so nothing else draws over it
  r.engine->add(std::move(third));
  for (const auto& [id, sink] : {std::pair{kJob + 1, beside}, std::pair{kJob + 2, after}}) {
    ASSERT_TRUE(r.engine->wait(id, 30s)) << "job " << id;
    EXPECT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    EXPECT_FALSE(r.engine->faulted(id));
    EXPECT_EQ(sink->committed().size(), 6u);
  }
  EXPECT_TRUE(other);
  EXPECT_LE(two->committed().size(), 3u);
  EXPECT_EQ(submitted, 0) << "the unit that threw was submitted";
  checkLetGo(r);
  gpu::Device& d = r.w.td->device();
  EXPECT_EQ(d.errorCount(), 0u);
  r.engine->letGoIdle();
  ASSERT_TRUE(r.engine->settle(10s));
  d.frameBudget().setLimit(1);  // idle memory goes at once for a lowered limit
  for (int i = 0; i < 1000 && d.frameBudget().used(); ++i) d.reclaim(), std::this_thread::sleep_for(1ms);
  EXPECT_EQ(d.frameBudget().used(), 0u);
}
INSTANTIATE_TEST_SUITE_P(TraceLoop, ThrowingNode, ::testing::Values(LeaseLog::Call::Cpu, LeaseLog::Call::Sizes, LeaseLog::Call::Record),
                         [](const auto& p) {
                           return p.param == LeaseLog::Call::Cpu ? "Prepare" : p.param == LeaseLog::Call::Sizes ? "Instantiate" : "Record";
                         });

// A producer unit's preparation is refused while another position waits for what it makes.
struct Refusals {
  struct Refused {
    AttemptId att = 0;
    std::shared_ptr<gpu::Product> product;
  };
  // By position and in order, what was submitted for it, and nothing about who made it.
  using Drawn = std::map<std::pair<JobId, std::uint32_t>, std::vector<std::array<std::uint32_t, 2>>>;
  std::mutex m;
  std::vector<Refused> refused;
  std::set<std::pair<AttemptId, std::uint32_t>> submitted;  // with the unit
  std::uint32_t produced = 0;                               // units that make a product
  Drawn drawn;
  std::atomic<bool> asked{false};  // the first refusal is on its way

  // The first producer of `job` is refused once a reader waits for its claim (`times` 0: it is not), and with `forGood`
  // every unit of the job after it.
  void open(Rig& r, JobId job, std::uint32_t times, bool forGood = false) {
    r.reopen([&](EngineOptions& o) {
      o.narrowStart = false;
      o.refusePrepare = [this, &r, job, times, forGood](JobId j, AttemptId att, const graph::Unit& u) {
        if (j != job) return false;
        {
          std::lock_guard l(m);
          if (refused.empty() ? !times || u.products.empty() : !forGood) return false;
        }
        asked = true;
        const auto waited = [&] {
          bool on = false;
          r.engine->read([&](const Core& c) {
            for (const auto& [key, claim] : c.claims()) on |= claim.producer == att && !claim.waiters.empty();
          });
          return on;
        };
        for (int i = 0; i < 5000 && !waited() && refused.empty(); ++i) std::this_thread::sleep_for(1ms);
        Refused x{att, nullptr};
        for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s)
          if (u.graph.slots[s].produced) x.product = u.bindings.slots[s].product;
        std::lock_guard l(m);
        refused.push_back(std::move(x));
        return true;
      };
    });
    r.gpu->decide = [this](const std::vector<SubmittedSegment>& segs) {
      std::lock_guard l(m);
      for (const SubmittedSegment& s : segs) {
        submitted.emplace(s.att, s.unit);
        if (s.producer) ++produced;
        else drawn[{s.job, s.pos}].push_back({s.segment, std::uint32_t(s.readbacks.size())});
      }
      return Decision{};
    };
  }
  // Nothing of a refused unit was recorded or submitted, and its product was never touched.
  void check(Rig& r) {
    std::lock_guard l(m);
    r.engine->read([&](const Core& c) {
      for (const Refused& x : refused) {
        const AttemptRecord& a = c.attemptRecords().at(x.att);
        EXPECT_EQ(a.cause, Cause::RefusedBeforeRecord);
        std::vector<std::uint32_t> units;
        std::set<std::uint32_t> recorded;
        for (const StageNote& n : c.positionRecords().at(Core::positionKey(a.job, 0, a.pos)).stages) {
          if (n.att != x.att) continue;
          if (n.stage == StageNote::Stage::Record) recorded.insert(n.unit);
          if (n.stage == StageNote::Stage::Prepare && !n.done && n.reason == "refused by the test") units.push_back(n.unit);
        }
        ASSERT_EQ(units.size(), 1u);
        EXPECT_FALSE(recorded.contains(units[0]));
        EXPECT_FALSE(submitted.contains({x.att, units[0]}));
      }
      for (const auto& [key, claim] : c.claims()) {
        EXPECT_NE(claim.state, ClaimState::Claimed);
        EXPECT_NE(claim.state, ClaimState::Admitted);
      }
    });
    if (!refused.empty()) EXPECT_TRUE(refused[0].product);
    for (Refused& x : refused) {
      if (x.product) EXPECT_EQ(x.product->state(), gpu::ProductState::Empty);
      x.product.reset();
    }
    EXPECT_EQ(r.w.td->device().errorCount(), 0u);
  }
};

// Describes the later positions once the first has claimed what they share, so that it makes it.
struct HeadClaimsFirst final : JobSource {
  Rig& r;
  std::shared_ptr<JobSource> rest;
  explicit HeadClaimsFirst(Rig& rig) : r(rig), rest(std::make_shared<TodaySource>(rig.g, rig.canonical, rig.plan)) {}
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    const auto claimed = [&] {
      bool on = false;
      r.engine->read([&](const Core& c) { on = !c.claims().empty(); });
      return on;
    };
    for (int i = 0; pos && i < 5000 && !claimed(); ++i) std::this_thread::sleep_for(1ms);
    return rest->describe(s, pos);
  }
};

TEST(TraceLoop, ARefusedPreparationIsMadeAgain) {
  Refusals::Drawn plain;
  for (const std::uint32_t times : {0u, 1u}) {
    SCOPED_TRACE(times ? "refused once" : "not refused");
    Refusals f;
    Rig r;
    f.open(r, kJob, times);
    r.source = std::make_shared<HeadClaimsFirst>(r);
    r.start(2, 2);
    ASSERT_EQ(r.end(), Failure::None) << r.failureText();
    checkCommitted(r, 2);
    ASSERT_EQ(f.refused.size(), times);
    f.check(r);
    EXPECT_EQ(f.produced, 2u);  // the view and the overlay, each made once for both positions
    // Refused once and no more. An attempt may start again beside that: after the refusal both positions claim the products
    // again, and the second gives them up to the head. What was submitted (above, below) tells that none is made twice.
    r.engine->read([&](const Core& c) {
      std::uint32_t refused = 0;
      for (const auto& [id, a] : c.attemptRecords()) refused += a.cause == Cause::RefusedBeforeRecord;
      EXPECT_EQ(refused, times);
    });
    if (times) EXPECT_EQ(f.drawn, plain);
    else plain = f.drawn;
    checkLetGo(r);
  }
}

// Refused every time: its job ends by name. The one beside it, which waited for the same product, makes it and ends well.
TEST(TraceLoop, APreparationAlwaysRefusedEndsItsJobAlone) {
  Refusals f;
  Rig r;
  f.open(r, kJob, 1, /*forGood=*/true);
  const auto beside = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob second;
  second.spec.id = kJob + 1;
  second.spec.window = 1;
  second.spec.streams.push_back(StreamSpec{1, 0});
  second.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  second.registry = r.w.snapshot();
  second.preset = r.preset;
  second.pipelines = r.w.pipelines();
  second.sinks.push_back(beside);
  r.start(1, 1);
  for (int i = 0; i < 5000 && !f.asked; ++i) std::this_thread::sleep_for(1ms);  // its claim is the first
  r.engine->add(std::move(second));
  EXPECT_EQ(r.end(), Failure::RetryLimit);
  EXPECT_NE(r.failureText().find("refused before recording"), std::string::npos) << r.failureText();
  ASSERT_TRUE(r.engine->wait(kJob + 1, 30s));
  EXPECT_EQ(r.engine->failure(kJob + 1), Failure::None) << r.engine->failureText(kJob + 1);
  EXPECT_EQ(beside->committed().size(), 1u);
  EXPECT_TRUE(r.sink->committed().empty());
  EXPECT_EQ(f.produced, 2u);  // the view and the overlay
  f.check(r);
  checkLetGo(r);
}

// A sink's contract says why it failed. One that throws instead ends its job the same way, and no other.
struct ThrowingSink : ::testing::TestWithParam<const char*> {};
TEST_P(ThrowingSink, EndsItsJobAlone) {
  struct Bad final : Sink {
    const std::string at;
    std::uint32_t put = 0;
    explicit Bad(std::string a) : at(std::move(a)) {}
    std::uint32_t ring() const override { return at == "Drain" ? 2 : 0; }  // never released, so the third needs a drain
    std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
    void onRelease(std::function<void(std::uint32_t)>) override {}
    void commit(const Output&) override {
      if (at == "Commit" && put == 2) throw std::runtime_error("the disk is gone");
      ++put;
    }
    bool drain() override { throw std::runtime_error("the disk is gone"); }
    std::uint32_t finish() override {
      if (at == "Finish") throw std::runtime_error("the disk is gone");
      return put;
    }
  };
  Rig r;
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob bad = jobAt(r, kJob + 1, Class::Master, 64, 5, 2, sink), beside = jobAt(r, kJob + 2, Class::Master, 64, 5, 2, sink);
  bad.sinks = {std::make_shared<Bad>(GetParam())};
  r.gpu->start();
  r.engine->add(std::move(bad));
  r.engine->add(std::move(beside));
  for (const JobId id : {kJob + 1, kJob + 2}) ASSERT_TRUE(r.engine->wait(id, 30s)) << "job " << id;
  EXPECT_EQ(r.engine->failure(kJob + 1), Failure::Sink);
  EXPECT_EQ(r.engine->failureText(kJob + 1), "the disk is gone");
  EXPECT_EQ(r.engine->failure(kJob + 2), Failure::None) << r.engine->failureText(kJob + 2);
  EXPECT_EQ(sink->committed().size(), 5u);
  checkLetGo(r);
}
INSTANTIATE_TEST_SUITE_P(TraceLoop, ThrowingSink, ::testing::Values("Commit", "Drain", "Finish"), [](const auto& p) { return p.param; });

// A source that throws with its lease held gives the thread's builders back: the next job, on the same one thread, has
// both in every call.
TEST(TraceLoop, AThrowingSourceReturnsTheLease) {
  LeaseLog log;
  Rig r(0, 0, /*threads=*/1, 0, {}, false, {}, log.options());
  const auto today = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  r.source = std::make_shared<LeasingSource>(log, today, /*bad=*/0);
  r.start(1, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_EQ(r.failureText(), "position 0: the source gave up");
  EXPECT_TRUE(r.engine->faulted(kJob));  // it threw, where a refusal is an answer
  auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob next = jobAt(r, kJob + 1, Class::Master, 64, 2, 1, sink);
  next.source = std::make_shared<LeasingSource>(log, today);
  r.engine->add(std::move(next));
  ASSERT_TRUE(r.engine->wait(kJob + 1, 30s));
  EXPECT_EQ(r.engine->failure(kJob + 1), Failure::None) << r.engine->failureText(kJob + 1);
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(sink->committed().size(), 2u);
  checkLeases(log);
  EXPECT_EQ(log.threads.size(), 1u);
  EXPECT_EQ(log.count("source", LeaseLog::Call::Describe, 0), 2u);
}

// What a job is asked about is its own, whatever others do meanwhile: here an edit whose source throws, and one after it
// that ends well, beside a master that cannot go on.
TEST(TraceLoop, AJobIsLetGoOfAndAnsweredForBesideAnother) {
  struct Source final : JobSource {
    std::shared_ptr<JobSource> of;
    std::shared_future<void> until;  // position 1's
    bool throws = false;
    std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) override {
      if (throws) throw std::runtime_error("the source gave up");
      if (pos == 1 && until.valid()) until.wait();
      return of->describe(stream, pos);
    }
  };
  Rig r;
  r.gpu->start();
  std::promise<void> go;
  const auto add = [&](JobId id, Class cls, std::shared_future<void> until, bool throws) {
    const auto from = std::make_shared<Source>();
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, cls, 64, 4, 2, sink);
    from->of = std::exchange(j.source, from), from->until = std::move(until), from->throws = throws;
    r.engine->add(std::move(j));
    return sink;
  };
  constexpr JobId kThrows = kJob + 1, kWell = kJob + 2;
  const auto film = add(kJob, Class::Master, go.get_future().share(), false);
  add(kThrows, Class::Edit, {}, true);
  EXPECT_TRUE(r.engine->settle(kThrows, 10s));
  EXPECT_EQ(r.engine->failure(kThrows), Failure::Instantiation);
  EXPECT_TRUE(r.engine->faulted(kThrows));
  const auto picture = add(kWell, Class::Edit, {}, false);
  EXPECT_TRUE(r.engine->settle(kWell, 10s));
  EXPECT_EQ(r.engine->failure(kWell), Failure::None) << r.engine->failureText(kWell);
  EXPECT_EQ(picture->committed().size(), 4u);
  EXPECT_FALSE(r.engine->faulted(kWell));
  EXPECT_FALSE(r.engine->settle(kJob, 0ms));
  go.set_value();
  EXPECT_TRUE(r.engine->settle(kJob, 10s));
  EXPECT_EQ(r.engine->failure(kJob), Failure::None) << r.engine->failureText(kJob);
  EXPECT_FALSE(r.engine->faulted(kJob));
  EXPECT_EQ(film->committed().size(), 4u);
}

// A refusal ends its job when it arrives, not when its position could be attempted: here the position before it holds
// the ring's only surface, on a GPU that completes nothing until the job has failed.
TEST(TraceLoop, ARefusalWaitsForNoSurface) {
  LeaseLog log;
  std::atomic<bool> failed{false};
  Rig r;
  r.reopen([](EngineOptions& o) { o.narrowStart = false; });
  r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
    while (!failed) std::this_thread::sleep_for(100us);
    return Decision{};
  };
  r.source = std::make_shared<LeasingSource>(log, std::make_shared<TodaySource>(r.g, r.canonical, r.plan), /*bad=*/1);
  r.start(2, 2, /*ring=*/1);
  const auto until = std::chrono::steady_clock::now() + 10s;
  while (r.engine->failure(kJob) == Failure::None && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(1ms);
  EXPECT_EQ(r.engine->failure(kJob), Failure::Instantiation) << "the refusal waited for position 0";
  failed = true;
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_EQ(r.failureText(), "position 1: the source gave up");
  EXPECT_TRUE(r.sink->committed().empty());
  ASSERT_TRUE(r.engine->settle(10s));
  const Engine::Holding h = r.engine->holding();
  EXPECT_EQ(h.attempts + h.frames + h.described + h.holds, 0u) << "the failed job kept something";
  r.engine->read([](const Core& c) {
    const auto it = c.positionRecords().find(Core::positionKey(kJob, 0, 1));
    if (it == c.positionRecords().end()) return;
    for (const StageNote& n : it->second.stages) EXPECT_FALSE(n.done) << "the refused position is recorded as described";
  });
}

// Two streams of one job describe the same positions, each its own frames: every attempt is handed its own stream's
// context, each sink its own stream's frame keys, and one stream's progress drops nothing of the other's.
TEST(TraceLoop, EachStreamReadsItsOwnDescriptions) {
  constexpr std::uint32_t kOther = 100, kShort = 4, kLong = 9;
  struct Two final : JobSource {
    std::shared_ptr<JobSource> rest;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      auto d = std::make_shared<Described>(*rest->describe(s, pos));
      d->contexts = {test::frame_context(s * kOther + pos)};
      d->frameKey = s * kOther + pos;
      return d;
    }
  };
  for (const std::uint64_t shuffle : {0, 21, 22, 23}) {
    SCOPED_TRACE(shuffle);
    LeaseLog log;
    Rig r(/*jitterUs=*/100, shuffle, /*threads=*/4, 0, {}, false, {}, log.options());
    const auto source = std::make_shared<Two>();
    source->rest = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
    const auto first = std::make_shared<TestSink>(0, Consumer::Eager), second = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, kJob, Class::Master, 64, kShort, 3, first);
    j.source = source;
    j.spec.streams.push_back(StreamSpec{kLong, 0});
    j.sinks.push_back(second);
    r.gpu->start();
    r.engine->add(std::move(j));
    ASSERT_EQ(r.end(), Failure::None) << r.failureText();
    ASSERT_TRUE(r.engine->settle(10s));
    const auto from = [](std::uint32_t base, std::uint32_t n) {
      std::vector<std::uint64_t> k(n);
      for (std::uint32_t i = 0; i < n; ++i) k[i] = base + i;
      return k;
    };
    EXPECT_EQ(first->keys(), from(0, kShort));
    EXPECT_EQ(second->keys(), from(kOther, kLong));
    for (std::uint32_t k = 0; k < kLong; ++k) {
      if (k < kShort) {
        EXPECT_GE(log.count("standin.encode", LeaseLog::Call::Record, k), 1u) << "stream 0, position " << k;
      }
      EXPECT_GE(log.count("standin.encode", LeaseLog::Call::Record, kOther + k), 1u) << "stream 1, position " << k;
    }
    EXPECT_EQ(r.engine->holding().described, 0u);
  }
}

// A device that sends staged copies to its transfer queue at once: the layer does not yet name the serial that carries
// a copy, so every job fails by name at add(), before any effect runs.
TEST(TraceLoop, ImmediateTransferQueueRefusedAtAdd) {
  Rig r(0, 0, 3, 0, {}, /*transferQueue=*/true);
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("transfer queue"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.sink->committed().empty());
  EXPECT_TRUE(r.w.td->submitted().empty());
}

}  // namespace
}  // namespace palladion::render::loop

namespace palladion::render::loop {
namespace {

// ---- M2: several jobs on one device -------------------------------------------------------------------------------

// One job of today's frame at a square extent, on the rig's registry and device.
EngineJob jobAt(Rig& r, JobId id, Class cls, std::uint32_t side, std::uint32_t positions, std::uint32_t window,
                std::shared_ptr<TestSink> sink) {
  r.w.width = r.w.height = side;
  auto preset = std::make_shared<const graph::ResolvedPreset>(r.w.preset());
  graph::test::Planned p = graph::test::plan_of(*r.g, *preset, r.w.r);
  EXPECT_TRUE(p.plan) << p.error;
  EngineJob j;
  j.spec.id = id;
  j.spec.cls = cls;
  j.spec.window = window;
  j.spec.streams.push_back(StreamSpec{positions, 0});
  j.source = std::make_shared<TodaySource>(r.g, std::make_shared<const graph::Canonical>(std::move(p.canonical)), p.plan);
  j.registry = r.w.snapshot();
  j.preset = preset;
  j.pipelines = r.w.pipelines();
  j.sinks.push_back(std::move(sink));
  return j;
}

// What an edit's frames publish, by whether their own unit writes it (EngineOptions::hostProducts).
struct HostRig {
  struct Made {
    std::size_t producers = 0, hosted = 0;
    bool retry = false, ahead = false;  // ... and no picture: made ahead of the frames
  };
  std::mutex m;
  std::map<JobId, std::vector<Made>> made;
  std::atomic<bool> overflow{false};
  std::size_t together = 0;  // of the plan's products, those whose form is (graph::Form::together): the first ones
  std::size_t ahead = 0;     // ... and that are made ahead of the frames (graph::Form::ahead)
  Rig r;
  explicit HostRig(bool publishAll = true, Mutation mutation = Mutation::None,
                   std::function<graph::BuildResult(const graph::RegistrySnapshot&)> build = {},
                   std::optional<gpu::DeviceOptions> device = {})
      : r(0, 0, 3, 0, std::move(build), false, std::move(device)) {
    r.reopen([this, publishAll, mutation](EngineOptions& o) {
      o.hostProducts = true;
      o.core.mutation = mutation;
      o.publishAll = publishAll;
      o.onInstance = [this](JobId id, std::uint32_t, bool retry, const graph::Instance& i) {
        Made n{.retry = retry, .ahead = i.only.has_value()};
        for (const graph::Unit& u : i.units)
          (u.kind == graph::Unit::Kind::Producer ? n.producers : n.hosted) += u.products.size();
        std::lock_guard l(m);
        made[id].push_back(n);
      };
    });
    r.gpu->decide = [this](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      if (!segs.front().readbacks.empty()) d.overflow = overflow.exchange(false);
      return d;
    };
    r.gpu->start();
  }
  // An edit whose products no other has made (`epoch`), or the same frame as an earlier one's.
  void add(JobId id, std::uint64_t epoch, Class cls = Class::Edit, std::uint32_t positions = 1) {
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, cls, 64, positions, std::min(positions, 3u), sink);
    j.renderEpoch = ir::blake3({reinterpret_cast<const std::uint8_t*>(&epoch), sizeof epoch});
    const auto& all = r.plan->products;
    // The registry is every job's, and the earlier ones' threads read it: it is written before the first.
    const auto flag = [&](std::size_t n, bool graph::Form::*of) {
      for (std::size_t q = 0; q < std::min(n, all.size()); ++q)
        if (auto* f = const_cast<graph::Form*>(j.registry->form(all[q].form)); !(f->*of)) f->*of = true;
    };
    flag(together, &graph::Form::together), flag(ahead, &graph::Form::ahead);
    r.engine->add(std::move(j));
  }
  std::vector<Made> run(JobId id, std::uint64_t epoch, Class cls = Class::Edit) {
    add(id, epoch, cls);
    return end(id);
  }
  std::vector<Made> end(JobId id) {
    EXPECT_TRUE(r.engine->wait(id, 30s));
    EXPECT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    EXPECT_TRUE(r.engine->settle(10s));
    std::lock_guard l(m);
    return made[id];
  }
};
// A master's products of a form made ahead (graph::Form::ahead) are written by an attempt of their own, all in one unit and
// each once, and none by a frame. An edit's frame, and a master's of one frame, write their own.
TEST(TraceLoop, WhatManyFramesReadIsMadeAheadOfThem) {
  for (const bool overflow : {false, true}) {
    SCOPED_TRACE(overflow);
    HostRig h;
    h.ahead = 1;
    h.overflow = overflow;
    h.add(1, 1, Class::Master, 6);
    std::size_t packs = 0, made = 0, frames = 0;
    for (const auto& m : h.end(1)) {
      if (!m.retry) packs += m.ahead, frames += !m.ahead, made += m.ahead ? m.hosted : 0;
      EXPECT_TRUE(!m.ahead || !m.producers || overflow);
      if (!m.ahead) EXPECT_LT(m.producers + m.hosted, std::max<std::size_t>(h.r.plan->products.size(), 1));
    }
    EXPECT_EQ(packs, 1u);
    EXPECT_GE(frames, 6u);
    if (!overflow) EXPECT_EQ(frames, 6u);  // one that overflows is made again
    EXPECT_GE(made, 1u);
    EXPECT_EQ(h.r.engine->holding().described, 0u);
    for (const auto& m : h.run(2, 2)) EXPECT_FALSE(m.ahead);
    for (const auto& m : h.run(3, 3, Class::Master)) EXPECT_FALSE(m.ahead);
  }
}
// The core hears of the later ones while it is at work for the first.
TEST(TraceLoop, JobsThatComeAtOnceEachHaveTheirProductsMadeAhead) {
  HostRig h;
  h.ahead = 1;
  for (JobId id = 1; id <= 8; ++id) h.add(id, id, Class::Master, 6);
  for (JobId id = 1; id <= 8; ++id) ASSERT_TRUE(h.r.engine->wait(id, 30s));
  for (JobId id = 1; id <= 8; ++id) {
    const auto made = h.end(id);
    EXPECT_EQ(std::ranges::count_if(made, &HostRig::Made::ahead), 1) << id;
  }
  EXPECT_EQ(h.r.engine->holding().described, 0u);
}
TEST(TraceLoop, AnEditsFrameWritesItsProductsItself) {
  HostRig h;
  // The first of its kind, whose sizes nobody knows, has units of its own.
  const auto first = h.run(1, 1);
  ASSERT_EQ(first.size(), 1u);
  const std::size_t n = first[0].producers;
  ASSERT_GE(n, 2u);
  EXPECT_EQ(first[0].hosted, 0u);
  const auto second = h.run(2, 2);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].hosted, n);
  EXPECT_EQ(second[0].producers, 0u);
  // The next edit of that frame reads them, and a master's hosts none.
  const auto again = h.run(3, 2);
  EXPECT_EQ(again.back().hosted + again.back().producers, 0u);
  EXPECT_EQ(h.run(4, 4, Class::Master).back().hosted, 0u);

  // One overflow rejects all that the unit wrote. The retry makes it again as it was, and later frames give each product
  // its own unit until enough of them have fitted.
  h.overflow = true;
  const auto over = h.run(5, 5);
  ASSERT_EQ(over.size(), 2u);
  EXPECT_FALSE(h.overflow);
  EXPECT_TRUE(over[1].retry);
  EXPECT_EQ(over[1].hosted, n);
  h.r.engine->read([](const Core& c) {
    EXPECT_EQ(counters(c).retries, 1u);
    EXPECT_EQ(counters(c).cold, 0u);
  });
  EXPECT_EQ(h.run(6, 6).back().hosted, 0u);
  JobId id = 7;
  while (id < 100 && !h.run(id, id).back().hosted) ++id;
  EXPECT_LT(id, 100u);
  EXPECT_GT(id, 7u);
}

// A frame larger than the frame budget with units of their own for its products, though a master's gives one it has never
// made such a unit, is made again with all of them in it before anything else is taken from it. Where it fits, they stay.
TEST(TraceLoop, AFrameTooLargeForItsBudgetHostsItsProducts) {
  const auto views = [](const graph::RegistrySnapshot& reg) { return graph::test::today_3d(reg, 4); };
  const auto run = [&](std::uint64_t budget) {
    gpu::DeviceOptions device = budgetsOf(budget, 0);
    device.queueMemory = false;  // with one chunk in turn they fit
    HostRig h(true, Mutation::None, views, device);
    h.add(1, 1, Class::Master);
    EXPECT_TRUE(h.r.engine->wait(1, 30s));
    const Failure f = h.r.engine->failure(1);
    EXPECT_TRUE(h.r.engine->settle(10s));
    std::lock_guard l(h.m);
    return std::pair{f, h.made[1].empty() ? HostRig::Made{} : h.made[1].back()};
  };
  const auto [wide, apart] = run(4 << 20);
  EXPECT_EQ(wide, Failure::None);
  EXPECT_EQ(apart.hosted, 0u);
  EXPECT_GE(apart.producers, 4u);
  const auto [tight, hosted] = run(1 << 20);
  EXPECT_EQ(tight, Failure::None);
  EXPECT_EQ(hosted.hosted, apart.producers);
  EXPECT_EQ(hosted.producers, 0u);
}

// A refusal that would end the job is met with the least there is to ask for: the frame writes every product it may
// itself, though a master's gives one it has never made a unit of its own, with scratch beside the frame's. There are
// sizes of a card at which that draws the picture and nothing else would.
TEST(TraceLoop, TheLastAskHostsItsProducts) {
  const auto drawnSo = [](Mutation m) {
    std::size_t drawn = 0;
    for (std::uint64_t kb = 640; kb < 8192; kb += 128) {
      gpu::DeviceOptions device;
      device.queueMemory = false;  // with one chunk in turn nothing lies beside
      HostRig h(true, m, [](const graph::RegistrySnapshot& reg) { return graph::test::today_3d(reg, 4); }, device);
      const auto held = h.r.w.td->device().allocate(h.r.w.td->device().residentBudget(), 1 << 10, "held outside the loop", {});
      h.r.w.td->capMemory(kb << 10);
      h.add(1, 1, Class::Master);
      EXPECT_TRUE(h.r.engine->wait(1, 30s)) << kb;
      const Failure f = h.r.engine->failure(1);
      EXPECT_TRUE(h.r.engine->settle(10s));
      std::lock_guard l(h.m);
      const HostRig::Made last = h.made[1].empty() ? HostRig::Made{} : h.made[1].back();
      std::printf("[trace] last ask: a card of %llu KB: %s, at last %zu products in the frame and %zu apart\n",
                  (unsigned long long)kb, f == Failure::None ? "drawn" : name(f), last.hosted, last.producers);
      if (f == Failure::None && last.hosted) ++drawn;
      if (f == Failure::None && !last.hosted) break;
    }
    return drawn;
  };
  EXPECT_GT(drawnSo(Mutation::None), 0u);
  EXPECT_EQ(drawnSo(Mutation::LastAskHostsAsSeen), 0u);
}

// Of products that a frame makes many of, a master's frame writes its own too, and the first does, whose sizes nobody
// knows. Another frame that wants them waits for that one and draws none.
TEST(TraceLoop, AMastersFrameWritesWhatItMakesManyOf) {
  HostRig h;
  h.together = ~0ull;
  const auto first = h.run(1, 1, Class::Master);
  ASSERT_EQ(first.size(), 1u);
  EXPECT_GE(first[0].hosted, 2u);
  EXPECT_EQ(first[0].producers, 0u);
  const auto again = h.run(2, 1, Class::Master);
  EXPECT_EQ(again.back().hosted + again.back().producers, 0u);
  h.add(3, 3, Class::Master), h.add(4, 3, Class::Master);
  const auto a = h.end(3).back(), b = h.end(4).back();
  EXPECT_EQ(a.hosted + b.hosted, first[0].hosted);
  EXPECT_EQ(a.producers + b.producers, 0u);

  // One overflow, and each has a unit of its own until enough of them have fitted.
  h.overflow = true;
  const auto over = h.run(5, 5, Class::Master);
  ASSERT_EQ(over.size(), 2u);
  EXPECT_EQ(over[1].hosted, first[0].hosted);
  EXPECT_EQ(h.run(6, 6, Class::Master).back().hosted, 0u);
}

// Where an edit's frame makes many of one form, the first ever hosts its other products too, whose sizes nobody knows
// either: one with a unit of its own that reads the many would send each of them to one. A master's leaves them apart.
TEST(TraceLoop, AnEditsFirstFrameWritesWhatReadsTheManyToo) {
  const auto one = [](HostRig& h) {
    h.together = 1;
    std::set<std::string> forms;
    for (const graph::PlanProduct& p : h.r.plan->products) forms.insert(p.form);
    EXPECT_GE(forms.size(), 2u);
  };
  std::size_t n = 0;
  {
    HostRig h;
    one(h);
    const auto first = h.run(1, 1);
    ASSERT_EQ(first.size(), 1u);
    n = first[0].hosted;
    EXPECT_GE(n, 2u);
    EXPECT_EQ(first[0].producers, 0u);
  }
  {
    HostRig h;
    one(h), h.overflow = true;
    const auto over = h.run(1, 1);
    ASSERT_EQ(over.size(), 2u);
    EXPECT_EQ(over[1].hosted, n);
    EXPECT_EQ(h.run(2, 2).back().hosted, 0u);  // it has overflowed, and is judged by what fits from here on
  }
  {
    HostRig h;
    one(h);
    EXPECT_LT(h.run(1, 1, Class::Master).back().hosted, n);
  }
}

// A master whose camera moves stores none of its products. They fitted the frame they were made in, so an edit's first
// frame beside it hosts its own.
TEST(TraceLoop, AMastersKeptProductsTeachAnEdit) {
  HostRig h(false);
  EXPECT_EQ(h.run(1, 1, Class::Master).back().producers, 0u);
  EXPECT_GE(h.run(2, 2).back().hosted, 2u);
  h.overflow = true;  // one of the master's frames, made again larger
  EXPECT_EQ(h.run(3, 3, Class::Master).size(), 2u);
  EXPECT_GE(h.run(4, 4).back().hosted, 2u);
}

// A pass of a frame's unit that the device won't open fails every product it writes: each is made anew, and the frame is
// recorded again as it was.
TEST(TraceLoop, ARefusedPassRenewsAllItsUnitWrites) {
  HostRig h;
  const std::size_t n = h.run(1, 1)[0].producers;
  h.r.w.td->refusePassOpensAfter(0);
  h.add(2, 2);
  std::uint64_t refused = 0;
  for (int i = 0; i < 10'000 && !refused; ++i) {
    std::this_thread::sleep_for(1ms);
    h.r.engine->read([&](const Core& c) { refused = counters(c).bindRefusals; });
  }
  EXPECT_GT(refused, 0u);
  h.r.w.td->refusePassOpensAfter(~0ull);
  const auto made = h.end(2);
  ASSERT_EQ(made.size(), 1u);
  EXPECT_EQ(made[0].hosted, n);
  const auto again = h.run(3, 2);  // reads both
  EXPECT_EQ(again.back().hosted + again.back().producers, 0u);
}

// Two distinct keys with the same layout. Once the first is trusted, keep exactly its charge
// available: only the loop can unpin that generation to let the second instantiation finish.
void productWaitEvicts(bool reclaimThread) {
  gpu::DeviceOptions o;
  o.reclaimThread = reclaimThread;
  Rig r(0, 0, 3, 0, [](const auto& reg) { return graph::test::today_2d(reg); }, false, o);
  auto first = std::make_shared<TestSink>(0, Consumer::Eager);
  auto next = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  r.engine->add(jobAt(r, 1, Class::Master, 64, 1, 1, first));
  ASSERT_TRUE(r.engine->wait(1, 10s));
  ASSERT_EQ(r.engine->failure(1), Failure::None);
  ASSERT_TRUE(r.engine->settle(5s));
  auto& derived = r.w.td->device().derivedBudget();
  const auto charge = derived.used();
  ASSERT_GT(charge, 0u);
  ASSERT_EQ(r.engine->holding().products, 1u);
  derived.setLimit(charge);
  auto job = jobAt(r, 2, Class::Master, 64, 1, 1, next);
  job.renderEpoch = ir::blake3(std::span<const std::uint8_t>{});
  r.engine->add(std::move(job));
  const bool ended = r.engine->wait(2, 5s);
  r.engine->read([&](const Core& c) {
    std::printf("[trace] ProductWaitEvicts reclaimThread %d job 2 ended %d product tickets outstanding %llu\n%s",
                int(reclaimThread), int(c.jobDone(2)), (unsigned long long)EngineTestPeer::productTicketsOutstanding(*r.engine),
                c.describe().c_str());
  });
  if (!ended) {
    ADD_FAILURE() << "Engine::wait: job 2 never ended";
    r.engine->cancel(2);
    derived.setLimit(charge * 2);
    return;
  }
  ASSERT_EQ(r.engine->failure(2), Failure::None) << r.engine->failureText(2);
  ASSERT_TRUE(r.engine->settle(5s));
  EXPECT_EQ(next->committed(), std::vector<std::uint32_t>{0});
  EXPECT_EQ(derived.used(), charge);
  r.engine->read([&](const Core& c) {
    EXPECT_EQ(std::ranges::count_if(c.claims(), [](const auto& kc) { return kc.second.state == ClaimState::Trusted; }), 1);
    EXPECT_EQ(c.readers().size(), 2u);  // and the generation evicted for it
  });
}

TEST(TraceLoop, ProductWaitEvictsStoreOnlyGeneration) {
  for (bool reclaimThread : {false, true}) productWaitEvicts(reclaimThread);
}

// What one frame of today's graph at `side` charges the frame pool (its chunks): one position on a
// device of its own, read from the pool once the job is done.
std::uint64_t frameBytesAt(std::uint32_t side, std::optional<bool> queue = {}) {
  gpu::DeviceOptions device;
  device.queueMemory = queue;
  Rig probe(0, 0, 3, 0, {}, false, device);
  probe.gpu->start();
  probe.engine->add(jobAt(probe, kJob, Class::Master, side, 1, 1, std::make_shared<TestSink>(0, Consumer::Eager)));
  EXPECT_TRUE(probe.engine->wait(kJob, 30s));
  EXPECT_TRUE(probe.engine->settle(10s));
  const gpu::trace::TraceDevice::FramePool fp = probe.w.td->framePool();
  return fp.idleBytes ? fp.idleBytes : fp.bytes;
}

// pool-wait-idle-other-size on the trace device (the plan's entry item "a Wait at the frame pool's bound is reclaimed
// and readmitted, never asserted on"): a device opened with no reclaim thread and a frame budget that holds the largest
// frame and a little more; three jobs whose frames are of sizes spread over three doublings (today's frame at 32, 64
// and 128 pixels square), at once. At the bound with only idle chunks of other sizes the layer answers "wait"; the core
// asks for the reclaim step when no frame is in flight and admits again, so every job keeps admitting to its end.
TEST(TraceLoop, PoolWaitIdleOtherSizeKeepsAdmitting) {
  const char* const kName = "PoolWaitIdleOtherSize";
  const std::uint32_t sides[3] = {32, 64, 128};
  std::uint64_t bytes[3];
  for (int i = 0; i < 3; ++i) bytes[i] = frameBytesAt(sides[i], false);
  std::printf("[trace] %-34s frame bytes %llu %llu %llu\n", kName, (unsigned long long)bytes[0],
              (unsigned long long)bytes[1], (unsigned long long)bytes[2]);
  ASSERT_LT(bytes[0], bytes[1]);
  ASSERT_LT(bytes[1], bytes[2]);
  gpu::DeviceOptions o;
  o.queueMemory = false;  // each frame's memory its own, of its own size
  o.reclaimThread = false;
  o.budgets.frame = bytes[2] + bytes[0];  // the largest frame and the smallest beside it: idle chunks fill the rest
  Rig r(0, 0, 3, 0, {}, false, o);
  std::vector<std::shared_ptr<TestSink>> sinks;
  r.gpu->start();
  for (int i = 0; i < 3; ++i) {
    sinks.push_back(std::make_shared<TestSink>(0, Consumer::Eager));
    r.engine->add(jobAt(r, JobId(10 + i), Class::Master, sides[i], 12, 2, sinks.back()));
  }
  for (int i = 0; i < 3; ++i) {
    if (!r.engine->wait(JobId(10 + i), 60s)) {
      r.engine->read([&](const Core& c) { std::printf("%s", c.describe().c_str()); });
      const gpu::trace::TraceDevice::FramePool fp = r.w.td->framePool();
      std::printf("pool bytes %llu idle %llu limit %llu\n", (unsigned long long)fp.bytes,
                  (unsigned long long)fp.idleBytes, (unsigned long long)fp.limit);
      FAIL() << "job at " << sides[i] << " never ended";
    }
    EXPECT_EQ(r.engine->failure(JobId(10 + i)), Failure::None) << r.engine->failureText(JobId(10 + i));
    const std::vector<std::uint32_t> got = sinks[i]->committed();
    ASSERT_EQ(got.size(), 12u);
    for (std::uint32_t k = 0; k < got.size(); ++k) EXPECT_EQ(got[k], k);
  }
  std::uint64_t reclaims = 0;
  r.engine->read([&](const Core& c) { reclaims = counters(c).reclaims; });
  const gpu::trace::TraceDevice::FramePool fp = r.w.td->framePool();
  std::printf("[trace] %-34s reclaims %llu pool made %llu freed %llu reused %llu limit %llu\n", kName,
              (unsigned long long)reclaims, (unsigned long long)fp.made, (unsigned long long)fp.freed,
              (unsigned long long)fp.reused, (unsigned long long)fp.limit);
  EXPECT_GT(reclaims, 0u) << "the bound was never met with only idle chunks of other sizes";
  EXPECT_GT(fp.freed, 0u);
  EXPECT_EQ(r.w.td->device().errorCount(), 0u);
}

// Two classes on the trace device (S5, B17): a master of 64 positions runs on a GPU that takes its time; an edit job of
// 3 positions arrives once the master has committed two. Every position of both commits in order, the edit's last
// before the master's last (when the edit arrived with more of the master left than its window holds in flight); no
// master unit was granted while an edit attempt was not yet submitted, and no master admission was asked while an edit
// item was admissible (both counted by the core).
TEST(TraceLoop, EditUnderMaster) {
  const char* const kName = "EditUnderMaster";
  constexpr std::uint32_t kMaster = 64, kWindow = 4;
  Rig r(/*jitterUs=*/1000, /*shuffle=*/5, /*threads=*/4);
  auto master = std::make_shared<TestSink>(0, Consumer::Eager);
  auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  r.engine->add(jobAt(r, 20, Class::Master, 64, kMaster, kWindow, master));
  for (int i = 0; i < 5000 && master->committed().size() < 2; ++i) std::this_thread::sleep_for(100us);
  const std::size_t before = master->committed().size();
  r.engine->add(jobAt(r, 21, Class::Edit, 64, 3, 3, edit));
  for (JobId j : {JobId(20), JobId(21)}) {
    ASSERT_TRUE(r.engine->wait(j, 60s));
    EXPECT_EQ(r.engine->failure(j), Failure::None) << r.engine->failureText(j);
  }
  EXPECT_LT(before, kMaster) << "the master ended before the edit arrived";
  EXPECT_EQ(master->committed().size(), kMaster);
  EXPECT_EQ(edit->committed().size(), 3u);
  r.engine->read([&](const Core& c) {
    const std::uint64_t editLast = c.positionRecords().at(Core::positionKey(21, 0, 2)).commitNs;
    const std::uint64_t masterLast = c.positionRecords().at(Core::positionKey(20, 0, kMaster - 1)).commitNs;
    // The master's window may be in flight when the edit arrives (submitted work drains): only beyond it must the edit
    // come first. A host so loaded that the master ran to its window's end before the edit was added judges nothing.
    if (before + kWindow + 1 < kMaster) EXPECT_LT(editLast, masterLast) << "the edit did not overtake the master";
    else std::printf("[trace] %-34s the edit arrived after %zu of %u commits: overtaking not judged\n", kName, before, kMaster);
    const Core::Counters& k = counters(c);
    std::printf("[trace] %-34s edit added after %zu commits; master admits %llu submits %llu, edit admits %llu submits "
                "%llu, edit takeovers %llu\n",
                kName, before, (unsigned long long)k.masterAdmits, (unsigned long long)k.masterSubmits,
                (unsigned long long)k.editAdmits, (unsigned long long)k.editSubmits,
                (unsigned long long)k.editTakeovers);
    EXPECT_EQ(k.masterAdmitsUnderEdit, 0u);
    EXPECT_EQ(k.masterSubmitsUnderEdit, 0u);
    EXPECT_GT(k.editSubmits, 0u);
  });
}

// The loop's view of a frame's charge is the layer's: what the core judged an admission by, before it was asked, is
// what the admission then reserved, for frames with a small part the pool rounds up.
TEST(TraceLoop, FrameChargeIsWhatAdmissionReserves) {
  std::uint32_t rounded = 0;
  for (std::uint32_t side : {32u, 64u, 128u}) {
    SCOPED_TRACE(side);
    Rig r;  // its GPU completes nothing until it starts: the frame stays held
    r.engine->add(jobAt(r, kJob, Class::Master, side, 1, 1, std::make_shared<TestSink>(0, Consumer::Eager)));
    for (int i = 0; i < 10'000 && r.w.td->submitted().empty(); ++i) std::this_thread::sleep_for(1ms);
    ASSERT_FALSE(r.w.td->submitted().empty()) << "no frame reached the device";
    const auto held = EngineTestPeer::frames(*r.engine);
    std::map<FrameId, std::uint64_t> asked;
    r.engine->read([&](const Core& c) { asked = EngineTestPeer::askedBytes(c); });
    std::uint32_t compared = 0;
    for (const auto& [id, f] : held) {
      ASSERT_TRUE(asked.count(id));
      EXPECT_EQ(asked[id], f->reserved() + f->queued()[0].bytes + f->queued()[1].bytes);
      ++compared;
      // Its graph recorded alone uses what it asked for: more reserved, and all of it under 1 MiB, is a small part's
      // rounding.
      rounded += f->used() < f->reserved() && f->reserved() <= (1u << 20);
    }
    EXPECT_GT(compared, 0u);
    r.gpu->start();
    EXPECT_TRUE(r.engine->wait(kJob, 30s));
    EXPECT_EQ(r.engine->failure(kJob), Failure::None) << r.engine->failureText(kJob);
  }
  EXPECT_GT(rounded, 0u) << "no frame had a part the pool rounds: the comparison shows nothing";
}

// Rounded charges under the edit gate: a master's frames and an edit's, each above 1 MiB, under a frame budget one byte
// short of two frames' charge, so that what the reservations ask for may fit twice where what the layer charges fits
// once. When the gate holds a master frame admitted and unsubmitted, the edit's wait needs it back, and the core sees
// that only in the layer's charges (in the reservations' totals it judged the wait covered by free bytes, and waited).
// The trace device does not force that interleaving (a run may revoke nothing): the model's edit-parks-behind-master
// explores it, and FrameChargeIsWhatAdmissionReserves pins the charges the core is given; this run guards the path.
TEST(TraceLoop, RoundedChargesUnderEdit) {
  const char* const kName = "RoundedChargesUnderEdit";
  const std::uint32_t side = 128;
  const std::uint64_t charge = frameBytesAt(side);
  std::printf("[trace] %-34s frame charge %llu at %u px\n", kName, (unsigned long long)charge, side);
  ASSERT_GT(charge, std::uint64_t(1) << 20) << "the frame is not above 1 MiB: nothing is rounded";
  gpu::DeviceOptions o;
  o.budgets.frame = 2 * charge - 1;
  Rig r(/*jitterUs=*/300, /*shuffle=*/7, /*threads=*/4, 0, {}, false, o);
  auto master = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  r.engine->add(jobAt(r, 30, Class::Master, side, 16, 2, master));
  std::vector<std::shared_ptr<TestSink>> edits;
  for (JobId e : {JobId(31), JobId(32), JobId(33)}) {
    for (int i = 0; i < 2000 && master->committed().size() < 2 * (e - 30); ++i) std::this_thread::sleep_for(100us);
    edits.push_back(std::make_shared<TestSink>(0, Consumer::Eager));
    r.engine->add(jobAt(r, e, Class::Edit, side, 2, 2, edits.back()));
  }
  for (JobId j : {JobId(30), JobId(31), JobId(32), JobId(33)}) {
    if (!r.engine->wait(j, 60s)) {
      r.engine->read([&](const Core& c) { std::printf("%s", c.describe().c_str()); });
      FAIL() << "job " << j << " never ended";
    }
    EXPECT_EQ(r.engine->failure(j), Failure::None) << r.engine->failureText(j);
  }
  EXPECT_EQ(master->committed().size(), 16u);
  for (const auto& e : edits) EXPECT_EQ(e->committed().size(), 2u);
  EXPECT_TRUE(r.engine->settle(10s));
  r.engine->read([&](const Core& c) {
    const Core::Counters& k = counters(c);
    std::printf("[trace] %-34s revocations %llu colds %llu edit submits %llu master submits %llu\n", kName,
                (unsigned long long)k.revocations, (unsigned long long)k.cold, (unsigned long long)k.editSubmits,
                (unsigned long long)k.masterSubmits);
    EXPECT_EQ(k.masterAdmitsUnderEdit, 0u);
    EXPECT_EQ(k.masterSubmitsUnderEdit, 0u);
  });
  EXPECT_EQ(r.w.td->device().errorCount(), 0u);
}

// S5's load guard on the trace device (an injected sample, as the plan's M2 asks): above the ceiling master admission
// and submission pause while an edit goes on to its end; below 0.9 of it the master resumes and ends. The master's work
// already submitted when the guard paused completes; nothing more of it is submitted while paused.
TEST(TraceLoop, LoadGuardPausesMaster) {
  const char* const kName = "LoadGuardPausesMaster";
  constexpr std::uint32_t kWindow = 2;
  std::mutex m;  // what the engine's callbacks use outlives the engine
  std::vector<std::pair<bool, double>> told;
  std::atomic<bool> paused{false};
  Rig r(/*jitterUs=*/300, /*shuffle=*/3, /*threads=*/4);
  r.reopen([&](EngineOptions& o) {
    o.core.loadCeiling = 3000;
    o.loadSampleMs = 0;  // samples are the test's
    o.onLoadGuard = [&](bool held, double load) {
      std::lock_guard l(m);
      told.emplace_back(held, load);
    };
  });
  auto master = std::make_shared<TestSink>(0, Consumer::Eager);
  auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
  // Its third frame is written out once the pause has reached the scheduler, so the master, however fast, is not over.
  master->during([&paused](const Output& o) {
    for (int i = 0; i < 20'000 && o.position >= 2 && !paused; ++i) std::this_thread::sleep_for(1ms);
  });
  r.gpu->start();
  r.engine->add(jobAt(r, 40, Class::Master, 64, 24, kWindow, master));
  for (int i = 0; i < 10'000 && master->committed().size() < 2; ++i) std::this_thread::sleep_for(1ms);
  r.engine->sampleLoad(45.0);
  std::uint64_t submitsAtPause = 0, pauses = 0;
  for (int i = 0; i < 10'000 && !pauses; ++i) {
    r.engine->read([&](const Core& c) {
      pauses = counters(c).loadPauses;
      submitsAtPause = counters(c).masterSubmits;
    });
    if (!pauses) std::this_thread::sleep_for(1ms);
  }
  paused = true;
  ASSERT_EQ(pauses, 1u);
  r.engine->add(jobAt(r, 41, Class::Edit, 64, 3, 3, edit));
  ASSERT_TRUE(r.engine->wait(41, 60s));
  EXPECT_EQ(r.engine->failure(41), Failure::None) << r.engine->failureText(41);
  std::this_thread::sleep_for(20ms);
  std::uint64_t submitsPaused = 0;
  r.engine->read([&](const Core& c) { submitsPaused = counters(c).masterSubmits; });
  EXPECT_EQ(submitsPaused, submitsAtPause) << "a master submission was made while the load guard paused it";
  EXPECT_LT(master->committed().size(), 24u) << "the master ended under the pause";
  r.engine->sampleLoad(28.0);  // below the ceiling, above 0.9 of it: still paused
  std::this_thread::sleep_for(20ms);
  r.engine->read([&](const Core& c) { EXPECT_EQ(counters(c).masterSubmits, submitsAtPause); });
  r.engine->sampleLoad(10.0);
  ASSERT_TRUE(r.engine->wait(40, 60s));
  EXPECT_EQ(r.engine->failure(40), Failure::None) << r.engine->failureText(40);
  EXPECT_EQ(master->committed().size(), 24u);
  EXPECT_EQ(edit->committed().size(), 3u);
  {
    std::lock_guard l(m);
    EXPECT_EQ(told, (std::vector<std::pair<bool, double>>{{true, 45.0}, {false, 10.0}}));
  }
  r.engine->read([&](const Core& c) {
    const Core::Counters& k = counters(c);
    std::printf("[trace] %-34s pauses %llu, master submits at pause %llu of %llu\n", kName,
                (unsigned long long)k.loadPauses, (unsigned long long)submitsAtPause,
                (unsigned long long)k.masterSubmits);
    EXPECT_EQ(k.loadPauses, 1u);
    EXPECT_EQ(k.masterAdmitsPaused, 0u);
    EXPECT_EQ(k.masterSubmitsPaused, 0u);
  });
}

// S5's edit reserve on the trace device: master work admitted on the master class's child of the frame budget, its
// limit lowered by half the budget while an edit job is live and raised after (WhileLive); both jobs finish. Under a
// standing reserve of the whole budget a master frame can never be admitted and fails by name; the edit still runs.
TEST(TraceLoop, EditReserveLowersMasterLimit) {
  for (ReserveForm form : {ReserveForm::WhileLive, ReserveForm::Standing}) {
    Rig r(/*jitterUs=*/300, /*shuffle=*/5, /*threads=*/4);
    std::uint64_t frameLimit = 0;
    r.engine->read([&](const Core& c) { frameLimit = c.config().frameLimit; });
    r.reopen([&](EngineOptions& o) {
      o.core.reserveForm = form;
      o.core.reserveBytes = form == ReserveForm::Standing ? frameLimit : frameLimit / 2;
    });
    auto master = std::make_shared<TestSink>(0, Consumer::Eager);
    auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
    r.gpu->start();
    r.engine->add(jobAt(r, 60, Class::Master, 64, 12, 3, master));
    for (int i = 0; i < 5000 && master->committed().empty() && form == ReserveForm::WhileLive; ++i)
      std::this_thread::sleep_for(100us);
    r.engine->add(jobAt(r, 61, Class::Edit, 64, 3, 3, edit));
    for (JobId j : {JobId(60), JobId(61)}) ASSERT_TRUE(r.engine->wait(j, 60s));
    EXPECT_EQ(r.engine->failure(61), Failure::None) << r.engine->failureText(61);
    EXPECT_EQ(edit->committed().size(), 3u);
    ASSERT_TRUE(r.engine->settle(60s));
    r.engine->read([&](const Core& c) {
      const Core::Counters& k = counters(c);
      std::printf("[trace] EditReserveLowersMasterLimit/%-10s lowers %llu raises %llu\n", name(form),
                  (unsigned long long)k.reserveLowers, (unsigned long long)k.reserveRaises);
      EXPECT_EQ(k.reserveLowers, 1u);
      EXPECT_EQ(k.reserveRaises, form == ReserveForm::WhileLive ? 1u : 0u);
    });
    if (form == ReserveForm::WhileLive) {
      EXPECT_EQ(r.engine->failure(60), Failure::None) << r.engine->failureText(60);
      EXPECT_EQ(master->committed().size(), 12u);
    } else {
      EXPECT_EQ(r.engine->failure(60), Failure::Impossible);
      EXPECT_NE(r.engine->failureText(60).find("standing edit reserve"), std::string::npos) << r.engine->failureText(60);
    }
  }
}

// How often each park occurs in steady state (the coordinator's measure for the park rule): a saturating master of
// many units, alone and with an edit live under the passing edit reserve. Printed per thousand master units: the
// refused position's own waits, attempts parked behind a refused bind at admission and at growth (and those unwound
// for the frames they held), credit waits, and master rounds the reserve unwound.
TEST(TraceLoop, ParkCountsUnderSaturatedMaster) {
  for (bool withEdit : {false, true}) {
    Rig r(/*jitterUs=*/200, /*shuffle=*/7, /*threads=*/4);
    std::uint64_t frameLimit = 0;
    r.engine->read([&](const Core& c) { frameLimit = c.config().frameLimit; });
    r.reopen([&](EngineOptions& o) {
      o.core.reserveForm = ReserveForm::WhileLive;
      o.core.reserveBytes = frameLimit / 2;
    });
    auto master = std::make_shared<TestSink>(0, Consumer::Eager);
    auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
    r.gpu->start();
    constexpr std::uint32_t kUnits = 400;
    r.engine->add(jobAt(r, 60, Class::Master, 64, kUnits, 3, master));
    std::size_t masterAtEdit = 0;
    if (withEdit) {
      for (int i = 0; i < 5000 && master->committed().size() < 20; ++i) std::this_thread::sleep_for(100us);
      masterAtEdit = master->committed().size();
      r.engine->add(jobAt(r, 61, Class::Edit, 64, 40, 3, edit));
      ASSERT_TRUE(r.engine->wait(61, 60s));
      EXPECT_EQ(r.engine->failure(61), Failure::None) << r.engine->failureText(61);
    }
    ASSERT_TRUE(r.engine->wait(60, 120s));
    EXPECT_EQ(r.engine->failure(60), Failure::None) << r.engine->failureText(60);
    EXPECT_EQ(master->committed().size(), kUnits);
    ASSERT_TRUE(r.engine->settle(60s));
    r.engine->read([&](const Core& c) {
      const Core::Counters& k = counters(c);
      const auto per = [&](std::uint64_t n) { return 1000.0 * double(n) / double(kUnits); };
      std::printf("[trace] ParkCounts/%-9s per 1000 master units: refused-bind waits %.1f, bind parks at admission %.1f, "
                  "at growth %.1f, park unwinds %.1f, credit waits %.1f, reserve unwinds %.1f (cold %.1f, revocations "
                  "%.1f, cover deferrals %.1f; the edit arrived after %zu master commits, edit admissions %llu, reserve "
                  "lowers %llu)\n",
                  withEdit ? "edit-live" : "no-edit", per(k.bindWaits), per(k.bindParksAdmit), per(k.bindParksGrow),
                  per(k.parkUnwinds), per(k.creditWaits), per(k.reserveUnwinds), per(k.cold), per(k.revocations),
                  per(k.coverDeferrals), masterAtEdit, (unsigned long long)k.editAdmits, (unsigned long long)k.reserveLowers);
      if (withEdit) EXPECT_LT(masterAtEdit, std::size_t(kUnits)) << "the edit arrived after the master finished";
    });
  }
}

// The placement token (a named cap): no two placement calls on one frame at once (the core's order keeps it), and
// where a unit's record step goes on the trace device, the placement call against the encoding (printed, not judged:
// whether costly work runs inside the placement call, which N2's span forms would take out of the token).
TEST(TraceLoop, PlacementTokenUncontended) {
  Rig r(/*jitterUs=*/300, /*shuffle=*/11, /*threads=*/4);
  auto master = std::make_shared<TestSink>(0, Consumer::Eager);
  auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  r.engine->add(jobAt(r, 70, Class::Master, 64, 16, 4, master));
  r.engine->add(jobAt(r, 71, Class::Edit, 64, 4, 4, edit));
  for (JobId j : {JobId(70), JobId(71)}) {
    ASSERT_TRUE(r.engine->wait(j, 60s));
    EXPECT_EQ(r.engine->failure(j), Failure::None) << r.engine->failureText(j);
  }
  const Engine::RecordTimes t = r.engine->recordTimes();
  std::printf("[trace] %-34s units %llu, placement %.1f us, encoding %.1f us per unit (placement %.1f%%)\n",
              "PlacementTokenUncontended", (unsigned long long)t.units, t.units ? t.placeNs / 1e3 / t.units : 0.0,
              t.units ? t.encodeNs / 1e3 / t.units : 0.0,
              t.placeNs + t.encodeNs ? 100.0 * t.placeNs / double(t.placeNs + t.encodeNs) : 0.0);
  EXPECT_GE(t.units, 20u);
  EXPECT_EQ(t.contended, 0u);
}

// ---- Pipelines made beside the frames (graph::Pipelines::begin) ----------------------------------------------------

// A rig whose engine draws through a device that holds the creation of pipelines.
struct Held {
  Rig r;
  graph::test::HoldingDevice device{r.w.td->device()};
  std::mutex m;
  std::map<JobId, std::set<std::string>> needs;  // the labels a job's frames had to wait for
  std::shared_ptr<const graph::Pipelines> warmed;
  std::vector<std::shared_ptr<const graph::Pipelines>> begun;  // the last of them to go waits for the creations it holds
  Held() {
    r.engine.reset();
    EngineOptions o;
    o.publishAll = true;
    o.poolThreads = 1;
    o.onSubmitted = [this](gpu::Serial s, const std::vector<SubmittedSegment>& segs) { r.gpu->submitted(s, segs); };
    o.onInstance = [this](JobId job, std::uint32_t, bool, const graph::Instance& i) {
      const std::lock_guard l(m);
      for (const gpu::Pipeline* p : graph::unmade(i, device)) needs[job].insert(p->label());
    };
    r.engine = std::make_unique<Engine>(device, std::move(o));
    r.gpu->start();
    device.let_all();
    std::string e;
    warmed = graph::Pipelines::warm(*r.w.snapshot(), device, nullptr, &e);
    EXPECT_TRUE(warmed) << e;
    device.hold_all();
  }
  ~Held() {
    device.let_all();
    r.engine->settle(10s);
    r.engine.reset();
  }
  std::shared_ptr<const graph::Pipelines> begin(const graph::Pipelines* base = nullptr, std::function<bool()> idle = {}) {
    std::string e;
    auto set = graph::Pipelines::begin(*r.w.snapshot(), device, base, &e, 2, nullptr, std::move(idle));
    EXPECT_TRUE(set) << e;
    begun.push_back(set);
    return set;
  }
  std::shared_ptr<TestSink> add(JobId id, std::shared_ptr<const graph::Pipelines> pipelines) {
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, Class::Master, 64, 4, 2, sink);
    j.pipelines = std::move(pipelines);
    j.renderEpoch.bytes[0] = std::uint8_t(id);  // no job reads what another makes, or would wait for
    r.engine->add(std::move(j));
    return sink;
  }
  std::set<std::string> needed(JobId id) {
    for (int i = 0; i < 50000; ++i, std::this_thread::sleep_for(100us)) {
      const std::lock_guard l(m);
      if (const auto it = needs.find(id); it != needs.end()) return it->second;
    }
    ADD_FAILURE() << "job " << id << " needs none";
    return {};
  }
};

// Neither the job nor the pool waits for what no frame uses: the pool's one thread draws another job while the first waits,
// and the first ends with the rest of its set still held.
TEST(TraceLoop, AFrameWaitsForItsOwnPipelinesAndNoThreadWaitsWithIt) {
  Held h;
  const auto set = h.begin();
  const auto first = h.add(1, set);
  const std::set<std::string> needed = h.needed(1);
  EXPECT_LT(needed.size(), set->size());
  const auto second = h.add(2, h.warmed);
  ASSERT_TRUE(h.r.engine->wait(2, 10s));
  EXPECT_EQ(second->committed().size(), 4u);
  EXPECT_FALSE(h.r.engine->wait(1, 0ms));
  EXPECT_TRUE(first->committed().empty());
  EXPECT_TRUE(h.device.made().empty());
  h.device.let(needed);
  ASSERT_TRUE(h.r.engine->wait(1, 10s));
  EXPECT_EQ(h.r.engine->failure(1), Failure::None) << h.r.engine->failureText(1);
  EXPECT_EQ(first->committed().size(), 4u);
  EXPECT_EQ(h.device.made(), needed);
  EXPECT_FALSE(set->complete());
  EXPECT_FALSE(h.needs.contains(2));
}

TEST(PipelinesAhead, LooksAtBothEndsAndThenEverCloser) {
  EXPECT_TRUE(places_to_look(0, 4).empty());
  EXPECT_EQ(places_to_look(1, 4), (std::vector<std::int64_t>{0}));
  EXPECT_EQ(places_to_look(3, 4), (std::vector<std::int64_t>{0, 2}));
  EXPECT_EQ(places_to_look(3, 0), (std::vector<std::int64_t>{0, 2, 1}));  // each
  EXPECT_EQ(places_to_look(17, 4), (std::vector<std::int64_t>{0, 16, 8, 4, 12}));
  for (const std::int64_t count : {2, 5, 64, 65, 1000, 3477})
    for (const std::int64_t closest : {1, 7, 10}) {
      std::vector<std::int64_t> all = places_to_look(count, closest);
      std::ranges::sort(all);
      EXPECT_EQ(std::ranges::adjacent_find(all), all.end()) << count << ", " << closest << ": one is looked at twice";
      EXPECT_EQ(all.front(), 0);
      EXPECT_EQ(all.back(), count - 1);
      for (std::size_t i = 1; i < all.size(); ++i) EXPECT_LE(all[i] - all[i - 1], closest) << count << ", " << closest;
    }
}

// A film whose later frames are of another kind: what those use is begun while nothing of it is drawn, though somebody
// draws and nobody asked, and then its frames ask for nothing that is not there.
TEST(TraceLoop, WhatAFilmWillDrawWithLaterIsMadeBeforeItComesThere) {
  Held h;
  const auto set = h.begin(nullptr, [] { return false; });
  graph::GraphBuilder b(*h.r.w.snapshot());
  const std::array<float, 2> size{64, 64};
  const graph::NodeRef over = b.add("engine.overlay2d", {graph::Value::of(ir::Hash{}), graph::Value::f32s(size), graph::Value::f32s(std::array<float, 2>{})});
  const graph::NodeRef flat = b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0, 0, 0}), graph::Value::f32s(size), graph::Value::u32(0)},
                                    {{graph::Input::absent()}, {graph::Input::of(over)}});
  b.picture(flat);
  b.root(graph::RootKind::Output, b.add("engine.out.rgba8", {}, {{graph::Input::of(flat)}}));
  const auto g = std::make_shared<const graph::Graph>(graph::test::built(b.build()));
  EngineJob job = jobAt(h.r, 1, Class::Master, 64, 40, 2, std::make_shared<TestSink>(0, Consumer::Eager));
  graph::test::Planned p = graph::test::plan_of(*g, *job.preset, h.r.w.r);
  ASSERT_TRUE(p.plan) << p.error;
  struct TwoKinds final : JobSource {
    std::shared_ptr<JobSource> first, then;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override { return (pos < 30 ? first : then)->describe(s, pos); }
  };
  const auto film = std::make_shared<TwoKinds>();
  film->first = std::make_shared<TodaySource>(g, std::make_shared<const graph::Canonical>(std::move(p.canonical)), p.plan);
  film->then = std::exchange(job.source, film);
  job.pipelines = set;
  const auto labels = [&](std::uint32_t pos) {
    std::set<std::string> out;
    for (const gpu::Pipeline* x : h.r.engine->unmade(job, pos)) out.insert(x->label());
    return out;
  };
  const std::set<std::string> early = labels(0), late = labels(39);
  ASSERT_FALSE(early.empty());
  ASSERT_FALSE(std::ranges::includes(early, late)) << "its frames are all of one kind";
  std::set<std::string> all = early;
  all.insert(late.begin(), late.end());
  EXPECT_TRUE(h.device.await_held(0).empty()) << "to ask what a frame uses makes nothing";
  {
    const PipelinesAhead ahead(*h.r.engine, job, 40, 2);
    // Not all at once: a quarter of the processors makes them (Pipelines::later), two threads on a machine of ten.
    std::set<std::string> begun;
    while (begun != all && !HasFailure()) {
      const std::multiset<std::string> held = h.device.await_held(1);
      begun.insert(held.begin(), held.end());
      EXPECT_TRUE(std::ranges::includes(all, begun)) << "one is made that no frame uses";
      h.device.let(begun);
    }
  }
  h.r.engine->add(std::move(job));
  ASSERT_TRUE(h.r.engine->wait(1, 10s));
  EXPECT_EQ(h.r.engine->failure(1), Failure::None) << h.r.engine->failureText(1);
  EXPECT_EQ(h.device.made(), all) << "a frame used more than was said, or less";
}

// One that the device refuses ends the jobs whose frames need it, by name and as an error; the others are drawn, and so is
// the next job, by a further set.
TEST(TraceLoop, ARefusedPipelineEndsTheJobsThatNeedItByName) {
  Held h;
  const auto set = h.begin();
  h.add(1, set);
  const std::string bad = *h.needed(1).begin();
  h.device.refuse(bad);
  h.device.let_all();
  ASSERT_TRUE(h.r.engine->wait(1, 10s));
  EXPECT_EQ(h.r.engine->failure(1), Failure::Instantiation);
  EXPECT_TRUE(h.r.engine->faulted(1));
  const std::string text = h.r.engine->failureText(1);
  EXPECT_NE(text.find("position 0: "), std::string::npos) << text;
  EXPECT_NE(text.find("was refused by the device"), std::string::npos) << text;
  ASSERT_TRUE(h.r.engine->settle(10s));
  h.device.refuse("");
  const auto sink = h.add(2, h.begin(set.get()));
  ASSERT_TRUE(h.r.engine->wait(2, 10s));
  EXPECT_EQ(h.r.engine->failure(2), Failure::None) << h.r.engine->failureText(2);
  EXPECT_EQ(sink->committed().size(), 4u);
}

// A job cancelled while it waits is let go of once what it waited for is there.
TEST(TraceLoop, AJobCancelledBeforeItsPipelinesAreMadeIsLetGo) {
  Held h;
  h.add(1, h.begin());
  const std::set<std::string> needed = h.needed(1);
  h.r.engine->cancel(1);
  ASSERT_TRUE(h.r.engine->wait(1, 10s));
  EXPECT_FALSE(h.r.engine->settle(20ms));
  h.device.let_all();
  EXPECT_TRUE(h.r.engine->settle(10s));
  EXPECT_EQ(h.r.engine->holding().jobs, 0u);
}

// ---- What an ended job leaves -------------------------------------------------------------------------------------

// A job with everything it is added with its own, seen through weak pointers once it is added.
struct Watched {
  std::weak_ptr<const void> source, sink, registry, preset, pipelines;
  static EngineJob own(Rig& r, JobId id, std::uint32_t positions, std::shared_ptr<JobSource> source) {
    EngineJob j = jobAt(r, id, Class::Master, 64, positions, 3, std::make_shared<TestSink>(0, Consumer::Eager));
    j.source = std::move(source);
    j.registry = r.w.r.freeze();
    std::string error;
    j.pipelines = graph::Pipelines::warm(*j.registry, r.w.td->device(), nullptr, &error);
    EXPECT_TRUE(j.pipelines) << error;
    return j;
  }
  explicit Watched(const EngineJob& j)
      : source(j.source), sink(j.sinks.front()), registry(j.registry), preset(j.preset), pipelines(j.pipelines) {}
  void expectGone() const {
    EXPECT_TRUE(source.expired()) << "the engine keeps the source";
    EXPECT_TRUE(sink.expired()) << "the engine keeps the sink";
    EXPECT_TRUE(registry.expired()) << "the engine keeps the registry";
    EXPECT_TRUE(preset.expired()) << "the engine keeps the preset";
    EXPECT_TRUE(pipelines.expired()) << "the engine keeps the pipelines";
  }
};

// A source over another whose description of one position runs `at` first.
struct HookedSource final : JobSource {
  std::shared_ptr<JobSource> rest;
  std::uint32_t pos;
  std::function<void()> at;
  HookedSource(std::shared_ptr<JobSource> r, std::uint32_t p, std::function<void()> f)
      : rest(std::move(r)), pos(p), at(std::move(f)) {}
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t p) override {
    if (p == pos) at();
    return rest->describe(s, p);
  }
};

// A job that finished, one that failed and one that was cancelled (with a description still running, which ends after the
// job has): once settled, the living engine holds nothing the job was added with and no thread of its streams. It still
// answers how the job ended, and the next job runs.
TEST(TraceLoop, AnEndedJobIsLetGo) {
  std::atomic<bool> cancelled{false}, late{false};
  Rig r(/*jitterUs=*/100, /*shuffle=*/31, /*threads=*/3);
  const auto today = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  r.gpu->start();
  struct Case {
    Failure ends;
    std::string text;
    std::function<void()> at;
  };
  const std::vector<Case> cases{
      {Failure::None, "", [] {}},
      {Failure::Instantiation, "position 2: torn", [] { throw std::runtime_error("torn"); }},
      {Failure::Cancelled, "cancelled",
       [&] {
         late = true;
         const auto until = std::chrono::steady_clock::now() + 10s;
         while (!cancelled && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
       }},
  };
  for (JobId id = 1; id <= cases.size(); ++id) {
    const Case& c = cases[id - 1];
    SCOPED_TRACE(name(c.ends));
    EngineJob j = Watched::own(r, id, 5, std::make_shared<HookedSource>(today, 2, c.at));
    const Watched w(j);
    r.engine->add(std::move(j));
    j = {};
    if (c.ends == Failure::Cancelled) {
      const auto until = std::chrono::steady_clock::now() + 10s;
      while (!late && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
      EXPECT_TRUE(late) << "position 2 was never described";
      EXPECT_EQ(r.engine->holding().streamThreads, 1u);  // uncancelled, it waits for that description
      r.engine->cancel(id);
    }
    ASSERT_TRUE(r.engine->wait(id, 10s));
    if (c.ends == Failure::Cancelled) cancelled = true;
    ASSERT_TRUE(r.engine->settle(10s));
    w.expectGone();
    const Engine::Holding h = r.engine->holding();
    EXPECT_EQ(h.jobs, 0u);
    EXPECT_EQ(h.streamThreads, 0u);
    EXPECT_EQ(h.described, 0u);
    EXPECT_EQ(r.engine->failure(id), c.ends);
    EXPECT_EQ(r.engine->failureText(id), c.text);
    EXPECT_TRUE(r.engine->wait(id, 0ms));
  }
  // Many small jobs at once: every stream's thread is joined, and each job answers for itself.
  constexpr JobId kFirst = 10, kMany = 40;
  std::vector<std::shared_ptr<TestSink>> sinks;
  for (JobId id = kFirst; id < kFirst + kMany; ++id) {
    sinks.push_back(std::make_shared<TestSink>(0, Consumer::Eager));
    r.engine->add(jobAt(r, id, Class::Master, 64, 2, 2, sinks.back()));
  }
  ASSERT_TRUE(r.engine->settle(30s));
  EXPECT_EQ(r.engine->holding().streamThreads, 0u);
  for (JobId id = kFirst; id < kFirst + kMany; ++id) {
    EXPECT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    EXPECT_EQ(sinks[id - kFirst]->committed().size(), 2u);
  }
}

// A source that takes long to destroy holds up its own job's settling alone: wait() has answered, and another job runs
// to its end on the one pool thread meanwhile. `inside`: the job is cancelled, and ends, while its source describes.
void slowSourceHoldsUpNoOtherJob(bool inside) {
  struct Flags {
    std::atomic<bool> described{false}, leave{false}, going{false}, go{false};
  };
  static const auto within = [](std::chrono::seconds bound, const std::atomic<bool>& f) {
    const auto until = std::chrono::steady_clock::now() + bound;
    while (!f && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
    return f.load();
  };
  struct Slow final : JobSource {
    std::shared_ptr<JobSource> rest;
    Flags& f;
    Slow(std::shared_ptr<JobSource> r, Flags& flags) : rest(std::move(r)), f(flags) {}
    ~Slow() override {
      f.going = true;
      within(20s, f.go);
    }
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      f.described = true;
      within(10s, f.leave);
      return rest->describe(s, pos);
    }
  };
  Flags f;
  f.leave = !inside;
  Rig r(0, 0, /*threads=*/1);
  r.gpu->start();
  EngineJob slow = jobAt(r, 1, Class::Master, 64, 2, 2, std::make_shared<TestSink>(0, Consumer::Eager));
  slow.source = std::make_shared<Slow>(std::make_shared<TodaySource>(r.g, r.canonical, r.plan), f);
  r.engine->add(std::move(slow));
  slow = {};
  if (inside) {
    EXPECT_TRUE(within(10s, f.described));
    r.engine->cancel(1);
  }
  EXPECT_TRUE(r.engine->wait(1, 10s));
  if (inside) {
    std::this_thread::sleep_for(50ms);  // time for the reaper to take the job from under the description, if it would
    EXPECT_FALSE(f.going);
    f.leave = true;
  }
  EXPECT_TRUE(within(10s, f.going)) << "the source is not let go of though its job has ended";
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  r.engine->add(jobAt(r, 2, Class::Edit, 64, 3, 2, sink));
  EXPECT_TRUE(r.engine->wait(2, 10s)) << "a job waited for another's source to be destroyed";
  EXPECT_EQ(sink->committed().size(), 3u);
  EXPECT_FALSE(r.engine->settle(20ms));
  f.go = true;
  EXPECT_TRUE(r.engine->settle(10s));
}
TEST(TraceLoop, ASlowSourceHoldsUpNoOtherJob) { slowSourceHoldsUpNoOtherJob(false); }
TEST(TraceLoop, ASlowSourceEndedInsideDescribeHoldsUpNoOtherJob) { slowSourceHoldsUpNoOtherJob(true); }

bool within(std::chrono::seconds bound, const std::function<bool()>& f) {
  const auto until = std::chrono::steady_clock::now() + bound;
  while (!f() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
  return f();
}

// A frame's data can take long to destroy, as a frame of thousands of shapes does: the job's other frames are made and
// delivered meanwhile, and the job is let go of only after it.
TEST(TraceLoop, AFrameSlowToDestroyHoldsUpNoOther) {
  struct Slow final : JobSource {
    std::shared_ptr<JobSource> rest;
    std::function<void()> atEnd;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      auto d = rest->describe(s, pos);
      if (pos) return d;
      return {new Described(*d), [f = atEnd](const Described* x) {
                f();
                delete x;
              }};
    }
  };
  std::atomic<bool> going{false}, go{false};
  Rig r(0, 0, /*threads=*/2);
  r.gpu->start();
  const auto slow = std::make_shared<Slow>();
  slow->rest = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  slow->atEnd = [&] {
    going = true;
    within(20s, [&] { return go.load(); });
  };
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob j = jobAt(r, 1, Class::Master, 64, 100, 3, sink);
  j.source = slow;
  r.engine->add(std::move(j));
  EXPECT_TRUE(r.engine->wait(1, 10s)) << "a frame waited for another's data to be destroyed";
  EXPECT_TRUE(going);
  EXPECT_EQ(sink->committed().size(), 100u);
  EXPECT_FALSE(r.engine->settle(50ms));
  EXPECT_EQ(r.engine->holding().jobs, 1u);
  go = true;
  EXPECT_TRUE(r.engine->settle(10s));
}

// An edit's tasks go before what waits to be destroyed, until more of it waits than there are threads: an edit that never
// leaves a thread free would otherwise hold all it has drawn.
TEST(TraceLoop, ABacklogToDestroyIsServedUnderAnEdit) {
  Rig r;
  r.reopen([](EngineOptions& o) { o.poolThreads = 1, o.narrowStart = false; });
  r.gpu->start();
  std::string order;  // the one pool thread's
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob j = jobAt(r, 1, Class::Edit, 64, 3, 3, sink);
  const auto second = std::make_shared<HookedSource>(j.source, 1, [&] { order += 'e'; });
  j.source = std::make_shared<HookedSource>(second, 0, [&] {
    EXPECT_TRUE(within(10s, [&] { return EngineTestPeer::queued(*r.engine).first == 2; }));
    for (int k = 0; k < 3; ++k) EngineTestPeer::queueOver(*r.engine, [&] { order += 'd'; });
  });
  r.engine->add(std::move(j));
  ASSERT_TRUE(r.engine->wait(1, 10s));
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(order, "dded");  // two of the three, the edit's next task, and the last once the edit leaves the thread free
  EXPECT_EQ(sink->committed().size(), 3u);
}

// ---- What a frame stores (S3) ---------------------------------------------------------------------------------------

graph::Value hashOf(const std::string& s) {
  return graph::Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}));
}

// A shot: position `p` shows view(p, k) at step k under overlay(p). Two positions with one name share those nodes.
using ViewOf = std::function<std::string(std::uint32_t, std::uint32_t)>;
using NameOf = std::function<std::string(std::uint32_t)>;
using StepsOf = std::function<std::uint32_t(std::uint32_t)>;
class ShotSource final : public JobSource {
 public:
  ShotSource(const Rig& r, const graph::ResolvedPreset& preset, std::uint32_t steps, std::uint32_t positions,
             const ViewOf& view, const NameOf& overlay, const NameOf& under = {}, const NameOf& surface = {})
      : ShotSource(r, preset, [steps](std::uint32_t) { return steps; }, positions, view, overlay, under, surface) {}
  // `under`: the picture is under a node of this name that reads it as a whole one (registerOver), as in a passage.
  // `surface`: every view draws a surface of this name (registerSurface), as one given by a formula.
  ShotSource(const Rig& r, const graph::ResolvedPreset& preset, const StepsOf& stepsAt, std::uint32_t positions,
             const ViewOf& view, const NameOf& overlay, const NameOf& under = {}, const NameOf& surface = {}) {
    for (std::uint32_t p = 0; p < positions; ++p) {
      const std::uint32_t steps = stepsAt(p);
      graph::GraphBuilder b(*r.w.snapshot());
      const std::array<float, 2> size{float(r.w.width), float(r.w.height)};
      const graph::NodeRef ov = b.add("engine.overlay2d", {hashOf(overlay(p)), graph::Value::f32s(size), graph::Value::f32s(std::array<float, 2>{})});
      std::vector<graph::Input> views, overlays, surfaces;
      if (surface) surfaces.push_back(graph::Input::of(b.add("check.surface", {hashOf(surface(p))})));
      for (std::uint32_t k = 0; k < steps; ++k) {
        views.push_back(
            graph::Input::of(b.add("engine.view3d", {hashOf(view(p, k)), hashOf("scene"), graph::Value::u32(k)}, {surfaces})));
        overlays.push_back(graph::Input::of(ov));
      }
      const graph::NodeRef comp =
          b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0, 0, 0}), graph::Value::f32s(size), graph::Value::u32(0)},
                {std::move(views), std::move(overlays)});
      const graph::NodeRef top = under ? b.add("check.over", {hashOf(under(p))}, {{graph::Input::of(comp)}}) : comp;
      b.picture(top);
      b.root(graph::RootKind::Output, b.add("engine.out.rgba8", {}, {{graph::Input::of(top)}}));
      auto g = std::make_shared<const graph::Graph>(graph::test::built(b.build()));
      graph::test::Planned made = graph::test::plan_of(*g, preset, r.w.r);
      EXPECT_TRUE(made.plan) << made.error;
      each_.push_back(std::make_shared<TodaySource>(
          g, std::make_shared<const graph::Canonical>(std::move(made.canonical)), made.plan));
    }
  }
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    if (onDescribe) onDescribe(pos);
    auto d = std::make_shared<Described>(*each_.at(pos)->describe(s, pos));
    if (sizedAs) d->sizedAs = sizedAs(pos);
    return d;
  }
  NameOf sizedAs;  // by position (Described::sizedAs); none: no names
  std::function<void(std::uint32_t pos)> onDescribe;

 private:
  std::vector<std::shared_ptr<TodaySource>> each_;
};
constexpr auto kMoving = [](std::uint32_t p, auto...) { return "moving " + std::to_string(p); };
constexpr auto kStill = [](std::uint32_t, auto...) { return std::string("still"); };
auto named(std::string name) {
  return [name = std::move(name)](std::uint32_t, auto...) { return name; };
}

// A node over a frame's whole picture, as a film's passage has one.
void registerOver(graph::Registry& r) {
  graph::NodeKind k;
  k.id = "check.over";
  k.stage = graph::Stage::Frame;
  k.inputs = {r.kind("engine.out.rgba8")->inputs.front()};
  k.inputs[0].other_contexts = true;
  k.params = {{"name", graph::ParamType::Hash}};
  k.output = r.kind("engine.composite")->output;
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  const auto* composite = r.implementation("engine.composite", "standin.composite");
  ASSERT_TRUE(composite);
  ASSERT_TRUE(r.add_implementation(graph::test::impl("check.over", "check.over", "", {composite->forms.main, "", {}}, graph::test::generic), &e)) << e;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    ASSERT_TRUE(r.prefer("check.over", c, {"check.over"}, &e)) << e;
}

// check.surface: what a view reads to draw a surface given by a formula, stored as engine.expr_surface is.
void registerSurface(graph::Registry& r) {
  graph::NodeKind k;
  k.id = "check.surface";
  k.stage = graph::Stage::Data;
  k.params = {{"name", graph::ParamType::Hash}};
  k.output = [](const graph::TypeArgs&) { return graph::ProductType{graph::Domain::Data, graph::Structure::Records, graph::Coverage::None, {}}; };
  k.reuse = graph::Reuse::Shared;
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  graph::Component records;
  records.name = "records";
  records.kind = gpu::SlotKind::Bytes;
  records.record_bytes = 16;
  ASSERT_TRUE(r.add_form({"check.records", {records}, "", false}, &e)) << e;
  graph::Implementation i = graph::test::impl("check.surface", "check.surface", "", {"check.records", "", {}}, graph::test::generic);
  i.exec.outputs = [](const graph::SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{256}}; };
  ASSERT_TRUE(r.add_implementation(std::move(i), &e)) << e;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    ASSERT_TRUE(r.prefer("check.surface", c, {"check.surface"}, &e)) << e;
}

// What a frame's units are charged: their own, and once, the largest of their shares of what frames use in turn.
struct Charge {
  std::uint64_t own = 0, shared = 0;
  std::uint64_t whole() const { return own + shared; }
  std::uint64_t of(std::uint32_t frames) const { return frames * own + shared; }  // so many at once
};
Charge chargeOf(const Rig& r, const graph::Instance& frame) {
  Charge out;
  std::array<std::uint64_t, 2> most{};
  for (const graph::Unit& u : frame.units) {
    out.own += r.w.td->device().frameCharge(u.reservation);
    const auto share = r.w.td->device().queueCharge(u.reservation);
    for (int k = 0; k < 2; ++k) most[k] = std::max(most[k], share[k]);
  }
  out.shared = most[0] + most[1];
  return out;
}

// The engine under the production rule, and what it was seen to do: every instance made, and every work recorded.
struct ShotRig {
  struct Made {
    JobId job = 0;
    std::uint32_t pos = 0;
    bool retry = false;
    std::uint32_t units = 0, recycled = 0;
    std::uint64_t charge = 0;
    std::string declined;  // why views declared recyclable were not recycled
    std::map<std::string, std::uint64_t> demands;  // of its views' capacities, by role
    std::vector<ir::Hash> keys;                    // of its products
    std::vector<std::string> stored;               // the implementations that made what it put into the store
    std::uint32_t kept = 0;                        // slots its frame's unit keeps for a retry
  };
  struct Asked {  // the capacities of a view as it was sized
    std::optional<std::uint64_t> nodes, store;
    bool demanded = false;  // by its own frame, not learned from another
    std::uint32_t pos = 0;
  };
  std::mutex m;
  std::vector<Made> made;
  std::map<std::string, std::uint32_t> drawn;  // works recorded, by implementation
  std::vector<Asked> asked;
  std::atomic<std::uint64_t> mostNodes{~std::uint64_t(0)};  // a view asked to hold more cannot be sized
  std::function<void(std::uint32_t pos)> onWalk;  // as an instantiation sizes the frame's first view, once it has asked for every product
  std::function<void(const std::string& id)> onRecord;  // as an implementation's work is recorded
  NameOf sizedAs;  // the names of the jobs added from here on
  std::function<void(std::uint32_t pos)> onDescribe;  // as a position of a job added from here on is described
  // As the frame's first view is sized, whether by its attempt or by the engine ahead of it, which no other record here counts.
  std::function<void(std::uint32_t pos, bool ahead)> onSize;
  static inline thread_local bool ahead = false;
  Rig r;

  static constexpr std::uint32_t kPools = 3;
  static constexpr std::uint64_t kGuess = 1 << 14;  // records of 64 bytes
  static graph::test::ExecOptions exec(ShotRig& w, bool recycle, bool larger) {
    graph::test::ExecOptions o;
    o.wrap = [&w, recycle, larger](const std::string& id, graph::Executable& x) {
      if (larger && id == "standin.abuf") {
        x.plan = [inner = x.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
          graph::Fragment f = inner(s, c);
          f.node_capacities = true;
          return f;
        };
        x.outputs = [inner = x.outputs](const graph::SizeContext& c) {
          auto out = inner(c);
          if (!c.learned[1]) out[0][4] = kGuess * 64;
          return out;
        };
        x.judge = [inner = x.judge](std::uint32_t point, std::span<const std::span<const std::byte>> words) {
          graph::Judgement j = inner(point, words);
          gpu::BumpCounterWords store;
          std::memcpy(&store, words[1].data(), sizeof store);
          if (j.fits() && store.used < kGuess / 2) j.smaller(1, store.used);
          return j;
        };
      }
      if (recycle && id == "standin.abuf")
        x.plan = [inner = x.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
          graph::Fragment f = inner(s, c);
          f.recyclable = true;
          // Its product is written whole, not a band at a time, as a recycled product must be.
          for (graph::PassTemplate& p : f.passes)
            if (p.name == "resolve") {
              p.repeat = graph::Axis::None;
              for (graph::UseTemplate& u : p.uses) u.parts = 0;
            }
          return f;
        };
      if (id == "standin.abuf")
        x.sizes = [&w, inner = x.sizes](const graph::SizeContext& c) {
          if (w.onSize && c.nodes.front()->params.back().u == 0)
            w.onSize(test::position_of(regions::FrameContext::from(c.frame)), ahead);
          if (ahead) return inner(c);
          if (w.onWalk && c.nodes.front()->params.back().u == 0)
            w.onWalk(test::position_of(regions::FrameContext::from(c.frame)));
          {
            std::lock_guard l(w.m);
            w.asked.push_back({c.learned[0], c.learned[1], c.demanded(0), test::position_of(regions::FrameContext::from(c.frame))});
          }
          if (c.learned[0].value_or(0) <= w.mostNodes) return inner(c);
          graph::Sizes s;
          s.error = "more nodes than a pool can address";
          return s;
        };
      x.record = [&w, id, inner = x.record](graph::RecordContext& c) {
        if (c.template_index == 0 && c.repetition == 0) {
          {
            std::lock_guard l(w.m);
            ++w.drawn[id];
          }
          if (w.onRecord) w.onRecord(id);
        }
        inner(c);
      };
    };
    return o;
  }
  // `recycle`: the view's product is recyclable, as the engine's recycled views are. `larger`: its first guess is far larger
  // than what the view turns out to need, which a verdict says without having it drawn again (graph::Verdict::smaller).
  explicit ShotRig(bool recycle = false, gpu::DeviceOptions device = {}, const std::function<void(EngineOptions&)>& f = {},
                   std::uint64_t maxAllocation = 0, bool larger = false)
      : r(0, 0, kPools, 0, {}, false, device, exec(*this, recycle, larger), maxAllocation) {
    r.reopen([&](EngineOptions& o) {
      o.publishAll = false;
      o.poolThreads = kPools;
      o.onInstance = [this](JobId job, std::uint32_t pos, bool retry, const graph::Instance& i) {
        Made x{job, pos, retry, std::uint32_t(i.units.size()), 0, 0, {}, {}, {}, {}, 0};
        for (const auto& [id, demand] : i.demands) x.demands[id.role] = demand;
        for (const graph::ProductAnswer& a : i.answers) x.keys.push_back(a.key);
        for (const graph::Unit& u : i.units) {
          if (u.kind == graph::Unit::Kind::Producer) x.stored.push_back(i.works[u.works.back()].implementation);
          x.recycled += u.recycling.views;
          if (u.kind == graph::Unit::Kind::Frame) x.kept += std::uint32_t(std::ranges::count_if(u.graph.slots, &gpu::SlotDecl::kept));
          x.declined += u.recycling.declined;
        }
        x.charge = chargeOf(r, i).whole();
        std::lock_guard l(m);
        made.push_back(x);
      };
      o.onLayout = [](JobId, std::uint32_t, bool begins) { ahead = begins; };
      if (f) f(o);
    });
    r.gpu->start();
  }
  std::shared_ptr<TestSink> add(JobId id, Class cls, std::uint32_t steps, std::uint32_t positions, std::uint32_t window,
                                const ViewOf& view, const NameOf& overlay, std::uint32_t side = 64,
                                std::function<void(const Output&)> during = {}, const NameOf& under = {}, const NameOf& surface = {}) {
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    if (during) sink->during(std::move(during));
    EngineJob j = jobAt(r, id, cls, side, positions, window, sink);
    const auto source = std::make_shared<ShotSource>(r, *j.preset, steps, positions, view, overlay, under, surface);
    source->sizedAs = sizedAs;
    source->onDescribe = onDescribe;
    j.source = source;
    r.engine->add(std::move(j));
    return sink;
  }
  // What the job put into the store, by the implementation that made it.
  std::map<std::string, std::uint32_t> stored(JobId id) {
    std::map<std::string, std::uint32_t> out;
    for (const Made& x : of(id))
      for (const std::string& i : x.stored) ++out[i];
    return out;
  }
  void delivered(JobId id, const TestSink& sink, std::uint32_t positions) {
    ASSERT_TRUE(r.engine->wait(id, 30s));
    EXPECT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    const std::vector<std::uint32_t> got = sink.committed();
    ASSERT_EQ(got.size(), positions);
    for (std::uint32_t k = 0; k < positions; ++k) EXPECT_EQ(got[k], k);
    ASSERT_TRUE(r.engine->settle(10s));
  }
  std::vector<Made> of(JobId id) {
    std::lock_guard l(m);
    std::vector<Made> out;
    std::ranges::copy_if(made, std::back_inserter(out), [&](const Made& x) { return x.job == id; });
    return out;
  }
  std::uint32_t draws(const std::string& id) {
    std::lock_guard l(m);
    return drawn[id];
  }
  // A job of its own whose only frame overflows once: the table learns what its retry then asked for, given back.
  std::map<std::string, std::uint64_t> teach(std::uint32_t steps = 4) {
    std::atomic<bool> forced{false};
    r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      Decision d;
      d.overflow = !forced.exchange(true);
      d.scale = 64;
      return d;
    };
    const auto first = [](std::uint32_t, auto...) { return std::string("first"); };
    const auto sink = add(kTeach, Class::Master, steps, 1, 1, first, first);
    delivered(kTeach, *sink, 1);
    r.gpu->decide = nullptr;
    return of(kTeach).back().demands;
  }
  static constexpr JobId kTeach = 9;
};

// What one frame of four views takes of the frame budget on a new engine.
std::uint64_t lightFrame() {
  ShotRig w;
  const auto sink = w.add(1, Class::Master, 4, 1, 1, kMoving, kStill);
  w.delivered(1, *sink, 1);
  return w.of(1).back().charge;
}

// Once warm, a shot of frames that all differ asks the device for nothing and gives nothing back: what a frame needs,
// the frames before it gave back. The same holds for the next shot of its kind, from its first frame. Counted: device
// allocations, the frame pool's chunks among them, and the textures placed in them. Each frame is one unit, so its views
// share one set of scratch.
void steadyShotAllocatesNothing(bool recycle, std::uint64_t derived) {
  constexpr std::uint32_t kWarm = 24, kPositions = 72, kWindow = 3, kSteps = 4;
  struct Count {
    std::uint64_t made = 0, freed = 0, chunks = 0, chunksFreed = 0, textures = 0;
    bool operator==(const Count&) const = default;
  };
  gpu::DeviceOptions device;
  device.budgets.derived = derived;
  ShotRig w(recycle, device);
  gpu::trace::TraceDevice& td = *w.r.w.td;
  std::vector<Count> at;  // by position, of both jobs in turn
  const auto count = [&](const Output&) {
    const std::uint64_t made = td.allocationsMade();
    const gpu::trace::TraceDevice::FramePool pool = td.framePool();
    at.push_back({made, made - td.liveAllocations(), pool.made, pool.freed, td.textures().made});
  };
  // While it warms up, the GPU is as far behind as the window lets it be, so the pool meets its largest demand there.
  w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    if (segs.front().job == 1 && segs.front().pos < kWarm / 2) std::this_thread::sleep_for(2ms);
    return Decision{};
  };
  for (const JobId job : {JobId(1), JobId(2)}) {
    const ViewOf view = [job](std::uint32_t p, std::uint32_t) { return std::to_string(job) + " moving " + std::to_string(p); };
    const auto sink = w.add(job, Class::Master, kSteps, kPositions, kWindow, view, kStill, 64, count);
    w.delivered(job, *sink, kPositions);
  }
  ASSERT_EQ(at.size(), 2 * kPositions);
  const auto print = [&](const char* what, const Count& a, const Count& b) {
    std::printf("[trace] SteadyShot recycle %d derived %llu, %s: allocations %llu freed %llu, of them pool chunks %llu "
                "freed %llu; textures placed %llu\n",
                int(recycle), (unsigned long long)derived, what, (unsigned long long)(b.made - a.made),
                (unsigned long long)(b.freed - a.freed), (unsigned long long)(b.chunks - a.chunks),
                (unsigned long long)(b.chunksFreed - a.chunksFreed), (unsigned long long)(b.textures - a.textures));
  };
  print("warm-up", {}, at[kWarm]);
  print("between frames", at[kWarm], at[kPositions - 1]);
  print("between jobs", at[kPositions - 1], at[kPositions]);
  print("the second job", at[kPositions], at.back());
  EXPECT_EQ(at[kPositions - 1], at[kWarm]) << "between frames";
  EXPECT_EQ(at[kPositions], at[kPositions - 1]) << "between jobs";
  EXPECT_EQ(at.back(), at[kPositions]) << "in the second job";
  for (const JobId job : {JobId(1), JobId(2)})
    for (const ShotRig::Made& x : w.of(job)) {
      if (job == 1 && x.pos < kWarm) continue;
      EXPECT_EQ(x.units, 1u) << "job " << job << " position " << x.pos;
      EXPECT_EQ(x.recycled, recycle ? kSteps : 0) << "job " << job << " position " << x.pos << ": " << x.declined;
      EXPECT_FALSE(x.retry);
    }
}
TEST(TraceLoop, ASteadyShotAllocatesNothing) { steadyShotAllocatesNothing(false, 0); }
TEST(TraceLoop, ASteadyShotOfRecycledViewsAllocatesNothing) { steadyShotAllocatesNothing(true, 0); }
TEST(TraceLoop, ASteadyShotAllocatesNothingUnderASmallStore) { steadyShotAllocatesNothing(false, 4 << 20); }

// Two still views are stored larger than they have to be, beside one that each frame has to itself and doesn't store: the two
// stay as they are, room or not. Then a third comes that every later frame wants too. Where there is room for all, each is drawn once, and no frame twice. Where there is not, the two that would give it are made again, once
// each, at the size they need, and the third stays: made anew for every frame it would cost more than both.
TEST(TraceLoop, ProductsLargerThanTheyHaveToBeMakeRoom) {
  constexpr std::uint32_t kPositions = 32, kThird = 8, kSettled = 20;
  std::uint64_t two = 0;  // what the store holds before the third comes
  for (const bool room : {true, false}) {
    SCOPED_TRACE(room ? "room for all" : "room for the two");
    gpu::DeviceOptions device;
    device.budgets.derived = room ? 1 << 26 : two;
    ShotRig w(false, device, {}, 0, true);
    w.r.gpu->decide = [](const std::vector<SubmittedSegment>&) {
      Decision d;
      d.used = 100, d.held = std::uint32_t(ShotRig::kGuess);
      return d;
    };
    const ViewOf view = [](std::uint32_t p, std::uint32_t k) {
      return k < 2 ? "still " + std::to_string(k) : p < kThird ? "moving " + std::to_string(p) : std::string("third");
    };
    std::uint32_t settled = 0, before = 0;
    const auto sink = w.add(1, Class::Master, 3, kPositions, 3, view, kMoving, 64, [&](const Output& o) {
      if (o.position == kThird - 3 && room) two = w.r.w.td->device().derivedBudget().used();
      if (o.position == kThird - 4) before = w.stored(1)["standin.abuf"];  // no frame has walked that wants the third
      if (o.position == kSettled) settled = w.draws("standin.abuf");
    });
    w.delivered(1, *sink, kPositions);
    for (const ShotRig::Made& x : w.of(1)) EXPECT_FALSE(x.retry);
    std::printf("[trace] larger products, %s: %u views drawn, %u of them by position %u\n", room ? "room" : "no room", w.draws("standin.abuf"), settled, kSettled);
    EXPECT_EQ(before, 2u);
    EXPECT_EQ(w.draws("standin.abuf"), settled) << "a view is made anew in every frame";
    if (room) EXPECT_LE(settled, kThird + 4);  // the third may be drawn before anybody else is known to want it
    const std::uint32_t stored = w.stored(1)["standin.abuf"];  // by each instance, and a frame may have been instantiated twice
    if (room) EXPECT_EQ(stored, 3u);
    else EXPECT_GE(stored, 5u);
  }
}

// Two scenes of one engine: the heavy one's first frame is drawn twice, and nothing of its sizes reaches the other. An edit
// of it, which has the name and no product of its own, starts from what was learned before the edit. When the need has
// fallen, the scene shrinks once four jobs have not had it.
TEST(TraceLoop, ASceneIsSizedForItselfAlone) {
  ShotRig w;
  const auto job = [](ShotRig& on, JobId id, const std::string& scene) {
    on.sizedAs = named(scene);
    const auto frame = [id](std::uint32_t p, auto...) { return "job " + std::to_string(id) + " frame " + std::to_string(p); };
    const auto sink = on.add(id, Class::Master, 4, 2, 1, frame, frame);
    on.delivered(id, *sink, 2);
    on.r.engine->requestEnded();
    return on.of(id);
  };
  ShotRig alone;
  const std::uint64_t light = job(alone, 1, "light").back().charge;
  std::atomic<bool> forced{false};
  w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
    Decision d;
    d.overflow = !forced.exchange(true);
    d.scale = 64;
    return d;
  };
  const std::vector<ShotRig::Made> first = job(w, 1, "heavy");
  ASSERT_EQ(first.size(), 3u) << "one frame drawn twice";
  const std::uint64_t heavy = first.back().charge;
  ASSERT_GT(heavy, light);
  for (const ShotRig::Made& x : job(w, 2, "light")) EXPECT_EQ(x.charge, light);
  for (const JobId id : {3, 4, 5, 6}) {
    const std::vector<ShotRig::Made> edit = job(w, id, "heavy");
    EXPECT_EQ(edit.size(), 2u) << "job " << id << " drew a frame twice";
    EXPECT_EQ(edit.front().charge, heavy) << "job " << id;
  }
  for (const ShotRig::Made& x : job(w, 7, "heavy")) EXPECT_EQ(x.charge, light);
  for (const ShotRig::Made& x : job(w, 8, "light")) EXPECT_EQ(x.charge, light);
}

// A film: a heavy shot, a passage to a light one, the light one, and the heavy one again, whose frames of another place are
// sized as the first ones were. Only the first frame of the heavy shot and of the light one is drawn twice, and none of the
// passage, which starts from the size of the heavy shot before it. The light frames take the
// memory they take in a film of that shot alone, where a film whose shots have no names gives them the heavy one's; and
// every frame's products are the same either way.
TEST(TraceLoop, AShotIsSizedForItselfInsideAFilm) {
  constexpr std::uint32_t kEach = 8;
  static constexpr std::array<const char*, 4> kFilm{"heavy", "heavy\nlight", "light", "heavy"};
  const auto run = [&](std::vector<std::string> shots, bool told) {
    auto w = std::make_unique<ShotRig>();
    const std::uint32_t positions = std::uint32_t(shots.size()) * kEach;
    w->r.gpu->decide = [&w = *w, shots](const std::vector<SubmittedSegment>& segs) {
      const std::uint32_t pos = segs.front().pos;
      Decision d;
      d.used = shots[pos / kEach] == "light" ? 100'000 : 400'000;
      std::lock_guard l(w.m);
      for (const ShotRig::Asked& a : w.asked)
        if (a.pos == pos) d.held = std::uint32_t(std::min(a.nodes.value_or(1024), a.store.value_or(1024)));
      return d;
    };
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w->r, 1, Class::Master, 64, positions, 12, sink);
    const auto source = std::make_shared<ShotSource>(w->r, *j.preset, 4, positions, kMoving, kMoving);
    if (told) source->sizedAs = [shots](std::uint32_t p) { return shots[p / kEach]; };
    j.source = source;
    for (std::uint32_t p = kEach; p < positions; p += kEach) j.spec.streams[0].starts.push_back(p);
    w->r.engine->add(std::move(j));
    w->delivered(1, *sink, positions);
    return w;
  };
  const auto by_position = [](ShotRig& w) {
    std::map<std::uint32_t, ShotRig::Made> out;  // the last instance of each
    for (const ShotRig::Made& x : w.of(1)) out[x.pos] = x;
    return out;
  };
  const std::uint64_t light = by_position(*run({"light"}, true)).at(kEach - 1).charge;
  const auto told = run({kFilm.begin(), kFilm.end()}, true), untold = run({kFilm.begin(), kFilm.end()}, false);
  std::vector<std::uint32_t> redrawn;
  for (const ShotRig::Made& x : told->of(1))
    if (x.retry) redrawn.push_back(x.pos);
  std::ranges::sort(redrawn);
  EXPECT_EQ(redrawn, (std::vector<std::uint32_t>{0, 2 * kEach}));
  const auto own = by_position(*told), shared = by_position(*untold);
  std::printf("[trace] a light frame after a heavy shot: %llu bytes of the frame budget, %llu alone, %llu where sizes have no name\n",
              (unsigned long long)own.at(3 * kEach - 1).charge, (unsigned long long)light, (unsigned long long)shared.at(3 * kEach - 1).charge);
  for (std::uint32_t p = 2 * kEach + 1; p < 3 * kEach; ++p) {
    EXPECT_EQ(own.at(p).charge, light) << p;
    EXPECT_GT(shared.at(p).charge, light) << p;
  }
  for (std::uint32_t p = 3 * kEach; p < 4 * kEach; ++p) EXPECT_EQ(own.at(p).charge, own.at(kEach - 1).charge) << p;
  for (const auto& [p, x] : own) EXPECT_EQ(x.keys, shared.at(p).keys) << p;
}

// A request whose frame needs more than the frame budget ends by name, and the scene's next one does not start from that.
TEST(TraceLoop, AJobThatAskedForTooMuchTeachesNothing) {
  gpu::DeviceOptions device;
  device.budgets.frame = 2 * lightFrame();
  ShotRig w(false, device);
  std::atomic<bool> forced{false};
  w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
    Decision d;
    d.overflow = !forced.exchange(true);
    d.scale = 1 << 14;  // more for one view than the whole budget
    return d;
  };
  w.add(1, Class::Master, 4, 1, 1, kMoving, kStill);
  ASSERT_TRUE(w.r.engine->wait(1, 30s));
  EXPECT_EQ(w.r.engine->failure(1), Failure::Impossible) << w.r.engine->failureText(1);
  ASSERT_TRUE(w.r.engine->settle(10s));
  w.asked.clear();
  const auto sink = w.add(2, Class::Master, 4, 1, 1, named("again"), named("again"));
  w.delivered(2, *sink, 1);
  EXPECT_FALSE(w.asked.front().nodes);
}

// Sizes of an earlier job that no frame of this device can have keep no later one from being drawn as on a new engine.
TEST(TraceLoop, NoSizeLearnedBeforeKeepsAJobFromBeingDrawn) {
  const std::uint64_t light = lightFrame();
  gpu::DeviceOptions device;
  device.budgets.frame = 2 * light;
  ShotRig w(false, device);
  for (const char* role : {"nodes", "store"})
    EngineTestPeer::learn(*w.r.engine, "", 1, {"engine.view3d", "standin.abuf", role, w.r.w.preset({}, 1).key}, 2 * light);
  for (const JobId id : {2, 3, 4, 5, 6}) {
    w.asked.clear();
    const auto own = named("job " + std::to_string(id));
    const auto sink = w.add(id, Class::Master, 4, 1, 1, own, own);
    w.delivered(id, *sink, 1);
    EXPECT_EQ(w.of(id).back().charge, light) << "job " << id;
    if (id < 6) EXPECT_GT(w.asked.front().nodes.value_or(0), 0u) << "the size learned before was not asked for first";
    else EXPECT_FALSE(w.asked.front().nodes) << "and it was not forgotten";
  }
}

// The charge of one frame of eight views, by what it stores: every view published (a unit each, with scratch of its own),
// every view kept, and every view kept in one slot in turn.
TEST(TraceLoop, AFrameOfItsOwnIsOneUnit) {
  constexpr std::uint32_t kSteps = 8;
  for (const std::uint32_t side : {64u, 256u}) {
    std::map<std::string, ShotRig::Made> by;
    for (const auto& [name, publish, recycle] :
         {std::tuple{"published", true, false}, std::tuple{"kept", false, false}, std::tuple{"recycled", false, true}}) {
      gpu::DeviceOptions device;
      device.queueMemory = false;  // the units' scratch in one chunk is less than either
      ShotRig w(recycle, device, [publish = publish](EngineOptions& o) { o.publishAll = publish; });
      const auto sink = w.add(1, Class::Master, kSteps, 1, 1, kMoving, kStill, side);
      w.delivered(1, *sink, 1);
      ASSERT_EQ(w.of(1).size(), 1u);
      by[name] = w.of(1).front();
      std::printf("[trace] a frame of %u views at %u, %s: %u units, %llu bytes of the frame budget\n", kSteps, side, name,
                  by[name].units, (unsigned long long)by[name].charge);
    }
    EXPECT_GT(by["published"].units, kSteps);
    EXPECT_EQ(by["kept"].units, 1u);
    EXPECT_EQ(by["recycled"].units, 1u);
    EXPECT_EQ(by["recycled"].recycled, kSteps) << by["recycled"].declined;
    EXPECT_LT(by["recycled"].charge, by["published"].charge);
  }
}

// The units of a frame use one chunk of the queue's memory, whatever each would ask for by itself: a frame of nine is drawn in
// a budget of just what they hold together, with none of its products made in it to save room.
TEST(TraceLoop, TheUnitsOfAFrameUseOneChunk) {
  const auto drawn = [](std::uint32_t side, std::uint64_t budget) {
    gpu::DeviceOptions device;
    device.queueMemory = true;
    if (budget) device.budgets.frame = budget;
    ShotRig w(false, device, [](EngineOptions& o) { o.publishAll = true; });
    std::set<std::uint64_t> chunks, asked;
    std::uint64_t most = 0;
    std::atomic<bool> sampled{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      if (!sampled.exchange(true)) {
        for (const auto& [id, f] : EngineTestPeer::frames(*w.r.engine))
          for (const auto& q : f->queued())
            if (q.chunk) chunks.insert(q.chunk), asked.insert(q.bytes);
        most = w.r.w.td->device().frameBudget().used();
      }
      return Decision{};
    };
    const auto sink = w.add(1, Class::Master, 8, 1, 1, kMoving, kStill, side);
    w.delivered(1, *sink, 1);
    EXPECT_GE(w.of(1).back().units, 9u);
    EXPECT_LE(chunks.size(), 2u) << "of bytes and of textures";
    EXPECT_LE(asked.size(), 2u) << "units that ask for less than the others: admitted first, their chunk would not serve those";
    EXPECT_FALSE(chunks.empty());
    return most;
  };
  for (const std::uint32_t side : {64u, 256u, 512u}) {
    const std::uint64_t together = drawn(side, 0);
    EXPECT_EQ(drawn(side, together), together);
  }
}

// A sheet's frames, each of which draws what no other does, leave nothing in the store.
TEST(TraceLoop, AnEditOfSeveralFramesKeepsWhatNoOtherWants) {
  ShotRig w;
  const auto sheet = w.add(1, Class::Edit, 1, 4, 4, kMoving, kMoving);
  w.delivered(1, *sheet, 4);
  EXPECT_EQ(w.r.w.td->device().derivedBudget().used(), 0u);
}

// Two edits of one frame that change only its overlay: the second draws no view.
TEST(TraceLoop, AnEditReadsTheViewsOfTheOneBefore) {
  constexpr std::uint32_t kSteps = 4;
  ShotRig w;
  const auto first = w.add(1, Class::Edit, kSteps, 1, 1, kStill, named("overlay 1"));
  w.delivered(1, *first, 1);
  EXPECT_EQ(w.draws("standin.abuf"), kSteps);
  const auto second = w.add(2, Class::Edit, kSteps, 1, 1, kStill, named("overlay 2"));
  w.delivered(2, *second, 1);
  EXPECT_EQ(w.draws("standin.abuf"), kSteps) << "the second edit drew a view the first had stored";
  const auto master = w.add(3, Class::Master, kSteps, 1, 1, kStill, named("overlay 3"));
  w.delivered(3, *master, 1);
  EXPECT_EQ(w.draws("standin.abuf"), kSteps) << "a master drew a view an edit had stored";
}

// A run of equal frames: the first stores what it draws, since the next has said by then that it wants it, and the rest read
// it. In a window of one nobody has, so the first may keep it and the second stores it.
TEST(TraceLoop, AHeldRunDrawsItsSharedProductsOnce) {
  for (const std::uint32_t window : {1u, 3u}) {
    SCOPED_TRACE("window " + std::to_string(window));
    ShotRig w;
    const auto sink = w.add(1, Class::Master, 1, 12, window, kStill, kStill);
    w.delivered(1, *sink, 12);
    EXPECT_LE(w.draws("standin.abuf"), window == 1 ? 2u : 1u);
    const Engine::KeptAsks asks = w.r.engine->keptAsks(1);
    std::printf("[trace] HeldRun window %u: view drawn %u; kept products asked for again: %llu while their "
                "keeper was live, %llu after\n",
                window, w.draws("standin.abuf"), (unsigned long long)asks.live,
                (unsigned long long)asks.gone);
    // The keeper has committed by then, but the engine may not have let its description go yet: either count.
    if (window == 1) EXPECT_GT(asks.live + asks.gone, 0u);
  }
}

// A picture that stands still under a passage is stored, and nothing of what lies under it alone: whoever finds the
// picture reads no view. One view under pictures that differ is stored as ever, and so is every product of a lone picture.
// One position at a time: a second one described while the first asks may have it keep the picture and store the view.
TEST(TraceLoop, WhatLiesUnderAStoredPictureIsNot) {
  constexpr std::uint32_t kPositions = 12;
  const auto run = [&](Class cls, std::uint32_t positions, const NameOf& overlay, bool passage) {
    ShotRig w;
    registerOver(w.r.w.r);
    const auto sink = w.add(1, cls, 1, positions, 1, kStill, overlay, 64, {}, passage ? NameOf(kMoving) : NameOf{});
    w.delivered(1, *sink, positions);
    EXPECT_LE(w.draws("standin.abuf"), 2u);
    const auto stored = w.stored(1);
    std::printf("[trace] a %s of %u, %s overlay%s: stored", cls == Class::Master ? "master" : "edit", positions, overlay(0).c_str(), passage ? ", under a passage" : "");
    for (const auto& [id, n] : stored) std::printf(" %s %u", id.c_str(), n);
    std::printf("\n");
    return stored;
  };
  using Stored = std::map<std::string, std::uint32_t>;
  EXPECT_EQ(run(Class::Master, kPositions, kStill, true), (Stored{{"standin.composite", 1}}));
  EXPECT_EQ(run(Class::Master, kPositions, kMoving, true), (Stored{{"standin.abuf", 1}}));
  EXPECT_EQ(run(Class::Edit, 1, kStill, true), (Stored{{"standin.abuf", 1}, {"standin.composite", 1}, {"standin.tier0", 1}}));
  EXPECT_EQ(run(Class::Master, kPositions, kStill, false), (Stored{{"standin.abuf", 1}, {"standin.tier0", 1}}));
}

// The same rule without a passage: a surface under one view that stands still is not stored beside it, since whoever wants
// the surface finds the view. Under a camera that moves it is stored once and every view reads it.
TEST(TraceLoop, ASurfaceUnderAStoredViewIsNot) {
  constexpr std::uint32_t kPositions = 12;
  using Stored = std::map<std::string, std::uint32_t>;
  for (const bool still : {true, false}) {
    ShotRig w;
    registerSurface(w.r.w.r);
    const auto sink = w.add(1, Class::Master, 1, kPositions, 1, still ? ViewOf(kStill) : ViewOf(kMoving), kMoving, 64, {}, {}, named("surface"));
    w.delivered(1, *sink, kPositions);
    EXPECT_EQ(w.stored(1), (still ? Stored{{"standin.abuf", 1}} : Stored{{"check.surface", 1}})) << (still ? "still" : "moving");
    EXPECT_LE(w.draws("check.surface"), 2u);
    if (still) EXPECT_LE(w.draws("standin.abuf"), 2u);
    else EXPECT_EQ(w.draws("standin.abuf"), kPositions);
  }
}

// Under a passage's stored picture the view is not stored, and what lies under that view alone isn't either.
TEST(TraceLoop, ASurfaceUnderAViewUnderAStoredPictureIsNotStored) {
  constexpr std::uint32_t kPositions = 12;
  ShotRig w;
  registerOver(w.r.w.r);
  registerSurface(w.r.w.r);
  const auto sink = w.add(1, Class::Master, 1, kPositions, 1, kStill, kStill, 64, {}, kMoving, named("surface"));
  w.delivered(1, *sink, kPositions);
  EXPECT_EQ(w.stored(1), (std::map<std::string, std::uint32_t>{{"standin.composite", 1}}));
}

// A shot drawn again after its camera was edited: the surface was last kept under another view, so now it is stored, and a
// further camera's views read it.
TEST(TraceLoop, ASurfaceIsStoredWhenTheViewOverItIsEdited) {
  constexpr std::uint32_t kPositions = 12;
  using Stored = std::map<std::string, std::uint32_t>;
  ShotRig w;
  registerSurface(w.r.w.r);
  std::uint32_t drawn = 0;
  for (JobId job = 1; job <= 3; ++job) {
    const std::string of = std::to_string(job) + " ";
    const auto sink = w.add(job, Class::Master, 1, kPositions, 1, named("camera " + of), [&](std::uint32_t p) { return of + kMoving(p); }, 64, {}, {}, named("surface"));
    w.delivered(job, *sink, kPositions);
    EXPECT_EQ(w.stored(job), (job == 2 ? Stored{{"check.surface", 1}, {"standin.abuf", 1}} : Stored{{"standin.abuf", 1}})) << "camera " << job;
    if (job == 2) drawn = w.draws("check.surface");
  }
  EXPECT_EQ(w.draws("check.surface"), drawn) << "the third camera's views evaluated it anew";
}

// Nor where a position publishes the view though a later one had begun to, whose claim it takes over.
TEST(TraceLoop, ASurfaceUnderAViewTakenOverIsNotStored) {
  constexpr std::uint32_t kPositions = 12;
  std::uint64_t takeovers = 0;
  for (std::uint64_t seed = 1; seed <= 40; ++seed) {
    ShotRig w(false, {}, [&](EngineOptions& o) { o.shuffleSeed = seed; });
    registerSurface(w.r.w.r);
    const auto sink = w.add(1, Class::Master, 1, kPositions, 6, kStill, kMoving, 64, {}, {}, named("surface"));
    w.delivered(1, *sink, kPositions);
    EXPECT_FALSE(w.stored(1).contains("check.surface")) << "seed " << seed;
    w.r.engine->read([&](const Core& c) { takeovers += counters(c).takeovers; });
  }
  std::printf("[trace] claims taken over: %llu\n", (unsigned long long)takeovers);
}

// A view that comes back past the window, with more keys kept in between than the engine's shortest memory of them: kept
// once, published at its second sight, read from then on. (One position past it: the frames of the window ahead of the
// second sight may be made before it, and the memory holds two windows.)
TEST(TraceLoop, AViewThatComesBackIsPublishedAtItsSecondSight) {
  constexpr std::uint32_t kSteps = 8, kWindow = 10, kApart = 11, kPositions = 3 * kApart + 1;
  static_assert((kApart - 1) * kSteps > 64);
  // Late: the descriptions take longer than the frames, so few of the window are described at a time.
  for (const auto late : {0us, 3000us}) {
    ShotRig w;
    w.onDescribe = [&](std::uint32_t) { std::this_thread::sleep_for(late); };
    const ViewOf view = [](std::uint32_t p, std::uint32_t) { return p % kApart ? "moving " + std::to_string(p) : "held"; };
    const auto sink = w.add(1, Class::Master, kSteps, kPositions, kWindow, view, kStill);
    w.delivered(1, *sink, kPositions);
    const std::uint32_t moving = kPositions - 1 - kPositions / kApart;
    EXPECT_EQ(w.draws("standin.abuf"), (moving + 2) * kSteps) << "a description takes " << late.count() << " us more";
  }
}

// A store too small for one frame's views: an edit stores what fits and keeps the rest. With everything published, the
// frame can never be made, and its job fails by name.
TEST(TraceLoop, AnEditKeepsWhatTheStoreCannotHoldForOneFrame) {
  constexpr std::uint32_t kSteps = 4;
  std::uint64_t all = 0;
  {
    ShotRig w;
    const auto sink = w.add(1, Class::Edit, kSteps, 1, 1, kStill, kStill);
    w.delivered(1, *sink, 1);
    all = w.r.w.td->device().derivedBudget().used();
  }
  ASSERT_GT(all, 0u);
  gpu::DeviceOptions device;
  device.budgets.derived = all * 5 / 8;
  {
    ShotRig w(false, device, [](EngineOptions& o) { o.publishAll = true; });
    w.add(1, Class::Edit, kSteps, 1, 1, kStill, kStill);
    ASSERT_TRUE(w.r.engine->wait(1, 30s));
    EXPECT_EQ(w.r.engine->failure(1), Failure::Impossible);
    EXPECT_NE(w.r.engine->failureText(1).find("exceeds the derived root limit"), std::string::npos)
        << w.r.engine->failureText(1);
  }
  ShotRig w(false, device);
  const auto first = w.add(1, Class::Edit, kSteps, 1, 1, kStill, named("overlay 1"));
  w.delivered(1, *first, 1);
  EXPECT_EQ(w.draws("standin.abuf"), kSteps);
  const auto second = w.add(2, Class::Edit, kSteps, 1, 1, kStill, named("overlay 2"));
  w.delivered(2, *second, 1);
  std::printf("[trace] an edit of %u views over a store of %llu of the %llu bytes it would fill: the second drew %u\n",
              kSteps, (unsigned long long)device.budgets.derived, (unsigned long long)all,
              w.draws("standin.abuf") - kSteps);
  EXPECT_LT(w.draws("standin.abuf"), 2 * kSteps) << "the second edit read nothing of what fitted";
}

// Views whose stored part is large and whose scratch is small, under a frame budget that can hold them only in the store.
// The first position's first try is small enough to keep them; its overflow makes the retry outgrow the budget, and the
// cold attempt after it, which knows the size, publishes. So do the later positions, at once.
TEST(TraceLoop, AFrameTooLargeForWhatItKeepsIsPublished) {
  constexpr std::uint32_t kSteps = 4, kPositions = 3;
  const auto run = [&](ShotRig& w) {
    std::atomic<bool> forced{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      d.overflow = segs.front().job == 1 && !forced.exchange(true);
      d.scale = 64;
      return d;
    };
    const auto sink = w.add(1, Class::Master, kSteps, kPositions, 1, kMoving, kStill);
    w.delivered(1, *sink, kPositions);
    for (const ShotRig::Made& x : w.of(1))
      std::printf("[trace] TooLarge position %u%s: %u units, %llu bytes\n", x.pos, x.retry ? " retried" : "", x.units,
                  (unsigned long long)x.charge);
  };
  ShotRig roomy(false, {}, [](EngineOptions& o) { o.capacityMargin = 0; });  // the least a kept frame needs
  run(roomy);
  ShotRig all(false, {}, [](EngineOptions& o) { o.publishAll = true; });
  run(all);
  const std::uint64_t kept = roomy.of(1).back().charge, published = all.of(1).back().charge;
  ASSERT_LT(published, kept);
  // The budget holds the kept frame, but the device allocates no chunk that large at once.
  {
    ShotRig w(false, {}, {}, /*maxAllocation=*/kept / 2);
    run(w);
    EXPECT_EQ(w.of(1).front().units, 1u);
    EXPECT_GT(w.of(1).back().units, 1u);
  }
  // An edit reserve held only while an edit is live: a frame that fits once the edit has ended waits for that, and is
  // neither rebuilt nor failed.
  {
    gpu::DeviceOptions device;
    device.budgets.frame = kept + (1 << 19);
    std::atomic<bool> editLive{false}, metEdit{false};
    ShotRig w(false, device, [&](EngineOptions& o) {
      o.core.reserveForm = ReserveForm::WhileLive;
      o.core.reserveBytes = 1 << 20;
      o.onInstance = [&, seen = o.onInstance](JobId job, std::uint32_t pos, bool retry, const graph::Instance& x) {
        seen(job, pos, retry, x);
        const std::uint64_t charge = chargeOf(w.r, x).whole();
        if (job == 1 && charge + (1 << 20) > device.budgets.frame && editLive) metEdit = true;
      };
    });
    const auto until = std::chrono::steady_clock::now() + 10s;
    const auto edit = w.add(2, Class::Edit, 1, 1, 1, named("the edit's"), named("the edit's"), 64, [&](const Output&) {
      editLive = true;
      while (!metEdit && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
      std::this_thread::sleep_for(5ms);  // the frame's admission meets the reserve
      editLive = false;
    });
    while (!editLive && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(100us);
    run(w);
    EXPECT_TRUE(metEdit) << "no frame too large for the reserve was made while the edit was live";
    EXPECT_EQ(w.of(1).back().units, 1u);
    EXPECT_EQ(w.r.engine->failure(2), Failure::None);
  }
  for (const std::uint64_t reserve : {std::uint64_t(0), std::uint64_t(1) << 20}) {
    SCOPED_TRACE("edit reserve " + std::to_string(reserve));
    // Under a reserve the budget alone would hold the kept frame, and what a master can get of it would not.
    gpu::DeviceOptions device;
    device.budgets.frame = reserve ? kept + reserve / 2 : (kept + published) / 2;
    ShotRig tight(false, device, [&](EngineOptions& o) {
      if (!reserve) return;
      o.core.reserveForm = ReserveForm::Standing;
      o.core.reserveBytes = reserve;
    });
    run(tight);
    const std::vector<ShotRig::Made> made = tight.of(1);
    EXPECT_EQ(made.front().units, 1u) << "the first try is small enough to keep";
    EXPECT_GT(made.back().units, 1u) << "a later position kept what its frame cannot hold";
  }
}

// A frame too large for what it keeps is made again with everything published, in the same task. Between its two walks an
// edit takes over a product the first one published, is cancelled and is gone, and the product's claim with it: the
// second walk goes on without it, and the frame is made anew.
TEST(TraceLoop, AProductTakenAndGoneBetweenTwoWalks) {
  constexpr std::uint32_t kSteps = 4;
  // A job's overflow teaches the sizes a kept frame is too large at.
  const std::uint64_t kept = [&] {
    ShotRig w(false, {}, [](EngineOptions& o) { o.capacityMargin = 0; });
    w.teach(kSteps);
    return w.of(ShotRig::kTeach).back().charge;
  }();
  std::atomic<std::uint32_t> walks{0};
  std::atomic<bool> watched{false}, taken{false}, cancelled{false}, gone{false};
  const auto until = [](const std::function<bool()>& f) {
    const auto end = std::chrono::steady_clock::now() + 10s;
    while (!f() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(100us);
    return f();
  };
  ShotRig w(false, {}, [&](EngineOptions& o) {
    o.hostProducts = false;  // so that what it publishes shows in its units
    o.onInstance = [&, seen = o.onInstance](JobId job, std::uint32_t pos, bool retry, const graph::Instance& x) {
      seen(job, pos, retry, x);
      if (job != 2) return;
      taken = true;
      until([&] { return cancelled.load(); });
    };
  }, /*maxAllocation=*/kept / 2);
  const auto claims = [&] {
    std::size_t n = 0;
    w.r.engine->read([&](const Core& c) { n = c.claims().size(); });
    return n;
  };
  w.onWalk = [&](std::uint32_t) {  // a walk sizes its views once it has asked for every product
    if (watched && !walks++) until([&] { return gone.load(); });
  };
  const auto sight = w.add(8, Class::Master, 1, 1, 1, named("shared"), named("sight"));
  w.delivered(8, *sight, 1);  // it keeps the view, which the next to ask for publishes
  w.teach(kSteps);
  watched = true;
  const auto sink = w.add(1, Class::Master, kSteps, 1, 1,
                          [](std::uint32_t, std::uint32_t k) { return std::string(k ? "the master's" : "shared"); },
                          named("the master's"));
  ASSERT_TRUE(until([&] { return walks == 1; }));
  const std::size_t before = claims();
  w.add(2, Class::Edit, 1, 1, 1, named("shared"), named("the edit's"));
  EXPECT_TRUE(until([&] { return taken.load(); })) << "the edit did not take the view over";
  w.r.engine->cancel(2);
  EXPECT_TRUE(until([&] { return w.r.engine->failure(2) == Failure::Cancelled; }));
  cancelled = true;
  EXPECT_TRUE(until([&] { return claims() == before - 1; })) << "the taken view's claim has not left";
  gone = true;
  w.delivered(1, *sink, 1);
  EXPECT_EQ(w.of(2).size(), 1u);
  EXPECT_GT(w.of(1).back().units, 1u) << "the frame was not made again with everything published";
}

bool within(std::chrono::milliseconds bound, const std::function<bool()>& f) {
  for (const auto until = std::chrono::steady_clock::now() + bound; !f(); std::this_thread::sleep_for(1ms))
    if (std::chrono::steady_clock::now() > until) return false;
  return true;
}

// ---- Room to spare on a learned size --------------------------------------------------------------------------------

constexpr std::uint64_t kMiB = 1 << 20;
const auto kNoSpare = [](EngineOptions& o) { o.capacityMargin = 0; };

// What a shot's frames need moves a little from one to the next, and one that needs more than was learned is drawn twice.
// So a learned size is asked for with 12% more. What a frame itself demanded is asked for as it is, and only that is
// learned: the room to spare does not grow from frame to frame. It reaches no key.
TEST(TraceLoop, ALearnedSizeIsAskedForWithRoomToSpare) {
  const auto spared = [](std::uint64_t n) { return n + (n * 12 + 99) / 100; };
  std::vector<std::vector<ir::Hash>> keys;
  for (const bool spare : {false, true}) {
    ShotRig w(false, {}, spare ? std::function<void(EngineOptions&)>{} : kNoSpare);
    const std::map<std::string, std::uint64_t> needed = w.teach();
    const std::uint64_t nodes = needed.at("nodes"), store = needed.at("store");
    ASSERT_TRUE(w.asked.back().demanded);
    EXPECT_EQ(w.asked.back().nodes, nodes);
    EXPECT_EQ(w.asked.back().store, store);
    for (const JobId job : {JobId(1), JobId(2)}) {
      w.asked.clear();
      const auto sink = w.add(job, Class::Master, 4, 2, 1, kMoving, kStill);
      w.delivered(job, *sink, 2);
      ASSERT_FALSE(w.asked.empty());
      for (const ShotRig::Asked& a : w.asked) {
        EXPECT_FALSE(a.demanded);
        EXPECT_EQ(a.nodes, spare ? spared(nodes) : nodes) << "job " << job;
        EXPECT_EQ(a.store, spare ? spared(store) : store) << "job " << job;
      }
    }
    keys.push_back(w.of(1).back().keys);
  }
  EXPECT_FALSE(keys[0].empty());
  EXPECT_EQ(keys[0], keys[1]);
}

// A shot whose frames need more and more, with a window far wider than its memory: a frame is sized long before it gets
// memory, when far less was known. In its turn it is made again at what frames have needed since, so none is drawn twice
// but the first, which had only a guess. Where nothing more was needed, no instance is made again.
TEST(TraceLoop, AFrameIsSizedWhenItsTurnForMemoryComes) {
  constexpr std::uint32_t kPositions = 30;
  const auto run = [&](double rise, std::uint64_t memory, std::uint32_t window = 12) {
    gpu::DeviceOptions device;
    device.budgets.frame = memory;
    auto w = std::make_unique<ShotRig>(false, device);
    w->r.gpu->decide = [&w = *w, rise](const std::vector<SubmittedSegment>& segs) {
      const std::uint32_t pos = segs.front().pos;
      Decision d;
      d.used = std::uint32_t(100'000 * std::pow(rise, pos));
      std::lock_guard l(w.m);
      for (const ShotRig::Asked& a : w.asked)
        if (a.pos == pos) d.held = std::uint32_t(std::min(a.nodes.value_or(1024), a.store.value_or(1024)));
      return d;
    };
    const auto sink = w->add(1, Class::Master, 4, kPositions, window, kMoving, kMoving);
    w->delivered(1, *sink, kPositions);
    return w;
  };
  const auto redrawn = [](ShotRig& w) {
    std::vector<std::uint32_t> at;
    for (const ShotRig::Made& x : w.of(1))
      if (x.retry) at.push_back(x.pos);
    return at;
  };
  const auto resizes = [](ShotRig& w) {
    std::uint64_t n = 0;
    w.r.engine->read([&](const Core& c) { n = counters(c).resizes; });
    return n;
  };
  const std::vector<std::uint32_t> first{0};
  const auto still = run(1, 0);
  EXPECT_EQ(redrawn(*still), first);
  EXPECT_EQ(resizes(*still), 0u);
  EXPECT_EQ(still->of(1).size(), kPositions + 1);
  const std::uint64_t charge = still->of(1).back().charge;
  for (const auto& [rise, window] : {std::pair{1.06, 3u}, {1.012, 12u}}) {
    std::string at;
    for (const std::uint32_t p : redrawn(*run(rise, 0, window))) at += " " + std::to_string(p);
    std::printf("[trace] a need that climbs by %.1f%% a frame, window %u, room for all: drawn twice%s\n", 100 * (rise - 1), window, at.c_str());
  }
  const auto rising = run(1.012, 3 * charge);  // two of them, since the last needs 1.4 times the first's
  EXPECT_EQ(redrawn(*rising), first);
  EXPECT_GT(resizes(*rising), 0u);
}

// A cut into a shot whose frames need four times as much, well inside the stream. Its first frame meets the size that is
// too small, and only that one: those after it are made once it is clean, which is long before their turn, since it goes
// ahead of the frames before it. The frames are the same as without. Known from the start, or told of as the stream grows;
// and where the frames before are of another shape, light ones that keep T_q full, whose time is known and the first one's is
// not.
TEST(TraceLoop, AShotsFirstFrameGoesAheadOfItsWindow) {
  static constexpr std::uint32_t kPositions = 64, kCut = 32, kWindow = 24, kFrom = kCut + 1 - kWindow;
  enum class Told { Never, First, Later };
  struct Ran {
    std::vector<std::uint32_t> redrawn, order;  // the positions drawn again, and each round's as the GPU took them
    std::map<std::uint32_t, std::vector<ir::Hash>> keys;
    std::vector<std::uint64_t> frames;
    std::uint64_t charge = 0;
    // How many frames before the cut were still to come when the first after it had its first round, and its clean one.
    std::pair<std::ptrdiff_t, std::ptrdiff_t> left() const {
      const auto after = [&](auto at) { return std::count_if(at, order.end(), [](std::uint32_t p) { return p < kCut; }); };
      const auto first = std::ranges::find(order, kCut);
      return {after(first), after(std::find(first + 1, order.end(), kCut))};
    }
  };
  const auto run = [&](Told told, bool light, std::uint64_t memory, Mutation mutation = Mutation::None) {
    gpu::DeviceOptions device;
    device.budgets.frame = memory;
    ShotRig w(false, device, [&](EngineOptions& o) { o.core.mutation = mutation; });
    Ran out;
    std::mutex m;
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      const std::uint32_t pos = segs.front().pos;
      std::this_thread::sleep_for(1ms);
      // With room for all, a frame that is just before the cut ends once the first one after it is ready for the GPU. That
      // one isn't in the window while an earlier frame, recorded later than this one, is still behind it on the GPU.
      std::set<std::uint32_t> done;
      {
        std::lock_guard l(m);
        for (const std::uint32_t p : out.order)
          if (p < kFrom) done.insert(p);
      }
      if (!memory && pos >= kFrom && pos < kCut && done.size() == kFrom)
        EXPECT_TRUE(within(10s, [&] {
          bool ready = false;
          w.r.engine->read([&](const Core& c) {
            const AttemptId first = c.current(1, 0, kCut);
            ready = first && c.phase(first) >= Phase::Recorded;
          });
          return ready;
        }));
      Decision d;
      d.used = pos < kCut ? 100'000 : 400'000;
      std::scoped_lock l(m, w.m);
      out.order.push_back(pos);
      for (const ShotRig::Asked& a : w.asked)
        if (a.pos == pos) d.held = std::uint32_t(std::min(a.nodes.value_or(1024), a.store.value_or(1024)));
      return d;
    };
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, kPositions, kWindow, sink);
    const StepsOf steps = [light](std::uint32_t p) { return light && p < kCut ? 1u : 4u; };
    j.source = std::make_shared<ShotSource>(w.r, *j.preset, steps, kPositions, kMoving, kMoving);
    StreamSpec& s = j.spec.streams[0];
    if (told == Told::First) s.starts = {kCut};
    if (told == Told::Later) s.positions = 5, s.open = true;
    w.r.engine->add(std::move(j));
    if (told == Told::Later) {
      w.r.engine->extend(1, 0, {.positions = kCut + 3, .starts = {kCut}});
      w.r.engine->extend(1, 0, {.positions = kPositions, .last = true});
    }
    w.delivered(1, *sink, kPositions);
    for (const ShotRig::Made& x : w.of(1)) {
      if (x.retry) out.redrawn.push_back(x.pos);
      out.keys[x.pos] = x.keys;
      out.charge = std::max(out.charge, x.charge);
    }
    out.frames = sink->keys();
    return out;
  };
  for (const bool light : {false, true}) {
    const Ran without = run(Told::Never, light, 0, Mutation::BeginsPastEnough);
    EXPECT_GT(without.redrawn.size(), 2u) << "nothing here to spare a film";
    for (const auto& [told, frames] : {std::pair{Told::First, 0u}, {Told::Later, 0u}, {Told::First, 3u}}) {
      SCOPED_TRACE((light ? "light frames before, " : "") + std::to_string(int(told)) + ", room for " + std::to_string(frames));
      const Ran with = run(told, light, frames * without.charge);
      EXPECT_EQ(with.redrawn, (std::vector<std::uint32_t>{0, kCut}));
      EXPECT_EQ(with.keys, without.keys);
      EXPECT_EQ(with.frames, without.frames);
      if (frames) continue;
      const auto [first, clean] = with.left();
      std::printf("[trace] a cut under a window of %u, %s before it: %zu frames of the new shot drawn twice, and 1 when told of; %td older ones to come "
                  "at its first round, %td at its clean one\n",
                  kWindow, light ? "light frames" : "frames like it", without.redrawn.size() - 1, first, clean);
      EXPECT_GE(clean, std::ptrdiff_t(kWindow / 2)) << "it did not go ahead";
    }
    const auto [first, clean] = run(Told::First, light, 0, Mutation::StartRefusedIsPassed).left();
    std::printf("[trace] ... and %td and %td, where the older ones take the credit that it is refused\n", first, clean);
  }
}

// What costs a frame CPU time is done while it waits for its shot's first one to be clean, before it has an attempt and so
// before it holds a surface, a pin or room. Once that one is clean, none in the window has it still to do. A pool of one
// thread does nothing ahead: it is the first frame's.
TEST(TraceLoop, AShotsFramesAreLaidOutBeforeItsFirstIsClean) {
  static constexpr std::uint32_t kPositions = 24, kCut = 4, kWindow = 16;  // the frames after the first that it holds: 5 to 15
  using Clock = std::chrono::steady_clock;
  struct Ran {
    std::uint32_t ahead = 0, held = 0;        // laid out ahead, and with an attempt, as the first one ends
    std::set<std::uint32_t> late;             // laid out by their attempts, of those in the window then
    double gap = 0;                           // from there to the next frame, ms
    std::map<std::uint32_t, std::vector<ir::Hash>> keys;
    std::vector<std::uint64_t> frames;
  };
  const auto run = [](bool told, std::uint32_t threads) {
    ShotRig w(false, {}, [&](EngineOptions& o) { o.poolThreads = threads; });
    Ran out;
    std::mutex m;
    std::array<std::once_flag, kPositions> once;
    std::set<std::uint32_t> laid;
    std::optional<Clock::time_point> clean, next;
    w.onSize = [&](std::uint32_t pos, bool ahead) {
      std::call_once(once[pos], [&] {
        std::this_thread::sleep_for(30ms);
        std::lock_guard l(m);
        laid.insert(pos);
        if (!ahead && pos > kCut && pos < kWindow) out.late.insert(pos);
      });
    };
    const auto count = [&] {
      std::lock_guard l(m);
      return std::uint32_t(std::distance(laid.upper_bound(kCut), laid.lower_bound(kWindow)));
    };
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      const std::uint32_t pos = segs.front().pos;
      if (told && pos == kCut && !clean) {
        if (threads > 1) within(10s, [&] { return count() == kWindow - 1 - kCut; });
        out.ahead = count();
        w.r.engine->read([&](const Core& c) {
          for (std::uint32_t p = kCut + 1; p < kWindow; ++p) out.held += c.current(1, 0, p) != 0;
        });
        clean = Clock::now();
      } else if (clean && !next && pos > kCut) {
        next = Clock::now();
      }
      return Decision{};
    };
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, kPositions, kWindow, sink);
    j.source = std::make_shared<ShotSource>(w.r, *j.preset, 4, kPositions, kMoving, kMoving);
    if (told) j.spec.streams[0].starts = {kCut};
    w.r.engine->add(std::move(j));
    w.delivered(1, *sink, kPositions);
    if (clean && next) out.gap = std::chrono::duration<double, std::milli>(*next - *clean).count();
    for (const ShotRig::Made& x : w.of(1)) out.keys[x.pos] = x.keys;
    out.frames = sink->keys();
    return out;
  };
  const Ran untold = run(false, 3), with = run(true, 3), one = run(true, 1);
  std::printf("[trace] frames that take 30 ms to lay out: the next one after a shot's first %.1f ms after it, and %.1f ms by a pool of one\n",
              with.gap, one.gap);
  EXPECT_EQ(with.ahead, kWindow - 1 - kCut);
  EXPECT_EQ(with.held, 0u);
  EXPECT_EQ(with.late, std::set<std::uint32_t>{});
  EXPECT_EQ(one.ahead, 0u);
  EXPECT_EQ(with.keys, untold.keys);
  EXPECT_EQ(with.frames, untold.frames);
}

// A job that is cancelled while positions wait behind a shot's first leaves none of them to be laid out: at once, though the
// threads are all at other work, and by a pool of one thread, which lays none out ahead. So the engine settles.
TEST(TraceLoop, ACancelledJobLeavesNothingToLayOut) {
  constexpr std::uint32_t kPositions = 24, kCut = 4, kLast = 12;
  for (const std::uint32_t threads : {1u, 3u}) {
    SCOPED_TRACE(std::to_string(threads) + " threads");
    std::atomic<bool> described{false}, go{false};
    ShotRig w(false, {}, [&](EngineOptions& o) {
      o.poolThreads = threads;
      o.onLayout = [&](JobId, std::uint32_t, bool begins) {
        if (begins) within(20s, [&] { return go.load(); });
      };
    });
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      if (segs.front().pos == kCut) within(20s, [&] { return go.load(); });  // the shot's first is not clean until then
      return Decision{};
    };
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, kPositions, 16, std::make_shared<TestSink>(0, Consumer::Eager));
    j.source = std::make_shared<HookedSource>(std::make_shared<ShotSource>(w.r, *j.preset, 4, kPositions, kMoving, kMoving), kLast,
                                              [&] { described = true; });
    j.spec.streams[0].starts = {kCut};
    w.r.engine->add(std::move(j));
    EXPECT_TRUE(within(10s, [&] { return described.load(); }));
    if (threads == 1) EXPECT_EQ(EngineTestPeer::aheadQueued(*w.r.engine), 0u);
    else EXPECT_TRUE(within(10s, [&] { return EngineTestPeer::aheadQueued(*w.r.engine) != 0; }));
    w.r.engine->cancel(1);
    EXPECT_TRUE(within(10s, [&] { return EngineTestPeer::aheadQueued(*w.r.engine) == 0; }));
    go = true;
    EXPECT_TRUE(w.r.engine->settle(10s));
    EXPECT_EQ(w.r.engine->failure(1), Failure::Cancelled);
  }
}

// A frame that fits its limit without room to spare, and not with it, is made without: in the same attempt, still with
// all it keeps, and so is its retry.
TEST(TraceLoop, AFrameTooLargeForItsSpareRoomIsMadeWithout) {
  const auto chargeOf = [](const std::function<void(EngineOptions&)>& f) {
    ShotRig w(false, {}, f);
    w.teach();
    const auto sink = w.add(1, Class::Master, 4, 1, 1, kMoving, kMoving);
    w.delivered(1, *sink, 1);
    return w.of(1).back().charge;
  };
  const std::uint64_t bare = chargeOf(kNoSpare), spared = chargeOf({});
  ASSERT_LT(bare, spared);
  const auto run = [&](ShotRig& w) {
    w.teach();
    std::atomic<bool> forced{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      d.overflow = segs.front().pos == 1 && !forced.exchange(true);
      d.scale = 64;  // what was learned, so its retry needs no more than the frame holds
      return d;
    };
    const auto sink = w.add(1, Class::Master, 4, 3, 1, kMoving, kMoving);
    w.delivered(1, *sink, 3);
    const std::vector<ShotRig::Made> made = w.of(1);
    EXPECT_EQ(std::ranges::count(made, true, &ShotRig::Made::retry), 1);
    for (const ShotRig::Made& x : made) {
      EXPECT_EQ(x.units, 1u) << "position " << x.pos << " published what it could have kept";
      EXPECT_EQ(x.charge, bare) << "position " << x.pos;
    }
  };
  gpu::DeviceOptions device;
  device.budgets.frame = bare;
  ShotRig budget(false, device);
  run(budget);
  // The room to spare is past what the views' pool can address, whatever the budget.
  ShotRig pool;
  pool.mostNodes = pool.teach().at("nodes");
  const auto sink = pool.add(1, Class::Master, 4, 2, 1, kMoving, kMoving);
  pool.delivered(1, *sink, 2);
  for (const ShotRig::Made& x : pool.of(1)) EXPECT_EQ(x.charge, bare);
}

// The frame's budget holds the room to spare, and the device, or the store of what frames publish, does not, with nothing
// to come back: the ask that would end the job is made without it. Each holds just what the frame needs.
TEST(TraceLoop, AJobNeverEndsForItsSpareRoom) {
  for (const bool store : {false, true}) {
    SCOPED_TRACE(store ? "the store" : "the device");
    const auto run = [&](std::uint64_t holds, std::uint32_t margin) {
      auto w = std::make_unique<ShotRig>(false, gpu::DeviceOptions{}, [&](EngineOptions& o) {
        o.capacityMargin = margin;
        o.publishAll = store;
      });
      w->teach();
      if (store) w->r.w.td->device().derivedBudget().setLimit(holds);
      else w->r.w.td->capMemory(holds);
      w->asked.clear();
      const auto sink = w->add(1, Class::Master, 4, 2, 1, kMoving, kStill);
      EXPECT_TRUE(w->r.engine->wait(1, 30s));
      return std::pair{w->r.engine->failure(1), std::move(w)};
    };
    constexpr std::uint64_t kStep = 1 << 14;
    std::uint64_t less = 0, enough = 64 * kMiB;
    ASSERT_EQ(run(enough, 0).first, Failure::None);
    while (enough - less > kStep) {
      const std::uint64_t at = less + (enough - less) / 2;
      (run(at, 0).first == Failure::None ? enough : less) = at;
    }
    const auto [f, w] = run(enough, EngineOptions{}.capacityMargin);
    EXPECT_EQ(f, Failure::None) << w->r.engine->failureText(1);
    EXPECT_GT(w->asked.front().store, w->asked.back().store) << "no room to spare was refused";
  }
}

// Another program holds so much of the device that no frame fits what is left: the job waits, says for what, and is drawn once
// that program gives it back, which nothing tells but the system's own figure. One who stays ends it, after the time the job
// waits, by that name. What the loop itself holds too much of the device for is final at once.
TEST(TraceLoop, AJobWaitsForWhatOtherProgramsHold) {
  constexpr std::uint64_t kCard = 256 * kMiB;
  const auto with = [&](std::chrono::nanoseconds most, bool products) {
    auto w = std::make_unique<ShotRig>(false, gpu::DeviceOptions{}, [&](EngineOptions& o) {
      o.publishAll = products;
      o.core.othersForNs = std::uint64_t(most.count());
      o.core.othersGapNs = 20'000'000;
    });
    w->teach();
    return w;
  };
  constexpr std::uint64_t kLeft = 1 << 16;  // no frame fits it
  const auto leaves = [&](ShotRig& w, std::uint64_t card) { w.r.w.td->memoryBudget(kLeft, card), w.r.w.td->capMemory(kLeft); };
  for (const bool products : {false, true}) {  // what is refused first
    SCOPED_TRACE(products ? "products" : "a frame");
    const auto w = with(60s, products);
    leaves(*w, kCard);
    const auto sink = w->add(1, Class::Master, 4, 2, 1, kMoving, kStill);
    EXPECT_FALSE(w->r.engine->wait(1, 300ms)) << w->r.engine->failureText(1);
    std::optional<Core::OthersWait> waits;
    ASSERT_TRUE(within(20s, [&] { return (waits = w->r.engine->othersWait(1)) && waits->asks > 2; }));
    EXPECT_EQ(waits->room.card, kCard);
    EXPECT_GT(waits->room.others, kCard / 2);
    EXPECT_GT(waits->refused, 0u);
    w->r.w.td->memoryBudget(kCard, kCard);
    w->r.w.td->capMemory(~0ull);
    ASSERT_TRUE(w->r.engine->wait(1, 20s));
    EXPECT_EQ(w->r.engine->failure(1), Failure::None) << w->r.engine->failureText(1);
    EXPECT_FALSE(w->r.engine->othersWait(1));
  }
  {
    const auto w = with(100ms, false);
    leaves(*w, kCard);
    const auto sink = w->add(1, Class::Master, 4, 2, 1, kMoving, kStill);
    ASSERT_TRUE(w->r.engine->wait(1, 20s));
    EXPECT_EQ(w->r.engine->failure(1), Failure::OthersHold) << w->r.engine->failureText(1);
    EXPECT_NE(w->r.engine->failureText(1).find("other programs held"), std::string::npos) << w->r.engine->failureText(1);
    EXPECT_FALSE(w->r.engine->faulted(1));
  }
  {
    const auto w = with(60s, false);
    leaves(*w, 2 * kLeft);
    const auto sink = w->add(1, Class::Master, 4, 2, 1, kMoving, kStill);
    ASSERT_TRUE(w->r.engine->wait(1, 20s));
    EXPECT_EQ(w->r.engine->failure(1), Failure::Impossible) << w->r.engine->failureText(1);
  }
}

// Room that comes back without a word, from a thread that is late. The device: what had been made of a frame before the
// device refused the rest is freed on the layer's reclaim thread, and that free calls nobody. The store: a pool task that
// recorded or submitted a frame lets go of its instance, and so of the products it names, after its event. Here those
// threads take far longer than the loop does to look. With room for a frame the job is drawn, and with less it ends by
// name, as a refusal: nothing failed, so another renderer may draw it (Engine::faulted, and no error of the device's).
TEST(TraceLoop, AJobShortOfRoomEndsHoweverLateAThreadLetsGo) {
  enum class Late { Free, Record, Submit };
  const auto run = [](std::uint64_t holds, bool store, std::optional<Late> late) {
    ShotRig w(false, gpu::DeviceOptions{}, [&](EngineOptions& o) {
      o.capacityMargin = 0;
      o.publishAll = store;
      o.poolThreads = 12;  // some are free while others are late
      if (late == Late::Submit)
        o.onSubmitted = [told = o.onSubmitted](gpu::Serial s, const std::vector<SubmittedSegment>& segments) {
          told(s, segments);
          std::this_thread::sleep_for(30ms);
        };
    });
    w.teach();
    if (store) w.r.w.td->device().derivedBudget().setLimit(holds);
    else w.r.w.td->capMemory(holds);
    if (late == Late::Free) w.r.w.td->slowFrees(5ms);  // and the loop looks once the reclaim thread is at it
    if (late) EngineTestPeer::slowThreads(*w.r.engine, late == Late::Free ? 1ms : 0us, late == Late::Record ? 30ms : 0us);
    const auto sink = w.add(1, Class::Master, 4, 2, 1, kMoving, kStill);
    const bool ended = w.r.engine->wait(1, 20s);
    EXPECT_TRUE(ended) << "with " << holds << " bytes";
    if (!ended) w.r.engine->read([&](const Core& c) { std::printf("%s", c.describe().c_str()); });
    EngineTestPeer::slowThreads(*w.r.engine, 0us, 0us);
    w.r.w.td->slowFrees(0us);
    EXPECT_FALSE(w.r.engine->faulted(1)) << w.r.engine->failureText(1);
    EXPECT_EQ(w.r.w.td->device().errorCount(), 0u) << w.r.engine->failureText(1);
    return w.r.engine->failure(1);
  };
  for (const bool store : {false, true}) {
    constexpr std::uint64_t kStep = 1 << 14;
    std::uint64_t less = 0, enough = 64 * kMiB;
    ASSERT_EQ(run(enough, store, {}), Failure::None);
    while (enough - less > kStep) {
      const std::uint64_t at = less + (enough - less) / 2;
      (run(at, store, {}) == Failure::None ? enough : less) = at;
    }
    for (const Late late : store ? std::vector{Late::Record, Late::Submit} : std::vector{Late::Free}) {
      SCOPED_TRACE(late == Late::Free ? "a late free" : late == Late::Record ? "a late recorder" : "a late submitter");
      EXPECT_EQ(run(enough, store, late), Failure::None);
      EXPECT_EQ(run(less, store, late), Failure::Impossible);
    }
  }
}

// ---- The composite's views per pass ----------------------------------------------------------------------------------

// Members of the composite's group that hold several steps' views at once, each with a buffer of `bytes` for each view of
// the frame, beside today's member, which has none.
struct FoldRig {
  struct Made {
    std::uint32_t pos = 0;
    std::string member;
    Charge need;  // as the engine counts it: the frame, and what its readback hold keeps
    std::vector<ir::Hash> keys;
  };
  std::mutex m;
  std::vector<Made> made;
  Rig r;
  std::uint32_t steps;
  std::uint32_t begun = 0;  // JobSpec::begun

  FoldRig(const std::map<std::uint32_t, std::uint64_t>& members, gpu::DeviceOptions device = {},
          const std::function<void(EngineOptions&)>& f = {}, std::uint32_t steps = 4)
      : r(0, 0, 3, 0, {}, false, device), steps(steps) {
    for (const auto& [views, bytes] : members) {
      graph::Implementation i = *r.w.r.implementation("engine.composite", "standin.composite");
      i.group = i.group_id();
      i.id += ".views" + std::to_string(views);
      i.exec.plan = [plan = i.exec.plan](std::span<const graph::NodeShape> n, const graph::PlanContext& c) {
        graph::Fragment f = plan(n, c);
        graph::SlotTemplate held = f.slots.front();
        held.role = "held";
        held.memory = gpu::Memory::Scratch;
        f.slots.push_back(held);
        graph::UseTemplate u = f.passes.front().uses.front();
        u.slot = graph::SlotRef::own(std::uint32_t(f.slots.size() - 1));
        u.access = gpu::Access::Write;
        f.passes.front().uses.push_back(u);
        return f;
      };
      i.exec.sizes = [bytes = bytes](const graph::SizeContext& c) {
        graph::Sizes s;
        s.slots = {256, bytes * c.nodes.front()->inputs[0].size()};
        return s;
      };
      std::string error;
      EXPECT_TRUE(r.w.r.add_implementation(std::move(i), &error)) << error;
    }
    r.reopen([&](EngineOptions& o) {
      o.publishAll = false;
      o.onInstance = [this](JobId, std::uint32_t pos, bool, const graph::Instance& i) {
        Made x{pos, {}, chargeOf(r, i), {}};
        std::uint64_t readback = 0;
        for (const graph::Unit& u : i.units) {
          readback += u.reservation.readback;
          for (const std::uint32_t w : u.works)
            if (i.works[w].implementation.starts_with("standin.composite")) x.member = i.works[w].implementation.substr(17);
        }
        x.need.own += r.w.td->device().frameCharge({.readback = readback, .surfaces = {}});
        for (const graph::ProductAnswer& a : i.answers) x.keys.push_back(a.key);
        std::lock_guard l(m);
        made.push_back(std::move(x));
      };
      if (f) f(o);
    });
    r.gpu->start();
  }
  // Frames with nothing in common, so each needs the same. `estimateNs`: the GPU time the job says one takes.
  Failure run(std::uint32_t positions, std::uint32_t window, Class cls = Class::Master, std::uint64_t estimateNs = 0,
              StepsOf stepsAt = {}, JobId id = kJob) {
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, cls, 64, positions, window, sink);
    j.preset = std::make_shared<const graph::ResolvedPreset>(r.w.preset({}, steps));
    j.estimateNs = estimateNs;
    j.spec.begun = begun;
    if (!stepsAt) stepsAt = [this](std::uint32_t) { return steps; };
    j.source = std::make_shared<ShotSource>(r, *j.preset, stepsAt, positions, kMoving, kMoving);
    r.engine->add(std::move(j));
    EXPECT_TRUE(r.engine->wait(id, 30s));
    EXPECT_TRUE(r.engine->settle(10s));
    const Failure f = r.engine->failure(id);
    if (f == Failure::None) EXPECT_EQ(sink->committed().size(), positions);
    return f;
  }
  // The members of the instances made, each once, in the order they first came.
  std::vector<std::string> members() {
    std::lock_guard l(m);
    std::vector<std::string> out;
    for (const Made& x : made)
      if (std::ranges::find(out, x.member) == out.end()) out.push_back(x.member);
    return out;
  }
};
gpu::DeviceOptions frameBudget(std::uint64_t bytes, std::optional<bool> queue = {}) {
  gpu::DeviceOptions o;
  o.budgets.frame = bytes;
  o.queueMemory = queue;
  return o;
}
using Members = std::vector<std::string>;

// What a frame needs with only this member beside today's, or with today's alone: one that keeps no more than its roots, as
// those after the first do (Engine::learnSettled), and the first where there is no room for two that keep more.
Charge needWith(std::uint32_t views, std::uint64_t bytes, std::optional<bool> queue = {}) {
  gpu::DeviceOptions device;
  device.queueMemory = queue;
  FoldRig w(views > 1 ? std::map<std::uint32_t, std::uint64_t>{{views, bytes}} : std::map<std::uint32_t, std::uint64_t>{}, device);
  EXPECT_EQ(w.run(2, 1), Failure::None);
  EXPECT_EQ(w.members(), Members{views > 1 ? ".views" + std::to_string(views) : ""});
  return w.made.back().need;
}

// An earlier job's heavy frame leaves sizes with which a light one fits at one view a pass and not at eight. It is drawn
// at its own sizes with eight, and so are the frames after it. Also where the device's own thread frees the heavy frame's
// memory and is slow to say so: the loop's reclaim then finds nothing more to free, which is no sign that nothing came back.
TEST(TraceLoop, ASizeOfAnEarlierJobCostsNoViews) {
  constexpr std::uint64_t kBytes = 4 * kMiB;
  const auto heavy = [](FoldRig& w) {
    auto forced = std::make_shared<std::atomic<bool>>(false);
    w.r.gpu->decide = [forced](const std::vector<SubmittedSegment>&) {
      Decision d;
      d.overflow = !forced->exchange(true);
      d.scale = 64;
      return d;
    };
    w.run(1, 1);
    w.r.gpu->decide = nullptr;
    w.r.engine->requestEnded();
    std::lock_guard l(w.m);
    return std::exchange(w.made, {}).back().need.whole();
  };
  const std::uint64_t light = needWith(8, kBytes).whole();
  FoldRig roomy({{8, kBytes}});
  const std::uint64_t most = heavy(roomy);
  ASSERT_GT(most, light + kMiB);
  ASSERT_LT(most, light + 7 * kBytes);
  for (const auto late : {0us, 5000us}) {
    SCOPED_TRACE(late.count());
    FoldRig w({{8, kBytes}}, frameBudget((light + most) / 2));
    heavy(w);
    EngineTestPeer::slowThreads(*w.r.engine, 0us, 0us, late);
    EXPECT_EQ(w.run(3, 1, Class::Master, 0, {}, 2), Failure::None);
    std::map<std::uint32_t, std::string> drawn;
    for (const FoldRig::Made& x : w.made) drawn[x.pos] = x.member;
    for (const auto& [pos, member] : drawn) EXPECT_EQ(member, ".views8") << "position " << pos;
    EXPECT_EQ(drawn.size(), 3u);
  }
}

// Two frames at once, a frame's time not known yet: each member runs with just the room for two of it, and the next one
// down with a byte less. The keys are the same whichever runs. With what frames use in turn in one chunk (gpu.h, "The queue's
// memory") the room for two has that chunk once.
TEST(TraceLoop, AJobTakesTheMostViewsThatFit) {
  // A little under the size of a chunk, which so has room for what a frame keeps or shares there by turns.
  constexpr std::uint64_t kUnder = 32 * 1024;
  const std::map<std::uint32_t, std::uint64_t> members{{2, kMiB - kUnder}, {4, 2 * kMiB - kUnder}, {8, 4 * kMiB - kUnder}};
  for (const bool queue : {false, true}) {
    SCOPED_TRACE(queue ? "one chunk in turn" : "each its own");
    std::vector<std::vector<ir::Hash>> keys;
    std::string next = "";  // the member below
    std::uint64_t below = needWith(1, 0, queue).whole();
    for (const auto& [views, bytes] : members) {
      const std::string name = ".views" + std::to_string(views);
      const Charge need = needWith(views, bytes, queue);
      EXPECT_GT(need.whole(), below);
      EXPECT_EQ(need.shared > 0, queue);
      for (const std::uint64_t less : {0, 1}) {
        FoldRig w(members, frameBudget(need.of(2) - less, queue));
        EXPECT_EQ(w.run(4, 2), Failure::None);
        EXPECT_EQ(w.members(), Members{less ? next : name}) << "room for two of " << name << " less " << less;
        keys.push_back(std::ranges::find(w.made, 0u, &FoldRig::Made::pos)->keys);
        EXPECT_EQ(keys.back(), keys.front());
      }
      next = name, below = need.whole();
    }
    // One frame needs the room of one.
    FoldRig one(members, frameBudget(below, queue));
    EXPECT_EQ(one.run(2, 1), Failure::None);
    EXPECT_EQ(one.members(), Members{".views8"});
    // Where no member fits as often as it should, the one that needs the least runs.
    FoldRig tight(members, frameBudget(needWith(1, 0, queue).whole() + 1, queue));
    EXPECT_EQ(tight.run(4, 2), Failure::None);
    EXPECT_EQ(tight.members(), Members{""});
  }
}

// A frame the GPU makes fast needs more of them ready: once its time is known the choice is judged again, and goes down.
TEST(TraceLoop, AFastFrameNeedsMoreOfThemAtOnce) {
  const std::map<std::uint32_t, std::uint64_t> members{{8, 4 * kMiB}};
  const Charge need = needWith(8, 4 * kMiB);
  for (const auto& [ns, member] : {std::pair{10'000'000u, ".views8"}, std::pair{5'000'000u, ".views8"}}) {
    FoldRig w(members, frameBudget(need.of(3)));
    EXPECT_EQ(w.run(6, 6, Class::Master, ns), Failure::None);
    EXPECT_EQ(w.members(), Members{member}) << ns;
  }
  {  // The time is the job's, and what a pool thread takes for a frame is known once one is committed.
    FoldRig w(members, frameBudget(need.of(3)));
    EXPECT_EQ(w.run(40, 6, Class::Master, 100'000), Failure::None);
    EXPECT_EQ(w.members(), (Members{".views8", ""}));
  }
  // Learned, and not said by the job: a tenth of a millisecond, however long this machine takes to hear of a completion.
  FoldRig w(members, frameBudget(need.of(3)), [](EngineOptions& o) { o.tookNs = 100'000; });
  EXPECT_EQ(w.run(40, 6), Failure::None);
  EXPECT_EQ(w.members(), (Members{".views8", ""}));
  const auto down = std::ranges::find(w.made, "", &FoldRig::Made::member);
  EXPECT_LE(std::count_if(down, w.made.end(), [](const auto& x) { return x.member == ".views8"; }), 2)
      << "more than the other pool threads had under way";
}

// The GPU stands still at a frame in the middle of a wide window. Where each takes it 20 ms, one more is made meanwhile, and
// where each takes a tenth of one, many are, unless the job bounds them.
TEST(TraceLoop, NoMoreFramesAreMadeThanKeepTheGpuBusy) {
  constexpr std::uint32_t kStands = 28, kWindow = 16;  // so late that frames have been committed, which tells the pool's time
  const auto made = [=](std::uint64_t frameNs, std::uint32_t enough, std::uint32_t begun = 0) {
    FoldRig w({});
    w.begun = begun;
    std::uint32_t frames = 0, most = 0;
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      if (frames++ == kStands) {
        const auto behind = [&] {
          std::lock_guard l(w.m);
          for (const FoldRig::Made& x : w.made) most = std::max(most, x.pos - std::min(x.pos, kStands));
          return most;
        };
        if (enough) within(10s, [&] { return behind() >= enough; });
        else std::this_thread::sleep_for(300ms), behind();
      }
      return Decision{};
    };
    EXPECT_EQ(w.run(40, kWindow, Class::Master, frameNs), Failure::None);
    return most;
  };
  EXPECT_EQ(made(20'000'000, 0), 1u);
  EXPECT_GE(made(100'000, kWindow / 2), kWindow / 2);
  EXPECT_EQ(made(100'000, 0, 4), 3u);
}

// A master counts on the budget less the reserve that stands for edits, an edit on that reserve. Its frames need the same:
// one of several keeps its views as a master's does.
TEST(TraceLoop, AClassCountsOnItsOwnRoom) {
  const std::map<std::uint32_t, std::uint64_t> members{{8, 4 * kMiB}};
  const Charge need = needWith(8, 4 * kMiB);
  struct Case {
    Class cls;
    ReserveForm form;
    std::uint64_t budget, reserve;
    const char* member;
  };
  const std::uint64_t one = need.whole(), two = need.of(2);
  for (const Case& c : {Case{Class::Master, ReserveForm::Standing, two + one, one, ".views8"},
                        Case{Class::Master, ReserveForm::Standing, two + one - 1, one, ""},
                        Case{Class::Master, ReserveForm::WhileLive, two, one, ".views8"},
                        Case{Class::Edit, ReserveForm::Standing, 5 * one, two, ".views8"},
                        Case{Class::Edit, ReserveForm::Standing, 5 * one, two - 1, ""},
                        Case{Class::Edit, ReserveForm::WhileLive, 5 * one, two - 1, ""},
                        Case{Class::Edit, ReserveForm::None, two, 0, ".views8"}}) {
    FoldRig w(members, frameBudget(c.budget), [&](EngineOptions& o) {
      o.core.reserveForm = c.form;
      o.core.reserveBytes = c.reserve;
    });
    EXPECT_EQ(w.run(4, 2, c.cls), Failure::None);
    EXPECT_EQ(w.members(), Members{c.member}) << int(c.form) << " reserve " << c.reserve << " of " << c.budget;
  }
}

// The frame budget holds the frame, and the device does not, with nothing to come back: the round a refusal of which
// would end the job is made with one view, and the shape's next frames with the next member that needs less. Members of 4
// and 2 views need as much as the one of 8, so that is today's.
TEST(TraceLoop, ADeviceRefusalMovesTheJobToLess) {
  const auto run = [](Mutation m, std::map<std::uint32_t, std::uint64_t> members) {
    auto w = std::make_unique<FoldRig>(members, gpu::DeviceOptions{}, [m](EngineOptions& o) { o.core.mutation = m; });
    w->r.w.td->capMemory(14 * kMiB);
    const Failure f = w->run(6, 1);
    return std::pair{f, std::move(w)};
  };
  {
    const auto [f, w] = run(Mutation::None, {{2, 5 * kMiB}, {4, 4 * kMiB}, {8, 4 * kMiB}});
    EXPECT_EQ(f, Failure::None) << w->r.failureText();
    EXPECT_EQ(w->members(), (Members{".views8", ""}));
    EXPECT_LE(std::ranges::count(w->made, ".views8", &FoldRig::Made::member), 3) << "one position met the refusal";
  }
  {
    const auto [f, w] = run(Mutation::None, {{2, kMiB}, {4, 4 * kMiB}, {8, 4 * kMiB}});
    EXPECT_EQ(f, Failure::None) << w->r.failureText();
    EXPECT_EQ(w->members(), (Members{".views8", "", ".views2"}));
  }
  {
    const auto [f, w] = run(Mutation::ViewsByNumber, {{2, 5 * kMiB}, {4, 4 * kMiB}, {8, 4 * kMiB}});
    EXPECT_NE(w->members(), (Members{".views8", ""})) << "a member that needs as much was tried";
  }
  {
    const auto [f, w] = run(Mutation::LastAskUnsaid, {{8, 4 * kMiB}});
    EXPECT_EQ(f, Failure::Impossible);
    EXPECT_NE(w->r.failureText().find("refused by the device"), std::string::npos) << w->r.failureText();
  }
}

// Each shape of frame has its own choice: the frames of 4 views leave the member the frames of 1 keep.
TEST(TraceLoop, EachShapeOfFrameHasItsOwnViews) {
  const std::map<std::uint32_t, std::uint64_t> members{{8, 4 * kMiB}};
  FoldRig w(members, frameBudget(needWith(8, 4 * kMiB).of(2) - 1));
  EXPECT_EQ(w.run(8, 2, Class::Master, 0, [](std::uint32_t p) { return p % 2 ? 1 : 4; }), Failure::None);
  for (const FoldRig::Made& x : w.made) EXPECT_EQ(x.member, x.pos % 2 ? ".views8" : "") << x.pos;
}

// At one step a pass of several views gains nothing: today's fold, the first member registered.
TEST(TraceLoop, OneStepKeepsTodaysFold) {
  FoldRig w({{8, kMiB}}, {}, {}, 1);
  EXPECT_EQ(w.run(2, 2), Failure::None);
  EXPECT_EQ(w.members(), Members{""});
}

// Everything published into a store a few frames fill: each ask takes the room it needs from what nothing pins, so no
// product waits, the scheduler never drains the window to empty the store, and the store stays full of the latest.
TEST(TraceLoop, APublishMakesItsOwnRoom) {
  constexpr std::uint32_t kPositions = 60, kSteps = 4, kWindow = 3, kFrames = 4;
  const auto oneFrame = [&] {
    ShotRig w(false, {}, [](EngineOptions& o) { o.publishAll = true; });
    const auto sink = w.add(1, Class::Master, kSteps, 1, 1, kMoving, kStill);
    w.delivered(1, *sink, 1);
    return w.r.w.td->device().derivedBudget().used();
  }();
  gpu::DeviceOptions device;
  device.budgets.derived = kFrames * oneFrame;
  ShotRig w(false, device, [](EngineOptions& o) { o.publishAll = true; });
  const gpu::Budget& store = w.r.w.td->device().derivedBudget();
  std::uint64_t least = ~0ull;
  const auto sink = w.add(1, Class::Master, kSteps, kPositions, kWindow, kMoving, kStill, 64, [&](const Output& o) {
    if (o.position >= 2 * kFrames) least = std::min(least, store.used());
  });
  w.delivered(1, *sink, kPositions);
  std::uint64_t waits = 0, reclaims = 0;
  w.r.engine->read([&](const Core& c) {
    reclaims = counters(c).reclaims;
    for (const auto& [k, p] : c.positionRecords())
      for (const StageNote& n : p.stages) waits += n.reason == "a derived product waits for room";
  });
  std::printf("[trace] Evict: a frame publishes %llu bytes, the store holds %llu and at least %llu after its first fill; "
              "waits %llu, reclaims %llu\n",
              (unsigned long long)oneFrame, (unsigned long long)store.limit(), (unsigned long long)least,
              (unsigned long long)waits, (unsigned long long)reclaims);
  EXPECT_EQ(waits, 0u);
  EXPECT_EQ(reclaims, 0u);
  EXPECT_GE(least + oneFrame, store.limit()) << "an ask evicted more than it needed";
  // Between two requests the oldest of them go, and no more than the next one's room asks for.
  EXPECT_TRUE(w.r.engine->settle(10s));
  w.r.engine->requestEnded();
  const auto until = std::chrono::steady_clock::now() + 10s;
  while (store.used() > store.limit() - store.limit() / 4 && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(1ms);
  EXPECT_LE(store.used(), store.limit() - store.limit() / 4);
  EXPECT_TRUE(w.r.engine->settle(10s));
  EXPECT_GE(store.used() + store.limit() / 4 + oneFrame, store.limit());
}

// Room is made ahead for nobody yet, so a view that a described position will ask for stays, however full the store is.
// When the store is emptied that position is described and nothing of it is made: of the engine's two threads one is held
// at the position before it, and the other, once it has described this one, at an edit, which goes before a master's work.
TEST(TraceLoop, RoomMadeAheadTakesNothingThatAPositionWants) {
  const auto lone = [](ShotRig& w) {
    const auto sink = w.add(1, Class::Edit, 1, 1, 1, named("a"), kStill);
    w.delivered(1, *sink, 1);
    return w.r.w.td->device().derivedBudget().used();
  };
  gpu::DeviceOptions device;
  {
    ShotRig w;
    device.budgets.derived = lone(w) * 5 / 4;
  }
  std::atomic<bool> first{false}, second{false}, edit{false}, go{false};
  const auto wait = [](const auto& f) { EXPECT_TRUE(within(std::chrono::seconds(30), f)); };
  ShotRig w(false, device, [](EngineOptions& o) { o.poolThreads = 2, o.narrowStart = false; });
  const std::uint64_t used = lone(w);
  w.onDescribe = [&](std::uint32_t pos) {
    if (pos == 0) {
      first = true;
      wait([&] { return go.load(); });
    } else {
      second = true;
      wait([&] { return EngineTestPeer::queued(*w.r.engine).first != 0; });  // the edit
    }
  };
  const auto master = w.add(2, Class::Master, 1, 2, 2, [](std::uint32_t p, std::uint32_t) { return p ? "a" : "b"; }, kStill);
  wait([&] { return first && second; });
  w.onDescribe = [&](std::uint32_t) {
    edit = true;
    wait([&] { return go.load(); });
  };
  const auto picture = w.add(3, Class::Edit, 1, 1, 1, named("a"), kStill);
  wait([&] { return edit.load(); });
  w.r.engine->requestEnded();
  std::this_thread::sleep_for(50ms);  // the reaper's turn
  EXPECT_EQ(w.r.w.td->device().derivedBudget().used(), used);
  go = true;
  w.delivered(2, *master, 2);
  w.delivered(3, *picture, 1);
  EXPECT_EQ(w.draws("standin.abuf"), 2u) << "a stored view was drawn again";
}

// check.sum: a sum that more is added to, each node made from the one before. `later`: of a form that is for later
// (graph::Form::for_later), as the light of a path tracer's samples is. `made`: told as the work of one is recorded.
constexpr std::uint64_t kSumBytes = 1 << 20;
void registerSum(graph::Registry& r, bool later, std::function<void()> made, bool ahead = false) {
  graph::NodeKind k;
  k.id = "check.sum";
  k.stage = graph::Stage::Data;
  k.params = {{"name", graph::ParamType::Hash}, {"first", graph::ParamType::U32}};
  graph::PortDecl before;
  before.name = "before", before.structure = graph::Structure::Records, before.list = true;
  k.inputs = {before};
  k.output = [](const graph::TypeArgs&) { return graph::ProductType{graph::Domain::Data, graph::Structure::Records, graph::Coverage::None, {}}; };
  k.reuse = graph::Reuse::Shared;
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  graph::Component records;
  records.name = "records";
  records.kind = gpu::SlotKind::Bytes;
  records.record_bytes = 16;
  graph::Form form{"check.sums", {records}, "", false};
  form.for_later = later, form.ahead = ahead;
  ASSERT_TRUE(r.add_form(std::move(form), &e)) << e;
  graph::Implementation i = graph::test::impl("check.sum", "check.sum", "", {"check.sums", "", {}}, graph::test::generic);
  i.exec.outputs = [](const graph::SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{kSumBytes}}; };
  i.exec.record = [made = std::move(made), inner = i.exec.record](graph::RecordContext& c) {
    if (c.template_index == 0 && c.repetition == 0) made();
    inner(c);
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &e)) << e;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    ASSERT_TRUE(r.prefer("check.sum", c, {"check.sum"}, &e)) << e;
}

// Frames that are sums of `parts` nodes, a position for each part: its picture is of the sum so far, and nobody is shown any
// but the last. Every frame has a sum of its own and one overlay.
class SumSource final : public JobSource {
 public:
  SumSource(const Rig& r, const graph::ResolvedPreset& preset, std::uint32_t parts, std::uint32_t frames) : parts_(parts) {
    for (std::uint32_t p = 0; p < parts * frames; ++p) {
      graph::GraphBuilder b(*r.w.snapshot());
      const std::array<float, 2> size{float(r.w.width), float(r.w.height)};
      std::vector<graph::Input> before;
      for (std::uint32_t k = 0; k <= p % parts; ++k)
        before = {graph::Input::of(b.add("check.sum", {hashOf("sum " + std::to_string(p / parts)), graph::Value::u32(k)}, {before}))};
      const graph::NodeRef view = b.add("engine.view3d", {hashOf("view"), hashOf("scene"), graph::Value::u32(0)}, {before});
      const graph::NodeRef over = b.add("engine.overlay2d", {hashOf("overlay"), graph::Value::f32s(size), graph::Value::f32s(std::array<float, 2>{})});
      const graph::NodeRef top = b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0, 0, 0}), graph::Value::f32s(size), graph::Value::u32(0)},
                                       {{graph::Input::of(view)}, {graph::Input::of(over)}});
      b.picture(top);
      b.root(graph::RootKind::Output, b.add("engine.out.rgba8", {}, {{graph::Input::of(top)}}));
      auto g = std::make_shared<const graph::Graph>(graph::test::built(b.build()));
      graph::test::Planned made = graph::test::plan_of(*g, preset, r.w.r);
      EXPECT_TRUE(made.plan) << made.error;
      each_.push_back(std::make_shared<TodaySource>(g, std::make_shared<const graph::Canonical>(std::move(made.canonical)), made.plan));
    }
  }
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    if (onDescribe) onDescribe(pos);
    auto d = each_.at(pos)->describe(s, pos);
    if (!reads.contains(pos)) return d;
    auto out = std::make_shared<Described>(*d);
    out->residents = reads.at(pos);
    return out;
  }
  std::uint32_t frames(std::uint32_t, std::uint32_t pos) const override { return pos % parts_ + 1 == parts_; }
  std::function<void(std::uint32_t pos)> onDescribe;
  std::map<std::uint32_t, std::shared_ptr<const ResidentSet>> reads;  // by position: resident memory that it waits for

 private:
  const std::uint32_t parts_;
  std::vector<std::shared_ptr<TodaySource>> each_;
};
struct SumJob {
  std::shared_ptr<TestSink> sink = std::make_shared<TestSink>(0, Consumer::Eager);
  std::shared_ptr<SumSource> source;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  SumJob(ShotRig& w, JobId id, std::uint32_t parts, std::uint32_t frames, std::uint32_t window, std::function<void(std::uint32_t pos)> onDescribe = {},
         std::map<std::uint32_t, std::shared_ptr<const ResidentSet>> reads = {}) {
    EngineJob j = jobAt(w.r, id, Class::Master, 64, parts * frames, window, sink);
    preset = j.preset;
    j.source = source = std::make_shared<SumSource>(w.r, *j.preset, parts, frames);
    source->onDescribe = std::move(onDescribe), source->reads = std::move(reads);
    w.r.engine->add(std::move(j));
  }
  // How much of the sum that a position's picture reads is stored; and how far that sum was asked for so far.
  Engine::Standing chain(ShotRig& w, std::uint32_t pos) { return w.r.engine->standing(*source->describe(0, pos), *preset, *w.r.w.snapshot(), {}); }
  std::uint32_t standing(ShotRig& w, std::uint32_t pos) { return chain(w, pos).now; }
};

// Each part goes on from the sum that the one before left, though no other position was known to want it when it was made: every
// node is made once, but for the first ones where several parts begin at once: two of them can make the same. And nobody is shown
// a part but the last, whose frames come in order. Kept as other products are, each would be drawn again with every part after it.
TEST(TraceLoop, ASumGoesOnFromTheOneBefore) {
  constexpr std::uint32_t kParts = 5, kFrames = 3;
  for (const auto& [later, window] : {std::pair{true, 1u}, {true, 3u}, {false, 1u}}) {
    SCOPED_TRACE((later ? "for later, window " : "as others, window ") + std::to_string(window));
    std::atomic<std::uint32_t> made{0};
    ShotRig w;
    registerSum(w.r.w.r, later, [&] { ++made; });
    SumJob job(w, 1, kParts, kFrames, window);
    w.delivered(1, *job.sink, kFrames);
    EXPECT_GE(made, kParts * kFrames);
    if (later) EXPECT_LE(made, kParts * kFrames + window - 1);
    else EXPECT_GT(made, kParts * kFrames);
    if (later) EXPECT_EQ(job.standing(w, kParts * kFrames - 1), kParts);
  }
}

// What is made ahead names all that it is made of, another thing made ahead included: that may be made for an earlier frame.
TEST(TraceLoop, WhatIsMadeAheadNamesWhatItIsMadeOf) {
  Rig r;
  registerSum(r.w.r, false, [] {}, true);
  r.engine.reset();
  EngineTestPeer::Sync s(r.w.td->device(), {});
  EngineJob j = jobAt(r, 1, Class::Master, 64, 3, 3, std::make_shared<TestSink>(0, Consumer::Eager));
  j.source = std::make_shared<SumSource>(r, *j.preset, 3, 1);
  std::uint32_t packs = 0;
  s.stepped = [&](const Event& e) {
    if (e.kind != Event::Kind::Described || e.ahead.empty()) return;
    ++packs;
    const loop::Ahead& p = e.ahead.at(0);
    EXPECT_EQ(p.makes.size(), e.pos + 1);
    EXPECT_EQ(std::ranges::count_if(p.reads, [&](Key k) { return std::ranges::count(p.makes, k) > 0; }), e.pos) << "at " << e.pos;
  };
  s.engine->add(std::move(j));
  while (!s.core().jobDone(1) && s.go(*r.w.td)) {}
  EXPECT_EQ(packs, 3u);
  EXPECT_EQ(s.engine->failure(1), Failure::None) << s.engine->failureText(1);
  while (s.next() || r.w.td->complete()) {}
}

// A store that has room for one sum more than are made at once, and a third over: the older goes for the newer, never the one that is
// gone on from, and before what other positions want, which has been used less lately. A thread that recorded a sum can still have
// its hands on what it read when the GPU is done with it: then nothing can go, and that part alone is made once more.
TEST(TraceLoop, OlderSumsMakeRoomFirst) {
  constexpr std::uint32_t kParts = 12, kFrames = 2;
  for (const std::uint32_t window : {1u, 2u, 3u}) {
    SCOPED_TRACE("window " + std::to_string(window));
    gpu::DeviceOptions device;
    device.budgets.derived = kSumBytes * (window + 1) * 4 / 3;
    std::atomic<std::uint32_t> made{0};
    ShotRig w(false, device);
    w.r.gpu->decide = [](const std::vector<SubmittedSegment>&) {
      std::this_thread::sleep_for(2ms);
      return Decision{};
    };
    registerSum(w.r.w.r, true, [&] { ++made; });
    SumJob job(w, 1, kParts, kFrames, window);
    w.delivered(1, *job.sink, kFrames);
    std::printf("[trace] Sums, window %u: %u made of %u, the overlay %u times\n", window, made.load(), kParts * kFrames, w.draws("standin.tier0"));
    EXPECT_LE(made, kParts * kFrames * 4 / 3);
    EXPECT_LE(w.draws("standin.tier0"), 4u);
    EXPECT_EQ(job.standing(w, 0), 0u) << "nothing had to go";
    EXPECT_EQ(job.chain(w, 0).ever, kParts) << "the first one alone does not tell how far to look";
  }
}

// A device short of memory has the store give up all that nobody holds, but for the sum that a described position goes on from: of
// that the more is asked for once nothing else is left.
TEST(TraceLoop, ASumThatIsGoneOnFromIsGivenUpLast) {
  constexpr std::uint32_t kParts = 6;
  // What the fourth part reads is not loaded before the store is emptied: until then it is described and holds nothing.
  std::mutex m;
  std::condition_variable cv;
  bool asked = false, emptied = false;
  const auto late = std::make_shared<MadeLoader>();
  late->onWrite = [&](Made) {
    std::unique_lock l(m);
    asked = true;
    cv.notify_all();
    EXPECT_TRUE(cv.wait_for(l, 60s, [&] { return emptied; }));
  };
  std::atomic<std::uint32_t> made{0};
  ShotRig w;
  registerSum(w.r.w.r, true, [&] { ++made; });
  SumJob job(w, 1, kParts, 1, 1, {}, {{3, residents(w.r, {{1, 4096}}, late)}});
  {
    std::unique_lock l(m);
    ASSERT_TRUE(cv.wait_for(l, 30s, [&] { return asked; })) << "the fourth part is not entered";
  }
  // The three before it are done, and whoever made and read their sums has let go of them.
  const std::map<std::uint32_t, bool> three{{0, false}, {1, false}, {2, false}};
  for (const auto until = std::chrono::steady_clock::now() + 30s; EngineTestPeer::chained(*w.r.engine) != three && std::chrono::steady_clock::now() < until;) std::this_thread::sleep_for(1ms);
  EXPECT_EQ(EngineTestPeer::chained(*w.r.engine), three);
  EngineTestPeer::evict(*w.r.engine);
  EXPECT_EQ(EngineTestPeer::chained(*w.r.engine), (std::map<std::uint32_t, bool>{{2, false}})) << "the older ones go, and the one that is gone on from stays";
  {
    std::lock_guard l(m);
    emptied = true;
  }
  cv.notify_all();
  w.delivered(1, *job.sink, 1);
  EXPECT_EQ(made, kParts);
  EXPECT_EQ(job.standing(w, kParts - 1), kParts);
  // Nobody is to go on from it now.
  EngineTestPeer::evict(*w.r.engine);
  EXPECT_EQ(w.r.w.td->device().derivedBudget().used(), 0u);
}

// A job that was stopped and is asked for again goes on from the last sum it had stored; a source finds how far that is.
TEST(TraceLoop, AStoppedSumIsGoneOnFrom) {
  constexpr std::uint32_t kParts = 6;
  for (const std::uint32_t window : {1u, 2u}) {
    SCOPED_TRACE("window " + std::to_string(window));
    std::atomic<std::uint32_t> made{0};
    ShotRig w;
    w.r.gpu->decide = [](const std::vector<SubmittedSegment>&) {
      std::this_thread::sleep_for(2ms);
      return Decision{};
    };
    registerSum(w.r.w.r, true, [&] { ++made; });
    w.onWalk = [&](std::uint32_t pos) {
      if (pos == 3) w.r.engine->cancel(1);
    };
    SumJob first(w, 1, kParts, 2, window);
    ASSERT_TRUE(w.r.engine->wait(1, 30s));
    ASSERT_TRUE(w.r.engine->settle(10s));
    w.onWalk = nullptr;
    EXPECT_NE(w.r.engine->failure(1), Failure::None);
    EXPECT_TRUE(first.sink->committed().empty());
    const std::uint32_t stood = first.standing(w, kParts - 1), before = made;
    EXPECT_GE(stood, 4 - window);
    EXPECT_LT(stood, kParts);
    EXPECT_EQ(first.standing(w, 2 * kParts - 1), 0u) << "of a frame that was not begun";
    EXPECT_EQ(first.standing(w, 0), 1u) << "of a part, no more than the part";
    SumJob again(w, 2, kParts, 2, window);
    w.delivered(2, *again.sink, 2);
    EXPECT_GE(made - before, 2 * kParts - stood);
    EXPECT_LE(made - before, 2 * kParts - stood + window - 1);  // two that begin at once can make the same
  }
}

// A full store, and an edit that needs its room. What a frame before held is over and not destroyed yet: queued, with the
// only thread on its way to the edit's ask, which destroys it itself; or being destroyed by another thread, when the ask
// waits for that thread. The scheduler, which would empty the store, is not asked for room.
TEST(TraceLoop, WhatWaitsToBeDestroyedMakesRoom) {
  constexpr std::uint32_t kSteps = 4;
  const auto oneFrame = [&] {
    ShotRig w(false, {}, [](EngineOptions& o) { o.publishAll = true; });
    const auto sink = w.add(1, Class::Master, kSteps, 1, 1, named("a"), named("a"));
    w.delivered(1, *sink, 1);
    return w.r.w.td->device().derivedBudget().used();
  }();
  const auto waits = [](ShotRig& w) {
    std::uint32_t n = 0;
    w.r.engine->read([&](const Core& c) {
      for (const auto& [k, p] : c.positionRecords())
        for (const StageNote& s : p.stages) n += s.reason == "a derived product waits for room";
    });
    return n;
  };
  gpu::DeviceOptions device;
  device.budgets.derived = oneFrame;
  {
    SCOPED_TRACE("queued");
    gpu::DeviceOptions two = device;
    two.budgets.derived = 2 * oneFrame;
    ShotRig w(false, two, [](EngineOptions& o) { o.publishAll = true, o.narrowStart = false, o.poolThreads = 1; });
    const auto first = w.add(1, Class::Master, kSteps, 1, 1, named("a"), named("a"));
    w.delivered(1, *first, 1);
    // The edit's first position is being made, and its second waits for the thread, when what is over is queued.
    std::size_t queued = 0;
    w.onWalk = [&](std::uint32_t pos) {
      if (pos == 0) {
        EXPECT_TRUE(within(10s, [&] { return EngineTestPeer::queued(*w.r.engine).first != 0; }));
        EngineTestPeer::queueOver(*w.r.engine, [] {});
      } else {
        queued = EngineTestPeer::overQueued(*w.r.engine);  // after its asks
      }
    };
    const auto sink = w.add(2, Class::Edit, kSteps, 2, 2, kMoving, kMoving);
    w.delivered(2, *sink, 2);
    EXPECT_EQ(queued, 0u);
    EXPECT_EQ(waits(w), 0u);
  }
  // ... whether or not the edit could keep what the store has no room for, and with what fills it still in it or not.
  for (const auto& [all, taken] : {std::pair{true, false}, {false, false}, {false, true}}) {
    SCOPED_TRACE(std::string("being destroyed, ") + (all ? "published" : "kept or published") + (taken ? ", taken" : ""));
    std::atomic<bool> going{false}, go{false};
    ShotRig w(false, device, [all = all](EngineOptions& o) { o.publishAll = all; });
    const auto first = w.add(1, Class::Edit, kSteps, 1, 1, named("a"), named("a"));
    w.delivered(1, *first, 1);
    const auto published = [&] {
      std::size_t n = 0;
      w.r.engine->read([&](const Core& c) { n = c.readers().size(); });
      return n;
    };
    const std::size_t before = published();
    EngineTestPeer::queueOver(*w.r.engine, [&] {
      going = true;
      within(20s, [&] { return go.load(); });
    }, taken);
    EXPECT_TRUE(within(10s, [&] { return going.load(); }));
    const auto sink = w.add(2, Class::Edit, kSteps, 1, 1, named("b"), named("b"));
    EXPECT_FALSE(w.r.engine->wait(2, 50ms));
    EXPECT_TRUE(w.of(2).empty()) << "the edit did not wait for the store's room";
    go = true;
    w.delivered(2, *sink, 1);
    EXPECT_EQ(waits(w), 0u) << "the scheduler was asked for room";
    EXPECT_GT(published(), before) << "the edit published nothing";
  }
  {
    // The pool's only thread waits in the ask for a destruction outside the pool, and more is queued meanwhile, which no
    // other thread can take: the ask waits for the first alone, and destroys the rest itself.
    SCOPED_TRACE("queued behind the wait");
    std::atomic<bool> going{false}, go{false};
    ShotRig w(false, device, [](EngineOptions& o) { o.publishAll = true, o.poolThreads = 1; });
    const auto first = w.add(1, Class::Edit, kSteps, 1, 1, named("a"), named("a"));
    w.delivered(1, *first, 1);
    std::thread outside([&] {
      EngineTestPeer::queueOver(*w.r.engine, [&] {
        going = true;
        within(20s, [&] { return go.load(); });
      }, false, /*here=*/true);
    });
    EXPECT_TRUE(within(10s, [&] { return going.load(); }));
    const auto sink = w.add(2, Class::Edit, kSteps, 1, 1, named("b"), named("b"));
    EXPECT_FALSE(w.r.engine->wait(2, 50ms));
    EngineTestPeer::queueOver(*w.r.engine, [] {});
    EXPECT_NE(EngineTestPeer::overQueued(*w.r.engine), 0u) << "the pool's thread was free";
    go = true;
    outside.join();
    w.delivered(2, *sink, 1);
    EXPECT_EQ(waits(w), 0u) << "the scheduler was asked for room";
  }
  {
    // The scheduler's own eviction, which a refused device allocation asks for: what is being destroyed still pins the
    // store, and is waited for.
    SCOPED_TRACE("under the scheduler's eviction");
    std::atomic<bool> going{false}, go{false};
    ShotRig w(false, device, [](EngineOptions& o) { o.publishAll = true; });
    const auto first = w.add(1, Class::Edit, kSteps, 1, 1, named("a"), named("a"));
    w.delivered(1, *first, 1);
    EngineTestPeer::queueOver(*w.r.engine, [&] {
      going = true;
      within(20s, [&] { return go.load(); });
    });
    EXPECT_TRUE(within(10s, [&] { return going.load(); }));
    std::thread later([&] {
      std::this_thread::sleep_for(50ms);
      go = true;
    });
    EngineTestPeer::evict(*w.r.engine);
    EXPECT_EQ(w.r.w.td->device().derivedBudget().used(), 0u);
    later.join();
  }
}

// A full store in which all that could go is a view the frame reads after the product it adds: the frame keeps the new
// one, and does not evict its own view to draw it again.
TEST(TraceLoop, AFrameEvictsNothingItStillWants) {
  ShotRig w;
  gpu::Budget& store = w.r.w.td->device().derivedBudget();
  const auto shot = [](std::string rest) {
    return [rest = std::move(rest)](std::uint32_t, std::uint32_t k) { return k < 2 ? rest : std::string("last"); };
  };
  const auto one = w.add(1, Class::Edit, 1, 1, 1, shot("a"), kStill);
  w.delivered(1, *one, 1);
  const std::uint64_t alone = store.used();
  const auto two = w.add(2, Class::Edit, 3, 1, 1, shot("a"), kStill);
  w.delivered(2, *two, 1);
  const std::uint64_t view = (store.used() - alone) / 2;
  store.setLimit(store.used() - view);  // the next frame's first new view takes the place of both old ones
  const std::uint32_t before = w.draws("standin.abuf");
  const auto three = w.add(3, Class::Edit, 3, 1, 1, shot("b"), kStill);
  w.delivered(3, *three, 1);
  EXPECT_EQ(w.draws("standin.abuf"), before + 2) << "the frame evicted a view it was to read";
}

// A store held full by something that never lets go, with nothing in it to evict and nothing in flight: a frame that
// would publish keeps its products, and is delivered. A wait would never end.
TEST(TraceLoop, AFullStoreWithNothingToEvictIsNotWaitedFor) {
  constexpr std::uint32_t kSteps = 4;
  for (const Class cls : {Class::Edit, Class::Master}) {
    SCOPED_TRACE(cls == Class::Edit ? "edit" : "master");
    gpu::DeviceOptions device;
    device.budgets.derived = 1 << 20;
    ShotRig w(false, device);
    gpu::Device& d = w.r.w.td->device();
    gpu::ComponentDesc filler;
    filler.kind = gpu::SlotKind::Bytes;
    filler.bytes = (1 << 20) - 4096;
    const auto held = d.product(d.derivedBudget(), {filler}, "another owner's");
    ASSERT_NE(held->state(), gpu::ProductState::Refused);
    const auto sink = w.add(1, cls, kSteps, 6, 3, kStill, kStill);
    w.delivered(1, *sink, 6);
    EXPECT_EQ(d.derivedBudget().used(), filler.bytes);
  }
}

// A frame ahead of the head is too large for what it keeps, and the one product it publishes (the overlay the head
// keeps) is refused by the device: the refusal stands, and is not lost to the second walk, which would read the overlay
// its own claim promises and nobody makes. The walk after it publishes everything, the overlay included.
TEST(TraceLoop, AFrameMadeAgainKeepsARefusal) {
  constexpr std::uint32_t kSteps = 4, kPositions = 3;
  std::uint64_t limit = 0;
  for (const bool tight : {false, true}) {
    SCOPED_TRACE(tight ? "tight" : "roomy");
    gpu::DeviceOptions device;
    device.budgets.frame = limit;
    ShotRig w(false, device, [](EngineOptions& o) { o.narrowStart = false, o.hostProducts = false; });
    const auto until = [](const std::function<bool()>& f) {
      for (int ms = 0; ms < 5000 && !f(); ++ms) std::this_thread::sleep_for(1ms);
      EXPECT_TRUE(f());
    };
    // Position 0 teaches the size, once position 1 is drawn at the size it was first given.
    std::atomic<bool> forced{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      if (segs.front().pos == 0 && !forced.exchange(true)) {
        until([&] { return w.draws("standin.composite") >= 2; });
        d.overflow = true;
        d.scale = 64;
      }
      return d;
    };
    // Position 1 stays the head while position 2 is made. From position 0's commit the device takes nothing, until
    // position 2 has asked for its overlay: its views are kept, so the first of them is sized after that ask.
    std::atomic<std::uint32_t> refused{0};
    EngineTestPeer::onCommitChecked(*w.r.engine, [&](std::uint32_t pos, AttemptId, CommitResult) {
      if (pos == 0) {
        ++refused;
        w.r.w.td->refuseAllocationsAfter(0);
      } else if (pos == 1) {
        until([&] { return refused >= 2; });
      }
    });
    w.onWalk = [&](std::uint32_t pos) {
      if (pos != 2 || refused != 1) return;
      ++refused;
      w.r.w.td->refuseAllocationsAfter(~0ull);
    };
    const auto sink = w.add(1, Class::Master, kSteps, kPositions, 2, kMoving,
                            [](std::uint32_t p) { return std::string(p ? "shared" : "first"); });
    w.delivered(1, *sink, kPositions);
    if (!tight) limit = w.of(1).back().charge * 3 / 4;
    if (tight) {
      EXPECT_EQ(refused, 2u);
      EXPECT_GT(w.of(1).back().units, 1u) << "kept, position 2 is too large: it was published";
      std::uint32_t instances = 0;
      for (const ShotRig::Made& x : w.of(1)) instances += x.pos == 2;
      EXPECT_EQ(instances, 1u) << "a frame was made that reads the overlay nobody made";
      std::uint32_t waits = 0;
      w.r.engine->read([&](const Core& c) {
        for (const auto& [k, p] : c.positionRecords())
          for (const StageNote& n : p.stages) waits += std::get<2>(k) == 2 && n.reason == "a derived product waits for room";
      });
      EXPECT_GE(waits, 1u) << "the overlay was not refused";
    }
    EXPECT_EQ(w.r.w.td->device().errorCount(), 0u);
  }
}

// A view that overflows in a frame of one unit: the frame is drawn again in its own frame, and delivered.
TEST(TraceLoop, AKeptViewThatOverflowsRetriesItsFrame) {
  for (const bool recycle : {false, true}) {
    SCOPED_TRACE(recycle ? "recycled" : "kept");
    constexpr std::uint32_t kSteps = 4;
    ShotRig w(recycle);
    std::atomic<bool> forced{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      for (const SubmittedSegment& s : segs)
        if (s.pos == 2 && !s.readbacks.empty() && !forced.exchange(true)) d.overflow = true;
      return d;
    };
    const auto sink = w.add(1, Class::Master, kSteps, 6, 3, kMoving, kStill);
    w.delivered(1, *sink, 6);
    ASSERT_TRUE(forced);
    std::uint32_t retries = 0;
    for (const ShotRig::Made& x : w.of(1)) retries += x.retry;
    EXPECT_GE(retries, 1u);
  }
}

// A shot's first frame keeps its products for a retry, and so does the first after one that was drawn again; the others keep
// their roots alone, and so do all where two that keep everything would not fit at once. Each is delivered either way.
TEST(TraceLoop, AFrameKeepsForARetryWhereItsShotIsNotSettled) {
  std::uint64_t limit = 0;
  for (const bool tight : {false, true}) {
    SCOPED_TRACE(tight ? "tight" : "roomy");
    gpu::DeviceOptions device;
    device.budgets.frame = limit;
    // Lifetimes matter only where memory is shared by them and the queue's memory, which each frame keeps to itself, is off.
    device.shareMemory = true;
    device.queueMemory = false;
    ShotRig w(false, device);
    std::atomic<bool> forced{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      for (const SubmittedSegment& s : segs)
        if (s.pos == 2 && !s.readbacks.empty() && !forced.exchange(true)) d.overflow = true;
      return d;
    };
    const auto sink = w.add(1, Class::Master, /*steps=*/4, /*positions=*/6, /*window=*/1, kMoving, kStill);
    w.delivered(1, *sink, 6);
    ASSERT_TRUE(forced);
    std::vector<std::uint32_t> kept(6);
    std::uint64_t charge = 0;
    std::uint32_t again = 0;
    for (const ShotRig::Made& x : w.of(1)) {
      if (x.retry) {
        ++again;
        EXPECT_EQ(x.kept, kept[x.pos]) << "a retry goes as its attempt does";
      } else {
        kept[x.pos] = x.kept;
        if (x.pos == 0) charge = x.charge;
      }
    }
    EXPECT_GE(again, 1u);
    // The roots of a frame lie in its last segment here, where nothing is marked.
    const bool all[] = {!tight, false, false, !tight, false, false};
    for (std::size_t p = 0; p < kept.size(); ++p) EXPECT_EQ(kept[p] > 0, all[p]) << "position " << p;
    limit = charge * 7 / 4;
  }
}

// The one way an admitted frame is refused a stream region for want of room. An edit publishes its view; the view's pool
// overflows, so the product is rejected, and the store has no room for a new one beside it. The retry's kept frame then
// draws the view itself, and needs regions it never had, while the device has no memory for them. That costs the position one
// cold attempt, whose fresh frame has all its regions from its admission.
TEST(TraceLoop, ARegionRefusedToAKeptFrameCostsOneColdAttempt) {
  std::vector<std::uint64_t> plain;
  for (const bool full : {false, true}) {
    SCOPED_TRACE(full ? "no memory" : "room");
    std::atomic<std::uint32_t> kept{0};  // retries whose kept frame lacks a region
    std::atomic<bool> forced{false};
    std::vector<std::shared_ptr<gpu::Frame>> others;
    std::atomic<bool> taken{false};
    std::shared_ptr<gpu::Product> rest;
    ShotRig* rig = nullptr;
    const auto lacks = [&](JobId, AttemptId, const graph::Unit& u) {
      std::vector<std::uint64_t> sizes;
      std::uint64_t all = 0;
      if (u.continues)
        for (const gpu::SlotDecl& d : u.graph.slots)
          if (d.own == gpu::Ownership::FrameLocal && d.kind == gpu::SlotKind::Bytes && d.memory == gpu::Memory::Stream &&
              !u.written.contains(d.key))
            sizes.push_back(d.bytes), all += (d.bytes + 255) & ~std::uint64_t(255);
      if (sizes.empty()) return false;
      if (kept++ || !full) return false;
      sizes.push_back(all);
      // On a thread of its own: a pool thread admits nothing. Every idle chunk that could serve is taken, then the device
      // gives no more.
      std::thread([&] {
        gpu::Device& d = rig->r.w.td->device();
        for (const std::uint64_t bytes : sizes)
          for (int i = 0; i < 4; ++i)
            if (gpu::Admission a = d.admit(d.frameBudget(), {.stream = bytes, .surfaces = {}}); a.frame) others.push_back(a.frame);
        taken = true;
        rig->r.w.td->refuseAllocationsAfter(0);
      }).join();
      return false;
    };
    gpu::DeviceOptions device;
    device.budgets.derived = 1 << 20;
    ShotRig w(false, device, [&](EngineOptions& o) {
      o.refusePrepare = lacks;
      o.onInstance = [&, inner = o.onInstance](JobId job, std::uint32_t pos, bool retry, const graph::Instance& i) {
        inner(job, pos, retry, i);
        if (retry || !taken) return;  // the cold attempt, before its frames are asked for
        others.clear();
        rig->r.w.td->refuseAllocationsAfter(~std::uint64_t(0));
      };
    });
    rig = &w;
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      for (const SubmittedSegment& s : segs)
        if (s.producer && !s.readbacks.empty() && !forced.exchange(true)) {
          d.overflow = true;
          gpu::Device& dev = w.r.w.td->device();
          gpu::ComponentDesc c;
          c.kind = gpu::SlotKind::Bytes;
          c.bytes = dev.derivedBudget().limit() - dev.derivedBudget().used();
          rest = dev.product(dev.derivedBudget(), {c}, "the rest of the store");
        }
      return d;
    };
    const auto sink = w.add(1, Class::Edit, /*steps=*/1, 1, 1, kStill, kStill);
    w.delivered(1, *sink, 1);
    ASSERT_TRUE(forced);
    EXPECT_EQ(kept, 1u) << "no kept frame lacked a region";
    std::uint32_t refused = 0, before = 0;
    w.r.engine->read([&](const Core& c) {
      for (const StageNote& n : c.positionRecords().at(Core::positionKey(1, 0, 0)).stages)
        refused += !n.done && n.reason.find("holds no stream region") != std::string::npos;
      for (const auto& [id, a] : c.attemptRecords()) before += a.cause == Cause::RefusedBeforeRecord;
      EXPECT_EQ(counters(c).retries, 1u);
      EXPECT_EQ(counters(c).cold, full ? 1u : 0u);
      EXPECT_EQ(c.attemptRecords().size(), full ? 2u : 1u);
    });
    EXPECT_EQ(refused, full ? 1u : 0u);
    EXPECT_EQ(before, full ? 1u : 0u);  // of the position's retryLimit
    EXPECT_EQ(w.r.w.td->device().errorCount(), 0u);
    if (full) EXPECT_EQ(sink->keys(), plain);
    else plain = sink->keys();
    rest.reset();
  }
}

// The conservative scheduler on the trace device (M2's baseline): two jobs, one attempt at a time, every position
// committed in order.
TEST(TraceLoop, ConservativeScheduler) {
  Rig r(/*jitterUs=*/200, /*shuffle=*/9, /*threads=*/4);
  r.reopen([](EngineOptions& o) { o.core.conservative = true; });
  auto master = std::make_shared<TestSink>(0, Consumer::Eager);
  auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  r.engine->add(jobAt(r, 50, Class::Master, 64, 8, 4, master));
  r.engine->add(jobAt(r, 51, Class::Edit, 64, 3, 3, edit));
  for (JobId j : {JobId(50), JobId(51)}) {
    ASSERT_TRUE(r.engine->wait(j, 60s));
    EXPECT_EQ(r.engine->failure(j), Failure::None) << r.engine->failureText(j);
  }
  for (const auto& [s, n] : {std::make_pair(master, 8u), std::make_pair(edit, 3u)}) {
    const std::vector<std::uint32_t> got = s->committed();
    ASSERT_EQ(got.size(), n);
    for (std::uint32_t k = 0; k < n; ++k) EXPECT_EQ(got[k], k);
  }
}

// ---- The pool's size, the default window, and what goes first ---------------------------------------------------------

// The pool takes the CPUs the process may run on, less three threads that run beside it, and never fewer than 3; a
// named count stands.
TEST(TraceLoop, ThePoolFollowsTheMachine) {
  EXPECT_EQ(defaultPoolThreads(1), 3u);
  EXPECT_EQ(defaultPoolThreads(6), 3u);
  EXPECT_EQ(defaultPoolThreads(7), 4u);
  EXPECT_EQ(defaultPoolThreads(16), 13u);
  const std::uint32_t cpus = usableCpus();
  EXPECT_GE(cpus, 1u);
#if defined(__linux__)
  std::thread([] {  // its own thread, so the test's keeps its CPUs
    cpu_set_t now, one;
    ASSERT_EQ(sched_getaffinity(0, sizeof now, &now), 0);
    CPU_ZERO(&one);
    for (int c = 0; c < CPU_SETSIZE && !CPU_COUNT(&one); ++c)
      if (CPU_ISSET(c, &now)) CPU_SET(c, &one);
    ASSERT_EQ(sched_setaffinity(0, sizeof one, &one), 0);
    EXPECT_EQ(usableCpus(), 1u);
  }).join();
#endif
  Rig r;
  r.reopen([](EngineOptions& o) { o.poolThreads = 5; });
  EXPECT_EQ(r.engine->poolThreads(), 5u);
  r.reopen([](EngineOptions& o) { o.poolThreads = 0; });
  EXPECT_EQ(r.engine->poolThreads(), defaultPoolThreads(cpus));
}

// A job that names no window has as many frames in flight as defaultWindow says for the pool, and one that names one has that many.
TEST(TraceLoop, TheDefaultWindowFollowsThePool) {
#ifdef __APPLE__
  constexpr std::uint32_t kWide = 26;
#else
  constexpr std::uint32_t kWide = 16;
#endif
  EXPECT_EQ(defaultWindow(13, 1), kWide);
  EXPECT_EQ(defaultWindow(13, 2), kWide / 2);
  EXPECT_EQ(defaultWindow(1, 1), 4u);
  EXPECT_EQ(defaultWindow(8, 8), 4u);
  EXPECT_EQ(EngineJob{}.spec.window, 0u);
  for (const std::uint32_t named : {0u, 2u}) {
    SCOPED_TRACE(named);
    ShotRig w(false, {}, [](EngineOptions& o) { o.narrowStart = false; });
    std::atomic<bool> free{false};
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      while (!free) std::this_thread::sleep_for(1ms);
      return Decision{};
    };
    const std::uint32_t want = named ? named : defaultWindow(ShotRig::kPools, 1);
    const auto sink = w.add(1, Class::Master, 1, 12, named, kMoving, kStill);
    const auto attempts = [&] { return w.r.engine->holding().attempts; };
    EXPECT_TRUE(within(5s, [&] { return attempts() == want; })) << attempts();
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(attempts(), want);
    free = true;
    w.delivered(1, *sink, 12);
  }
}

// At any window a job's first position goes alone until its clean verdict: while it is described, made and drawn, no later
// one begins. A frame can overflow more than once, each time by a pool that the one before hid. So a scene whose sizes
// nobody has learned loses one frame to them, and not the window's.
TEST(TraceLoop, AStreamsFirstFrameGoesAlone) {
  struct Logged final : JobSource {
    std::shared_ptr<JobSource> of;
    std::function<void(std::uint32_t)> on;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      on(pos);
      return of->describe(s, pos);
    }
  };
  for (const std::uint32_t window : {4u, 16u, 26u}) {
    SCOPED_TRACE(window);
    std::mutex m;
    std::vector<std::uint32_t> began;  // the positions described, in order
    std::set<std::uint32_t> byThen;    // those whose frames were made by the first one's end
    std::uint32_t draws = 0;                   // of the first frame
    ShotRig w;
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
      Decision d;
      if (segs.front().pos) return d;
      std::this_thread::sleep_for(20ms);  // an open window's frames would be made meanwhile
      for (const ShotRig::Made& x : w.of(1)) byThen.insert(x.pos);
      std::lock_guard l(m);
      d.overflow = draws < 2;
      d.scale = 64 << draws++;
      return d;
    };
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, 40, window, sink);
    auto source = std::make_shared<Logged>();
    source->of = std::make_shared<ShotSource>(w.r, *j.preset, 4, 40, kMoving, kMoving);
    source->on = [&](std::uint32_t pos) {
      std::lock_guard l(m);
      began.push_back(pos);
    };
    j.source = source;
    w.r.engine->add(std::move(j));
    w.delivered(1, *sink, 40);
    std::lock_guard l(m);
    EXPECT_EQ(draws, 3u);
    EXPECT_EQ(byThen, std::set<std::uint32_t>{0});
    EXPECT_EQ(began.size(), 40u);
  }
}

// A frame may be drawn again once for each of its stages, eight times (Config::retryLimit). One that shows another frame has
// that one's stages too, so twice as often, and one that never fits ends by name then.
TEST(TraceLoop, AFrameThatShowsAnotherMayRetryForTheStagesOfBoth) {
  struct Showing : JobSource {
    std::shared_ptr<ShotSource> of;
    std::size_t pictures = 1;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      auto d = std::make_shared<Described>(*of->describe(s, pos));
      while (d->contexts.size() < pictures) d->contexts.push_back(d->contexts.front());
      return d;
    }
  };
  struct Case { std::size_t pictures; std::uint32_t short_of, draws; Failure end; };
  for (const auto [pictures, short_of, drawn, end] : {Case{1, 11, 9, Failure::RetryLimit}, Case{2, 11, 12, Failure::None}, Case{2, UINT32_MAX, 17, Failure::RetryLimit}}) {
    SCOPED_TRACE(testing::Message() << pictures << " frames, too small " << short_of << " times");
    std::atomic<std::uint32_t> draws{0};
    ShotRig w;
    w.r.gpu->decide = [&, short_of](const std::vector<SubmittedSegment>&) {
      Decision d;
      const std::uint32_t n = draws++;
      d.overflow = n < short_of;
      d.scale = 64 * (n + 1);
      return d;
    };
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, 1, 1, sink);
    auto source = std::make_shared<Showing>();
    source->of = std::make_shared<ShotSource>(w.r, *j.preset, 4, 1, kMoving, kMoving);
    source->pictures = pictures;
    j.source = source;
    w.r.engine->add(std::move(j));
    ASSERT_TRUE(w.r.engine->wait(1, 30s));
    EXPECT_EQ(w.r.engine->failure(1), end) << w.r.engine->failureText(1);
    EXPECT_EQ(draws, drawn);
  }
}

// A stream that is told of its positions while they are drawn, and runs dry between.
TEST(TraceLoop, AnOpenStreamIsDrawnAsItGrows) {
  Rig r;
  r.start(0, 4, 0, Consumer::Eager, {}, true);
  const auto nothingHeld = [&] {
    const auto h = r.engine->holding();
    return !h.attempts && !r.w.td->device().frameBudget().used();
  };
  std::uint32_t told = 0;
  for (const std::uint32_t more : {1u, 6u}) {
    r.engine->extend(kJob, 0, {.positions = told += more});
    EXPECT_TRUE(within(20s, [&] { return r.sink->committed().size() == told; })) << r.sink->committed().size();
    EXPECT_TRUE(within(5s, nothingHeld)) << r.engine->holding().attempts;
    EXPECT_FALSE(r.engine->wait(kJob, 20ms));
    EXPECT_FALSE(r.sink->finished());
  }
  // Dry, it holds up nobody: an author's picture, then another master.
  for (const Class cls : {Class::Edit, Class::Master}) {
    const JobId id = kJob + 1 + JobId(cls);
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    r.engine->add(r.job(id, cls, {2, 0}, 4, sink));
    EXPECT_TRUE(r.engine->wait(id, 20s));
    EXPECT_TRUE(r.engine->settle(id, 10s));
    EXPECT_EQ(sink->committed().size(), 2u);
  }
  for (int i = 0; i < 3; ++i) r.engine->extend(kJob, 0, {.positions = ++told});  // while the one before is drawn
  r.engine->extend(kJob, 0, {.positions = told, .last = true});
  r.engine->extend(kJob, 0, {.positions = told + 2});  // too late
  ASSERT_EQ(r.end(), Failure::None);
  checkCommitted(r, told);
  r.engine->extend(kJob, 0, {.positions = told + 4, .last = true});  // of a job that has ended
  EXPECT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.sink->committed().size(), told);
}

// A window wider than the frame budget holds: every frame is delivered, nothing is drawn again for it, and what asks for
// room in vain holds none. One pool thread, so the walks end in the order of their frames. With more, those of later
// frames can end first and take all the room; the first frame then takes it back from them (Core::winnerCover), and one
// that was recorded is drawn again, as it must be.
TEST(TraceLoop, AWindowWiderThanTheBudgetHoldsDelivers) {
  constexpr std::uint32_t kSteps = 4, kPositions = 80, kFit = 8;
  std::uint64_t one = 0;
  {
    ShotRig w;
    const auto sink = w.add(1, Class::Master, kSteps, 1, 1, kMoving, kStill);
    w.delivered(1, *sink, 1);
    one = w.of(1).back().charge;
  }
  std::uint64_t retries[2] = {}, drawn[2] = {};
  for (const std::uint32_t window : {4u, 26u}) {
    SCOPED_TRACE(window);
    gpu::DeviceOptions device;
    device.budgets.frame = kFit * one;
    ShotRig w(false, device, [](EngineOptions& o) { o.poolThreads = 1; });
    const auto sink = w.add(1, Class::Master, kSteps, kPositions, window, kMoving, kStill);
    w.delivered(1, *sink, kPositions);
    CoreCounters c;
    w.r.engine->read([&](const Core& core) { c = counters(core); });
    std::printf("[trace] WideWindow %u where %u frames fit: %.2f admissions asked a frame, %llu retries, %llu cold, %llu "
                "revoked, %.2f views drawn a frame\n",
                window, kFit, double(c.masterAdmits) / kPositions, (unsigned long long)c.retries, (unsigned long long)c.cold,
                (unsigned long long)c.revocations, double(w.draws("standin.abuf")) / kPositions);
    EXPECT_EQ(c.revocations, 0u);
    retries[window != 4] = c.retries;
    drawn[window != 4] = w.draws("standin.abuf");
  }
  EXPECT_LE(retries[1], retries[0]);
  EXPECT_EQ(drawn[0], kSteps * kPositions);
  EXPECT_EQ(drawn[1], drawn[0]) << "frames were drawn that had no room";
}

// Frames that each take most of T_q and share nothing (a reader waits until its product is trusted): with the engine's
// rule the GPU finds one waiting whenever one ends, and never two; under T_q alone it runs dry behind every frame.
TEST(TraceLoop, OneFrameWaitsBehindTheRunningOne) {
  constexpr std::uint32_t kPositions = 24;
  for (const std::uint32_t ahead : {0u, 1u}) {
    SCOPED_TRACE(ahead);
    std::atomic<std::uint32_t> submitted{0}, dry{0}, most{0};
    ShotRig w(false, {}, [&](EngineOptions& o) {
      o.mastersAhead = ahead;
      o.onSubmitted = [&, before = std::move(o.onSubmitted)](gpu::Serial s, const std::vector<SubmittedSegment>& segs) {
        ++submitted;
        before(s, segs);
      };
    });
    std::uint32_t done = 0;  // the GPU thread's
    w.r.gpu->decide = [&](const std::vector<SubmittedSegment>&) {
      if (done && done + 1 < kPositions) dry += !within(ahead ? 5000ms : 20ms, [&] { return submitted >= done + 2; });
      std::this_thread::sleep_for(1ms);  // a third would come
      most = std::max(most.load(), submitted - done);
      ++done;
      return Decision{};
    };
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w.r, 1, Class::Master, 64, kPositions, 8, sink);
    j.source = std::make_shared<ShotSource>(w.r, *j.preset, 1, kPositions, kMoving, kMoving);
    j.estimateNs = 3'000'000;
    w.r.engine->add(std::move(j));
    w.delivered(1, *sink, kPositions);
    EXPECT_EQ(most, 1 + ahead);
    EXPECT_EQ(dry, ahead ? 0u : kPositions - 2);  // but the first, which goes alone, and the last
  }
}

// The pool takes an edit's tasks before a master's that have waited longer: with both threads held inside a master's
// descriptions and the rest of its window queued, the edit that comes then is described next. (The master's first
// two positions pass: its window opens behind them.)
TEST(TraceLoop, AnEditsTasksGoFirst) {
  struct Gated final : JobSource {
    std::shared_ptr<JobSource> of;
    JobId job = 0;
    std::mutex* m = nullptr;
    std::vector<JobId>* began = nullptr;
    std::atomic<std::size_t>* free = nullptr;
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      if (job == 1 && pos < 2) return of->describe(s, pos);
      std::size_t at = 0;
      {
        std::lock_guard l(*m);
        at = began->size();
        began->push_back(job);
      }
      while (*free <= at) std::this_thread::sleep_for(1ms);
      return of->describe(s, pos);
    }
  };
  constexpr std::uint32_t kWindow = 16;
  std::mutex m;
  std::vector<JobId> began;
  std::atomic<std::size_t> free{0};  // the described ones that go on, in the order they began
  Rig r;
  r.reopen([](EngineOptions& o) { o.poolThreads = 2; });
  r.gpu->start();
  struct Opener {
    std::atomic<std::size_t>& free;
    ~Opener() { free = ~std::size_t(0); }
  } opener{free};  // the pool is let go of on every exit
  const auto add = [&](JobId id, Class cls, std::uint32_t positions) {
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, cls, 64, positions, kWindow, sink);
    auto g = std::make_shared<Gated>();
    g->of = j.source, g->job = id, g->m = &m, g->began = &began, g->free = &free;
    j.source = g;
    r.engine->add(std::move(j));
    return sink;
  };
  const auto master = add(1, Class::Master, kWindow);
  ASSERT_TRUE(within(5s, [&] { return EngineTestPeer::queued(*r.engine).second >= kWindow - 3; }));  // the window is open
  ASSERT_TRUE(within(5s, [&] {
    std::lock_guard l(m);
    return began.size() == 2;
  }));
  const auto edit = add(2, Class::Edit, 1);
  const bool ahead = within(5s, [&] { return EngineTestPeer::queued(*r.engine).first == 1; });
  EXPECT_TRUE(ahead) << "the edit's task waits behind the master's";
  free = 1;  // one thread goes on, and what it takes next is the third that begins
  EXPECT_TRUE(within(5s, [&] {
    std::lock_guard l(m);
    return began.size() > 2;
  }));
  free = ~std::size_t(0);
  for (const JobId id : {JobId(1), JobId(2)}) {
    ASSERT_TRUE(r.engine->wait(id, 30s));
    EXPECT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
  }
  EXPECT_EQ(master->committed().size(), kWindow);
  EXPECT_EQ(edit->committed().size(), 1u);
  std::lock_guard l(m);
  ASSERT_GT(began.size(), 2u);
  EXPECT_EQ(began[2], 2u) << "the edit was described after master tasks that had only waited longer";
}

// While an edit job is live, and for the reserve's linger after it, the pool keeps one thread from the masters' tasks:
// whatever holds the others, an edit's whole job runs on it, and finished frames are destroyed on it. With no edit around the masters have every thread.
struct KeptThread : ::testing::Test {
  std::atomic<std::uint32_t> held{0};  // master descriptions begun, each of which holds its thread
  std::atomic<bool> letMasters{false}, letEdit{false}, editAtSink{false};
  std::atomic<bool> recording{false}, letRecord{false}, destroyed{false};
  std::optional<ShotRig> w;  // the first to go: its threads use what is above
  ~KeptThread() override { letMasters = letEdit = letRecord = true; }
  void open(std::uint32_t threads, std::uint64_t lingerNs = 0, bool publishAll = false) {
    w.emplace(false, gpu::DeviceOptions{}, [&](EngineOptions& o) {
      o.narrowStart = false, o.poolThreads = threads, o.core.reserveLingerNs = lingerNs, o.publishAll = publishAll;
    });
  }
  // A master of `positions`, those from `from` on holding the thread that describes them.
  std::shared_ptr<TestSink> master(std::uint32_t positions, std::uint32_t from) {
    struct Holding final : JobSource {
      std::shared_ptr<JobSource> rest;
      KeptThread* t = nullptr;
      std::uint32_t from = 0;
      std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
        if (pos >= from) {
          ++t->held;
          within(20s, [&] { return t->letMasters.load(); });
        }
        return rest->describe(s, pos);
      }
    };
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(w->r, 1, Class::Master, 64, positions, positions, sink);
    auto h = std::make_shared<Holding>();
    h->rest = std::make_shared<ShotSource>(w->r, *j.preset, 1, positions, kMoving, kMoving);
    h->t = this, h->from = from;
    j.source = h;
    w->r.engine->add(std::move(j));
    return sink;
  }
  // An edit job that stays live, and holds no thread of the pool: its sink keeps its one frame.
  void liveEdit() {
    w->add(2, Class::Edit, 1, 1, 1, named("live"), named("live"), 64, [&](const Output&) {
      editAtSink = true;
      within(20s, [&] { return letEdit.load(); });
    });
    ASSERT_TRUE(within(10s, [&] { return editAtSink.load(); }));
  }
  std::size_t waiting() { return EngineTestPeer::queued(*w->r.engine).second; }
};

TEST_F(KeptThread, MastersHaveEveryThreadWithNoEdit) {
  open(3);
  const auto sink = master(6, 0);
  EXPECT_TRUE(within(10s, [&] { return held == 3; }));
  letMasters = true;
  w->delivered(1, *sink, 6);
}

TEST_F(KeptThread, AnEditRunsBesideMastersThatHoldTheOthers) {
  constexpr std::uint64_t kLinger = 200'000'000;
  open(3, kLinger);
  liveEdit();
  const auto sink = master(6, 0);
  ASSERT_TRUE(within(10s, [&] { return held == 2 && waiting() == 4; }));
  const auto edit = w->add(3, Class::Edit, 2, 3, 3, kMoving, kMoving);
  ASSERT_TRUE(w->r.engine->wait(3, 10s)) << "the edit waited for a master's task to end";
  EXPECT_EQ(edit->committed().size(), 3u);
  EngineTestPeer::queueOver(*w->r.engine, [&] { destroyed = true; });
  EXPECT_TRUE(within(10s, [&] { return destroyed.load(); })) << "what is over waited for a master's task to end";
  EXPECT_EQ(held, 2u) << "a master's task took the thread kept for the edits";
  // The last edit ends. Its thread goes to the masters once the linger is over, though nothing else happens.
  const auto from = std::chrono::steady_clock::now();
  letEdit = true;
  EXPECT_TRUE(within(10s, [&] { return held == 3; })) << "the kept thread did not go back to the masters";
  EXPECT_GE(std::chrono::steady_clock::now() - from, std::chrono::nanoseconds(kLinger));
  letMasters = true;
  w->delivered(1, *sink, 6);
}

// The kept thread also runs a master's submit: its order is settled, and an edit can be waiting for what it draws. Here
// the edit is described while the submit of the view it reads is granted and still queued, and no other thread is free.
TEST_F(KeptThread, AnEditReadsWhatAQueuedSubmitDraws) {
  open(3, 0, /*publishAll=*/true);
  w->onRecord = [&](const std::string& id) {
    if (id != "standin.encode" || recording.exchange(true)) return;
    within(20s, [&] { return letRecord.load(); });
  };
  // One thread records the last of the master's first frame, which one submit takes, and its second holds another.
  const auto sink = master(2, 1);
  ASSERT_TRUE(within(10s, [&] { return recording && held == 1; }));
  // Describing the edit's frame, the kept thread waits until that frame is recorded and its submit is queued. The thread
  // that recorded it goes to a backlog of what is over, and stays there.
  const auto edit = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob j = jobAt(w->r, 2, Class::Edit, 64, 1, 1, edit);
  j.source = std::make_shared<HookedSource>(
      std::make_shared<ShotSource>(w->r, *j.preset, 1, 1, kMoving, named("the edit's")), 0, [&] {
        for (int k = 0; k < 4; ++k)
          EngineTestPeer::queueOver(*w->r.engine, [&] {
            if (!destroyed.exchange(true)) within(20s, [&] { return letMasters.load(); });
          });
        letRecord = true;
        EXPECT_TRUE(within(10s, [&] { return EngineTestPeer::queued(*w->r.engine).first == 1; }))
            << "the submit is not queued";
      });
  w->r.engine->add(std::move(j));
  EXPECT_TRUE(w->r.engine->wait(2, 10s)) << "the edit waited for a held thread";
  EXPECT_EQ(edit->committed().size(), 1u);
  EXPECT_EQ(w->draws("standin.abuf"), 1u) << "the edit drew the master's view again";
  EXPECT_EQ(held, 1u);
  letMasters = true;
  w->delivered(1, *sink, 2);
}

// Such a job would never end, and its edit would hold the thread back for good.
TEST_F(KeptThread, AJobWithNoStreamIsRefused) {
  open(3);
  EngineJob j = jobAt(w->r, 2, Class::Edit, 64, 1, 1, nullptr);
  j.source = std::make_shared<ShotSource>(w->r, *j.preset, 1, 1, kMoving, kMoving);
  j.spec.streams.clear(), j.sinks.clear();
  w->r.engine->add(std::move(j));
  ASSERT_TRUE(w->r.engine->wait(2, 10s));
  EXPECT_EQ(w->r.engine->failureText(2), "the job has no stream");
  const auto sink = master(3, 0);
  EXPECT_TRUE(within(10s, [&] { return held == 3; }));
  letMasters = true;
  w->delivered(1, *sink, 3);
}

TEST_F(KeptThread, APoolOfOneKeepsNone) {
  open(1);
  liveEdit();
  letMasters = true;
  const auto sink = master(3, 0);
  EXPECT_TRUE(within(10s, [&] { return sink->committed().size() == 3; })) << "no thread runs the master";
  letEdit = true;
  w->delivered(1, *sink, 3);
}

// S6's estimates (the table alone): a shape never seen is T_q; a completion past twice the estimate replaces it, any
// other moves it a quarter of the way (a fall decays it); a pack's busy interval is shared by its units' estimates, and
// the queue is busy from the later of the previous completion and the submission.
TEST(Estimates, LearnedPerShapeReplacedOnOvershoot) {
  Estimates est(4'000'000);
  const Estimates::Key a{1, 0, 1024}, b{1, 1, 1024}, c{2, 0, 1024}, d{1, 0, 4096};
  EXPECT_EQ(est.get(a), 4'000'000u);
  est.complete({a}, 1'000, 101'000);  // idle queue: from the submission
  EXPECT_EQ(est.get(a), 100'000u);
  est.complete({a}, 50'000, 221'000);  // busy: from the previous completion (101'000), 120 us
  EXPECT_EQ(est.get(a), 105'000u);
  est.complete({a}, 300'000, 800'000);  // 500 us: beyond twice the estimate, replaced
  EXPECT_EQ(est.get(a), 500'000u);
  est.complete({a}, 900'000, 1'000'000);  // 100 us: a fall, decayed a quarter of the way
  EXPECT_EQ(est.get(a), 400'000u);
  est.learn(b, 100'000);
  est.learn(c, 300'000);
  est.complete({b, c}, 2'000'000, 2'400'000);  // 400 us shared 1:3
  EXPECT_EQ(est.get(b), 100'000u);
  EXPECT_EQ(est.get(c), 300'000u);
  EXPECT_EQ(est.get(d), 4'000'000u);  // another extent of the same plan and unit is another shape
  EXPECT_FALSE(est.seen(d));
}

// The engine learns them: a job with no fixed estimate submits its first unit on the T_q a shape never seen takes, and
// later units on what the completions taught (nonzero, below T_q on the trace device's fast completions).
TEST(TraceLoop, EstimatesLearnedFromCompletions) {
  Rig r(/*jitterUs=*/200, /*shuffle=*/0, /*threads=*/3);
  auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  r.gpu->start();
  EngineJob j = jobAt(r, 60, Class::Master, 64, 12, 1, sink);
  j.estimateNs = 0;
  r.engine->add(std::move(j));
  ASSERT_TRUE(r.engine->wait(60, 60s));
  EXPECT_EQ(r.engine->failure(60), Failure::None) << r.engine->failureText(60);
  EXPECT_EQ(sink->committed().size(), 12u);
  EXPECT_GT(r.engine->learnedShapes(), 0u) << "no completion taught an estimate";
  r.engine->read([&](const Core& c) {
    // With learned estimates under T_q the backlog lets more than one master submission be queued at once.
    std::printf("[trace] %-34s grants %llu credit waits %llu\n", "EstimatesLearnedFromCompletions",
                (unsigned long long)counters(c).grants, (unsigned long long)counters(c).creditWaits);
  });
}


// ---- A lone bind refusal whose room sits in a free the backend still holds ------------------------------------------

// The shape (Core::onRecorded's Refusal::Bind with no other job): a position alone on the device
// whose record asks a chunk past its frame's admission, refused uncounted at the frame pool's bound, while the room it
// needs is idle memory the reclaim step freed and the backend still holds (holdFrees: Retired::after undelivered).
// On this layer the record-time chunk is a retry round's: Frame::grow(kWholeFrame) charges the budget and takes no
// chunk, so the grown block's chunk is asked at record (FrameImpl::allocBlock, newChunk); a round 0 record fits the
// chunks its admission took (admitOnce: one per part of Device::need).
//
// The setup: a device with no reclaim thread (only the core asks the reclaim step) and a frame budget of a warm frame's
// chunks, a lone frame's and a small extra chunk. Pressure steps free the warm job's idle
// chunks while frees are held until serial `last + past`, and a chunk of 4096 while they are held until the lone job's
// first submission. A single large overflow requires a fresh chunk at record while the warm chunks still count.
// Several smaller overflows on #455 borrow from previous rounds and can hit LoansEnd instead of a bind wait.
struct HeldFreeRun {
  Failure failure = Failure::None;
  std::string text;
  bool ended = false;
  std::uint64_t bindRefusals = 0;
};

HeldFreeRun loneBindWithHeldFree(std::uint32_t past, const char* name, std::chrono::milliseconds bound = 20s,
                                 Mutation mutation = Mutation::None) {
  HeldFreeRun out;
  constexpr std::uint32_t kSide = 64, kWarm = 128;
  constexpr std::uint64_t kGrowth = 4096;
  const std::uint64_t warmBytes = frameBytesAt(kWarm), loneBytes = frameBytesAt(kSide);
  gpu::DeviceOptions o;
  o.reclaimThread = false;
  o.budgets.frame = warmBytes + loneBytes + kGrowth;
  Rig r(0, 0, 3, 0, {}, false, o);
  if (mutation != Mutation::None) r.reopen([&](EngineOptions& eo) { eo.core.mutation = mutation; });
  gpu::trace::TraceDevice& td = *r.w.td;
  gpu::Device& dev = td.device();
  std::atomic<std::uint32_t> overflows{0};
  r.gpu->decide = [&](const std::vector<SubmittedSegment>& segs) {
    Decision d;
    for (const SubmittedSegment& s : segs)
      if (s.job == 81 && s.producer && !s.readbacks.empty() && s.round == 0 && !overflows) {
        d.overflow = true;
        d.scale = 7;  // the least whose retry asks more than the rounding of its frame's chunks left spare
        ++overflows;
      }
    return d;
  };
  r.gpu->start();
  auto warm = std::make_shared<TestSink>(0, Consumer::Eager);
  r.engine->add(jobAt(r, 80, Class::Master, kWarm, 1, 1, warm));
  EXPECT_TRUE(r.engine->wait(80, 30s));
  EXPECT_EQ(r.engine->failure(80), Failure::None) << r.engine->failureText(80);
  EXPECT_TRUE(r.engine->settle(10s));
  const std::vector<gpu::Serial> before = td.submitted();
  const gpu::Serial last = dev.mark();  // the engine's marks take serials too, and `last + 1` is a submission's
  // A refused admission trims only its batch on #455. Lowering the root below every idle
  // chunk sends the entire fixture to its free, including sizes the next frame could borrow.
  const auto pressureStep = [&] {
    dev.frameBudget().setLimit(0);
    const auto step = dev.reclaim();
    dev.frameBudget().setLimit(o.budgets.frame);
    EXPECT_TRUE(step.allowed);
    EXPECT_EQ(step.freed(), 0u);
  };
  // The warm frame's chunks: held until serial `last + past`.
  td.holdFrees(last + past);
  pressureStep();
  const std::uint64_t held = td.heldFrees();
  // A small return alone cannot pay the placement. The past-the-loop case must survive that wake too.
  {
    gpu::Reservation one{};
    one.scratch = kGrowth;
    gpu::Admission a = dev.admit(dev.frameBudget(), one);
    EXPECT_TRUE(a.frame) << a.what;
    if (a.frame) a.frame->release();
  }
  td.holdFrees(last + 1);
  pressureStep();
  td.holdFrees(0);
  const gpu::trace::TraceDevice::FramePool fp0 = td.framePool();
  std::printf("[trace] %-34s warm %llu lone %llu: held frees %llu until %llu (and %llu until %llu), pool chunks %llu "
              "bytes %llu idle %llu limit %llu\n",
              name, (unsigned long long)warmBytes, (unsigned long long)loneBytes, (unsigned long long)held,
              (unsigned long long)(last + past), (unsigned long long)(td.heldFrees() - held),
              (unsigned long long)(last + 1), (unsigned long long)fp0.chunks, (unsigned long long)fp0.bytes,
              (unsigned long long)fp0.idleChunks, (unsigned long long)fp0.limit);
  EXPECT_GT(held, 0u) << "no free was held";
  EXPECT_EQ(fp0.idleChunks, 0u);
  auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  r.engine->add(jobAt(r, 81, Class::Master, kSide, 1, 1, sink));
  out.ended = r.engine->wait(81, bound);
  if (!out.ended) r.engine->read([&](const Core& c) { std::printf("%s", c.describe().substr(0, 3000).c_str()); });
  out.failure = r.engine->failure(81);
  out.text = r.engine->failureText(81);
  const gpu::trace::TraceDevice::FramePool fp = td.framePool();
  std::uint64_t reclaims = 0, bindWaits = 0, bindWakes = 0, cold = 0, retries = 0;
  r.engine->read([&](const Core& c) {
    const Core::Counters& k = counters(c);
    reclaims = k.reclaims, out.bindRefusals = k.bindRefusals, bindWaits = k.bindWaits, bindWakes = k.bindWakes;
    cold = k.cold, retries = k.retries;
  });
  std::printf("[trace] %-34s ended %d failure %s overflows %u reclaims %llu bindRefusals %llu bindWaits %llu bindWakes "
              "%llu cold %llu retries %llu submitted %zu (after the warm job's %zu) pool chunks %llu bytes %llu idle "
              "%llu freed %llu\n",
              name, int(out.ended), loop::name(out.failure), overflows.load(), (unsigned long long)reclaims,
              (unsigned long long)out.bindRefusals, (unsigned long long)bindWaits, (unsigned long long)bindWakes,
              (unsigned long long)cold, (unsigned long long)retries, td.submitted().size(), before.size(),
              (unsigned long long)fp.chunks, (unsigned long long)fp.bytes, (unsigned long long)fp.idleChunks,
              (unsigned long long)fp.freed);
  if (!out.text.empty()) std::printf("[trace] %-34s text: %s\n", name, out.text.c_str());
  r.engine->read([&](const Core& c) {
    for (const auto& [id, ar] : c.attemptRecords())
      if (ar.job == 81)
        std::printf("[trace] %-34s attempt %llu cause %s cold %d\n", name, (unsigned long long)id, loop::name(ar.cause),
                    int(ar.cold));
  });
  summary(r, name);
  if (!out.ended) {
    // The layer keeps a held free until its serial is delivered, which for a holder past the loop never comes (lifting
    // the device's hold does not answer it), so the Rig's settle would wait its full bound: the engine goes here, its
    // inbox closed to the waiter's late answer (Engine::~Engine).
    r.engine->cancel(81);
    r.engine.reset();
  }
  return out;
}

// The first submission carries the overflow. Its completion makes the held frees due; only the
// scheduler's reclaim can finish them and wake the kept retry (no reclaim thread).
TEST(TraceLoop, LoneBindWithHeldFreeCompletes) {
  const HeldFreeRun run = loneBindWithHeldFree(1, "LoneBindHeldFree/own");
  EXPECT_TRUE(run.ended);
  EXPECT_GE(run.bindRefusals, 1u) << "the lone record was never refused: the shape was not reached";
  EXPECT_EQ(run.failure, Failure::None) << run.text;
}

// Its red arm: the core never asks the reclaim step (Mutation::NoReclaim). With no reclaim thread nothing else frees
// the held chunks, so the job must not complete within the bound.
TEST(TraceLoop, LoneBindWithHeldFreeNeedsTheReclaim) {
  const HeldFreeRun run = loneBindWithHeldFree(1, "LoneBindHeldFree/no-reclaim", 3s, Mutation::NoReclaim);
  EXPECT_GE(run.bindRefusals, 1u) << "the lone record was never refused: the shape was not reached";
  EXPECT_FALSE(run.ended && run.failure == Failure::None) << "completed without the reclaim: the test shows nothing";
}

// A holder the loop does not see (a serial no submission reaches): the free stays held through every refusal. The room
// is the warm job's memory, so the request is not impossible: the job must not fail by that name. It waits at admission
// (its learned reservation moved the shortfall there) and cannot complete here: nothing delivers the serial.
TEST(TraceLoop, LoneBindWithFreeHeldPastTheLoopIsNotImpossible) {
  const HeldFreeRun run = loneBindWithHeldFree(1000, "LoneBindHeldFree/past", 2s);
  EXPECT_GE(run.bindRefusals, 1u) << "the lone record was never refused: the shape was not reached";
  EXPECT_NE(run.failure, Failure::Impossible) << run.text;
}

// ---- S4's hold on the device ----------------------------------------------------------------------------------------

// A master holds a product and its frames when an edit's placement is refused by the device: it is revoked for the edit
// and held out until the edit has recorded. The record counts the hold once, for the master's job, and its time is that
// between the two events, on their own clock.
TEST(TraceLoop, DeviceHoldIsCountedAndTimed) {
  Rig r;
  r.engine.reset();
  gpu::trace::TraceDevice& td = *r.w.td;
  EngineOptions o;
  o.publishAll = true;  // the master holds a product
  EngineTestPeer::Sync s(td.device(), std::move(o));
  std::uint64_t lost = 0, served = 0;
  s.stepped = [&](const Event& e) {
    const bool held = !s.core().heldOut().empty();
    if (held && !lost) lost = e.ns;
    if (lost && !held && !served) served = e.ns;
  };
  const auto until = [&](const std::function<bool()>& done) {
    for (int i = 0; i < 2000 && !done(); ++i)
      if (!s.go(td)) return done();
    return done();
  };
  const auto a = std::make_shared<TestSink>(0, Consumer::Eager), b = std::make_shared<TestSink>(0, Consumer::Eager);
  s.engine->add(jobAt(r, 1, Class::Master, 64, 1, 1, a));
  ASSERT_TRUE(until([&] { return !s.core().claims().empty() && s.core().phase(1) == Phase::Admitting; }));
  auto edit = jobAt(r, 2, Class::Edit, 64, 1, 1, b);
  edit.renderEpoch = ir::blake3(std::span<const std::uint8_t>{});  // products of its own
  s.engine->add(std::move(edit));
  td.refuseTexturePlacementsAfter(0);
  ASSERT_TRUE(until([&] { return lost != 0; })) << s.core().describe();
  EXPECT_EQ(s.core().heldOut(), std::vector<PositionKey>{Core::positionKey(1, 0, 0)});
  EXPECT_EQ(s.core().heldFor(), Core::positionKey(2, 0, 0));
  EXPECT_EQ(jobCounts(s.core(), 1).deviceHoldNs, 0u);
  td.refuseTexturePlacementsAfter(~std::uint64_t(0));
  ASSERT_TRUE(until([&] { return s.core().jobDone(1) && s.core().jobDone(2); })) << s.core().describe();
  while (s.next()) {}
  ASSERT_GT(served, lost);
  std::printf("[trace] device hold: %llu, %llu ns\n", (unsigned long long)jobCounts(s.core(), 1).deviceHolds,
              (unsigned long long)jobCounts(s.core(), 1).deviceHoldNs);
  EXPECT_EQ(jobCounts(s.core(), 1).deviceHolds, 1u);
  EXPECT_EQ(jobCounts(s.core(), 1).deviceHoldNs, served - lost);
  EXPECT_EQ(jobCounts(s.core(), 2).deviceHolds, 0u);
  EXPECT_EQ(counters(s.core()).deviceHolds, 1u);
  EXPECT_EQ(counters(s.core()).deviceHoldNs, served - lost);
  EXPECT_EQ(a->committed().size() + b->committed().size(), 2u);
}

// ---- A size learned while a frame waits ------------------------------------------------------------------------------

// A frame's first view is made, and the store refuses its second. While it waits, another frame's overflow teaches a
// larger size for every view (written straight into the loop's table here). Its ticket is called, and it asks for its
// first view again, unproduced and held at the old size: it goes on in a new generation of the new size.
// `reader`: the next position's frame reads that first view, and holds the old one when the producer leaves it.
// `limit`: the store's once the size is learned (0: ample).
struct Resized {
  Failure failure = Failure::None;
  std::string text;
  std::uint64_t used = 0;  // the store's charge at the end
};
Resized resizedWhileWaiting(bool reader, std::uint64_t limit, Mutation mutation = Mutation::None) {
  class ByPosition final : public JobSource {
   public:
    std::vector<std::shared_ptr<TodaySource>> at;
    std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) override {
      return at.at(pos)->describe(stream, pos);
    }
  };
  Rig r(0, 0, 3, 0, [](const graph::RegistrySnapshot& reg) { return graph::test::today_3d(reg, 2); });
  r.engine.reset();
  gpu::trace::TraceDevice& td = *r.w.td;
  gpu::Budget& store = td.device().derivedBudget();
  // Another owner's memory: the frame's own products fit the store beside nothing, so its refusal is a wait.
  const auto other = td.device().product(store, {{gpu::SlotKind::Bytes, 1 << 20, {}, "other"}}, "another owner's");
  EngineOptions o;
  o.core.mutation = mutation;
  o.publishAll = true;  // the first view is asked for again
  o.capacityMargin = 0;  // the sizes are the ones taught, and an ask that LayoutEndsJob ends has nothing to give up
  o.narrowStart = false;  // the reader begins beside the frame it reads
  EngineTestPeer::Sync s(td.device(), std::move(o));
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  const std::uint32_t positions = reader ? 2 : 1;
  EngineJob j = jobAt(r, 1, Class::Master, 64, positions, positions, sink);
  auto source = std::make_shared<ByPosition>();
  source->at.push_back(std::make_shared<TodaySource>(r.g, r.canonical, r.plan));
  if (reader) {  // one view, the first of the two, under the same overlay
    auto g = std::make_shared<const graph::Graph>(graph::test::built(graph::test::today_3d(*r.w.snapshot(), 1)));
    graph::test::Planned p = graph::test::plan_of(*g, *j.preset, r.w.r);
    EXPECT_TRUE(p.plan) << p.error;
    source->at.push_back(std::make_shared<TodaySource>(g, std::make_shared<const graph::Canonical>(std::move(p.canonical)), p.plan));
  }
  j.source = source;
  const graph::CapacityId stores{"engine.view3d", "standin.abuf", "store", j.preset->key};
  std::uint32_t asks = 0;
  s.beforeProduct([&] {
    ++asks;
    if (asks == 2) store.setLimit(store.used());       // the frame's second view is refused
    if (asks == 3 && reader) store.setLimit(1 << 30);  // the reader's overlay has room, and the frame's ticket is called
  });
  bool learned = false;
  s.stepped = [&](const Event& e) {
    if (learned || e.kind != Event::Kind::Instantiated || e.answer != (reader ? Answer::Granted : Answer::Wait)) return;
    learned = true;
    if (reader) EXPECT_EQ(s.core().phase(e.att), Phase::WaitingClaims);
    s.learn(stores, 1024);  // four times the first size
    store.setLimit(limit ? limit : 1 << 30);
  };
  s.engine->add(std::move(j));
  for (int i = 0; i < 4000 && !s.core().jobDone(1); ++i)
    if (!s.go(td)) break;
  while (s.next()) {}
  EXPECT_TRUE(learned);
  EXPECT_TRUE(s.core().jobDone(1)) << s.core().describe();
  Resized out{s.core().failure(1), s.core().failureText(1), store.used()};
  if (mutation == Mutation::None) {
    EXPECT_EQ(counters(s.core()).generationsResized, 1u);
    EXPECT_EQ(sink->committed().size(), positions);
    EXPECT_EQ(td.device().errorCount(), 0u);
  }
  std::printf("[trace] resized while waiting%s, store %llu: %s, used %llu, attempts %zu %s\n", reader ? " with a reader" : "",
              (unsigned long long)limit, name(out.failure), (unsigned long long)out.used,
              s.core().attemptRecords().size(), out.text.c_str());
  return out;
}
TEST(TraceLoop, ResizedWhileWaiting) {
  for (const bool reader : {false, true}) {
    const Resized ample = resizedWhileWaiting(reader, 0);
    EXPECT_EQ(ample.failure, Failure::None) << ample.text;
    // What the new sizes need and nothing more: the old view's room has to come back first.
    const Resized tight = resizedWhileWaiting(reader, ample.used);
    EXPECT_EQ(tight.failure, Failure::None) << tight.text;
    EXPECT_EQ(tight.used, ample.used);
    EXPECT_EQ(resizedWhileWaiting(reader, 0, Mutation::LayoutEndsJob).failure, Failure::Instantiation);
  }
}

// ---- What a frame costs the scheduler, however long the engine has run -------------------------------------------------

// Frames of one 2D node at one step, each with a picture of its own, so each publishes a product nobody reads again;
// `still`: all of one picture, the warm frame whose product is read.
class FramesSource final : public JobSource {
 public:
  FramesSource(Rig& r, std::shared_ptr<const graph::ResolvedPreset> preset, std::string name, bool still,
               std::shared_ptr<const ResidentSet> residents)
      : r_(r), preset_(std::move(preset)), name_(std::move(name)), still_(still), residents_(std::move(residents)) {}
  std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
    std::lock_guard l(m_);
    if (!still_ || !last_) last_ = make(pos);
    auto d = std::make_shared<Described>(*last_);
    d->frameKey = 1000 + pos;
    return d;
  }

 private:
  std::shared_ptr<const Described> make(std::uint32_t pos) const {
    const std::string picture = name_ + " " + std::to_string(still_ ? 0 : pos);
    const std::array<float, 2> size{64, 64};
    graph::GraphBuilder b(*r_.w.snapshot());
    const auto overlay = b.add("engine.overlay2d",
        {graph::Value::of(ir::blake3({reinterpret_cast<const std::uint8_t*>(picture.data()), picture.size()})),
         graph::Value::f32s(size), graph::Value::f32s(std::array<float, 2>{})});
    const auto comp = b.add("engine.composite", {graph::Value::f32s(std::array<float, 3>{0, 0, 0}), graph::Value::f32s(size), graph::Value::u32(0)},
                            {{graph::Input::absent()}, {graph::Input::of(overlay)}});
    b.picture(comp);
    b.root(graph::RootKind::Output, b.add("engine.out.rgba8", {}, {{graph::Input::of(comp)}}));
    auto d = std::make_shared<Described>();
    auto g = std::make_shared<const graph::Graph>(graph::test::built(b.build()));
    graph::test::Planned p = graph::test::plan_of(*g, *preset_, r_.w.r);
    EXPECT_TRUE(p.plan) << p.error;
    d->contexts = {test::frame_context(pos)};
    d->graph = std::move(g);
    d->canonical = std::make_shared<const graph::Canonical>(std::move(p.canonical));
    d->plan = std::move(p.plan);
    d->residents = residents_;
    return d;
  }
  Rig& r_;
  std::shared_ptr<const graph::ResolvedPreset> preset_;
  std::string name_;
  bool still_;
  std::shared_ptr<const ResidentSet> residents_;
  std::mutex m_;
  std::shared_ptr<const Described> last_;
};

struct Frames {
  std::uint32_t positions = 1, window = 4;
  bool still = false;
  std::vector<Made> contents = {};
  bool ahead = false;  // what each stores is made ahead of it (graph::Form::ahead)
};
EngineJob framesJob(Rig& r, Engine& e, JobId id, Frames f) {
  auto preset = std::make_shared<const graph::ResolvedPreset>(r.w.preset());
  EngineJob j;
  j.spec.id = id;
  j.spec.window = f.window;
  j.spec.streams.push_back(StreamSpec{f.positions, 0});
  j.source = std::make_shared<FramesSource>(r, preset, "job " + std::to_string(id), f.still,
                                            f.contents.empty() ? nullptr : e.residents()->request(madeRequest(f.contents)));
  j.registry = r.w.snapshot();
  if (f.ahead)
    for (const graph::PlanProduct& p : j.source->describe(0, 0)->plan->products) const_cast<graph::Form*>(j.registry->form(p.form))->ahead = true;
  j.preset = preset;
  j.pipelines = r.w.pipelines();
  j.sinks.push_back(std::make_shared<TestSink>(0, Consumer::Eager));
  return j;
}

// What throws as it is made ahead ends no job: its frame makes the product itself, and says whether the node can.
struct ThrowingAhead : ::testing::TestWithParam<LeaseLog::Call> {};
TEST_P(ThrowingAhead, IsLeftToItsFrame) {
  using Call = LeaseLog::Call;
  std::atomic<int> calls{0};
  const auto call = [&] {
    if (!calls++) throw std::runtime_error("the node gave up");
  };
  graph::test::ExecOptions o;
  o.wrap = [call](const std::string& id, graph::Executable& x) {
    if (id != "standin.tier0") return;
    x.plan = [inner = x.plan](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
      graph::Fragment f = inner(s, c);
      f.cpu = true;
      return f;
    };
    if (GetParam() == Call::Sizes)
      x.sizes = [call, inner = x.sizes](const graph::SizeContext& c) { return call(), inner ? inner(c) : graph::Sizes{}; };
    x.cpu = [call, inner = x.cpu](const graph::CpuContext& c) {
      if (GetParam() == Call::Cpu) call();
      if (inner) inner(c);
    };
    if (GetParam() == Call::Record) x.record = [call, inner = x.record](graph::RecordContext& c) { inner(c), call(); };
  };
  Rig r(0, 0, /*threads=*/4, 0, {}, false, {}, o);
  std::atomic<std::uint32_t> packs{0};
  r.reopen([&](EngineOptions& e) {
    e.hostProducts = true, e.publishAll = false;
    e.onInstance = [&](JobId, std::uint32_t, bool, const graph::Instance& i) { packs += i.only.has_value(); };
  });
  const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
  EngineJob j = framesJob(r, *r.engine, kJob, {.positions = 4, .ahead = true});
  j.sinks = {sink};
  r.gpu->start();
  r.engine->add(std::move(j));
  EXPECT_EQ(r.end(), Failure::None) << r.failureText();
  EXPECT_FALSE(r.engine->faulted(kJob));
  EXPECT_EQ(sink->committed().size(), 4u);
  EXPECT_GE(calls, 5);
  EXPECT_GE(packs, 3u);
  EXPECT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.engine->holding().described, 0u);
}
INSTANTIATE_TEST_SUITE_P(Calls, ThrowingAhead, ::testing::Values(LeaseLog::Call::Sizes, LeaseLog::Call::Cpu, LeaseLog::Call::Record));

// A frame takes the GPU half a second, so two at once are enough however busy this machine is. What is made ahead of them has the memory that both leave: where that
// is too little nothing more is made ahead, and they are drawn as if nothing ever had been.
TEST(TraceLoop, NothingIsMadeAheadWhereItsMemoryWouldBeTheFrames) {
  constexpr std::uint32_t kPositions = 40;
  struct Drawn {
    std::uint32_t packs = 0, last = 0;       // how many were made ahead, and of which position the last
    std::uint64_t pack = 0, frame = 0;       // what one of each holds
    std::uint64_t shared = 0;                // what the queue's work uses in turn, once for all of them
  };
  const auto draw = [&](bool queue, std::uint64_t limit) {
    gpu::DeviceOptions device;
    device.queueMemory = queue;
    Rig r(0, 0, /*threads=*/4, 0, {}, false, device);
    Drawn d;
    std::mutex m;
    r.reopen([&](EngineOptions& o) {
      o.hostProducts = true, o.publishAll = false, o.tookNs = 500'000'000;
      o.core.frameLimit = limit;
      o.onInstance = [&](JobId, std::uint32_t at, bool, const graph::Instance& i) {
        std::uint64_t bytes = 0;
        std::array<std::uint64_t, 2> queue{};
        for (const graph::Unit& u : i.units) {
          bytes += r.w.td->device().frameCharge(u.reservation);
          const auto share = r.w.td->device().queueCharge(u.reservation);
          for (int k = 0; k < 2; ++k) queue[k] = std::max(queue[k], share[k]);
        }
        std::lock_guard l(m);
        d.shared = std::max(d.shared, queue[0] + queue[1]);
        if (i.only) ++d.packs, d.last = std::max(d.last, at), d.pack = std::max(d.pack, bytes);
        else d.frame = std::max(d.frame, bytes);
      };
    });
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = framesJob(r, *r.engine, kJob, {.positions = kPositions, .ahead = true});
    j.sinks = {sink};
    r.gpu->start();
    r.engine->add(std::move(j));
    EXPECT_EQ(r.end(), Failure::None) << r.failureText();
    EXPECT_EQ(sink->committed().size(), kPositions);
    EXPECT_TRUE(r.engine->settle(10s));
    return d;
  };
  for (const bool queue : {false, true}) {
    SCOPED_TRACE(queue);
    const Drawn ample = draw(queue, 0);
    EXPECT_EQ(ample.last, kPositions - 1);
    ASSERT_GT(ample.pack, 0u);
    EXPECT_EQ(ample.shared > 0, queue);
    const std::uint64_t whole = 2 * (ample.frame + ample.pack) + ample.shared;
    EXPECT_EQ(draw(queue, whole).last, kPositions - 1);
    const Drawn tight = draw(queue, whole - 1);
    EXPECT_GE(tight.packs, 1u);
    EXPECT_LT(tight.last, kPositions / 2);
  }
}

// The jobs of one engine, run one after another without threads; and what each frame of a job's last `tail` cost the
// scheduler: the entries it walked, and its CPU time. No reaper runs, so the engine's reclaim passes over every job that
// ended. `publishAll`: every frame leaves a claim, as a frame does whose products others may read.
class Growth {
 public:
  struct Cost {
    // Of the engine's past, what the core's steps walk: the plan's (a) attempts' records, (b) positions' records, (c)
    // claims, (e) ranges, (f) jobs and streams, (g) streams' positions, and submissions. What the engine's reclaim
    // walks: (d) claims, and streams.
    double attempts = 0, records = 0, claims = 0, ranges = 0, jobs = 0, streams = 0, submissions = 0, positions = 0;
    double reclaimed = 0;
    double live = 0;  // live attempts, which the window bounds
    double stepUs = 0, reclaimUs = 0, admitUs = 0, otherUs = 0, events = 0;
    double past() const { return attempts + records + claims + ranges + jobs + streams + submissions + positions; }
  };
  explicit Growth(Mutation mutation = Mutation::None, bool publishAll = true) {
    r_.engine.reset();
    EngineOptions o;
    o.publishAll = publishAll;
    o.core.mutation = mutation;
    s_ = std::make_unique<EngineTestPeer::Sync>(r_.w.td->device(), std::move(o));
  }
  ~Growth() {
    r_.w.td->completeAll();
    while (s_->next()) {}
  }
  const Core& core() const { return s_->core(); }
  Engine::Holding holding() { return s_->engine->holding(); }
  void letGo() { s_->engine->letGoIdle(), s_->reclaim(); }
  Cost run(Frames f, std::uint32_t tail = 1) {
    const JobId id = ++jobs_;
    const std::uint32_t n = f.positions, from = n - std::min(n, tail);
    s_->engine->add(framesJob(r_, *s_->engine, id, std::move(f)));
    EngineTestPeer::Sync::Cost cost;
    Visits before;
    s_->reclaimEvery = 64;  // until the tail: the past is made faster so
    while (!core().jobDone(id)) {
      if (!s_->cost && core().failure(id) == Failure::None && core().committed(id, 0) >= from) {
        s_->reclaimEvery = 1;
        before = core().visits();
        s_->cost = &cost;
      }
      if (!s_->next() && !r_.w.td->complete()) {
        ADD_FAILURE() << "job " << id << " stands still\n" << core().describe();
        break;
      }
    }
    s_->cost = nullptr;
    const Visits after = core().visits();
    while (s_->next()) {}
    EXPECT_EQ(core().failure(id), Failure::None) << core().failureText(id);
    EXPECT_EQ(core().committed(id, 0), n);
    const double frames = n - from;
    const auto each = [&](std::uint64_t b, std::uint64_t a) { return double(a - b) / frames; };
    Cost c;
    c.attempts = each(before.attempts, after.attempts);
    c.records = each(before.records, after.records);
    c.claims = each(before.claims + cost.reclaimClaims, after.claims);
    c.reclaimed = double(cost.reclaimClaims + cost.reclaimStreams) / frames;
    c.ranges = each(before.ranges, after.ranges);
    c.jobs = each(before.jobs, after.jobs);
    c.streams = each(before.streams + cost.reclaimStreams, after.streams);
    c.submissions = each(before.submissions, after.submissions);
    c.positions = each(before.positions, after.positions);
    c.live = each(before.live, after.live);
    c.stepUs = double(cost.stepNs) / frames / 1000;
    c.reclaimUs = double(cost.reclaimNs) / frames / 1000;
    c.admitUs = double(cost.admitNs) / frames / 1000;
    c.otherUs = double(cost.otherNs) / frames / 1000;
    c.events = double(cost.events) / frames;
    return c;
  }
  void report(const std::string& what, const Cost& c) const {
    std::printf("[growth] %s: walked a frame: (a) attempts' records %.0f, (b) positions' records %.0f, (c) claims %.0f, "
                "(e) ranges %.0f, (f) jobs %.0f and streams %.0f, (g) positions %.0f, submissions %.0f; by the engine's "
                "reclaim (d) %.0f; live attempts %.0f. CPU us a frame: step %.1f, reclaim %.1f, admission %.1f, the rest "
                "%.1f; %.1f events\n",
                what.c_str(), c.attempts, c.records, c.claims, c.ranges, c.jobs, c.streams, c.positions, c.submissions,
                c.reclaimed, c.live, c.stepUs, c.reclaimUs, c.admitUs, c.otherUs, c.events);
    std::fflush(stdout);
  }
  // What the engine holds of its past after `frames`: the entries' bytes, their strings and sets included, a map's node
  // taken as its value and four words.
  void held(std::uint32_t frames) const {
    constexpr std::size_t kNode = 4 * sizeof(void*);
    const Core& c = core();
    std::size_t records = c.attemptRecords().size() * (kNode + sizeof(std::pair<AttemptId, AttemptRecord>)), claims = 0;
    for (const auto& [k, p] : c.positionRecords()) {
      records += kNode + sizeof(std::pair<PositionKey, PositionRecord>) + p.stages.size() * sizeof(StageNote);
      for (const StageNote& n : p.stages) records += n.reason.size();
    }
    for (const auto& [k, x] : c.claims())
      claims += kNode + sizeof(std::pair<Key, Claim>) + x.consumers.size() * (kNode + sizeof(PositionKey));
    std::set<Key> keys;
    for (const ReaderCount& x : c.readers()) keys.insert(x.key);
    const double n = frames;
    std::printf("[growth] held after %u frames, bytes a frame: records %.0f, claims %.0f (%zu stand), key table "
                "%.0f\n", frames, double(records) / n, double(claims) / n, c.claims().size(),
                double(keys.size() * (kNode + sizeof(std::pair<ir::Hash, Key>))) / n);
    std::fflush(stdout);
  }

 private:
  Rig r_;
  std::unique_ptr<EngineTestPeer::Sync> s_;
  JobId jobs_ = 0;
};

std::vector<Made> contentsFrom(std::uint64_t first, std::uint32_t n) {
  std::vector<Made> out(n);
  for (std::uint32_t i = 0; i < n; ++i) out[i] = {first + i, 256};
  return out;
}

// A product whose claim has left the core (its generation ended and no attempt names it) leaves the store: the reclaim
// that comes after both finds no claim to ask.
TEST(TraceLoop, AProductLeavesTheStoreAfterItsClaim) {
  Rig r;
  r.engine.reset();
  EngineOptions o;
  o.publishAll = true;
  EngineTestPeer::Sync s(r.w.td->device(), std::move(o));
  s.reclaimEvery = std::numeric_limits<std::uint32_t>::max();
  s.engine->add(framesJob(r, *s.engine, 1, {1}));
  while (s.engine->holding().products == 0) ASSERT_TRUE(s.next());
  s.engine->cancel(1);
  while (!s.core().jobDone(1) || !s.core().claims().empty()) ASSERT_TRUE(s.next() || r.w.td->complete());
  EXPECT_EQ(s.engine->holding().products, 1u);
  s.reclaim();
  EXPECT_EQ(s.engine->holding().products, 0u);
  while (s.next() || r.w.td->complete()) {}
}

// A frame that reads a product of another, whose write nothing judges, is submitted right behind it: here all three before
// the GPU has done anything. Each commits only once what it read is trusted.
TEST(TraceLoop, AReaderGoesBehindItsMaker) {
  Rig r;
  r.engine.reset();
  EngineOptions o;
  o.publishAll = true;
  o.narrowStart = false;
  EngineTestPeer::Sync s(r.w.td->device(), std::move(o));
  EngineJob job = framesJob(r, *s.engine, 1, {3, 3, true});
  job.estimateNs = 1000;  // the credit holds all three
  s.engine->add(std::move(job));
  while (s.next()) {}
  EXPECT_EQ(r.w.td->pending().size(), 3u) << "a frame waits for the work of the one whose product it reads";
  EXPECT_EQ(s.core().committed(1, 0), 0u);
  while (!s.core().jobDone(1)) ASSERT_TRUE(s.go(*r.w.td));
  EXPECT_EQ(s.engine->failure(1), Failure::None) << s.engine->failureText(1);
  EXPECT_EQ(counters(s.core()).cold, 0u);
  while (s.next() || r.w.td->complete()) {}
}

// A frame ahead of the verdict on the view that it reads (Config::standsAfter). The view overflowed, and what the second
// frame drew from it says nothing: its own counts are nonsense here, larger than any memory. They reach no size, end no
// job and are not counted a retry; the frame is drawn again, and what is committed is what a frame that waited commits.
TEST(TraceLoop, AReaderAheadOfAWrongGuessTeachesNothing) {
  class ByPosition final : public JobSource {
   public:
    std::vector<std::shared_ptr<TodaySource>> at;
    std::shared_ptr<const Described> describe(std::uint32_t stream, std::uint32_t pos) override { return at.at(pos)->describe(stream, pos); }
  };
  for (const bool ahead : {true, false}) {
    SCOPED_TRACE(ahead ? "ahead" : "waits");
    Rig r(0, 0, 3, 0, [](const graph::RegistrySnapshot& reg) { return graph::test::today_3d(reg, 1); });
    r.engine.reset();
    gpu::trace::TraceDevice& td = *r.w.td;
    EngineOptions o;
    o.narrowStart = false;
    o.core.standsAfter = ahead ? 0 : ~0u;
    o.core.retryLimit = 1;
    std::map<gpu::Serial, std::vector<SubmittedSegment>> subs;
    o.onSubmitted = [&](gpu::Serial at, const std::vector<SubmittedSegment>& segs) { subs[at] = segs; };
    std::uint64_t largest = 0;
    o.onInstance = [&](JobId, std::uint32_t, bool, const graph::Instance& i) {
      for (const graph::Unit& u : i.units) largest = std::max(largest, u.reservation.total());
    };
    EngineTestPeer::Sync s(td.device(), std::move(o));
    const auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, 1, Class::Master, 64, 2, 2, sink);
    j.estimateNs = 1000;  // the credit holds both
    auto source = std::make_shared<ByPosition>();
    source->at.push_back(std::make_shared<TodaySource>(r.g, r.canonical, r.plan));
    {  // two views, the first of them that frame's, and the other its own unit's
      auto g = std::make_shared<const graph::Graph>(graph::test::built(graph::test::today_3d(*r.w.snapshot(), 2)));
      graph::test::Planned p = graph::test::plan_of(*g, *j.preset, r.w.r);
      ASSERT_TRUE(p.plan) << p.error;
      source->at.push_back(std::make_shared<TodaySource>(g, std::make_shared<const graph::Canonical>(std::move(p.canonical)), p.plan));
    }
    j.source = source;
    s.engine->add(std::move(j));
    std::uint32_t rejected = 0, nonsense = 0, readers = 0;
    const auto play = [&](gpu::Serial at) {
      for (const SubmittedSegment& g : subs[at])
        for (const std::uint32_t slot : g.readbacks) {
          const std::span<std::byte> b = td.bytes(*g.recording, slot);
          std::memset(b.data(), 0, b.size());
          if (b.size() < sizeof(gpu::BumpCounterWords)) continue;
          const bool maker = g.pos == 0 && g.producer && !rejected;
          if (!maker && !(g.pos == 1 && ahead && readers == 1 && !nonsense)) continue;
          ++(maker ? rejected : nonsense);
          const gpu::BumpCounterWords w = maker ? gpu::BumpCounterWords{1024, 256, 64, 0} : gpu::BumpCounterWords{~0u, 256, ~0u, 0};
          std::memcpy(b.data(), &w, sizeof w);
        }
    };
    while (s.next()) {}
    for (const auto& [at, segs] : subs) readers += carries(segs, 1);
    EXPECT_EQ(readers, ahead ? 1u : 0u);
    for (int i = 0; i < 20'000 && !s.core().jobDone(1); ++i) {
      if (s.next()) continue;
      if (const auto pending = td.pending(); !pending.empty()) play(pending.front()), td.complete();
      else std::this_thread::sleep_for(100us);
    }
    ASSERT_TRUE(s.core().jobDone(1)) << s.core().describe();
    EXPECT_EQ(s.engine->failure(1), Failure::None) << s.engine->failureText(1);
    EXPECT_EQ(rejected, 1u);
    EXPECT_EQ(nonsense, ahead ? 1u : 0u);
    EXPECT_EQ(counters(s.core()).retries, 1u);
    EXPECT_EQ(std::ranges::count_if(s.core().attemptRecords(), [](const auto& a) { return a.second.pos == 1 && a.second.cause == Cause::LostSource; }), ahead ? 1 : 0);
    EXPECT_LT(largest, 64u << 20) << "a lost frame's counts were learned";
    while (s.next() || td.complete()) {}
  }
}

// Its maker lost behind it, the reader is too: ended by a cancel of the maker's job, it is drawn again. A device's fault
// stops every job for now (S8's interim); a reader about to be recorded then is refused by the layer, which counts nothing
// more, and the engine says why.
TEST(TraceLoop, AReaderIsLostWithItsMaker) {
  for (const bool fault : {false, true}) {
    SCOPED_TRACE(fault ? "a fault" : "a cancel");
    Rig r;
    r.engine.reset();
    EngineOptions o;
    o.publishAll = true;
    EngineTestPeer::Sync s(r.w.td->device(), std::move(o));
    EngineJob maker = framesJob(r, *s.engine, 1, {1, 1, true}), reader = framesJob(r, *s.engine, 2, {1, 1, true});
    reader.source = maker.source;
    s.engine->add(std::move(maker));
    while (s.next()) {}
    ASSERT_EQ(r.w.td->pending().size(), 1u);
    const gpu::Serial made = r.w.td->pending().front();
    s.engine->add(std::move(reader));
    std::uint32_t lost = 0;
    s.stepped = [&](const Event& e) { lost += e.kind == Event::Kind::Recorded && e.refusal == Refusal::SourceLost; };
    const auto recording = [&] { return !s.pool.empty() && s.pool.front().kind == Effect::Kind::Record; };
    while (!(fault && recording()) && s.next()) {}
    if (fault) {
      ASSERT_TRUE(recording());
      r.w.td->complete(made, true, "a fault");
      const Effect x = std::move(s.pool.front());  // before the core hears of the fault
      s.pool.pop_front();
      s.run(x);
    } else {
      ASSERT_EQ(r.w.td->pending().size(), 2u);
      s.engine->cancel(1);
    }
    while (!s.core().jobDone(1) || !s.core().jobDone(2)) ASSERT_TRUE(s.go(*r.w.td));
    while (s.next() || r.w.td->complete()) {}
    EXPECT_EQ(lost, fault ? 1u : 0u);
    EXPECT_EQ(r.w.td->device().errorCount(), fault ? 1u : 0u);
    EXPECT_EQ(s.engine->failure(2), fault ? Failure::Incident : Failure::None) << s.engine->failureText(2);
    const auto& records = s.core().attemptRecords();
    EXPECT_EQ(std::ranges::count_if(records, [](const auto& a) { return a.second.job == 2 && a.second.cause == Cause::LostSource; }),
              1);
  }
}

// What a step's reclaim looks at follows what passed, not what the store holds: nothing with thousands of products that
// all stand, and each product once when it goes.
TEST(TraceLoop, ReclaimLooksAtWhatPassed) {
  Growth g;
  g.report("a job of 100 over an empty store, its last 50", g.run({100}, 50));
  g.run({3000});
  const Engine::Holding before = g.holding();
  EXPECT_GE(before.products, 3100u);
  g.report("a job of 100 over 3,100 products, its last 50", g.run({100}, 50));
  const Engine::Holding after = g.holding();
  EXPECT_GE(after.products, before.products + 100);
  EXPECT_EQ(after.passedLooked, 0u);
  g.letGo();
  EXPECT_EQ(g.holding().products, 0u);
  EXPECT_EQ(g.holding().passedLooked, after.products);
}

// What the core's steps walk of the engine's past for a frame does not grow: from a short job to a long one, for a job
// after a long one, after jobs that left ranges resident, and after many jobs. Each against the same job as an engine's
// first; the engine's own reclaim is not counted here.
TEST(TraceLoop, WhatAFrameWalksStaysFlat) {
  const auto same = [](const char* what, Growth& g, Frames f, std::uint32_t frames = 0) {
    const double first = Growth().run(f, 50).past();
    if (frames) f.positions = frames;
    const Growth::Cost c = g.run(std::move(f), 50);
    g.report(what, c);
    EXPECT_LE(c.past(), first * 1.1) << what;
  };
  {
    Growth g;
    same("a job of 1,000, its last 50", g, {100}, 1000);
    same("a job of 100 after it, its last 50", g, {100});
  }
  {
    Growth g;
    same("a job of 1,000 whose frames' products are made ahead, its last 50", g, {.positions = 100, .ahead = true}, 1000);
  }
  {
    Growth g;
    for (std::uint32_t i = 0; i < 20; ++i) g.run({1, 4, false, contentsFrom(1 + i * 50, 50)});
    same("a job of 100 after jobs that left 1,000 ranges, its last 50", g, {100, 4, false, contentsFrom(1'000'000, 4)});
  }
  {
    Growth g;
    for (std::uint32_t i = 0; i < 500; ++i) g.run({1});
    same("a job of 100 after 500 jobs of one frame, its last 50", g, {100});
  }
  // One walk brought back: an attempt's start looks for its position in every attempt's record.
  Growth g(Mutation::AttemptSearchesRecords);
  const double first = Growth().run({100}, 50).past();
  EXPECT_GT(g.run({1000}, 50).past(), first + 500);
}

// ---- The resident store (NX9) --------------------------------------------------------------------------------------

// Frames that read made-up contents: position `pos` of a job reads the set `of` gives it, asked for as a producer asks
// while it describes. Each records what it pins, and checks every byte of it there.
struct Reading {
  using Of = std::function<std::vector<Made>(std::uint32_t pos)>;
  std::shared_ptr<MadeLoader> loader = std::make_shared<MadeLoader>();
  gpu::ResidentUsage usage = gpu::ResidentUsage::Bytes;
  std::mutex m;
  std::map<std::uint32_t, std::shared_ptr<const ResidentSet>> sets;  // by the position its frame's context names
  // A second client's contents, asked for with a loader of its own and joined to the first's.
  Of besides;
  std::shared_ptr<MadeLoader> second = std::make_shared<MadeLoader>("second ");
  std::map<std::uint32_t, std::shared_ptr<const ResidentSet>> seconds, joined;
  Engine* engine = nullptr;
  bool staged = false;
  std::atomic<std::uint64_t> checked{0};

  graph::test::ExecOptions options() {
    graph::test::ExecOptions o;
    o.wrap = [this](const std::string& id, graph::Executable& x) {
      if (id != "standin.encode") return;
      x.record = [this, inner = x.record](graph::RecordContext& c) {
        read(c);
        inner(c);
      };
    };
    return o;
  }
  void read(graph::RecordContext& c) {
    std::vector<std::shared_ptr<const ResidentSet>> its;
    {
      std::lock_guard l(m);
      for (const auto* of : {&sets, &seconds})
        if (const auto it = of->find(test::position_of(regions::FrameContext::from(c.frame))); it != of->end())
          its.push_back(it->second);
    }
    for (const auto& set : its) check(c, *set);
    if (!its.empty()) ++checked;
  }
  void check(graph::RecordContext& c, const ResidentSet& of) {
    const ResidentSet* set = &of;
    const std::span<const std::uint64_t> pins = set->pin(c);
    ASSERT_EQ(pins.size(), set->size());
    for (std::uint32_t p = 0; p < set->size(); ++p) {
      const auto range = EngineTestPeer::resident(*engine, *set, p);
      ASSERT_NE(range, nullptr);
      EXPECT_EQ(range->usage(), set->key(p).usage);
      EXPECT_NE(pins[p], 0u);
      const Made made = madeOf(set->key(p).content);
      EXPECT_EQ(range->bytes(), made.bytes);
      const bool texture = set->layout(p).texture.format != gpu::Format::Undefined;
      EXPECT_EQ(set->handle(p) != 0, texture);
      if (staged || texture) continue;  // the trace device makes no copy
      for (std::uint64_t i = 0; i < made.bytes; ++i)
        if (range->cpu()[i] != madeByte(made, i)) {
          ADD_FAILURE() << "content " << made.id << " differs at " << i;
          break;
        }
    }
  }
  struct Source final : JobSource {
    Reading& reading;
    std::shared_ptr<JobSource> rest;
    Of of;
    Source(Reading& r, std::shared_ptr<JobSource> s, Of f) : reading(r), rest(std::move(s)), of(std::move(f)) {}
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      auto d = std::make_shared<Described>(*rest->describe(s, pos));
      ResidentRequest q = madeRequest(of(pos), reading.loader);
      q.usage = reading.usage;
      const auto store = reading.engine->residents();
      const auto first = store->request(q);
      std::shared_ptr<const ResidentSet> second;
      if (reading.besides) second = store->request(madeRequest(reading.besides(pos), reading.second));
      d->residents = store->join(std::array{first, second});
      std::lock_guard l(reading.m);
      reading.sets[pos] = first;
      if (second) reading.seconds[pos] = second, reading.joined[pos] = d->residents;
      return d;
    }
  };
  // A job of `n` positions over `r`'s frame, added to its engine.
  std::shared_ptr<TestSink> add(Rig& r, JobId id, Class cls, std::uint32_t n, std::uint32_t window, Of of) {
    if (!std::exchange(engine, r.engine.get())) r.gpu->start();
    auto sink = std::make_shared<TestSink>(0, Consumer::Eager);
    EngineJob j = jobAt(r, id, cls, 64, n, window, sink);
    j.source = std::make_shared<Source>(*this, j.source, std::move(of));
    r.engine->add(std::move(j));
    return sink;
  }
};
CoreCounters countersOf(Rig& r) {
  CoreCounters out;
  r.engine->read([&](const Core& c) { out = counters(c); });
  return out;
}

// What the store keeps is loaded once, however many frames, threads and jobs read it; and a content for indices is
// another range than the same content for bytes.
TEST(ResidentStore, AContentIsLoadedOnce) {
  Reading reading;
  Rig r(/*jitterUs=*/50, /*shuffle=*/3, /*threads=*/4, 0, {}, false, {}, reading.options());
  const auto same = [](std::uint32_t) { return std::vector<Made>{{1, 1000}, {2, 70'000}, {1, 1000}, {3, 256}}; };
  const auto run = [&](JobId id) {
    const auto sink = reading.add(r, id, Class::Master, 24, 6, same);
    ASSERT_TRUE(r.engine->wait(id, 30s));
    ASSERT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(sink->committed().size(), 24u);
  };
  run(1);
  EXPECT_EQ(reading.loader->measured, 3u);
  EXPECT_EQ(reading.loader->written, 3u);
  EXPECT_GE(reading.checked, 24u);
  reading.sets.clear();  // nothing of the first job is left but the ranges
  run(2);
  EXPECT_EQ(reading.loader->written, 3u);
  EXPECT_EQ(reading.loader->measured, 3u);
  reading.usage = gpu::ResidentUsage::Index;
  run(3);
  EXPECT_EQ(reading.loader->written, 6u);
  const CoreCounters c = countersOf(r);
  EXPECT_EQ(c.rangeLoads, 6u);
  EXPECT_EQ(c.rangeEvictions, 0u);
  EXPECT_EQ(EngineTestPeer::storeCounts(*r.engine).ranges, 6u);
}

// Between two jobs every range goes back to the device when asked, and the next job loads what it needs again. What a job
// that runs has named stays.
TEST(ResidentStore, LetsGoOfWhatNothingUses) {
  Reading reading;
  Rig r(0, 0, 3, 0, {}, false, {}, reading.options());
  const auto same = [](std::uint32_t) { return std::vector<Made>{{1, 1000}, {2, 70'000}}; };
  const gpu::Budget& budget = r.w.td->device().residentBudget();
  const auto run = [&](JobId id) {
    reading.add(r, id, Class::Master, 8, 4, same);
    ASSERT_TRUE(r.engine->wait(id, 30s));
    ASSERT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    ASSERT_TRUE(r.engine->settle(10s));
  };
  run(1);
  EXPECT_GT(budget.used(), 71'000u);
  r.engine->letGoResidents();
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(budget.used(), 0u);
  EXPECT_EQ(EngineTestPeer::storeCounts(*r.engine).ranges, 0u);
  run(2);
  EXPECT_EQ(reading.loader->written, 4u);
  reading.add(r, 3, Class::Master, 24, 4, same);
  for (int i = 0; i < 20; ++i) r.engine->letGoResidents();
  ASSERT_TRUE(r.engine->wait(3, 30s));
  EXPECT_EQ(r.engine->failure(3), Failure::None) << r.engine->failureText(3);
}

// A device whose memory is all taken has no room for a sink's surfaces beside an engine that keeps what a job left. Once
// the engine let go of it, it has, and the next job loads what it needs again.
TEST(ResidentStore, MakesRoomForASinksSurfacesBetweenJobs) {
  Reading reading;
  Rig r(0, 0, 3, 0, {}, false, {}, reading.options());
  const auto same = [](std::uint32_t) { return std::vector<Made>{{1, 1 << 24}, {2, 1 << 24}}; };
  const auto run = [&](JobId id) {
    reading.add(r, id, Class::Master, 8, 4, same);
    ASSERT_TRUE(r.engine->wait(id, 30s));
    ASSERT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    ASSERT_TRUE(r.engine->settle(10s));
  };
  run(1);
  gpu::trace::TraceDevice& td = *r.w.td;
  td.capMemory(td.liveBytes());
  gpu::PlaneDesc plane;
  plane.kind = gpu::SlotKind::Bytes;
  plane.bytes = 1 << 25;
  EXPECT_FALSE(td.surface({plane}, "a sink's").surface);
  td.device().reclaim();
  EXPECT_FALSE(td.surface({plane}, "a sink's").surface) << "the device's own idle memory is not enough";
  r.engine->letGoIdle();
  ASSERT_TRUE(r.engine->settle(10s));
  td.device().reclaim();
  EXPECT_TRUE(td.surface({plane}, "a sink's").surface);
  td.capMemory(~0ull);
  run(2);
}

// Frames whose sets take turns in a budget that holds one of them, on both routes: every frame reads its own bytes, no
// range goes before a frame has read it, and nothing is loaded more often than its turn comes.
TEST(ResidentStore, SetsTakeTurnsInAHalfBudget) {
  for (const bool staged : {false, true}) {
    SCOPED_TRACE(staged ? "staged" : "mapped");
    Reading reading;
    reading.staged = staged;
    Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, /*resident=*/5 << 15), reading.options());
    r.reopen([&](EngineOptions& o) { o.stageResident = staged; });
    constexpr std::uint32_t kFrames = 24;
    const auto sink = reading.add(r, 1, Class::Master, kFrames, 4, [](std::uint32_t pos) {
      const std::uint64_t half = pos / 4 % 2;  // four frames a turn
      return std::vector<Made>{{1 + 2 * half, 1 << 16}, {2 + 2 * half, 1 << 15}};
    });
    const bool ended = r.engine->wait(1, 10s);
    if (!ended) r.engine->read([](const Core& c) { ADD_FAILURE() << c.describe(); });
    ASSERT_TRUE(ended);
    ASSERT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(sink->committed().size(), kFrames);
    EXPECT_GE(reading.checked, kFrames);
    const CoreCounters c = countersOf(r);
    std::printf("[trace] half budget, %s: %llu loads, %llu evictions, %llu unread, %llu refused\n", staged ? "staged" : "mapped",
                (unsigned long long)c.rangeLoads, (unsigned long long)c.rangeEvictions, (unsigned long long)c.rangesUnused,
                (unsigned long long)c.loadRefusals);
    EXPECT_GE(c.rangeEvictions, 2u);
    if (!staged) EXPECT_EQ(c.loadRefusals, 0u) << "the budget refused what the core counted as free";
    EXPECT_LE(c.rangeLoads, 2 * kFrames / 4);
    EXPECT_EQ(c.rangesUnused, 0u);
  }
}

// Position 1 is described last, once a later one has written its set (or a time has passed in which it would have): what it
// turns out to read is there once, and nobody was revoked for its room.
TEST(ResidentStore, ALaterFrameLeavesRoomForOneBeingDescribed) {
  struct Case {
    const char* name;
    std::uint64_t sets;  // that the budget holds
    std::array<std::uint64_t, 4> reads;
    std::uint64_t loads;
  };
  for (const Case& c : {Case{"free room", 2, {1, 2, 3, 4}, 4}, Case{"a full budget", 1, {1, 1, 2, 2}, 2}}) {
    SCOPED_TRACE(c.name);
    Reading reading;
    std::promise<void> later;
    std::once_flag once;
    reading.loader->onWrite = [&](Made m) {
      if (m.id >= 3 || (c.sets == 1 && m.id == 2)) std::call_once(once, [&] { later.set_value(); });
    };
    Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, c.sets << 16), reading.options());
    r.reopen([](EngineOptions&) {});
    const auto sink = reading.add(r, 1, Class::Master, 4, 4, [&](std::uint32_t pos) {
      if (pos == 1) later.get_future().wait_for(300ms);
      return std::vector<Made>{{c.reads[pos], 1 << 16}};
    });
    ASSERT_TRUE(r.engine->wait(1, 30s));
    ASSERT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
    EXPECT_EQ(sink->committed().size(), 4u);
    const CoreCounters n = countersOf(r);
    EXPECT_EQ(n.rangeLoads, c.loads);
    EXPECT_EQ(n.revocations, 0u);
    EXPECT_EQ(n.rangesUnused, 0u);
  }
}

// Frames that share nothing, more of them in the window than the budget holds: a set that found no room is looked at again
// when some may have come, not at every step, so what choosing the ranges to give up costs a frame stays a few times the
// frame's own contents.
TEST(ResidentStore, AFrameWithoutRoomIsJudgedWhenSomeMayHaveCome) {
  constexpr std::uint32_t kFrames = 60, kWindow = 26, kContents = 1000;
  Reading reading;
  Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, std::uint64_t(kWindow / 2) * kContents * 256), reading.options());
  r.reopen([](EngineOptions&) {});
  const auto sink = reading.add(r, 1, Class::Master, kFrames, kWindow,
                                [](std::uint32_t pos) { return contentsFrom(1 + std::uint64_t(pos) * kContents, kContents); });
  ASSERT_TRUE(r.engine->wait(1, 120s));
  ASSERT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
  EXPECT_EQ(sink->committed().size(), kFrames);
  const CoreCounters c = countersOf(r);
  const double walk = double(c.evictionWalk) / kFrames;
  std::printf("[trace] %u frames of %u contents, a window of %u in room for %u: %.0f ranges walked a frame to choose, %llu "
              "loads, %llu evictions, %llu unread, %llu refused\n",
              kFrames, kContents, kWindow, kWindow / 2, walk, (unsigned long long)c.rangeLoads,
              (unsigned long long)c.rangeEvictions, (unsigned long long)c.rangesUnused, (unsigned long long)c.loadRefusals);
  EXPECT_LE(walk, 4.0 * kContents);
  EXPECT_EQ(c.rangeLoads, kFrames * kContents);
  EXPECT_EQ(c.loadRefusals, 0u);
}

// A frame that reads nothing resident may ask all the same: the set is empty, and needs no loader.
TEST(ResidentStore, AnEmptySetIsASet) {
  Reading reading;
  Rig r(0, 0, 1, 0, {}, false, {}, reading.options());
  const auto sink = reading.add(r, 1, Class::Master, 4, 2, [](std::uint32_t) { return std::vector<Made>{}; });
  ASSERT_TRUE(r.engine->wait(1, 30s));
  EXPECT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
  EXPECT_EQ(sink->committed().size(), 4u);
  ResidentRequest none;
  EXPECT_EQ(r.engine->residents()->request(none)->size(), 0u);
}

// A loader that throws ends its job by the content's name and what it said, and leaves nothing of the content; another
// job that reads the same content meanwhile, or later, has it loaded for itself.
TEST(ResidentStore, AThrowingLoaderEndsItsJobAlone) {
  Reading reading;
  std::atomic<bool> torn{true};
  reading.loader->onWrite = [&](Made m) {
    if (m.id == 2 && torn) throw std::runtime_error("the package is torn");
  };
  Rig r(0, 0, 3, 0, {}, false, {}, reading.options());
  const auto of = [](std::uint32_t) { return std::vector<Made>{{1, 512}, {2, 512}, {3, 512}}; };
  reading.add(r, 1, Class::Master, 4, 2, of);
  ASSERT_TRUE(r.engine->wait(1, 30s));
  EXPECT_EQ(r.engine->failure(1), Failure::Instantiation);
  EXPECT_NE(r.engine->failureText(1).find("test.made content 2: the package is torn"), std::string::npos)
      << r.engine->failureText(1);
  torn = false;
  reading.add(r, 2, Class::Master, 4, 2, of);
  ASSERT_TRUE(r.engine->wait(2, 30s));
  EXPECT_EQ(r.engine->failure(2), Failure::None) << r.engine->failureText(2);
}

// Two clients in one frame, each with its loader: every frame reads both sets, a content that both name is loaded once, and
// equal frames name one joined set, so a second job loads and makes nothing.
TEST(ResidentStore, TwoClientsInOneFrame) {
  Reading reading;
  reading.besides = [](std::uint32_t pos) { return std::vector<Made>{{3, 256}, {4 + pos / 6 % 2, 5000}, {3, 256}}; };
  Rig r(/*jitterUs=*/50, /*shuffle=*/3, /*threads=*/4, 0, {}, false, {}, reading.options());
  const auto run = [&](JobId id) {
    const auto sink = reading.add(r, id, Class::Master, 24, 6, [](std::uint32_t) { return std::vector<Made>{{1, 1000}, {3, 256}}; });
    ASSERT_TRUE(r.engine->wait(id, 30s));
    ASSERT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(sink->committed().size(), 24u);
  };
  run(1);
  EXPECT_GE(reading.checked, 24u);
  EXPECT_EQ(reading.loader->written, 2u);
  EXPECT_EQ(reading.second->written, 2u);
  const auto first = reading.joined.at(0);
  ASSERT_EQ(first->size(), 3u);
  EXPECT_EQ(madeOf(first->key(0).content).id, 1u);
  EXPECT_EQ(madeOf(first->key(2).content).id, 4u);
  EXPECT_NE(reading.joined.at(6), first);
  EXPECT_EQ(reading.joined.at(12), first);
  run(2);
  EXPECT_EQ(reading.joined.at(0), first);
  EXPECT_EQ(countersOf(r).rangeLoads, 4u);
  EXPECT_EQ(reading.loader->measured + reading.second->measured, 4u);

  const auto store = r.engine->residents();
  const auto a = reading.sets.at(0), b = reading.seconds.at(0);
  using Parts = std::vector<std::shared_ptr<const ResidentSet>>;
  EXPECT_EQ(store->join(Parts{a, nullptr}), a);
  EXPECT_EQ(store->join(Parts{a, a}), a);
  EXPECT_EQ(store->join(Parts{first, b}), first);
  EXPECT_EQ(store->join(Parts{nullptr}), nullptr);
  Rig other;
  EXPECT_THROW(other.engine->residents()->join(Parts{a, b}), std::invalid_argument);
}

// One client's contents are textures and the other's plain ranges, on a device that maps its resident memory: the textures
// alone are staged, and each client reads its own handles from its own set (Reading::check).
TEST(ResidentStore, TexturesBesidePlainRanges) {
  Reading reading;
  reading.second->texture = {gpu::Format::RGBA8Unorm, 16, 16, 1, 1, 1, gpu::kTexSampled};
  const std::uint64_t bytes = gpu::textureBytes(reading.second->texture);
  reading.besides = [&](std::uint32_t pos) { return std::vector<Made>{{4 + pos % 2, bytes}, {6, bytes}}; };
  Rig r(0, 0, 3, 0, {}, false, {}, reading.options());
  const auto sink = reading.add(r, 1, Class::Master, 8, 4, [](std::uint32_t) { return std::vector<Made>{{1, 1000}, {2, 256}}; });
  ASSERT_TRUE(r.engine->wait(1, 30s));
  ASSERT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
  EXPECT_EQ(sink->committed().size(), 8u);
  EXPECT_GE(reading.checked, 8u);
  EXPECT_EQ(countersOf(r).rangeLoads, 5u);
  ASSERT_TRUE(r.engine->settle(10s));
  const ResidentSet& all = *reading.joined.at(0);
  ASSERT_EQ(all.size(), 4u);
  for (std::uint32_t p = 0; p < 4; ++p)  // a submission carried the staged ones
    EXPECT_EQ(EngineTestPeer::resident(*r.engine, all, p)->uploadSerial() != 0, p >= 2) << "place " << p;
}

// What ends a job names the client's own content, whichever of the two it is: a loader that throws, and a set that the
// budget never holds.
TEST(ResidentStore, AJoinedSetNamesTheClientsContent) {
  Reading reading;
  std::atomic<bool> torn{true};
  reading.second->onWrite = [&](Made m) {
    if (m.id == 9 && torn) throw std::runtime_error("the picture is torn");
  };
  std::atomic<std::uint64_t> bytes{512};
  reading.besides = [&](std::uint32_t) { return std::vector<Made>{{8, 256}, {9, bytes}}; };
  Rig r(0, 0, 3, 0, {}, false, budgetsOf(0, 1 << 20), reading.options());
  const auto run = [&](JobId id) {
    reading.add(r, id, Class::Master, 4, 2, [](std::uint32_t) { return std::vector<Made>{{1, 512}}; });
    EXPECT_TRUE(r.engine->wait(id, 30s));
    return r.engine->failureText(id);
  };
  const std::string threw = run(1);
  EXPECT_EQ(r.engine->failure(1), Failure::Instantiation);
  EXPECT_NE(threw.find("test.made second content 9: the picture is torn"), std::string::npos) << threw;
  torn = false;
  bytes = 2 << 20;
  const std::string large = run(2);
  EXPECT_EQ(r.engine->failure(2), Failure::Impossible);
  EXPECT_NE(large.find("test.made second content 9 of 2097152 bytes, test.made content 1 of 512 bytes"), std::string::npos) << large;
  bytes = 512;
  EXPECT_EQ(run(3), "");
}

// Four small contents that each take long to write go to four threads: none returns before all of them write.
TEST(ResidentStore, SlowWritesShareTheThreads) {
  Reading reading;
  reading.loader->writeNs = 2'000'000;
  std::mutex m;
  std::condition_variable cv;
  std::set<std::thread::id> threads;
  bool together = true;
  reading.loader->onWrite = [&](Made) {
    std::unique_lock l(m);
    threads.insert(std::this_thread::get_id());
    cv.notify_all();
    if (!cv.wait_for(l, 10s, [&] { return threads.size() >= 4 || !together; })) together = false, cv.notify_all();
  };
  Rig r(0, 0, /*threads=*/4, 0, {}, false, {}, reading.options());
  reading.add(r, 1, Class::Master, 2, 1, [](std::uint32_t) { return contentsFrom(1, 4); });
  ASSERT_TRUE(r.engine->wait(1, 60s));
  EXPECT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
  EXPECT_TRUE(together) << threads.size() << " threads wrote";
  EXPECT_EQ(countersOf(r).loadTasks, 4u);
}

// Frame 0's contents are known only when frame 1's are being written already: they go before what is left of frame 1's.
TEST(ResidentStore, TheNearestFrameIsLoadedFirst) {
  Reading reading;
  reading.loader->writeNs = 2'000'000;  // a task each
  std::mutex m;
  std::condition_variable cv;
  std::vector<std::uint64_t> writes;
  bool open = false;
  reading.loader->onWrite = [&](Made made) {
    std::unique_lock l(m);
    writes.push_back(made.id);
    cv.notify_all();
    // The first write keeps its thread to the end, so that one thread takes all the others, in the pool's order.
    EXPECT_TRUE(cv.wait_for(l, 20s, [&] { return made.id == 11 ? writes.size() == 6 : open; }));
  };
  Rig r(0, 0, 0, 0, {}, false, {}, reading.options());
  r.reopen([](EngineOptions& o) { o.poolThreads = 2, o.narrowStart = false; });
  reading.add(r, 1, Class::Master, 2, 2, [&](std::uint32_t pos) {
    if (pos) return contentsFrom(11, 4);
    std::unique_lock l(m);
    EXPECT_TRUE(cv.wait_for(l, 20s, [&] { return !writes.empty(); }));
    return contentsFrom(1, 2);
  });
  // Asked for, and then queued: a step's tasks are queued before the next step.
  EXPECT_TRUE(within(20s, [&] { return countersOf(r).loadTasks == 6; }));
  const auto steps = [&] {
    std::uint64_t n = 0;
    r.engine->read([&](const Core& c) { n = c.processed(); });
    return n;
  };
  const std::uint64_t asked = steps();
  r.engine->sampleLoad(0);
  EXPECT_TRUE(within(20s, [&] { return steps() > asked; }));
  {
    std::lock_guard l(m);
    open = true;
  }
  cv.notify_all();
  ASSERT_TRUE(r.engine->wait(1, 60s));
  EXPECT_EQ(r.engine->failure(1), Failure::None) << r.engine->failureText(1);
  ASSERT_EQ(writes.size(), 6u);
  // It may take one more of frame 1's before frame 0's are queued.
  EXPECT_EQ((std::set(writes.begin(), writes.begin() + 4)), (std::set<std::uint64_t>{11, 12, 1, 2}));
}

// What a frame costs, whatever its scene holds: a set that is there is one count to the core, and one lookup to the
// store when the frame names the same contents as a frame before it.
TEST(ResidentStore, AFrameCostsTheSameWhateverItReads) {
  std::map<std::uint32_t, double> walked;
  for (const std::uint32_t n : {1u, 100u, 10'000u}) {
    Growth g;
    g.run({8, 4, false, contentsFrom(1, n)});
    const Growth::Cost c = g.run({100, 4, false, contentsFrom(1, n)}, 50);
    g.report(std::to_string(n) + " contents a frame", c);
    walked[n] = c.past();
    EXPECT_EQ(counters(g.core()).rangeLoads, n);
  }
  EXPECT_LE(walked[10'000], walked[1] * 1.1);
  EXPECT_LE(walked[100], walked[1] * 1.1);
}

// Threads that name the same new contents at once share the work of measuring them, once each, and get one set; and a
// store that nothing names any more holds nothing of what it knew.
TEST(ResidentStore, OneSetForEveryAsker) {
  Rig r;
  const auto store = r.engine->residents();
  const auto loader = std::make_shared<MadeLoader>();
  const auto contents = contentsFrom(1, 2000);
  std::vector<std::shared_ptr<const ResidentSet>> got(8);
  {
    std::vector<std::thread> askers;
    for (auto& g : got) askers.emplace_back([&] { g = store->request(madeRequest(contents, loader)); });
    for (auto& a : askers) a.join();
  }
  for (const auto& g : got) EXPECT_EQ(g, got[0]);
  EXPECT_EQ(loader->measured, 2000u);
  EXPECT_EQ(got[0]->layout(got[0]->place(7)).bytes, 256u);
  EXPECT_NE(store->request(madeRequest(contentsFrom(2, 1999), loader)), got[0]);
  got.clear();
  const auto last = store->request(madeRequest({{1, 256}}, loader));
  EXPECT_EQ(EngineTestPeer::storeCounts(*r.engine).sets, 1u);
  EXPECT_EQ(EngineTestPeer::storeCounts(*r.engine).contents, 1u);
}

// A hand run, in release (--gtest_also_run_disabled_tests): what a frame costs the scheduler as the engine's past grows.
TEST(TraceLoop, DISABLED_Growth) {
  for (const std::uint32_t n : {500u, 5000u, 20000u}) {
    Growth g;
    g.report("one job of " + std::to_string(n) + ", its last 200", g.run({n}, 200));
    g.held(n);
    if (n == 20000) g.report("a job of 500 after it, its last 200", g.run({500}, 200));
  }
  {
    Growth g;
    for (std::uint32_t i = 0; i < 100; ++i) g.run({1, 4, false, contentsFrom(1 + i * 50, 50)});
    g.report("a job of 500 after jobs that left 5,000 ranges, its last 200", g.run({500, 4, false, contentsFrom(1'000'000, 4)}, 200));
  }
  {
    Growth g;
    for (std::uint32_t i = 0; i < 10000; ++i) g.run({1});
    g.report("a job of 500 after 10,000 jobs of one frame, its last 200", g.run({500}, 200));
  }
}

// The least a light 2D frame can cost the scheduler, whatever renders it: one node at one step, its product warm, at a
// window of 4 and of 16, in a job of 3,000 frames and in one of ten minutes at 30 a second (or of the counts in
// PLD_LOOP_FLOOR_FRAMES, separated by spaces). The whole is the CPU time of the engine's own scheduler thread, a mean
// over the job; the parts are the last frames' of the same job on one thread, which reclaims after every step (the
// engine: after 64 and whenever nothing is posted). A hand run, in release.
TEST(TraceLoop, DISABLED_SchedulerFloor) {
  const char* const given = std::getenv("PLD_LOOP_FLOOR_FRAMES");
  std::istringstream counts(given ? given : "3000 18000");
  for (std::uint32_t frames = 0; counts >> frames;)
    for (const auto& [window, still, ahead] : {std::tuple{4u, true, false}, {16u, true, false}, {16u, false, false}, {16u, false, true}}) {
      const std::string at = std::to_string(frames) + " frames, window " + std::to_string(window) + (still ? "" : ahead ? ", products of their own made ahead" : ", products of their own");
      {
        Rig r;
        r.gpu->start();
        r.engine->add(framesJob(r, *r.engine, 1, {200, window, still, {}, ahead}));
        ASSERT_TRUE(r.engine->wait(1, 60s));
        const std::uint64_t from = EngineTestPeer::schedulerCpuNs(*r.engine);
        r.engine->add(framesJob(r, *r.engine, 2, {frames, window, still, {}, ahead}));
        ASSERT_TRUE(r.engine->wait(2, 1800s));
        const std::uint64_t to = EngineTestPeer::schedulerCpuNs(*r.engine);
        ASSERT_EQ(r.engine->failure(2), Failure::None) << r.engine->failureText(2);
        std::printf("[floor] %s: %.1f us of the scheduler thread's CPU a frame\n", at.c_str(),
                    double(to - from) / frames / 1000);
      }
      Growth g(Mutation::None, false);
      g.run({200, window, still, {}, ahead});
      g.report("[floor] " + at + ", on one thread, its last 1,000", g.run({frames, window, still, {}, ahead}, 1000));
      std::fflush(stdout);
    }
}

}  // namespace
}  // namespace palladion::render::loop
