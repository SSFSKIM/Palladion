// A surface whose formula reads a field (package.fbs ExprOp.Field) at each of its points: its streams against the field's own
// values on the processor (eval/fields.h), for stored numbers and for those that a shader of the package makes in the frame.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/fields.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/package/node.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"
#include "store.h"
#include "world.h"

namespace palladion::render::exprnodes {
namespace {

namespace S = schema;
namespace et = eval::test;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using E = eval::Builder::E;
using Kind = S::ColumnKind;
using At = S::ShaderPoint;

const std::string kMaker = R"(import palladion.shader;
struct Waves : IDataTexel {
    struct Params { float up; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        return float4(float(xy.x * 3u % 17u) / 4.0 - p.up, float((xy.x ^ xy.y * 5u) & 15u) / 8.0, float(xy.y), 1.0);
    }
};
)";
std::array<double, 3> waves(U x, U y) { return {double(x * 3 % 17) / 4 - 0.5, double((x ^ y * 5) & 15) / 8, double(y)}; }

const std::vector<double> kTeeth{0, .8, .3, .9, .1, 0, .5};
/// kTeeth at u.
double teeth(double u) {
  const double place = 6 * u;
  const std::size_t low = std::min<std::size_t>(std::size_t(place), 5);
  return std::lerp(kTeeth[low], kTeeth[low + 1], place - double(low));
}

/// Where a surface reads: along axis a the place from[a] + u du[a] + v dv[a].
struct Reading {
  std::string name;
  U node = 0, column = 0, component = 0;
  std::vector<std::array<double, 3>> place;
  std::optional<double> seconds;  // none: the scene's time
  double width = 0;               // of a mean
  U twin = 0;                     // of a made column: the one that holds the same numbers
  bool slopes = true;             // whether its slope is the mix of those at the places
  bool teeth = false;             // whether kTeeth is added along u, a straight table
  bool folds = false;             // whether lines of the grid along both ways lie on its folds
};

class SurfaceFields : public testing::Test {
 protected:
  void read(et::Package& s, Reading r, U samples = 24) {
    auto& all = s.pkg->composition->column_reads;
    auto of = std::make_unique<S::ColumnReadT>();
    of->table = r.node, of->column = r.column, of->component = r.component;
    all.push_back(std::move(of));
    eval::Builder& b = s.b;
    const E u = b.param(0), v = b.param(1);
    std::vector<E> at;
    for (const auto& [from, du, dv] : r.place) {
      E place = b.constant(from);
      if (du) place = place + u * du;  // a way that it doesn't go by isn't in it
      if (dv) place = place + v * dv;
      at.push_back(place);
    }
    at.push_back(r.seconds ? b.constant(*r.seconds) : b.time());
    if (r.width) at.push_back(b.constant(r.width));
    E z = b.field(nullptr, U(all.size() - 1), at);
    if (r.teeth) {
      const auto t = std::make_shared<eval::SampledTable>();
      t->domain_min = 0, t->domain_max = 6, t->dims = 1, t->values = kTeeth;
      flatbuffers::FlatBufferBuilder fbb;
      fbb.Finish(S::CreateSampledFunctionDirect(fbb, 0, 6, 1, &kTeeth));
      z = z + b.sampled(t, s.resource({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}), 6.0 * u, 0);
    }
    s.surface(0, u, v, z, samples);

    readings_.push_back(std::move(r));
  }

  void draw(et::Package& s, U steps) {
    ir::Diagnostics d;
    auto built = daemon::jobs::build_package(s.wire(), d);
    ASSERT_TRUE(built) << said(d);
    const auto scene = scene::OpenedScene::open(std::move(built->file), d);
    ASSERT_TRUE(scene) << said(d);
    const auto frame = scene::Worker(scene).describe(3, {steps, 180}, d);
    ASSERT_TRUE(frame) << said(d);
    const ir::Container& c = scene->container();
    const auto resources = [&](const ir::Hash& h) { return scene->evaluator().resource(h).value_or(std::span<const std::uint8_t>()); };
    std::vector<SurfaceKey> keys;
    for (auto& f : scene->formulas()) keys.push_back({f.kernel, f.outputs});
    const auto formulas = Package::open(resources, keys);
    auto shaders = package::Package::open(c);
    if (!shaders) shaders = std::make_shared<const package::Package>();

    PLD_GPU_OPEN(device, tk::options());
    graph::Registry r(*test::base_registry({}, false).freeze());
    package::register_kinds(r);
    package::add_shaders(r, shaders);
    const auto registry = test::kernel_registry_from(*r.freeze(), formulas);
    view3d::TestStore store(*device);
    const auto asked = package::pictures(*frame, *shaders, resources);
    const auto fields = std::make_shared<const package::FrameData>(*frame, shaders, asked.empty() ? nullptr : store.request(asked), 0, store, std::array<U, 2>{16, 8});
    test::FrameSetup f(*device, registry, frame, formulas, steps, graph::Answer::Keep, {}, {}, nullptr, fields);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const test::Products got = test::run_frame(f);
    ASSERT_TRUE(got.error.empty()) << got.error;
    ASSERT_EQ(f.surfaces.size(), readings_.size());

    const eval::PackageResources bytes{[&c](U i) { return c.resource(i); }, U(c.resources.size())};
    const auto evaluator = eval::SceneEvaluator::create(c, d);
    const auto times = evaluator->step_times(3, {steps, 180});
    for (const auto& p : f.surfaces) {
      const Reading& r = readings_.at(p.draw);
      SCOPED_TRACE(r.name);
      const auto field = eval::grid_field(*c.package()->composition()->nodes()->Get(r.node)->kind_as_SampledField(), bytes);
      ASSERT_TRUE(field);
      const std::span<const U> words = got.of(p);
      const U n = U(std::lround(std::sqrt(double(p.layout.count))));
      const U column = field->made(r.column) ? r.twin : r.column;
      double most = 0, turn = 0;
      for (U step = 0; step < p.layout.steps; ++step) {
        const auto moment = field->rows().after(r.seconds ? *r.seconds : eval::FrameGrid::seconds(times[p.layout.steps == 1 ? 0 : step]));
        const auto value = [&](const std::vector<double>& at) {
          std::array<double, 4> v{};
          field->value(column, at, moment, {v.data(), field->width(column)});
          return v[r.component];
        };
        for (U j = 0; j < p.layout.count; ++j) {
          const double u = double(j % n) / (n - 1), v = 2. * (j / n) / (n - 1);
          std::vector<double> at;
          for (const auto& [from, du, dv] : r.place) at.push_back(from + u * du + v * dv);
          const auto word = [&](U k) { return double(std::bit_cast<float>(words[p.layout.draw_offset(step) / 4 + 6 * j + k])); };
          std::array<double, 2> slope{};
          std::vector<std::array<double, 2>> also;  // of folded numbers those of the cells about the place, which may be rounded into either
          double want = 0;
          if (r.width) {
            want = mean(*field, column, r, at, moment);
          } else {
            want = value(at);
            if (field->curved(column) || field->folded(r.column)) {
              std::array<eval::Dual, 3> q{};
              for (U a = 0; a < at.size(); ++a) q[a] = {at[a], {r.place[a][1], r.place[a][2]}};
              std::array<eval::Dual, 4> d{};
              const double seconds = r.seconds ? *r.seconds : eval::FrameGrid::seconds(times[p.layout.steps == 1 ? 0 : step]);
              field->value(column, {q.data(), at.size()}, {seconds, {}}, {d.data(), field->width(column)});
              slope = {d[r.component].d[0], d[r.component].d[1]};
              for (U corner = 0; field->folded(r.column) && corner < 1u << at.size(); ++corner) {
                auto near = q;
                for (U a = 0; a < at.size(); ++a) near[a].v += (corner >> a & 1 ? 1e-4 : -1e-4) * field->axis(a).step;
                field->value(column, {near.data(), at.size()}, {seconds, {}}, {d.data(), field->width(column)});
                also.push_back({d[r.component].d[0], d[r.component].d[1]});
              }
            } else if (r.slopes)
              for (U a = 0; a < at.size(); ++a) {
                const double along = slope_at(*field, value, at, a);
                slope[0] += along * r.place[a][1], slope[1] += along * r.place[a][2];
              }
          }
          if (r.teeth) want += teeth(u);
          EXPECT_NEAR(word(2), want, 1e-4) << "at " << j << " of step " << step << ", which is " << at[0];
          most = std::max(most, std::fabs(want));
          if (r.folds) {  // round each place four sides, each as steep as the cell that lies there, and at the same place
            ASSERT_EQ(p.layout.folds, 3u);
            const auto on = [&](U a) { return std::fabs(at[a] - std::round(at[a])) < 1e-6; };
            for (U side = 1; side <= 4 && (on(0) || on(1)); ++side) {
              std::array<eval::Dual, 2> q{};
              bool inside = true;
              for (U a = 0; a < 2; ++a) {
                const double near = at[a] + ((side - 1) >> a & 1 ? 1e-9 : -1e-9);
                inside &= near >= 0 && near <= field->axis(a).count - 1;
                q[a] = {near, {r.place[a][1], r.place[a][2]}};
              }
              if (!inside) continue;
              eval::Dual d;
              field->value(column, q, {0, {}}, {&d, 1});
              const std::size_t at_side = p.layout.draw_offset(step) / 4 + 6 * std::size_t(side * p.layout.side_corners() + j);
              const double size = std::sqrt(1 + d.d[0] * d.d[0] + d.d[1] * d.d[1]);
              EXPECT_EQ(words[at_side + 2], words[p.layout.draw_offset(step) / 4 + 6 * j + 2]);
              for (U k = 0; k < 2; ++k) EXPECT_NEAR(double(std::bit_cast<float>(words[at_side + 3 + k])), -d.d[k] / size, 1e-2) << j << " on side " << side;
              turn = std::max(turn, std::fabs(d.d[0]));
            }
            if (on(0) || on(1)) continue;
          }
          if (r.teeth) {  // each side of a fold is as steep as its own stretch, and at the same place
            const U x = j % n, each = (n - 1) / 6;
            ASSERT_EQ(p.layout.folds, 1u);
            for (U side = 1; side <= 2 && x % each == 0; ++side) {
              const U entry = x / each;
              if (side == 1 ? entry == 0 : entry == 6) continue;
              const double along = slope[0] + 6 * (side == 1 ? kTeeth[entry] - kTeeth[entry - 1] : kTeeth[entry + 1] - kTeeth[entry]);
              const std::size_t at_side = p.layout.draw_offset(step) / 4 + 6 * std::size_t(side * p.layout.side_corners() + j);
              const double size = std::sqrt(1 + along * along + slope[1] * slope[1]);
              EXPECT_EQ(words[at_side + 2], words[p.layout.draw_offset(step) / 4 + 6 * j + 2]);
              EXPECT_NEAR(double(std::bit_cast<float>(words[at_side + 3])), -along / size, 1e-2) << j << " on side " << side;
              EXPECT_NEAR(double(std::bit_cast<float>(words[at_side + 4])), -slope[1] / size, 1e-2) << j << " on side " << side;
              turn = std::max(turn, std::fabs(along));
            }
            continue;
          }
          if (!r.slopes || r.width) continue;
          const auto lean = [](const std::array<double, 2>& by) {
            const double length = std::sqrt(1 + by[0] * by[0] + by[1] * by[1]);
            return std::array{-by[0] / length, -by[1] / length};
          };
          const auto off = [&](const std::array<double, 2>& by) { return std::max(std::fabs(word(3) - lean(by)[0]), std::fabs(word(4) - lean(by)[1])); };
          for (const auto& by : also)
            if (off(by) < off(slope)) slope = by;
          EXPECT_NEAR(word(3), lean(slope)[0], 2e-3) << j;
          EXPECT_NEAR(word(4), lean(slope)[1], 2e-3) << j;
          turn = std::max(turn, std::fabs(slope[0]));
        }
        if (HasFailure()) return;
      }
      EXPECT_GT(most, 0.1);
      if (r.slopes && !r.width) EXPECT_GT(turn, 0.1);
    }
  }

  /// The slope along axis `a` at the places about `at`, each of the two beside it, mixed as the values are; 0 past an end that is held.
  static double slope_at(const eval::GridField& f, const std::function<double(const std::vector<double>&)>& value, const std::vector<double>& at, U a) {
    const double from = (at[a] - f.axis(a).first) / f.axis(a).step;
    if (f.axis(a).past == S::Spread::Pad && (from < 0 || from > f.axis(a).count - 1)) return 0;
    double sum = 0;
    for (U corner = 0; corner < 1u << f.axes(); ++corner) {
      double share = 1;
      std::vector<double> q(f.axes());
      for (U k = 0; k < f.axes(); ++k) {
        const double place = (at[k] - f.axis(k).first) / f.axis(k).step, low = std::floor(place), w = place - low;
        q[k] = low + (corner >> k & 1), share *= corner >> k & 1 ? w : 1 - w;
      }
      const double last = f.axis(a).count - 1;
      double lo = q[a] - 1, hi = q[a] + 1, apart = 2;
      if (f.axis(a).past == S::Spread::Pad) lo = std::clamp(lo, 0., last), hi = std::clamp(hi, 0., last), apart = std::max(hi - lo, 1.);
      const auto there = [&](double i) {
        std::vector<double> p = q;
        p[a] = i;
        for (U k = 0; k < f.axes(); ++k) p[k] = f.axis(k).first + p[k] * f.axis(k).step;
        return value(p);
      };
      sum += share * (there(hi) - there(lo)) / apart / f.axis(a).step;
    }
    return sum;
  }

  /// The two levels of means about its width, each mixed between its cells.
  static double mean(const eval::GridField& f, U column, const Reading& r, const std::vector<double>& at, eval::RowTable::Moment m) {
    double cells = 1;
    U most = 1;
    for (U a = 0; a < f.axes(); ++a) cells = std::max(cells, r.width / std::fabs(f.axis(a).step)), most = std::max(most, f.axis(a).count);
    const double levels = std::bit_width(most - 1), level = std::min(std::log2(cells), levels), low = std::min(std::floor(level), levels - 1);
    const auto in = [&](double l) {
      const int size = 1 << int(l);
      const auto cell = [&](int i, int j) {
        const int w = int(f.axis(0).count), h = int(f.axis(1).count);
        i = std::clamp(i, 0, (w - 1) / size), j = std::clamp(j, 0, (h - 1) / size);
        double sum = 0;
        int n = 0;
        for (int y = j * size; y < std::min((j + 1) * size, h); ++y)
          for (int x = i * size; x < std::min((i + 1) * size, w); ++x, ++n) {
            std::array<double, 4> v{};
            f.value(column, std::array{f.axis(0).first + x * f.axis(0).step, f.axis(1).first + y * f.axis(1).step}, m, {v.data(), f.width(column)});
            sum += v[r.component];
          }
        return sum / n;
      };
      std::array<double, 2> q, low;
      for (U a = 0; a < 2; ++a) q[a] = ((at[a] - f.axis(a).first) / f.axis(a).step + 0.5) / size - 0.5, low[a] = std::floor(q[a]);
      const int i = int(low[0]), j = int(low[1]);
      return std::lerp(std::lerp(cell(i, j), cell(i + 1, j), q[0] - i), std::lerp(cell(i, j + 1), cell(i + 1, j + 1), q[0] - i), q[1] - j);
    };
    return std::lerp(in(low), in(low + 1), level - low);
  }

  static std::string said(const ir::Diagnostics& d) {
    std::string all;
    for (const auto& i : d.items()) all += std::string(i.code->code) + " " + i.message + "\n";
    return all;
  }

  std::vector<Reading> readings_;
};

std::vector<float> numbers(U count, U width, const std::function<double(U, U)>& f) {
  std::vector<float> v;
  for (U i = 0; i < count; ++i)
    for (U k = 0; k < width; ++k) v.push_back(float(f(i, k)));
  return v;
}

// Given numbers that are straight between their places are folded there, along both ways: a terraced hill, not a round one.
TEST_F(SurfaceFields, AStraightGridIsFoldedAtItsPlaces) {
  et::Package s;
  s.camera();
  const U g = s.grid({et::axis(7, 0, 1), et::axis(5, 0, 1)});
  s.grid_column(g, "hill", 1, et::column_data(numbers(35, 1, [](U i, U) { return double(i * 11 % 7) / 4; })));
  read(s, {.name = "hill", .node = g, .place = {{0, 6, 0}, {0, 0, 2}}, .seconds = 0., .folds = true}, 25);
  draw(s, 1);
}

TEST_F(SurfaceFields, CurvedAcrossBothAxes) {
  et::Package s;
  s.camera();
  const U g = s.grid({et::axis(5, 0, 1), et::axis(3, 0, 1, S::Spread::Repeat)});
  s.grid_column(g, "wave", 1, et::column_data(numbers(15, 1, [](U i, U) { return std::sin(i * 0.7); }))).between = S::SamplesBetween::Curve;
  read(s, {.name = "wave", .node = g, .place = {{-1, 6, 0}, {-2, 1, 3}}, .seconds = 0.}, 31);
  const U bank = s.grid({et::axis(6, 0, 1), et::axis(3, 0, 1, S::Spread::Reflect)});
  s.grid_column(bank, "steps", 1, et::column_data(std::vector<float>{0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 0, 0, 1, 2, 3, 4, 5, 6})).between = S::SamplesBetween::Curve;
  read(s, {.name = "steps", .node = bank, .place = {{0, 5, 0}, {-1, 0, 2}}, .seconds = 0.}, 41);
  const U room = s.grid({et::axis(1, 0, 1), et::axis(2, 0, 1), et::axis(3, 0, 1, S::Spread::Reflect)});
  s.grid_column(room, "room", 1, et::column_data(std::vector<float>{0, 2, 1, 0, -1, 2})).between = S::SamplesBetween::Curve;
  read(s, {.name = "room", .node = room, .place = {{0, .1, 1}, {.125, .5, .125}, {-.3, 2, 2}}, .seconds = 0.});
  const U line = s.grid({et::axis(4, 0, 1, S::Spread::Repeat)}, eval::kFlicksPerSecond);
  s.grid_column(line, "flowing", 1).between = S::SamplesBetween::Curve;
  s.grid_column(line, "flow", 1).between = S::SamplesBetween::Curve;
  s.grid_of(line).flow = 1;
  s.grid_samples(line, 2, {et::column_data(std::vector<float>{0, 1, 0, -1, .2, 1, .5, 0}), et::column_data(std::vector<float>{.3, 1, .75, -.2, -.1, .5, .1, .3})});
  read(s, {.name = "carried", .node = line, .place = {{-1, 3, 1}}, .seconds = .375});
  draw(s, 1);
}

TEST_F(SurfaceFields, AStoredFieldIsReadAsItsDefinitionHasIt) {
  et::Package s;
  s.camera();
  const auto data = [](U count, U width, double phase) {
    return et::column_data(numbers(count, width, [=](U i, U k) { return std::sin(i * 0.7 + phase + k) + 0.01 * (i % 7); }));
  };
  const auto of = [&](std::string name, U node, U column, U component, std::vector<std::array<double, 3>> place, std::optional<double> seconds = 0.) {
    read(s, {.name = std::move(name), .node = node, .column = column, .component = component, .place = std::move(place), .seconds = seconds});
  };
  const U flat = s.grid({et::axis(17, 1, 0.5), et::axis(9, -2, -0.25, S::Spread::Repeat)});
  s.grid_column(flat, "one", 1, data(17 * 9, 1, 0));
  s.grid_column(flat, "three", 3, data(17 * 9, 3, 1));
  s.grid_column(flat, "kind", 1, et::column_data(numbers(17 * 9, 1, [](U i, U) { return i % 5; })), Kind::Whole);
  s.grid_column(flat, "glow", 4, et::column_data(numbers(17 * 9, 4, [](U i, U k) { return k == 3 ? (i % 3) / 2. : 0.2 + (i * (k + 1) % 11) / 4.; })), Kind::Light);
  of("a number, past both ends", flat, 0, 0, {{0.3, 10, 0.1}, {-6, 1, 3.7}});
  of("the second of three", flat, 1, 1, {{1.1, 7, 0}, {-2.1, 0, -0.9}});
  of("a whole number", flat, 2, 0, {{1.13, 7, 0}, {-2.1, 0, -0.9}});
  readings_.back().slopes = false;
  of("a light's colour", flat, 3, 1, {{1.1, 7, 0}, {-2.1, 0, -0.9}});
  readings_.back().slopes = false;
  of("a light's alpha", flat, 3, 3, {{1.1, 7, 0}, {-2.1, 0, -0.9}});
  const U line = s.grid({et::axis(33, 0, 1, S::Spread::Reflect)});
  s.grid_column(line, "one", 1, data(33, 1, 2));
  of("one axis, back and forth", line, 0, 0, {{-40, 100, 3}});
  const U room = s.grid({et::axis(5, 0, 1), et::axis(4, 0, 1), et::axis(3, 0, 1, S::Spread::Repeat)});
  s.grid_column(room, "one", 1, data(60, 1, 3));
  of("three axes", room, 0, 0, {{0.2, 3, 0.5}, {0.1, 0.4, 1.2}, {-1, 2, 0.7}});

  constexpr std::int64_t kStep = 705'600'000 / 10;
  const auto moving = [&](const char* name, std::uint8_t width, U beside, bool flow) {
    const U g = s.grid({et::axis(8, 0, 1), et::axis(8, 0, 1)}, kStep);
    s.grid_column(g, "one", 1).rate = beside == 1 && !flow ? 1 : 0xFFFFFFFFu;
    if (beside) s.grid_column(g, name, width);
    if (flow) s.grid_of(g).flow = 1;
    const auto four = [&](U wide, double phase) {
      return et::column_data(numbers(4 * 64, wide, [=](U i, U k) { return std::sin(i % 64 * 0.7 + phase + i / 64 + k) + 0.01 * (i % 7); }));
    };
    std::vector<std::vector<std::uint8_t>> each{four(1, 0)};
    if (beside) each.push_back(four(width, 2));
    s.grid_samples(g, 4, std::move(each));
    return g;
  };
  const std::vector<std::array<double, 3>> across{{0.4, 6, 0.3}, {0.3, 0.2, 3}};
  const U mixed = moving("", 0, 0, false), cubic = moving("rate", 1, 1, false), followed = moving("flow", 2, 1, true);
  of("between two moments", mixed, 0, 0, across, 0.137);
  of("with its rate", cubic, 0, 0, across, 0.137);
  of("followed", followed, 0, 0, across, 0.137);
  readings_.back().slopes = false;
  of("after the last", cubic, 0, 0, across, 7);
  of("by the scene's time", mixed, 0, 0, across, std::nullopt);
  // Its record says both where its textures and where its folds are. No line of the surface's lies on the field's own.
  read(s, {.name = "on a folded surface, by the scene's time", .node = mixed, .column = 0, .component = 0, .place = {{0.413, 6, 0.3}, {0.28, 0.2, 3}}, .teeth = true}, 25);
  s.t().root = s.frames(60);
  draw(s, 2);
}

TEST_F(SurfaceFields, AFieldThatAShaderMakesIsReadWithItsMeans) {
  et::Package s;
  s.camera();
  const U made = s.grid({et::axis(37, 1, 0.5), et::axis(21, -2, 0.5)});
  const U maker = s.shader(At::DataTexel, "Waves", kMaker);
  s.shader_of(maker).width = 37, s.shader_of(maker).height = 21, s.shader_of(maker).format = S::TexelFormat::Float4;
  s.shader_value(maker, "up", {0.5});
  S::ColumnT& c = s.grid_column(made, "moved", 4);
  c.source = S::ColumnSource::Made, c.maker = maker, c.least = {-0.25, 0, 0, 0}, c.greatest = {3, 1.5, 21, 1};
  s.grid_column(made, "twin", 3, et::column_data(numbers(37 * 21, 3, [](U i, U k) {
    const double v = waves(i % 37, i / 37)[k];
    return k == 0 ? std::clamp(v, -0.25, 3.) : k == 1 ? std::min(v, 1.5) : v;
  })));
  for (const U k : {0u, 1u}) read(s, {.name = "made", .node = made, .column = 0, .component = k, .place = {{0.7, 19, 0.2}, {-2.3, 0.4, 5}}, .twin = 1});
  for (const double width : {0.3, 1.3, 2.0, 3.1, 40.0})
    read(s, {.name = "its mean over " + std::to_string(width), .node = made, .column = 0, .component = 1, .place = {{0.7, 19, 0.2}, {-2.3, 0.4, 5}}, .width = width, .twin = 1});
  s.t().root = s.frames(60);
  draw(s, 1);
}

}  // namespace
}  // namespace palladion::render::exprnodes
