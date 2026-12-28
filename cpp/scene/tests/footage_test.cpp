// Footage in a frame's description (package.fbs Footage): the picture a frame shows is its opening's, whatever the shutter's
// step; a generated clip keeps its slot's clock and lets the rest of the film stand still. And a picture that is a file.
#include <algorithm>
#include <cmath>

#include "corpus.h"
#include "palladion/ir/footage.h"
#include "palladion/ir/picture_file.h"

namespace palladion::scene::test {
namespace {

constexpr eval::Shutter kEight{8, 180};

/// What frame `f`'s first picture-painted draw shows at each step.
std::vector<Hash> pictures(const std::shared_ptr<const OpenedScene>& o, std::int64_t f, const eval::Shutter& shutter) {
  Worker w(o);
  ir::Diagnostics d;
  const auto frame = w.describe(f, shutter, d);
  EXPECT_TRUE(frame) << messages(d);
  std::vector<Hash> out;
  if (frame)
    for (const auto& step : frame->overlay)
      for (const Draw2* p : step->draws)
        if (p->picture) out.push_back(p->picture->image);
  return out;
}

ir::FootageClip clip_of(const Built& b, std::uint32_t node) {
  const auto& pkg = *b.container->package();
  return *ir::footage_of(pkg, *pkg.composition()->nodes()->Get(node)->kind_as_Footage());
}

TEST(SceneFootage, AFrameShowsThePictureOfItsOpening) {
  // 60 frames a second and a file of 30: its picture turns over in the middle of every second frame's shutter, and the
  // square it lies on moves through it.
  Package s(60, 1);
  Spans span{s, {}};
  const auto n = s.path(0, unit_square());
  styled(s, n);
  const auto video = s.footage();
  s.paint_with(n, true, s.video_paint(video), S::PaintUnit::Box);
  s.base(video, P::SampleTime, expr({(s.b.time() + 1.0).id}));
  s.tween(n, P::Translation, span(0, 12), constant({0, 0, 0}), constant({4, 0, 0}));
  span.finish(12);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("footage", *b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  const ir::FootageClip clip = clip_of(*b, video);
  for (std::int64_t f = 0; f < 12; ++f) {
    const std::vector<Hash> all = pictures(o, f, kEight);
    ASSERT_FALSE(all.empty());
    for (const Hash& h : all) EXPECT_EQ(clip.frame_of(h), 30 + f / 2) << "frame " << f;
    EXPECT_EQ(pictures(o, f, {}).front(), all.front()) << f;
  }
}

TEST(ScenePictureFile, AFrameIsNamedByTheFileItsPartAndWhoReadsIt) {
  const auto made = [](std::uint8_t blob, std::uint32_t wide) {
    Package s(24);
    Spans span{s, {}};
    const auto n = s.path(0, unit_square());
    styled(s, n);
    for (int k = 0; k < 3; ++k) s.blob("picture");
    s.paint_with(n, true, s.image_paint(eval::test::image_file(wide, 2, blob, true)), S::PaintUnit::Box);
    span.finish(2);
    return build(s);
  };
  const auto one = made(1, 4), other = made(2, 4), part = made(1, 3);
  ASSERT_TRUE(one && other && part);
  expect_same("a picture that is a file", *one);
  ir::Diagnostics d;
  const auto named = [&](const Built& b) {
    const auto o = OpenedScene::open(b.file, d);
    Worker w(o);
    const auto frame = w.describe(0, {}, d);
    EXPECT_TRUE(frame) << messages(d);
    return std::pair(frame, o);
  };
  const auto [frame, scene] = named(*one);
  ASSERT_TRUE(frame);
  EXPECT_NE(frame->digest, named(*other).first->digest);
  EXPECT_NE(frame->digest, named(*part).first->digest);
  const Draw2& draw = *frame->overlay[0]->draws[0];
  ASSERT_TRUE(draw.picture);
  const auto resource = std::ranges::find_if(one->container->resources, [&](const auto& r) { return ir::picture_file_name(r.hash) == draw.picture->image; });
  ASSERT_NE(resource, one->container->resources.end());
  EXPECT_TRUE(scene->evaluator().resource(draw.picture->image));
  // Another reader is another picture, by which the draw and with it the frame are named.
  Draw2 again = draw;
  auto use = std::make_shared<PictureUse>(*draw.picture);
  use->image = ir::picture_file_name(resource->hash, ir::kPictureReader + 1);
  again.picture = use;
  EXPECT_NE(draw2_hash(again), draw2_hash(draw));
}

TEST(SceneFootage, ATurnedFilesPictureIsAsLargeAsItIsUpright) {
  Package s(60, 1);
  const auto n = s.path(0, unit_square());
  styled(s, n);
  const auto video = s.footage(0, [](S::FootageT& f) { f.file->turned = 1; });  // 64 x 36 as it lies in the file
  s.paint_with(n, true, s.video_paint(video), S::PaintUnit::Box);
  s.base(video, P::SampleTime, expr({s.b.time().id}));
  s.fixed(eval::kFlicksPerSecond);
  const auto b = build(s);
  ASSERT_TRUE(b);
  const ir::FootageClip clip = clip_of(*b, video);
  EXPECT_EQ(clip.width(), 36u);
  EXPECT_EQ(clip.height(), 64u);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  const auto frame = Worker(o).describe(0, {}, d);
  ASSERT_TRUE(frame) << messages(d);
  const PictureUse& p = *frame->overlay[0]->draws[0]->picture;
  EXPECT_NEAR(std::abs(p.place[0]) * 36, 2, 1e-6);  // over a square of 2 units
  EXPECT_NEAR(std::abs(p.place[3]) * 64, 2, 1e-6);
}

TEST(SceneFootage, ATimeThatStopsInsideAShutterLeavesNoOldPicture) {
  // 60 frames a second and a file of 30, whose time stops at 1.22 s, inside frame 73's shutter: that frame opens on picture
  // 36 and those after it on 37. Beside it, the blurred picture of a square it lies on.
  Package s(60, 1);
  Spans span{s, {}};
  const auto n = s.path(0, unit_square());
  styled(s, n);
  const auto video = s.footage();
  s.paint_with(n, true, s.video_paint(video), S::PaintUnit::Box);
  s.base(video, P::SampleTime, expr({min(s.b.time(), s.b.constant(1.22)).id}));
  const auto shadow = s.path(0, unit_square());
  styled(s, shadow);
  s.paint_with(shadow, true, s.soft_picture(n, {.1, .1}), S::PaintUnit::User);
  s.tween(n, P::Translation, span(0, 10), constant({0, 0, 0}), constant({1, 0, 0}));
  span.finish(90);
  const auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  const ir::FootageClip clip = clip_of(*b, video);
  Worker w(o);
  for (std::int64_t f = 70; f < 80; ++f) {
    const auto after = w.describe(f, kEight, d), alone = Worker(o).describe(f, kEight, d);
    ASSERT_TRUE(after && alone) << messages(d);
    EXPECT_EQ(after->digest, alone->digest) << "frame " << f;
    for (const Hash& h : pictures(o, f, kEight))
      if (const auto k = clip.frame_of(h)) EXPECT_EQ(*k, std::min<std::int64_t>(f / 2, 37)) << f;  // not the blurred one's
  }
}

TEST(SceneFootage, AGeneratedClipKeepsItsSlotsClock) {
  Package s(60, 1);
  Spans span{s, {}};
  const auto n = s.path(0, unit_square());
  styled(s, n);
  const auto slot = span(6, 10);
  const auto video = s.footage(0, [&](S::FootageT& f) {
    auto g = std::make_unique<S::GeneratedClipT>();
    g->key = "clip", g->interval = slot, g->duration = 10 * eval::kFlicksPerSecond / 60;
    f.file->frames = 5;
    g->file = std::move(f.file), f.clip = 0;
    s.pkg->blobs.back()->role = "generated-video";
    s.pkg->composition->generated.push_back(std::move(g));
  });
  s.paint_with(n, true, s.video_paint(video));
  span.finish(40);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("a clip in its slot", *b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  const ir::FootageClip clip = clip_of(*b, video);
  for (std::int64_t f = 0; f < 40; ++f)
    EXPECT_EQ(clip.frame_of(pictures(o, f, kEight).front()), std::clamp<std::int64_t>((f - 6) / 2, 0, 4)) << "frame " << f;
  // Outside its slot nothing moves, and the frames are known to be one without describing them.
  EXPECT_TRUE(o->holds_between(0, 5, kEight));
  EXPECT_TRUE(o->holds_between(17, 39, kEight));
  EXPECT_FALSE(o->holds_between(6, 9, kEight));
}

}  // namespace
}  // namespace palladion::scene::test
