// Frame descriptors resolved on a built package (frame_of.h, C1 FD14): the three edge readings
// over a half-open span, offsets either way, the index form, the clips a frame is within, and
// what is refused (an unknown anchor, an index at or past the frame count or before frame 0,
// an offset past int64), each FRAME_UNRESOLVED naming the anchor, the index and the count.
#include <gtest/gtest.h>

#include <limits>
#include <string>

#include "palladion/eval/frame_of.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace S = palladion::schema;
using ev::FrameEdge;
using palladion::eval::kFlicksPerSecond;

namespace {

constexpr std::uint32_t kUnbound = 0xFFFFFFFFu;

void clip(et::Package& p, std::string key, std::uint32_t interval, std::int64_t frames) {
  auto c = std::make_unique<S::GeneratedClipT>();
  c->key = std::move(key);
  c->interval = interval;
  c->duration = frames * (kFlicksPerSecond / 30);
  c->blob = kUnbound;
  p.pkg->composition->generated.push_back(std::move(c));
}

// At 30 fps: a 30-frame lead, clip "shots/a" over [30, 90), a 30-frame tail, so 120 frames;
// and "shots/b" over [60, 120), beside the second half of "shots/a" and the tail.
struct Built {
  std::vector<std::uint8_t> file;
  std::optional<ir::Container> c;
  const S::ScenePackage& pkg() const { return *c->package(); }
};

Built build() {
  et::Package p(30);
  const std::uint32_t lead = p.frames(30, "lead"), a = p.frames(60, "clip"), tail = p.frames(30, "tail");
  const std::uint32_t gap = p.frames(60, "gap"), b = p.frames(60, "clip");
  p.t().root = p.par({p.seq({lead, a, tail}), p.seq({gap, b})});
  clip(p, "shots/a", a, 60);
  clip(p, "shots/b", b, 60);
  ir::Diagnostics d;
  auto built = ir::build_package(p.wire(), d);
  EXPECT_TRUE(built) << et::messages(d);
  Built out{std::move(built->file), std::nullopt};
  out.c = ir::parse_container(out.file, ir::Verify::Full, d);
  EXPECT_TRUE(out.c) << et::messages(d);
  return out;
}

std::optional<std::int64_t> at(const Built& b, std::string_view anchor, FrameEdge edge, std::int64_t offset,
                               std::string* message = nullptr) {
  ir::Diagnostics d;
  auto f = ev::frame_of(b.pkg(), anchor, edge, offset, d);
  if (f) EXPECT_TRUE(d.items().empty()) << et::messages(d);
  else EXPECT_TRUE(d.contains("FRAME_UNRESOLVED")) << et::messages(d);
  if (message) *message = et::messages(d);
  return f;
}

bool says(const std::string& m, const std::string& what) { return m.find(what) != std::string::npos; }

TEST(FrameOf, TheFrameCountIsTheRootsSolvedEnd) {
  const Built b = build();
  EXPECT_EQ(ev::frame_count(b.pkg()), 120);
}

TEST(FrameOf, TheThreeEdgeReadingsOverAHalfOpenSpan) {
  const Built b = build();
  EXPECT_EQ(at(b, "shots/a", FrameEdge::Start, 0), 30);   // the clip's first frame
  EXPECT_EQ(at(b, "shots/a", FrameEdge::Start, -1), 29);  // the frame before the clip
  EXPECT_EQ(at(b, "shots/a", FrameEdge::End, -1), 89);    // its last frame
  EXPECT_EQ(at(b, "shots/a", FrameEdge::End, 0), 90);     // the frame after it
  EXPECT_EQ(at(b, "shots/a", FrameEdge::Start, 12), 42);
  EXPECT_EQ(at(b, "shots/b", FrameEdge::End, -1), 119);
}

TEST(FrameOf, ANegativeOffsetOffTheGridIsRefusedNotClamped) {
  const Built b = build();
  EXPECT_EQ(at(b, "shots/a", FrameEdge::Start, -30), 0);
  std::string m;
  EXPECT_FALSE(at(b, "shots/a", FrameEdge::Start, -31, &m));
  EXPECT_TRUE(says(m, "anchor \"shots/a\" (start, offset -31) reaches frame -1, outside the scene's 120 frames (0 to 119)"))
      << m;
}

TEST(FrameOf, AnIndexAtTheFrameCountIsRefused) {
  const Built b = build();
  std::string m;
  EXPECT_FALSE(at(b, "shots/b", FrameEdge::End, 0, &m));  // the frame after a clip that ends the scene
  EXPECT_TRUE(says(m, "anchor \"shots/b\" (end, offset 0) reaches frame 120, outside the scene's 120 frames")) << m;
  ir::Diagnostics d;
  EXPECT_FALSE(ev::frame_of(b.pkg(), std::int64_t{120}, d));
  EXPECT_TRUE(d.contains("FRAME_UNRESOLVED") && says(et::messages(d), "frame 120 is outside the scene's 120 frames"))
      << et::messages(d);
}

TEST(FrameOf, AnUnknownAnchorIsRefusedNamingItAndTheFrameCount) {
  const Built b = build();
  std::string m;
  EXPECT_FALSE(at(b, "shots/c", FrameEdge::Start, 0, &m));
  EXPECT_TRUE(says(m, "anchor \"shots/c\" (start, offset 0): no generated clip of the scene has this key; the scene "
                      "has 120 frames"))
      << m;
  EXPECT_FALSE(at(b, "clip", FrameEdge::Start, 0));  // an interval's label is not a clip's key
}

TEST(FrameOf, AnOffsetPastInt64IsRefused) {
  const Built b = build();
  std::string m;
  EXPECT_FALSE(at(b, "shots/a", FrameEdge::End, std::numeric_limits<std::int64_t>::max(), &m));
  EXPECT_TRUE(says(m, "reaches frame 9223372036854775897 (past int64)")) << m;  // 90 + (2^63 - 1)
  EXPECT_FALSE(at(b, "shots/a", FrameEdge::Start, std::numeric_limits<std::int64_t>::min()));
}

TEST(FrameOf, TheIndexFormIsItsOwnIndexOnTheGrid) {
  const Built b = build();
  for (std::int64_t f : {0, 29, 119}) {
    ir::Diagnostics d;
    EXPECT_EQ(ev::frame_of(b.pkg(), f, d), f);
    EXPECT_TRUE(d.items().empty());
  }
  ir::Diagnostics d;
  EXPECT_FALSE(ev::frame_of(b.pkg(), std::int64_t{-1}, d));
  EXPECT_TRUE(says(et::messages(d), "frame -1 is outside the scene's 120 frames (0 to 119)")) << et::messages(d);
}

TEST(FrameOf, WithinListsTheClipsWhoseSpanHoldsTheIndexInDeclarationOrder) {
  const Built b = build();
  using V = std::vector<std::string_view>;
  EXPECT_EQ(ev::clips_within(b.pkg(), 29), V{});
  EXPECT_EQ(ev::clips_within(b.pkg(), 30), V{"shots/a"});
  EXPECT_EQ(ev::clips_within(b.pkg(), 59), V{"shots/a"});
  EXPECT_EQ(ev::clips_within(b.pkg(), 60), (V{"shots/a", "shots/b"}));
  EXPECT_EQ(ev::clips_within(b.pkg(), 89), (V{"shots/a", "shots/b"}));
  EXPECT_EQ(ev::clips_within(b.pkg(), 90), V{"shots/b"});
  EXPECT_EQ(ev::clips_within(b.pkg(), 120), V{});
}

TEST(FrameOf, APackageWithoutGeneratedClipsResolvesTheIndexFormOnly) {
  et::Package p(30);
  p.t().root = p.frames(10, "hold");
  ir::Diagnostics d;
  auto built = ir::build_package(p.wire(), d);
  ASSERT_TRUE(built) << et::messages(d);
  auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c);
  EXPECT_EQ(ev::frame_of(*c->package(), std::int64_t{9}, d), 9);
  EXPECT_FALSE(ev::frame_of(*c->package(), "shots/a", FrameEdge::Start, 0, d));
  EXPECT_TRUE(ev::clips_within(*c->package(), 3).empty());
}

}  // namespace
