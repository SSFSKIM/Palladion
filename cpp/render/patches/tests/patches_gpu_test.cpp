// engine.expr_patches on a GPU: its samples stand where slide() puts them, are the formula's, and make one closed skin whatever
// the levels of the patches beside each other, bit for bit.
#include <gtest/gtest.h>

#include <bit>
#include <map>
#include <unordered_map>

#include "exprnodes/tests/world.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/patches/chooser.h"
#include "world.h"

namespace palladion::render::patches::testing {
namespace {

namespace tk = gpu::testkit;
namespace expr_test = exprnodes::test;
using exprnodes::Evaluator, exprnodes::StreamsLayout;
using Words = std::span<const U>;

/// The table that a frame's words hold.
Grid unpacked(const scene::Patches& p) {
  const std::vector<U>& w = p.words;
  Grid g;
  g.range.bases = {w[1], w[2]}, g.range.closed = {(w[3] & 1) != 0, (w[3] & 2) != 0};
  g.shift = w[4], g.across = w[5], g.down = g.range.bases[1] << (kUnit - g.shift);
  for (U n = 0; n < w[0]; ++n) g.patches.push_back({w[10 + 3 * n], w[11 + 3 * n], w[12 + 3 * n]});
  const U tiles = w[6], points = w[7];
  for (U at = tiles; at < points; at += 5) g.tiles.push_back({{(w[at] - points) / 2, (w[at + 1] - points) / 2, (w[at + 2] - points) / 2, (w[at + 3] - points) / 2}, w[at + 4] ? (w[at + 4] - tiles) / 5 : 0});
  for (U at = points; at < w.size(); at += 2) g.points.push_back({std::bit_cast<float>(w[at]), std::bit_cast<float>(w[at + 1])});
  return g;
}

struct Asked {
  const Shape* shape;
  std::vector<double> times;  // of the shutter's steps
  double height = 540;
  std::array<bool, 2> backwards{};
  std::vector<U> rest{};  // of a bent one, the nodes that say where its point is at rest
};

class Patches : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (!dev_) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (!tk::runsKernels(*dev_)) GTEST_SKIP() << "the trace device runs no kernel";
  }
  void TearDown() override {
    if (dev_) {
      EXPECT_TRUE(tk::noErrors(*dev_));
      tk::drain(dev_);
    }
  }

  struct Drawn {
    std::shared_ptr<const scene::FrameDescription> frame;
    scene::Draw3 draw;
    StreamsLayout layout;
    std::vector<std::vector<U>> products;
    Words words() const { return Words(products.at(0)).first(layout.bytes() / 4); }
    Words number() const { return Words(products.at(0)).subspan(layout.bytes() / 4); }
    Words rest() const { return Words(products.at(0)).subspan(exprnodes::rest_words(draw, layout)); }
  };
  static scene::Draw3 draw_of(const Asked& of, expr_test::Resources& res, std::uint32_t number = ~0u) {
    const Shape& s = *of.shape;
    std::vector<std::uint32_t> all = s.outputs, renumbered;
    if (number != ~0u) all.push_back(s.outputs[number]);
    all.insert(all.end(), of.rest.begin(), of.rest.end());
    const eval::Graph kernel = eval::part_of(s.graph.graph, all, renumbered, [](eval::ExprNode&) {});
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Kernel;
    d.kernel.kernel = res.add(kernel);
    d.kernel.outputs = {renumbered.begin(), renumbered.begin() + 3};
    if (number != ~0u) {
      scene::ValueColor by;
      by.value = schema::SurfaceValue::Formula, by.low = -1, by.high = 1, by.share = 1, by.output = renumbered[3];
      d.color_by = by;
    }
    if (!of.rest.empty()) d.kernel.rest = {renumbered.end() - 3, renumbered.end()};
    d.kernel.leaf_count = U(std::ranges::count(kernel.nodes, eval::ExprOp::Time, &eval::ExprNode::op));
    for (const double t : of.times)
      if (d.kernel.leaf_count) d.kernel.params.push_back(float(t));
    d.kernel.u_samples = d.kernel.v_samples = 2;
    d.kernel.domain = {float(s.u0), float(s.u1), float(s.v0), float(s.v1)};
    if (of.backwards[0]) std::swap(d.kernel.domain[0], d.kernel.domain[1]);
    if (of.backwards[1]) std::swap(d.kernel.domain[2], d.kernel.domain[3]);
    scene::Mat4 m{};
    m[0] = m[5] = m[10] = m[15] = 1;
    d.model = {scene::Pose(m)};

    // As by_the_picture gives them, without its reading of a camera.
    const Made made(s);
    Range range = made.range;
    for (int k = 0; k < 4; ++k) range.domain[k] = d.kernel.domain[k];
    range.closed = closes(*made.misses, made.at(of.times[of.times.size() / 2]), range.domain);
    Bounds bounds(made.misses, made.at(of.times[of.times.size() / 2]), range);
    d.kernel.bases = range.bases;
    const eval::Eye eye = eye_of(s.flight(0), of.height);
    d.kernel.patches = std::make_shared<const scene::Patches>(packed(grid_of(*made.misses, made.at(of.times[of.times.size() / 2]), bounds, eval::kAtRest, {&eye, 1}, {})));
    d.kernel.u_samples = kSide, d.kernel.v_samples = kSide * d.kernel.patches->count;
    return d;
  }
  Drawn drawn(const Asked& of, Evaluator evaluator, const exprnodes::Options& options = {}, std::vector<std::pair<std::string, std::uint64_t>> tuning = {}, std::uint32_t number = ~0u) {
    Drawn out;
    expr_test::Resources res;
    out.draw = draw_of(of, res, number);
    out.frame = expr_test::frame_of({out.draw});
    const std::shared_ptr<const scene::FrameDescription> frames[] = {out.frame};
    const auto package = exprnodes::Package::open(res.fn(), exprnodes::surfaces_of(frames));
    auto registry = evaluator == Evaluator::Tape ? expr_test::tape_registry(options) : expr_test::kernel_registry(package, options);
    expr_test::FrameSetup setup(*dev_, registry, out.frame, package, U(of.times.size()), graph::Answer::Keep, {}, std::move(tuning));
    const expr_test::Products got = expr_test::run_frame(setup);
    EXPECT_EQ(got.error, "");
    out.products = got.words;
    out.layout = setup.surfaces.at(0).layout;
    EXPECT_EQ(out.products.at(0).size() * 4, out.layout.bytes() * ((number == ~0u ? 1 : 2) + (of.rest.empty() ? 0 : 1)));
    return out;
  }
  /// Several in one frame: each one's words, as its reader finds them.
  std::vector<std::vector<U>> together(const std::vector<Asked>& of, Evaluator evaluator) {
    expr_test::Resources res;
    std::vector<scene::Draw3> draws;
    for (const Asked& a : of) draws.push_back(draw_of(a, res));
    const auto frame = expr_test::frame_of(draws);
    EXPECT_EQ(exprnodes::groups_of(*frame->scene3).size(), 1u);
    const std::shared_ptr<const scene::FrameDescription> frames[] = {frame};
    const auto package = exprnodes::Package::open(res.fn(), exprnodes::surfaces_of(frames));
    expr_test::FrameSetup setup(*dev_, evaluator == Evaluator::Tape ? expr_test::tape_registry({}) : expr_test::kernel_registry(package, {}), frame, package, U(of[0].times.size()), graph::Answer::Keep, {}, {});
    const expr_test::Products got = expr_test::run_frame(setup);
    EXPECT_EQ(got.error, "");
    std::vector<std::vector<U>> out;
    for (const exprnodes::Member& m : exprnodes::groups_of(*frame->scene3)[0].members)
      out.emplace_back(got.words.at(0).begin() + std::ptrdiff_t(m.offset / 4), got.words[0].begin() + std::ptrdiff_t((m.offset + m.layout.bytes()) / 4));
    return out;
  }
  std::unique_ptr<gpu::Device> dev_;
};

struct Corners {
  Words words;
  const StreamsLayout& l;
  U step;
  std::array<U, 3> bits(U i) const {
    const std::size_t at = l.draw_offset(step) / 4 + 6 * i;
    return {words[at], words[at + 1], words[at + 2]};
  }
  std::array<double, 3> vec(U i, U from) const {
    const std::size_t at = l.draw_offset(step) / 4 + 6 * i + from;
    return {std::bit_cast<float>(words[at]), std::bit_cast<float>(words[at + 1]), std::bit_cast<float>(words[at + 2])};
  }
  std::array<float, 2> share(U i) const {
    const std::size_t at = l.shares_offset(step) / 4 + 2 * i;
    return {std::bit_cast<float>(words[at]), std::bit_cast<float>(words[at + 1])};
  }
  U flags(U i) const { return words[l.flags_offset(step) / 4 + i]; }
  U index(U i) const { return words[l.index_offset(step) / 4 + i]; }
};

/// What is wrong with a surface's streams.
struct Judged {
  std::size_t samples = 0, slid = 0, off = 0, bits = 0, apart = 0, open = 0, turned = 0, edges = 0;
  double share = 0, place = 0;  // the largest distances: of a share from slide()'s, of a position from the formula's
};
Judged judge(const Made& made, const Asked& of, const StreamsLayout& l, Words words, const scene::Kernel& kernel, const std::vector<double>& times) {
  const Grid g = unpacked(*kernel.patches);
  Judged out;
  for (U step = 0; step < l.steps; ++step) {
    const Corners c{words, l, step};
    std::unordered_map<std::uint64_t, std::array<U, 3>> places;  // a place's position, by its shares
    std::unordered_map<std::uint64_t, std::array<U, 2>> shares;  // a point's shares, by its whole numbers
    std::vector<std::uint64_t> name(l.count);
    double size = 0;
    for (U n = 0; n < g.patches.size(); ++n)
      for (U r = 0; r < kPoints; ++r) {
        const U i = n * kPoints + r;
        const U w = kUnit - 4 - g.patches[n].level;
        const U a = (g.patches[n].a * 16 + r % kSide) << w, b = (g.patches[n].b * 16 + r / kSide) << w;
        const auto want = slide(g, a, b), got = c.share(i);
        ++out.samples;
        out.slid += got[0] * g.range.bases[0] * std::ldexp(1., kUnit) != a || got[1] * g.range.bases[1] * std::ldexp(1., kUnit) != b;
        for (int k = 0; k < 2; ++k) out.share = std::max(out.share, std::fabs(double(got[k]) - want[k]));
        const auto [same, first] = shares.try_emplace(std::uint64_t(a) << 32 | b, std::array{std::bit_cast<U>(got[0]), std::bit_cast<U>(got[1])});
        out.bits += !first && same->second != std::array{std::bit_cast<U>(got[0]), std::bit_cast<U>(got[1])};
        // The formula there, in 64 bits, by the shares as the card has them.
        const double uv[] = {std::lerp(double(kernel.domain[0]), double(kernel.domain[1]), double(got[0])), std::lerp(double(kernel.domain[2]), double(kernel.domain[3]), double(got[1]))};
        std::array<double, 3> p;
        made.program->evaluate(eval::Point{times[step], uv}, std::span<double>(p));
        const auto at = c.vec(i, 0);
        for (int k = 0; k < 3; ++k) out.place = std::max(out.place, std::fabs(p[std::size_t(k)] - at[std::size_t(k)])), size = std::max(size, std::fabs(p[std::size_t(k)]));
        // The other end of a closed range is the same place.
        std::array<float, 2> held = got;
        for (int k = 0; k < 2; ++k)
          if (g.range.closed[std::size_t(k)] && held[std::size_t(k)] == 1) held[std::size_t(k)] = 0;
        name[i] = std::uint64_t(std::bit_cast<U>(held[0])) << 32 | std::bit_cast<U>(held[1]);
        const auto [it, fresh] = places.try_emplace(name[i], c.bits(i));
        out.apart += !fresh && it->second != c.bits(i);
      }
    out.place /= std::max(size, 1e-9);
    // Every side of a triangle is another's too, unless it lies at an end of the range that is open.
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::pair<int, std::array<U, 2>>> sides;
    const bool flipped = (kernel.domain[1] < kernel.domain[0]) != (kernel.domain[3] < kernel.domain[2]);
    for (U t = 0; t < 2 * l.cells; ++t) {
      const std::array<U, 3> v{c.index(3 * t), c.index(3 * t + 1), c.index(3 * t + 2)};
      if (name[v[0]] == name[v[1]] || name[v[1]] == name[v[2]] || name[v[0]] == name[v[2]]) continue;
      const auto a = c.share(v[0]), b = c.share(v[1]), d = c.share(v[2]);
      const double area = (double(b[0]) - a[0]) * (double(d[1]) - a[1]) - (double(b[1]) - a[1]) * (double(d[0]) - a[0]);
      out.turned += (area < 0) != flipped && area != 0;
      for (int k = 0; k < 3; ++k) {
        const U x = v[std::size_t(k)], y = v[std::size_t((k + 1) % 3)];
        auto& side = sides[std::minmax(name[x], name[y])];
        ++side.first, side.second = {x, y};
      }
    }
    out.edges += sides.size();
    for (const auto& [_, side] : sides) {
      if (side.first % 2 == 0) continue;
      const auto a = c.share(side.second[0]), b = c.share(side.second[1]);
      const auto end = [&](std::size_t k) { return !g.range.closed[k] && a[k] == b[k] && (a[k] == 0 || a[k] == 1); };
      out.open += !end(0) && !end(1);
    }
  }
  return out;
}

const std::vector<Shape>& all_shapes() {
  static const std::vector<Shape> all = eval::testing::shapes();
  return all;
}
const Shape& shape(std::string_view name) { return *std::ranges::find(all_shapes(), name, &Shape::name); }

TEST_F(Patches, EverySurfaceIsOneSkinOfItsFormula) {
  for (const Evaluator e : {Evaluator::Tape, Evaluator::Kernel})
    for (const Shape& s : all_shapes()) {
      if (e == Evaluator::Tape && s.name == "wind") continue;  // longer than the interpreter's registers
      const Asked of{&s, {s.time}};
      const Drawn d = drawn(of, e);
      const Judged j = judge(Made(s), of, d.layout, d.words(), d.draw.kernel, of.times);
      std::printf("%-12s %-6s | %7zu samples, %6zu slid | shares off by %.1e, places by %.1e of the size | %zu sides\n", s.name.c_str(), e == Evaluator::Tape ? "tape" : "kernel", j.samples, j.slid, j.share, j.place, j.edges);
      EXPECT_LT(j.share, 2e-6) << s.name;
      EXPECT_LT(j.place, s.name == "jump" ? 1 : 2e-5) << s.name;  // a rounding may take a place over the jump
      EXPECT_EQ(j.bits, 0u) << s.name << ": points of two patches at one place stand apart";
      EXPECT_EQ(j.apart, 0u) << s.name << ": one place, two positions";
      EXPECT_EQ(j.open, 0u) << s.name << ": a side of a triangle that no other has";
      EXPECT_EQ(j.turned, 0u) << s.name;
      EXPECT_GT(j.edges, 100u);
    }
}

// A range given backwards has its triangles the other way about, and closes as well.
TEST_F(Patches, ARangeGivenBackwards) {
  for (const char* name : {"torus", "sphere", "storm"})
    for (const std::array<bool, 2> backwards : {std::array{true, false}, {false, true}, {true, true}}) {
      const Asked of{&shape(name), {1}, 270, backwards};
      const Drawn d = drawn(of, Evaluator::Tape);
      const Judged j = judge(Made(*of.shape), of, d.layout, d.words(), d.draw.kernel, of.times);
      EXPECT_EQ(j.apart + j.open + j.turned + j.bits, 0u) << name;
      // The normals are on the side that the triangles are seen from.
      const Corners c{d.words(), d.layout, 0};
      std::size_t against = 0, asked = 0;
      for (U t = 0; t < 2 * d.layout.cells; ++t) {
        const std::array<U, 3> v{c.index(3 * t), c.index(3 * t + 1), c.index(3 * t + 2)};
        const auto a = c.vec(v[0], 0), b = c.vec(v[1], 0), e = c.vec(v[2], 0), n = c.vec(v[0], 3);
        const std::array x{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, y{e[0] - a[0], e[1] - a[1], e[2] - a[2]};
        const std::array across{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
        const double area = std::sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
        if (!(area > 1e-7)) continue;
        ++asked, against += across[0] * n[0] + across[1] * n[1] + across[2] * n[2] < 0;
      }
      // N is cross(P_u, P_v), which a range given backwards doesn't turn; its triangles are turned to that.
      EXPECT_LT(against, asked / 200) << name << " " << backwards[0] << backwards[1];
      EXPECT_GT(asked, 1000u);
    }
}

// Every step of the shutter has the frame's one table, its own shape, and shares that lie behind its own vertices.
TEST_F(Patches, EachStepHasItsOwnShapeAndTheSamePlaces) {
  const Asked of{&shape("storm"), {3, 3.005, 3.01, 3.015}, 270};
  for (const Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
    const Drawn d = drawn(of, e);
    ASSERT_EQ(d.layout.steps, 4u);
    const Judged j = judge(Made(*of.shape), of, d.layout, d.words(), d.draw.kernel, of.times);
    EXPECT_LT(j.place, 2e-5);
    EXPECT_EQ(j.apart + j.open + j.turned + j.bits, 0u);
    const Corners first{d.words(), d.layout, 0}, last{d.words(), d.layout, 3};
    EXPECT_EQ(first.share(200), last.share(200));
    EXPECT_NE(first.bits(200), last.bits(200));
  }
}

// Small ones share a node, and each is what it is alone.
TEST_F(Patches, SeveralInOneNode) {
  const std::vector<Asked> all{{&shape("torus"), {0, 1}, 100}, {&shape("sphere"), {0, 1}, 60}, {&shape("torus"), {0, 1}, 60}, {&shape("plane"), {0, 1}, 60}, {&shape("sheet"), {.4, .41}, 60}, {&shape("sheet"), {.7, .71}, 100}};
  for (const Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
    std::vector<Asked> still(all.begin(), all.begin() + 4), moving(all.begin() + 4, all.end());  // nodes of their own, by whether they have leaves
    for (const auto& of : {still, moving}) {
      const auto got = together(of, e);
      ASSERT_EQ(got.size(), of.size());
      for (std::size_t i = 0; i < of.size(); ++i) EXPECT_EQ(got[i], drawn(of[i], e).products[0]) << i;
    }
  }
}

// The number that a colour follows is asked at the surface's own places, and lies behind it as its positions do.
TEST_F(Patches, TheNumberOfItsColour) {
  const Asked of{&shape("ripple"), {shape("ripple").time}, 270};
  const Drawn d = drawn(of, Evaluator::Kernel, {}, {}, 2);
  const Corners c{d.words(), d.layout, 0}, n{d.number(), d.layout, 0};
  std::size_t wrong = 0;
  for (U i = 0; i < d.draw.kernel.patches->count * kPoints; ++i) wrong += c.bits(i)[2] != n.bits(i)[0];
  EXPECT_EQ(wrong, 0u);

  // Where the range closes the place at one end is the other's, and the number is not: it may be the range's own.
  Shape round = shape("torus");
  round.outputs.push_back(round.graph.param(0).id);
  const Asked closed{&round, {0}, 270};
  const Drawn t = drawn(closed, Evaluator::Kernel, {}, {}, 3);
  const Corners s{t.words(), t.layout, 0}, own{t.number(), t.layout, 0};
  std::size_t ends = 0;
  for (U i = 0; i < t.draw.kernel.patches->count * kPoints; ++i) {
    EXPECT_NEAR(own.vec(i, 0)[0], std::lerp(round.u0, round.u1, double(s.share(i)[0])), 1e-5);
    ends += s.share(i)[0] == 1;
  }
  EXPECT_GT(ends, 50u);
}

// At a sphere's poles the formula has no normal: the ones there point outwards as the mesh's do.
// Where a bent surface's points are at rest lies behind it, at its own places: past the number of its colour, where it has one. A
// flat sheet that is rolled into a tube closes, and at rest its two ends are as far apart as ever.
TEST_F(Patches, WhereItsPointsAreAtRest) {
  Shape rolled = shape("torus");
  using E = eval::Builder::E;
  const E u = rolled.graph.param(0), v = rolled.graph.param(1);
  rolled.outputs.push_back((u * 2).id);
  const std::vector<U> rest{(u * 3).id, (v * 5).id, (u + v).id};
  for (const U number : {~0u, 3u})
    for (const Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
      Asked of{&rolled, {0}, 270};
      of.rest = rest;
      const Drawn d = drawn(of, e, {}, {}, number);
      const Corners s{d.words(), d.layout, 0}, own{d.rest(), d.layout, 0};
      std::size_t ends = 0;
      double off = 0;
      for (U i = 0; i < d.draw.kernel.patches->count * kPoints; ++i) {
        const double at[] = {std::lerp(rolled.u0, rolled.u1, double(s.share(i)[0])), std::lerp(rolled.v0, rolled.v1, double(s.share(i)[1]))}, want[] = {3 * at[0], 5 * at[1], at[0] + at[1]};
        for (std::size_t k = 0; k < 3; ++k) off = std::max(off, std::fabs(own.vec(i, 0)[k] - want[k]));
        ends += s.share(i)[0] == 1 || s.share(i)[1] == 1;
      }
      EXPECT_LT(off, 1e-4);
      EXPECT_GT(ends, 50u);
    }
}

TEST_F(Patches, APoleHasTheMeshesNormal) {
  // From far and near, so that the row beside a pole stands where it is, part of the way, and at the pole itself.
  for (const double height : {60., 270., 540., 1080., 4320.}) {
    const Asked of{&shape("sphere"), {0}, height};
    const Drawn d = drawn(of, Evaluator::Kernel);
    const Corners c{d.words(), d.layout, 0};
    std::size_t poles = 0, wrong = 0, undetermined = 0;
    double least = 1;
    for (U t = 0; t < 6 * d.layout.cells; ++t) {
      const U i = c.index(t);
      const auto p = c.vec(i, 0), n = c.vec(i, 3);
      undetermined += (c.flags(i) & 8) != 0;
      poles += (c.flags(i) & 1) != 0;
      const double by = (p[0] * n[0] + p[1] * n[1] + p[2] * n[2]) / std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
      // A pole's own triangles lean by two cells at most; elsewhere it is the formula's.
      least = std::min(least, by), wrong += by < .99;
    }
    printf("%4g high: %zu corners at a pole; a normal leans by %.2f degrees at most\n", height, poles, std::acos(least) * 180 / 3.14159265358979);
    EXPECT_GT(poles, 0u) << height;
    EXPECT_EQ(undetermined, 0u) << height;
    EXPECT_EQ(wrong, 0u) << height;
  }
}

// However the passes are cut, and drawn again: the same bytes.
TEST_F(Patches, ACutGivesTheSameBytes) {
  for (const char* name : {"torus", "crease"}) {
    const Asked of{&shape(name), {1}, 270};
    for (const Evaluator e : {Evaluator::Tape, Evaluator::Kernel}) {
      const Drawn whole = drawn(of, e);
      std::size_t dispatched = 0;
      exprnodes::Options fine;
      fine.coefficients = exprnodes::finest_fixture(100'000);
      fine.observe = [&](exprnodes::Pass, const exprnodes::Options::Dispatched&) { ++dispatched; };
      EXPECT_EQ(drawn(of, e, fine, {{"dispatch_ns", 100'000}}).products, whole.products) << name;
      EXPECT_GT(dispatched, 100u);
      EXPECT_EQ(drawn(of, e).products, whole.products) << name;
    }
  }
}

}  // namespace
}  // namespace palladion::render::patches::testing
