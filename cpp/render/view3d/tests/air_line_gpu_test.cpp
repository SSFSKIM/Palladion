// The air along a line through an open lens (air.slang, AirLine) on a GPU. Such a line is one of sight of a camera that stands in
// that point of the lens, with its picture shifted so that what is in focus stays where it is: the same air seen by that camera, whose
// lens is closed, is what airSum has to say of the line.
#include <bit>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include "../../../gpu/tests/builder.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/air.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d {
namespace {
namespace tk = gpu::testkit;
using gpu::testing::Builder, gpu::testing::R, gpu::testing::W;
using U = std::uint32_t;
using Address = std::uint64_t;
using D3 = std::array<double, 3>;
using Kind = scene::Density::Kind;
constexpr auto kShown = schema::RadiometricDomain::DisplayReferred, kScene = schema::RadiometricDomain::SceneReferred;
D3 operator+(D3 a, D3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
D3 operator*(double s, D3 a) { return {s * a[0], s * a[1], s * a[2]}; }
double dot(D3 a, D3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// air_line_check.slang's.
struct Ask {
  float place[2], lens[2], s;
  U open;
};
struct Said {
  std::array<float, 4> light, plain, adds, hides;
};
struct AsksPush {
  Address air, bodies, asks, said;
  U count, pad = 0;
};
struct Walk {
  float eye[4], across[4], up[4], ahead[4], colour[4], scale[2], least, per;
  U row, tiles, pad[2]{};
};
struct WalkPush {
  Address walk, places, whole;
};
namespace pushed = check::push::air_line_check;
static_assert(sizeof(AsksPush) == pushed::gAsks::size && offsetof(AsksPush, count) == pushed::gAsks::offset::count);
static_assert(sizeof(WalkPush) == pushed::gWalk::size && offsetof(WalkPush, whole) == pushed::gWalk::offset::whole);

// The camera of the lens' middle, and from any point of the lens. The picture has a margin, and is shifted anyway.
constexpr double kFov = .7, kRadius = .2, kFocus = 6, kYaw = .3, kPitch = -.12;
constexpr AirPicture kPicture{192, 112, 8}, kWalked{192 - 2 * 8, 112 - 2 * 8};  // a walk is of the picture without that (engine.air's walks_of)
const D3 kEye{3, -7, 1.6}, kRight{std::cos(kYaw), -std::sin(kYaw), 0},
    kAhead{std::sin(kYaw) * std::cos(kPitch), std::cos(kYaw) * std::cos(kPitch), std::sin(kPitch)},
    kUp{-std::sin(kYaw) * std::sin(kPitch), -std::cos(kYaw) * std::sin(kPitch), std::cos(kPitch)};
D3 at(double right, double up, double ahead) { return kEye + right * kRight + up * kUp + ahead * kAhead; }
struct Point {
  double right = 0, down = 0;  // of a disc whose radius is 1
};
scene::CameraStep camera(D3 eye, std::optional<Point> closed) {
  std::array<float, 2> shift{.04f, -.03f};
  if (closed) {
    const double by = kRadius / kFocus / (2 * std::tan(kFov / 2));  // in heights of the picture, up
    shift[0] += float(closed->right * by), shift[1] -= float(closed->down * by);
    eye = eye + (closed->right * kRadius) * kRight + (-closed->down * kRadius) * kUp;
  }
  scene::CameraStep c;
  const D3 rows[3] = {kRight, kUp, -1. * kAhead};
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t k = 0; k < 3; ++k) c.view_from_world[4 * k + r] = float(rows[r][k]);
    c.view_from_world[12 + r] = float(-dot(rows[r], eye));
  }
  c.view_from_world[15] = 1;
  c.vertical_fov = float(kFov), c.near = .1f, c.far = 100, c.shift = shift;
  if (!closed) c.aperture = float(2 * kRadius), c.focus = float(kFocus);
  return c;
}

struct Shot {
  const char* name;
  std::vector<scene::Density> air;
  double body = 0;  // of one with a body: the share that may still be wrong of what the eye's own line has wrong of it, in the mean
  // Of a shutter in steps along which the camera goes to the right: the step that is asked for, which reads another one's walk.
  U steps = 1, step = 0;
  double goes = 0;
};
using Frame = std::shared_ptr<const scene::FrameDescription>;
Frame describe(const Shot& s, std::optional<Point> closed) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {8.f * (kPicture.width - 16) / (kPicture.height - 16), 8.f}, v.look = schema::Look::Vivid, v.exposure_ev100 = float(-std::log2(1.2));
  const auto eye = [&](U k) { return at(s.goes * ((k + .5) / s.steps - .5), 0, 0); };
  if (closed) v.steps = {camera(eye(s.step), closed)};
  else
    for (U k = 0; k < s.steps; ++k) v.steps.push_back(camera(eye(k), {}));
  const std::size_t steps = v.steps.size();
  b.view(v);
  for (const auto& d : s.air) b.density(d);
  for (std::size_t k = 0; k < steps; ++k) b.overlay_step({});
  return b.finish();
}

// What the shader says to these, of the frame at a step.
using Pipeline = std::shared_ptr<gpu::Pipeline>;
struct Kernels {
  Pipeline walk, asks;
};
std::vector<Said> said(gpu::Device& d, const Kernels& kernels, const Frame& frame, U step, const std::vector<Ask>& asks) {
  std::vector<std::byte> air(air_bytes(*frame, kPicture));
  put_air(*frame, kPicture, step, 1, 1, 0, air);
  abi::AirHead head;
  std::memcpy(&head, air.data(), sizeof head);
  // Every tile asks for all: which of them a line may cross that an open lens bends off is for whoever draws with it to say.
  const std::size_t bits = sizeof head + head.layers * (sizeof(abi::AirLayer) + sizeof(abi::AirRow));
  const std::vector<U> all(std::size_t(head.across) * head.down, (1u << head.layers) - 1);
  EXPECT_LT(head.layers, 32u);
  std::memcpy(air.data() + bits, all.data(), all.size() * sizeof(U));

  Walk walk{};
  U groups[2] = {1, 1};
  if (const auto areas = body_areas(*frame, kWalked, step); !areas->empty()) {
    const BodyArea& a = areas->front();
    const scene::Density& mist = frame->scene3->densities[a.clouds.at(0)];
    const AirSight e = walk_sight(*frame, kWalked, a);
    const auto to = air_inverse(*frame, mist, a.step);
    const auto& ball = mist.cloud->balls.at(0);
    const auto put = [&](float (&into)[4], const D3& v, bool place, double more = 0) {
      for (std::size_t k = 0; k < 3; ++k) into[k] = float((to[k][0] * v[0] + to[k][1] * v[1] + to[k][2] * v[2] + (place ? to[k][3] - ball.at[k] : 0)) / ball.radius);
      into[3] = float(more);
    };
    put(walk.eye, e.eye, true), put(walk.across, e.across, false, e.moved[0]), put(walk.up, e.up, false, e.moved[1]), put(walk.ahead, e.ahead, false);
    for (std::size_t k = 0; k < 3; ++k) walk.colour[k] = mist.color[k];
    walk.colour[3] = mist.amount;
    walk.scale[0] = 2.f * float(a.divide) / kWalked.width, walk.scale[1] = -2.f * float(a.divide) / kWalked.height;
    walk.least = a.near, walk.per = a.octaves(), walk.row = a.across, walk.tiles = a.tiles;
    groups[0] = a.across, groups[1] = a.tiles / a.across;
    auto* bodies = reinterpret_cast<abi::AirLayer*>(air.data() + sizeof head);  // whose walk here goes through all of its tiles
    for (U k = 0; k < head.layers; ++k)
      if ((bodies[k].kind & 255u) == 5u) bodies[k].a = std::bit_cast<float>((std::bit_cast<U>(bodies[k].a) & 0xfffu) | a.tiles << 12);
  }

  // The walk; and whose products the view has, after it in the stream.
  Builder b;
  const Address bodies = sizeof walk, given = bodies + 2 * sizeof(Address), questions = given + air.size();
  const Address records = groups[0] * groups[1], answers = asks.size() * sizeof(Said);
  const U in = b.stream(questions + asks.size() * sizeof(Ask)), places = b.scratch(2 * ((records + 7) / 8 * 32) + records * kBodyTileBytes);
  const U whole = b.texture(gpu::kTexSampled | gpu::kTexStorage, gpu::Format::RGBA32Float, groups[0] * kBodySide, groups[1] * kBodySide);
  const U out = b.scratch(answers), back = b.readback(answers);
  constexpr U kHere = gpu::kStageCompute;
  b.compute({{in, R, kHere}, {places, W, kHere}, {whole, W, kHere}});
  b.compute({{in, R, kHere}, {places, R, kHere}, {whole, R, kHere}, {out, W, kHere}});
  b.copy(out, back);
  const gpu::PassGraph graph = b.build();
  auto held = tk::admit(d, graph);
  if (!held) return {};
  const auto stream = held->stream(b.slot(in).key, b.slot(in).bytes).bytes;
  std::memcpy(stream.data(), &walk, sizeof walk), std::memcpy(stream.data() + given, air.data(), air.size());
  std::memcpy(stream.data() + questions, asks.data(), asks.size() * sizeof(Ask));
  const auto rec = d.record(held, graph);
  auto* list = rec->list(0);
  auto* e = list->compute(0);
  EXPECT_TRUE(e) << rec->refusal();
  if (!e) return {};
  const WalkPush first{e->address(0), e->address(1), e->handle(2)};
  e->dispatch(kernels.walk.get(), &first, sizeof first, groups[0], groups[1]);
  e->end();
  e = list->compute(1);
  EXPECT_TRUE(e) << rec->refusal();
  if (!e) return {};
  const Address product[2] = {e->address(1), e->handle(2)};
  std::memcpy(stream.data() + bodies, product, sizeof product);
  const AsksPush push{e->address(0) + given, e->address(0) + bodies, e->address(0) + questions, e->address(3), U(asks.size())};
  e->dispatch(kernels.asks.get(), &push, sizeof push, U(asks.size() + 63) / 64);
  e->end();
  EXPECT_TRUE(list->copy(2, 0, 0, answers) && list->end()) << rec->refusal();
  std::vector<Said> o(asks.size());
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    if (const auto data = raw->readback(back); data.size() >= answers) std::memcpy(o.data(), data.data(), answers);
  });
  const gpu::SegmentRef ref{rec, 0};
  const auto serial = d.submit({&ref, 1});
  EXPECT_NE(serial, 0u) << rec->refusal();
  d.wait(serial);
  held->release();
  return o;
}

// A shape's own axes, by the camera's right, up and ahead, and turned a little.
scene::Pose placed(D3 where, D3 x, D3 y, D3 z) {
  scene::Pose p;
  const D3 columns[3] = {x, y, z};
  for (std::size_t c = 0; c < 3; ++c) {
    const D3 v = columns[c][0] * kRight + columns[c][1] * kUp + columns[c][2] * kAhead;
    for (std::size_t k = 0; k < 3; ++k) p.turn[4 * c + k] = float(v[k]);
  }
  p.turn[15] = 1;
  const D3 place = at(where[0], where[1], where[2]);
  p.at = {place[0], place[1], place[2]};
  return p;
}
scene::Density density(Kind kind, bool covers, schema::RadiometricDomain domain, scene::Vec3 colour, float amount, scene::Pose pose, float a = 0) {
  scene::Density d;
  d.kind = kind, d.covers = covers, d.domain = domain, d.color = colour, d.amount = amount, d.shape = {a, kind == Kind::Cloud ? 1.f : 0.f}, d.pose = {pose};
  return d;
}
scene::Density cloud(scene::Pose pose) {
  auto c = std::make_shared<scene::Cloud>();
  c->balls = {{.at = {0, 0, 0}, .radius = 1}}, c->hash = scene::cloud_hash(*c);
  auto d = density(Kind::Cloud, true, kScene, {.5f, .6f, .8f}, 1.5f, pose, 1);
  d.cloud = std::move(c);
  return d;
}

TEST(AirLine, IsWhatACameraInThatPointOfTheLensSees) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  const Kernels kernels{d->computePipeline({check::air_line_check(), "csWalk", "air_line.walk"}), d->computePipeline({check::air_line_check(), "csAsks", "air_line.asks"})};
  ASSERT_TRUE(kernels.walk && kernels.asks);
  const auto ball = density(Kind::Ball, true, kScene, {.3f, .5f, .8f}, 1.2f, placed({.2, .1, 2.5}, {.6, .2, 0}, {-.1, .5, .1}, {0, 0, .7}));
  const auto halo = density(Kind::Halo, false, kScene, {2, 1.5f, 1}, 1, placed({-.8, .3, 11}, {2.5, 0, 0}, {0, 2.5, 0}, {0, 0, 2.5}), .15f);
  const auto even = density(Kind::Haze, true, kScene, {.4f, .4f, .5f}, .06f, placed({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}));
  const auto low = density(Kind::Haze, true, kShown, {.7f, .7f, .8f}, .2f, placed({0, -.8, 3}, {1, 0, 0}, {0, 0, -1}, {.2, .95, .1}), .7f);
  const auto cone = density(Kind::Cone, false, kScene, {1, .8f, .5f}, 1, placed({-.9, .9, 2.2}, {.5, .3, 0}, {-.3, .5, 0}, {1.2, -1.4, 1.5}), .1f);
  const auto shaft = density(Kind::Shaft, false, kShown, {.6f, .5f, .3f}, .8f, placed({1.5, 1.6, 8}, {.7, 0, .2}, {0, .3, .6}, {-2.4, -2.6, -1}), .25f);
  const auto solid = cloud(placed({-.3, .2, 3}, {.5, 0, 0}, {0, .5, 0}, {0, 0, .5})), deep = cloud(placed({.2, -.1, 4.5}, {.8, 0, 0}, {0, .8, 0}, {0, 0, 2.2}));
  const Shot shots[] = {
      {"a ball of mist before the focus", {ball}}, {"a halo behind it", {halo}}, {"an even haze", {even}}, {"a haze that lies low", {low}},
      {"a lamp's cone", {cone}}, {"a window's shaft", {shaft}}, {"all of them", {ball, halo, even, low, cone, shaft}},
      // A body has no lines but the eye's: it is right about where most of it is seen, and within itself about right. The slabs are as many as
      // the shutter asks for, and none for the lens' sake.
      {"a cloud", {solid}, .1}, {"a cloud among them", {solid, ball, halo, even, low, cone, shaft}, .1},
      {"a cloud by another step's walk", {solid}, .1, 4, 3, .1}, {"a deep one, in slabs", {deep}, .4, 4, 3, .08},
  };
  const Point points[] = {{1, 0}, {0, -1}, {-.6, .7}, {.25, .4}};
  for (const Shot& shot : shots) {
    SCOPED_TRACE(shot.name);
    std::vector<Ask> asks;
    for (const float s : {.6f, 2.4f, 3.1f, 5.f, 8.5f, 12.f, 60.f})
      for (float y = 3.3f; y < float(kPicture.height); y += 6.7f)
        for (float x = 2.6f; x < float(kPicture.width); x += 7.3f) asks.push_back({{x, y}, {0, 0}, s, 0});
    const Frame open = describe(shot, {});
    const auto eye = said(*d, kernels, open, shot.step, asks);
    if (HasFailure()) return;
    U slabs = 0;
    if (const auto areas = body_areas(*open, kWalked, shot.step); !areas->empty()) {
      slabs = areas->front().slabs;
      EXPECT_EQ(areas->front().step != shot.step, shot.steps > 1);
    }
    // As shares of the most there is of the same in the picture. `open` is a share of the light, so it counts by how much light there is.
    double most = 0, mean = 0, eyes = 0, eyes_mean = 0;
    for (const Point& p : points) {
      auto through = asks;
      for (Ask& a : through) a.lens[0] = float(p.right), a.lens[1] = float(p.down), a.open = 1;
      auto mine = said(*d, kernels, open, shot.step, through), sure = said(*d, kernels, describe(shot, p), 0, asks), eyes_own = eye;
      if (HasFailure()) return;
      for (auto* all : {&mine, &sure, &eyes_own})
        for (Said& s : *all) s.adds[3] *= s.light[0] + s.light[1] + s.light[2] + s.adds[0] + s.adds[1] + s.adds[2];
      for (const auto of : {&Said::light, &Said::plain, &Said::adds, &Said::hides})
        for (std::size_t k = 0; k < 4; ++k) {
          float all = 1e-6f;
          for (const Said& s : sure) all = std::max(all, (s.*of)[k]);
          for (std::size_t i = 0; i < asks.size(); ++i) {
            const double off = std::fabs((mine[i].*of)[k] - (sure[i].*of)[k]) / all, before = std::fabs((eyes_own[i].*of)[k] - (sure[i].*of)[k]) / all;
            EXPECT_TRUE(std::isfinite(off));
            most = std::max(most, off), mean += off, eyes = std::max(eyes, before), eyes_mean += before;
          }
        }
    }
    std::printf("[air line] %s: at most %.7f off, where the eye's own line is %.4f; in the mean %.6f of what that is%s\n", shot.name, most, eyes, mean / eyes_mean, slabs > 1 ? ", in slabs" : "");
    EXPECT_GT(eyes, 5e-3);
    if (shot.body > 0) EXPECT_LE(mean, shot.body * eyes_mean);
    else EXPECT_LE(most, 1e-4);
    EXPECT_EQ(slabs > 1, &shot == std::end(shots) - 1);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::view3d
