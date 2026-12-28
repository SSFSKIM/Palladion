// The mean over a width in a formula over numbers on a grid, against sums over the pieces in which they are straight.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <random>

#include "formulas.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/time.h"
#include "palladion/reference/picture.h"
#include "sparing.h"

namespace palladion::reference::scene {
namespace {

namespace S = palladion::schema;

struct Grid1or2 {
  std::vector<eval::GridField::Axis> axes;
  std::uint32_t width = 1;
  S::ColumnKind kind = S::ColumnKind::Number;
  std::vector<double> numbers;
  flatbuffers::DetachedBuffer data, field;
  std::shared_ptr<const eval::GridField> grid;

  static std::vector<double> some(const std::vector<eval::GridField::Axis>& axes, std::uint32_t width, S::ColumnKind kind, std::mt19937& random) {
    std::size_t many = width;
    for (const auto& x : axes) many *= x.count;
    std::uniform_real_distribution<double> any(kind == S::ColumnKind::Light ? .1 : -2, 3);
    std::vector<double> out;
    for (std::size_t i = 0; i < many; ++i) out.push_back(any(random));
    return out;
  }
  Grid1or2(std::vector<eval::GridField::Axis> a, std::uint32_t w, S::ColumnKind k, std::mt19937& random) : Grid1or2(a, some(a, w, k, random), w, k) {}
  Grid1or2(std::vector<eval::GridField::Axis> a, std::vector<double> n, std::uint32_t w = 1, S::ColumnKind k = S::ColumnKind::Number) : axes(std::move(a)), width(w), kind(k), numbers(std::move(n)) {
    S::ColumnDataT d;
    d.doubles = numbers;
    S::SampledFieldT f;
    for (const auto& x : axes) {
      auto& t = *f.axes.emplace_back(std::make_unique<S::FieldAxisT>());
      t.count = x.count, t.first = x.first, t.step = x.step, t.past = x.past;
    }
    auto& c = *f.columns.emplace_back(std::make_unique<S::ColumnT>());
    c.name = "n", c.kind = kind, c.width = width, c.data = std::make_unique<S::ResourceRef>(0);
    flatbuffers::FlatBufferBuilder one, two;
    one.Finish(S::ColumnData::Pack(one, &d)), two.Finish(S::SampledField::Pack(two, &f));
    data = one.Release(), field = two.Release();
    grid = std::make_shared<const eval::GridField>(*flatbuffers::GetRoot<S::SampledField>(field.data()),
                                                  eval::PackageResources{.bytes = [this](std::uint32_t) { return std::span<const std::uint8_t>(data.data(), data.size()); }, .count = 1});
  }
  static std::int64_t within(std::int64_t i, std::int64_t n, S::Spread past) {
    if (past == S::Spread::Pad) return std::clamp<std::int64_t>(i, 0, n - 1);
    const std::int64_t turn = past == S::Spread::Repeat ? n : std::max<std::int64_t>(2 * (n - 1), 1), r = ((i % turn) + turn) % turn;
    return past == S::Spread::Repeat ? r : std::min(r, turn - r);
  }
  /// At a place counted in steps, a colour times its alpha.
  double at(std::uint32_t j, bool weighed, double x, double y) const {
    const auto number = [&](std::int64_t i, std::int64_t k) {
      const std::size_t row = std::size_t(within(i, axes[0].count, axes[0].past) + (axes.size() > 1 ? axes[0].count * within(k, axes[1].count, axes[1].past) : 0)) * width;
      return numbers[row + j] * (weighed ? numbers[row + 3] : 1);
    };
    const double i = std::floor(x), k = std::floor(y), f = x - i, g = y - k;
    const auto along = [&](std::int64_t row) { return number(std::int64_t(i), row) * (1 - f) + number(std::int64_t(i) + 1, row) * f; };
    return along(std::int64_t(k)) * (1 - g) + along(std::int64_t(k) + 1) * g;
  }
  /// The mean over the box, by the middles of its pieces: between whole places it is linear along each axis.
  double mean(std::uint32_t j, bool weighed, std::array<double, 2> place, double wide) const {
    std::array<std::vector<double>, 2> cuts{std::vector<double>{0, 1}, std::vector<double>{0, 1}};
    for (std::size_t a = 0; a < axes.size(); ++a) {
      const double q = (place[a] - axes[a].first) / axes[a].step, w = std::fabs(wide / axes[a].step), from = q - w / 2, to = q + w / 2;
      cuts[a] = {from};
      for (double i = std::floor(from) + 1; i < to; ++i) cuts[a].push_back(i);
      cuts[a].push_back(to);
    }
    double sum = 0, size = 0;
    for (std::size_t k = 0; k + 1 < cuts[1].size(); ++k)
      for (std::size_t i = 0; i + 1 < cuts[0].size(); ++i) {
        const double part = (cuts[0][i + 1] - cuts[0][i]) * (cuts[1][k + 1] - cuts[1][k]);
        sum += part * at(j, weighed, (cuts[0][i] + cuts[0][i + 1]) / 2, axes.size() > 1 ? (cuts[1][k] + cuts[1][k + 1]) / 2 : 0), size += part;
      }
    return sum / size;
  }
};

TEST(ExactFormulas, TheMeanOverAWidthIsThatOfWhatLiesBetweenThePlaces) {
  std::mt19937 random(11);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array pasts{S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat};
  int asked = 0, missed = 0;
  for (int n = 0; n < steps(120); ++n) {
    std::vector<eval::GridField::Axis> axes;
    for (std::uint32_t a = 0; a < 1 + random() % 2; ++a) axes.push_back({std::uint32_t(random() % 5 == 0 ? 1 : 2 + random() % 9), pasts[random() % 3], any(-3, 3), any(.2, 2) * (random() % 3 ? 1 : -1)});
    const bool light = n % 4 == 0;
    const Grid1or2 g(axes, light ? 4 : 1 + random() % 3, light ? S::ColumnKind::Light : S::ColumnKind::Number, random);
    const std::uint32_t j = random() % g.width;
    // Of (u, v): the place, and a width that changes with it.
    eval::Builder b;
    const eval::E u = b.param(0), v = b.param(1), wide = 0.05 + u * u * .3 + eval::abs(v) * .2;
    std::vector<std::uint32_t> place{(u * 3.0 + v).id};
    if (axes.size() > 1) place.push_back((v * 4.0 - u).id);
    std::uint32_t next = 0;
    const std::array outputs{put_mean(b.graph, next, {g.grid, 0, j}, place, wide.id)};
    std::string error;
    const auto program = eval::Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(program) << error;
    const auto want = [&](double x, double y) {
      const std::array<double, 2> at{x * 3 + y, y * 4 - x};
      const double w = .05 + x * x * .3 + std::fabs(y) * .2;
      return light && j < 3 ? g.mean(j, true, at, w) / g.mean(3, false, at, w) : g.mean(j, false, at, w);
    };
    for (int k = 0; k < 40; ++k) {
      const std::array<double, 2> uv{any(-6, 6) * (k % 5 == 0 ? 10 : 1), any(-6, 6)};
      double got = 0;
      const eval::Point at{.time = 0, .params = uv};
      program->evaluate(at, std::span(&got, 1));
      ASSERT_NEAR(got, want(uv[0], uv[1]), 1e-8) << n << " " << uv[0] << " " << uv[1];
      eval::Dual sloped;
      program->evaluate(at, std::span(&sloped, 1));
      // The mean of what has corners has none, but its slope has them where an edge of the box meets a whole place.
      const double h = 1e-6;
      const std::array along{(want(uv[0] + h, uv[1]) - want(uv[0] - h, uv[1])) / (2 * h), (want(uv[0], uv[1] + h) - want(uv[0], uv[1] - h)) / (2 * h)};
      for (std::size_t a = 0; a < 2; ++a) ++asked, missed += std::fabs(sloped.d[a] - along[a]) > 1e-3 * (1 + std::fabs(sloped.d[a]));
    }
  }
  EXPECT_EQ(asked, 80 * steps(120));
  EXPECT_LE(missed, 6);
}

// Over nearly nothing it is the number itself, also a million turns away.
TEST(ExactFormulas, OverNearlyNothingItIsTheNumberThere) {
  std::mt19937 random(3);
  const Grid1or2 g({{8, S::Spread::Repeat, 0, .5}, {6, S::Spread::Repeat, 0, .5}}, 1, S::ColumnKind::Number, random);
  eval::Builder b;
  const std::array place{b.param(0).id, b.param(1).id};
  std::uint32_t next = 0;
  const std::array outputs{put_mean(b.graph, next, {g.grid, 0, 0}, place, b.constant(0).id)};
  std::string error;
  const auto program = eval::Program::compile(b.graph, outputs, 2, error);
  ASSERT_TRUE(program) << error;
  for (const double far : {0., 4e6}) {
    const std::array<double, 2> uv{far + 1.3, 1.1 - far * .75};
    double got = 0;
    program->evaluate(eval::Point{.time = 0, .params = uv}, std::span(&got, 1));
    EXPECT_NEAR(got, g.at(0, false, uv[0] / .5, uv[1] / .5), 1e-5) << far;
  }
}

/// The values and slopes of `smooth` at a place.
eval::Dual lit_at(const Smoothed& smooth, double time, std::array<double, 2> uv) {
  std::string error;
  const auto held = eval::Program::compile(smooth.graph, smooth.held, 2, error), lit = eval::Program::compile(smooth.graph, smooth.outputs, 2, error);
  if (!held || !lit) throw std::runtime_error(error);
  std::vector<double> reads(smooth.held.size());
  held->evaluate({.time = time, .params = uv}, std::span(reads));
  eval::Dual out;
  lit->evaluate({.time = time, .params = uv, .reads = reads}, std::span(&out, 1));
  return out;
}

/// Between whole places, `at` of them by how near each is.
template <class F>
double between(double x, double y, F&& at) {
  const double i = std::floor(x), k = std::floor(y), f = x - i, g = y - k;
  return (at(i, k) * (1 - f) + at(i + 1, k) * f) * (1 - g) + (at(i, k + 1) * (1 - f) + at(i + 1, k + 1) * f) * g;
}

// The slope that a surface over what a shader made on a grid is lit by, or over light there: a sample's from its two sides, and between the samples a mix of those.
TEST(ExactFormulas, SamplesAlongASurfaceAreLitAsASmoothThing) {
  std::mt19937 random(7);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array pasts{S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat};
  for (int n = 0; n < 60; ++n) {
    const bool light = n % 4 == 0;
    std::vector<eval::GridField::Axis> axes;
    for (std::uint32_t a = 0; a < 2; ++a) axes.push_back({std::uint32_t(random() % 6 == 0 ? 1 : 2 + random() % 7), pasts[random() % 3], any(-3, 3), any(.3, 2) * (random() % 3 ? 1 : -1)});
    const Grid1or2 g(axes, light ? 4 : 1, light ? S::ColumnKind::Light : S::ColumnKind::Number, random);
    const std::uint32_t j = light ? random() % 4 : 0;
    // A crease beside the reading stays one.
    eval::Builder b;
    const eval::E u = b.param(0), v = b.param(1), place[] = {u * 2.0 - v, v * 1.5 + u, b.constant(0)};
    const std::array outputs{(b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, j}), 0, place) * 3.0 + eval::abs(u)).id};
    std::string error;
    const auto facts = eval::validate(b.graph, error);
    ASSERT_EQ(error, "");
    const Smoothed smooth(b.graph, facts, outputs, 0);
    ASSERT_EQ(smooth.outputs.size(), 1u);
    const auto plain = eval::Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(plain) << error;
    for (int k = 0; k < 40; ++k) {
      const std::array<double, 2> uv{any(-5, 5), any(-5, 5)}, at{uv[0] * 2 - uv[1], uv[1] * 1.5 + uv[0]};
      eval::Dual one, two;
      plain->evaluate({.time = 0, .params = uv}, std::span(&one, 1)), two = lit_at(smooth, 0, uv);
      ASSERT_NEAR(one.v, two.v, 1e-9);
      const std::array<double, 2> q{(at[0] - axes[0].first) / axes[0].step, (at[1] - axes[1].first) / axes[1].step};
      std::array<double, 2> along{};
      for (std::size_t a = 0; a < 2; ++a) {
        if (axes[a].past == S::Spread::Pad && (q[a] < 0 || q[a] > axes[a].count - 1.)) continue;
        const auto slope = [&](std::uint32_t of, bool weighed) {
          return between(q[0], q[1], [&](double x, double y) {
            const double here = a ? y : x, last = axes[a].count - 1.;
            const double low = here - 1, high = here + 1;
            const auto in = [&](double z) { return axes[a].past == S::Spread::Pad ? std::clamp(z, 0., last) : z; };
            const double apart = std::max(in(high) - in(low), 1.) * axes[a].step;
            return (a ? g.at(of, weighed, x, high) - g.at(of, weighed, x, low) : g.at(of, weighed, high, y) - g.at(of, weighed, low, y)) / apart;
          });
        };
        if (light && j < 3) {
          const double alpha = g.at(3, false, q[0], q[1]);
          along[a] = (slope(j, true) - g.at(j, true, q[0], q[1]) / alpha * slope(3, false)) / alpha;
        } else along[a] = slope(j, false);
      }
      const double crease = uv[0] < 0 ? -1 : 1;
      ASSERT_NEAR(two.d[0], 3 * (along[0] * 2 + along[1]) + crease, 1e-7) << n << " " << k;
      ASSERT_NEAR(two.d[1], 3 * (-along[0] + along[1] * 1.5), 1e-7) << n << " " << k;
    }
  }
}

// Samples over time, a second apart: along rates by the cubic, and carried by a flow, whose own slopes move the place that is asked.
TEST(ExactFormulas, SlopesGoAlongTimeAsTheValuesDo) {
  const std::vector<double> first{0, 1, 4, 2, 0}, second{1, 1, 0, 3, 2}, change{.5, 0, -1, 0, 1}, change2{0, 1, 1, -.5, 0};
  const auto slope_at = [](const std::vector<double>& v, double x) {
    const auto own = [&](double i) { return (v[std::size_t(std::min(i + 1, 4.))] - v[std::size_t(std::max(i - 1, 0.))]) / (std::min(i + 1, 4.) - std::max(i - 1, 0.)); };
    const double i = std::floor(x), f = x - i;
    return x < 0 || x > 4 ? 0 : own(i) * (1 - f) + own(std::min(i + 1, 4.)) * f;
  };
  const auto value_at = [](const std::vector<double>& v, double x) {
    const double y = std::clamp(x, 0., 4.), i = std::floor(y), f = y - i;
    return v[std::size_t(i)] * (1 - f) + v[std::size_t(std::min(i + 1, 4.))] * f;
  };
  for (const int way : {0, 1, 2}) {  // mixed, by rates, by a flow
    std::vector<flatbuffers::DetachedBuffer> data;
    S::SampledFieldT f;
    auto& axis = *f.axes.emplace_back(std::make_unique<S::FieldAxisT>());
    axis.count = 5, axis.first = 0, axis.step = 1, axis.past = S::Spread::Pad;
    for (int c = 0; c < (way ? 2 : 1); ++c) {
      auto& to = *f.columns.emplace_back(std::make_unique<S::ColumnT>());
      to.name = c ? "change" : "n", to.kind = S::ColumnKind::Number, to.width = 1, to.source = S::ColumnSource::Sampled;
    }
    if (way == 1) f.columns[0]->rate = 1;
    if (way == 2) f.flow = 1;
    f.sample_step = eval::kFlicksPerSecond;
    for (const int k : {0, 1}) {
      auto& to = *f.samples.emplace_back(std::make_unique<S::TableSamplesT>());
      for (int c = 0; c < (way ? 2 : 1); ++c) {
        S::ColumnDataT d;
        d.doubles = c ? (k ? change2 : change) : (k ? second : first);
        flatbuffers::FlatBufferBuilder one;
        one.Finish(S::ColumnData::Pack(one, &d));
        to.values.push_back(S::ResourceRef(std::uint32_t(data.size()))), data.push_back(one.Release());
      }
    }
    flatbuffers::FlatBufferBuilder packed;
    packed.Finish(S::SampledField::Pack(packed, &f));
    const auto grid = std::make_shared<const eval::GridField>(*flatbuffers::GetRoot<S::SampledField>(packed.GetBufferPointer()),
        eval::PackageResources{.bytes = [&](std::uint32_t i) { return std::span<const std::uint8_t>(data[i].data(), data[i].size()); }, .count = std::uint32_t(data.size())});
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.time()};
    const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{grid, 0, 0}), 0, place).id};
    std::string error;
    const auto facts = eval::validate(b.graph, error);
    const Smoothed smooth(b.graph, facts, outputs, 0);
    ASSERT_EQ(smooth.outputs.size(), 1u);
    const auto plain = eval::Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(plain) << error;
    for (const double w : {0., .3, .75, 1., 1.5})
      for (const double x : {.2, 1.6, 2.35, 3.9, 4.4}) {
        eval::Dual one, two;
        const std::array<double, 2> uv{x, 0};
        plain->evaluate({.time = w, .params = uv}, std::span(&one, 1)), two = lit_at(smooth, w, uv);
        EXPECT_NEAR(one.v, two.v, 1e-9);
        const double s = std::min(w, 1.);
        double want = slope_at(first, x) * (1 - s) + slope_at(second, x) * s;
        if (way == 1) want = slope_at(first, x) + (slope_at(second, x) - slope_at(first, x)) * s * s * (3 - 2 * s) + s * (1 - s) * (slope_at(change, x) * (1 - s) - slope_at(change2, x) * s);
        if (way == 2) want = slope_at(first, x - value_at(change, x) * s) * (1 - slope_at(change, x) * s) * (1 - s) + slope_at(second, x + value_at(change2, x) * (1 - s)) * (1 + slope_at(change2, x) * (1 - s)) * s;
        EXPECT_NEAR(two.d[0], want, 1e-7) << way << " " << w << " " << x;
      }
  }
}

/// A sample's slope by the page's own words: `v` gives a sample at a whole place, or nothing where there is none.
double slope_by_the_page(double k, const std::function<std::optional<double>(double)>& v) {
  const auto step = [&](double from) -> std::optional<double> {
    const auto a = v(from), b = v(from + 1);
    return a && b ? std::optional(*b - *a) : std::nullopt;
  };
  const auto b1 = step(k - 1), b2 = step(k - 2), a1 = step(k), a2 = step(k + 1);
  if (!b1 && !a1) return 0;
  if (!b1 || !a1) return b1 ? *b1 : *a1;
  double left = std::fabs(*b1), right = std::fabs(*a1);
  if (b2 && *b2 * *a1 < 0) left = std::max(left, std::fabs(*b2));
  if (a2 && *a2 * *b1 < 0) right = std::max(right, std::fabs(*a2));
  const double most = 3 * std::min(left, right), mean = (*b1 + *a1) / 2;
  return mean > most ? most : mean < -most ? -most : mean;
}
/// The cubic between two samples with these values and slopes.
double cubic(double t, double a, double m, double b, double n) { return (1 + 2 * t) * (1 - t) * (1 - t) * a + t * (1 - t) * (1 - t) * m + t * t * (3 - 2 * t) * b + t * t * (t - 1) * n; }
/// The curve through samples at whole places. `v` gives the sample at a whole place, `count` samples are held at their ends, 0: they go on.
template <class V>
double by_the_page(double q, int count, V&& v) {
  if (count == 1) return v(0);
  if (count) q = std::clamp(q, 0., count - 1.);
  double i = std::floor(q);
  if (count) i = std::min(i, count - 2.);
  const auto there = [&](double k) { return count && (k < 0 || k >= count) ? std::nullopt : std::optional<double>(v(k)); };
  return cubic(q - i, v(i), slope_by_the_page(i, there), v(i + 1), slope_by_the_page(i + 1, there));
}
/// The patches through samples on two axes: each sample's slopes along both, and the mean of the slope's slope by both orders.
template <class V>
double by_the_page(std::array<double, 2> q, std::array<int, 2> count, V&& v) {
  std::array<double, 2> i{}, t{};
  for (std::size_t a = 0; a < 2; ++a) {
    if (count[a]) q[a] = std::clamp(q[a], 0., count[a] - 1.);
    i[a] = std::floor(q[a]);
    if (count[a]) i[a] = std::clamp(i[a], 0., std::max(count[a] - 2., 0.));
    t[a] = q[a] - i[a];
  }
  const auto there = [&](std::size_t a, double k) { return !count[a] || (k >= 0 && k < count[a]); };
  const std::function<std::optional<double>(double, double)> at = [&](double x, double y) { return there(0, x) && there(1, y) ? std::optional<double>(v(x, y)) : std::nullopt; };
  const auto u = [&](double x, double y) { return slope_by_the_page(x, [&](double k) { return at(k, y); }); };
  const auto w = [&](double x, double y) { return slope_by_the_page(y, [&](double k) { return at(x, k); }); };
  const auto both = [&](double x, double y) {
    return (slope_by_the_page(y, [&](double k) { return there(1, k) ? std::optional(u(x, k)) : std::nullopt; }) + slope_by_the_page(x, [&](double k) { return there(0, k) ? std::optional(w(k, y)) : std::nullopt; })) / 2;
  };
  const auto across = [&](auto&& f, double y) { return std::array{there(0, i[0]) ? f(i[0], y) : 0., there(0, i[0] + 1) ? f(i[0] + 1, y) : 0.}; };
  std::array<double, 2> value{}, slope{};
  for (int s = 0; s < 2; ++s) {
    const double y = i[1] + s;
    if (!there(1, y)) continue;
    const auto a = across(v, y), m = across(u, y), n = across(w, y), k = across(both, y);
    value[s] = cubic(t[0], a[0], m[0], a[1], m[1]), slope[s] = cubic(t[0], n[0], k[0], n[1], k[1]);
  }
  return cubic(t[1], value[0], slope[0], value[1], slope[1]);
}
SaysBetween all_say(S::SamplesBetween b) {
  return {.of_field = [b](std::uint32_t, std::uint32_t) { return b; }, .of_table = [b](std::uint32_t) { return b; }};
}

// Whole numbers, which hold and turn: the bound on the slopes is met in all its cases.
TEST(ExactFormulas, ACurveHoldsWhatStandsStill) {
  const auto made = [](std::vector<double> samples) {
    const double last = double(samples.size()) - 1;
    const auto table = std::make_shared<eval::SampledTable>(eval::SampledTable{.domain_min = 0, .domain_max = last, .dims = 1, .values = std::move(samples)});
    eval::Builder b;
    const std::array outputs{b.sampled(table, 0, b.param(0), 0).id};
    const WrittenOut w(b.graph, outputs, all_say(S::SamplesBetween::Curve));
    std::string error;
    auto program = eval::Program::compile(w.graph, w.outputs, 2, error);
    if (!program) throw std::runtime_error(error);
    return [program = std::make_shared<eval::Program>(std::move(*program))](double x) {
      double got;
      program->evaluate({.time = 0, .params = std::array{x, 0.}}, std::span(&got, 1));
      return got;
    };
  };
  std::mt19937 random(3);
  for (int n = 0; n < 200; ++n) {
    std::vector<double> samples(1 + random() % 9);
    for (double& x : samples) x = double(random() % 4);
    if (samples.size() < 2) samples.push_back(1);
    const auto curve = made(samples);
    for (double x = -.4; x < double(samples.size()); x += .137) ASSERT_NEAR(curve(x), by_the_page(x, int(samples.size()), [&](double k) { return samples[std::size_t(k)]; }), 1e-12) << n << " " << x;
  }
  // On twos, and beside a cut, each stretch stands still; a ramp is straight to its ends; a round top of two goes past by an eighth.
  const auto twos = made({0, 0, 1, 1, 2, 2, 7, 7});
  for (double t = 0; t <= 1; t += .1) {
    EXPECT_EQ(twos(2 + t), 1);
    EXPECT_EQ(twos(4 + t), 2);
  }
  const auto ramp = made({3, 5, 7, 9});
  for (double x = 0; x <= 3; x += .1) EXPECT_NEAR(ramp(x), 3 + 2 * x, 1e-12);
  EXPECT_NEAR(made({0, 0, 1, 1, 0, 0})(2.5), 1.125, 1e-12);
}

// A grid along three axes that is the product of what lies along each has the product of their curves where none of its slopes is held; and one
// whose axes are exchanged has the same numbers.
TEST(ExactFormulas, ACurveAlongThreeAxes) {
  std::mt19937 random(9);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array<std::array<double, 4>, 3> along{{{1, 1.5, 2.25, 3}, {2, 2.5, 3, 4}, {1, 1.25, 1.75, 2}}};
  const auto read = [&](const std::vector<double>& numbers, std::array<double, 3> at, std::array<std::uint32_t, 3> count) {
    std::vector<eval::GridField::Axis> axes;
    for (const std::uint32_t n : count) axes.push_back({n, S::Spread::Pad, 0, 1});
    const Grid1or2 g(axes, numbers);
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.param(1), b.constant(at[2]), b.constant(0)};
    const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place).id};
    const WrittenOut w(b.graph, outputs, all_say(S::SamplesBetween::Curve));
    std::string error;
    const auto program = eval::Program::compile(w.graph, w.outputs, 2, error);
    if (!program) throw std::runtime_error(error);
    double got;
    program->evaluate({.time = 0, .params = std::array{at[0], at[1]}}, std::span(&got, 1));
    return got;
  };
  std::vector<double> product, wild(60), turned(60);
  for (int k = 0; k < 64; ++k) product.push_back(along[0][k % 4] * along[1][k / 4 % 4] * along[2][k / 16]);
  for (double& x : wild) x = double(random() % 4);
  for (int k = 0; k < 60; ++k) turned[k / 3 % 4 * 5 + k / 12 + k % 3 * 20] = wild[k];  // 3 by 4 by 5 places as 5 by 4 by 3
  for (int n = 0; n < 40; ++n) {
    const std::array<double, 3> at{any(0, 3), any(0, 3), any(0, 3)};
    double want = 1;
    for (std::size_t a = 0; a < 3; ++a) want *= by_the_page(at[a], 4, [&](double k) { return along[a][std::size_t(k)]; });
    EXPECT_NEAR(read(product, at, {4, 4, 4}), want, 1e-9);
    const std::array<double, 3> other{any(0, 2), any(0, 3), any(0, 4)};
    EXPECT_NEAR(read(wild, other, {3, 4, 5}), read(turned, {other[2], other[1], other[0]}, {5, 4, 3}), 1e-9);
  }
}

TEST(ExactFormulas, NumbersThatAreMissingAreRefused) {
  const Grid1or2 g({{3, S::Spread::Pad, 0, 1}}, {0, std::numeric_limits<double>::quiet_NaN(), 2});
  eval::Builder b;
  const eval::E place[] = {b.param(0), b.constant(0)};
  const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place).id};
  for (const auto between : {S::SamplesBetween::Curve, S::SamplesBetween::Straight}) EXPECT_THROW(WrittenOut(b.graph, outputs, all_say(between)), reference::Refused);
}

TEST(ExactFormulas, SamplesOnAGridThatAreACurveGoByThePage) {
  std::mt19937 random(5);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array pasts{S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat};
  for (int n = 0; n < 60; ++n) {
    std::vector<eval::GridField::Axis> axes;
    for (std::uint32_t a = 0; a < 2; ++a) axes.push_back({std::uint32_t(random() % 6 == 0 ? 1 : 2 + random() % 6), pasts[random() % 3], any(-3, 3), any(.3, 2) * (random() % 3 ? 1 : -1)});
    const Grid1or2 g(axes, 1, S::ColumnKind::Number, random);
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.param(1), b.constant(0)};
    const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place).id};
    const WrittenOut written(b.graph, outputs, all_say(S::SamplesBetween::Curve));
    ASSERT_EQ(written.outputs.size(), 1u);
    // It is lit by its own slope: nothing is left to smooth.
    EXPECT_TRUE(Smoothed(written.graph, written.facts, written.outputs, 0, written.own).outputs.empty());
    std::string error;
    const auto program = eval::Program::compile(written.graph, written.outputs, 2, error, written.facts);
    ASSERT_TRUE(program) << error;
    const auto want = [&](double x, double y) {
      const std::array<double, 2> q{(x - axes[0].first) / axes[0].step, (y - axes[1].first) / axes[1].step};
      const auto held = [&](std::size_t a) { return axes[a].past == S::Spread::Pad ? int(axes[a].count) : 0; };
      return by_the_page(q, {held(0), held(1)}, [&](double i, double k) { return g.at(0, false, i, k); });
    };
    for (int k = 0; k < 40; ++k) {
      const std::array<double, 2> uv{axes[0].first + axes[0].step * any(-3, axes[0].count + 2.), axes[1].first + axes[1].step * any(-3, axes[1].count + 2.)};
      eval::Dual got;
      program->evaluate({.time = 0, .params = uv}, std::span(&got, 1));
      ASSERT_NEAR(got.v, want(uv[0], uv[1]), 1e-9) << n << " " << k;
      const double h = 1e-5;
      ASSERT_NEAR(got.d[0], (want(uv[0] + h, uv[1]) - want(uv[0] - h, uv[1])) / (2 * h), 2e-3) << n << " " << k;
      ASSERT_NEAR(got.d[1], (want(uv[0], uv[1] + h) - want(uv[0], uv[1] - h)) / (2 * h), 2e-3) << n << " " << k;
    }
    for (std::uint32_t i = 0; i < axes[0].count; ++i) {  // it passes through every sample
      const std::array<double, 2> uv{axes[0].first + axes[0].step * i, axes[1].first};
      double got;
      program->evaluate({.time = 0, .params = uv}, std::span(&got, 1));
      EXPECT_NEAR(got, g.numbers[i], 1e-9);
    }
  }
}

// Given numbers that are straight between their samples are folded there, on a grid and in a table, and a surface over them is lit so.
TEST(ExactFormulas, GivenNumbersThatAreStraightAreLitAsFolded) {
  std::mt19937 random(6);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array pasts{S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat};
  for (int n = 0; n < 60; ++n) {
    std::vector<eval::GridField::Axis> axes;
    for (std::uint32_t a = 0; a < 2; ++a) axes.push_back({std::uint32_t(random() % 6 == 0 ? 1 : 2 + random() % 6), pasts[random() % 3], any(-3, 3), any(.3, 2) * (random() % 3 ? 1 : -1)});
    const Grid1or2 g(axes, 1, S::ColumnKind::Number, random);
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.param(1), b.constant(0)};
    const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place).id};
    const WrittenOut written(b.graph, outputs, all_say(S::SamplesBetween::Straight));
    ASSERT_EQ(written.outputs.size(), 1u);
    EXPECT_TRUE(Smoothed(written.graph, written.facts, written.outputs, 0, written.own).outputs.empty());
    std::string error;
    const auto program = eval::Program::compile(written.graph, written.outputs, 2, error, written.facts);
    ASSERT_TRUE(program) << error;
    for (int k = 0; k < 40; ++k) {
      const std::array<double, 2> uv{axes[0].first + axes[0].step * any(-3, axes[0].count + 2.), axes[1].first + axes[1].step * any(-3, axes[1].count + 2.)};
      const std::array<double, 2> q{(uv[0] - axes[0].first) / axes[0].step, (uv[1] - axes[1].first) / axes[1].step};
      eval::Dual got;
      program->evaluate({.time = 0, .params = uv}, std::span(&got, 1));
      ASSERT_NEAR(got.v, g.at(0, false, q[0], q[1]), 1e-9) << n << " " << k;
      for (std::size_t a = 0; a < 2; ++a) {  // that of the cell which the place is in, by its own two sides
        const double low = std::floor(q[a]), last = axes[a].count - 1.;
        const bool past = axes[a].past == S::Spread::Pad && (q[a] < 0 || q[a] > last);
        const auto side = [&](double at) { return a ? g.at(0, false, q[0], at) : g.at(0, false, at, q[1]); };
        ASSERT_NEAR(got.d[a], past ? 0 : (side(low + 1) - side(low)) / axes[a].step, 1e-8) << n << " " << k << " " << a;
      }
    }
  }
}

// What a package says nothing of, since a shader made it, is left to be read and smoothed; and so is light on a grid, whatever is said.
TEST(ExactFormulas, WhatIsNotGivenOrIsLightIsNotWrittenOut) {
  std::mt19937 random(8);
  const std::vector<eval::GridField::Axis> axes(2, {4, S::Spread::Pad, 0, 1});
  const auto as = [&](S::ColumnKind kind, std::optional<S::SamplesBetween> said) {
    const Grid1or2 g(axes, kind == S::ColumnKind::Light ? 4 : 1, kind, random);
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.param(1), b.constant(0)};
    const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place).id};
    return WrittenOut(b.graph, outputs, {.of_field = [&](std::uint32_t, std::uint32_t) { return said; }, .of_table = [&](std::uint32_t) { return said; }}).outputs.empty();
  };
  EXPECT_FALSE(as(S::ColumnKind::Number, S::SamplesBetween::Straight));
  EXPECT_TRUE(as(S::ColumnKind::Number, std::nullopt));
  EXPECT_TRUE(as(S::ColumnKind::Light, S::SamplesBetween::Straight));
}

TEST(ExactFormulas, ATableIsACurveOrStepsWhereItSaysSo) {
  const auto table = std::make_shared<eval::SampledTable>(eval::SampledTable{.domain_min = -1, .domain_max = 2, .dims = 2, .values = {0, 5, 1, 5, 1, 5, 0, 7}});
  eval::Builder b;
  const std::array outputs{b.sampled(table, 0, b.param(0) * 2.0, 0).id, b.sampled(table, 0, b.param(0) * 2.0, 1).id};
  const auto at = [&](S::SamplesBetween between, double x) {
    const WrittenOut w(b.graph, outputs, all_say(between));
    std::string error;
    const auto program = eval::Program::compile(w.graph, w.outputs, 2, error);
    if (!program) throw std::runtime_error(error);
    std::array<eval::Dual, 2> got;
    program->evaluate({.time = 0, .params = std::array{x / 2, 0.}}, got);
    return got;
  };
  // Between 1 and 1 with the slopes 1/2 and -1/2, a round top.
  EXPECT_NEAR(at(S::SamplesBetween::Curve, .5)[0].v, 1.125, 1e-12);
  EXPECT_NEAR(at(S::SamplesBetween::Curve, .5)[0].d[0], 0, 1e-12);
  EXPECT_NEAR(at(S::SamplesBetween::Curve, 1e-9)[0].d[0], 2 * .5, 1e-6);
  EXPECT_NEAR(at(S::SamplesBetween::Curve, 1 - 1e-9)[0].d[0], 2 * -.5, 1e-6);
  // At its first end the slope is that of the first step, and past it nothing changes.
  EXPECT_NEAR(at(S::SamplesBetween::Curve, -1 + 1e-9)[0].d[0], 2 * 1, 1e-6);
  EXPECT_NEAR(at(S::SamplesBetween::Curve, -1)[0].d[0], 2 * 1, 1e-9);  // at the ends themselves too
  EXPECT_NEAR(at(S::SamplesBetween::Curve, 2)[0].d[0], 2 * -1, 1e-9);
  EXPECT_NEAR(at(S::SamplesBetween::Curve, 2)[1].d[0], 2 * 2, 1e-9);
  EXPECT_EQ(at(S::SamplesBetween::Curve, -4)[0].v, 0);
  EXPECT_EQ(at(S::SamplesBetween::Curve, -4)[0].d[0], 0);
  EXPECT_EQ(at(S::SamplesBetween::Curve, 9)[1].v, 7);
  // Straight: folded at its samples, and lit so. Past its ends nothing changes.
  for (const auto& [x, value, slope] : {std::array{-.75, .25, 1.}, std::array{.5, 1., 0.}, std::array{1.75, .25, -1.}, std::array{2.5, 0., 0.}, std::array{-3., 0., 0.}}) {
    EXPECT_NEAR(at(S::SamplesBetween::Straight, x)[0].v, value, 1e-12) << x;
    EXPECT_NEAR(at(S::SamplesBetween::Straight, x)[0].d[0], 2 * slope, 1e-12) << x;
  }
  // What stands still before a step does so.
  for (double x = 0; x < 1; x += .01) EXPECT_EQ(at(S::SamplesBetween::Curve, x)[1].v, 5);
  for (const auto& [x, value] : {std::array{-.51, 0.}, std::array{-.5, 1.}, std::array{1.49, 1.}, std::array{1.5, 0.}, std::array{7., 0.}, std::array{-7., 0.}}) {
    EXPECT_EQ(at(S::SamplesBetween::Nearest, x)[0].v, value) << x;
    EXPECT_EQ(at(S::SamplesBetween::Nearest, x)[0].d[0], 0) << x;
  }
}

/// A row of five samples at two moments, a second apart, with another column that is their rate (1) or carries them (2).
struct Row5 {
  std::vector<std::vector<double>> numbers;  // of each column at each moment
  std::vector<flatbuffers::DetachedBuffer> data;
  flatbuffers::DetachedBuffer field;
  std::shared_ptr<const eval::GridField> grid;

  Row5(int way, std::vector<std::vector<double>> all) : numbers(std::move(all)) {
    S::SampledFieldT f;
    auto& axis = *f.axes.emplace_back(std::make_unique<S::FieldAxisT>());
    axis.count = 5, axis.first = 0, axis.step = 1, axis.past = S::Spread::Pad;
    for (int c = 0; c < 2; ++c) {
      auto& to = *f.columns.emplace_back(std::make_unique<S::ColumnT>());
      to.name = c ? "change" : "n", to.kind = S::ColumnKind::Number, to.width = 1, to.source = S::ColumnSource::Sampled;
    }
    if (way == 1) f.columns[0]->rate = 1;
    if (way == 2) f.flow = 1;
    f.sample_step = eval::kFlicksPerSecond;
    for (const std::size_t k : {0, 1}) {
      auto& to = *f.samples.emplace_back(std::make_unique<S::TableSamplesT>());
      for (std::size_t c = 0; c < 2; ++c) {
        S::ColumnDataT d;
        d.doubles = numbers[k * 2 + c];
        flatbuffers::FlatBufferBuilder one;
        one.Finish(S::ColumnData::Pack(one, &d));
        to.values.push_back(S::ResourceRef(std::uint32_t(data.size()))), data.push_back(one.Release());
      }
    }
    flatbuffers::FlatBufferBuilder packed;
    packed.Finish(S::SampledField::Pack(packed, &f)), field = packed.Release();
    grid = std::make_shared<const eval::GridField>(*flatbuffers::GetRoot<S::SampledField>(field.data()),
        eval::PackageResources{.bytes = [this](std::uint32_t i) { return std::span<const std::uint8_t>(data[i].data(), data[i].size()); }, .count = std::uint32_t(data.size())});
  }
};

// Each moment is read as a curve, and then the moments are mixed as ever; what a flow carries is read so at the place it comes from.
TEST(ExactFormulas, CurvesGoAlongTimeAsTheValuesDo) {
  const std::vector<double> first{0, 1, 4, 2, 0}, change{.5, 0, -1, 0, 1}, second{1, 1, 0, 3, 2}, change2{0, 1, 1, -.5, 0};
  for (const int way : {1, 2})
    for (const int curved : {1, 2, 3}) {  // the numbers, what is beside them, both
      const Row5 row(way, {first, change, second, change2});
      const SaysBetween says{.of_field = [&](std::uint32_t, std::uint32_t c) { return curved >> c & 1 ? S::SamplesBetween::Curve : S::SamplesBetween::Straight; }, .of_table = {}};
      const auto at = [&](int c, const std::vector<double>& v, double x) {
        const auto of = [&](double k) { return v[std::size_t(k)]; };
        if (curved >> c & 1) return by_the_page(x, 5, of);
        const double y = std::clamp(x, 0., 4.), i = std::min(std::floor(y), 3.);
        return of(i) + (of(i + 1) - of(i)) * (y - i);
      };
      eval::Builder b;
      const eval::E place[] = {b.param(0), b.time()};
      const std::array outputs{b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{row.grid, 0, 0}), 0, place).id};
      const WrittenOut written(b.graph, outputs, says);
      ASSERT_EQ(written.outputs.size(), 1u);
      std::string error;
      const auto program = eval::Program::compile(written.graph, written.outputs, 2, error);
      ASSERT_TRUE(program) << error;
      for (const double w : {0., .3, .75, 1., 1.5, -1., .3 + .4 / double(eval::kFlicksPerSecond)})
        for (const double x : {-.5, .2, 1.6, 2.35, 3.9, 4.4}) {
          double got;
          program->evaluate({.time = w, .params = std::array{x, 0.}}, std::span(&got, 1));
          const double s = std::clamp(std::round(w * double(eval::kFlicksPerSecond)) / double(eval::kFlicksPerSecond), 0., 1.);
          double want;
          if (way == 1) want = at(0, first, x) + (at(0, second, x) - at(0, first, x)) * s * s * (3 - 2 * s) + s * (1 - s) * (at(1, change, x) * (1 - s) - at(1, change2, x) * s);
          else want = at(0, first, x - at(1, change, x) * s) * (1 - s) + at(0, second, x + at(1, change2, x) * (1 - s)) * s;
          EXPECT_NEAR(got, want, 1e-9) << way << " " << curved << " " << w << " " << x;
        }
    }
}

// What eval reads is held against the page, so that a build of it that knows curves only by name is found out.
TEST(ExactFormulas, AReadingThatIsNotAsSaidIsNamed) {
  std::mt19937 random(2);
  const Grid1or2 g({{6, S::Spread::Pad, 0, .5}, {4, S::Spread::Repeat, 0, .5}}, 1, S::ColumnKind::Number, random);
  eval::Graph graph;
  graph.fields[3] = std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0});
  EXPECT_EQ(read_otherwise(graph, all_say(S::SamplesBetween::Straight)), "");
  EXPECT_NE(read_otherwise(graph, all_say(S::SamplesBetween::Curve)), "");  // this one is mixed straight: its field says nothing
  // Also where only another number of a table tells, or none at all.
  eval::Graph other;
  other.tables[1] = std::make_shared<eval::SampledTable>(eval::SampledTable{.domain_min = 0, .domain_max = 2, .dims = 2, .values = {4, 0, 4, 1, 4, 5}});
  EXPECT_EQ(read_otherwise(other, all_say(S::SamplesBetween::Straight)), "");
  EXPECT_NE(read_otherwise(other, all_say(S::SamplesBetween::Nearest)), "");
  // What eval is found to read alike, slopes too, stays its own reading; else it is written out.
  for (const auto between : {S::SamplesBetween::Curve, S::SamplesBetween::Straight}) {
    S::SampledFieldT f;
    auto& axis = *f.axes.emplace_back(std::make_unique<S::FieldAxisT>());
    axis.count = 6, axis.past = S::Spread::Pad, axis.first = 0, axis.step = .5;
    auto& c = *f.columns.emplace_back(std::make_unique<S::ColumnT>());
    c.name = "n", c.kind = S::ColumnKind::Number, c.width = 1, c.between = between, c.data = std::make_unique<S::ResourceRef>(0);
    S::ColumnDataT d;
    d.doubles = {0, 0, 1, 3, 2, 2};
    flatbuffers::FlatBufferBuilder one, two;
    one.Finish(S::ColumnData::Pack(one, &d)), two.Finish(S::SampledField::Pack(two, &f));
    const auto grid = std::make_shared<const eval::GridField>(*flatbuffers::GetRoot<S::SampledField>(two.GetBufferPointer()),
        eval::PackageResources{.bytes = [&](std::uint32_t) { return std::span<const std::uint8_t>(one.GetBufferPointer(), one.GetSize()); }, .count = 1});
    const auto reading = std::make_shared<const eval::FieldReading>(eval::FieldReading{grid, 0, 0});
    eval::Builder b;
    const eval::E place[] = {b.param(0), b.constant(0)};
    const std::array outputs{b.field(reading, 0, place).id};
    ReadAlike alike;
    ASSERT_EQ(read_otherwise(b.graph, all_say(between), &alike), "");
    const WrittenOut written(b.graph, outputs, all_say(between), alike);
    ASSERT_EQ(written.outputs.size(), 1u);
    if (between == S::SamplesBetween::Curve) EXPECT_TRUE(alike.fields.contains(b.graph.fields.begin()->first));
    if (!alike.fields.empty()) EXPECT_EQ(written.graph.nodes.size(), b.graph.nodes.size());
    EXPECT_TRUE(Smoothed(written.graph, written.facts, written.outputs, 0, written.own).outputs.empty());
    std::string error;
    const auto program = eval::Program::compile(written.graph, written.outputs, 2, error, written.facts);
    ASSERT_TRUE(program) << error;
    for (double x = -.3; x < 3; x += .17) {
      eval::Dual got;
      program->evaluate({.time = 0, .params = std::array{x, 0.}}, std::span(&got, 1));
      const double k = std::clamp(std::floor(x / .5), 0., 4.);
      const bool out = x < 0 || x > 2.5;
      if (between == S::SamplesBetween::Straight) EXPECT_NEAR(got.d[0], out ? 0 : (d.doubles[std::size_t(k) + 1] - d.doubles[std::size_t(k)]) / .5, 1e-9) << x;
      else EXPECT_NEAR(got.v, by_the_page(x / .5, 6, [&](double i) { return d.doubles[std::size_t(i)]; }), 1e-9) << x;
    }
  }
}

// However small the numbers are, and in a loop.
TEST(ExactFormulas, SlopesOfSmallNumbersAreAsGood) {
  std::mt19937 random(11);
  const Grid1or2 near({{3, S::Spread::Pad, 0, 5e-14}}, 1, S::ColumnKind::Number, random), wide({{9, S::Spread::Pad, 0, 1}}, 1, S::ColumnKind::Number, random);
  const auto read = [](eval::Builder& b, const Grid1or2& g, eval::E at) {
    const eval::E place[] = {at, b.constant(0)};
    return b.field(std::make_shared<const eval::FieldReading>(eval::FieldReading{g.grid, 0, 0}), 0, place);
  };
  eval::Builder b;
  const auto two = b.loop(3, {b.constant(0)}, [&](eval::E k, std::span<const eval::E> s) { return std::vector{s[0] + eval::sin(b.param(0) + k) * 0.5}; });
  const std::array outputs{(read(b, near, b.param(0) * 1e-13) + two[0]).id};
  std::string error;
  const auto facts = eval::validate(b.graph, error);
  ASSERT_EQ(error, "");
  const double u = .25;  // half way along the first piece: between the slopes of its two samples
  const eval::Dual got = lit_at(Smoothed(b.graph, facts, outputs, 0), 0, {u, 0});
  const auto& v = near.numbers;
  EXPECT_NEAR(got.d[0], ((v[1] - v[0]) / .5 + (v[2] - v[0])) / 2 + .5 * (std::cos(u) + std::cos(u + 1) + std::cos(u + 2)), 1e-9);
  EXPECT_NEAR(got.v, (v[0] + v[1]) / 2 + .5 * (std::sin(u) + std::sin(u + 1) + std::sin(u + 2)), 1e-9);

  eval::Builder c;
  const auto sum = c.loop(3, {c.constant(0)}, [&](eval::E k, std::span<const eval::E> s) { return std::vector{s[0] + read(c, wide, c.param(0) + k)}; });
  const std::array out{sum[0].id};
  const auto known = eval::validate(c.graph, error);
  ASSERT_EQ(error, "");
  double want = 0;
  for (std::size_t k = 1; k < 4; ++k) want += (wide.numbers[k + 1] - wide.numbers[k - 1]) / 2 * .75 + (wide.numbers[k + 2] - wide.numbers[k]) / 2 * .25;
  EXPECT_NEAR(lit_at(Smoothed(c.graph, known, out, 0), 0, {1.25, 0}).d[0], want, 1e-6);
  // Written out as given numbers in the loop, each is lit by the segment that it is in.
  const WrittenOut written(c.graph, out, all_say(S::SamplesBetween::Straight));
  ASSERT_EQ(written.outputs.size(), 1u);
  const auto folded = eval::Program::compile(written.graph, written.outputs, 2, error, written.facts);
  ASSERT_TRUE(folded) << error;
  eval::Dual by;
  folded->evaluate({.time = 0, .params = std::array{1.25, 0.}}, std::span(&by, 1));
  EXPECT_NEAR(by.d[0], wide.numbers[4] - wide.numbers[1], 1e-12);
}

// Where nothing counts by its alpha there is nothing, whatever the sums round by.
TEST(ExactFormulas, TheMeanOfNothingAtAllIsNothing) {
  std::mt19937 random(1);
  Grid1or2 g({{4, S::Spread::Pad, 0, 1}}, 4, S::ColumnKind::Light, random);
  const std::vector<double> numbers{1, .3, .7, 1. / 3, 1, .3, .7, 0, 1, .3, .7, 0, 1, .3, .7, 0};
  S::ColumnDataT d;
  d.doubles = numbers;
  flatbuffers::FlatBufferBuilder one;
  one.Finish(S::ColumnData::Pack(one, &d));
  const eval::GridField grid(*flatbuffers::GetRoot<S::SampledField>(g.field.data()), eval::PackageResources{.bytes = [&](std::uint32_t) { return std::span<const std::uint8_t>(one.GetBufferPointer(), one.GetSize()); }, .count = 1});
  eval::Builder b;
  const std::array place{b.param(0).id};
  std::uint32_t next = 0;
  const std::array outputs{put_mean(b.graph, next, {std::shared_ptr<const eval::GridField>(std::shared_ptr<void>(), &grid), 0, 0}, place, b.constant(.1).id)};
  std::string error;
  const auto program = eval::Program::compile(b.graph, outputs, 2, error);
  ASSERT_TRUE(program) << error;
  for (const auto& [at, want] : {std::pair{1.5, 0.}, std::pair{2.5, 0.}, std::pair{.5, 1.}}) {
    double got = 0;
    const std::array<double, 2> uv{at, 0};
    program->evaluate(eval::Point{.time = 0, .params = uv}, std::span(&got, 1));
    EXPECT_NEAR(got, want, 1e-9) << at;
  }
}

}  // namespace
}  // namespace palladion::reference::scene
