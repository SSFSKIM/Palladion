// The mean over a width in a formula over numbers on a grid, against sums over the pieces in which they are straight.
#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <random>

#include "made_grids.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"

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

  Grid1or2(std::vector<eval::GridField::Axis> a, std::uint32_t w, S::ColumnKind k, std::mt19937& random) : axes(std::move(a)), width(w), kind(k) {
    std::size_t many = width;
    for (const auto& x : axes) many *= x.count;
    std::uniform_real_distribution<double> any(kind == S::ColumnKind::Light ? .1 : -2, 3);
    for (std::size_t i = 0; i < many; ++i) numbers.push_back(any(random));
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

TEST(ExactMadeGrids, TheMeanOverAWidthIsThatOfWhatLiesBetweenThePlaces) {
  std::mt19937 random(11);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  const std::array pasts{S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat};
  int asked = 0, missed = 0;
  for (int n = 0; n < 120; ++n) {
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
  EXPECT_EQ(asked, 9600);
  EXPECT_LE(missed, 6);
}

// Over nearly nothing it is the number itself, also a million turns away.
TEST(ExactMadeGrids, OverNearlyNothingItIsTheNumberThere) {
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

}  // namespace
}  // namespace palladion::reference::scene
