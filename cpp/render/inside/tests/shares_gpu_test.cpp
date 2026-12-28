// A body's shares as the card finds them, against walks through a ball whose skin is met by arithmetic.
#include <numbers>

#include "palladion/render/inside/shares.h"
#include "world.h"

namespace palladion::render::inside::test {
namespace {
namespace tk = gpu::testkit;
using namespace graph;
using A = std::uint64_t;
using U = std::uint32_t;
using V = std::array<double, 3>;
using V3 = std::array<float, 3>;

struct Mesh {
  std::vector<V3> points;
  std::vector<U> corners;
  Skin skin() const { return {points, corners}; }
};
Mesh ball(float radius, U rings) {
  Mesh m;
  for (U i = 0; i <= rings; ++i)
    for (U j = 0; j <= 2 * rings; ++j) {
      const float a = std::numbers::pi_v<float> * float(i) / float(rings), b = std::numbers::pi_v<float> * float(j) / float(rings);
      m.points.push_back({radius * std::sin(a) * std::cos(b), radius * std::sin(a) * std::sin(b), radius * std::cos(a)});
    }
  for (U i = 0; i < rings; ++i)
    for (U j = 0; j < 2 * rings; ++j) {
      const U a = i * (2 * rings + 1) + j, b = a + 2 * rings + 1;
      m.corners.insert(m.corners.end(), {a, b, b + 1, a, b + 1, a + 1});
    }
  return m;
}

double dot(const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V any_way(std::mt19937_64& dice) {
  std::uniform_real_distribution<double> one(0, 1);
  const double z = 1 - 2 * one(dice), turn = 2 * std::numbers::pi * one(dice), r = std::sqrt(std::max(1 - z * z, 0.));
  return {r * std::cos(turn), r * std::sin(turn), z};
}
/// What light that falls on all of a ball alike, and light that grows with the height, brings to a place at the height `z` of its radius: by colour.
std::array<V, 2> by_hand(double radius, const Stuff& s, double z, U walks) {
  std::mt19937_64 dice(3);
  std::uniform_real_distribution<double> one(0, 1);
  V on;
  for (int c = 0; c < 3; ++c) {
    const double k = s.color[c], q = 4.09712 + 4.20863 * k - std::sqrt(9.59217 + 41.6808 * k + 17.7126 * k * k);
    on[c] = 1 - q * q;
  }
  std::array<V, 2> out{};
  const V n{std::sqrt(1 - z * z), 0, z};
  for (U k = 0; k < walks; ++k) {
    V at{n[0] * radius, 0, n[2] * radius}, way = any_way(dice), carries{1, 1, 1};
    for (int x = 0; x < 3; ++x) way[x] -= n[x] * (1 + 1e-9);
    const double long_ = std::sqrt(dot(way, way));
    for (double& x : way) x /= long_;
    for (;;) {
      const double sum = carries[0] + carries[1] + carries[2], u = one(dice) * sum;
      const int c = u < carries[0] ? 0 : u < carries[0] + carries[1] ? 1 : 2;
      const double far = -std::log(1 - one(dice)) * s.way[c];
      const double b = dot(at, way), end = -b + std::sqrt(std::max(b * b - dot(at, at) + radius * radius, 0.));
      V by{};
      double mean = 0;
      for (int j = 0; j < 3; ++j) by[j] = std::exp(-std::min(far, end) / s.way[j]) * (far < end ? 1 / s.way[j] : 1), mean += carries[j] / sum * by[j];
      for (int j = 0; j < 3; ++j) carries[j] *= by[j] / mean * (far < end ? on[j] : 1);
      for (int x = 0; x < 3; ++x) at[x] += way[x] * std::min(far, end);
      if (far >= end) {
        for (int j = 0; j < 3; ++j) out[0][j] += carries[j] / walks, out[1][j] += carries[j] * (1 + at[2] / radius) / 2 / walks;
        break;
      }
      way = any_way(dice);
      const double most = std::max({carries[0], carries[1], carries[2]});
      if (most < .1) {
        if (one(dice) > .5) break;
        for (double& x : carries) x *= 2;
      }
    }
  }
  return out;
}

void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = "check.read_shares";
  k.stage = Stage::Frame, k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "shares", in.domain = Domain::Data, in.structure = Structure::Records;
  k.inputs = {in};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, raster});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({"check.shares", {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = "check.read_shares", i.id = "read";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.shares", "", {{kSharesForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read shares", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{regions::FrameContext::from(c.frame).producers.inside->bodies.at(0)->whole()}}; };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, regions::FrameContext::from(c.frame).producers.inside->bodies.at(0)->whole()); };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer("check.read_shares", cls, {"read"}, &why)) << why;
}

/// The node's product.
void find(gpu::Device& d, const std::shared_ptr<const Body>& body, std::vector<std::uint8_t>& bytes) {
  view3d::TestStore store(d);
  Registry r;
  register_today_kinds(r), register_engine_forms(r), register_graph_tuning(r), register_shares(r);
  ASSERT_NO_FATAL_FAILURE(register_reader(r));
  std::string why;
  const auto registry = r.freeze(&why);
  ASSERT_TRUE(registry) << why;
  const auto pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
  ASSERT_TRUE(pipelines) << why;
  auto p = builtin_preset("preview", *registry);
  ASSERT_TRUE(p);
  p->settings->output_width = 64, p->settings->output_height = 64, p->settings->shutter_steps = 1;
  const auto preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(preset) << why;
  GraphBuilder g(*registry);
  g.picture(g.add("check.read_shares", {}, {{Input::of(add_shares(g, *body))}}));
  const auto built = g.build();
  ASSERT_TRUE(built.graph) << built.errors.at(0).message;
  const Canonical canon = canonical(*built.graph);
  const Lowered lowered = lower(canon.shape, *preset, *registry);
  ASSERT_TRUE(lowered.plan) << lowered.error;
  regions::Producers producers;
  producers.inside = std::make_shared<const FrameData>(FrameData{{body}});
  const regions::FrameContext data(std::make_shared<scene::FrameDescription>(), *p->settings, {}, producers);
  LocalCapacityTable capacities;
  InstanceContext ctx;
  ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get(), ctx.registry = registry, ctx.preset = &*preset, ctx.capacities = &capacities;
  ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context();
  ctx.time_each_pass = true;
  LocalResolver resolver(d, d.derivedBudget());
  ctx.resolver = &resolver;
  const Instantiated made = instantiate(ctx);
  ASSERT_TRUE(made.instance) << made.error;
  std::vector<std::pair<std::string, A>> times;
  bool again = false;
  ASSERT_NO_FATAL_FAILURE(sky::test::run(d, *made.instance, ctx, capacities, bytes, again, &times));
  ASSERT_FALSE(again);
  double all = 0, longest = 0;
  for (const auto& [name, ns] : times) all += double(ns) / 1e6, longest = std::max(longest, double(ns) / 1e6);
  std::printf("[inside] %u places, %u passes in %.0f ms, the longest %.1f\n", body->head().places, U(times.size()), all, longest);
}

TEST(InsideGpu, SharesAreWhatWalksThroughABallSay) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  constexpr float kRadius = .012f;
  const Stuff wax{{.0045f, .0026f, .0014f}, {.93f, .80f, .58f}, 0};
  const Mesh m = ball(kRadius, 64);
  const auto body = Body::of(m.skin(), wax);
  ASSERT_TRUE(body);
  std::vector<std::uint8_t> bytes, second;
  ASSERT_NO_FATAL_FAILURE(find(*dev, body, bytes));
  ASSERT_EQ(bytes.size(), body->whole());
  EXPECT_EQ(std::memcmp(bytes.data(), body->bytes.data(), body->bytes.size()), 0);
  const Body::Head& h = body->head();
  const auto* nodes = reinterpret_cast<const Places::Node*>(bytes.data() + 4ull * h.nodes);
  const auto* rows = reinterpret_cast<const std::array<U, 2>*>(bytes.data() + 4ull * h.rows);
  const auto told = [&](U row, U& many) {
    std::array<V, 2> out{};
    many = 0;
    for (U k = 0; k < h.entries && rows[h.entries * row + k][0] != ~0u; ++k, ++many) {
      const auto [whose, w] = rows[h.entries * row + k];
      EXPECT_LT(whose, h.level[Places::kLevels]);
      const double scale = std::exp2(double(w >> 27) - 33);
      for (U c = 0; c < 3; ++c) out[0][c] += (w >> 9 * c & 511) * scale, out[1][c] += (w >> 9 * c & 511) * scale * (1 + nodes[whose].at[2] / kRadius) / 2;
    }
    return out;
  };
  double off = 0;
  U seen = 0;
  for (const double z : {-.95, -.5, 0., .4, .9}) {
    // The rows of the places about that height; the ball is the same all about.
    std::array<V, 2> mean{};
    U n = 0, many = 0, entries = 0;
    for (U i = 0; i < h.places; ++i) {
      if (std::abs(nodes[i].at[2] / kRadius - z) > .04) continue;
      const auto one = told(i, many);
      for (int k = 0; k < 2; ++k) for (int c = 0; c < 3; ++c) mean[k][c] += one[k][c];
      ++n, entries += many;
    }
    ASSERT_GT(n, 4u);
    const auto want = by_hand(kRadius, wax, z, 200000);
    std::printf("[inside] at %.2f, %u places of %u entries:", z, n, entries / n);
    for (int k = 0; k < 2; ++k)
      for (int c = 0; c < 3; ++c) {
        std::printf(" %.3f (%.3f)", mean[k][c] / n, want[k][c]);
        EXPECT_NEAR(mean[k][c] / n, want[k][c], .012) << k << c;
        off += std::pow(mean[k][c] / n - want[k][c], 2), ++seen;
      }
    std::printf("\n");
  }
  std::printf("[inside] off by %.4f\n", std::sqrt(off / seen));
  ASSERT_NO_FATAL_FAILURE(find(*dev, body, second));
  EXPECT_EQ(bytes, second);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::inside::test
