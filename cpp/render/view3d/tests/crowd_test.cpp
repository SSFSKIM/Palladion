// Which copies engine.crowd takes (FlatPictures), and what a frame is without them (scene::with_crowds).
#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <numbers>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/schema.h"
#include "palladion/render/view3d/crowd.h"

namespace palladion::render::view3d {
namespace {
namespace S = schema;
using U = std::uint32_t;
using Bytes = std::vector<std::uint8_t>;

struct Store {
  std::map<ir::Hash, Bytes> bytes;
  ir::Hash keep(const flatbuffers::FlatBufferBuilder& fb) {
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    const auto h = ir::blake3(b);
    bytes[h].assign(b.begin(), b.end());
    return h;
  }
  struct Sheet {
    std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, uv{0, 0, 1, 0, 1, 1, 0, 1}, normals;
    std::vector<float> colors;
    std::vector<U> at{0, 1, 2, 0, 2, 3};
  };
  ir::Hash mesh(const Sheet& s) {
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(S::CreateMeshDataDirect(fb, &s.p, s.normals.empty() ? nullptr : &s.normals, s.uv.empty() ? nullptr : &s.uv, &s.at, nullptr, s.colors.empty() ? nullptr : &s.colors));
    return keep(fb);
  }
  ir::Hash image(U w, U h, const std::function<double(double, double)>& alpha) {
    Bytes px;
    for (U y = 0; y < h; ++y)
      for (U x = 0; x < w; ++x) px.insert(px.end(), {200, 210, 220, std::uint8_t(std::lround(255 * alpha((x + .5) / w * 2 - 1, (y + .5) / h * 2 - 1)))});
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(S::CreateImageDataDirect(fb, w, h, &px));
    return keep(fb);
  }
  std::shared_ptr<const scene::FlatPicture> of(const scene::Draw3& d) const {
    return FlatPictures().of(d, [&](const ir::Hash& h) { return std::span<const std::uint8_t>(bytes.at(h)); });
  }
};
scene::SurfaceMap map(S::SurfaceMapKind kind, ir::Hash image, bool alpha) {
  scene::SurfaceMap m;
  m.kind = kind, m.image = image, m.alpha = alpha, m.to_image = {1, 0, 0, -1, 0, 1};
  return m;
}
scene::Draw3 copied(ir::Hash mesh, std::vector<scene::SurfaceMap> maps = {}) {
  scene::Draw3 d;
  d.mesh = mesh, d.maps = std::move(maps), d.translucent = true, d.double_sided = true;
  auto c = std::make_shared<scene::Copied>();
  auto w = std::make_shared<eval::RowWork>();
  c->places = w;
  d.copied = c;
  d.model = {scene::Pose{}};
  d.domain = S::RadiometricDomain::SceneReferred;
  return d;
}
double puff(double x, double y) {
  const double r = std::hypot(x, y);
  return r < 1 ? .5 * std::pow(std::cos(r * std::numbers::pi / 2), 2) : 0;
}
double disk(double x, double y) { return std::hypot(x, y) < .8 ? .9 : 0; }

TEST(FlatPictures, AParallelogramInAnyOrderOfItsCornersIsOne) {
  Store s;
  Store::Sheet leaning;
  leaning.p = {0, 0, 0, 2, 0, 1, 3, 1, 1.5, 1, 1, .5};
  for (const std::vector<U>& at : {std::vector<U>{0, 1, 2, 0, 2, 3}, {1, 2, 0, 3, 0, 2}, {2, 0, 1, 2, 3, 0}, {0, 1, 3, 1, 2, 3}}) {
    leaning.at = at;
    const auto f = s.of(copied(s.mesh(leaning)));
    ASSERT_TRUE(f);
    // Its corners, with their u and v, are the mesh's, each once, and it turns as its triangles do.
    int met = 0;
    for (int c = 0; c < 4; ++c)
      for (int v = 0; v < 4; ++v) {
        double off = 0;
        for (int k = 0; k < 3; ++k) off += std::abs(f->place[0][k] + (c & 1 ? f->place[1][k] : 0) + (c & 2 ? f->place[2][k] : 0) - leaning.p[std::size_t(3 * v + k)]);
        for (int k = 0; k < 2; ++k) off += std::abs(f->uv[0][0][k] + (c & 1 ? f->uv[0][1][k] : 0) + (c & 2 ? f->uv[0][2][k] : 0) - leaning.uv[std::size_t(2 * v + k)]);
        met += off < 1e-5;
      }
    EXPECT_EQ(met, 4);
    const auto &a = f->place[1], &b = f->place[2];
    EXPECT_GT(a[0] * b[1] - a[1] * b[0], 0);
    EXPECT_EQ(f->most, 1);
    EXPECT_EQ(f->soft, 0);
  }
}

TEST(FlatPictures, OtherMeshesStayWithTheViews) {
  Store s;
  const auto refused = [&](const char* what, const std::function<void(Store::Sheet&)>& change) {
    Store::Sheet m;
    change(m);
    EXPECT_FALSE(s.of(copied(s.mesh(m)))) << what;
  };
  refused("bent", [](auto& m) { m.p[11] = .01; });
  refused("no parallelogram", [](auto& m) { m.p[9] = -.9; });
  refused("one triangle", [](auto& m) { m.at.resize(3); });
  refused("folded back", [](auto& m) { m.at = {0, 1, 2, 0, 3, 2}; });
  refused("a picture that is drawn out of shape", [](auto& m) { m.uv[6] = .1; });
  refused("lit as if it were round", [](auto& m) { m.normals = {-.6, 0, .8, .6, 0, .8, .6, 0, .8, -.6, 0, .8}; });
  refused("with colours of its own", [](auto& m) { m.colors.assign(12, .5f); });
  Store::Sheet lit;
  lit.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
  EXPECT_TRUE(s.of(copied(s.mesh(lit))));
}

TEST(FlatPictures, AndWhatIsMoreThanAColourAndAGlow) {
  Store s;
  const auto mesh = s.mesh({}), image = s.image(32, 32, disk), other = s.image(32, 32, puff);
  using enum S::SurfaceMapKind;
  EXPECT_TRUE(s.of(copied(mesh, {map(Color, image, true)})));
  EXPECT_TRUE(s.of(copied(mesh, {map(Color, image, true), map(Emission, other, false)})));
  EXPECT_FALSE(s.of(copied(mesh, {map(Color, image, false)})));  // the views have the opacity of its colour alone
  EXPECT_FALSE(s.of(copied(mesh, {map(Color, image, true), map(Normal, other, false)})));
  auto opaque = copied(mesh), worn = copied(mesh, {map(Color, image, false)}), pane = copied(mesh), once = copied(mesh), lined = copied(mesh);
  opaque.translucent = worn.translucent = false, pane.glass = true, once.copied = nullptr, lined.lines.emplace();
  EXPECT_TRUE(s.of(opaque));
  EXPECT_TRUE(s.of(worn)) << "an opaque one shows nothing of its picture's opacity";
  EXPECT_TRUE(s.of(pane)) << "one that is never opaque is laid as one that fades";
  EXPECT_FALSE(s.of(once));
  EXPECT_FALSE(s.of(lined));
}

TEST(FlatPictures, HowFineAPictureIs) {
  Store s;
  const auto mesh = s.mesh({});
  using enum S::SurfaceMapKind;
  const auto facts = [&](ir::Hash image, std::optional<ir::Hash> glow = {}) {
    std::vector<scene::SurfaceMap> maps{map(Color, image, true)};
    if (glow) maps.push_back(map(Emission, *glow, false));
    return s.of(copied(mesh, maps));
  };
  const auto soft = s.image(64, 64, puff), large = s.image(256, 256, puff), sharp = s.image(64, 64, disk);
  EXPECT_NEAR(facts(soft)->most, .5, .01);
  EXPECT_GE(facts(soft)->soft, 4);
  EXPECT_NEAR(facts(large)->soft, 4 * facts(soft)->soft, 1e-3);  // the same picture of texels a fourth as large
  EXPECT_EQ(facts(sharp)->soft, 0);
  EXPECT_NEAR(facts(sharp)->most, .9, .01);
  EXPECT_EQ(facts(s.image(64, 64, [](double x, double) { return .5 + .2 * x; }))->soft, 0) << "it is cut off at its edges";
  EXPECT_EQ(facts(soft, sharp)->soft, 0) << "what it gives off is finer";
  EXPECT_GT(facts(soft, soft)->soft, 0);
  Store::Sheet part;
  part.uv = {0, 0, .5, 0, .5, 1, 0, 1};
  EXPECT_EQ(s.of(copied(s.mesh(part), {map(Color, soft, true)}))->soft, 0) << "a part of it is cut off";
}

TEST(Crowds, AreOutOfTheViewsAndInTheScene) {
  Store s;
  const auto mesh = s.mesh({});
  scene::DescriptionBuilder b;
  b.view({});
  auto one = copied(mesh), solid = copied(mesh), other = copied(mesh);
  solid.translucent = false;
  other.entity = 7;
  for (const auto& d : {one, solid, other}) b.draw3(d);
  const auto d = b.finish();
  EXPECT_FALSE(has_crowd(*d));
  EXPECT_FALSE(scene::with_crowds(*d, [](const auto&) { return nullptr; }));
  const auto count = [](const scene::FrameDescription& of, bool flat) {
    std::size_t n = 0;
    of.scene3->each_draw([&](U, const scene::Draw3& x) { n += bool(x.flat) == flat; });
    return n;
  };
  const auto some = scene::with_crowds(*d, [](const scene::Draw3& x) { return x.entity == 7 ? std::make_shared<const scene::FlatPicture>() : nullptr; });
  ASSERT_TRUE(some);
  EXPECT_TRUE(has_crowd(*some));
  EXPECT_EQ(count(*some, true), 1u);
  EXPECT_EQ(count(*some, false), 2u);
  EXPECT_EQ(count(*d, true), 0u) << "the frame that it was made from is as it was";
  EXPECT_NE(some->scene3->hash, d->scene3->hash);
  EXPECT_TRUE(std::ranges::any_of(some->scene3->runs, [](const auto& p) { return p.run->seen_through(); })) << "a view has the other one";
  const auto all = scene::with_crowds(*d, [](const scene::Draw3&) { return std::make_shared<const scene::FlatPicture>(); });
  ASSERT_TRUE(all);
  EXPECT_EQ(count(*all, true), 3u);
  EXPECT_FALSE(std::ranges::any_of(all->scene3->runs, [](const auto& p) { return p.run->seen_through(); }));
  std::size_t apart = 0;
  all->scene3->each_draw([&](U, const scene::Draw3& x) { apart += x.apart(); });
  EXPECT_EQ(apart, 2u) << "a view has those of an opaque one that are large";
}

}  // namespace
}  // namespace palladion::render::view3d
