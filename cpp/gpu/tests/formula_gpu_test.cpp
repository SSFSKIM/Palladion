// A formula's functions and steps (shaders/formula/palladion/formula/) as a kernel computes them against the processor's, word
// for word: a curve that a kernel makes has the points that the processor would give it. Run through run_battery.sh.
//   PALLADION_FORMULA_EVERY=sqrt  every float for that function and no other of one number, in place of one in 251 for
//                                 each; `all` for every function
//   PALLADION_GPU_COST=1       what each function costs beside the driver's own
#include "battery/battery.h"

#include <cmath>
#include <cstdlib>
#include <random>
#include <thread>

#include "palladion/formula/steps.h"
#include "palladion/shaders/pld_formula_check_shaders.h"

namespace palladion::gpu::battery {
namespace {
namespace f = palladion::formula;

struct Push {
  uint64_t out = 0, in = 0;
  uint32_t n = 0, function = 0, first = 0, step = 0;
};
static_assert(sizeof(Push) == f::check::push::formula_check::gCheck::size);

constexpr uint32_t kN = 1u << 21;

using Words = std::vector<uint32_t>;
Words words(const std::vector<uint8_t>& b) {
  Words w(b.size() / 4);
  std::memcpy(w.data(), b.data(), b.size());
  return w;
}

// The first word that differs and isn't a NaN on both sides, or none.
template <class Inputs, class Value>
void compare(const std::string& name, const Words& got, const Inputs& inputs, const Value& value) {
  std::vector<std::thread> threads;
  std::mutex m;
  uint64_t wrong = 0;
  std::string first;
  const size_t parts = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
  for (size_t p = 0; p < parts; ++p)
    threads.emplace_back([&, p] {
      for (size_t i = got.size() * p / parts; i < got.size() * (p + 1) / parts; ++i) {
        const float want = f::f32_tidy(value(i));
        if (got[i] == f::asuint(want) || (std::isnan(want) && f::f32_is_nan(f::asfloat(got[i])))) continue;
        std::lock_guard<std::mutex> l(m);
        if (!wrong++) {
          char line[160];
          std::snprintf(line, sizeof line, "%s: %.9g (%08x) for %.9g (%08x)", inputs(i).c_str(), double(f::asfloat(got[i])), got[i],
                        double(want), f::asuint(want));
          first = line;
        }
      }
    });
  for (std::thread& t : threads) t.join();
  EXPECT_EQ(wrong, 0u) << name << " differs, first at " << first;
}
float of_a_plot(uint32_t w) { return (float(w >> 8) * 0x1p-24f - .5f) * 40; }
std::string text(float x) {
  char s[40];
  std::snprintf(s, sizeof s, "%.9g", double(x));
  return s;
}

TEST(Formula, OneNumber) {
  PLD_GPU_OPEN(d, testkit::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Kernels k(*d);
  auto kernel = k.compute(f::check::formula_check(), "csOne");
  ASSERT_TRUE(kernel);
  struct Function {
    const char* name;
    float (*value)(float);
  };
  const Function functions[] = {{"sin", f::f32_sin},   {"cos", f::f32_cos},   {"tan", f::f32_tan},   {"exp", f::f32_exp},   {"log", f::f32_log},
                                {"asin", f::f32_asin}, {"acos", f::f32_acos}, {"atan", f::f32_atan}, {"sinh", f::f32_sinh}, {"cosh", f::f32_cosh},
                                {"tanh", f::f32_tanh}, {"sqrt", f::f32_sqrt}, {"floor", f::f32_floor}, {"ceil", f::f32_ceil}};
  const char* every = std::getenv("PALLADION_FORMULA_EVERY");
  const uint32_t step = every ? 1 : 251;
  Builder b;
  const uint32_t out = b.scratch(kN * 4), back = b.readback(kN * 4);
  const uint32_t run = b.compute({{out, W, kStageCompute}});
  b.copy(out, back);
  const PassGraph g = b.build();
  for (uint32_t i = 0; i < std::size(functions) && !HasFailure(); ++i)
    for (uint64_t first = every && std::string(every) != "all" && std::string(every) != functions[i].name ? uint64_t(1) << 32 : 0; first < uint64_t(1) << 32 && !HasFailure(); first += uint64_t(kN) * step) {
      const auto captured = runGraph(
          *d, g,
          [&](List& l, uint32_t p, Frame&) {
            if (p != run) return l.copy(p, 0, 0, kN * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            const Push w{e->address(0), 0, kN, i, uint32_t(first), step};
            e->dispatch(kernel.get(), &w, sizeof w, kN / 64);
            e->end();
            return true;
          },
          {back});
      ASSERT_EQ(captured.size(), 1u);
      const auto input = [&](size_t j) { return f::f32_tidy(f::asfloat(uint32_t(first) + uint32_t(j) * step)); };
      compare(functions[i].name, words(captured[0]), [&](size_t j) { return text(input(j)); }, [&](size_t j) { return functions[i].value(input(j)); });
    }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// `in` through `entry` once for each function number below `functions`: `each` words an input, `check` the words that came.
void through(const char* entry, const std::vector<float>& in, uint32_t each, uint32_t functions, const std::function<void(uint32_t, const Words&)>& check) {
  PLD_GPU_OPEN(d, testkit::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Kernels k(*d);
  auto kernel = k.compute(f::check::formula_check(), entry);
  ASSERT_TRUE(kernel);
  const uint64_t bytes = uint64_t(kN) * each * 4;
  Builder b;
  const uint32_t from = b.stream(in.size() * 4), out = b.scratch(bytes), back = b.readback(bytes);
  const uint32_t run = b.compute({{from, R, kStageCompute}, {out, W, kStageCompute}});
  b.copy(out, back);
  const PassGraph g = b.build();
  for (uint32_t i = 0; i < functions; ++i) {
    const auto captured = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
          if (p != run) return l.copy(p, 0, 0, bytes);
          PassEncoder* e = l.compute(p);
          if (!e) return false;
          const Push w{e->address(1), e->address(0), kN, i, 0, 0};
          e->dispatch(kernel.get(), &w, sizeof w, kN / 64);
          e->end();
          return true;
        },
        {back}, {}, [&](Frame& frame) { std::memcpy(frame.stream(g.slots[from].key, in.size() * 4).bytes.data(), in.data(), in.size() * 4); });
    ASSERT_EQ(captured.size(), 1u);
    check(i, words(captured[0]));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Formula, TwoNumbers) {
  struct Function {
    const char* name;
    float (*value)(float, float);
  };
  const Function functions[] = {{"add", f::f32_add}, {"sub", f::f32_sub},     {"mul", f::f32_mul}, {"div", f::f32_div}, {"pow", f::f32_pow},
                                {"atan2", f::f32_atan2}, {"mod", f::f32_mod}, {"min", f::f32_min}, {"max", f::f32_max}};
  // Any two floats, two of a plot's size, and a base with a whole number or a half.
  std::vector<float> pairs(2 * size_t(kN));
  std::mt19937_64 random(1);
  for (size_t i = 0; i < kN; ++i) {
    const auto bits = random(), kind = random() % 4;
    float &x = pairs[2 * i], &y = pairs[2 * i + 1];
    x = kind ? of_a_plot(uint32_t(bits)) : f::asfloat(uint32_t(bits));
    y = kind == 0 ? f::asfloat(uint32_t(bits >> 32)) : kind == 1 ? float(int(bits >> 32) % 41) * .5f - 10 : of_a_plot(uint32_t(bits >> 32));
    if (i % 64 == 0) x = 0;
    if (i % 64 == 1) y = 0;
    if (i % 64 == 2) x = std::copysign(HUGE_VALF, x);
    if (i % 64 == 3) y = std::copysign(HUGE_VALF, y);
    if (i % 64 == 4) y = x;
  }
  const auto x = [&](size_t j) { return f::f32_tidy(pairs[2 * j]); };
  const auto y = [&](size_t j) { return f::f32_tidy(pairs[2 * j + 1]); };
  through("csTwo", pairs, 1, std::size(functions), [&](uint32_t i, const Words& got) {
    compare(functions[i].name, got, [&](size_t j) { return text(x(j)) + ", " + text(y(j)); }, [&](size_t j) { return functions[i].value(x(j), y(j)); });
  });
}

// Every operation of a formula, its value and its slope, and a table's.
TEST(Formula, Steps) {
  std::vector<float> in(6 * size_t(kN));
  std::mt19937_64 random(2);
  for (size_t i = 0; i < in.size(); ++i) {
    const auto bits = random();
    in[i] = of_a_plot(uint32_t(bits));
    if (bits >> 60 == 0) in[i] = 0;
    if (bits >> 60 == 1) in[i] = float(int(bits >> 32) % 5);
    if (bits >> 60 == 2 && i % 2 == 0) in[i] *= .025f;  // what asin and acos take
    if (bits >> 60 == 3 && i % 6 == 2) in[i] = in[i - 2];
    if (bits >> 60 == 4) in[i] = f::asfloat(uint32_t(bits));
    if (bits >> 60 == 5) in[i] = std::copysign(HUGE_VALF, in[i]);
    if (bits >> 60 == 6) in[i] *= 0x1p-126f;
  }
  const auto knot = [&](size_t i) { return f::f32_knot(f::f32_tidy(in[i]), f::f32_tidy(in[i + 1])); };
  const auto value = [&](size_t j) {
    const size_t i = j / 2;
    const uint32_t op = i % 41;
    const f::F32Knot y = op == 40 ? f::f32_table(in.data() + 6 * 64, 5, 2, -7, 11, 0.222222224f, knot(6 * i)) : f::f32_step(op, knot(6 * i), knot(6 * i + 2), knot(6 * i + 4));
    return j % 2 ? y.d : y.v;
  };
  through("csSteps", in, 2, 1, [&](uint32_t, const Words& got) {
    compare("a step", got, [&](size_t j) {
      std::string s = std::to_string(j / 2 % 41) + (j % 2 ? "'s slope" : "'s value") + " of";
      for (size_t k = 0; k < 6; ++k) s += " " + text(in[6 * (j / 2) + k]);
      return s;
    }, value);
  });
}

// The time of one evaluation where the GPU has many to make: a loop of them on each of a million threads, less the loop.
TEST(Formula, Cost) {
  if (!std::getenv("PALLADION_GPU_COST")) GTEST_SKIP() << "PALLADION_GPU_COST=1";
  DeviceOptions o = testkit::options();
  o.submissionTiming = true;
  PLD_GPU_OPEN(d, o);
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  ASSERT_TRUE(testkit::unvalidated(*d));
  Kernels k(*d);
  constexpr uint32_t threads = 1u << 20, loops = 256;
  Builder b;
  const uint32_t out = b.scratch(1024 * 4);
  b.compute({{out, W, kStageCompute}});
  const PassGraph g = b.build();
  const auto picoseconds = [&](const std::string& entry) {
    auto kernel = k.compute(f::check::formula_check(), entry);
    double least = 1e30;
    for (int i = 0; i < 12 && kernel; ++i) {
      Completion c;
      RunOptions options;
      options.last = &c;
      runGraph(
          *d, g,
          [&](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            const Push w{e->address(0), 0, threads, 0, 32, loops};
            e->dispatch(kernel.get(), &w, sizeof w, threads / 64);
            e->end();
            return true;
          },
          {}, options);
      least = std::min(least, double(c.gpuEndNs - c.gpuStartNs));
    }
    return least * 1e3 / (double(threads) * loops);
  };
  const double nothing = picoseconds("csNothing");
  std::printf("[formula-cost] %s: %s; the loop %.2f ps\n", testkit::executor().c_str(), d->facts().adapter.c_str(), nothing);
  for (const std::string name : {"Product", "Quotient", "Root", "Sine", "Exp", "Log", "Pow", "Atan2", "Mod"})
    std::printf("[formula-cost] %-8s %7.2f ps, the driver's %7.2f\n", name.c_str(), picoseconds("cs" + name) - nothing,
                picoseconds("cs" + name + "Driver") - nothing);
}
}  // namespace
}  // namespace palladion::gpu::battery
