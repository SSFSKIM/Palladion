// Opening (the plan's D8, M3's "Opening"): the three counts. A contact sheet realizes exactly the
// resident records and resident geometry its descriptions reference; a second open of the same
// package and inputs creates no evaluator and realizes nothing; for each edit pair of the key
// cases, the geometry hashes the edited package's twelve descriptions name and the base's do not
// are exactly those of the draws the edit changed. And the cache of opened scenes: its key, its
// bound and control, and a scene that outlives its first caller's buffer.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>

#include "corpus.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/scene_cache.h"
#include "palladion/scene/testing/key_contract.h"
#include "program.h"
#include "view_group_scene.h"

namespace palladion::scene::test {
namespace {

/// Packages with resident records, a resident overlay, constant geometry, and generated geometry.
std::vector<std::pair<std::string, std::unique_ptr<Built>>> sheets() {
  std::vector<std::pair<std::string, std::unique_ptr<Built>>> out;
  {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::Scale, constant({1.5, 1.5, 1}));
    ViewContent c = view_content(s, view, view, false);
    out.emplace_back("still-view-group", build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); }));
  }
  {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    ViewContent c = view_content(s, view, view);
    s.tween(view, P::Scale, c.a, constant({1, 1, 1}), constant({2.5, 2.5, 1}));
    out.emplace_back("zooming-view-group", build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); }));
  }
  {
    // Twenty squares, one appearing late and one hidden throughout: twelve frames of a scene in
    // which nothing varies but the one realize only what they show.
    Package s;
    Spans span{s, {}};
    for (int k = 0; k < 20; ++k) {
      const auto n = s.path(0, unit_square());
      styled(s, n);
      s.base(n, P::Translation, constant({k * 0.3 - 3, 0, 0}));
      s.base(n, P::Scale, constant({0.1, 0.1, 1}));
      if (k == 0) s.base(n, P::Visible, constant({0}));
      if (k == 1) {
        s.base(n, P::Opacity, constant({0}));
        s.tween(n, P::Opacity, span(30, 2), constant({0}), constant({1}));
      }
    }
    span.finish(48);
    out.emplace_back("squares", build(s));
  }
  return out;
}

TEST(SceneOpening, AContactSheetRealizesWhatItReferencesAndASecondOpenNothing) {
  for (auto& [name, b] : sheets()) {
    ASSERT_TRUE(b) << name;
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d;
      const auto r = contact_sheet(b->file, 12, {steps}, d);
      ASSERT_TRUE(r) << messages(d);
      EXPECT_TRUE(r->ok()) << name << " at " << steps << " steps: realized draws " << r->realized_draws
                           << " (referenced " << r->referenced_draws << "), paths " << r->realized_paths
                           << " (referenced " << r->referenced_paths << "); second open: same scene "
                           << r->same_scene << ", opened " << r->opened_again << ", realized " << r->realized_again;
      if (name != "zooming-view-group") EXPECT_GT(r->realized_draws, 0u) << name;  // there every 2D node moves
      EXPECT_EQ(r->described, r->frames.size()) << name;
    }
  }
}

TEST(SceneOpening, ATwelveFrameSheetOfALongSceneRealizesLessThanItsWhole) {
  // A square appears at each of 40 frames: a sheet of 12 realizes the records of the squares its
  // frames show, not all 40.
  Package s;
  Spans span{s, {}};
  for (int k = 0; k < 40; ++k) {
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({k * 0.15 - 3, 0, 0}));
    s.base(n, P::Scale, constant({0.05, 0.05, 1}));
    s.base(n, P::Visible, constant({0}));
    s.tween(n, P::Visible, span(k * 3, 2), constant({1}), constant({1}));
  }
  span.finish(120);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto r = contact_sheet(b->file, 12, {1}, d);
  ASSERT_TRUE(r) << messages(d);
  EXPECT_TRUE(r->ok());
}

/// The cache's key is the package's hash and whether every step is treated as varying: two opens of
/// one package share one scene, its two modes are two scenes, and another package is a third.
TEST(SceneOpening, TheCacheKeysByPackageAndModeAndOutlivesItsCallersBuffer) {
  Package s, t;
  for (Package* p : {&s, &t}) {
    const auto n = p->path(0, unit_square());
    styled(*p, n);
    p->base(n, P::Translation, constant({p == &s ? 0.0 : 0.7, 0, 0}));
    p->t().root = p->frames(6);
  }
  auto b = build(s), another = build(t);
  ASSERT_TRUE(b && another);
  SceneCache cache(2);
  ir::Diagnostics d;
  std::shared_ptr<const OpenedScene> first;
  {
    std::vector<std::uint8_t> buffer = b->file;  // the first caller's, freed before anyone describes
    first = cache.open(buffer, d);
    ASSERT_TRUE(first) << messages(d);
    std::fill(buffer.begin(), buffer.end(), std::uint8_t(0xAB));
  }
  const auto package = eval::OpenedPackage::open(b->file, d);
  const auto again = cache.open(package, d);  // verified in full by its caller: no verification
  EXPECT_EQ(again, first);
  EXPECT_EQ(cache.counts().opened, 1u);
  EXPECT_EQ(cache.counts().hits, 1u);
  EXPECT_EQ(cache.counts().last_verify_ms, 0.0);
  {  // one opened from a package has that package's evaluator
    const auto shared = OpenedScene::open(package, d);
    ASSERT_TRUE(shared) << messages(d);
    EXPECT_EQ(&shared->evaluator(), package->evaluator(d));
  }
  OpenOptions other;
  other.every_step_varies = true;
  const auto every = cache.open(b->file, d, other);
  ASSERT_TRUE(every) << messages(d);
  EXPECT_NE(every, first);
  EXPECT_EQ(cache.counts().opened, 2u);
  EXPECT_EQ(cache.open(b->file, d, other), every);  // each mode is served its own scene from here on
  EXPECT_EQ(cache.open(b->file, d), first);
  EXPECT_EQ(cache.counts().opened, 2u);
  // Described from the cached scenes, each against its own oracle.
  for (const auto& o : {first, every}) {
    const auto oracle = eval::SceneEvaluator::create(*b->container, d);
    ASSERT_TRUE(oracle);
    Worker w(o);
    for (std::int64_t f = 0; f < o->duration(); ++f) {
      ir::Diagnostics x;
      const auto desc = w.describe(f, {1}, x);
      ASSERT_TRUE(desc) << messages(x);
      EXPECT_EQ(to_snapshot(*desc), *oracle->snapshot(f, {1}, x));
    }
  }
  ASSERT_TRUE(cache.open(another->file, d));
  EXPECT_EQ(cache.counts().opened, 3u);
  cache.clear();
  EXPECT_EQ(cache.counts().entries, 0u);
  Worker w(first);
  EXPECT_TRUE(w.describe(0, {1}, d));
  // A wire container has no package hash: never kept (and the evaluator refuses it: D15).
  const std::vector<std::uint8_t> wire = s.wire();
  ir::Diagnostics refused;
  EXPECT_FALSE(cache.open(wire, refused));
  EXPECT_TRUE(refused.has_errors());
  EXPECT_EQ(cache.counts().uncached, 1u);
  EXPECT_EQ(cache.counts().entries, 0u);
}

/// The bounds: by entries or by bytes what was not used lately goes first, what somebody holds stays and is found again,
/// and goes once nobody does.
TEST(SceneOpening, TheCacheKeepsWhatIsHeldAndWhatWasUsedLately) {
  std::vector<std::vector<std::uint8_t>> files;
  std::vector<ir::Hash> hashes;
  for (int k = 0; k < 4; ++k) {
    Package s;
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({0.1 * k, 0, 0}));
    s.t().root = s.frames(6);
    const auto b = build(s);
    ASSERT_TRUE(b);
    files.push_back(b->file), hashes.push_back(b->container->package_hash);
  }
  ir::Diagnostics d;
  const std::size_t one = [&] {
    SceneCache alone;
    const auto s = alone.open(files[0], d);
    EXPECT_GE(s->held_bytes(), files[0].size() + s->counts().resident_scene_bytes);
    EXPECT_EQ(alone.counts().bytes, s->held_bytes());
    return s->held_bytes();
  }();
  SceneCache by_entries(2), by_bytes(100, 2 * one + one / 2);
  for (SceneCache* c : {&by_entries, &by_bytes}) {
    EXPECT_FALSE(c->find(hashes[0]));
    ASSERT_TRUE(c->open(files[0], d)) << messages(d);
    ASSERT_TRUE(c->open(files[1], d));
    EXPECT_TRUE(c->find(hashes[0]));  // the last used from here on
    ASSERT_TRUE(c->open(files[2], d));
    EXPECT_FALSE(c->find(hashes[1]));
    auto held = c->find(hashes[0]);
    ASSERT_TRUE(held);
    ASSERT_TRUE(c->open(files[1], d));
    ASSERT_TRUE(c->open(files[3], d));
    EXPECT_EQ(c->find(hashes[0]), held) << "a scene in use was dropped, and would be opened a second time";
    EXPECT_EQ(c->counts().entries, 2u);
    EXPECT_EQ(c->counts().opened, 5u);
    held.reset();
    ASSERT_TRUE(c->find(hashes[3]));
    ASSERT_TRUE(c->open(files[2], d));
    EXPECT_FALSE(c->find(hashes[0]));
    EXPECT_EQ(c->counts().evicted, 4u);
    held = c->find(hashes[3]);
    c->trim(0);
    EXPECT_EQ(c->counts().entries, 1u);
    EXPECT_EQ(c->find(hashes[3]), held);
  }
}

/// D8's creation count under concurrency: threads that open one cold key at once share one opened
/// scene, so one evaluator is created; a cold open of another key is not held behind them.
TEST(SceneOpening, ThreadsOpeningOneColdKeyCreateOneScene) {
  auto sheet = sheets();
  const std::vector<std::uint8_t>& bytes = sheet[1].second->file;  // the zooming view group
  for (int round = 0; round < 3; ++round) {
    SceneCache cache;
    constexpr int kThreads = 8;
    std::vector<std::shared_ptr<const OpenedScene>> got(kThreads);
    std::atomic<int> ready{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t)
      threads.emplace_back([&, t] {
        ready.fetch_add(1);
        while (ready.load() < kThreads) std::this_thread::yield();
        ir::Diagnostics d;
        got[std::size_t(t)] = cache.open(bytes, d);
      });
    for (auto& th : threads) th.join();
    for (const auto& g : got) EXPECT_EQ(g, got[0]);
    ASSERT_TRUE(got[0]);
    EXPECT_EQ(cache.counts().opened, 1u) << "round " << round;
    EXPECT_EQ(cache.counts().hits, std::uint64_t(kThreads - 1)) << "round " << round;
  }
}

/// An opener that throws (bad_alloc while copying, say) ends its key's opening: the caller and the
/// caller waiting on the key both get the exception, and the key opens at the next call.
TEST(SceneOpening, AFailedOpenWakesItsWaiterAndTheKeyOpensAgain) {
  auto sheet = sheets();
  const std::vector<std::uint8_t>& bytes = sheet[1].second->file;
  std::atomic<int> calls{0};
  SceneCache* opening = nullptr;
  SceneCache cache(8, [&](std::span<const std::uint8_t> b, ir::Diagnostics& d,
                          const OpenOptions& options) -> std::shared_ptr<const OpenedScene> {
    if (calls.fetch_add(1) == 0) {
      while (opening->counts().hits == 0) std::this_thread::yield();  // the waiter has joined the key
      throw std::runtime_error("the opener failed");
    }
    return OpenedScene::open(std::vector<std::uint8_t>(b.begin(), b.end()), d, options);
  });
  opening = &cache;
  std::thread first([&] {
    ir::Diagnostics d;
    EXPECT_THROW(cache.open(bytes, d), std::runtime_error);
  });
  while (calls.load() == 0) std::this_thread::yield();
  std::thread waiter([&] {
    ir::Diagnostics d;
    EXPECT_THROW(cache.open(bytes, d), std::runtime_error);
  });
  first.join();
  waiter.join();
  ir::Diagnostics d;
  EXPECT_TRUE(cache.open(bytes, d)) << messages(d);
  EXPECT_EQ(calls.load(), 2);
  EXPECT_EQ(cache.counts().opened, 1u);
  EXPECT_EQ(cache.counts().entries, 1u);
}

/// The cache's test hook (`published`) throwing while a second caller waits on the key: the opener
/// and the waiter both get the exception. The hook runs after the opening has ended, so a throw
/// there must still wake the opening's waiters; a waiter left waiting is a defect this test names
/// and ends the process on (it cannot be joined).
TEST(SceneOpening, AHookThatThrowsWakesTheWaiter) {
  auto sheet = sheets();
  const std::vector<std::uint8_t>& bytes = sheet[1].second->file;
  SceneCache* cache = nullptr;
  SceneCache c(
      8,
      [&](std::span<const std::uint8_t> b, ir::Diagnostics& d, const OpenOptions& options) {
        while (cache->counts().hits == 0) std::this_thread::yield();  // the other caller has joined the key
        return OpenedScene::open(std::vector<std::uint8_t>(b.begin(), b.end()), d, options);
      },
      [] { throw std::runtime_error("the hook failed"); });
  cache = &c;
  // Two callers of one key: whichever registers it first opens it, holding in the opener until the
  // other has joined; each must leave with the hook's exception.
  std::atomic<int> threw{0}, done{0};
  auto call = [&] {
    ir::Diagnostics d;
    try {
      c.open(bytes, d);
    } catch (const std::runtime_error&) {
      threw.fetch_add(1);
    }
    done.fetch_add(1);
  };
  std::thread one(call), two(call);
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
  while (done.load() < 2 && std::chrono::steady_clock::now() < until) std::this_thread::yield();
  if (done.load() < 2) {
    std::fprintf(stderr, "AHookThatThrowsWakesTheWaiter: the waiter was never woken\n");
    std::_Exit(1);
  }
  one.join();
  two.join();
  EXPECT_EQ(threw.load(), 2);
}

/// D8's creation count under a clear() at the moment an open ends: the caller that opened a key
/// puts its scene in the cache and ends the key's opening at once, so a clear() just after leaves
/// no opening for a later caller to join; the callers after the clear share one scene, opened once
/// more. The clear and the late caller run where the opening caller publishes (the cache's test
/// hook), before it wakes anyone.
TEST(SceneOpening, ACallerAfterAClearAsAnOpenEndsSharesTheNextCallersScene) {
  auto sheet = sheets();
  const std::vector<std::uint8_t>& bytes = sheet[1].second->file;
  std::atomic<int> calls{0};
  std::atomic<bool> held{false}, late_done{false};
  std::shared_ptr<const OpenedScene> late;
  std::thread late_caller;
  SceneCache* cache = nullptr;
  SceneCache c(
      8,
      [&](std::span<const std::uint8_t> b, ir::Diagnostics& d, const OpenOptions& options) {
        calls.fetch_add(1);
        return OpenedScene::open(std::vector<std::uint8_t>(b.begin(), b.end()), d, options);
      },
      [&] {
        if (held.exchange(true)) return;  // the first opening only
        cache->clear();
        const std::uint64_t hits = cache->counts().hits;
        late_caller = std::thread([&] {
          ir::Diagnostics d;
          late = cache->open(bytes, d);
          late_done = true;
        });
        // Until the late caller has joined a key's opening (a hit) or opened on its own (done).
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (!late_done && cache->counts().hits == hits && std::chrono::steady_clock::now() < until)
          std::this_thread::yield();
      });
  cache = &c;
  ir::Diagnostics d;
  const auto first = c.open(bytes, d);
  ASSERT_TRUE(first) << messages(d);
  ASSERT_TRUE(late_caller.joinable());
  late_caller.join();
  const auto next = c.open(bytes, d);
  ASSERT_TRUE(late);
  EXPECT_NE(late, first);  // the clear dropped the first
  EXPECT_EQ(late, next);
  EXPECT_EQ(calls.load(), 2);
  EXPECT_EQ(c.counts().opened, 2u);
  EXPECT_EQ(c.counts().entries, 1u);
}

/// A package whose one square reads a constant tracker `reads` times (a balanced sum of the reads):
/// nothing varies, and the package declares that many reads.
std::unique_ptr<Built> reading(int reads) {
  Package s;
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  std::vector<E> terms{s.b.constant(0.0)};
  for (int k = 0; k < reads; ++k) terms.push_back(read(s, t, C::Property, 0, P::Value));
  while (terms.size() > 1) {
    std::vector<E> next;
    for (std::size_t k = 0; k + 1 < terms.size(); k += 2) next.push_back(terms[k] + terms[k + 1]);
    if (terms.size() % 2) next.push_back(terms.back());
    terms = std::move(next);
  }
  const auto square = s.path(0, unit_square());
  styled(s, square);
  s.base(square, P::Translation, expr({terms[0].id, s.b.constant(0).id, s.b.constant(0).id}));
  s.t().root = s.frames(4);
  return build(s);
}

/// A worker's state counts what it holds, the resident view's own copy of the read tables
/// included (9 bytes a declared read: a double and a mark).
TEST(SceneOpening, AWorkersStateCountsTheReadTablesItsViewHolds) {
  std::size_t bytes[2] = {}, reads[2] = {};
  for (int k = 0; k < 2; ++k) {
    const auto b = reading(k ? 2048 : 0);
    ASSERT_TRUE(b);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(b->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    ASSERT_TRUE(w.describe(1, {1}, d)) << messages(d);
    bytes[k] = w.state_bytes();
    reads[k] = o->impl().resident.reads.size();
  }
  EXPECT_EQ(reads[0], 0u);
  EXPECT_EQ(reads[1], 2048u);
  EXPECT_GE(bytes[1], bytes[0] + 2048 * (sizeof(double) + 1)) << bytes[0] << " and " << bytes[1] << " bytes";
}

/// A worker's state counts the geometry its kept records hold, each allocation once, and none a
/// memo holds (counts() gives the memos'): with the memos off, a time-varying plot's narrowed path
/// and its evaluated path are the worker's alone; with them on, the memos hold both.
TEST(SceneOpening, AWorkersStateCountsTheGeometryItsKeptRecordsHold) {
  Package s;
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, sin(x * 40.0 + s.b.time() * 2.0), -6, 6), 0.03, 0);
  s.t().root = s.frames(4);
  auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  std::size_t bytes[2] = {}, narrowed = 0;
  for (int memos = 0; memos < 2; ++memos) {
    WorkerOptions options;
    if (!memos) options.memo_entries = 0;
    Worker w(o, options);
    const auto desc = w.describe(1, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    bytes[memos] = w.state_bytes();
    if (memos) continue;
    std::set<const Path32*> seen;
    for (const auto& step : desc->overlay)
      for (const Draw2* x2 : step->draws)
        if (const Path32* p = x2->geometry.path.get(); p && seen.insert(p).second)
          narrowed += sizeof(Path32) + p->verbs.capacity() + p->points.capacity() * sizeof(Vec2);
  }
  ASSERT_GT(narrowed, 0u);
  EXPECT_GE(bytes[0], bytes[1] + narrowed) << "memos off " << bytes[0] << ", on " << bytes[1] << ", narrowed "
                                           << narrowed << " bytes";
}

/// The test-only switches of D19 (OpenOptions::carry_off, unknown_read) are not in the cache's key:
/// an open with either is never served from the cache nor kept in it, so it gets the decision it
/// asked for, and a normal open after it still gets D19 on.
TEST(SceneOpening, AnOpenWithATestOnlySwitchIsNeverCachedNorServedFromTheCache) {
  const auto b = std::move(sheets()[1].second);  // the zooming view group: D19 on
  ASSERT_TRUE(b);
  SceneCache cache(4);
  ir::Diagnostics d;
  const auto on = cache.open(b->file, d);
  ASSERT_TRUE(on) << messages(d);
  EXPECT_EQ(on->counts().carry, OpenCounts::Carry::On);
  OpenOptions off;
  off.carry_off = true;
  const auto switched = cache.open(b->file, d, off);
  ASSERT_TRUE(switched) << messages(d);
  EXPECT_NE(switched, on);
  EXPECT_EQ(switched->counts().carry, OpenCounts::Carry::Switched);
  const auto again = cache.open(b->file, d);
  EXPECT_EQ(again, on);
  EXPECT_EQ(again->counts().carry, OpenCounts::Carry::On);
  SceneCache fresh(4);  // the switched open first: it must not become the key's scene
  ASSERT_TRUE(fresh.open(b->file, d, off));
  const auto normal = fresh.open(b->file, d);
  ASSERT_TRUE(normal) << messages(d);
  EXPECT_EQ(normal->counts().carry, OpenCounts::Carry::On);
}

/// A draw's place in a description: (overlay step, card (1000 + c) or the 3D section (kScene3),
/// entity, ordinal among the entity's draws there).
using DrawAt = std::tuple<std::size_t, std::uint32_t, std::uint32_t>;
constexpr std::size_t kScene3 = std::size_t(1) << 30;

/// Every draw's geometry a description names, by draw: a 2D draw's geometry hash, a mesh's hash.
std::map<DrawAt, ir::Hash> named(const FrameDescription& d) {
  std::map<DrawAt, ir::Hash> out;
  std::map<std::pair<std::size_t, std::uint32_t>, std::uint32_t> ordinal;
  auto add = [&](std::size_t where, std::uint32_t entity, const ir::Hash& h) {
    out[{where, entity, ordinal[{where, entity}]++}] = h;
  };
  for (std::size_t s = 0; s < d.overlay.size(); ++s)
    for (const Draw2* x : d.overlay[s]->draws) add(s, x->entity, x->geometry.hash);
  for (std::size_t c = 0; c < d.scene3->cards.size(); ++c)
    for (const Draw2& x : d.scene3->cards[c].content->draws) add(1000 + c, x.entity, x.geometry.hash);
  d.scene3->each_draw([&](std::uint32_t, const Draw3& x) {
    if (x.kind == Draw3::Kind::Mesh) add(kScene3, x.entity, x.mesh);
  });
  return out;
}

/// What trunk's snapshot of a frame draws, by draw (as named() keys them): the geometry's own content
/// (a resource's or a mesh's package hash; a generated path's verbs and points), independent of
/// N1's hashing.
std::map<DrawAt, std::vector<std::uint8_t>> trunk_geometry(const FrameDescription& d) {
  std::map<DrawAt, std::vector<std::uint8_t>> out;
  std::map<std::pair<std::size_t, std::uint32_t>, std::uint32_t> ordinal;
  auto add = [&](std::size_t where, const Draw2& x) {
    std::vector<std::uint8_t> c{std::uint8_t(x.geometry.kind)};
    if (x.geometry.path) {
      const Path32& p = *x.geometry.path;
      c.insert(c.end(), p.verbs.begin(), p.verbs.end());
      const auto* bytes = reinterpret_cast<const std::uint8_t*>(p.points.data());
      c.insert(c.end(), bytes, bytes + p.points.size() * sizeof(Vec2));
    } else {
      c.insert(c.end(), x.geometry.hash.bytes.begin(), x.geometry.hash.bytes.end());
    }
    out[{where, x.entity, ordinal[{where, x.entity}]++}] = std::move(c);
  };
  for (std::size_t s = 0; s < d.overlay.size(); ++s)
    for (const Draw2* x : d.overlay[s]->draws) add(s, *x);
  for (std::size_t c = 0; c < d.scene3->cards.size(); ++c)
    for (const Draw2& x : d.scene3->cards[c].content->draws) add(1000 + c, x);
  d.scene3->each_draw([&](std::uint32_t, const Draw3& x) {
    if (x.kind == Draw3::Kind::Mesh) {
      // A mesh by its kind (apart from any 2D geometry's) and its package hash.
      std::vector<std::uint8_t> c{0xff};
      c.insert(c.end(), x.mesh.bytes.begin(), x.mesh.bytes.end());
      out[{kScene3, x.entity, ordinal[{kScene3, x.entity}]++}] = std::move(c);
    }
  });
  return out;
}

TEST(SceneOpening, AnEditNamesNewGeometryOnlyForTheDrawsItChanged) {
  // D8's third count over the key cases' edit pairs, over every frame of each package (a sheet's
  // twelve can miss the two frames whose geometries differ only in their points). What a draw's
  // geometry is comes from trunk's snapshot of the same frame (its content, not N1's
  // hash of it). Over both packages, one geometry has one N1 hash and two geometries have two; and
  // the hashes new to the edited package's descriptions are exactly those of the geometries the
  // base's frames never draw (none for a colour or a position).
  std::size_t pairs = 0, geometries = 0;
  testing::set_edit_pair_observer([&](const std::string& what, std::span<const std::uint8_t> base,
                                      std::span<const std::uint8_t> edited) {
    ++pairs;
    std::map<std::vector<std::uint8_t>, ir::Hash> hash_of;
    std::map<ir::Hash, std::vector<std::uint8_t>> content_of;
    std::set<ir::Hash> base_hashes, edited_hashes, wanted;
    std::set<std::vector<std::uint8_t>> base_contents;
    std::vector<std::pair<std::vector<std::uint8_t>, ir::Hash>> edited_draws;
    for (const bool is_base : {true, false}) {
      const std::span<const std::uint8_t> bytes = is_base ? base : edited;
      ir::Diagnostics d;
      const auto o = OpenedScene::open({bytes.begin(), bytes.end()}, d);
      ASSERT_TRUE(o) << messages(d);
      const std::vector<std::uint8_t> copy(bytes.begin(), bytes.end());
      const auto c = ir::parse_container(copy, ir::Verify::Full, d);
      ASSERT_TRUE(c) << messages(d);
      const auto trunk = eval::SceneEvaluator::create(*c, d);
      ASSERT_TRUE(trunk) << messages(d);
      Worker w(o);
      const std::int64_t duration = std::max<std::int64_t>(1, o->duration());
      for (std::int64_t f = 0; f < duration; ++f) {
        ir::Diagnostics x;
        const auto n1 = w.describe(f, {1}, x);
        const auto snapshot = trunk->snapshot(f, {1}, x);
        ASSERT_EQ(bool(n1), bool(snapshot)) << what << " frame " << f << ": " << messages(x);
        if (!n1) continue;
        const auto described = describe_snapshot(*snapshot, x);
        ASSERT_TRUE(described) << messages(x);
        const auto content = trunk_geometry(*described);
        const auto hashes = named(*n1);
        // The same draws on both sides, by place, before any content is held to a hash.
        std::vector<DrawAt> n1_draws, trunk_draws;
        for (const auto& [draw, hash] : hashes) n1_draws.push_back(draw);
        for (const auto& [draw, bytes] : content) trunk_draws.push_back(draw);
        ASSERT_EQ(n1_draws, trunk_draws) << what << " frame " << f << ": N1 and trunk draw different draws";
        for (const auto& [draw, hash] : hashes) {
          const auto it = content.find(draw);
          const auto [h, new_content] = hash_of.emplace(it->second, hash);
          EXPECT_EQ(h->second, hash) << what << " frame " << f << ": one geometry trunk draws, two N1 hashes";
          const auto g = content_of.emplace(hash, it->second).first;
          EXPECT_TRUE(g->second == it->second)
              << what << " frame " << f << ": two geometries trunk draws differently, one N1 hash";
          geometries += new_content;
          (is_base ? base_hashes : edited_hashes).insert(hash);
          if (is_base) base_contents.insert(it->second);
          else edited_draws.emplace_back(it->second, hash);
        }
      }
    }
    for (const auto& [content, hash] : edited_draws)
      if (!base_contents.count(content)) wanted.insert(hash);
    std::set<ir::Hash> fresh;
    for (const ir::Hash& h : edited_hashes)
      if (!base_hashes.count(h)) fresh.insert(h);
    EXPECT_EQ(fresh, wanted) << what << ": " << fresh.size() << " new geometry hashes, " << wanted.size()
                             << " geometries the base's frames never draw";
    if (what == "a colour" || what == "a position") EXPECT_TRUE(fresh.empty()) << what;
  });
  for (const testing::KeyCase& c : testing::package_key_cases()) c.run([](const FrameDescription& d) { return d.digest; });
  testing::set_edit_pair_observer({});
  EXPECT_GT(pairs, 5u);
  EXPECT_GT(geometries, pairs) << "the edit pairs draw too few geometries to tell anything";
}

/// What realized() gives holds its generation: emptied after it is taken, with no worker or
/// description left holding the old generation, its records stay readable (under ASan, a freed
/// record read here is a failure).
TEST(SceneOpening, WhatRealizedGivesOutlivesTheSlotsBeingEmptied) {
  auto sheet = sheets();
  const Built& b = *sheet[2].second;  // the squares: resident records only
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d);
  ASSERT_TRUE(o) << messages(d);
  {
    Worker w(o);
    ir::Diagnostics x;
    ASSERT_TRUE(w.describe(3, {1}, x)) << messages(x);
  }
  const RealizedSlots r = o->realized();
  ASSERT_FALSE(r.draws.empty());
  ASSERT_TRUE(r.pin) << "what realized() gives does not pin its generation";
  o->empty_slots();
  { Worker w(o); }  // nothing else holds the old generation now
  std::uint64_t seen = 0;
  for (const Draw2* x : r.draws) seen += x->geometry.hash.bytes[0] + std::uint64_t(x->color[3] > 0);
  for (const Path32* p : r.paths) seen += p->points.size();
  EXPECT_GT(seen, 0u);
  // The generation itself stays alive while what realized() gave is held.
  const std::weak_ptr<const void> held = r.pin;
  EXPECT_FALSE(held.expired()) << "what realized() gives does not pin its generation";
}

/// An idle worker holds no generation of the resident slots: emptied while it is between frames,
/// the old generation is freed at once (only a frame and its descriptions pin one), and the worker
/// describes its next frame from the new one.
TEST(SceneOpening, AnIdleWorkerHoldsNoEmptiedGeneration) {
  auto sheet = sheets();
  ir::Diagnostics d;
  const auto o = OpenedScene::open(sheet[2].second->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  ir::Diagnostics x;
  ASSERT_TRUE(w.describe(3, {1}, x)) << messages(x);
  const std::weak_ptr<const void> old = o->realized().pin;
  ASSERT_FALSE(old.expired());
  o->empty_slots();
  EXPECT_TRUE(old.expired());
  const auto next = w.describe(4, {1}, x);
  ASSERT_TRUE(next) << messages(x);
  EXPECT_FALSE(o->realized().draws.empty());
}

/// C12's rule for a later frame (D7): its description takes one reference on its worker's own hold
/// (detail::ResidentHold) and one on its frame's block, and none on what every worker shares: the opened scene's count and the
/// generation's are what they were before it was made, at 1 and 8 shutter steps. A worker that
/// ends leaves no hold behind.
TEST(SceneOpening, ALaterFramesDescriptionTakesNoSharedReference) {
  for (auto& [name, b] : sheets()) {
    ASSERT_TRUE(b) << name;
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d;
      const auto o = OpenedScene::open(b->file, d);
      ASSERT_TRUE(o) << messages(d);
      {
        Worker w(o);
        ir::Diagnostics x;
        ASSERT_TRUE(w.describe(3, {steps}, x)) << name << ": " << messages(x);
        std::uint64_t epoch = 0;
        const std::weak_ptr<detail::Resident> generation = o->impl().generation(epoch);
        const long scene_refs = o.use_count(), generation_refs = generation.use_count();
        const std::uint64_t records = w.counts().records_made;
        const auto later = w.describe(4, {steps}, x);
        ASSERT_TRUE(later) << name << ": " << messages(x);
        EXPECT_EQ(o.use_count(), scene_refs) << name << " at " << steps << " steps";
        EXPECT_EQ(generation.use_count(), generation_refs) << name << " at " << steps << " steps";
        ASSERT_FALSE(later->pins.empty()) << name;
        EXPECT_EQ(later->pins[0].use_count(), 2) << name << ": the hold, kept by the opened scene and the description";
        ASSERT_LE(later->pins.size(), 2u) << name;
        if (later->pins.size() == 2)
          EXPECT_EQ(later->pins[1].use_count(), w.counts().records_made > records ? 2 : 1)
              << name << ": the frame's block (D20), the description's, and its worker's where its next frame may keep a record";
      }
      EXPECT_TRUE(o->impl().resident_holds.empty()) << name << ": a worker that ended left its hold";
      EXPECT_EQ(o.use_count(), 1) << name;
    }
  }
}

/// D7's bound on a worker's hold: past the control that empties the slots, workers that do not
/// describe again keep no generation alive; a description made from the old one keeps it exactly
/// until it is dropped. On kept records under a moving view group and on resident records, at 1
/// and 8 shutter steps.
TEST(SceneOpening, AnEmptiedGenerationLivesOnlyAsLongAsItsDescriptions) {
  auto sheet = sheets();
  for (const std::size_t at : {std::size_t(1), std::size_t(2)}) {
    const std::string& name = sheet[at].first;
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d;
      const auto o = OpenedScene::open(sheet[at].second->file, d);
      ASSERT_TRUE(o) << messages(d);
      Worker idle(o), holding(o);
      ir::Diagnostics x;
      ASSERT_TRUE(idle.describe(3, {steps}, x)) << name << ": " << messages(x);
      auto held = holding.describe(4, {steps}, x);
      ASSERT_TRUE(held) << name << ": " << messages(x);
      std::uint64_t epoch = 0;
      const std::weak_ptr<detail::Resident> old = o->impl().generation(epoch);
      o->empty_slots();
      EXPECT_FALSE(old.expired()) << name << " at " << steps << " steps: a held description's generation was freed";
      held.reset();
      EXPECT_TRUE(old.expired()) << name << " at " << steps << " steps: kept alive by workers that do not describe";
      ASSERT_TRUE(holding.describe(5, {steps}, x)) << name << ": " << messages(x);  // from the new generation
      EXPECT_EQ(o->impl().resident_holds.size(), 1u) << name;
    }
  }
}

/// NX1's rule for a step (C12's writer, 2026-12-16): a step is readable while its description, or
/// the current generation, is held, and a worker's steps take no reference of their own to the
/// resident records they point into. Its positive half: a later frame's description held across
/// the control that empties the slots, its worker then describing from the new generation and
/// ending, reads every step's draws and list as made (hashes recomputed equal, the same snapshot
/// bytes), at 1 and 8 shutter steps that differ: on a package whose whole overlay is resident (a
/// light moves, so a frame has its steps, each a view of the one realization), and
/// on one whose resident runs are drawn beside a node fading in. Its pin is the generation's only
/// owner there: the steps kept alone do not keep it. Under the sanitizer, a read outside live memory
/// fails here.
TEST(SceneOpening, AHeldDescriptionsStepsStayReadableAfterTheSlotsAreEmptied) {
  struct Case {
    std::string name;
    std::vector<std::uint8_t> file;
    std::int64_t held = 0;  // the frame held; the frame before warms the worker, the one after is made anew
    bool overlay_resident = false;
  };
  std::vector<Case> cases;
  {
    Package s;
    Spans span{s, {}};
    for (int k = 0; k < 8; ++k) {
      const auto n = s.path(0, unit_square());
      styled(s, n);
      s.base(n, P::Translation, constant({k * 0.5 - 2, 0, 0}));
      s.base(n, P::Scale, constant({0.2, 0.2, 1}));
    }
    // A light moves, with nothing in 3D for it to light: something every frame reads varies, and nothing drawn does
    // (a group that draws nothing, moving, is read by nothing present: the presence row).
    s.tween(s.light(), P::Translation, span(0, 12), constant({0, 0, 0}), constant({1, 0, 0}));
    span.finish(12);
    auto b = build(s);
    ASSERT_TRUE(b);
    cases.push_back({"still squares, a moving light", b->file, 4, true});
  }
  auto sheet = sheets();
  cases.push_back({sheet[2].first, sheet[2].second->file, 30, false});  // inside its square's fade, frames 30 to 32
  for (const Case& c : cases)
    for (std::uint32_t steps : {1u, 8u}) {
      const std::string at = c.name + " at " + std::to_string(steps) + " steps";
      ir::Diagnostics d;
      const auto o = OpenedScene::open(c.file, d);
      ASSERT_TRUE(o) << messages(d);
      ASSERT_EQ(o->impl().overlay_resident, c.overlay_resident) << at;
      std::shared_ptr<const FrameDescription> held;
      std::vector<std::uint8_t> bytes;
      std::weak_ptr<detail::Resident> old;
      {
        Worker w(o);
        ir::Diagnostics x;
        ASSERT_TRUE(w.describe(c.held - 1, {steps}, x)) << at << ": " << messages(x);
        const std::uint64_t reads = w.counts().resident_reads;
        held = w.describe(c.held, {steps}, x);
        ASSERT_TRUE(held) << at << ": " << messages(x);
        if (c.overlay_resident) {  // the one realization read once per shutter step, its one list
          EXPECT_EQ(w.counts().resident_reads - reads, steps) << at;
          EXPECT_EQ(held->overlay.size(), 1u) << at;
        } else {  // a list per shutter step
          EXPECT_EQ(held->overlay.size(), steps) << at;
        }
        bytes = to_snapshot(*held);
        std::uint64_t epoch = 0;
        old = o->impl().generation(epoch);
        o->empty_slots();
        ASSERT_TRUE(w.describe(c.held + 3, {steps}, x)) << at << ": " << messages(x);  // realized again, in the new one
      }  // the worker ends: only the held description keeps the old generation
      ASSERT_FALSE(old.expired()) << at;
      ASSERT_LE(held->pins.size(), 2u) << at;  // the generation's hold, and the block of a frame that wrote anything
      std::size_t draws = 0;
      for (const auto& step : held->overlay) {
        ASSERT_TRUE(step) << at;
        EXPECT_EQ(overlay_list_hash(step->draws), step->list) << at;
        EXPECT_EQ(overlay_step_hash(step->header, step->list), step->hash) << at;
        draws += step->draws.size();
      }
      EXPECT_GT(draws, 0u) << at;
      EXPECT_EQ(to_snapshot(*held), bytes) << at;
      // The steps kept alone own no generation: dropping the description frees it (they are not
      // read after this).
      const std::vector<std::shared_ptr<const OverlayStep>> kept = held->overlay;
      held.reset();
      EXPECT_TRUE(old.expired()) << at << ": a step owns the generation";
    }
}

/// D6: the resident scene is published once and never written; the view a worker and the writer
/// read it through owns no node, so a write through it aborts in every build (entry 15's rule).
TEST(SceneOpeningDeathTest, AWriteThroughTheResidentViewAborts) {
  auto sheet = sheets();
  ir::Diagnostics d;
  const auto o = OpenedScene::open(sheet[2].second->file, d);
  ASSERT_TRUE(o) << messages(d);
  const scene::detail::ResidentView rv(o->impl());
  EXPECT_EQ(&rv.view->node(0), &o->impl().resident.nodes[0]);  // read in place, not copied
  EXPECT_DEATH(rv.view->write(0), "which its scene does not own");
}

/// D6's shared place index is checked once at open, in every build: an entry outside the owned
/// nodes, or two nodes at one place, aborts naming the node and the numbers.
TEST(SceneOpeningDeathTest, APlaceIndexOutOfRangeOrSharedAborts) {
  const std::vector<std::int32_t> good = {-1, 0, -1, 1};
  scene::detail::check_place(good, 2);
  const std::vector<std::int32_t> outside = {-1, 0, 2, 1};
  EXPECT_DEATH(scene::detail::check_place(outside, 2), "node 2 has place 2, outside the 2 owned nodes");
  const std::vector<std::int32_t> negative = {-1, 0, -3, 1};
  EXPECT_DEATH(scene::detail::check_place(negative, 2), "node 2 has place -3, outside the 2 owned nodes");
  const std::vector<std::int32_t> shared = {0, 1, 1, -1};
  EXPECT_DEATH(scene::detail::check_place(shared, 2), "node 2 has place 1, which node 1 has \\(2 owned nodes\\)");
}

}  // namespace
}  // namespace palladion::scene::test
