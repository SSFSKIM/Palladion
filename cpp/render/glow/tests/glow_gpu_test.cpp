// The cells that the GPU makes of what gives off light in a frame against those that the oracle makes of the same triangles
// (testing/cells.h): the pieces, the tree, the sums, and what is sent by direction.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "cast.h"
#include "cells.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/glow/glow.h"
#include "palladion/render/view3d/view.h"
#include "scenes.h"

namespace palladion::render::glow {
namespace {

using namespace graph;
using rays::test::Meshes;
using rays::test::meshes;
using rays::test::resources;
using testing::V;
using U = std::uint32_t;
namespace tk = gpu::testkit;

constexpr char kBack[] = "check.glow";

/// Reads the product of engine.glow back whole.
void register_back(Registry& r, std::shared_ptr<std::uint64_t> bytes) {
  NodeKind k;
  k.id = kBack, k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl cells;
  cells.name = "cells", cells.structure = Structure::Records;
  k.inputs = {cells};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Implementation i;
  i.kind = kBack, i.id = "cast";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.hits", "", {{kForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {{"back", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
    PassTemplate copy, fill;
    copy.name = "back", copy.kind = gpu::PassKind::Copy;
    copy.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::own(0), gpu::Access::Write, gpu::kStageCopy}};
    fill.name = "none", fill.kind = gpu::PassKind::Fill;
    fill.uses = {{SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {copy, fill};
    return f;
  };
  i.exec.sizes = [bytes](const SizeContext&) { Sizes s; s.slots = {*bytes}; return s; };
  i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{16}}; };
  i.exec.record = [bytes](RecordContext& c) {
    if (c.tmpl.kind == gpu::PassKind::Copy) c.list.copy(c.pass, 0, 0, *bytes);
    else c.list.fill(c.pass, 0, 16, 0);
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kBack, cls, {"cast"}, &why)) << why;
}

struct Fixture {
  rays::test::World w;
  std::shared_ptr<std::uint64_t> bytes = std::make_shared<std::uint64_t>(0);
  std::vector<std::byte> back;
  std::shared_ptr<const Shining> shining;

  explicit Fixture(gpu::Device& d, U steps = 1) : w(d, nullptr, steps) {
    w.also = [this](Registry& r) { register_glow(r), register_back(r, bytes); };
    w.back = [this](U, std::span<const std::byte> b) { back.assign(b.begin(), b.end()); };
    w.change = [](InstanceContext& c) { c.time_each_pass = false; };  // more passes than a list has times for
  }
  void frame(const std::shared_ptr<const scene::FrameDescription>& d, const std::function<void(Shining&)>& change = {}) {
    back.clear();
    const auto view = std::make_shared<const view3d::FrameData>(d, *w.settings, resources(), w.store);
    auto made = std::const_pointer_cast<Shining>(Shining::of(d, [&](U draw) { const auto m = view->mesh(draw); return MeshSize{m.index_count / 3, m.bounds}; }));
    ASSERT_TRUE(made);
    if (change) change(*made), made->hash.bytes[0] ^= 1;
    shining = made;
    *bytes = layout_of(shining->room).bytes;
    w.picture = [&](GraphBuilder& b) { return b.add(kBack, {}, {{Input::of(add(b, *shining))}}); };
    w.produce = [&](regions::Producers& p) {
      p.view = view;
      p.rays = std::make_shared<const rays::FrameData>(std::vector{shining->casters}, view->residents(), [&](U draw) { const auto m = view->mesh(draw); return rays::FrameData::Mesh{m, m.place}; });
      p.glow = std::make_shared<const FrameData>(FrameData{shining, view});
    };
    ASSERT_NO_FATAL_FAILURE(w.frame(d, resources(), rays::test::formulas(d)));
    ASSERT_EQ(back.size(), *bytes);
  }
  template <class T>
  std::span<const T> at(std::uint64_t offset, std::size_t n) const { return {reinterpret_cast<const T*>(back.data() + offset), n}; }
};

float half(std::uint32_t bits) {
  const U e = bits >> 10 & 31, m = bits & 1023;
  const float v = e == 0 ? std::ldexp(float(m), -24) : std::ldexp(float(m | 1024), int(e) - 25);
  return bits >> 15 & 1 ? -v : v;
}

/// The glowing triangles as the oracle takes them, from the meshes themselves.
std::vector<testing::Triangle> triangles_of(const Shining& g) {
  std::vector<testing::Triangle> out;
  const scene::Scene3& s = *g.description->scene3;
  for (const Shining::Shine& x : g.shines) {
    const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(meshes()(s.draw(x.draw).mesh).data());
    const auto placed = [&](U v) {
      V p;
      for (U r = 0; r < 3; ++r) {
        p[r] = x.own[4 * r + 3];
        for (U k = 0; k < 3; ++k) p[r] += x.own[4 * r + k] * float(mesh->positions()->Get(3 * v + k));
      }
      return p;
    };
    const double turned = double(x.own[0]) * (x.own[5] * x.own[10] - x.own[6] * x.own[9]) - x.own[1] * (x.own[4] * x.own[10] - x.own[6] * x.own[8]) + x.own[2] * (x.own[4] * x.own[9] - x.own[5] * x.own[8]);
    for (U t = 0; t < mesh->indices()->size() / 3; ++t) {
      testing::Triangle to;
      for (U k = 0; k < 3; ++k) to.corner[k] = placed(mesh->indices()->Get(3 * t + (turned < 0 && k ? 3 - k : k)));
      for (U k = 0; k < 3; ++k) to.light[k] = x.light[k] * x.part;
      to.body = x.body, to.both = x.flags & 1;
      out.push_back(to);
    }
  }
  return out;
}

scene::Draw3 shining(const ir::Hash& mesh, const scene::Mat4& at, scene::Vec3 light, bool both = false) {
  scene::Draw3 d = rays::test::draw(mesh, {at});
  d.material.emission = light, d.double_sided = both;
  return d;
}
scene::Glow::Body body(U number, float side, U bits, scene::Pose at) {
  return {number, number, bits, side, {at}};
}
scene::Mat4 turned(float a, float x, float y, float z, float size = 1) {
  const float c = std::cos(a) * size, s = std::sin(a) * size;
  return {c, s, 0, 0, -s, c, 0, 0, 0, 0, size, 0, x, y, z, 1};
}

/// A frame with `glow` over `draws`, whose first `glow.draws.size()` shine.
std::shared_ptr<const scene::FrameDescription> frame(std::vector<scene::Draw3> draws, scene::Glow glow, scene::Vec3d origin = {}) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.steps = {{rays::test::at(0, -9), schema::Projection::Perspective, .9f, 0, .1f, 100}};
  b.view(v), b.origin(origin), b.glow(std::move(glow));
  for (auto& d : draws) b.draw3(std::move(d));
  return b.finish();
}

struct Difference {
  double pieces = 0, sums = 0, sent = 0;
  U cells = 0;
};
/// Holds a product to the oracle's.
void expect_as_the_oracle(const Fixture& f, const std::vector<std::array<V, 3>>& others = {}) {
  const Shining& g = *f.shining;
  const Layout l = layout_of(g.room);
  const auto t = triangles_of(g);
  const testing::Glowing want = testing::glowing(t, g.bodies, others, {g.room.cells, g.room.leaves}, 256);
  const auto& head = f.at<cells::abi::Head>(l.tree.head, 1)[0];
  const auto& expected = want.tree.head;
  std::printf("[glow] %u pieces, %u leaves, %u cells, growth %u; the oracle's %u, %u, %u, %u\n", head.items, head.leaves, head.cells, head.growth, expected.items, expected.leaves, expected.cells, expected.growth);
  ASSERT_EQ(head.items, expected.items);
  ASSERT_EQ(head.growth, expected.growth);
  // A piece whose middle lies at a cell's border may be its neighbour's.
  EXPECT_NEAR(double(head.leaves), double(expected.leaves), 2 + .02 * expected.leaves);
  EXPECT_NEAR(double(head.cells), double(expected.cells), 1 + .02 * expected.cells);
  ASSERT_EQ(head.pairs, head.cells - 1);
  const auto lit = f.at<abi::Cell>(l.cells, cells::numbers(g.room));
  const auto pieces = f.at<abi::Piece>(l.pieces, head.items);
  const auto leaves = f.at<cells::abi::Leaf>(l.tree.leaves, head.leaves);
  const auto tree_cells = f.at<cells::abi::Cell>(l.tree.cells, head.cells);
  const auto pairs = f.at<cells::abi::Pair>(l.tree.pairs, head.pairs);

  // The pieces are there each once, and the leaves and cells hold them one after another.
  std::vector<std::array<float, 12>> got, made;
  for (const abi::Piece& p : pieces) std::memcpy(got.emplace_back().data(), &p, sizeof p);
  for (const U k : want.tree.order) std::memcpy(made.emplace_back().data(), &want.pieces[k], sizeof(abi::Piece));
  double light[2] = {}, area[2] = {};
  for (int k = 0; k < 2; ++k)
    for (const auto& p : k ? made : got) {
      const auto d = [&](int i, int c) { return double(p[3 * i + c]) - p[c]; };
      const double a = std::hypot(d(1, 1) * d(2, 2) - d(1, 2) * d(2, 1), d(1, 2) * d(2, 0) - d(1, 0) * d(2, 2), d(1, 0) * d(2, 1) - d(1, 1) * d(2, 0)) / 2;
      area[k] += a, light[k] += a * testing::weight_of({p[9], p[10], p[11]});
    }
  EXPECT_NEAR(area[0], area[1], 1e-4 * area[1]);
  EXPECT_NEAR(light[0], light[1], 1e-4 * light[1]);
  U next = 0;
  for (U c = 0; c < head.cells; ++c) {
    if (c) ASSERT_EQ(tree_cells[c].first, tree_cells[c - 1].first + tree_cells[c - 1].count);
    ASSERT_GE(tree_cells[c].count, 1u);
    ASSERT_LE(tree_cells[c].count, 8u);
    for (U k = 0; k < tree_cells[c].count; ++k) {
      const auto& leaf = leaves[tree_cells[c].first + k];
      ASSERT_EQ(leaf.first, next);
      ASSERT_EQ(leaf.cell, c);
      next += leaf.count;
    }
  }
  ASSERT_EQ(next, head.items);

  // Every number's sum is that of what is below it, and the root's is the oracle's.
  const std::function<std::array<double, 7>(U)> below = [&](U n) {
    std::array<double, 7> sum{};  // light, mid times weight, weight
    const auto add = [&](const std::array<double, 7>& o) { for (std::size_t k = 0; k < 7; ++k) sum[k] += o[k]; };
    if (n < g.room.cells) add(below(pairs[n].left)), add(below(pairs[n].right));
    else if (n < 2 * g.room.cells)
      for (U k = 0; k < tree_cells[n - g.room.cells].count; ++k) add(below(2 * g.room.cells + tree_cells[n - g.room.cells].first + k));
    else
      for (U k = 0; k < leaves[n - 2 * g.room.cells].count; ++k) {
        const abi::Piece& p = pieces[leaves[n - 2 * g.room.cells].first + k];
        const auto d = [&](int i, int c) { return double(p.corner[i][c]) - p.corner[0][c]; };
        const double a = std::hypot(d(1, 1) * d(2, 2) - d(1, 2) * d(2, 1), d(1, 2) * d(2, 0) - d(1, 0) * d(2, 2), d(1, 0) * d(2, 1) - d(1, 1) * d(2, 0)) / 2, weight = a * testing::weight_of({p.light[0], p.light[1], p.light[2]});
        for (std::size_t c = 0; c < 3; ++c) sum[c] += a * p.light[c], sum[3 + c] += weight * (double(p.corner[0][c]) + p.corner[1][c] + p.corner[2][c]) / 3;
        sum[6] += weight;
      }
    const abi::Cell& s = lit[n];
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(s.light[c], sum[c], 2e-4 * (sum[6] * 3)) << n;
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(s.mid[c], sum[3 + c] / sum[6], 2e-4 * (1 + std::abs(sum[3 + c] / sum[6]))) << n;
    return sum;
  };
  const auto whole = below(head.root);
  EXPECT_NEAR(whole[6], want.sums[expected.root].weight, 1e-3 * whole[6]);

  // What each cell sends by direction: rays at random places, so as a mean over cells; and the running sums.
  const auto running = f.at<float>(l.running, kDirections * (g.room.cells + 1ull));
  std::vector<double> mine(kDirections), theirs(kDirections);
  double hidden[2] = {};
  for (U d = 0; d < kDirections; ++d) {
    const auto sum_of = [&](U from, U to) { return double(running[d * (g.room.cells + 1) + to]) - running[d * (g.room.cells + 1) + from]; };
    mine[d] = sum_of(0, head.cells);
    for (U c = 0; c < expected.cells; ++c) {
      const auto& s = want.maps.sends[c * kDirections + d];
      theirs[d] += testing::weight_of({s[0], s[1], s[2]}), hidden[1] += s[3];
    }
    for (U c = 0; c < head.cells; ++c) {
      const auto* map = reinterpret_cast<const std::uint16_t*>(f.back.data() + l.maps + c * kMapBytes);
      const U texel = (d / kWays + 1) * kMapAcross + d % kWays + 1;
      const abi::Cell& s = lit[g.room.cells + c];
      const double by = testing::weight_of({s.light[0], s.light[1], s.light[2]});
      // Less than nothing: where between two directions the light ends (maps.slang).
      const double sent = std::max(testing::weight_of({half(map[4 * texel]), half(map[4 * texel + 1]), half(map[4 * texel + 2])}), 0.f) * by;
      EXPECT_NEAR(sent, sum_of(c, c + 1), 2e-3 * by + 2e-6 * mine[d]);
      hidden[0] += half(map[4 * texel + 3]) * by;
    }
  }
  const double most = std::ranges::max(theirs);
  double off = 0;
  for (U d = 0; d < kDirections; ++d) off = std::max(off, std::abs(mine[d] - theirs[d]) / most);
  std::printf("[glow] sent by direction, at most %.3f; it hides %.4f of itself, the oracle %.4f\n", off, hidden[0] / most, hidden[1] / most);
  EXPECT_LT(off, std::max(.03, 2 / std::sqrt(double(kMapRays) * head.cells)));  // four deviations of so many rays a direction
  EXPECT_NEAR(hidden[0], hidden[1], .03 * most * kDirections / 4);
}

#define PLD_GLOW_OPEN(dev)                                       \
  gpu::DeviceOptions dev##Options = tk::options();               \
  dev##Options.rays = true;                                      \
  PLD_GPU_OPEN(dev, dev##Options);                               \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());

scene::Glow glow(std::vector<scene::Glow::Body> bodies, std::vector<scene::Glow::Of> draws, U cells = 4096, U pieces = 1u << 16) {
  scene::Glow g;
  g.bodies = std::move(bodies), g.draws = std::move(draws), g.cells = cells, g.pieces = pieces;
  return g;
}

TEST(GlowGpu, ItsCellsAreTheOracles) {
  PLD_GLOW_OPEN(dev);
  Fixture f(*dev);
  ASSERT_NO_FATAL_FAILURE(f.w.open());
  {
    SCOPED_TRACE("a cube");
    ASSERT_NO_FATAL_FAILURE(f.frame(frame({shining(meshes().cube, turned(.4f, 0, 0, 0), {3, 1, .5f})}, glow({body(0, .25f, 5, turned(.4f, -2, -2, -2))}, {{0, 0}}))));
    ASSERT_NO_FATAL_FAILURE(expect_as_the_oracle(f));
  }
  {
    SCOPED_TRACE("hills, a cube that is turned over, and a sheet that shines on both sides, far from the world's middle");
    const scene::Vec3d origin{5000, -300, 20};
    const auto far = [&](float a, float x, float y, float z, float size = 1) {
      scene::Pose p(turned(a, 0, 0, 0, size));
      p.at = {origin[0] + x, origin[1] + y, origin[2] + z};
      return p;
    };
    auto hills = shining(meshes().hills, {}, {.2f, .4f, 1}), cube = shining(meshes().cube, {}, {1, 1, 1}), fan = shining(meshes().fan, {}, {2, 0, 0}, true);
    hills.model[0] = far(.1f, 0, 0, 0, 3), cube.model[0] = far(.7f, 4, 1, 0, .5f), fan.model[0] = far(0, -4, 1, 2);
    for (int k = 0; k < 3; ++k) cube.model[0].turn[k] *= -1;
    const auto d = frame({hills, cube, fan}, glow({body(0, .125f, 8, far(.1f, -4, -4, -1)), body(1, .0625f, 7, far(.2f, 3, 0, -1)), body(2, .0625f, 8, far(0, -6, -1, 1))}, {{0, 0}, {1, 1}, {2, 2}}), origin);
    ASSERT_NO_FATAL_FAILURE(f.frame(d));
    ASSERT_NO_FATAL_FAILURE(expect_as_the_oracle(f));
    for (const auto& [name, ns] : f.w.times) std::printf("[glow] %-28s %7.1f us\n", name.c_str(), double(ns) / 1000);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(GlowGpu, WhereThereIsNoRoomItsCellsAreLarger) {
  PLD_GLOW_OPEN(dev);
  Fixture f(*dev);
  ASSERT_NO_FATAL_FAILURE(f.w.open());
  const auto d = frame({shining(meshes().hills, turned(.1f, 0, 0, 0, 3), {1, 1, 1}), shining(meshes().cube, turned(.7f, 4, 1, 0, .5f), {1, 0, 0})},
                       glow({body(0, .0625f, 8, turned(.1f, -4, -4, -1)), body(1, .0625f, 8, turned(.2f, 3, 0, -1))}, {{0, 0}, {1, 1}}, 100, 1u << 17));
  ASSERT_NO_FATAL_FAILURE(f.frame(d));
  const auto& head = f.at<cells::abi::Head>(0, 1)[0];
  EXPECT_GE(head.growth, 2u);
  EXPECT_LE(head.cells, 100u);
  ASSERT_NO_FATAL_FAILURE(expect_as_the_oracle(f));
  EXPECT_TRUE(tk::noErrors(*dev));
}

// No size holds more bodies than cells: the last cell then has all that is left, and none of the light is lost.
TEST(GlowGpu, MoreBodiesThanCellsLoseNoLight) {
  PLD_GLOW_OPEN(dev);
  Fixture f(*dev);
  ASSERT_NO_FATAL_FAILURE(f.w.open());
  std::vector<scene::Draw3> draws;
  std::vector<scene::Glow::Body> bodies;
  std::vector<scene::Glow::Of> of;
  for (U k = 0; k < 90; ++k) {
    const float x = 1.5f * float(k % 10), y = 1.5f * float(k / 10);
    draws.push_back(shining(meshes().cube, turned(0, x, y, 0, .5f), {1, 1, 1}));
    bodies.push_back(body(k, .25f, 4, turned(0, x - 1, y - 1, -1))), of.push_back({k, k});
  }
  ASSERT_NO_FATAL_FAILURE(f.frame(frame(std::move(draws), glow(std::move(bodies), std::move(of), 64))));
  const Layout l = layout_of(f.shining->room);
  const auto& head = f.at<cells::abi::Head>(l.tree.head, 1)[0];
  EXPECT_LE(head.cells, 64u);
  EXPECT_EQ(head.leaves, head.cells);
  const auto pieces = f.at<abi::Piece>(l.pieces, head.items);
  double all = 0;
  for (const abi::Piece& p : pieces) {
    const auto d = [&](int i, int c) { return double(p.corner[i][c]) - p.corner[0][c]; };
    all += std::hypot(d(1, 1) * d(2, 2) - d(1, 2) * d(2, 1), d(1, 2) * d(2, 0) - d(1, 0) * d(2, 2), d(1, 0) * d(2, 1) - d(1, 1) * d(2, 0)) / 2 * p.light[0];
  }
  EXPECT_GT(all, 0);
  EXPECT_NEAR(f.at<abi::Cell>(l.cells, cells::numbers(f.shining->room))[head.root].light[0], all, 1e-3 * all);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A formula's points are made on the GPU: what it gives off in all is what its own rings of circles add up to.
TEST(GlowGpu, AFormulaShinesAsItIsAtItsMoment) {
  PLD_GLOW_OPEN(dev);
  Fixture f(*dev, 4);
  ASSERT_NO_FATAL_FAILURE(f.w.open());
  scene::Draw3 ring = rays::test::ring(4, .3f, 129, 65);
  ring.model[0] = scene::Pose(rays::test::at(0));
  ring.material.emission = {1, 1, 1};
  ASSERT_NO_FATAL_FAILURE(f.frame(frame({ring}, glow({body(0, .125f, 6, rays::test::at(-3, -3))}, {{0, 0}}))));
  const Layout l = layout_of(f.shining->room);
  const auto& head = f.at<cells::abi::Head>(0, 1)[0];
  const auto& root = f.at<abi::Cell>(l.cells, cells::numbers(f.shining->room))[head.root];
  // A torus of radii 1 + .15 sin t and .35, at the third step of four.
  const double wide = 1 + .15 * std::sin(.6), area = 4 * std::numbers::pi * std::numbers::pi * wide * .35;
  std::printf("[glow] a ring's light %.4f, of a true torus %.4f\n", double(root.light[0]), area);
  EXPECT_NEAR(root.light[0], area, .005 * area);
  EXPECT_NEAR(root.mid[0], 0, 1e-2);
  EXPECT_NEAR(root.mid[2], 0, 1e-2);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::glow
