// The frame loop end to end on the trace device (C12 N4, the frame loop plan, M1's "The trace device"): the same core
// the model checks, driven by the engine's threads against the layer and N3's stand-in kinds, with the test playing the
// GPU. Forced schedules: shuffled completion, a forced retry, the two-holds control, a counted error at k, a timeout at
// k and every later timeout of k; and the sink's ring with each consumer (eager, withholding until drained, never).
// Each run asserts the committed positions are a prefix in order, the job's end, and the record's fields. These are the
// concurrency tests the thread-sanitize job runs (ci/jobs.d/n4-loop.toml).
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>

#include "palladion/render/loop/engine.h"
#include "support.h"

namespace palladion::render::loop {
namespace {

using namespace std::chrono_literals;
using graph::test::World;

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
      committed_.push_back(o.position);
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
  std::uint32_t drains_ = 0;
  bool finished_ = false;
};

// ---- The positions ------------------------------------------------------------------------------------------------

// Every position is today's 3D frame at one step (N3's stand-ins: the view, the overlay, the composite, the encode
// root), so every position reads one product key: the first attempt to resolve it publishes it, the rest read it.
class TodaySource final : public JobSource {
 public:
  TodaySource(std::shared_ptr<const graph::Graph> g, std::shared_ptr<const graph::Canonical> c,
         std::shared_ptr<const graph::Plan> p)
      : g_(std::move(g)), c_(std::move(c)), p_(std::move(p)) {}
  std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
    auto d = std::make_shared<Described>();
    d->context = std::make_shared<standin::FrameContext>();
    d->graph = g_;
    d->canonical = c_;
    d->plan = p_;
    d->frameKey = 1000 + pos;
    return d;
  }

 private:
  std::shared_ptr<const graph::Graph> g_;
  std::shared_ptr<const graph::Canonical> c_;
  std::shared_ptr<const graph::Plan> p_;
};

// ---- The GPU, played by the test ----------------------------------------------------------------------------------

struct Decision {
  bool fail = false;   // the device's verdict: failed, counted against this submission
  bool raise = false;  // a validation message on no recording thread: counted against every outstanding submission
  std::string what;
  bool overflow = false;  // its judged readbacks report a pool that overflowed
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
      {
        std::lock_guard l(m_);
        auto it = subs_.find(p.front());
        if (it == subs_.end()) {
          // Made, and its maker has not yet said what it carries: wait for it.
        } else {
          segs = it->second;
        }
      }
      if (segs.empty()) {
        std::this_thread::sleep_for(10us);
        continue;
      }
      // What the GPU would have written: every judged readback zeroed (no overflow), unless the schedule says so.
      const Decision d = decide ? decide(segs) : Decision{};
      for (const SubmittedSegment& s : segs)
        for (std::uint32_t slot : s.readbacks) {
          std::span<std::byte> b = td_.bytes(*s.recording, slot);
          std::memset(b.data(), 0, b.size());
          if (d.overflow && b.size() >= sizeof(gpu::BumpCounterWords)) {
            const gpu::BumpCounterWords w{1024, 256, 64, 0};  // used past its capacity, 64 more refused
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
  World w{true};
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Graph> g;
  std::shared_ptr<const graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::unique_ptr<Gpu> gpu;
  std::shared_ptr<TestSink> sink;
  std::unique_ptr<Engine> engine;
  std::shared_ptr<JobSource> source;  // the positions' source (today's frame when unset)

  // `derived`: the device's derived budget (0: the default); `graph`: the positions' graph (today's 3D frame at one
  // step when unset); `tune`: sets the device's options and the engine's before either is made.
  explicit Rig(std::uint32_t jitterUs = 0, std::uint64_t shuffle = 0, std::uint32_t threads = 3, std::uint64_t derived = 0,
               std::function<graph::BuildResult(const graph::RegistrySnapshot&)> build = {}, bool transferQueue = false,
               const std::function<void(gpu::DeviceOptions&, EngineOptions&)>& tune = {}) {
    EngineOptions o;
    if (derived || transferQueue || tune) {
      gpu::DeviceOptions d;
      d.budgets.derived = derived;
      d.transferQueue = transferQueue;
      if (tune) tune(d, o);
      gpu::DeviceFacts f = gpu::trace::factsFor(w.cls);
      f.transferQueue = transferQueue;
      w.td = gpu::trace::TraceDevice::create(w.cls, f, d);  // before anything is made on the default one
    }
    preset = std::make_shared<const graph::ResolvedPreset>(w.preset());
    g = std::make_shared<const graph::Graph>(graph::test::built(
        build ? build(*w.snapshot()) : graph::test::today_3d(*w.snapshot(), 1, false, false)));
    graph::test::Planned p = graph::test::plan_of(*g, *preset, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    canonical = std::make_shared<const graph::Canonical>(std::move(p.canonical));
    plan = p.plan;
    gpu = std::make_unique<Gpu>(*w.td, jitterUs, 7);
    o.poolThreads = threads;
    o.shuffleSeed = shuffle;
    o.onSubmitted = [this](gpu::Serial s, const std::vector<SubmittedSegment>& segs) { gpu->submitted(s, segs); };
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
             const std::function<void(TestSink&)>& configure = {}) {
    sink = std::make_shared<TestSink>(ring, c);
    if (configure) configure(*sink);
    EngineJob j;
    j.spec.id = kJob;
    j.spec.window = window;
    j.spec.streams.push_back(StreamSpec{positions, ring});
    j.source = source ? source : std::make_shared<TodaySource>(g, canonical, plan);
    j.registry = w.snapshot();
    j.preset = preset;
    j.pipelines = w.pipelines();
    j.sinks.push_back(sink);
    gpu->start();
    engine->add(std::move(j));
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
    const Core::Counters& k = c.counters();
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
  EXPECT_EQ(h.needs, 0u);  // a need goes with its position's end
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
  r.engine->read([&](const Core& c) { EXPECT_GE(c.counters().retries + c.counters().cold, 1u); });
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
    EXPECT_EQ(c.counters().retries, 0u);
    for (const auto& [id, ar] : c.attemptRecords())
      if (ar.job == kJob && ar.pos == k) EXPECT_LE(id, timedOut.load()) << "position " << k << " was produced again";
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

// A plan with nodes of other frames is refused by name until the loop builds neighbour contexts (S11): rendered with
// this frame's data under a neighbour's key it would be wrong.
TEST(TraceLoop, OffsetPlanRefusedByName) {
  Rig r(0, 0, 3, 0, [](const graph::RegistrySnapshot& s) {
    return graph::test::today_3d_window(s, 1, 2, 1, graph::SceneFrames{0, 10});
  });
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("frame offset"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.sink->committed().empty());
}

// A product the derived budget refuses is never bound: the instantiation fails by its name.
TEST(TraceLoop, RefusedProductFailsByName) {
  Rig r(0, 0, 3, /*derived=*/256);
  r.start(2, 1);
  EXPECT_EQ(r.end(), Failure::Instantiation);
  EXPECT_NE(r.failureText().find("refused"), std::string::npos) << r.failureText();
  EXPECT_TRUE(r.sink->committed().empty());
}

// A description with no plan fails its instantiation by name, before anything reads the plan.
TEST(TraceLoop, MissingPlanFailsByName) {
  struct NoPlan final : JobSource {
    std::shared_ptr<const graph::Graph> g;
    std::shared_ptr<const graph::Canonical> c;
    std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
      auto d = std::make_shared<Described>();
      d->context = std::make_shared<standin::FrameContext>();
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
  EXPECT_TRUE(r.sink->committed().empty());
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


// The pool's loan cycle (`pool-loan-cycle`, after N2's FramePool.TheLoopsSmallestWorldSubmitsAfterOneUnwind), run
// through the engine with the device's reclaim thread on (the default, and the daemon's). The frame pool holds one idle
// 12 MiB scratch chunk under a 15.5 MiB frame budget, below the 16 MiB idle floor (a frame that passed and left it).
// One position of today's 3D frame: its first unit (a producer) and the next are raised to the same sizes (4 MiB of
// scratch and 1 MiB of each other kind), and any later unit keeps its own small sizes. The producer is lent the idle
// chunk for its scratch at the pool's bound, and the next unit (the reader, below) waits at the bound: its need opens.
// The attempt is unwound (below). The reader's need,
// kept by the position's unit across the unwind and presented by the retry's admission, is what the layer frees the
// chunk the producer gives back for (which of its steps starts the free is the layer's, and the test asserts only the
// outcome): the retry is served and the job finishes, with no reclaim call of the owner's. Without the need, the idle
// floor keeps the chunk, the next attempt's producer is lent it again, and the attempts cycle until the test's bound,
// which ends the job by cancelling it.
//
// The unwind is the test's (EngineOptions::onAdmission cancels the attempt when a unit after its first waits). M1's
// winner rule never unwinds here: the core counts the producer's lent chunk at its charge (4 MiB of scratch, not the
// 12 MiB it holds), so the reader's wait reads as covered, and a frame whose units together exceed the core's view of
// the budget is refused at once as impossible, so no narrower view reaches the wait either. The unwind on the layer's
// word ("wait", with nothing in flight to wake it) is M2's pool-bound fallback, outside this engine: the hook stands in
// for that revocation. When M2 lands, the test keeps the hook or drives the real path instead; what it asserts (the
// retry served, the job finished) stays the same.
TEST(TraceLoop, LoanCycleReaderNeedOutlivesTheUnwind) {
  const char* const kName = "LoanCycleReaderNeedOutlivesTheUnwind";
  constexpr std::uint64_t kMiB = std::uint64_t(1) << 20;
  constexpr std::uint64_t kIdle = 12 * kMiB;   // the idle chunk a passed frame left
  constexpr std::uint64_t kScratch = 4 * kMiB; // each unit's scratch
  constexpr std::uint64_t kPart = 1 * kMiB;    // each unit's stream, readback and textures
  constexpr std::uint64_t kUnit = kScratch + 3 * kPart;  // the producer's and the reader's charge
  constexpr std::uint64_t kRest = kMiB / 2;               // what the later units together may charge
  // The producer's other parts fill the pool beside the idle chunk to within kRest of its bound, so its scratch is lent
  // that chunk and the reader's finds neither room nor an idle chunk; the units fit once the idle chunk is freed.
  constexpr std::uint64_t kBudget = kIdle + 3 * kPart + kRest;
  static_assert(2 * kUnit + kRest <= kBudget && kIdle > kScratch && kBudget - kIdle < kScratch);
  struct Seen {
    std::mutex m;
    std::vector<std::string> oversize;  // a unit whose own parts exceed the sizes it is raised to
    std::uint32_t units = 0;            // the most units a first round had
    bool producerFirst = true;          // every first round's unit 0 publishes a product
    std::uint64_t rest = 0;             // the later units' charge in the instance being made
    std::uint64_t unwinds = 0;          // attempts the test unwound
  };
  auto seen = std::make_shared<Seen>();
  Rig r(0, 0, 3, 0, {}, false, [seen](gpu::DeviceOptions& d, EngineOptions& o) {
    d.budgets.frame = kBudget;  // reclaimThread stays on
    o.onAdmission = [seen](AttemptId, std::uint32_t round, std::uint32_t unit, const gpu::Admission& a) {
      if (a.frame || a.never || unit == 0 || round != 0) return false;
      std::lock_guard l(seen->m);
      ++seen->unwinds;  // a sibling waits while the producer holds: the attempt is unwound
      return true;
    };
    o.onUnit = [seen](std::uint32_t pos, std::uint32_t round, std::uint32_t unit, graph::Unit& u) {
      gpu::Reservation& res = u.reservation;
      std::lock_guard l(seen->m);
      if (round == 0) seen->units = std::max(seen->units, unit + 1);
      if (unit == 0) seen->rest = 0;
      if (round == 0 && unit == 0 && u.kind != graph::Unit::Kind::Producer) seen->producerFirst = false;
      if (unit >= 2) {  // a later unit keeps its sizes: together they fit the budget's last kRest
        std::uint64_t parts[4] = {res.scratch, res.stream, res.readback, res.textures}, sum = 0;
        for (std::uint64_t b : parts) sum += b ? (b + 255) / 256 * 256 : 0;
        seen->rest += sum;
        if (seen->rest > kRest)
          seen->oversize.push_back("position " + std::to_string(pos) + " unit " + std::to_string(unit) + ": " +
                                   std::to_string(sum) + " bytes, past the later units' " + std::to_string(kRest));
        return;
      }
      if (res.scratch > kScratch || res.stream > kPart || res.readback > kPart || res.textures > kPart) {
        seen->oversize.push_back("position " + std::to_string(pos) + " unit " + std::to_string(unit) + ": scratch " +
                                 std::to_string(res.scratch) + ", stream " + std::to_string(res.stream) +
                                 ", readback " + std::to_string(res.readback) + ", textures " +
                                 std::to_string(res.textures));
        return;
      }
      res.scratch = kScratch;
      res.stream = res.readback = res.textures = kPart;
    };
  });
  gpu::Device& dev = r.w.td->device();
  ASSERT_TRUE(dev.options().reclaimThread);
  {
    gpu::Reservation passed;
    passed.scratch = kIdle;
    gpu::Admission a = dev.admit(dev.frameBudget(), passed);
    ASSERT_TRUE(a.frame) << a.what;
    a.frame->release();  // nothing recorded on it: its chunk is idle at once
  }
  r.start(1, 1);
  const bool ended = r.engine->wait(kJob, 20s);
  std::uint64_t attempts = 0, unwinds = 0;
  r.engine->read([&](const Core& c) { attempts = c.counters().attempts; });
  if (!ended) r.engine->cancel(kJob);  // the cycle, bounded: the job ends by its cancellation
  {
    std::lock_guard l(seen->m);
    unwinds = seen->unwinds;
  }
  EXPECT_TRUE(ended) << "the job did not finish within 20 s: " << attempts << " attempts, " << unwinds
                     << " unwound after their reader waited at the bound (each next producer lent the idle chunk again)";
  {
    std::lock_guard l(seen->m);
    for (const std::string& o : seen->oversize) ADD_FAILURE() << "a unit larger than the world's sizes: " << o;
    EXPECT_GE(seen->units, 2u) << "the world is a producer unit and a unit after it";
    EXPECT_TRUE(seen->producerFirst) << "the first unit is not a producer";
  }
  ASSERT_EQ(r.end(), Failure::None) << r.failureText();
  summary(r, kName);
  checkCommitted(r, 1);
  EXPECT_GE(unwinds, 1u) << "the reader never waited at the bound: the world was not reached";
  std::printf("[trace] %-34s attempts %llu unwound %llu\n", kName, (unsigned long long)attempts,
              (unsigned long long)unwinds);
  checkLetGo(r);
}

}  // namespace
}  // namespace palladion::render::loop
