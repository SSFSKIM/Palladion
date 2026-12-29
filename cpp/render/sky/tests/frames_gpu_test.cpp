// A small film with a sun, a sky and a fill through the frame loop: each frame is the same bytes whoever draws it, and its
// key views are lit once.
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"
#include "surfaces_here.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
using namespace std::chrono_literals;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;

/// Rests, then the camera goes along while a box slides for a while, then rests: 60 frames.
struct Film : eval::test::Package {
  std::uint32_t block(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color, double opacity = 1) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const std::vector<std::uint32_t> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::Scale, constant({half[0], half[1], half[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    if (opacity < 1) base(n, P::Opacity, constant({opacity}));
    return n;
  }
  /// What goes on in the middle: a box slides; a half space goes through a box that stays, or aslant; or a box shrinks as
  /// the one that it goes through does.
  enum class Middle : std::uint8_t { Slides, IsCut, IsCutAslant, Shrinks };
  std::shared_ptr<const scene::OpenedScene> open(Middle middle = Middle::Slides, int lasts = 18) {
    const auto eye = camera();
    base(eye, P::Translation, constant({-1, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({2}));
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    block({0, 0, -.5}, {8, 6, .5}, {.7, .7, .7});
    block({0, 2, 1}, {6, .2, 1}, {.5, .6, .7});
    block({2, .6, .6}, {.4, .5, .6}, {.3, .5, .8}, .5);
    const bool shrinks = middle == Middle::Shrinks;
    const auto mover = block({shrinks ? -1.05 : -1, .4, .7}, {shrinks ? .55 : .6, .6, .7}, {.8, .4, .2});
    const auto pan = frames(40), slide = frames(lasts), end = frames(60);
    t().root = par({end, seq({frames(10), pan}), seq({frames(22), slide})});
    tween(eye, P::Translation, pan, constant({-1, 0, 9}), constant({1.5, .3, 8.5}));
    if (middle == Middle::Slides) {
      tween(mover, P::Translation, slide, constant({-1, .4, .7}), constant({.6, .2, .7}));
    } else if (middle != Middle::Shrinks) {  // from x = -0.5 to -1.3
      auto& solid = *pkg->composition->nodes[mover];
      solid.kind.AsSurface()->double_sided = false, solid.kind.AsSurface()->body = true;
      S::NodeKindUnion k;
      k.Set(S::CutterT{});
      const auto cutter = add(std::move(k), 0, "HalfSpace");
      base(cutter, P::Translation, constant({-.5, 0, 0}));
      if (middle == Middle::IsCut) base(cutter, P::Rotation, constant({.5, .5, .5, .5}));  // its z along x
      else base(cutter, P::Rotation, constant({.3, .3, .640312, .640312}));
      tween(cutter, P::Translation, slide, constant({-.5, 0, 0}), constant({-1.3, 0, 0}));
      pkg->composition->nodes[mover]->cut_by = {cutter};
    } else {
      pkg->composition->nodes[mover]->kind.AsSurface()->double_sided = false;
      tween(mover, P::Translation, slide, constant({-1.05, .4, .7}), constant({-1.45, .4, .7}));
      tween(mover, P::Scale, slide, constant({.55, .6, .7}), constant({.15, .6, .7}));
    }
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};
std::vector<std::int64_t> run_of(std::int64_t first, std::int64_t end) {
  std::vector<std::int64_t> out;
  for (; first < end; ++first) out.push_back(first);
  return out;
}

TEST(SkyFrames, TheSameBytesWhoeverDraws) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const auto all = run_of(0, 60);
  std::vector<ir::Hash> want;
  bool film = false, lit = false;  // whether the light from all round is drawn here
  const auto draw = [&](gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t window, FramesMade& out) {
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    lit = view3d::test::surfaces_refusal(*dev).empty();
    out = make_frames(*dev, workers, frames, {640, 360, film ? 8u : 1u, "", threads, window, film, {}});
    ASSERT_EQ(out.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
  };
  const auto same = [&](const char* how, const std::vector<std::int64_t>& frames, const FramesMade& made) {
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how;
    std::printf("[sky] %-24s %zu frames, %u key views lit\n", how, frames.size(), made.key_lights);
  };
  const gpu::DeviceOptions plain = tk::options();
  FramesMade made;
  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 0, 0, made));
  if (IsSkipped()) return;
  want = made.bytes;
  EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.begin() + 10).size(), 1u) << "a rest is one picture";
  EXPECT_EQ(std::set<ir::Hash>(want.begin() + 51, want.end()).size(), 1u) << "a rest is one picture";
  std::set<ir::Hash> keys;
  scene::Worker w(scene);
  for (const std::int64_t f : all) {
    ir::Diagnostics d;
    const auto desc = w.describe(f, {}, d);
    ASSERT_TRUE(desc && desc->around);
    for (const auto& k : desc->around->keys) keys.insert(k.seen->digest);
  }
  // Not for every frame that reads it: again only where the room it had was too small, or nobody was known to want it yet.
  EXPECT_LE(made.key_lights, 3 * keys.size());
  same("in order", all, made);

  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 1, 1, made));
  same("one thread, one at a time", all, made);
  std::vector<std::int64_t> back(all.rbegin(), all.rend());
  ASSERT_NO_FATAL_FAILURE(draw(plain, back, 0, 0, made));
  same("backwards", back, made);
  ASSERT_NO_FATAL_FAILURE(draw(plain, run_of(17, 43), 0, 0, made));
  same("a shard", run_of(17, 43), made);
  for (const std::int64_t f : {15, 23, 39}) {
    ASSERT_NO_FATAL_FAILURE(draw(plain, {f}, 0, 0, made));
    same("alone", {f}, made);
  }
  gpu::DeviceOptions small = plain;
  small.budgets.derived = 24ull << 20;  // no room for the light of two key views
  ASSERT_NO_FATAL_FAILURE(draw(small, all, 0, 0, made));
  same("nothing kept for long", all, made);
  if (lit) EXPECT_GT(made.key_lights, keys.size()) << "none was put away";
  // Whatever its memory held before.
  gpu::DeviceOptions poisoned = plain;
  poisoned.poison = true, poisoned.poisonPattern = 0x7f7fffffu;
  ASSERT_NO_FATAL_FAILURE(draw(poisoned, all, 0, 0, made));
  same("poisoned", all, made);
  // And blurred, where a frame that moves is two views of its own, over the same key views.
  film = true;
  const std::vector<ir::Hash> sharp = want;
  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 0, 0, made));
  want = made.bytes;
  EXPECT_NE(want[25], sharp[25]) << "nothing is blurred";
  EXPECT_EQ(want[55], sharp[55]) << "a rest is another picture";
  ASSERT_NO_FATAL_FAILURE(draw(plain, back, 1, 1, made));
  same("blurred, backwards, one thread", back, made);
  ASSERT_NO_FATAL_FAILURE(draw(poisoned, run_of(17, 43), 0, 0, made));
  same("blurred, a shard, poisoned", run_of(17, 43), made);
}

// Lit from all round, blurred over the shutter, and seen through a pane: nothing of it is what lay in memory that nobody wrote.
TEST(SkyFrames, ShowNothingThatNobodyWrote) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  const auto workers = std::make_shared<source::SceneWorkers>(scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  const gpu::Fills fills;
  PLD_GPU_OPEN(dev, fills.on(options));
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "slots are filled on Vulkan alone";
  for (const bool film : {true, false}) {
    const gpu::FillsJudged j = judge_frames(fills, *dev, workers, {25, 30}, {.width = 320, .height = 180, .steps = film ? 8u : 1u, .film = film});
    EXPECT_EQ(j.text(), "") << (film ? "blurred" : "sharp");
    std::printf("[sky] %s, %zu slots filled three ways\n", film ? "blurred" : "sharp", j.slots);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A half space goes through a box, seen by a camera that goes along, under a casting sun, a sky and a fill: the same bytes
// whoever draws a frame, and the picture is the one of a box that shrinks, sharp and blurred.
TEST(SkyFrames, ACutterThatSweepsIsDrawnAndLitAsWhatItLeaves) {
  const auto cut = Film().open(Film::Middle::IsCut), shrinks = Film().open(Film::Middle::Shrinks);
  ASSERT_TRUE(cut && shrinks);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  constexpr std::uint32_t kWide = 640, kHigh = 360;
  const std::vector<std::int64_t> some{3, 15, 25, 30, 36, 45, 58};
  for (const bool film : {false, true}) {
    std::vector<ir::Hash> want;
    std::vector<std::vector<std::uint8_t>> pictures[2];
    const auto draw = [&](const auto& scene, const std::vector<std::int64_t>& frames, std::vector<std::vector<std::uint8_t>>* to, FramesMade& out) {
      PLD_GPU_OPEN(dev, options);
      if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
      if (to) to->resize(frames.size());
      FramesAsk ask{kWide, kHigh, film ? 8u : 1u, "", 0, 0, film, {}};
      if (to) ask.deliver = [to](std::uint32_t at, std::span<const std::uint8_t> b) { (*to)[at].assign(b.begin(), b.end()); };
      out = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), frames, ask);
      ASSERT_EQ(out.failure, "");
      EXPECT_TRUE(tk::noErrors(*dev));
    };
    FramesMade made;
    ASSERT_NO_FATAL_FAILURE(draw(cut, run_of(0, 60), nullptr, made));
    if (IsSkipped()) return;
    want = made.bytes;
    EXPECT_EQ(std::set<ir::Hash>(want.begin() + 51, want.end()).size(), 1u) << "a rest is one picture";
    for (const std::int64_t f : {15, 25, 39}) {
      ASSERT_NO_FATAL_FAILURE(draw(cut, {f}, nullptr, made));
      EXPECT_EQ(made.bytes[0], want[std::size_t(f)]) << "alone, " << f;
    }
    std::vector<std::int64_t> back = run_of(17, 43);
    std::ranges::reverse(back);
    ASSERT_NO_FATAL_FAILURE(draw(cut, back, nullptr, made));
    for (std::size_t k = 0; k < back.size(); ++k) EXPECT_EQ(made.bytes[k], want[std::size_t(back[k])]) << "backwards, " << back[k];
    ASSERT_NO_FATAL_FAILURE(draw(cut, some, &pictures[0], made));
    ASSERT_NO_FATAL_FAILURE(draw(shrinks, some, &pictures[1], made));
    for (std::size_t k = 0; k < some.size(); ++k) {
      const auto &a = pictures[0][k], &b = pictures[1][k];
      ASSERT_EQ(a.size(), b.size());
      std::size_t off = 0, far = 0;
      double sum = 0;
      for (std::size_t i = 0; i < a.size(); i += 4) {
        int d = 0;
        for (std::size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a[i + c]) - int(b[i + c])));
        off += d > 3, far += d > 12, sum += d;
      }
      std::printf("[sky] cut and shrunk, %s, frame %lld: %.3f codes apart, %zu pixels by over 3, %zu by over 12\n", film ? "blurred" : "sharp", (long long)some[k], sum / (kWide * kHigh), off, far);
      // Both are sent the same light: by a last bit of where a ray meets them its places are others, up to .46 codes in the mean.
      EXPECT_LT(sum / (kWide * kHigh), .6);
      EXPECT_LT(far, kWide * kHigh / 2000);
      if (const char* to = std::getenv("PLD_CUTS_PICTURES"))
        for (int which = 0; which < 2; ++which) {
          std::ofstream f(std::string(to) + "/sky-" + (film ? "blurred-" : "sharp-") + std::to_string(some[k]) + (which ? "-want" : "") + ".ppm", std::ios::binary);
          f << "P6\n" << kWide << " " << kHigh << "\n255\n";
          for (std::size_t i = 0; i < pictures[which][k].size(); i += 4) f.write(reinterpret_cast<const char*>(&pictures[which][k][i]), 3);
        }
    }
  }
}

// Each moment has a cut face of its own, as large as what is left there: also where the picture's own is another than its key
// views' (Around::keys), and where it goes far while the shutter is open.
TEST(SkyFrames, ACutFaceIsAnotherAtEachMoment) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  constexpr std::uint32_t kWide = 640, kHigh = 360;
  const auto draw = [&](const auto& scene, const std::vector<std::int64_t>& frames, bool film, std::vector<std::vector<std::uint8_t>>& to, FramesMade& out) {
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    to.assign(frames.size(), {});
    FramesAsk ask{kWide, kHigh, film ? 8u : 1u, "", 0, 0, film, {}};
    ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> b) { to[at].assign(b.begin(), b.end()); };
    out = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), frames, ask);
    ASSERT_EQ(out.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
  };
  FramesMade made;
  std::vector<std::vector<std::uint8_t>> a, b;
  const auto aslant = Film().open(Film::Middle::IsCutAslant);
  ASSERT_TRUE(aslant);
  ASSERT_NO_FATAL_FAILURE(draw(aslant, run_of(17, 43), false, a, made));
  if (IsSkipped()) return;
  const auto want = made.bytes;
  for (const std::int64_t f : {25, 33}) {
    ASSERT_NO_FATAL_FAILURE(draw(aslant, {f}, false, a, made));
    EXPECT_EQ(made.bytes[0], want[std::size_t(f - 17)]) << "alone, " << f;
  }
  const auto cut = Film().open(Film::Middle::IsCut, 2), shrinks = Film().open(Film::Middle::Shrinks, 2);
  ASSERT_TRUE(cut && shrinks);
  ASSERT_NO_FATAL_FAILURE(draw(cut, {22, 23}, true, a, made));
  ASSERT_NO_FATAL_FAILURE(draw(shrinks, {22, 23}, true, b, made));
  for (std::size_t k = 0; k < a.size(); ++k) {
    std::size_t far = 0;
    double sum = 0;
    for (std::size_t i = 0; i < a[k].size(); i += 4) {
      int d = 0;
      for (std::size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a[k][i + c]) - int(b[k][i + c])));
      far += d > 24, sum += d;
    }
    std::printf("[sky] a fast cut and a fast shrinking, frame %zu: %.3f codes apart, %zu pixels by over 24\n", 22 + k, sum / (kWide * kHigh), far);
    EXPECT_LT(sum / (kWide * kHigh), .6);  // as above
    EXPECT_LT(far, kWide * kHigh / 2000);
    if (const char* to = std::getenv("PLD_CUTS_PICTURES"))
      for (const auto* of : {&a[k], &b[k]}) {
        std::ofstream f(std::string(to) + "/sky-fast-" + std::to_string(22 + k) + (of == &a[k] ? "" : "-want") + ".ppm", std::ios::binary);
        f << "P6\n" << kWide << " " << kHigh << "\n255\n";
        for (std::size_t i = 0; i < of->size(); i += 4) f.write(reinterpret_cast<const char*>(&(*of)[i]), 3);
      }
  }
}

// A frame may be submitted before the verdict on a key view that it reads and another frame lights (Config::standsAfter).
// Here a box slides, each frame is drawn twice in a row, and the first of every other pair gives what it lights too little
// room. That verdict is held back until a later frame has gone ahead, so the GPU draws one from a key view that is then
// thrown away. It is drawn again, and all are the bytes of a run that waited for each verdict.
TEST(SkyFrames, AheadOfAWrongGuessTheSameBytes) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  const auto small = [](std::uint32_t pos) { return pos % 4 == 2; };
  std::vector<std::int64_t> frames;
  for (const std::int64_t f : run_of(23, 37)) frames.insert(frames.end(), {f, f});
  std::vector<ir::Hash> want;
  for (const bool ahead : {false, true}) {
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{192, 108};
    std::mutex m;
    std::condition_variable more;
    std::map<loop::AttemptId, std::uint32_t> drawn;  // attempts whose frame's own unit was submitted, with their positions
    ask.engine = [&](loop::EngineOptions& o) {
      o.startSmall = small;
      o.core.standsAfter = o.core.standsAfterOverflow = ahead ? 0 : ~0u;
      o.onSubmitted = [&](gpu::Serial, const std::vector<loop::SubmittedSegment>& segments) {
        const std::lock_guard l(m);
        for (const auto& s : segments)
          if (!s.producer) drawn.emplace(s.att, s.pos);
        more.notify_all();
      };
      if (ahead)
        o.onReject = [&](std::uint32_t pos) {  // no longer than a frame could take: it may wait for something else
          std::unique_lock l(m);
          more.wait_for(l, 100ms, [&] { return std::ranges::any_of(drawn, [&](const auto& d) { return d.second > pos; }); });
        };
    };
    const FramesMade made = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(made.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
    // Not those that had to be drawn again for their own pools anyway.
    const auto twice = std::ranges::count_if(made.lost, [&](loop::AttemptId id) { return drawn.contains(id) && !small(drawn.at(id)); });
    std::printf("[sky] %s: %llu drawn again for their own pools, %zu lost with what they read, %td of them drawn by then\n",
                ahead ? "ahead" : "waiting", (unsigned long long)made.retries, made.lost.size(), twice);
    if (ahead) EXPECT_GE(twice, 1);
    if (want.empty()) want = made.bytes;
    EXPECT_EQ(made.bytes, want);
  }
}

/// Two small scenes as authors write them, that a camera sees from above and one side: a finely cut saddle under a fill, or
/// a ball on a floor under a sky and a fill. Or a ball alone under a sky that casts no shadows, with a faint panel or without.
struct Still : eval::test::Package {
  using V = std::array<double, 3>;
  static constexpr V kEye{4.96, -5.76, 3.36};
  /// As the camera sees it, which looks along -z here.
  static V seen(V p) {
    const double flat = std::hypot(kEye[0], kEye[1]), far = std::hypot(flat, kEye[2]);
    const V right{-kEye[1] / flat, kEye[0] / flat, 0}, back{kEye[0] / far, kEye[1] / far, kEye[2] / far};
    const V up{back[1] * right[2] - back[2] * right[1], back[2] * right[0] - back[0] * right[2], back[0] * right[1] - back[1] * right[0]};
    const auto along = [&](const V& a) { return p[0] * a[0] + p[1] * a[1] + p[2] * a[2]; };
    return {along(right), along(up), along(back)};
  }
  template <class At>
  std::uint32_t sheet(std::uint32_t wide, std::uint32_t high, At at, V color) {
    std::vector<double> p;
    std::vector<std::uint32_t> t;
    for (std::uint32_t j = 0; j <= high; ++j)
      for (std::uint32_t i = 0; i <= wide; ++i)
        for (const double x : seen(at(double(i) / wide, double(j) / high))) p.push_back(x);
    for (std::uint32_t j = 0; j < high; ++j)
      for (std::uint32_t i = 0; i < wide; ++i) {
        const std::uint32_t a = j * (wide + 1) + i, b = a + wide + 1;
        t.insert(t.end(), {a, a + 1, b, b, a + 1, b + 1});
      }
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> open(bool saddle) {
    looks();
    base(light(0, S::LightKind::Fill), P::Illuminance, constant({.3}));
    const auto across = [](double x) { return 3 * x - 1.5; };
    if (saddle) {
      sheet(96, 96, [&](double u, double v) { return V{across(u), across(v), (across(u) * across(u) - across(v) * across(v)) / 2}; }, {.9, .1, .1});
    } else {
      const auto sky = light(0, S::LightKind::Sky);
      base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::Illuminance, constant({1}));
      sheet(1, 1, [](double u, double v) { return V{10 * u - 5, 10 * v - 5, 0}; }, {.7, .7, .7});
      ball(-1.6);
    }
    return built();
  }
  /// A matte ball and a polished one in a sky that casts nothing, and a strip that goes by over them; `panel`: under a lamp of a size too, which is as
  /// good as out.
  std::shared_ptr<const scene::OpenedScene> open_sky(bool panel) {
    looks();
    const auto sky = light(0, S::LightKind::Sky);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({1, .8, .5})), base(sky, P::GroundColor, constant({.1, .2, .1}));
    pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = false;
    if (panel) {
      const auto lamp = light(0, S::LightKind::Rectangle);
      auto& of = *pkg->composition->nodes[lamp]->kind.AsLight();
      of.width = of.height = 1, of.casts_shadows = true;
      base(lamp, P::Power, constant({1e-4})), base(lamp, P::Translation, constant({0, 0, 30}));
    }
    ball(-1.2);
    const auto polished = ball(1.2);
    base(polished, P::Metalness, constant({1})), base(polished, P::Roughness, constant({.2}));
    const auto strip = sheet(1, 1, [](double u, double v) { return V{u - 2, 0, 2.7 + .2 * v}; }, {.8, .8, .8});
    const auto goes = frames(2);
    tween(strip, P::Translation, goes, constant({0, 0, 0}), constant({1, 0, 0}));
    return built(goes);
  }

 private:
  void looks() {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, std::hypot(kEye[0], kEye[1], kEye[2])}));
    base(eye, P::ExposureEv100, constant({0}));
  }
  std::uint32_t ball(double x) {
    return sheet(48, 24, [=](double u, double v) { return V{std::sin(M_PI * v) * std::cos(2 * M_PI * u) + x, std::sin(M_PI * v) * std::sin(2 * M_PI * u), 1 - std::cos(M_PI * v)}; }, {.3, .5, .8});
  }
  std::shared_ptr<const scene::OpenedScene> built(std::optional<std::uint32_t> root = {}) {
    t().root = root ? *root : frames(2);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};
// Where a surface of the frame finds nothing of itself in a key view it asks for itself, in passes that run nowhere else;
// on a processor's driver a texture that one of them forgot to name ends the program.
TEST(SkyFrames, SmallScenesAreDrawnFromAnyPlace) {
  for (const bool saddle : {true, false}) {
    const auto scene = Still().open(saddle);
    ASSERT_TRUE(scene);
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    std::uint32_t lit = 0;
    const FramesMade made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, {320, 180, 1, "", 0, 0, false, [&](std::uint32_t, std::span<const std::uint8_t> b) {
      for (std::size_t i = 0; i + 3 < b.size(); i += 4) lit += b[i] + b[i + 1] + b[i + 2] > 60;
    }});
    EXPECT_EQ(made.failure, "");
    EXPECT_GT(lit, 320u * 180 / 20) << (saddle ? "the saddle" : "the ball and its floor") << " is not in the picture";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
}

// A sky that casts no shadows but has a horizon and a ground of their own is one light, matte and mirrored, in a still, beside a lamp that is drawn
// another way, and in a film, whose two views are always lit by engine.lit3d.
TEST(SkyFrames, ASkyThatNothingDarkensIsTheSameInAStillAndInAFilm) {
  constexpr std::uint32_t kWide = 320, kHigh = 180;
  std::vector<std::uint8_t> still, pictures[2];
  for (const int way : {0, 1, 2}) {
    const auto scene = Still().open_sky(way == 1);
    ASSERT_TRUE(scene);
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    auto& to = way ? pictures[way - 1] : still;
    const FramesMade made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, {kWide, kHigh, way == 2 ? 16u : 1u, "", 0, 0, way == 2,
                                        [&](std::uint32_t, std::span<const std::uint8_t> b) { to.assign(b.begin(), b.end()); }, 0.f});
    ASSERT_EQ(made.failure, "");
    EXPECT_EQ(made.key_lights, 0u);
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  // Under the strip, and off the edges, which a film's shutter looks up between pixels.
  constexpr std::uint32_t kUnder = 48;
  const auto at = [&](const std::vector<std::uint8_t>& p, std::uint32_t x, std::uint32_t y, std::uint32_t c) { return int(p[(y * kWide + x) * 4 + c]); };
  for (const int way : {0, 1}) {
    ASSERT_EQ(pictures[way].size(), still.size());
    int worst = 0, low = 255, high = 0;
    std::uint32_t looked = 0, above = 0;
    for (std::uint32_t y = 1; y + 1 < kHigh; ++y)
      for (std::uint32_t x = 1; x + 1 < kWide; ++x)
        for (std::uint32_t c = 0; c < 3; ++c) {
          const int here = at(still, x, y, c), off = std::abs(here - at(pictures[way], x, y, c));
          if (y < kUnder) {
            above += off > 8;
            continue;
          }
          bool edge = here <= 8;
          for (const auto [i, j] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) edge = edge || std::abs(at(still, x + i, y + j, c) - here) > 12;
          if (edge) continue;
          ++looked, worst = std::max(worst, off);
          if (c == 2) low = std::min(low, here), high = std::max(high, here);
        }
    std::printf("[sky] %s: at most %d codes at %u places, blue from %d to %d; %u changed over them\n", way ? "a film" : "beside a panel", worst, looked, low, high, above);
    EXPECT_LE(worst, 2) << (way ? "a film" : "beside a panel");
    EXPECT_GT(looked, kWide * kHigh / 8);
    EXPECT_GT(high, low + 40) << "it is the same on all sides";
    EXPECT_EQ(above > 0, way == 1) << "the strip";
  }
}

// Where nothing moves while the shutter is open, no shutter is seen: a casting sun, a sky and a fill, and a pane.
TEST(SkyFrames, WhatHoldsStillIsOnePictureWhateverTheShutter) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::vector<ir::Hash> sharp;
  const FramesAsk small{.width = 320, .height = 180};
  FramesAsk plain = small, film = small;
  plain.steps = 4, film.steps = 8, film.film = true, film.angle = 90;
  using Shutter = std::pair<const char*, const FramesAsk*>;
  for (const auto& [how, its] : {Shutter{"no shutter", &small}, Shutter{"4 plain steps", &plain}, Shutter{"90 degrees, two views", &film}}) {
    const FramesMade made = make_frames(*dev, workers, {3, 25, 57}, *its);  // two rests, and a frame of the slide and the pan
    ASSERT_EQ(made.failure, "") << how;
    if (sharp.empty()) sharp = made.bytes;
    EXPECT_EQ(made.bytes[0], sharp[0]) << how;
    EXPECT_EQ(made.bytes[2], sharp[2]) << how;
    EXPECT_EQ(made.bytes[1] == sharp[1], its == &small) << how;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sky::test
