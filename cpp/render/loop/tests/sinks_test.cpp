// The frame loop's readback sinks (C12 N4, the frame loop plan's M1 and its sink section; S2, S7): the raw and the
// ffmpeg (FFV1) sinks of pld_loop_sinks, driven through the engine on the trace device with the test playing the GPU.
// What each position's output root would hold is written by the test into the slot the hook holds; the sink's bytes
// must equal it, through the readback hold, in position order.
//
// Most runs hold a slot of the test's own, so that a run can have several slots, of sizes it chooses: the stand-in output
// kind is wrapped here (test-only) to copy its product into an own Readback slot, and EngineOptions::outputSlots names
// that slot. ThroughTheOutputRoot below holds the output root's own slot, by the production rule.
#include <gtest/gtest.h>

#include <stdlib.h>
#ifdef __linux__
#include <sched.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>

#include "palladion/media/loop_sinks.h"
#include "palladion/media/process.h"
#include "palladion/media/readback_args.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/loop/tally_view.h"
#include "frame_context.h"
#include "output_world.h"
#include "support.h"

namespace palladion::render::loop {
// The engine's test seam (engine.h's friend): the master's child budget, and a call after each hold's drop.
struct EngineTestPeer {
  static const gpu::Budget* masterBudget(const Engine& e) { return e.masterBudget_; }
  static void onHoldDropped(Engine& e, std::function<void(AttemptId, std::size_t)> f) { e.onHoldDropped_ = std::move(f); }
};
namespace {

using namespace std::chrono_literals;
using graph::test::World;

constexpr JobId kJob = 1;
constexpr std::uint32_t kW = 64, kH = 64;  // World's raster
constexpr std::size_t kFrame = std::size_t(kW) * kH * 4;

// What position `pos`'s RGBA8 output holds: a pattern no two positions share.
std::vector<std::uint8_t> pattern(std::uint32_t pos) {
  std::vector<std::uint8_t> b(kFrame);
  for (std::size_t i = 0; i < b.size(); ++i) b[i] = std::uint8_t(pos * 37u + i * 11u + (i >> 8) * 3u);
  return b;
}

constexpr std::size_t kNv12Frame = std::size_t(kW) * kH * 3 / 2;
// ... and its output of `size` bytes: its NV12 output's are its own.
std::vector<std::uint8_t> outputOf(std::uint32_t pos, std::size_t size) {
  std::vector<std::uint8_t> b = pattern(size == kNv12Frame ? pos + 1000 : pos);
  if (size == kNv12Frame) b.resize(size);
  return size == b.size() ? b : std::vector<std::uint8_t>{};
}

media::VideoFormat format() { return {kW, kH, {30, 1}}; }

// ---- The pinned command line ----------------------------------------------------------------------------------------

// B18's settings are the present sink's: both sinks build them in one place (readback_args.h).
TEST(LoopSinks, FfmpegArgumentsAreThePresentSinks) {
  const std::vector<std::string> rgba = {
      "-hide_banner", "-nostats", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgba", "-s", "64x64",
      "-framerate", "30/1", "-color_primaries", "bt709", "-color_trc", "iec61966-2-1", "-i", "pipe:0", "-c:v", "ffv1",
      "-level", "3", "-pix_fmt", "bgra", "-f", "matroska", "-color_primaries", "bt709", "-color_trc", "iec61966-2-1",
      "out.mkv"};
  EXPECT_EQ(media::readbackFfmpegArgs(format(), false, {}, "out.mkv"), rgba);
  const std::vector<std::string> nv12 = media::readbackFfmpegArgs(format(), true, {}, "out.mkv");
  ASSERT_GT(nv12.size(), 9u);
  EXPECT_EQ(nv12[8], "nv12");
  EXPECT_NE(std::find(nv12.begin(), nv12.end(), "yuv420p"), nv12.end());
  EXPECT_NE(std::find(nv12.begin(), nv12.end(), "-colorspace"), nv12.end()) << "NV12 carries the matrix and range";
}

// ---- The sinks alone ------------------------------------------------------------------------------------------------

class Bytes final : public OutputHold {
 public:
  explicit Bytes(std::vector<std::uint8_t> b) : b_(std::move(b)) {}
  std::span<const std::byte> bytes() const override {
    return {reinterpret_cast<const std::byte*>(b_.data()), b_.size()};
  }

 private:
  std::vector<std::uint8_t> b_;
};

Output output(std::uint32_t pos, std::vector<std::uint8_t> b) {
  Output o;
  o.position = pos;
  o.bytes = std::make_shared<Bytes>(std::move(b));
  return o;
}

TEST(LoopSinks, RawSinkTakesPositionsInOrderAndFailsByName) {
  std::vector<std::uint32_t> got;
  media::LoopRawSinkOptions o;
  o.format = format();
  o.deliver = [&](std::uint32_t p, std::span<const std::uint8_t> b) {
    EXPECT_EQ(std::vector<std::uint8_t>(b.begin(), b.end()), pattern(p));
    got.push_back(p);
    return true;
  };
  std::string why;
  auto sink = media::createLoopRawSink(o, &why);
  ASSERT_TRUE(sink) << why;
  EXPECT_EQ(sink->ring(), 0u);
  EXPECT_TRUE(sink->readsBytes());
  EXPECT_FALSE(sink->drain());
  sink->commit(output(0, pattern(0)));
  sink->commit(output(1, pattern(1)));
  EXPECT_EQ(sink->failure(), "");
  sink->commit(output(3, pattern(3)));  // out of order: the stream fails by name
  EXPECT_NE(sink->failure().find("position 3"), std::string::npos) << sink->failure();
  sink->commit(output(2, pattern(2)));  // a failed stream takes nothing more
  EXPECT_EQ(sink->finish(), 2u);
  EXPECT_EQ(got, (std::vector<std::uint32_t>{0, 1}));

  auto short_ = media::createLoopRawSink(o, &why);
  short_->commit(output(0, std::vector<std::uint8_t>(kFrame - 4)));
  EXPECT_NE(short_->failure().find("16380 bytes"), std::string::npos) << short_->failure();
  auto none = media::createLoopRawSink(o, &why);
  none->commit(Output{});  // no hold at all
  EXPECT_NE(none->failure().find("holds 0 bytes"), std::string::npos) << none->failure();

  o.format = {62, 64, {30, 1}};
  EXPECT_FALSE(media::createLoopRawSink(o, &why));
  EXPECT_NE(why, "");
}

// A position is committed before its I/O (sink.h, 5 and 7): one whose I/O fails counts among finish()'s, undelivered.
TEST(LoopSinks, AFailedDeliveryStaysCommitted) {
  media::LoopRawSinkOptions o;
  o.format = format();
  std::uint32_t asked = 0;
  o.deliver = [&](std::uint32_t p, std::span<const std::uint8_t>) { return ++asked, p != 1; };
  std::string why;
  auto sink = media::createLoopRawSink(o, &why);
  ASSERT_TRUE(sink) << why;
  for (std::uint32_t p = 0; p < 3; ++p) sink->commit(output(p, pattern(p)));
  EXPECT_NE(sink->failure().find("position 1 could not be delivered"), std::string::npos) << sink->failure();
  EXPECT_EQ(asked, 2u) << "a failed stream was handed another position";
  EXPECT_EQ(sink->finish(), 2u);
}

// A frame is delivered once the child's pipe took all of it: a child that ends without reading fails the position it
// was handed (a frame larger than the pipe's buffer), not a later one or the finish.
TEST(LoopSinks, AChildThatNeverReadsFailsItsOwnPosition) {
  media::LoopReadbackSinkOptions o;
  o.format = {512, 512, {30, 1}};
  o.ffmpeg = "false";
  o.output = "unused.mkv";
  std::string why;
  auto sink = media::createLoopReadbackSink(o, &why);
  ASSERT_TRUE(sink) << why;
  sink->commit(output(0, std::vector<std::uint8_t>(512 * 512 * 4, 7)));
  EXPECT_NE(sink->failure().find("position 0"), std::string::npos) << sink->failure();
  EXPECT_EQ(sink->finish(), 1u);
}

// ---- The engine on the trace device -------------------------------------------------------------------------------

// The output kind's implementation (the stand-in's, t.encode's or, outside graph's test kinds, the loop's own) wrapped,
// test-only, to copy its product into `slots` own Readback slots, `held_frame`, which no frame keeps: the slots the hook
// holds in place of the root's own.
void heldFrameSlot(const std::string& id, graph::Executable& x, std::uint32_t slots) {
  const bool nv12 = id == output_implementation(graph::OutputKind::Nv12);
  if (id != "standin.encode" && id != "t.encode" && !nv12 && id != output_implementation(graph::OutputKind::Rgba8)) return;
  auto at = std::make_shared<std::atomic<std::uint32_t>>(0);  // the held slot's index among the fragment's own slots
  auto plan = x.plan;
  x.plan = [plan, at, slots](std::span<const graph::NodeShape> s, const graph::PlanContext& c) {
    graph::Fragment f = plan(s, c);
    const std::uint32_t n = std::uint32_t(f.slots.size());
    *at = n;
    for (std::uint32_t k = 0; k < slots; ++k) {
      f.slots.push_back(graph::test::bytes("held_frame", gpu::Memory::Readback));
      f.passes.push_back(graph::test::pass(
          "copy_frame", gpu::PassKind::Copy,
          {graph::test::use(graph::SlotRef::output(), gpu::Access::Read, gpu::kStageCopy),
           graph::test::use(graph::SlotRef::own(n + k), gpu::Access::Write, gpu::kStageCopy)}));
    }
    return f;
  };
  auto record = x.record;
  x.record = [record](graph::RecordContext& c) {
    if (c.tmpl.kind == gpu::PassKind::Copy && c.tmpl.name == "copy_frame")
      c.list.copy(c.pass, 0, 0, 4);
    else
      record(c);
  };
  auto sizes = x.sizes;
  x.sizes = [sizes, at, slots, nv12](const graph::SizeContext& c) {
    graph::Sizes s = sizes ? sizes(c) : graph::Sizes{};
    const std::uint32_t n = *at;
    if (s.slots.size() < n + slots) s.slots.resize(n + slots, 0);
    for (std::uint32_t k = 0; k < slots; ++k) s.slots[n + k] = nv12 ? nv12_bytes(c.width, c.height) : rgba8_bytes(c.width, c.height);
    return s;
  };
}

graph::test::ExecOptions heldOptions(std::uint32_t slots) {
  graph::test::ExecOptions o;
  o.wrap = [slots](const std::string& id, graph::Executable& x) { heldFrameSlot(id, x, slots); };
  return o;
}

// The unit's held_frame slots: its own Readback slots that are no judged readback.
std::vector<std::uint32_t> heldSlotOf(const graph::Unit& u) {
  std::set<std::uint32_t> judged;
  for (const graph::JudgedSegment& j : u.judged) judged.insert(j.readbacks.begin(), j.readbacks.end());
  std::vector<std::uint32_t> held;
  for (std::uint32_t s = 0; s < u.slots.size(); ++s)
    if (u.slots[s].role == graph::SlotSite::Role::Own && u.graph.slots[s].kind == gpu::SlotKind::Bytes &&
        u.graph.slots[s].memory == gpu::Memory::Readback && !judged.count(s))
      held.push_back(s);
  return held;
}

// ... the one the wrap copied output slot `chosen` to, by its size (one layout's differs from the other's).
std::uint32_t heldSlotFor(const graph::Unit& u, std::uint32_t chosen) {
  for (std::uint32_t s : heldSlotOf(u))
    if (u.graph.slots[s].bytes == u.graph.slots[chosen].bytes) return s;
  ADD_FAILURE() << "no held slot holds output slot " << chosen;
  return chosen;
}

// The loop's own output kinds, over a picture made by one pass in the composite's place.
void registerOutputs(graph::Registry& r, std::uint32_t heldSlots) {
  test::world(
      r,
      [](graph::Registry& in) {
        using namespace graph::test;
        add(in, impl("engine.composite", "check.picture", "", {regions::kPicture, "", {}},
                     [](std::span<const graph::NodeShape>, const graph::PlanContext&) {
                       graph::Fragment f;
                       f.passes = {pass("picture", gpu::PassKind::Compute,
                                        {use(graph::SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
                       return f;
                     }));
        line(in, "engine.composite", {"check.picture"});
      },
      [heldSlots](graph::Registry& in) {
        register_output_forms(in);
        for (graph::OutputKind k : {graph::OutputKind::Rgba8, graph::OutputKind::Nv12}) {
          graph::Implementation i = output_implementation_of(k);
          if (heldSlots) heldFrameSlot(i.id, i.exec, heldSlots);
          const std::string kind = i.kind, id = i.id;
          graph::test::add(in, std::move(i));
          graph::test::line(in, kind, {id});
        }
      });
}

class TodaySource final : public JobSource {
 public:
  TodaySource(std::shared_ptr<const graph::Graph> g, std::shared_ptr<const graph::Canonical> c,
              std::shared_ptr<const graph::Plan> p)
      : g_(std::move(g)), c_(std::move(c)), p_(std::move(p)) {}
  std::shared_ptr<const Described> describe(std::uint32_t, std::uint32_t pos) override {
    auto d = std::make_shared<Described>();
    d->context = test::frame_context(pos);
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

// Each position its own graph, so each publishes the product it reads.
class SeededSource final : public JobSource {
 public:
  explicit SeededSource(std::vector<std::shared_ptr<TodaySource>> each) : each_(std::move(each)) {}
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    if (before) before(pos);
    return each_.at(pos)->describe(s, pos);
  }
  std::function<void(std::uint32_t)> before;  // called as a position's description starts, on its thread

 private:
  std::vector<std::shared_ptr<TodaySource>> each_;
};

// The GPU, played by the test: completes the oldest submission, having written each judged readback (zeros: no
// overflow, unless `overflow` says so for that segment) and each position's output (its pattern) into the slot the
// engine holds for that attempt's round.
class Gpu {
 public:
  Gpu(gpu::trace::TraceDevice& td, std::uint32_t jitterUs, std::uint32_t seed) : td_(td), jitter_(jitterUs), rng_(seed) {}
  ~Gpu() { stop(); }
  // Whether that segment's judged readbacks report an overflow (`peek`: asked again later, nothing to record).
  std::function<bool(const SubmittedSegment&, bool peek)> overflow;
  std::uint32_t scale = 1;  // an overflow's words scaled by this (how much more its retry asks for)
  // A submission that overflows waits (up to 10 s) for this many submissions, itself among them, pending or completed
  // before it: the ones behind it then complete right after it, before its retry is made.
  std::size_t overflowBehind = 0;
  // True: that submission is not completed yet (asked again).
  std::function<bool(const std::vector<SubmittedSegment>&)> pause;
  void submitted(gpu::Serial s, const std::vector<SubmittedSegment>& segs) {
    std::lock_guard l(m_);
    subs_[s] = segs;
  }
  // Which picture a segment's output holds (null: its position's).
  std::function<std::uint32_t(const SubmittedSegment&)> picture;
  // Runs each completion (null: called as it is).
  std::function<void(const std::vector<SubmittedSegment>&, const std::function<void()>&)> around;
  // The output slots of (attempt, round): its frame unit's, which the engine asked for at record.
  void outputAt(AttemptId att, std::uint32_t round, std::vector<std::uint32_t> slots) {
    std::lock_guard l(m_);
    outputs_[{att, round}] = std::move(slots);
  }
  void start() {
    waitUntil_ = std::chrono::steady_clock::now() + 10s;
    th_ = std::thread([this] { run(); });
  }
  void stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
  }

 private:
  std::chrono::steady_clock::time_point waitUntil_;
  void run() {
    std::size_t done = 0;
    while (!stop_) {
      const std::vector<gpu::Serial> p = td_.pending();
      if (p.empty()) {
        std::this_thread::sleep_for(20us);
        continue;
      }
      std::vector<SubmittedSegment> segs;
      std::map<std::pair<AttemptId, std::uint32_t>, std::vector<std::uint32_t>> outs;
      {
        std::lock_guard l(m_);
        if (auto it = subs_.find(p.front()); it != subs_.end()) segs = it->second;
        outs = outputs_;
      }
      if (segs.empty()) {
        std::this_thread::sleep_for(10us);
        continue;
      }
      if (pause && pause(segs)) {
        std::this_thread::sleep_for(50us);
        continue;
      }
      if (overflowBehind && overflow && p.size() + done < overflowBehind &&
          std::chrono::steady_clock::now() < waitUntil_) {
        bool over = false;
        for (const SubmittedSegment& s : segs) over |= overflow(s, true);
        if (over) {
          std::this_thread::sleep_for(50us);
          continue;
        }
      }
      for (const SubmittedSegment& s : segs) {
        const bool over = overflow && overflow(s, false);
        for (std::uint32_t slot : s.readbacks) {
          std::span<std::byte> b = td_.bytes(*s.recording, slot);
          std::memset(b.data(), 0, b.size());
          if (over && b.size() >= sizeof(gpu::BumpCounterWords)) {
            const gpu::BumpCounterWords w{1024 * scale, 256, 64 * scale, 0};  // used past its capacity
            std::memcpy(b.data(), &w, sizeof w);
          }
        }
        if (auto it = outs.find({s.att, s.round}); it != outs.end() && !s.producer)
          for (std::uint32_t slot : it->second) {
            std::span<std::byte> b = td_.bytes(*s.recording, slot);
            const std::vector<std::uint8_t> want = outputOf(picture ? picture(s) : s.pos, b.size());
            if (b.size() == want.size()) std::memcpy(b.data(), want.data(), want.size());
          }
      }
      const auto complete = [&] { td_.complete(p.front()); };
      if (around)
        around(segs, complete);
      else
        complete();
      ++done;
      if (jitter_) std::this_thread::sleep_for(std::chrono::microseconds(rng_() % jitter_));
    }
  }
  gpu::trace::TraceDevice& td_;
  std::uint32_t jitter_;
  std::mt19937 rng_;
  std::mutex m_;
  std::map<gpu::Serial, std::vector<SubmittedSegment>> subs_;
  std::map<std::pair<AttemptId, std::uint32_t>, std::vector<std::uint32_t>> outputs_;
  std::atomic<bool> stop_{false};
  std::thread th_;
};

struct Rig {
  World w;
  std::shared_ptr<const graph::ResolvedPreset> preset;
  std::shared_ptr<const graph::Graph> g;
  std::shared_ptr<const graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::unique_ptr<Gpu> gpu;
  std::unique_ptr<Engine> engine;
  std::shared_ptr<JobSource> source;  // null: every position the rig's graph
  std::vector<std::shared_ptr<TodaySource>> each;  // seedEach's, by position
  Class cls = Class::Master;
  std::uint64_t estimateNs = 0;

  // `held`: the hook holds the wrapped held_frame slot (the default); false: the output root's own.
  // `tune` adjusts the engine's options; `device` the trace device's. `pool`: the test kinds' chain t.fill -> t.pool ->
  // t.encode, whose frame unit is judged (an overflow forced per position), in place of today's 3D frame over the
  // stand-ins (whose one judged work is a product every position shares). `slots`: how many own slots the wrap copies
  // the output to. `outputs`: the loop's own output kinds at these roots, chosen by the production rule (a wrapped slot in
  // place of the chosen one while `held`); empty: the test kinds', whose slot the test names.
  explicit Rig(bool held = true, std::uint32_t jitterUs = 0, std::uint64_t shuffle = 0,
               const std::function<void(EngineOptions&)>& tune = {}, std::optional<gpu::DeviceOptions> device = {},
               bool pool = false, std::uint32_t slots = 1, const std::set<graph::OutputKind>& outputs = {})
      : w(!pool, gpu::DeviceClass::VulkanCore, held ? heldOptions(slots) : graph::test::ExecOptions{}) {
    if (!outputs.empty()) {
      w.r = graph::Registry{};
      registerOutputs(w.r, held ? slots : 0);
    }
    if (device) w.td = gpu::trace::TraceDevice::create(w.cls, gpu::trace::factsFor(w.cls), *device);
    preset = std::make_shared<const graph::ResolvedPreset>(w.preset());
    g = std::make_shared<const graph::Graph>(
        !outputs.empty() ? graph::test::built(test::picture_graph(*w.snapshot(), outputs, kW, kH))
        : pool ? graph::test::chain(*w.snapshot(), {{"t.pool", graph::test::seed(1)}})
             : graph::test::built(graph::test::today_3d(*w.snapshot(), 1, false, false)));
    graph::test::Planned p = graph::test::plan_of(*g, *preset, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    canonical = std::make_shared<const graph::Canonical>(std::move(p.canonical));
    plan = p.plan;
    gpu = std::make_unique<Gpu>(*w.td, jitterUs, 7);
    EngineOptions o;
    o.publishAll = true;  // the tests are over units that make and read one another's products
    o.poolThreads = 4;
    o.shuffleSeed = shuffle;
    o.onSubmitted = [this](gpu::Serial s, const std::vector<SubmittedSegment>& segs) { gpu->submitted(s, segs); };
    Gpu* player = gpu.get();
    o.onOutputSlots = [player](AttemptId att, std::uint32_t round, const std::vector<std::uint32_t>& slots) {
      player->outputAt(att, round, slots);
    };
    if (held && !outputs.empty())
      o.heldSlotOf = heldSlotFor;
    else if (held)
      o.outputSlots = [](AttemptId, std::uint32_t, const graph::Unit& u) {
        return u.kind == graph::Unit::Kind::Frame ? heldSlotOf(u) : std::vector<std::uint32_t>{};
      };
    if (tune) tune(o);
    engine = std::make_unique<Engine>(w.td->device(), std::move(o));
  }
  ~Rig() {
    if (engine) engine->settle(10s);
    gpu->stop();
    w.td->completeAll();
    engine.reset();
  }
  void start(std::uint32_t positions, std::uint32_t window, std::shared_ptr<Sink> sink) {
    EngineJob j;
    j.spec.id = kJob;
    j.spec.window = window;
    j.spec.cls = cls;
    j.estimateNs = estimateNs;
    j.spec.streams.push_back(StreamSpec{positions, 0});
    j.source = source ? source : std::make_shared<TodaySource>(g, canonical, plan);
    j.registry = w.snapshot();
    j.preset = preset;
    j.pipelines = w.pipelines();
    j.sinks.push_back(std::move(sink));
    gpu->start();
    engine->add(std::move(j));
  }
  // A chain with a shared pool of another seed at each position: each publishes its own product.
  void seedEach(std::uint32_t positions) {
    each.clear();
    for (std::uint32_t p = 0; p < positions; ++p) {
      auto gp = std::make_shared<const graph::Graph>(
          graph::test::chain(*w.snapshot(), {{"t.pool_shared", graph::test::seed(p + 1)}}));
      graph::test::Planned made = graph::test::plan_of(*gp, *preset, w.r);
      EXPECT_TRUE(made.plan) << made.error;
      each.push_back(std::make_shared<TodaySource>(
          gp, std::make_shared<const graph::Canonical>(std::move(made.canonical)), made.plan));
    }
    source = std::make_shared<SeededSource>(each);
  }
  Failure end() {
    if (!engine->wait(kJob, 30s)) {
      ADD_FAILURE() << "the job did not end within its bound";
      engine->read([&](const Core& c) { std::printf("%s", c.describe().c_str()); });
    }
    return engine->failure(kJob);
  }
  std::string text() { return engine->failureText(kJob); }
  End endOf(std::uint32_t pos) {
    End e = End::None;
    engine->read([&](const Core& c) {
      if (auto it = c.positionRecords().find(Core::positionKey(kJob, 0, pos)); it != c.positionRecords().end())
        e = it->second.end;
    });
    return e;
  }
  CoreCounters counts() {
    CoreCounters k;
    engine->read([&](const Core& c) { k = counters(c); });
    return k;
  }
};

// A raw sink collecting what it is given, in order; `gate` (when set) runs first in each delivery, on the stream thread.
struct Collected {
  std::mutex m;
  std::vector<std::uint32_t> positions;
  std::map<std::uint32_t, std::vector<std::uint8_t>> frames;
  std::function<bool(std::uint32_t)> gate;
  std::shared_ptr<Sink> sink(BytesLayout layout = BytesLayout::Rgba8) {
    media::LoopRawSinkOptions o;
    o.format = format();
    o.layout = layout;
    o.deliver = [this](std::uint32_t p, std::span<const std::uint8_t> b) {
      if (gate && !gate(p)) return false;
      std::lock_guard l(m);
      positions.push_back(p);
      frames[p].assign(b.begin(), b.end());
      return true;
    };
    std::string why;
    auto s = media::createLoopRawSink(o, &why);
    EXPECT_TRUE(s) << why;
    return s;
  }
  std::vector<std::uint32_t> got() {
    std::lock_guard l(m);
    return positions;
  }
};

void expectFrames(Collected& c, std::uint32_t n, std::size_t size = kFrame, std::uint32_t picture = 0) {
  std::lock_guard l(c.m);
  ASSERT_EQ(c.positions.size(), n);
  for (std::uint32_t i = 0; i < n; ++i) {
    EXPECT_EQ(c.positions[i], i) << "delivered out of order";
    EXPECT_TRUE(c.frames[i] == outputOf(picture + i, size)) << "position " << i << "'s bytes are not what its output held";
  }
}

// Each position delivered, and the engine holding nothing for it once settled.
void expectDelivered(Rig& r, std::uint32_t n) {
  for (std::uint32_t p = 0; p < n; ++p) EXPECT_EQ(r.endOf(p), End::Delivered) << "position " << p;
  ASSERT_TRUE(r.engine->settle(10s));
  const Engine::Holding h = r.engine->holding();
  EXPECT_EQ(h.holds, 0u) << "a readback hold outlived its position";
  EXPECT_EQ(h.attempts, 0u);
}

// The raw sink through the readback hold, completions shuffled: bytes equal to each output, in position order.
TEST(SinkLoop, RawThroughTheReadbackHold) {
  Rig r(true, /*jitterUs=*/300, /*shuffle=*/11);
  Collected c;
  r.start(12, 4, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  expectFrames(c, 12);
  expectDelivered(r, 12);
}

// A source that cannot describe one position, in each way one can fail: its job ends by that text at once, with no retry
// and an in-order prefix of the earlier positions committed, and another job on the device delivers its own bytes.
TEST(SinkLoop, ARefusedDescriptionFailsItsJobAlone) {
  constexpr std::uint32_t kBad = 3;
  struct Refusing final : JobSource {
    std::shared_ptr<JobSource> rest;
    std::function<std::shared_ptr<const Described>()> bad;
    std::atomic<std::uint32_t> asked{0};
    std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
      if (pos != kBad) return rest->describe(s, pos);
      ++asked;
      return bad();
    }
  };
  const std::vector<std::pair<std::string, std::function<std::shared_ptr<const Described>()>>> cases{
      {"no such mesh",
       [] {
         auto d = std::make_shared<Described>();
         d->refusal = "no such mesh";
         d->ranges = {RangeNeed{1, 1ull << 50, true, false, 1}};  // never read: no store could hold it
         return d;
       }},
      {"the package is torn", []() -> std::shared_ptr<const Described> { throw std::runtime_error("the package is torn"); }},
      {"the job's source threw something that is no std::exception",
       []() -> std::shared_ptr<const Described> { throw 7; }},
      {"the job's source returned no description", [] { return nullptr; }},
  };
  for (const auto& [reason, bad] : cases) {
    SCOPED_TRACE(reason);
    Collected refused, good;
    Rig r(true, /*jitterUs=*/200, /*shuffle=*/13);
    auto source = std::make_shared<Refusing>();
    source->rest = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
    source->bad = bad;
    r.source = source;
    r.start(8, 4, refused.sink());
    EngineJob j;
    j.spec.id = kJob + 1;
    j.spec.window = 3;
    j.spec.streams.push_back(StreamSpec{10, 0});
    j.source = source->rest;
    j.registry = r.w.snapshot();
    j.preset = r.preset;
    j.pipelines = r.w.pipelines();
    j.sinks.push_back(good.sink());
    r.engine->add(std::move(j));
    EXPECT_EQ(r.end(), Failure::Instantiation);
    EXPECT_EQ(r.text(), "position 3: " + reason);
    EXPECT_EQ(source->asked, 1u);
    EXPECT_EQ(r.counts().retries, 0u);
    ASSERT_TRUE(r.engine->wait(kJob + 1, 30s));
    EXPECT_EQ(r.engine->failure(kJob + 1), Failure::None) << r.engine->failureText(kJob + 1);
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(r.engine->holding().attempts, 0u);
    const std::size_t before = refused.got().size();
    EXPECT_LE(before, kBad);
    expectFrames(refused, std::uint32_t(before));
    expectFrames(good, 10);
  }
}

// One job with two streams of different pictures: each sink is given its own stream's bytes, in order.
TEST(SinkLoop, EachStreamsSinkGetsItsOwnBytes) {
  constexpr std::uint32_t kOther = 100;
  for (const std::uint64_t shuffle : {0, 17, 18}) {
    SCOPED_TRACE(shuffle);
    Collected first, second;
    Rig r(true, /*jitterUs=*/200, shuffle);
    r.gpu->picture = [&r](const SubmittedSegment& s) {
      std::uint32_t stream = 0;
      r.engine->read([&](const Core& c) { stream = c.attemptRecords().at(s.att).stream; });
      return stream * kOther + s.pos;
    };
    EngineJob j;
    j.spec.id = kJob;
    j.spec.window = 3;
    j.spec.streams = {StreamSpec{5, 0}, StreamSpec{9, 0}};
    j.source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
    j.registry = r.w.snapshot();
    j.preset = r.preset;
    j.pipelines = r.w.pipelines();
    j.sinks = {first.sink(), second.sink()};
    r.gpu->start();
    r.engine->add(std::move(j));
    ASSERT_EQ(r.end(), Failure::None) << r.text();
    ASSERT_TRUE(r.engine->settle(10s));
    expectFrames(first, 5);
    expectFrames(second, 9, kFrame, kOther);
    EXPECT_EQ(r.engine->holding().holds, 0u);
  }
}

// Two threads add a job each at the same moment, for many rounds on one engine: each job's sink is given its own job's
// bytes, all of them, in order. The core numbers streams as it hears of jobs, so a job posted out of the order the
// engine numbered them in would have its outputs delivered to the other's sink. The first of a round to be inside add()
// holds the engine's lock until the other waits for it. On Linux the two share a CPU and the first yields it to the other
// at the lock's release (SCHED_IDLE), so a post after the release comes second.
TEST(SinkLoop, JobsAddedAtOnceKeepTheirStreams) {
  constexpr std::uint32_t kRounds = 30, kLengths[2] = {1, 3};
  struct Round {
    std::atomic<std::uint32_t> ready{0}, inside{0};
  };
  struct Racing final : Sink {
    Round* round = nullptr;
    std::mutex m;
    std::vector<std::vector<std::uint8_t>> frames;
    std::uint32_t ring() const override { return 0; }
    bool readsBytes() const override { return true; }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
    void onRelease(std::function<void(std::uint32_t)>) override {  // called by add(), under the engine's lock
      if (round->inside.fetch_add(1)) return;
#ifdef __linux__
      const sched_param none{};
      sched_setscheduler(0, SCHED_IDLE | SCHED_RESET_ON_FORK, &none);  // this thread alone, not the stream's it makes
#endif
      std::this_thread::sleep_for(200us);
    }
    void commit(const Output& o) override {
      const std::span<const std::byte> b = o.bytes->bytes();
      const auto* p = reinterpret_cast<const std::uint8_t*>(b.data());
      std::lock_guard l(m);
      frames.emplace_back(p, p + b.size());
    }
    bool drain() override { return false; }
    std::uint32_t finish() override {
      std::lock_guard l(m);
      return std::uint32_t(frames.size());
    }
  };
  Rig r;
  const auto picture = [](JobId job, std::uint32_t pos) { return std::uint32_t(job) * 4 + pos; };
  r.gpu->picture = [&](const SubmittedSegment& s) { return picture(s.job, s.pos); };
  r.gpu->start();
  const auto source = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  for (std::uint32_t k = 0; k < kRounds; ++k) {
    SCOPED_TRACE("round " + std::to_string(k));
    Round round;  // read by the two add() calls alone
    std::shared_ptr<Racing> sinks[2];
    const auto idOf = [k](std::uint32_t t) { return JobId(2 * k + t + 1); };
    EngineJob jobs[2];
    for (std::uint32_t t = 0; t < 2; ++t) {
      auto sink = std::make_shared<Racing>();
      sink->round = &round;
      EngineJob& j = jobs[t];
      j.spec.id = idOf(t);
      j.spec.window = 2;
      j.spec.streams.push_back(StreamSpec{kLengths[t], 0});
      j.source = source;
      j.registry = r.w.snapshot();
      j.preset = r.preset;
      j.pipelines = r.w.pipelines();
      j.sinks.push_back(sink);
      sinks[t] = std::move(sink);
    }
    {
#ifdef __linux__
      const int cpu = std::max(0, sched_getcpu());
#endif
      std::vector<std::jthread> adders;
      for (EngineJob& j : jobs)
        adders.emplace_back([&] {
#ifdef __linux__
          cpu_set_t one;
          CPU_ZERO(&one);
          CPU_SET(cpu, &one);
          sched_setaffinity(0, sizeof one, &one);
#endif
          round.ready.fetch_add(1);
          while (round.ready < 2) std::this_thread::yield();
          r.engine->add(std::move(j));
        });
    }
    for (std::uint32_t t = 0; t < 2; ++t) {
      const JobId id = idOf(t);
      ASSERT_TRUE(r.engine->wait(id, 10s)) << "job " << id << " did not end";
      ASSERT_EQ(r.engine->failure(id), Failure::None) << r.engine->failureText(id);
    }
    ASSERT_TRUE(r.engine->settle(10s));
    for (std::uint32_t t = 0; t < 2; ++t) {
      Racing& s = *sinks[t];
      std::lock_guard l(s.m);
      ASSERT_EQ(s.frames.size(), kLengths[t]) << "job " << idOf(t) << "'s sink was given another job's outputs";
      for (std::uint32_t p = 0; p < kLengths[t]; ++p)
        ASSERT_TRUE(s.frames[p] == outputOf(picture(idOf(t), p), kFrame)) << "job " << idOf(t) << ", position " << p;
    }
  }
}

std::vector<std::uint8_t> readAll(const std::string& path) {
  std::FILE* f = std::fopen(path.c_str(), "rb");
  std::vector<std::uint8_t> out;
  if (!f) return out;
  std::uint8_t buf[65536];
  for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + n);
  std::fclose(f);
  return out;
}

struct TempDir {
  std::filesystem::path p;
  TempDir() {
    std::string t = (std::filesystem::temp_directory_path() / "pld-loop-sinks-XXXXXX").string();
    p = ::mkdtemp(t.data()) ? t : std::string();
  }
  ~TempDir() {
    std::error_code ec;
    if (!p.empty()) std::filesystem::remove_all(p, ec);
  }
};

// The FFV1 file decodes to the raw sink's frames bit for bit (M1's evidence, on the trace device): the raw sink's run
// and the FFV1 sink's run of the same job, each through the hold with completions shuffled.
void ffv1MatchesRaw(bool held) {
  std::set<graph::OutputKind> outputs;
  if (!held) outputs = {graph::OutputKind::Rgba8};
  Collected raw;
  {
    Rig r(held, 300, 5, {}, {}, false, 1, outputs);
    r.start(10, 3, raw.sink());
    ASSERT_EQ(r.end(), Failure::None) << r.text();
    expectFrames(raw, 10);
  }
  TempDir dir;
  ASSERT_FALSE(dir.p.empty());
  const std::string file = (dir.p / "out.mkv").string();
  {
    Rig r(held, 300, 9, {}, {}, false, 1, outputs);
    media::LoopReadbackSinkOptions o;
    o.format = format();
    o.output = file;
    std::string why;
    auto sink = media::createLoopReadbackSink(o, &why);
    ASSERT_TRUE(sink) << why;
    r.start(10, 3, sink);
    ASSERT_EQ(r.end(), Failure::None) << r.text();
    expectDelivered(r, 10);
  }
  const std::string decoded = (dir.p / "decoded.rgba").string();
  const media::RunResult d = media::run(media::pinnedTool("ffmpeg"),
                                        {"-hide_banner", "-loglevel", "error", "-y", "-i", file, "-f", "rawvideo",
                                         "-pix_fmt", "rgba", decoded});
  ASSERT_EQ(d.status, 0) << d.err;
  const std::vector<std::uint8_t> bytes = readAll(decoded);
  ASSERT_EQ(bytes.size(), 10 * kFrame);
  for (std::uint32_t p = 0; p < 10; ++p)
    EXPECT_TRUE(std::equal(raw.frames[p].begin(), raw.frames[p].end(), bytes.begin() + std::ptrdiff_t(p * kFrame)))
        << "frame " << p << " of the FFV1 file differs from the raw sink's";
  const media::RunResult probe = media::run(media::pinnedTool("ffprobe"),
                                            {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                             "stream=codec_name,pix_fmt", "-of", "csv=p=0", file});
  EXPECT_EQ(probe.status, 0) << probe.err;
  EXPECT_NE(probe.out.find("ffv1"), std::string::npos) << probe.out;
}
TEST(SinkLoop, Ffv1DecodesToTheRawFrames) { ffv1MatchesRaw(true); }

// S2: the sink's I/O never blocks a hook. Position 0's delivery waits until the hooks of the positions behind it have
// run and taken their holds (3 more in a window of 4); a hook that waited on the sink would never get there.
TEST(SinkLoop, HooksNeverWaitOnTheSink) {
  Rig r(true, 100, 3);
  Collected c;
  std::atomic<bool> reached{false};
  Engine* engine = r.engine.get();
  c.gate = [&](std::uint32_t p) {
    if (p != 0) return true;
    const auto until = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < until) {
      if (engine->holding().holds >= 3) {
        reached = true;
        break;
      }
      std::this_thread::sleep_for(1ms);
    }
    return true;
  };
  r.start(8, 4, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  EXPECT_TRUE(reached.load()) << "the hooks of later positions did not run while position 0's I/O was held";
  expectFrames(c, 8);
  expectDelivered(r, 8);
}

// S7: a failed I/O at position k ends the job by name; nothing above k reaches the sink; k is committed and never
// delivered; what was delivered before it stays delivered.
TEST(SinkLoop, FailedIoAtKStopsTheJob) {
  Rig r(true, 200, 4);
  Collected c;
  std::atomic<std::uint32_t> above{0};
  c.gate = [&](std::uint32_t p) {
    if (p > 3) ++above;
    return p != 3;
  };
  r.start(12, 4, c.sink());
  ASSERT_EQ(r.end(), Failure::Sink) << r.text();
  EXPECT_NE(r.text().find("position 3 could not be delivered"), std::string::npos) << r.text();
  EXPECT_EQ(above.load(), 0u) << "a position above the failed one reached the sink";
  EXPECT_EQ(c.got(), (std::vector<std::uint32_t>{0, 1, 2}));
  for (std::uint32_t p = 0; p < 3; ++p) EXPECT_EQ(r.endOf(p), End::Delivered) << "position " << p;
  EXPECT_EQ(r.endOf(3), End::Committed);
  for (std::uint32_t p = 4; p < 12; ++p) {
    const End e = r.endOf(p);
    EXPECT_TRUE(e == End::None || e == End::Abandoned) << "position " << p;
  }
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.engine->holding().holds, 0u);
}

// ---- Runs of equal frames (JobSource::frames) ------------------------------------------------------------------------

// The rig's source, each position standing for a run.
struct RunSource final : JobSource {
  std::shared_ptr<JobSource> of;
  std::vector<std::uint32_t> lengths;
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override { return of->describe(s, pos); }
  std::uint32_t frames(std::uint32_t, std::uint32_t pos) const override { return lengths.at(pos); }
};
void startRuns(Rig& r, std::vector<std::uint32_t> lengths, std::uint32_t window, std::shared_ptr<Sink> sink) {
  auto s = std::make_shared<RunSource>();
  s->of = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  s->lengths = std::move(lengths);
  r.source = s;
  r.start(std::uint32_t(s->lengths.size()), window, std::move(sink));
}

// A sink that knows nothing of runs gets each frame of one, in its place, with the bytes of the position it stands for.
TEST(SinkLoop, ASinkGetsEachFrameOfARun) {
  Rig r(true, 200, 4);
  Collected c;
  const std::vector<std::uint32_t> lengths{1, 5, 1, 3};
  startRuns(r, lengths, 3, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  std::uint32_t frame = 0;
  {
    std::lock_guard l(c.m);
    ASSERT_EQ(c.positions.size(), 10u);
    for (std::uint32_t p = 0; p < lengths.size(); ++p)
      for (std::uint32_t k = 0; k < lengths[p]; ++k, ++frame) {
        EXPECT_EQ(c.positions[frame], frame) << "delivered out of order";
        EXPECT_TRUE(c.frames[frame] == outputOf(p, c.frames[frame].size())) << "frame " << frame << " is not position " << p << "'s";
      }
  }
  expectDelivered(r, 4);  // a position each, whatever it stands for
}

// The rig's source, where a position can repeat the one before (Described::repeats), found when it is described. Each
// stands for as many frames as `lengths` says, a repeat too.
struct RepeatSource final : JobSource {
  std::shared_ptr<JobSource> of;
  std::string chain;  // '.' is drawn, 'r' a repeat
  std::vector<std::uint32_t> lengths;
  bool says = true;
  std::shared_ptr<const Described> describe(std::uint32_t s, std::uint32_t pos) override {
    if (chain.at(pos) == '.') return of->describe(s, pos);
    std::this_thread::sleep_for(1ms);  // so the picture is finished first
    auto d = std::make_shared<Described>();
    d->repeats = true;
    return d;
  }
  std::uint32_t frames(std::uint32_t, std::uint32_t pos) const override { return lengths.empty() ? 1 : lengths.at(pos); }
  bool mayRepeat(std::uint32_t) const override { return says; }
};
std::shared_ptr<RepeatSource> startRepeats(Rig& r, std::string chain, std::vector<std::uint32_t> lengths,
                                           std::uint32_t window, std::shared_ptr<Sink> sink, bool says = true) {
  auto s = std::make_shared<RepeatSource>();
  s->of = std::make_shared<TodaySource>(r.g, r.canonical, r.plan);
  s->chain = std::move(chain);
  s->lengths = std::move(lengths);
  s->says = says;
  r.source = s;
  r.start(std::uint32_t(s->chain.size()), window, std::move(sink));
  return s;
}

// Every frame a job has comes out as if each were drawn: a repeat's with the bytes of the picture it repeats, in its
// place. Only the others are drawn. A window of one, whose head's chain nothing in the window ends, too.
TEST(SinkLoop, ARepeatPutsOutThePictureBeforeIt) {
  const std::string chain = ".rrr..r.rrrrr" + std::string(51, 'r') + ".r";
  for (const std::uint32_t window : {1u, 3u, 26u}) {
    SCOPED_TRACE("a window of " + std::to_string(window));
    Rig r(true, 200, 4);
    Collected c;
    std::vector<std::uint32_t> lengths(chain.size(), 1);
    lengths[2] = 3, lengths[4] = 2;
    startRepeats(r, chain, lengths, window, c.sink());
    ASSERT_EQ(r.end(), Failure::None) << r.text();
    std::uint32_t frame = 0;
    {
      std::lock_guard l(c.m);
      ASSERT_EQ(c.positions.size(), chain.size() + 3);
      for (std::uint32_t p = 0, drawn = 0; p < chain.size(); ++p) {
        if (chain[p] == '.') drawn = p;
        for (std::uint32_t k = 0; k < lengths[p]; ++k, ++frame) {
          EXPECT_EQ(c.positions[frame], frame) << "delivered out of order";
          EXPECT_TRUE(c.frames[frame] == outputOf(drawn, c.frames[frame].size())) << "frame " << frame << " is not position " << drawn << "'s";
        }
      }
    }
    expectDelivered(r, std::uint32_t(chain.size()));
    r.engine->read([&](const Core& core) {
      EXPECT_EQ(core.attemptRecords().size(), std::size_t(std::ranges::count(chain, '.')));
    });
  }
}

// A repeat where none may be would wait for ever, or be put out as nothing: the job ends by name.
TEST(SinkLoop, ARepeatWhereNoneMayBeIsRefused) {
  const std::string late = "." + std::string(63, 'r') + "r";
  for (const auto& [chain, says, at] : {std::tuple{std::string("r."), true, 0}, {std::string(".r."), false, 1}, {late, true, 64}}) {
    SCOPED_TRACE(at);
    Rig r(true, 200, 4);
    Collected c;
    startRepeats(r, chain, {}, 3, c.sink(), says);
    ASSERT_EQ(r.end(), Failure::Instantiation) << r.text();
    EXPECT_NE(r.text().find("position " + std::to_string(at) + ": "), std::string::npos) << r.text();
    ASSERT_TRUE(r.engine->settle(10s));
  }
}

// A cancel inside a run is heard at its next frame, and a failed write ends the job there: nothing later is written.
TEST(SinkLoop, ARunEndsAtAStopOrAFailedWrite) {
  for (const bool cancel : {true, false}) {
    SCOPED_TRACE(cancel ? "cancelled" : "a failed write");
    Rig r(true, 200, 4);
    Collected c;
    Engine* engine = r.engine.get();
    c.gate = [&](std::uint32_t p) {
      if (p != 40) return true;
      if (!cancel) return false;
      engine->cancel(kJob);
      std::this_thread::sleep_for(50ms);  // the stop reaches the job while this frame's I/O is held
      return true;
    };
    startRuns(r, {1, 1000, 1}, 3, c.sink());
    ASSERT_EQ(r.end(), cancel ? Failure::Cancelled : Failure::Sink) << r.text();
    EXPECT_EQ(c.got().size(), cancel ? 41u : 40u);
    if (!cancel) {
      EXPECT_NE(r.text().find("position 40 could not be delivered"), std::string::npos) << r.text();
    }
    ASSERT_TRUE(r.engine->settle(10s));
    EXPECT_EQ(r.engine->holding().holds, 0u);
  }
}

// A sink with a ring gets a run once, with its length, and has to put that many frames out: one that puts out one for a
// run ends its job by name, where the video would have been shorter without a word.
TEST(SinkLoop, ARingSinkTakesARunWithItsLength) {
  struct RingSink final : Sink {
    bool ignores = false;
    std::mutex m;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> got;  // place, count
    std::uint32_t put = 0;
    std::function<void(std::uint32_t)> wake;
    std::uint32_t ring() const override { return 2; }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
    void onRelease(std::function<void(std::uint32_t)> w) override { wake = std::move(w); }
    void commit(const Output& o) override {
      {
        std::lock_guard l(m);
        got.emplace_back(o.position, o.count);
        put += ignores ? 1 : o.count;
      }
      if (o.surface >= 0) wake(std::uint32_t(o.surface));
    }
    bool drain() override { return false; }
    std::uint32_t finish() override {
      std::lock_guard l(m);
      return put;
    }
  };
  for (const auto [ignores, repeats] : {std::pair{false, false}, {true, false}, {false, true}}) {
    SCOPED_TRACE(ignores ? "ignores the count" : repeats ? "runs found as they are described" : "takes the count");
    Rig r(false, 200, 4);
    auto sink = std::make_shared<RingSink>();
    sink->ignores = ignores;
    if (repeats) startRepeats(r, "..rr.r", {1, 2, 1, 2, 1, 2}, 2, sink);
    else startRuns(r, {1, 5, 3}, 2, sink);
    EXPECT_EQ(r.end(), ignores ? Failure::Sink : Failure::None) << r.text();
    if (ignores) {
      EXPECT_NE(r.text().find("3 of the 9 frames"), std::string::npos) << r.text();
    }
    ASSERT_TRUE(r.engine->settle(10s));
    std::lock_guard l(sink->m);
    EXPECT_EQ(sink->got, (std::vector<std::pair<std::uint32_t, std::uint32_t>>{{0, 1}, {1, 5}, {6, 3}}));
  }
}

// The same through ffmpeg: an output it cannot open is a failed I/O of the stream, by name, with ffmpeg's words.
TEST(SinkLoop, FfmpegThatCannotWriteFailsByName) {
  Rig r;
  TempDir dir;
  media::LoopReadbackSinkOptions o;
  o.format = format();
  o.output = (dir.p / "missing" / "out.mkv").string();
  std::string why;
  auto sink = media::createLoopReadbackSink(o, &why);
  ASSERT_TRUE(sink) << why;
  r.start(6, 3, sink);
  ASSERT_EQ(r.end(), Failure::Sink) << r.text();
  EXPECT_NE(r.text().find("ffmpeg"), std::string::npos) << r.text();
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.engine->holding().holds, 0u);
}

// S7: a stop during a commit. Position 2's I/O is in flight when the job is cancelled: its check passed, so it is
// delivered; nothing after it is committed; the sink finishes with the positions committed.
TEST(SinkLoop, StopDuringACommit) {
  Rig r(true, 100, 6);
  Collected c;
  std::mutex m;
  std::condition_variable cv;
  bool inFlight = false, cancelled = false;
  c.gate = [&](std::uint32_t p) {
    if (p != 2) return true;
    std::unique_lock l(m);
    inFlight = true;
    cv.notify_all();
    cv.wait_for(l, 20s, [&] { return cancelled; });
    return true;
  };
  r.start(10, 4, c.sink());
  {
    std::unique_lock l(m);
    ASSERT_TRUE(cv.wait_for(l, 20s, [&] { return inFlight; }));
  }
  r.engine->cancel(kJob);
  std::this_thread::sleep_for(50ms);  // the stop reaches the core while the I/O is held
  {
    std::lock_guard l(m);
    cancelled = true;
  }
  cv.notify_all();
  ASSERT_EQ(r.end(), Failure::Cancelled) << r.text();
  EXPECT_EQ(c.got(), (std::vector<std::uint32_t>{0, 1, 2}));
  EXPECT_EQ(r.endOf(2), End::Delivered);
  for (std::uint32_t p = 3; p < 10; ++p) EXPECT_NE(r.endOf(p), End::Delivered) << "position " << p;
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.engine->holding().holds, 0u) << "a stopped job's outputs were not discarded";
}

// A hold refused for good (Never: here, the named slot is no Readback slot) ends the job by name at its first frame,
// with no retry.
TEST(SinkLoop, HoldRefusedForGoodEndsTheJob) {
  Rig r(true, 0, 0, [](EngineOptions& o) {
    o.outputSlots = [](AttemptId, std::uint32_t, const graph::Unit& u) {
      std::vector<std::uint32_t> s;
      if (u.kind != graph::Unit::Kind::Frame) return s;
      for (std::uint32_t i = 0; i < u.slots.size(); ++i)
        if (u.slots[i].last_segment >= 0 && u.graph.slots[i].memory != gpu::Memory::Readback) return std::vector{i};
      return s;
    };
  });
  Collected c;
  r.start(6, 2, c.sink());
  ASSERT_EQ(r.end(), Failure::HoldRefused) << r.text();
  EXPECT_NE(r.text().find("refused for good"), std::string::npos) << r.text();
  EXPECT_TRUE(c.got().empty());
  EXPECT_EQ(r.counts().retries, 0u) << "a hold refused for good was retried";
}

// A frame can have an output in each layout (S16): each sink is given the bytes of the one it reads.
TEST(SinkLoop, EachLayoutsSinkReadsItsOwnOutput) {
  for (const BytesLayout layout : {BytesLayout::Rgba8, BytesLayout::Nv12}) {
    SCOPED_TRACE(layout == BytesLayout::Nv12 ? "NV12" : "RGBA8");
    Rig r(true, 100, 5, {}, {}, false, 1, {graph::OutputKind::Rgba8, graph::OutputKind::Nv12});
    Collected c;
    r.start(6, 3, c.sink(layout));
    ASSERT_EQ(r.end(), Failure::None) << r.text();
    expectFrames(c, 6, layout == BytesLayout::Nv12 ? kNv12Frame : kFrame);
    expectDelivered(r, 6);
  }
}

// A plan with no output in the sink's layout ends the job by name before it renders.
TEST(SinkLoop, NoOutputInTheSinksLayoutFailsByName) {
  Rig r(true, 0, 0, {}, {}, false, 1, {graph::OutputKind::Nv12});
  Collected c;
  r.start(4, 2, c.sink());
  ASSERT_EQ(r.end(), Failure::Instantiation) << r.text();
  EXPECT_NE(r.text().find("the sink reads its output's bytes in form 'loop.rgba8.v1', and the plan's outputs are in "
                          "loop.nv12.v1"), std::string::npos) << r.text();
  EXPECT_TRUE(c.got().empty());
}

// A hold refused in its hook (the layer's OwnEvent(ReadsInHook)) is a room condition (S4): its chunk was lent, so the
// position goes cold once and is admitted without a loan; no retry is counted, and every position is delivered.
TEST(SinkLoop, HoldRefusedInTheHookGoesColdWithoutALoan) {
  std::atomic<std::uint32_t> lent{0}, unlent{0};
  Rig r(true, 0, 0, [&](EngineOptions& o) {
    o.refuseHold = [&](std::uint32_t pos, std::uint32_t, bool noLoan) {
      if (pos != 1) return false;
      ++(noLoan ? unlent : lent);
      return !noLoan;
    };
  });
  Collected c;
  r.start(4, 2, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  const CoreCounters k = r.counts();
  std::printf("[sinks] hold refused in the hook: attempts %llu retries %llu cold %llu\n", (unsigned long long)k.attempts,
              (unsigned long long)k.retries, (unsigned long long)k.cold);
  EXPECT_EQ(lent.load(), 1u) << "the position borrowed again";
  EXPECT_EQ(unlent.load(), 1u);
  EXPECT_EQ(k.retries, 0u) << "a refused hold was counted as a retry";
  // Its producer's death can cost a reader of the shared product a turn too (LostSource): counted apart.
  std::vector<std::uint32_t> refused;
  r.engine->read([&](const Core& core) {
    for (const auto& [id, a] : core.attemptRecords())
      if (a.cause == Cause::HoldRefused) refused.push_back(a.pos);
  });
  EXPECT_EQ(refused, std::vector<std::uint32_t>{1});
  expectFrames(c, 4);
  expectDelivered(r, 4);
}

// A sink whose ring of one surface stays taken until `free()`: its job's second position is described and goes no further.
class HeldRing final : public Sink {
 public:
  std::uint32_t ring() const override { return 1; }
  std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
  void onRelease(std::function<void(std::uint32_t)> wake) override { wake_ = std::move(wake); }
  void commit(const Output& o) override {
    bool now = false;
    {
      std::lock_guard l(m_);
      put_ += o.count;
      now = free_;
      if (!now) held_ = o.surface;
    }
    if (now && o.surface >= 0) wake_(std::uint32_t(o.surface));
  }
  void free() {
    std::int32_t held = -1;
    {
      std::lock_guard l(m_);
      free_ = true;
      held = std::exchange(held_, -1);
    }
    if (held >= 0) wake_(std::uint32_t(held));
  }
  bool holds() {
    std::lock_guard l(m_);
    return held_ >= 0;
  }
  bool drain() override { return false; }
  std::uint32_t finish() override {
    std::lock_guard l(m_);
    return put_;
  }

 private:
  std::mutex m_;
  std::uint32_t put_ = 0;
  std::function<void(std::uint32_t)> wake_;
  bool free_ = false;
  std::int32_t held_ = -1;
};

// A cold replay has the units its position had: a product the first attempt kept is kept again, though by then another
// described position wants it (the core's marks for the replay name units, Position::noLoanUnits).
TEST(SinkLoop, AColdReplayKeepsWhatItsPositionKept) {
  std::mutex m;
  std::vector<std::size_t> units;
  Rig* rig = nullptr;
  const auto other = std::make_shared<HeldRing>();
  Rig r(true, 0, 0, [&](EngineOptions& o) {
    o.publishAll = false;
    o.refuseHold = [&](std::uint32_t, std::uint32_t, bool noLoan) { return !noLoan; };
    o.onInstance = [&](JobId job, std::uint32_t, bool, const graph::Instance& i) {
      if (job != kJob) return;
      bool first = false;
      {
        std::lock_guard l(m);
        first = units.empty();
        units.push_back(i.units.size());
      }
      if (!first) return;
      // The other job's second position wants what this one keeps, and is described only once its first holds the ring's
      // surface and is let go of: it can't draw the product itself.
      const auto until = [end = std::chrono::steady_clock::now() + 10s](const std::function<bool()>& f) {
        while (!f() && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(100us);
        EXPECT_TRUE(f());
      };
      const auto alone = std::make_shared<std::atomic<bool>>(false);
      const auto source = std::make_shared<SeededSource>(std::vector{rig->each.at(1), rig->each.at(0)});
      source->before = [until, alone](std::uint32_t pos) {
        if (pos) until([&] { return alone->load(); });
      };
      EngineJob j;
      j.spec.id = kJob + 1;
      j.spec.window = 2;
      j.spec.streams.push_back(StreamSpec{2, 0});
      j.source = source;
      j.registry = rig->w.snapshot();
      j.preset = rig->preset;
      j.pipelines = rig->w.pipelines();
      j.sinks.push_back(other);
      rig->engine->add(std::move(j));
      until([&] { return other->holds() && rig->engine->holding().described == 1; });
      *alone = true;
      until([&] { return rig->engine->holding().described == 2; });
    };
  }, {}, /*pool=*/true);
  rig = &r;
  r.seedEach(2);
  Collected c;
  r.start(1, 1, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  expectFrames(c, 1);
  EXPECT_GE(r.counts().cold, 1u);
  other->free();
  EXPECT_TRUE(r.engine->settle(10s));
  std::lock_guard l(m);
  EXPECT_EQ(units, (std::vector<std::size_t>{1, 1}));
}

// ... and refused again in the attempt admitted without a loan, the job ends by name: the position, slot and action.
TEST(SinkLoop, HoldRefusedWithoutALoanEndsTheJob) {
  std::atomic<std::uint32_t> asked{0}, slot{0};
  Rig r(true, 0, 0, [&](EngineOptions& o) {
    o.refuseHold = [&](std::uint32_t pos, std::uint32_t, bool) { return pos == 1 && ++asked; };
    o.outputSlots = [&](AttemptId, std::uint32_t, const graph::Unit& u) {
      std::vector<std::uint32_t> s = u.kind == graph::Unit::Kind::Frame ? heldSlotOf(u) : std::vector<std::uint32_t>{};
      if (!s.empty()) slot = s.front();
      return s;
    };
  });
  Collected c;
  r.start(4, 2, c.sink());
  ASSERT_EQ(r.end(), Failure::HoldRefused) << r.text();
  EXPECT_EQ(r.text(), "a readback hold was refused in an attempt admitted without loans: position 1: the readback hold "
                      "of output slot " + std::to_string(slot.load()) + " was refused (ReadsInHook)");
  EXPECT_EQ(asked.load(), 2u) << "one turn without a loan, then the end";
  EXPECT_EQ(r.counts().retries, 0u);
  for (std::uint32_t p : c.got()) EXPECT_EQ(p, 0u) << "a position at or past the refused one reached the sink";
  ASSERT_TRUE(r.engine->settle(10s));
  EXPECT_EQ(r.engine->holding().holds, 0u);
}

// A position whose work is final and whose product still waits for trust has released its frame: its output's hold is
// kept, and the core counts its chunk (S4), until the commit. Trust waits on the submissions made before it was asked:
// the last one in flight is held back until the core has been seen to count such a hold.
TEST(SinkLoop, AHoldKeptAtFinalIsCounted) {
  Rig r(true, 0, 0, [](EngineOptions& o) { o.narrowStart = false; }, {}, /*pool=*/true);
  r.seedEach(4);
  r.estimateNs = 1000;  // several submissions in flight at once
  std::atomic<std::uint64_t> charged{0};
  const auto until = std::chrono::steady_clock::now() + 5s;
  Engine* engine = r.engine.get();
  r.gpu->pause = [&](const std::vector<SubmittedSegment>&) {
    if (charged || std::chrono::steady_clock::now() > until || r.w.td->pending().size() > 1) return false;
    engine->read([&](const Core& core) {
      for (const auto& [id, a] : core.attemptRecords())
        if (core.phase(id) == Phase::Final && core.holdCharged(id)) charged = core.holdCharged(id);
    });
    return !charged;
  };
  Collected c;
  r.start(4, 3, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  EXPECT_GE(charged.load(), kFrame) << "no position was final with its output's hold counted";
  expectFrames(c, 4);
  expectDelivered(r, 4);
}

// The core's figure for the frame budget against the layer's (Budget::used()), over the life of one position's kept
// holds: S4's room judgements are made on the first and answered by the second. Read with the hold taken and its frame
// not released, after the release with the holds kept, after each drop, and after the last: equal at each once the
// return has reached the core, on the budget and, under an edit reserve, on the master's child of it.
struct Account {
  std::uint64_t used = 0, core = 0, childUsed = 0, childCore = 0, kept = 0;
};
Account accountOf(Rig& r, const Core& core) {
  Account a;
  a.used = r.w.td->device().frameBudget().used();
  a.core = core.heldBytes();
  if (const gpu::Budget* m = EngineTestPeer::masterBudget(*r.engine)) a.childUsed = m->used(), a.childCore = core.childHeldBytes();
  for (const auto& [id, x] : core.attemptRecords()) a.kept += core.holdCharged(id);
  return a;
}
void expectEqualAccounts(const Account& a, bool child, const char* when) {
  EXPECT_EQ(a.core, a.used) << when;
  EXPECT_EQ(a.childUsed, child ? a.used : 0) << when;
  EXPECT_EQ(a.childCore, a.childUsed) << when;
}
struct HeldAccounts {
  Account taken, kept, after;
  std::vector<std::uint64_t> usedAfterDrop;  // the layer's, after each hold's drop
};
// One position run to its end, its commit's I/O held until its frames are back. `expect`: its holds.
HeldAccounts accountsOfOnePosition(Rig& r, bool master, std::size_t expect) {
  HeldAccounts out;
  Engine* engine = r.engine.get();
  r.cls = master ? Class::Master : Class::Edit;
  // With the core's lock held over the completion, the hook takes its hold and the core has not yet heard of it.
  r.gpu->around = [&](const std::vector<SubmittedSegment>&, const std::function<void()>& complete) {
    engine->read([&](const Core& core) {
      complete();
      out.taken = accountOf(r, core);  // the last completion's stands
    });
  };
  EngineTestPeer::onHoldDropped(*engine, [&](AttemptId, std::size_t) {
    out.usedAfterDrop.push_back(r.w.td->device().frameBudget().used());
  });
  Collected c;
  c.gate = [&](std::uint32_t) {
    const auto until = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < until) {
      bool back = false;
      if (engine->holding().frames == 0)
        engine->read([&](const Core& core) {
          out.kept = accountOf(r, core);
          back = out.kept.kept && out.kept.core == out.kept.kept;  // no frame is counted: each Released was handled
        });
      if (back) break;
      std::this_thread::sleep_for(100us);
    }
    EXPECT_EQ(engine->holding().holds, expect);
    return true;
  };
  r.start(1, 1, c.sink());
  EXPECT_EQ(r.end(), Failure::None) << r.text();
  expectFrames(c, 1);
  expectDelivered(r, 1);
  engine->read([&](const Core& core) { out.after = accountOf(r, core); });
  std::printf("[sinks] accounts%s: taken %llu/%llu, kept %llu/%llu, layer after each drop", master ? " (master)" : "",
              (unsigned long long)out.taken.core, (unsigned long long)out.taken.used, (unsigned long long)out.kept.core,
              (unsigned long long)out.kept.used);
  for (std::uint64_t u : out.usedAfterDrop) std::printf(" %llu", (unsigned long long)u);
  std::printf("\n");
  return out;
}

void masterReserve(EngineOptions& o) { o.core.reserveForm = ReserveForm::Standing; }

// Two outputs of one frame in one readback chunk: one charge until the second drop.
TEST(SinkLoop, TwoHeldOutputsInOneChunkAreCountedOnce) {
  for (const bool master : {false, true}) {
    SCOPED_TRACE(master ? "master" : "edit");
    Rig r(true, 0, 0, master ? masterReserve : std::function<void(EngineOptions&)>{}, {}, /*pool=*/true, /*slots=*/2);
    const HeldAccounts a = accountsOfOnePosition(r, master, 2);
    expectEqualAccounts(a.taken, master, "the holds taken, the frame not released");
    EXPECT_GT(a.taken.core, a.kept.core);
    EXPECT_EQ(a.taken.kept, 0u) << "counted beside its frame's own figure";
    expectEqualAccounts(a.kept, master, "the frame released, the holds kept");
    EXPECT_GE(a.kept.core, 2 * kFrame);
    ASSERT_EQ(a.usedAfterDrop.size(), 2u);
    EXPECT_EQ(a.usedAfterDrop[0], a.kept.core) << "one of two holds on a chunk dropped";
    EXPECT_EQ(a.usedAfterDrop[1], 0u);
    expectEqualAccounts(a.after, master, "after the last drop");
    EXPECT_EQ(a.after.core, 0u);
  }
}

// Holds in two chunks of one attempt (its producing unit's frame and its frame unit's): each chunk's charge, credited at
// its own drop.
TEST(SinkLoop, HeldOutputsInTwoChunksAreEachCounted) {
  for (const bool master : {false, true}) {
    SCOPED_TRACE(master ? "master" : "edit");
    Gpu* player = nullptr;
    Rig r(true, 0, 0, [&](EngineOptions& o) {
      if (master) masterReserve(o);
      o.onOutputSlots = {};
      o.outputSlots = [&](AttemptId att, std::uint32_t round, const graph::Unit& u) {
        if (u.kind == graph::Unit::Kind::Frame) {
          const std::vector<std::uint32_t> held = heldSlotOf(u);
          player->outputAt(att, round, held);
          return held;
        }
        // The producing unit's judged counters stand in for a second output: a Readback slot of another frame.
        std::vector<std::uint32_t> s;
        for (const graph::JudgedSegment& j : u.judged)
          if (s.empty() && !j.readbacks.empty()) s.push_back(j.readbacks.front());
        return s;
      };
    }, {}, /*pool=*/true);
    player = r.gpu.get();
    r.seedEach(1);
    const HeldAccounts a = accountsOfOnePosition(r, master, 2);
    expectEqualAccounts(a.taken, master, "the holds taken, the frame not released");
    expectEqualAccounts(a.kept, master, "the frames released, the holds kept");
    EXPECT_GT(a.kept.core, kFrame);
    ASSERT_EQ(a.usedAfterDrop.size(), 2u);
    EXPECT_GT(a.usedAfterDrop[0], 0u);
    EXPECT_LT(a.usedAfterDrop[0], a.kept.core) << "a chunk's last drop credited nothing";
    EXPECT_EQ(a.usedAfterDrop[1], 0u);
    expectEqualAccounts(a.after, master, "after the last drop");
    EXPECT_EQ(a.after.core, 0u);
  }
}

// A readback hold the loop keeps is revoked when a placement behind it waits (the plan's "A readback hold the loop
// keeps"): position 1 finishes first and keeps its output's hold until it commits, which waits on position 0; position
// 0's first try overflows, and its retry grows its frame into room that position 1's frame and held chunk take. The core
// revokes position 1 (Eligible is revocable, S4), the engine drops its hold (DiscardHold), and position 1 is produced
// again: every position is delivered in order with its own bytes. Kept instead, the growth would wait for ever (the
// model's readback-hold-kept-until-commit and its mutant show the circle).
// The frame pool's bytes after one position of the pool chain (`overflow`: its first try overflows at `scale`, and its
// retry grows the frame), with a budget that holds whatever it asks.
std::uint64_t poolFrameBytes(bool overflow, std::uint32_t scale) {
  Rig probe(true, 0, 0, {}, {}, true);
  std::atomic<bool> forced{!overflow};
  probe.gpu->scale = scale;
  probe.gpu->overflow = [&](const SubmittedSegment& s, bool peek) {
    return !s.readbacks.empty() && !(peek ? forced.load() : forced.exchange(true));
  };
  Collected c;
  probe.start(1, 1, c.sink());
  EXPECT_EQ(probe.end(), Failure::None) << probe.text();
  EXPECT_TRUE(probe.engine->settle(10s));
  const gpu::trace::TraceDevice::FramePool fp = probe.w.td->framePool();
  std::printf("[sinks] pool probe overflow %d: bytes %llu idle %llu\n", int(overflow), (unsigned long long)fp.bytes,
              (unsigned long long)fp.idleBytes);
  return std::max(fp.bytes, fp.idleBytes);
}
TEST(SinkLoop, KeptHoldIsRevokedForAWaitingPlacement) {
  // The grown part is over 1 MiB, where the pool rounds a cold frame's parts by little: made again cold at what it
  // learned, position 0's frame still fits the budget its growth needed.
  constexpr std::uint32_t kScale = 320;
  const std::uint64_t one = poolFrameBytes(false, kScale), grown = poolFrameBytes(true, kScale);
  ASSERT_GT(one, 0u);
  ASSERT_GE(grown, 2 * one) << "the retry's growth is too small to need position 1's room";
  gpu::DeviceOptions d;
  // Two first tries fit; position 0's grown retry fits only once position 1's frame and held chunk have gone.
  d.budgets.frame = grown;
  Rig r(true, 0, 0, [](EngineOptions& o) { o.narrowStart = false; }, d, true);
  std::atomic<bool> forced{false};
  r.gpu->scale = kScale;
  r.gpu->overflow = [&](const SubmittedSegment& s, bool peek) {
    return s.pos == 0 && s.round == 0 && !s.readbacks.empty() && !(peek ? forced.load() : forced.exchange(true));
  };
  r.gpu->overflowBehind = 2;  // position 1 completes (and keeps its hold) right after position 0's overflow
  r.estimateNs = 1000;        // ... so both are in flight at once
  Collected c;
  r.start(4, 2, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  EXPECT_TRUE(forced.load());
  expectFrames(c, 4);
  std::uint32_t revoked = 0;
  r.engine->read([&](const Core& core) {
    for (const auto& [id, a] : core.attemptRecords()) revoked += a.pos >= 1 && a.cause == Cause::Revoked;
  });
  std::printf("[sinks] frame %llu: revoked %u, holds discarded %zu, retries %llu\n", (unsigned long long)one, revoked,
              r.engine->holding().discarded, (unsigned long long)r.counts().retries);
  EXPECT_GE(revoked, 1u) << "no position holding its output was revoked for the waiting growth";
  EXPECT_GE(r.engine->holding().discarded, 1u) << "no kept hold was discarded";
  expectDelivered(r, 4);
}

// The same raw and FFV1 runs with the production rule: the hook holds the output root's own Readback slot, which lies in
// its unit's last segment and is kept by nothing.
TEST(SinkLoop, ThroughTheOutputRoot) {
  Rig r(false, 300, 11, {}, {}, false, 1, {graph::OutputKind::Rgba8});
  Collected c;
  r.start(12, 4, c.sink());
  ASSERT_EQ(r.end(), Failure::None) << r.text();
  expectFrames(c, 12);
  expectDelivered(r, 12);
  ffv1MatchesRaw(false);
}

}  // namespace
}  // namespace palladion::render::loop
