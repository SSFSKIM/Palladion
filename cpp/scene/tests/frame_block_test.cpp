// The memory of a frame's description (frame_block.h, the plan's D20): what a frame writes lives in one block that goes
// back whole, what a later frame keeps does not hold it, and no byte depends on whose memory it was before. Under the
// address sanitizer a read of a block that was let go is a fault, so every case here and the whole corpus look for one.
#include <algorithm>
#include <mutex>
#include <random>
#include <set>
#include <thread>

#include "corpus.h"
#include "program.h"

namespace palladion::scene::test {
namespace {

std::shared_ptr<const OpenedScene> open(const Built& b) {
  ir::Diagnostics d;
  auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  return o;
}

std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto out = w.describe(frame, {steps}, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

/// The frame's block, by its description's pins: the one after the resident records' hold.
std::weak_ptr<const void> block_of(const FrameDescription& d) {
  EXPECT_EQ(d.pins.size(), 2u);
  return d.pins.back();
}

std::vector<const Draw2*> draws_of(const FrameDescription& d, std::uint32_t entity, std::size_t step = 0) {
  std::vector<const Draw2*> out;
  for (const Draw2* x : d.overlay.at(step)->draws)
    if (x->entity == entity) out.push_back(x);
  return out;
}

constexpr std::int64_t kStill = 6;  // the first frame at which `settling`'s trimmed path holds

/// A path whose trim grows over frames [0, 6) and then holds, so that its generated path is written in each of those
/// frames and kept from then on; and a square that moves in every frame of the 20.
struct Settling {
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
  std::uint32_t path = 0, square = 0;  // their entities
};
Settling settling() {
  Package s;
  Spans span{s, {}};
  const auto path = s.path(0, unit_square());
  styled(s, path, 0.05);
  s.tween(path, P::TrimEnd, span(0, kStill), constant({0.25}), constant({0.75}));
  const auto square = s.path(0, unit_square());
  styled(s, square);
  s.tween(square, P::Translation, span(0, 20), constant({0, 0, 0}), constant({3, 1, 0}));
  span.finish(20);
  Settling out;
  out.built = build(s);
  if (out.built) out.scene = open(*out.built);
  if (!out.scene) return out;
  out.path = out.scene->impl().e->nodes[path].entity;
  out.square = out.scene->impl().e->nodes[square].entity;
  return out;
}

TEST(FrameBlocks, ABlockLetGoIsTheNextOneTaken) {
  const auto blocks = std::make_shared<FrameBlocks>();
  auto a = blocks->take();
  const FrameBlock* first = a.get();
  void* at = a->take(1000, 8);
  std::fill_n(static_cast<unsigned char*>(at), 1000, 7);
  EXPECT_GE(a->used(), 1000u);
  FrameBlocks::Counts c = blocks->counts();
  EXPECT_EQ(c.held, 1u);
  EXPECT_GE(c.held_bytes, 1000u);
  EXPECT_EQ(c.spare, 0u);
  EXPECT_EQ(c.spare_bytes, 0u);
  a.reset();
  c = blocks->counts();
  EXPECT_EQ(c.held, 0u);
  EXPECT_EQ(c.held_bytes, 0u);
  EXPECT_EQ(c.spare, 1u);
  EXPECT_GE(c.spare_bytes, 1000u);
  const auto b = blocks->take();
  EXPECT_EQ(b.get(), first);
  EXPECT_EQ(b->used(), 0u);
  EXPECT_EQ(b->take(1000, 8), at) << "the same memory";
  EXPECT_EQ(blocks->counts().made, 1u);
  EXPECT_EQ(blocks->counts().taken, 2u);
}

TEST(FrameBlocks, EveryPieceIsAlignedAndApart) {
  const auto blocks = std::make_shared<FrameBlocks>();
  std::mt19937 random(7);
  for (int round = 0; round < 6; ++round) {
    const auto b = blocks->take();
    std::vector<std::pair<unsigned char*, std::size_t>> pieces;
    for (int k = 0; k < 3000; ++k) {
      const std::size_t align = std::size_t(1) << (random() % 7), bytes = 1 + random() % (k % 500 == 0 ? 200'000 : 300);
      auto* p = static_cast<unsigned char*>(b->take(bytes, align));
      ASSERT_EQ(reinterpret_cast<std::uintptr_t>(p) % align, 0u);
      std::fill_n(p, bytes, static_cast<unsigned char>(k));
      pieces.emplace_back(p, bytes);
    }
    for (std::size_t k = 0; k < pieces.size(); ++k) {
      const auto [p, bytes] = pieces[k];
      ASSERT_TRUE(std::all_of(p, p + bytes, [&](unsigned char x) { return x == static_cast<unsigned char>(k); })) << k;
    }
  }
}

TEST(FrameBlocks, WhatIsKeptForReuseIsBoundedAndCountedApart) {
  const auto blocks = std::make_shared<FrameBlocks>();
  const auto hold = [&](std::size_t n, std::size_t bytes) {
    std::vector<std::shared_ptr<FrameBlock>> held;
    for (std::size_t k = 0; k < n; ++k) {
      held.push_back(blocks->take());
      held.back()->take(bytes, 8);
    }
    const FrameBlocks::Counts c = blocks->counts();
    EXPECT_EQ(c.held, n);
    EXPECT_GE(c.held_bytes, n * bytes);
    for (auto& b : held) b.reset();  // the first one first: the order a vector lets go in is the library's
  };
  hold(3 * FrameBlocks::kSpare, 100'000);  // by count
  EXPECT_EQ(blocks->counts().held, 0u);
  EXPECT_EQ(blocks->counts().held_bytes, 0u);
  EXPECT_EQ(blocks->counts().spare, FrameBlocks::kSpare);
  for (int frame = 0; frame < 3; ++frame) {  // by bytes
    hold(FrameBlocks::kSpare, FrameBlocks::kSpareBytes / 3);
    EXPECT_LE(blocks->counts().spare_bytes, FrameBlocks::kSpareBytes);
  }
  EXPECT_EQ(blocks->counts().spare, 2u) << "each holds its last frame's and a quarter more";
  for (int frame = 0; frame < 8; ++frame) hold(4, 1000);  // small frames after the large ones
  EXPECT_LE(blocks->counts().spare_bytes, FrameBlocks::kSpare * 100'000);
}

TEST(FrameBlocks, ABlockOutlivesTheOnesItCameFrom) {
  auto blocks = std::make_shared<FrameBlocks>();
  auto held = blocks->take(), other = blocks->take();
  int* at = held->array<int>(100);
  std::fill_n(at, 100, 5);
  other.reset();
  blocks->close();
  EXPECT_EQ(blocks->counts().spare, 0u) << "closed: nothing is kept for reuse";
  blocks.reset();
  EXPECT_TRUE(std::all_of(at, at + 100, [](int x) { return x == 5; }));
  held.reset();
}

TEST(FrameBlocks, ARecordThatSharesSomethingFromOutsideLetsGoOfItWithTheBlock) {
  const auto blocks = std::make_shared<FrameBlocks>();
  std::shared_ptr<const Path32> outside = make_path32({0, 1, 1}, {{0, 0}, {1, 0}, {1, 1}});
  const std::weak_ptr<const Path32> watch = outside;
  {
    const auto b = blocks->take();
    Draw2* d = new (b->array<Draw2>(1)) Draw2;
    d->geometry = GeometryRef::generated(std::move(outside));
    b->owns(d);
    EXPECT_FALSE(watch.expired());
  }
  EXPECT_TRUE(watch.expired());
}

TEST(SceneFrameBlock, APathCopiedOutOfABlockIsItsOwn) {
  const auto blocks = std::make_shared<FrameBlocks>();
  auto b = blocks->take();
  schema::InlinePathT inline_path;
  inline_path.verbs = {0, 1, 1};
  inline_path.points = {{0, 0}, {1, 0}, {1, 1}};
  Path32* made = place_path32(*b, inline_path);
  EXPECT_TRUE(made->hash.is_zero()) << "the writer makes a step's hashes together";
  made->hash = path32_hash(made->verbs, made->points);
  const std::shared_ptr<const Path32> in(std::shared_ptr<const Path32>(), made);
  EXPECT_TRUE(holds_nothing(in));
  const Path32 out = *in;
  const auto heap = make_path32({0, 1, 1}, {{0, 0}, {1, 0}, {1, 1}});
  EXPECT_FALSE(holds_nothing(heap));
  EXPECT_FALSE(holds_nothing(std::shared_ptr<const Path32>()));
  EXPECT_EQ(in->hash, heap->hash);
  b.reset();
  EXPECT_EQ(out.verbs, heap->verbs);
  EXPECT_EQ(out.points, heap->points);
  EXPECT_EQ(out.hash, heap->hash);
}

/// The first frame that keeps a record moves it out of the block it was written in, so the block goes with its own
/// frame, and the record goes on with the frames that keep it, each reading the same memory.
TEST(SceneFrameBlock, AKeptRecordOutlivesItsFrameAndHoldsNoBlock) {
  const Settling s = settling();
  const auto& o = s.scene;
  ASSERT_TRUE(o);
  Worker w(o);
  for (std::int64_t f = 0; f < kStill; ++f) {
    const auto d = described(w, f);
    ASSERT_TRUE(d);
    for (const Draw2* x : draws_of(*d, s.path)) EXPECT_TRUE(x->geometry.path) << "frame " << f << " draws a generated path";
  }
  EXPECT_EQ(w.counts().records_moved, 0u) << "each frame wrote both anew";
  auto last = described(w, kStill);  // the last to write the path
  ASSERT_TRUE(last);
  const std::vector<const Draw2*> written = draws_of(*last, s.path);
  ASSERT_EQ(written.size(), 2u) << "a fill and a stroke";
  const auto block = block_of(*last);

  const auto kept = described(w, kStill + 1);
  ASSERT_TRUE(kept);
  EXPECT_EQ(w.counts().records_moved, 2u);
  const std::vector<const Draw2*> moved = draws_of(*kept, s.path);
  ASSERT_EQ(moved.size(), 2u);
  EXPECT_NE(moved[0], written[0]);
  EXPECT_FALSE(moved[0]->geometry.path && holds_nothing(moved[0]->geometry.path)) << "its path moved with it";
  EXPECT_EQ(moved[0]->geometry.path, moved[1]->geometry.path) << "one path for its fill and its stroke";
  EXPECT_FALSE(block.expired());
  last.reset();
  EXPECT_TRUE(block.expired()) << "nothing kept holds the frame's block";

  std::shared_ptr<const FrameDescription> later;
  for (std::int64_t f = kStill + 2; f < 20; ++f) {
    later = described(w, f);
    ASSERT_TRUE(later);
    EXPECT_EQ(draws_of(*later, s.path), moved) << "frame " << f << " reads the same memory";
    EXPECT_NE(draws_of(*later, s.square), draws_of(*kept, s.square));
  }
  EXPECT_EQ(w.counts().records_moved, 2u) << "moved once";
  // What the first keeping frame reads is what it wrote, however many frames were written since.
  const ir::Diagnostics faults = validate_description(*kept, 1);
  EXPECT_TRUE(faults.items().empty()) << messages(faults);
}

/// What paints a record is its own: a gradient's and a picture's use lie in the block with it, and are moved out with it;
/// the stops and the blurred picture they share are let go with the last of either.
TEST(SceneFrameBlock, ARecordsPaintGoesWithIt) {
  Package s;
  Spans span{s, {}};
  const auto source = s.path(0, unit_square());
  styled(s, source);
  const auto moving = [&] {
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.tween(n, P::Translation, span(0, kStill), constant({0, 0, 0}), constant({3, 1, 0}));
    return n;
  };
  const auto graded = moving(), pictured = moving();
  s.paint_with(graded, true, s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0}));
  s.paint_with(pictured, true, s.soft_picture(source, {0.1, 0.1}, true));
  span.finish(12);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  const auto fill = [&](const FrameDescription& d, std::uint32_t node) -> const Draw2& {
    return *draws_of(d, o->impl().e->nodes[node].entity).at(0);
  };
  std::optional<Worker> w(o);
  std::shared_ptr<const FrameDescription> last;
  for (std::int64_t f = 0; f <= kStill; ++f) {
    last = described(*w, f);
    ASSERT_TRUE(last);
    EXPECT_TRUE(holds_nothing(fill(*last, graded).gradient)) << "frame " << f;
    EXPECT_TRUE(holds_nothing(fill(*last, pictured).picture)) << "frame " << f;
  }
  const std::weak_ptr<const StopList> stops = fill(*last, graded).gradient->stops;
  const std::weak_ptr<const SoftPicture> soft = fill(*last, pictured).picture->soft;
  const auto block = block_of(*last);
  auto kept = described(*w, kStill + 1);
  ASSERT_TRUE(kept);
  EXPECT_EQ(w->counts().records_moved, 4u);
  last.reset();
  EXPECT_TRUE(block.expired());
  EXPECT_TRUE(fill(*kept, graded).gradient && !holds_nothing(fill(*kept, graded).gradient));
  EXPECT_TRUE(fill(*kept, pictured).picture && !holds_nothing(fill(*kept, pictured).picture));
  w.reset();
  const ir::Diagnostics faults = validate_description(*kept, 1);
  EXPECT_TRUE(faults.items().empty()) << messages(faults);
  EXPECT_FALSE(stops.expired());
  EXPECT_FALSE(soft.expired());
  kept.reset();
  EXPECT_TRUE(stops.expired());
  EXPECT_TRUE(soft.expired());
}

/// The same across a frame's shutter steps: the steps keep one record, moved once.
TEST(SceneFrameBlock, TheShutterStepsOfAFrameKeepOneCopy) {
  const Settling s = settling();
  const auto& o = s.scene;
  ASSERT_TRUE(o);
  Worker w(o);
  for (std::int64_t f = 0; f <= kStill; ++f) ASSERT_TRUE(described(w, f, 8));
  const std::uint64_t before = w.counts().records_moved;
  const auto d = described(w, kStill + 1, 8);
  ASSERT_TRUE(d);
  ASSERT_EQ(d->overlay.size(), 8u) << "the square moves within the frame";
  EXPECT_EQ(w.counts().records_moved, before + 2);
  for (std::size_t k = 1; k < 8; ++k) EXPECT_EQ(draws_of(*d, s.path, k), draws_of(*d, s.path, 0)) << "step " << k;
}

/// A record over a memo's path shares it: it goes on while a frame that draws it is held, whatever the memo does.
TEST(SceneFrameBlock, AMemosPathIsHeldByTheFrameAndLetGoWithIt) {
  Package s;
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, sin(x * 40.0 + s.b.time() * 2.0), -6, 6), 0.03, 0);
  s.t().root = s.frames(4);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto o = open(*b);
  ASSERT_TRUE(o);
  Worker w(o);
  auto d = described(w, 0);
  ASSERT_TRUE(d);
  ASSERT_EQ(d->overlay.at(0)->draws.size(), 1u);
  const std::weak_ptr<const Path32> path = d->overlay[0]->draws[0]->geometry.path;
  w.empty_memos();
  ASSERT_TRUE(described(w, 1));
  EXPECT_FALSE(path.expired());
  const ir::Diagnostics faults = validate_description(*d, 1);
  EXPECT_TRUE(faults.items().empty()) << messages(faults);
  d.reset();
  EXPECT_TRUE(path.expired());
}

/// A long run over a window of held frames makes as many blocks as the window holds and no more, and lets them all go.
TEST(SceneFrameBlock, AWindowOfHeldFramesBoundsTheBlocks) {
  const Settling s = settling();
  const auto& o = s.scene;
  ASSERT_TRUE(o);
  Worker w(o);
  constexpr std::size_t kWindow = 5;
  std::vector<std::shared_ptr<const FrameDescription>> window(kWindow);
  for (std::size_t k = 0; k < 200; ++k) {
    window[k % kWindow] = described(w, std::int64_t(k % 20));
    const FrameBlocks::Counts c = w.counts().blocks;
    EXPECT_LE(c.held, kWindow + 1) << k;
    EXPECT_LE(c.held + c.spare, kWindow + 2) << k;
  }
  EXPECT_LE(w.counts().blocks.made, kWindow + 2);
  window.clear();
  const FrameBlocks::Counts c = w.counts().blocks;
  EXPECT_EQ(c.held, 1u) << "the worker's last frame's, which its next may keep records from";
  EXPECT_LE(c.spare, FrameBlocks::kSpare);
}

/// Any number of workers, frames in any order, each held for any time and let go on any thread: the bytes a held
/// description hashes to are its own to the end (every hash made again from its records when it is let go), and are
/// those of a worker that never used a block twice.
TEST(SceneFrameBlock, NoByteDependsOnWhoseMemoryItWas) {
  const Settling s = settling();
  const auto& o = s.scene;
  ASSERT_TRUE(o);
  for (const std::uint32_t steps : {1u, 4u}) {
    std::vector<ir::Hash> want;
    for (std::int64_t f = 0; f < 20; ++f) {
      Worker fresh(o);
      const auto d = described(fresh, f, steps);
      ASSERT_TRUE(d);
      want.push_back(d->digest);
    }
    struct Held {
      std::int64_t frame = 0;
      std::shared_ptr<const FrameDescription> d;
    };
    std::mutex mutex;
    std::vector<Held> window(24);
    std::vector<std::string> faults;
    const auto let_go = [&](const Held& h) {
      if (!h.d) return;
      const ir::Diagnostics x = validate_description(*h.d, steps);
      if (h.d->digest == want[std::size_t(h.frame)] && x.items().empty()) return;
      const std::lock_guard lock(mutex);
      faults.push_back("frame " + std::to_string(h.frame) + ": " + messages(x));
    };
    std::vector<std::thread> threads;
    for (std::uint32_t t = 0; t < 4; ++t)
      threads.emplace_back([&, t] {
        std::mt19937 random(t);
        for (int turn = 0; turn < 4; ++turn) {
          Worker w(o);  // goes while its frames are held
          for (int k = 0; k < (kSanitized ? 15 : 60); ++k) {
            // Runs of frames in order, so that records are kept, with jumps between them.
            static thread_local std::int64_t f = 0;
            f = random() % 5 ? (f + 1) % 20 : std::int64_t(random() % 20);
            ir::Diagnostics x;
            Held h{f, w.describe(f, {steps}, x)};
            {
              const std::lock_guard lock(mutex);
              std::swap(h, window[random() % window.size()]);
            }
            let_go(h);
          }
        }
      });
    for (std::thread& t : threads) t.join();
    for (const Held& h : window) let_go(h);
    EXPECT_TRUE(faults.empty()) << faults.size() << " faults, the first: " << faults.front();
  }
}

/// The corpus's comparison with production in every mode, over frames whose records are written, kept and written again.
TEST(SceneFrameBlock, ASettlingPathEqualsProductionInEveryMode) {
  const Settling s = settling();
  ASSERT_TRUE(s.built);
  expect_same("settling", *s.built);
}

}  // namespace
}  // namespace palladion::scene::test
