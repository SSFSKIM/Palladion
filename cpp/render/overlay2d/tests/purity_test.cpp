// The purity sweeps' CPU and trace parts (the plan's M2: builder threads, width, lists per frame, frame order, forced
// cuts). On the trace device nothing a kernel computes is checked; what the node hands the GPU is: each section's
// packed streams (its CPU work's bytes) and every dispatch it records (the step uniforms and the grid; addresses and
// handles left out). A value that changes no output byte must change none of that either, except the width and the
// cut, which change the work and not its pixels: there every list entry is dispatched exactly once, and the bytes are
// the identity harness's (pld-overlay2d-check's width and forced-cut arms).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <random>
#include <sstream>
#include <tuple>

#include "frame_fixture.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

/// What the node handed the GPU for one frame.
struct Handed {
  std::vector<std::vector<std::uint32_t>> words;
  std::vector<std::vector<tier0::Paint>> paints;
  std::vector<std::string> dispatches;  // per dispatch: the list, the step uniforms' bytes, the grid
  // (the section's words address, list, first entry, entries)
  std::vector<std::tuple<std::uint64_t, bool, std::uint32_t, std::uint32_t>> ranges;
  std::vector<std::uint32_t> tiles;  // per section: simple and complex list lengths
  std::string error;
  bool operator==(const Handed& o) const {
    return words == o.words && paints == o.paints && dispatches == o.dispatches;
  }
};

struct Sweep {
  int threads = 4;
  std::uint64_t lists = 1;
  int wide_w = 64;
  bool finest = false;  // forced to the finest chunk through N3's lowering (the stand-in row and its bound)
};

Handed handed(DeviceClass c, const Fixture& fx, PathStore& res, const Sweep& s) {
  Handed h;
  auto dev = gpu::trace::TraceDevice::running(c);
  Options o = s.finest ? finest_stand_in() : Options{};
  o.observe = [&](const Options::Dispatched& d) {
    const ResolvePush& p = d.push;
    std::ostringstream t;
    t << (d.form == ResolveForm::Fused ? "fused " : d.complex ? "complex " : "simple ") << std::hex;
    const auto* b = reinterpret_cast<const std::uint8_t*>(&p.u);
    for (std::size_t i = 0; i < sizeof p.u; ++i) t << unsigned(b[i]) << '.';
    t << std::dec << " grid " << d.x << "x" << d.y;
    h.dispatches.push_back(t.str());
    // The lists the call covers: the fused form's both pushed lists (a list it does not reach pushes 0 entries).
    for (bool complex : {false, true}) {
      if (d.form == ResolveForm::Separate && complex != d.complex) continue;
      const std::uint32_t base = complex ? p.u.complex_base : p.u.simple_base, n = complex ? p.u.complex_n : p.u.simple_n;
      if (n || d.form == ResolveForm::Separate) h.ranges.push_back({p.words, complex, base, n});
    }
  };
  tier0::ThreadPool pool(s.threads);
  tier0::StripBuilder builder(pool);
  regions::WorkerScope scope(&builder, nullptr);
  std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", s.lists}};
  if (s.finest) tuning.push_back(stand_in_bound());
  FrameSetup f(*dev, registry(o), fx.d, std::cref(res), true, Answer::Keep, fx.steps, 160, 90, tuning, {}, s.wide_w);
  if (!f.error.empty()) return h.error = f.error, h;
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) return h.error = in.error, h;
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
    const Unit& u = in.instance->units[ui];
    auto a = dev->admit(dev->frameBudget(), u.reservation);
    if (!a.frame) return h.error = "not admitted: " + a.what, h;
    frames.push_back(a.frame);
    if (!prepare(*in.instance, ui, *a.frame, f.ic, &h.error)) return h;
    auto rec = dev->record(a.frame, u.graph, u.bindings, u.labels);
    if (!record(*in.instance, ui, *rec, *dev, f.ic, &h.error)) return h;
    for (std::uint32_t k = 0; k < u.graph.segments.size(); ++k) {
      const gpu::SegmentRef seg{rec, k};
      if (!dev->submit({&seg, 1})) return h.error = "submit refused", h;
    }
  }
  dev->wait(dev->mark());
  for (auto& fr : frames) fr->release();
  std::vector<ir::Hash> seen;
  for (const auto& st : fx.d->overlay) {
    if (!st || std::find(seen.begin(), seen.end(), st->hash) != seen.end()) continue;
    seen.push_back(st->hash);
    const Section* sec = f.data->find(st->hash);
    if (!sec) continue;  // an absent step: no node
    std::vector<std::uint32_t> words(sec->words);
    std::vector<tier0::Paint> paints(sec->paints);
    pack(*sec, words, paints);
    h.words.push_back(std::move(words));
    h.paints.push_back(std::move(paints));
    h.tiles.push_back(std::uint32_t(sec->work.simple.tiles));
    h.tiles.push_back(std::uint32_t(sec->work.complex.tiles));
  }
  return h;
}

constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};

TEST(Overlay2dPurity, BuilderThreadsChangeNothingTheNodeHandsTheGpu) {
  PathStore res;
  for (const Fixture& fx : fixtures(res))
    for (DeviceClass c : kClasses) {
      SCOPED_TRACE(fx.name);
      const Handed one = handed(c, fx, res, {.threads = 1});
      ASSERT_TRUE(one.error.empty()) << one.error;
      EXPECT_FALSE(one.dispatches.empty()) << "every fixture's sections resolve (D8 too)";
      EXPECT_FALSE(one.words.empty());
      for (int t : {8, 28}) {
        const Handed many = handed(c, fx, res, {.threads = t});
        ASSERT_TRUE(many.error.empty()) << many.error;
        EXPECT_TRUE(many == one) << t << " threads";
      }
    }
}

TEST(Overlay2dPurity, ListsPerFrameChangeNothingTheNodeHandsTheGpu) {
  PathStore res;
  for (const Fixture& fx : fixtures(res))
    for (DeviceClass c : kClasses) {
      SCOPED_TRACE(fx.name);
      const Handed one = handed(c, fx, res, {.lists = 1});
      ASSERT_TRUE(one.error.empty()) << one.error;
      for (std::uint64_t n : {2u, 3u, 4u}) {
        const Handed many = handed(c, fx, res, {.lists = n});
        ASSERT_TRUE(many.error.empty()) << many.error;
        EXPECT_TRUE(many == one) << n << " lists";
      }
    }
}

TEST(Overlay2dPurity, FrameOrderChangesNothingTheNodeHandsTheGpu) {
  // One worker (this thread, whose PathData cache is kept across frames) takes the frames in order, reversed and
  // shuffled; each frame's handing is the same whatever came before it.
  PathStore res;
  const auto all = fixtures(res);
  std::vector<std::size_t> order(all.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::map<std::size_t, Handed> first;
  for (std::size_t i : order) first[i] = handed(DeviceClass::AppleTile, all[i], res, {});
  std::vector<std::size_t> reversed(order.rbegin(), order.rend()), shuffled = order;
  std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(20261214));
  for (const auto* run : {&reversed, &shuffled})
    for (std::size_t i : *run) {
      SCOPED_TRACE(all[i].name);
      const Handed again = handed(DeviceClass::AppleTile, all[i], res, {});
      ASSERT_TRUE(again.error.empty()) << again.error;
      EXPECT_TRUE(again == first[i]);
    }
}

TEST(Overlay2dPurity, EveryWidthAndCutDispatchesEachListEntryOnce) {
  PathStore res;
  for (const Fixture& fx : fixtures(res))
    for (int w : {8, 16, 32, 64})
      for (bool finest : {false, true}) {
        SCOPED_TRACE(fx.name + " width " + std::to_string(w) + (finest ? " finest" : ""));
        const Handed h = handed(DeviceClass::AppleTile, fx, res, {.wide_w = w, .finest = finest});
        ASSERT_TRUE(h.error.empty()) << h.error;
        // Every list entry dispatched once: per section (its words region) and list, the ranges are disjoint and their
        // lengths sum to the sections' list lengths.
        std::uint64_t dispatched = 0, listed = 0;
        for (std::uint32_t t : h.tiles) listed += t;
        for (const auto& [words, complex, first, n] : h.ranges) dispatched += n;
        EXPECT_GT(listed, 0u);
        EXPECT_EQ(dispatched, listed);
        auto sorted = h.ranges;
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
          return std::tuple(std::get<0>(a), std::get<1>(a), std::get<2>(a)) <
                 std::tuple(std::get<0>(b), std::get<1>(b), std::get<2>(b));
        });
        for (std::size_t i = 1; i < sorted.size(); ++i)
          if (std::get<0>(sorted[i]) == std::get<0>(sorted[i - 1]) && std::get<1>(sorted[i]) == std::get<1>(sorted[i - 1]))
            EXPECT_EQ(std::get<2>(sorted[i]), std::get<2>(sorted[i - 1]) + std::get<3>(sorted[i - 1]))
                << "two dispatches overlap or leave a gap";
      }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
