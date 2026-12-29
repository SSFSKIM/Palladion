// A small film of copies that fly round on their own, by formulas of their row: each frame is the same bytes whoever draws
// it, and the same picture as of as many nodes that move alike.
#include <cmath>
#include <set>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "table_build.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::E;
using eval::test::constant;
using eval::test::expr;
using eval::test::Kind;
using P = schema::PropertyId;

constexpr std::uint32_t kRows = 48;
constexpr std::int64_t kFrames = 8;
#ifdef __APPLE__
constexpr bool kLit = false;  // panels, and a blurred frame from two views, are Vulkan's alone (source::Parts)
#else
constexpr bool kLit = true;
#endif

struct Film : eval::test::Rows {
  std::uint32_t block(std::uint32_t parent, std::array<double, 3> at, std::array<double, 3> half, S::ValueUnion color = constant({.6, .6, .6})) {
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
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::Scale, constant({half[0], half[1], half[2]}));
    base(n, P::BaseColor, std::move(color));
    return n;
  }
  // What the row `k` has now.
  std::vector<E> place(E k) {
    const E round = 2.4 * k + 5.0 * b.time(), far = 0.36 * sqrt(k + 1.0);
    return {far * cos(round), 0.7 * far * sin(round), 0.4 + 0.03 * k};
  }
  std::vector<E> turn(E k) {
    const E half = 0.5 * k + 3.0 * b.time();
    return {0.6 * sin(half), b.constant(0), 0.8 * sin(half), cos(half)};
  }
  E size(E k) { return 0.1 + 0.002 * k; }
  std::vector<E> tint(E k) { return {0.2 + 0.012 * k, b.constant(.5), 0.9 - 0.012 * k}; }
  static std::vector<std::uint32_t> ids(const std::vector<E>& v) {
    std::vector<std::uint32_t> out;
    for (const E e : v) out.push_back(e.id);
    return out;
  }
  /// The two things that are copied: a cube of the row's colour, and a pane beside the thing's origin that lets light by.
  void cube(std::uint32_t parent, std::vector<std::uint32_t> color) { block(parent, {0, 0, 0}, {1, 1, 1}, expr(std::move(color))); }
  void pane(std::uint32_t parent) {
    const auto g = group(parent);
    base(g, P::Translation, constant({.5, 0, 0}));
    base(block(g, {0, 0, .5}, {1.2, 1, .1}), P::Opacity, constant({.5}));
  }

  std::shared_ptr<const scene::OpenedScene> open(bool copies, bool field = false) {
    const auto eye = camera();
    base(eye, P::Translation, constant({-.3, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({2}));
    if (kLit) {
      const auto lamp = light(0, S::LightKind::Rectangle);
      auto& l = *pkg->composition->nodes[lamp]->kind.AsLight();
      l.width = 1, l.height = 1;
      base(lamp, P::Translation, constant({1, 1, 6})), base(lamp, P::Power, constant({150}));
    }
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    block(0, {0, 0, -.5}, {8, 6, .5});
    t().root = frames(kFrames);
    if (copies) {
      const auto rows = table(kRows);
      E k = b.param(0);
      if (field) {  // the same numbers through a field; no surface or shader asks for its texture
        const auto f = grid({eval::test::axis(2, 0, 64)});
        grid_column(f, "height", 1, eval::test::numbers({0, 64}));
        k = b.field(nullptr, reads(f, 0), std::array{k, b.constant(0)});
      }
      formula(rows, "place", place(k), Kind::Place), formula(rows, "turn", turn(k), Kind::Turn), formula(rows, "size", {size(k)}), formula(rows, "tint", tint(k), Kind::Light);
      std::vector<float> which;
      for (std::uint32_t i = 0; i < kRows; ++i) which.push_back(float(i % 2));
      constants(rows, "which", Kind::Whole, 1, which);
      S::CopiesT c;
      c.table = rows, c.place = 0, c.turn = 1, c.size = 2, c.which = 4;
      S::NodeKindUnion u;
      u.Set(std::move(c));
      const auto n = add(std::move(u), 0, "Copies");
      cube(n, ids({b.column(reads(rows, 3, 0)), b.column(reads(rows, 3, 1)), b.column(reads(rows, 3, 2))}));
      pane(n);
    } else {
      for (std::uint32_t i = 0; i < kRows; ++i) {
        const E k = b.constant(i);
        const auto n = group();
        base(n, P::Translation, expr(ids(place(k)))), base(n, P::Rotation, expr(ids(turn(k)))), base(n, P::Scale, expr(ids({size(k), size(k), size(k)})));
        i % 2 ? pane(n) : cube(n, ids(tint(k)));
      }
    }
    const auto built = eval::test::build(*this);  // the lamp with it
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

TEST(CopiesFrames, AFieldTheRowsAloneReadIsThereForTheLightToo) {
  auto options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::vector<ir::Hash> direct;
  for (const bool field : {false, true}) {
    const auto scene = Film().open(true, field);
    ASSERT_TRUE(scene);
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {3}, {160, 90, 2});
    ASSERT_EQ(made.failure, "");
    ASSERT_EQ(made.bytes.size(), 1u);
    if (!field) direct = made.bytes;
    else EXPECT_EQ(made.bytes, direct);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(CopiesFrames, TheSameBytesWhoeverDrawsAndThePictureOfAsManyNodes) {
  const auto field = Film().open(true), nodes = Film().open(false);
  ASSERT_TRUE(field && nodes);
  const auto of_field = std::make_shared<source::SceneWorkers>(field), of_nodes = std::make_shared<source::SceneWorkers>(nodes);
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < kFrames; ++f) all.push_back(f);
  using Pictures = std::vector<std::vector<std::uint8_t>>;
  const auto draw = [&](const char* how, const auto& workers, gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t steps, bool film,
                        std::vector<ir::Hash>& want, Pictures* pictures) {
    std::fprintf(stderr, "[copies] %s, %u steps%s\n", how, steps, film ? ", looked up in two views" : "");
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{640, 360, steps, "", threads, threads, film, {}};
    std::mutex m;
    if (pictures) {
      pictures->resize(frames.size());
      ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> bytes) {
        const std::lock_guard lock(m);
        if (at < pictures->size()) (*pictures)[at].assign(bytes.begin(), bytes.end());
      };
    }
    const auto made = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(made.failure, "") << how;
    EXPECT_TRUE(tk::noErrors(*dev));
    if (want.empty()) want = made.bytes;
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how << ", " << steps << (film ? " steps looked up in two views" : " steps");
  };
  for (const auto& [steps, film] : {std::pair{1u, false}, {8u, false}, {8u, true}}) {
    if (film && !kLit) continue;
    std::vector<ir::Hash> want, other;
    Pictures copied, single;
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", of_field, plain, all, 0, steps, film, want, &copied));
    if (IsSkipped()) return;
    EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.end()).size(), all.size());
    ASSERT_NO_FATAL_FAILURE(draw("one at a time", of_field, plain, all, 1, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("backwards", of_field, plain, {all.rbegin(), all.rend()}, 0, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("alone", of_field, plain, {5}, 0, steps, film, want, nullptr));
    gpu::DeviceOptions how = plain;
    how.budgets.derived = 64 << 10;  // nothing that is kept from one frame to the next
    ASSERT_NO_FATAL_FAILURE(draw("nothing kept", of_field, how, all, 0, steps, film, want, nullptr));
    how = plain, how.poison = true, how.poisonPattern = 0x7f7fffffu;
    ASSERT_NO_FATAL_FAILURE(draw("poisoned", of_field, how, all, 0, steps, film, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw("a node each", of_nodes, plain, all, 0, steps, film, other, &single));
    // Places are rounded apart, and what is sampled by an object's number is sampled otherwise: a few edges, never a side.
    for (std::size_t f = 0; f < all.size(); ++f) {
      ASSERT_EQ(copied[f].size(), single[f].size());
      std::size_t far = 0;
      double sum = 0;
      for (std::size_t i = 0; i < copied[f].size(); i += 4) {
        int most = 0;
        for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(copied[f][i + c]) - int(single[f][i + c]))), sum += std::abs(int(copied[f][i + c]) - int(single[f][i + c]));
        far += most > 12;
      }
      const double pixels = double(copied[f].size()) / 4;
      std::fprintf(stderr, "[copies] frame %zu: %.4f %% of the pixels are apart, %.4f of 255 in the mean\n", f, 100 * double(far) / pixels, sum / 3 / pixels);
      EXPECT_LT(double(far) / pixels, .002) << "frame " << f << ", " << steps << " steps";
      // Not the same bytes: soft shadows are asked for with a chance of their own, and a node that moves is drawn from two
      // moments of the shutter where copies are described at every step. On an L4 .20 sharp and .24 blurred.
      EXPECT_LT(sum / 3 / pixels, .3) << "frame " << f << ", " << steps << " steps";
    }
  }
}

}  // namespace
}  // namespace palladion::render::sky::test
