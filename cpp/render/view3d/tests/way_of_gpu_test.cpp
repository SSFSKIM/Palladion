// way_of.slang on a GPU: of every fragment of a surface that changes its shape, drawn four samples a pixel by shape.slang's own
// vertices, what wayOf says of its triangle against what the raster gave the fragment, at the place of the pixel that it gave it for.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numbers>
#include <vector>

#include "../../../gpu/tests/builder.h"
#include "../src/shutter_step.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d {
namespace {
namespace tk = gpu::testkit;
using gpu::testing::Builder, gpu::testing::R, gpu::testing::W, gpu::testing::RW;
using shutter_step::Address, shutter_step::ChangingShape, shutter_step::U;
using V4 = std::array<float, 4>;

// shape.slang's.
struct ShapePush {
  Address ends, now, from, to, indices;
  float scale = 1, code = 0;
  U cull = 0, under = 0;  // both faces are drawn, and all of them
  float ahead = 0;
  U none = 0;
  Address nearest = 0, given = 0;
};
namespace pushed = check::push::way_of_check;
static_assert(sizeof(ShapePush) == pushed::g::size && offsetof(ShapePush, ahead) == pushed::g::offset::ahead);
// way_of_check.slang's.
struct WaysPush {
  ChangingShape shape;
  Address count, fragments, ways;
  float size[2];
  U room, pad = 0;
};
static_assert(sizeof(WaysPush) == pushed::gWays::size && offsetof(WaysPush, count) == pushed::gWays::offset::count);
struct List {
  Address count, fragments;
  U room, pad = 0;
};
struct Fragment {
  V4 here, from, to;
  U pixel[2], triangle, covered;
};
static_assert(sizeof(Fragment) == 64);
struct Way {
  V4 now, from, to;
};

// Column after column.
struct M4 {
  std::array<double, 16> m{};
  friend M4 operator*(const M4& a, const M4& b) {
    M4 o;
    for (int c = 0; c < 4; ++c)
      for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) o.m[4 * c + r] += a.m[4 * k + r] * b.m[4 * c + k];
    return o;
  }
};
M4 at(double x, double y, double z) { return {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1}}; }
M4 scaled(double x, double y, double z) { return {{x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1}}; }
M4 pitched(double a) { return {{1, 0, 0, 0, 0, std::cos(a), std::sin(a), 0, 0, -std::sin(a), std::cos(a), 0, 0, 0, 0, 1}}; }
M4 rolled(double a) { return {{std::cos(a), std::sin(a), 0, 0, -std::sin(a), std::cos(a), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; }
constexpr double kNear = .1, kFar = 100;
// Depth 1 at the near plane and 0 at the far one, as prepare.cpp's.
M4 perspective(double aspect) {
  const double f = 1.6, a = kNear / (kFar - kNear);
  return {{f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, a, -1, 0, 0, a * kFar, 0}};
}
M4 orthographic(double aspect) { return {{.5 / aspect, 0, 0, 0, 0, .5, 0, 0, 0, 0, 1 / (kFar - kNear), 0, 0, 0, kFar / (kFar - kNear), 1}}; }

struct Case {
  const char* name;
  U width = 640, height = 360;
  U across = 48, down = 32;  // cells of the sheet
  float ahead = 0;
  double left = -4, right = 4, front = 0, back = 6;  // where the sheet lies, in metres, the camera above 0 and looking along y
  double high = 1.3, pitch = .4, waves = .3, forward = .15;  // `forward`: from the view's step to an end
  bool mirrored = false, orthographic = false, still = false, missing = false;
};
using D4 = std::array<double, 4>;
D4 wide(const V4& v) { return {v[0], v[1], v[2], v[3]}; }
// A clip place as (x px, y px, 1, depth) times w.
D4 placed(const D4& v, const Case& c) { return {(v[0] + v[3]) * c.width / 2, (v[3] - v[1]) * c.height / 2, v[3], v[2]}; }

struct Sheet {
  DrawEnds ends;
  std::vector<float> corners[3];  // six floats each
  std::vector<U> indices;
  bool gone(int step, U i) const { return !(std::fabs(corners[step][6 * i]) < 1e30f); }
};
// A sheet with waves that run and grow, whose model and camera move as well.
Sheet sheet(const Case& c) {
  Sheet s;
  M4 clip[3];
  const double aspect = double(c.width) / c.height;
  for (int k = 0; k < 3; ++k) {  // at the view's step, at `from` and at `to`
    const double t = c.still || !k ? 0 : k == 1 ? -.5 : .5;
    const M4 model = at(.1 * t, .15 * t, 0) * rolled(.3 + .04 * t) * scaled(c.mirrored ? -1 : 1, 1, 1.2);
    const M4 view = pitched(-std::numbers::pi / 2 + c.pitch) * at(-.2 * t, -2 * t * c.forward, -c.high);
    clip[k] = (c.orthographic ? orthographic(aspect) : perspective(aspect)) * view * model;
    for (U y = 0; y <= c.down; ++y)
      for (U x = 0; x <= c.across; ++x) {
        const double u = c.left + (c.right - c.left) * x / c.across, v = c.front + (c.back - c.front) * y / c.down;
        const double wave = (.12 + .05 * t) * std::sin(2.1 * u + 1.3 * v - 2.5 * t) + .05 * std::sin(5 * v + 4 * t);
        const double sway = .06 * std::sin(1.7 * v + 3 * t);
        s.corners[k].insert(s.corners[k].end(), {float(u + sway), float(v), float(c.waves * wave), 0, 0, 1});
      }
  }
  // Some corners have no place at one end or at both, which a formula says with no number or with a vast one.
  if (c.missing)
    for (U i = 0; i < s.corners[0].size() / 6; ++i) {
      const U pick = i * 2654435761u >> 27;  // of 32, one to three
      const float none[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -3e38f};
      for (int k : {1, 2})
        if (pick < 4 && pick & U(k)) for (int axis = 0; axis < 3; ++axis) s.corners[k][6 * i + axis] = none[(i + k) % 3];
    }
  for (U y = 0; y < c.down; ++y)
    for (U x = 0; x < c.across; ++x) {
      const U a = y * (c.across + 1) + x, b = a + 1, d = a + c.across + 1, e = d + 1;
      s.indices.insert(s.indices.end(), {a, b, d, d, b, e});
    }
  for (int i = 0; i < 16; ++i) s.ends.clip[i] = float(clip[0].m[i]);
  s.ends.extent = c.width | c.height << 16;
  for (int e = 0; e < 2; ++e)
    for (int col = 0; col < 4; ++col) {
      const double* v = clip[1 + e].m.data() + 4 * col;
      const D4 row = placed({v[0], v[1], v[2], v[3]}, c);
      for (int r = 0; r < 4; ++r) s.ends.end[e][r][col] = float(row[r]);
    }
  return s;
}

struct Drawn {
  std::vector<Fragment> fragments;
  std::vector<Way> ways;
};
constexpr double kGrid = 1. / 256;  // px: what the raster puts corners on
constexpr U kRoom = 1'000'000;
void draw(gpu::Device& d, const Case& c, const Sheet& s, Drawn& out) {
  gpu::RenderPipelineDesc shapes;
  shapes.module = check::way_of_check(), shapes.vertex = "vsCheck", shapes.fragment = "fsCheck", shapes.label = "way_of.shape";
  shapes.depth = gpu::Format::Depth32Float, shapes.samples = 4;
  const auto raster = d.renderPipeline(shapes);
  const auto ways = d.computePipeline({check::way_of_check(), "csWays", "way_of.ways"});
  ASSERT_TRUE(raster && ways);

  const Address corners = s.corners[0].size() * sizeof(float), triangles = 3 * corners;
  Builder b;
  const U ends = b.stream(sizeof(DrawEnds) + sizeof(List)), sheet = b.stream(triangles + s.indices.size() * sizeof(U));
  const U count = b.scratch(4), fragments = b.scratch(kRoom * sizeof(Fragment)), found = b.scratch(kRoom * sizeof(Way));
  const U depth = b.texture(gpu::kTexDepthTarget, gpu::Format::Depth32Float, c.width, c.height);
  b.slot(depth).texture.samples = 4;
  const U outs[] = {b.readback(4), b.readback(kRoom * sizeof(Fragment)), b.readback(kRoom * sizeof(Way))};
  b.fill(count);
  const U both = gpu::kStageVertex | gpu::kStageFragment;
  b.render({{depth, W, gpu::kStageDepthTarget}, {ends, R, both}, {sheet, R, gpu::kStageVertex}, {count, RW, gpu::kStageFragment}, {fragments, W, gpu::kStageFragment}});
  b.compute({{ends, R, gpu::kStageCompute}, {sheet, R, gpu::kStageCompute}, {count, R, gpu::kStageCompute}, {fragments, R, gpu::kStageCompute}, {found, W, gpu::kStageCompute}});
  b.copy(count, outs[0]), b.copy(fragments, outs[1]), b.copy(found, outs[2]);
  const gpu::PassGraph graph = b.build();
  auto frame = tk::admit(d, graph);
  ASSERT_TRUE(frame);
  const auto to = frame->stream(b.slot(sheet).key, b.slot(sheet).bytes).bytes, head = frame->stream(b.slot(ends).key, b.slot(ends).bytes).bytes;
  ASSERT_FALSE(to.empty() || head.empty());
  for (int k = 0; k < 3; ++k) std::memcpy(to.data() + k * corners, s.corners[k].data(), corners);
  std::memcpy(to.data() + triangles, s.indices.data(), s.indices.size() * sizeof(U));
  std::memcpy(head.data(), &s.ends, sizeof s.ends);

  const auto rec = d.record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* list = rec->list(0);
  ASSERT_TRUE(list->fill(0, 0, 4, 0));
  const gpu::Attachment target{.use = 0};
  auto* e = list->render(1, {&target, 1});
  ASSERT_TRUE(e) << rec->refusal();
  const List after{e->address(3), e->address(4), kRoom};
  std::memcpy(head.data() + sizeof s.ends, &after, sizeof after);
  Address base = e->address(2);
  const ShapePush shape{.ends = e->address(1), .now = base, .from = base + corners, .to = base + 2 * corners, .indices = base + triangles, .ahead = c.ahead};
  e->draw(raster.get(), &shape, sizeof shape, U(s.indices.size()));
  e->end();
  e = list->compute(2);
  ASSERT_TRUE(e) << rec->refusal();
  base = e->address(1);
  const WaysPush push{{e->address(0), base, base + corners, base + 2 * corners, base + triangles, c.ahead}, e->address(2), e->address(3), e->address(4),
                      {float(c.width), float(c.height)}, kRoom};
  e->dispatch(ways.get(), &push, sizeof push, (kRoom + 63) / 64);
  e->end();
  ASSERT_TRUE(list->copy(3, 0, 0, 4) && list->copy(4, 0, 0, kRoom * sizeof(Fragment)) && list->copy(5, 0, 0, kRoom * sizeof(Way)) && list->end()) << rec->refusal();
  U n = 0;
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    const auto take = [&](U slot, void* into, std::size_t bytes) {
      const auto data = raw->readback(slot);
      if (data.size() >= bytes) std::memcpy(into, data.data(), bytes);
    };
    take(outs[0], &n, 4);
    out.fragments.resize(std::min(n, kRoom)), out.ways.resize(out.fragments.size());
    take(outs[1], out.fragments.data(), out.fragments.size() * sizeof(Fragment));
    take(outs[2], out.ways.data(), out.ways.size() * sizeof(Way));
  });
  const gpu::SegmentRef ref{rec, 0};
  const auto serial = d.submit({&ref, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  d.wait(serial);
  frame->release();
  ASSERT_LE(n, kRoom) << "fragments";
}

// A triangle in double, by the sheet: where the point that lies at a place of the picture is at the two ends, and as the third its
// place now, all undivided.
struct Exact {
  D4 ends[3][3];
  bool behind = false, gone = false;  // a corner behind the camera; one that the sheet lacks at an end
  Exact(const Case& c, const Sheet& s, U triangle) {
    for (int k = 0; k < 3; ++k) {
      const U i = s.indices[3 * triangle + k];
      const auto corner = [&](int step, int axis) { return double(s.corners[step][6 * i + axis]); };
      D4 clip;
      for (int r = 0; r < 4; ++r) clip[r] = s.ends.clip[r] * corner(0, 0) + s.ends.clip[4 + r] * corner(0, 1) + s.ends.clip[8 + r] * corner(0, 2) + s.ends.clip[12 + r];
      ends[2][k] = placed(clip, c);
      behind |= clip[3] <= 0, gone |= s.gone(1, i) || s.gone(2, i);
      for (int e = 0; e < 2; ++e) {
        const bool stays = c.ahead ? s.gone(1, i) || s.gone(2, i) : s.gone(1 + e, i);
        double at[3];
        for (int axis = 0; axis < 3; ++axis)
          at[axis] = stays ? corner(0, axis) : c.ahead ? corner(0, axis) + (e ? c.ahead : -c.ahead) * (corner(2, axis) - corner(1, axis)) : corner(1 + e, axis);
        for (int r = 0; r < 4; ++r) ends[e][k][r] = s.ends.end[e][r][0] * at[0] + s.ends.end[e][r][1] * at[1] + s.ends.end[e][r][2] * at[2] + s.ends.end[e][r][3];
      }
    }
  }
  std::array<double, 3> shares(double x, double y) const {
    double off[3][2];
    for (int k = 0; k < 3; ++k) off[k][0] = ends[2][k][0] - x * ends[2][k][2], off[k][1] = ends[2][k][1] - y * ends[2][k][2];
    std::array<double, 3> o;
    for (int k = 0; k < 3; ++k) o[k] = off[(k + 1) % 3][0] * off[(k + 2) % 3][1] - off[(k + 1) % 3][1] * off[(k + 2) % 3][0];
    const double all = o[0] + o[1] + o[2];
    for (double& by : o) by /= all;
    return o;
  }
  D4 at(int end, double x, double y) const {
    const auto by = shares(x, y);
    D4 o{};
    for (int k = 0; k < 3; ++k)
      for (int r = 0; r < 4; ++r) o[r] += by[k] * ends[end][k][r];
    return o;
  }
};
// How far apart two of those are: in px on the screen, as shape.slang's fsShapeWays leaves them, but for a way over 64 px in 64ths of it;
// of the depth; and of the undivided whole, the only one where an end lies behind the camera.
struct Apart {
  double px = 0, depth = 0, whole = 0;
  void most(const Apart& o) { px = std::max(px, o.px), depth = std::max(depth, o.depth), whole = std::max(whole, o.whole); }
};
Apart apart(const D4& a, const D4& b, double x, double y, double width) {
  Apart o;
  const D4 unit{width, width, 1, 1};
  double size = 0;
  for (int k = 0; k < 4; ++k) size = std::max(size, std::fabs(b[k] / unit[k])), o.whole = std::max(o.whole, std::fabs((a[k] - b[k]) / unit[k]));
  o.whole /= size;
  if (b[2] <= 1e-3) return o;
  const auto way = [&](const D4& p, int axis) { return std::clamp(p[axis] / std::max(p[2], 1e-3) - (axis ? y : x), -8192., 8192.); };
  for (int axis : {0, 1}) o.px = std::max(o.px, std::fabs(way(a, axis) - way(b, axis)) / std::max(1., std::fabs(way(b, axis)) / 64));
  o.depth = std::fabs(a[3] / std::max(a[2], 1e-3) / (b[3] / b[2]) - 1);
  return o;
}

// The raster puts a triangle's corners on a grid of 1/256 px and interpolates from there, so what it gives a pixel is what the
// surface has at a place near the one it says, which the triangle covers: as far away as a step of the grid, times the corners'
// shares of that place. That is all it may differ by from wayOf, which knows no grid, but for the rounding
// of floats. A triangle seen from its edge makes many pixels of that step, and others nearly none, so one number for all
// triangles would be too loose for most of them. From the same in double wayOf may differ by a quarter of it.
TEST(WayOf, IsWhatTheRasterGives) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  const Case cases[] = {
      {.name = "a sea"},
      {.name = "a sea to the horizon", .front = -1, .back = 12, .high = 1.1, .pitch = .35, .waves = 1},
      {.name = "triangles of a pixel", .width = 3840, .height = 2160, .across = 400, .down = 400, .left = -1.9, .right = -1.2, .front = 3, .back = 3.9, .high = 2},
      {.name = "past the camera", .across = 9, .down = 7, .front = -5, .back = 9, .high = .5},
      {.name = "past the camera, which goes past the picture", .across = 9, .down = 7, .front = -5, .back = 9, .high = .5, .forward = 2},
      {.name = "past the camera, one view, corners missing", .across = 9, .down = 7, .ahead = 1, .front = -5, .back = 9, .high = .5, .missing = true},
      {.name = "mirrored", .mirrored = true},
      {.name = "corners missing", .missing = true},
      {.name = "two views of two steps", .ahead = .5f},
      {.name = "one view of three, mirrored, corners missing", .ahead = 1, .mirrored = true, .missing = true},
      {.name = "orthographic", .left = -1.5, .right = 1.5, .front = 1, .back = 5, .orthographic = true},
      {.name = "still", .across = 200, .down = 160, .still = true},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const Sheet s = sheet(c);
    Drawn got;
    draw(*d, c, s, got);
    if (HasFatalFailure()) return;
    double here = 0, over = 0, wrong = 0;
    Apart raster, exact;
    std::size_t outside = 0, behind = 0, gone = 0, past = 0, edge = 0, no_number = 0;
    for (std::size_t i = 0; i < got.fragments.size(); ++i) {
      const Fragment& f = got.fragments[i];
      const Way& w = got.ways[i];
      const double x = double(f.here[0]) / f.here[2], y = double(f.here[1]) / f.here[2];
      const Exact truth(c, s, f.triangle);
      const auto shares = truth.shares(x, y);
      outside += std::ranges::any_of(truth.shares(f.pixel[0] + .5, f.pixel[1] + .5), [](double by) { return by < 0; }), behind += truth.behind, gone += truth.gone;
      const D4 now = placed(wide(w.now), c);
      here = std::max({here, std::fabs(now[0] / now[2] - x), std::fabs(now[1] / now[2] - y)});
      // How far from there the raster's place may lie: a corner's grid step, by the corners' shares of the place on the screen.
      double all = 0, reach = 0;
      for (int k = 0; k < 3; ++k) all += shares[k] * truth.ends[2][k][2], reach += std::fabs(shares[k] * truth.ends[2][k][2]);
      reach = truth.behind ? kGrid : reach / all * kGrid;
      for (int end : {0, 1, 2}) {
        const D4 sure = truth.at(end, x, y), mine = end == 2 ? now : wide(end ? w.to : w.from);
        const D4 its = wide(end == 2 ? f.here : end ? f.to : f.from);
        past += sure[2] <= 1e-3;
        if (!(reach > 0 && reach < .125)) {
          ++edge;
          continue;
        }
        const Apart off = apart(mine, its, x, y, c.width);
        Apart may;
        for (const auto& [dx, dy] : {std::pair{reach, reach}, {reach, -reach}, {-reach, reach}, {-reach, -reach}}) may.most(apart(truth.at(end, x + dx, y + dy), sure, x, y, c.width));
        const auto of = [&](const Apart& o) { return std::max({o.px / (may.px + 1. / 256), o.depth / (may.depth + 1. / 4096), o.whole / (may.whole + 1. / 65536)}); };
        const Apart own = apart(mine, sure, x, y, c.width);
        no_number += !std::isfinite(mine[0] + mine[1] + mine[2] + mine[3]);  // which no maximum shows
        raster.most(off), exact.most(own);
        over = std::max(over, of(off)), wrong = std::max(wrong, of(own));
      }
    }
    std::printf("[way of] %s: %zu fragments, the centre outside of %zu, a corner behind the camera of %zu, one missing of %zu, %zu ends behind it, %zu left out;\n"
                "[way of]   from the raster %.5f px, %.6f of the depth, %.7f of the whole, %.3f of what it may; from the truth %.5f px, %.6f, %.7f, %.3f; here %.5f px\n",
                c.name, got.fragments.size(), outside, behind, gone, past, edge, raster.px, raster.depth, raster.whole, over, exact.px, exact.depth, exact.whole, wrong, here);
    EXPECT_GT(outside, 1000u);
    EXPECT_EQ(behind > 1000, c.front < -1);
    EXPECT_EQ(gone > 1000, c.missing);
    EXPECT_EQ(past > 1000, c.forward > 1);
    EXPECT_EQ(no_number, 0u);
    EXPECT_LE(here, 1. / 256);
    EXPECT_LE(over, 1);
    EXPECT_LE(wrong, 1. / 4);
    EXPECT_LT(edge, got.fragments.size() / 1000);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::view3d
