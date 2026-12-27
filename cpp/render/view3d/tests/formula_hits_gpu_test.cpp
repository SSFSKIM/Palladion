// What a formula answers where a kernel of the engine's asks for a place on its surface (exprnodes/place.h), by the interpreter
// and by its own instructions, and where shaders/view3d/surface_place.slang moves a line's hit on it: against the formula on
// the CPU in double. What engine.surfaces makes of both is surfaces_gpu_test's.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <random>
#include <unistd.h>

#include "../src/formula_hits.h"
#include "fixtures.h"
#include "palladion/eval/expr_program.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/exprnodes/place.h"
#include "palladion/shaders/pld_view3d_place_check_shaders.h"

namespace palladion::render::view3d::test {
namespace {
namespace tk = gpu::testkit;
namespace en = exprnodes;
using U = std::uint32_t;
using A = std::uint64_t;
using V = std::array<double, 3>;
V operator-(V a, V b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V operator+(V a, V b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V operator*(V a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
double dot(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(V a, V b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(V a) { return std::sqrt(dot(a, a)); }
V unit(V a) { return a * (1 / length(a)); }

// place_check.slang's.
struct Ask {
  float from[3], way[3], uv[2], low[2], high[2], aside[2], t, along, pixel, side;
  U moment, steps;
};
struct Told {
  U what, asked;
  float uv[2], t, normal[3], other[3];
};
struct Push {
  A shaded, places, asks, leaves, aux, stand, told;
  U count, stride;
};
static_assert(sizeof(Push) == check::push::place_check::g::size);
enum : U { Triangles, Drawn, Moved };

// One pass over what `in` holds, whose words come back.
struct Bench {
  gpu::Device& d;
  std::vector<std::byte> operator()(const std::shared_ptr<const gpu::ShaderModule>& module, const char* entry, const std::vector<std::vector<std::byte>>& in,
                                    std::size_t bytes, const std::function<Push(std::span<const A>, A)>& push_of, U groups) const {
    std::vector<std::byte> out(bytes);
    run(module, entry, in, push_of, groups, out);
    return out;
  }
  void run(const std::shared_ptr<const gpu::ShaderModule>& module, const char* entry, const std::vector<std::vector<std::byte>>& in,
           const std::function<Push(std::span<const A>, A)>& push_of, U groups, std::vector<std::byte>& out) const {
    const auto pipe = d.computePipeline(gpu::ComputePipelineDesc{module, entry, module->id + entry});
    ASSERT_TRUE(pipe) << module->id << " " << entry;
    const U n = U(in.size());
    gpu::PassGraph graph;
    for (U i = 0; i < n; ++i) graph.slots.push_back({.memory = gpu::Memory::Stream, .key = i + 1, .bytes = std::max<A>(in[i].size(), 16), .texture = {}});
    graph.slots.push_back({.memory = gpu::Memory::Scratch, .key = 80, .bytes = out.size(), .texture = {}});
    graph.slots.push_back({.memory = gpu::Memory::Readback, .key = 90, .bytes = out.size(), .texture = {}});
    for (U i = 0; i < n; ++i) graph.uses.push_back({i, gpu::Access::Read, gpu::kStageCompute});
    graph.uses.push_back({n, gpu::Access::Write, gpu::kStageCompute});
    graph.uses.push_back({n, gpu::Access::Read, gpu::kStageCopy}), graph.uses.push_back({n + 1, gpu::Access::Write, gpu::kStageCopy});
    graph.passes = {{gpu::PassKind::Compute, 0, n + 1}, {gpu::PassKind::Copy, n + 1, 2}};
    graph.lists = {{0, 2}};
    graph.segments = {{0, 1}};
    auto frame = tk::admit(d, graph);
    ASSERT_TRUE(frame);
    for (U i = 0; i < n; ++i) std::memcpy(frame->stream(i + 1, graph.slots[i].bytes).bytes.data(), in[i].data(), in[i].size());
    auto rec = d.record(frame, graph);
    ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
    auto* e = rec->list(0)->compute(0);
    ASSERT_TRUE(e) << rec->refusal();
    std::vector<A> at;
    for (U i = 0; i < n; ++i) at.push_back(e->address(i));
    const Push push = push_of(at, e->address(n));
    e->dispatch(pipe.get(), &push, sizeof push, groups);
    e->end();
    ASSERT_TRUE(rec->list(0)->copy(1, 0, 0, out.size())) << rec->refusal();
    ASSERT_TRUE(rec->list(0)->end()) << rec->refusal();
    bool read = false;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      const auto data = raw->readback(n + 1);
      if (data.size() >= out.size()) std::memcpy(out.data(), data.data(), out.size()), read = true;
    });
    const gpu::SegmentRef part{rec, 0};
    const auto done = d.wait(d.submit({&part, 1}));
    EXPECT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
    frame->release();
    EXPECT_TRUE(read);
  }
};
template <class T>
std::vector<std::byte> bytes_of(const std::vector<T>& v) {
  const auto b = std::as_bytes(std::span(v));
  return {b.begin(), b.end()};
}
template <class T>
std::vector<T> as(const std::vector<std::byte>& b) {
  std::vector<T> out(b.size() / sizeof(T));
  std::memcpy(out.data(), b.data(), out.size() * sizeof(T));
  return out;
}

// A formula as a package has it, and who answers for it.
struct Answers {
  en::test::Resources resources;
  std::shared_ptr<const en::Package> package;
  const en::Surface* surface = nullptr;
  explicit Answers(const en::test::SurfaceCase& c) {
    const ir::Hash h = resources.add(c.graph);
    package = en::Package::open([&](const ir::Hash& of) { return std::span<const std::uint8_t>(resources.bytes.at(of)); }, {{h, c.outputs}});
    surface = package->find(h, c.outputs);
    EXPECT_TRUE(surface && surface->lowered) << c.name;
  }
  std::shared_ptr<const gpu::ShaderModule> module(bool tape) const { return tape ? check::place_check_tape() : en::place_module(*check::place_check(), *surface->lowered); }
  std::vector<std::byte> aux(bool tape) const {
    const en::Auxiliary a(std::span(&surface, 1), tape, 0);
    std::vector<std::byte> out(std::max<A>(4 * a.words, 16));
    a.write(out.data());
    return out;
  }
};

bool valid(const std::vector<std::uint8_t>& words, std::string& said) {
  const auto path = std::filesystem::temp_directory_path() / ("pld-place-" + std::to_string(::getpid()) + ".spv");
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(words.data()), std::streamsize(words.size()));
  FILE* p = ::popen((std::string("\"") + PLD_SPIRV_VAL + "\" --target-env vulkan1.3 \"" + path.string() + "\" 2>&1").c_str(), "r");
  if (!p) return false;
  for (char buf[512]; std::fgets(buf, sizeof buf, p);) said += buf;
  const int rc = ::pclose(p);
  std::filesystem::remove(path);
  return rc == 0;
}

TEST(FormulaPlace, AKernelWithAFormulasOwnInstructionsIsValid) {
  U n = 0;
  for (const auto& c : en::test::corpus_cases()) {
    const Answers a(c);
    if (!a.surface || !a.surface->lowered) continue;
    std::string said;
    EXPECT_TRUE(valid(a.module(false)->spirv, said)) << c.name << ": " << said;
    ++n;
  }
  EXPECT_GT(n, 20u);
}

// Two surfaces of one structure, whose operations differ since the constants of one are all the same: the bound on operations lies
// between them, and what each gets doesn't depend on the other being there.
TEST(FormulaPlace, ASurfacesHitsAreItsOwnWhoeverStandsBesideIt) {
  en::test::Resources resources;
  const auto made = [&](std::uint32_t trips, bool alike) {
    eval::Builder b;
    const auto u = b.param(0), v = b.param(1);
    auto z = b.loop(trips, {u}, [&](eval::E, std::span<const eval::E> s) { return std::vector<eval::E>{s[0] * v}; })[0];
    for (int k = 0; k < 40; ++k) z = k % 2 ? z * (alike ? 1.5 : 1.5 + k) : z + (alike ? 1.5 : 1.5 + k);
    const ir::Hash h = resources.add(b.graph);
    return en::SurfaceKey{h, {u.id, v.id, z.id}};
  };
  const auto open = [&](std::vector<en::SurfaceKey> keys) {
    return en::Package::open([&](const ir::Hash& of) { return std::span<const std::uint8_t>(resources.bytes.at(of)); }, keys);
  };
  const auto operations = [&](std::uint32_t trips, bool alike) { return open({made(trips, alike)})->surfaces()[0].operations; };
  constexpr std::uint64_t kMost = 16'384;  // formula_hits.cpp's
  const std::uint64_t base = operations(1, true), more = operations(2, true) - base;
  const std::uint32_t trips = std::uint32_t(1 + (kMost - base) / more);
  ASSERT_LE(operations(trips, true), kMost);
  ASSERT_GT(operations(trips, false), kMost);
  const en::SurfaceKey less = made(trips, true), past = made(trips, false);
  const auto answers = [&](const std::vector<en::SurfaceKey>& keys) {
    const auto package = open(keys);
    const FormulaHits hits = FormulaHits::kernels(*package);
    std::vector<bool> out;
    for (const en::Surface& s : package->surfaces()) out.push_back(hits.answers(s).has_value());
    return out;
  };
  {
    const auto both = open({less, past});
    ASSERT_EQ(both->surfaces()[0].structure, both->surfaces()[1].structure);
  }
  EXPECT_EQ(answers({less}), std::vector<bool>({true}));
  EXPECT_EQ(answers({past}), std::vector<bool>({false}));
  EXPECT_EQ(answers({less, past}), std::vector<bool>({true, false}));
  EXPECT_EQ(answers({past, less}), std::vector<bool>({false, true}));
}

// Loops one after another hold little: a variable of a later one is not held during the ones before it, though a function names
// all of its variables at its head.
TEST(FormulaPlace, AHundredLoopsInARowHoldAsLittleAsAFew) {
  const auto held = [](int loops) {
    eval::Builder b;
    const auto u = b.param(0), v = b.param(1);
    auto z = u;
    for (int k = 0; k < loops; ++k) z = b.loop(3, {z}, [&](eval::E i, std::span<const eval::E> s) { return std::vector<eval::E>{s[0] * v + i * (.1 * k + 1)}; })[0];
    const Answers a(en::test::make_case("loops", std::move(b), {u.id, v.id, z.id}, 8, 8, {0, 1, 0, 1}, {}));
    const en::PlaceCost cost = en::place_cost(*a.module(false));
    EXPECT_EQ(en::place_cost(*a.module(false), cost.instructions - 1).held, 0u);
    EXPECT_EQ(en::place_cost(*a.module(false), cost.instructions).held, cost.held);
    return cost.held;
  };
  EXPECT_LE(held(100), held(4) + 4);
}

TEST(FormulaPlaceGpu, BothEvaluatorsAnswerWithTheFormulasPlaceAndSlopes) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "for engine.surfaces, which is Vulkan's";
  std::mt19937_64 random(1);
  std::uint64_t decided = 0, undecided = 0;
  for (const auto& c : en::test::corpus_cases()) {
    const Answers a(c);
    if (!a.surface || !a.surface->lowered) continue;
    std::string error;
    const auto program = eval::Program::compile(c.graph, c.outputs, 2, error);
    ASSERT_TRUE(program) << c.name << ": " << error;
    double time = 0;
    std::vector<double> reads;
    const expr::Lowered& l = *a.surface->lowered;
    for (U n = 0; n < l.graph.nodes.size(); ++n) {
      if (l.leaf_slot[n] == expr::kNone) continue;
      const double value = c.leaves[l.leaf_slot[n]];
      if (l.graph.nodes[n].op == eval::ExprOp::Time) time = value;
      if (l.graph.nodes[n].op != eval::ExprOp::Read) continue;
      if (reads.size() <= l.graph.nodes[n].index) reads.resize(l.graph.nodes[n].index + 1);
      reads[l.graph.nodes[n].index] = value;
    }
    std::vector<float> places;
    for (U i = 0; i < 128; ++i)
      for (int k = 0; k < 2; ++k) places.push_back(std::uniform_real_distribution<float>(c.domain[2 * k], c.domain[2 * k + 1])(random));
    for (const bool tape : {true, false}) {
      if (tape && a.surface->tape.empty()) continue;
      const auto got = as<float>(Bench{*dev}(a.module(tape), "csPlaces", {bytes_of(places), bytes_of(c.leaves), a.aux(tape)}, 128 * 36,
                                             [&](std::span<const A> at, A told) { return Push{0, at[0], 0, at[1], at[2], 0, told, 128, l.leaf_count}; }, 2));
      U wrong = 0;
      for (U i = 0; i < 128; ++i) {
        const double params[2] = {places[2 * i], places[2 * i + 1]};
        std::array<eval::Dual, 3> v;
        std::array<eval::Err, 3> e;
        eval::Decisions near;
        near.near_margin = 0x1p-16;
        program->bound({time, params, reads}, v, e, &near);
        const auto agrees = [&](int which) {
          double most = 0, worst = 0, room = 0;
          bool number = true;
          for (int k = 0; k < 3; ++k) {
            const double want = which ? v[k].d[which - 1] : v[k].v, off = which ? e[k].d[which - 1] : e[k].v;
            most = std::max(most, std::abs(want)), room = std::max(room, off), worst = std::max(worst, std::abs(got[9 * i + 3 * which + k] - want)), number &= std::isfinite(got[9 * i + 3 * which + k]);
          }
          return number && worst <= std::max((which ? 1e-3 : 1e-4) * most, 2 * room) + 1e-7;
        };
        bool known = near.near.empty();
        for (int k = 0; k < 3; ++k)
          for (const double x : {v[k].v, v[k].d[0], v[k].d[1], e[k].v, e[k].d[0], e[k].d[1]}) known &= std::isfinite(x) && !e[k].unbounded;
        if (!known) {
          ++undecided;
          continue;
        }
        ++decided;
        for (int which = 0; which < 3; ++which)
          if (!agrees(which) && ++wrong <= 3)
            ADD_FAILURE() << c.name << (tape ? " tape" : " kernel") << " at " << params[0] << ", " << params[1] << ": " << (which == 0 ? "place" : which == 1 ? "slope by u" : "slope by v") << " "
                          << got[9 * i + 3 * which] << " " << got[9 * i + 3 * which + 1] << " " << got[9 * i + 3 * which + 2];
      }
    }
  }
  std::printf("[places] %llu decided, %llu not\n", static_cast<unsigned long long>(decided), static_cast<unsigned long long>(undecided));
  EXPECT_GT(decided, 5 * undecided);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where a sine, a tangent or a sinh is divided again it keeps its digits near 0: `sin(r) / r` reads it at the middle of a ripple,
// and its slope divides what it is off by twice. Without codegen.cpp's odd_value and the interpreter's this fails on NVIDIA alone
// (an L4 with driver 615.71): its own are 0 below 4e-7 and off by 3e-3 of their value at 4e-5; its arcsine and arctangent are
// right there. lavapipe passes either way.
TEST(FormulaPlaceGpu, ASmallSineThatIsDividedKeepsItsDigits) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "for engine.surfaces, which is Vulkan's";
  using Op = eval::ExprOp;
  std::vector<float> places;
  for (double x = .2; x > 1e-21; x /= 1.7) places.push_back(float(x)), places.push_back(0), places.push_back(-float(x)), places.push_back(0);
  const U count = U(places.size() / 2);
  struct Row {
    const char* name;
    std::function<eval::E(eval::Builder&, eval::E)> of;
    double (*want)(double);
    int slope;  // 0: the value, 1: how it changes with u
    double (*room)(double) = [](double x) { return 5e-6 * std::abs(x); };
  };
  const auto call = [](Op op) { return [op](eval::Builder& b, eval::E x) { return b.op(op, x); }; };
  const auto over = [](Op op) { return [op](eval::Builder& b, eval::E x) { return b.op(op, x) / x; }; };  // by its argument
  const auto sinc = [](double x) { return std::sin(x) / x; };
  const auto near = [](double x) { return 3e-5 * std::abs(x); };  // the drivers' own: lavapipe's are off by 2e-5
  const auto close = [](double) { return 5e-6; };
  const Row rows[] = {
      {"asin", call(Op::Asin), [](double x) { return std::asin(x); }, 0},
      {"atan", call(Op::Atan), [](double x) { return std::atan(x); }, 0, near},
      {"atan2", [](eval::Builder& b, eval::E x) { return b.op(Op::Atan2, x, b.constant(1)); }, [](double x) { return std::atan(x); }, 0, near},
      {"sin(r) / r", over(Op::Sin), sinc, 0, close},
      {"tan(r) / r", over(Op::Tan), [](double x) { return std::tan(x) / x; }, 0, close},
      {"sinh(r) / r", over(Op::Sinh), [](double x) { return std::sinh(x) / x; }, 0, close},
      {"r / sin(r)", [](eval::Builder&, eval::E x) { return x / eval::sin(x); }, [](double x) { return x / std::sin(x); }, 0, close},
      {"(sin(r) 3 - r) / 2 / r", [](eval::Builder&, eval::E x) { return (eval::sin(x) * 3.0 - x) / 2.0 / x; },
       [](double x) { return (std::sin(x) * 3 - x) / 2 / x; }, 0, [](double) { return 1e-5; }},
      {"sin(r) (1 / r)", [](eval::Builder&, eval::E x) { return eval::sin(x) * (1.0 / x); }, sinc, 0, close},
      {"sin(r) r^-1", [](eval::Builder& b, eval::E x) { return eval::sin(x) * eval::pow(eval::abs(x), b.constant(-1)); },
       [](double x) { return std::sin(x) / std::abs(x); }, 0, [](double) { return 5e-5; }},
      {"a loop's sum of sin(r), / r", [](eval::Builder& b, eval::E x) {
         return b.loop(2, {b.constant(0)}, [&](eval::E k, std::span<const eval::E> s) { return std::vector<eval::E>{s[0] + eval::sin(x) * (k + 1.0)}; })[0] / x;
       }, [](double x) { return 3 * std::sin(x) / x; }, 0, [](double) { return 1.5e-5; }},
      // What rounding to 32 bits leaves of it is some 1e-7 / r, and an L4's sine above the bound of odd_value 1e-4; with that sine
      // below it too, the slope is off by 5e-2 at 2e-3 and by 12 at 1e-4.
      {"the slope of sin(r) / r", over(Op::Sin),
       [](double x) { return std::abs(x) < 1e-3 ? -x / 3 : (std::cos(x) - std::sin(x) / x) / x; }, 1, [](double x) { return 1.5e-4 + 3e-7 / std::abs(x); }},
  };
  for (const Row& r : rows) {
    eval::Builder b;
    const auto u = b.param(0), v = b.param(1);
    const std::array<U, 3> out{r.of(b, u).id, v.id, u.id};
    const Answers a(en::test::make_case(r.name, std::move(b), out, 4, 4, {-1, 1, 0, 1}, {}));
    for (const bool tape : {true, false}) {
      const auto got = as<float>(Bench{*dev}(a.module(tape), "csPlaces", {bytes_of(places), std::vector<std::byte>(16), a.aux(tape)}, count * 36,
                                             [&](std::span<const A> at, A told) { return Push{0, at[0], 0, at[1], at[2], 0, told, count, 0}; }, (count + 63) / 64));
      for (U i = 0; i < count; ++i) {
        const double x = places[2 * i];
        EXPECT_NEAR(got[9 * i + 3 * r.slope], r.want(x), r.room(x)) << r.name << (tape ? ", tape" : ", kernel") << " at " << x;
      }
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A sheet in waves that travel, over a square of 2 metres, and the same in double.
en::test::SurfaceCase waves() {
  eval::Builder b;
  const auto x = b.param(0) * 2.0 - 1.0, y = b.param(1) * 2.0 - 1.0;
  const auto q = 5.0 * x + 2.0 * y - b.time(), r = 9.0 * y - 3.0 * x + 2.0 * b.time();
  const std::array<U, 3> out{(x - 0.04 * eval::sin(q)).id, y.id, (0.06 * eval::cos(q) + 0.02 * eval::cos(r)).id};
  return en::test::make_case("waves", std::move(b), out, 32, 32, {0, 1, 0, 1}, {.3f, .9f});
}
struct Place {
  V at, u, v;
};
Place wave(double u, double v, double t) {
  const double x = u * 2 - 1, y = v * 2 - 1, q = 5 * x + 2 * y - t, r = 9 * y - 3 * x + 2 * t;
  const double qz = -.06 * std::sin(q), rz = -.02 * std::sin(r), qx = -.04 * std::cos(q);
  return {{x - .04 * std::sin(q), y, .06 * std::cos(q) + .02 * std::cos(r)}, {2 + 10 * qx, 0, 10 * qz - 6 * rz}, {4 * qx, 2, 4 * qz + 18 * rz}};
}
// A turn about z, a stretch along x, and a step aside.
constexpr float kStand[12] = {.8f * 1.5f, .6f * 1.5f, 0, -.6f, .8f, 0, 0, 0, 1, .3f, -.2f, .5f};
V stood(V p, bool way = false) {
  V o{};
  for (int a = 0; a < 3; ++a) o[a] = kStand[a] * p[0] + kStand[3 + a] * p[1] + kStand[6 + a] * p[2] + (way ? 0 : kStand[9 + a]);
  return o;
}
Place stood_wave(double u, double v, double t) {
  const Place p = wave(u, v, t);
  return {stood(p.at), stood(p.u, true), stood(p.v, true)};
}
constexpr double kTimes[2] = {.3f, .9f};
constexpr double kPixel = 1e-3;

// A line that meets the triangle of a grid of 32 by 32 at random, as a pixel's or a ray's does.
struct Shot {
  Ask ask;
  V from, way;
};
Shot shot(std::mt19937_64& random, double least_into) {
  std::uniform_real_distribution<double> one(0, 1);
  constexpr double cell = 1. / 31;
  for (;;) {
    const int i = int(one(random) * 27) + 2, j = int(one(random) * 27) + 2;
    double s = one(random), t = one(random);
    if (s + t > 1) s = 1 - s, t = 1 - t;
    const U moment = one(random) < .5;
    const double now = kTimes[moment];
    const V a = stood_wave(i * cell, j * cell, now).at, b = stood_wave((i + 1) * cell, j * cell, now).at, c = stood_wave((i + 1) * cell, (j + 1) * cell, now).at;
    const V on = a * (1 - s - t) + b * s + c * t, n = unit(cross(b - a, c - a));
    const V way = unit({one(random) * 2 - 1, one(random) * 2 - 1, one(random) * 2 - 1});
    if (std::abs(dot(n, way)) < least_into) continue;
    const double far = 4;
    Shot out{{}, on - way * far, way};
    for (int k = 0; k < 3; ++k) out.ask.from[k] = float(out.from[k]), out.ask.way[k] = float(way[k]);
    out.ask.uv[0] = float((i + s + t) * cell), out.ask.uv[1] = float((j + t) * cell);
    for (int k = 0; k < 2; ++k) out.ask.high[k] = 1, out.ask.aside[k] = float(2 * cell);
    out.ask.t = float(far), out.ask.along = .04f, out.ask.pixel = float(kPixel), out.ask.side = dot(n, way) < 0 ? 1.f : -1.f, out.ask.moment = moment, out.ask.steps = 2;
    return out;
  }
}
// Where it meets the waves, from where the triangle has it.
struct Truth {
  double u, v, t;
  V normal;
  bool found;
};
Truth meets(const Shot& s) {
  double u = s.ask.uv[0], v = s.ask.uv[1], t = s.ask.t, now = kTimes[s.ask.moment];
  V n{};
  for (int k = 0; k < 40; ++k) {
    const Place p = stood_wave(u, v, now);
    n = cross(p.u, p.v);
    const double by = -dot(n, s.from + s.way * t - p.at) / dot(n, s.way);
    const V gap = s.from + s.way * (t + by) - p.at;
    u += dot(cross(gap, p.v), n) / dot(n, n), v += dot(cross(p.u, gap), n) / dot(n, n), t += by;
  }
  return {u, v, t, unit(n), length(stood_wave(u, v, now).at - s.from - s.way * t) < 1e-9};
}

struct FormulaHitsGpu : ::testing::Test {
  std::unique_ptr<gpu::Device> d;
  Answers a{waves()};
  void SetUp() override {
    std::string why;
    d = tk::open(tk::options(), &why);
    if (!d) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (!tk::runsKernels(*d)) GTEST_SKIP() << tk::kRunsNoKernels;
    if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "for engine.surfaces, which is Vulkan's";
  }
  void TearDown() override {
    if (!d) return;
    EXPECT_TRUE(tk::noErrors(*d));
    tk::drain(d);
  }
  std::vector<Told> move(const std::vector<Ask>& asks, bool tape) {
    const auto c = waves();
    return as<Told>(Bench{*d}(a.module(tape), "csMoved", {bytes_of(asks), bytes_of(c.leaves), a.aux(tape), bytes_of(std::vector<float>(std::begin(kStand), std::end(kStand)))}, asks.size() * sizeof(Told),
                              [&](std::span<const A> at, A told) { return Push{0, 0, at[0], at[1], at[2], at[3], told, U(asks.size()), a.surface->lowered->leaf_count}; }, U(asks.size() + 63) / 64));
  }
};

TEST_F(FormulaHitsGpu, ALinesHitIsMovedToWhereItMeetsTheFormula) {
  std::mt19937_64 random(7);
  std::vector<Shot> shots;
  std::vector<Ask> asks;
  for (U i = 0; i < 4096; ++i) shots.push_back(shot(random, .25)), asks.push_back(shots.back().ask);
  for (const bool tape : {true, false}) {
    const auto got = move(asks, tape);
    U settled = 0, wrong = 0, steps[4]{};
    double drawn_tilt = 0, moved_tilt = 0;
    for (std::size_t i = 0; i < got.size(); ++i) {
      const Told& g = got[i];
      const Truth t = meets(shots[i]);
      ASSERT_TRUE(t.found);
      ASSERT_LE(g.asked, 3u);
      ++steps[g.asked];
      const V at = stood_wave(g.uv[0], g.uv[1], kTimes[1 - asks[i].moment]).at;
      for (int k = 0; k < 3; ++k) EXPECT_NEAR(g.other[k], at[k], 1e-6);  // the same point of the sheet at the other moment
      if (g.what != Moved) continue;
      ++settled;
      const V n = unit({g.normal[0], g.normal[1], g.normal[2]});
      const Place from = stood_wave(asks[i].uv[0], asks[i].uv[1], kTimes[asks[i].moment]);
      moved_tilt = std::max(moved_tilt, length(n - t.normal)), drawn_tilt = std::max(drawn_tilt, length(unit(cross(from.u, from.v)) - t.normal));
      // Half a pixel is as far as it may still be; the slopes change by less than 30 a metre here.
      wrong += std::abs(g.t - t.t) > 4 * kPixel || length(n - t.normal) > 30 * kPixel;
    }
    std::printf("[moved] %s: %u of %zu settled, asked once %u, twice %u, three times %u; normals off by %.5f at most, %.5f where the triangles have them\n", tape ? "tape" : "kernel", settled, got.size(),
                steps[1], steps[2], steps[3], moved_tilt, drawn_tilt);
    EXPECT_GT(settled, got.size() * 99 / 100);
    EXPECT_EQ(wrong, 0u);
    EXPECT_LT(moved_tilt, drawn_tilt / 8);
  }
}

TEST_F(FormulaHitsGpu, AHitThatFindsNoPlaceStaysWhereItsTriangleHasIt) {
  std::mt19937_64 random(11);
  std::vector<Ask> asks;
  std::vector<U> want;
  std::vector<const char*> why;
  const auto add = [&](const char* name, U what, const std::function<void(Ask&, const Shot&)>& change) {
    for (U i = 0; i < 64; ++i) {
      const Shot s = shot(random, .5);
      Ask a = s.ask;
      a.pixel = 1e-7f;  // so that every one of them is to be moved
      change(a, s);
      asks.push_back(a), want.push_back(what), why.push_back(name);
    }
  };
  add("past the range", Drawn, [](Ask& a, const Shot&) { for (int k = 0; k < 2; ++k) a.low[k] = a.uv[k], a.high[k] = a.uv[k]; });
  add("too far aside", Drawn, [](Ask& a, const Shot&) { a.aside[0] = a.aside[1] = 0; });
  add("too far along", Drawn, [](Ask& a, const Shot&) { a.along = 0; });
  add("along the surface", Drawn, [](Ask& a, const Shot&) {
    // In the plane of its slopes, but for a hair to the side that it shows, and a little off it.
    const Place p = stood_wave(a.uv[0], a.uv[1], kTimes[a.moment]);
    const V n = unit(cross(p.u, p.v)), way = unit(unit(p.u) - n * 2e-4);
    for (int k = 0; k < 3; ++k) a.way[k] = float(way[k]), a.from[k] = float(p.at[k] + n[k] * .01 - way[k] * a.t);
    a.side = 1;
  });
  add("from behind", Triangles, [](Ask& a, const Shot&) { a.side = -a.side; });
  add("no number", Triangles, [](Ask& a, const Shot&) { a.uv[0] = std::numeric_limits<float>::quiet_NaN(); });
  for (const bool tape : {true, false}) {
    const auto got = move(asks, tape);
    U wrong = 0;
    for (std::size_t i = 0; i < got.size(); ++i) {
      const Told& g = got[i];
      bool ok = g.what == want[i];
      if (want[i] == Drawn) {
        const Place p = stood_wave(asks[i].uv[0], asks[i].uv[1], kTimes[asks[i].moment]);
        ok &= g.uv[0] == asks[i].uv[0] && g.uv[1] == asks[i].uv[1] && g.t == asks[i].t && length(unit({g.normal[0], g.normal[1], g.normal[2]}) - unit(cross(p.u, p.v))) < 1e-5;
      }
      if (!ok && ++wrong <= 8) ADD_FAILURE() << (tape ? "tape, " : "kernel, ") << why[i] << ": " << g.what << " for " << want[i] << " after " << g.asked;
    }
  }
}

}  // namespace
}  // namespace palladion::render::view3d::test
