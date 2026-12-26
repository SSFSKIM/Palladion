// engine.rows on a GPU against eval/tables.h's own values: what is stored, mixed at a moment between two samples, formulas
// one behind the other, rows that come and go, and where copies stand.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "palladion/eval/resources.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "store.h"
#include "table_build.h"

namespace palladion::render::rows {
namespace {

namespace tk = gpu::testkit;
using namespace eval::test;
using eval::RowAsk;
using eval::RowTables;
using eval::RowWork;
using Column = S::ColumnSource;

inline constexpr char kRead[] = "check.rows", kWords[] = "check.rows.words";

/// A picture that is the product's words, read back.
void register_reader(graph::Registry& r) {
  using namespace graph;
  std::string why;
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  PortDecl in;
  in.name = "rows";
  in.domain = Domain::Data;
  in.structure = Structure::Records;
  k.inputs = {in};
  ParamDecl words;
  words.name = "words";
  words.type = ParamType::U32;
  k.params = {words};
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kRead, i.id = kRead, i.group = kRead;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [](const SizeContext& s) { return std::vector<std::vector<std::uint64_t>>{{4 * std::uint64_t(s.nodes.front()->params[0].u)}}; };
  i.exec.record = [](RecordContext& rc) { rc.list.copy(rc.pass, 0, 0, 4 * std::uint64_t(rc.nodes.front()->params[0].u)); };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) {
    ASSERT_TRUE(r.prefer(kRead, cls, {kRead}, &why)) << why;
  }
}

/// The tables of a package made by hand.
struct Open {
  std::unique_ptr<Built> built;
  std::shared_ptr<const RowTables> tables;
  explicit Open(Rows& s) : built(build(s)) {
    if (!built) return;
    const ir::Container& c = *built->container;
    const eval::PackageResources resources{[&c](std::uint32_t i) { return c.resource(i); }, std::uint32_t(c.resources.size())};
    std::string error;
    auto t = RowTables::open(*c.package(), eval::package_graph(*c.package(), resources), resources, error);
    EXPECT_TRUE(t) << error;
    if (t) tables = std::make_shared<const RowTables>(std::move(*t));
  }
};

class RowsOnTheGpu : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (dev_) return;
    if (tk::required()) FAIL() << "no device: " << why;
    GTEST_SKIP() << "no device: " << why;
  }
  void TearDown() override {
    if (!dev_) return;
    EXPECT_TRUE(tk::noErrors(*dev_));
    tk::drain(dev_);
  }

  /// The words of the product of `ask` at these instants, and through `work` what was asked. `before`: what an earlier shot of the
  /// same film asks, whose kernels are registered with this one's.
  std::vector<std::uint32_t> run(const Open& o, std::shared_ptr<const RowAsk> ask, std::span<const RowTables::Instant> at, RowWork* work = nullptr,
                                 std::uint64_t dispatch_ns = 0, std::shared_ptr<const RowAsk> before = nullptr) {
    std::string error;
    const auto fail = [&](const std::string& why) { return ADD_FAILURE() << why, std::vector<std::uint32_t>(); };
    auto w = std::make_shared<const RowWork>(RowTables::work(o.tables, ask, at));
    if (work) *work = *w;
    graph::Registry r;
    graph::register_graph_tuning(r);
    register_kind(r);
    const auto package = Package::open({&ask, 1});
    const std::shared_ptr<const Package> shots[] = {before ? Package::open({&before, 1}) : nullptr, package};
    add_rows(r, before ? Package::join(shots) : package);
    register_reader(r);
    const auto reg = r.freeze();
    const auto pipelines = graph::Pipelines::warm(*reg, *dev_, nullptr, &error);
    if (!pipelines) return fail(error);
    auto p = graph::builtin_preset("master-1080p", *reg);
    if (!p) return fail("no preset");
    p->settings->shutter_steps = std::uint32_t(at.size()), p->settings->output_width = 16, p->settings->output_height = 8;
    if (dispatch_ns) {
      if (!p->tuning) p->tuning = std::make_unique<schema::TuningT>();
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "dispatch_ns", t->value = dispatch_ns;
      p->tuning->entries.push_back(std::move(t));
    }
    const auto preset = graph::resolve_preset(*p, *reg, dev_->deviceClass(), dev_->facts(), &error);
    if (!preset) return fail(error);

    view3d::TestStore store(*dev_);
    auto residents = std::make_shared<Residents>(std::span(&w, 1), nullptr);
    if (!residents->requests().empty()) residents->found(store.request(residents->requests()), 0);
    auto data = std::make_shared<FrameData>(FrameData{package, {w}, residents});
    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {64, 36};
    v.steps.assign(1, scene::CameraStep{});
    db.view(v);
    regions::Producers producers;
    producers.rows = data;
    const regions::FrameContext ctx(db.finish(), *p->settings, {}, producers);
    const Layout layout = layout_of(*w);
    graph::GraphBuilder b(*reg);
    const auto node = b.add(kKind, {graph::Value::of(w->hash)});
    b.picture(b.add(kRead, {graph::Value::u32(std::uint32_t(layout.words))}, {{graph::Input::of(node)}}));
    auto built = b.build();
    if (!built.graph) return fail(built.errors.at(0).to_string());
    const graph::Canonical canon = graph::canonical(*built.graph);
    const auto lowered = graph::lower(canon.shape, *preset, *reg);
    if (!lowered.plan) return fail(lowered.error);
    graph::LocalResolver resolver(*dev_, dev_->derivedBudget());
    resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    graph::InstanceContext ic;
    ic.graph = &*built.graph, ic.canonical = &canon, ic.plan = lowered.plan.get(), ic.registry = reg, ic.preset = &*preset;
    ic.resolver = &resolver, ic.pipelines = pipelines, ic.device = dev_.get(), ic.count_dispatches = true, ic.lifetime_fill = 0xA5A5A5A5u;
    ic.frame = ctx.context();
    const graph::Instantiated in = graph::instantiate(ic);
    if (!in.instance) return fail(in.error);
    std::vector<std::uint32_t> out;
    for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
      const graph::Unit& u = in.instance->units[ui];
      auto a = dev_->admit(dev_->frameBudget(), u.reservation);
      if (!a.frame) return fail("not admitted: " + a.what);
      if (!graph::prepare(*in.instance, ui, *a.frame, ic, &error)) return fail(error);
      auto rec = dev_->record(a.frame, u.graph, u.bindings, u.labels);
      if (!graph::record(*in.instance, ui, *rec, *dev_, ic, &error)) return fail(error);
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s)
          if (u.graph.slots[s].memory == gpu::Memory::Readback)
            if (const auto bytes = raw->readback(s); bytes.size() >= 4 * layout.words) out.resize(layout.words), std::memcpy(out.data(), bytes.data(), 4 * layout.words);
      });
      gpu::Serial last = 0;
      for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef seg{rec, s};
        last = dev_->submit({&seg, 1});
      }
      const gpu::Completion done = dev_->wait(last);
      if (done.outcome != gpu::Outcome::Completed) return fail("not completed: " + done.what);
      dev_->wait(dev_->mark());
      a.frame->release();
    }
    if (out.empty()) return fail("nothing was read back");
    return out;
  }
  std::unique_ptr<gpu::Device> dev_;
};

std::vector<RowTables::Instant> instants(std::initializer_list<double> samples, std::span<const double> reads = {}) {
  std::vector<RowTables::Instant> out;
  for (const double s : samples) out.push_back({std::int64_t(std::nearbyint(s * double(kStep))), reads});
  return out;
}
bool number(std::uint32_t bits) { return (bits & 0x7F800000u) != 0x7F800000u; }

/// A table of `n` rows with a sampled column of every kind, some rows missing now and then, and formulas over them.
struct Everything : Rows {
  std::uint32_t t;
  std::vector<std::uint32_t> all;  // its columns, but the rates
  explicit Everything(std::uint32_t n, bool absent = true) {
    t = Rows::table(n);
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(-3, 3), one(0, 1);
    const auto random = [&](std::uint32_t count, auto& from) {
      std::vector<double> v(count);
      for (double& x : v) x = from(rng);
      return v;
    };
    std::vector<std::uint32_t> names(n);
    for (std::uint32_t r = 0; r < n; ++r) names[r] = 3 * n - 2 * r;
    of(t).numbers = std::make_unique<S::ResourceRef>(ref(list(names)));
    std::vector<float> c(3 * n);
    for (float& x : c) x = float(u(rng));
    constants(t, "still", Kind::Place, 3, c);                                 // 0
    column(t, "place", Kind::Place, 3, Column::Sampled).rate = 2;             // 1
    column(t, "speed", Kind::Number, 3, Column::Sampled);                     // 2
    column(t, "turn", Kind::Turn, 4, Column::Sampled);                        // 3
    column(t, "roll", Kind::Turn, 4, Column::Sampled).rate = 5;               // 4
    column(t, "spin", Kind::Number, 3, Column::Sampled);                      // 5
    column(t, "tint", Kind::Color, 4, Column::Sampled);                       // 6
    column(t, "glow", Kind::Light, 4, Column::Sampled);                       // 7
    column(t, "which", Kind::Whole, 1, Column::Sampled);                      // 8
    for (int k = 0; k < 4; ++k) {
      std::vector<std::uint32_t> there;
      for (std::uint32_t r = 0; r < n; ++r)
        if (!absent || k == 1 || rng() % 4) there.push_back(r);
      const std::uint32_t m = std::uint32_t(there.size());
      samples(t, {random(3 * m, u), random(3 * m, u), random(4 * m, u), random(4 * m, u), random(3 * m, u), random(4 * m, one), random(4 * m, one), random(m, u)}, 1,
              absent && k != 1 ? &there : nullptr);
    }
    const eval::E row = b.param(0), number = b.param(1), i = row;
    formula(t, "phase", {b.column(reads(t, 1, 0)) * number + b.time()});                                                      // 9
    formula(t, "beside", {b.column(reads(t, 9), row - 1), b.column(reads(t, 0, 2), row + b.constant(.4)) , b.column(reads(t, eval::kRowNumber == 0 ? 0 : 0, eval::kRowNumber), row + 1)}, Kind::Number);  // 10
    formula(t, "about", {b.column(reads(t, 10, 0)), row, b.constant(1), number}, Kind::Turn);                                  // 11
    all = {0, 1, 3, 4, 6, 7, 8, 9, 10, 11};
  }
};

TEST_F(RowsOnTheGpu, EveryColumnIsWhatTheProcessorSays) {
  for (const bool absent : {true, false}) {
    Everything s(700, absent);
    const Open o(s);
    ASSERT_TRUE(o.tables);
    const auto ask = std::make_shared<const RowAsk>(o.tables->keeping(s.t, s.all));
    const auto at = instants({0, .3, 1, 1.75, 2.5, 9});
    RowWork w;
    const auto got = run(o, ask, at, &w);
    ASSERT_FALSE(got.empty());
    const Layout l = layout_of(w);
    ASSERT_EQ(l.steps, at.size());
    for (std::size_t c = 0; c < s.all.size(); ++c) {
      const std::uint32_t width = o.tables->width(s.t, s.all[c]);
      double worst = 0;
      std::size_t none = 0, wrong = 0;
      for (std::uint32_t step = 0; step < l.steps; ++step)
        for (std::uint32_t r = 0; r < l.rows; ++r) {
          double v[4]{};
          const bool there = o.tables->value(s.t, s.all[c], r, at[step], {v, width});
          for (std::uint32_t k = 0; k < width; ++k) {
            const std::uint32_t bits = got[l.kept[c] + (std::size_t(step) * l.rows + r) * width + k];
            const bool is = there && std::isfinite(v[k]);
            none += !is;
            if (is != number(bits)) {
              if (!wrong++) ADD_FAILURE() << "column " << s.all[c] << " step " << step << " row " << r << " [" << k << "] " << v[k] << " there " << there;
            } else if (is) {
              worst = std::max(worst, std::abs(double(std::bit_cast<float>(bits)) - v[k]) / (1 + std::abs(v[k])));
            }
          }
        }
      EXPECT_EQ(wrong, 0u) << "column " << s.all[c];
      EXPECT_LT(worst, s.all[c] >= 9 ? 1e-4 : 2e-6) << "column " << s.all[c];
      EXPECT_EQ(none > 0, absent || s.all[c] >= 10) << "column " << s.all[c];
    }
  }
}

// Each shot of a film numbers its own formulas' kernels, and all shots' are registered in one list: a frame runs its own.
TEST_F(RowsOnTheGpu, AShotRunsItsOwnKernelsBesideAnotherShots) {
  Rows earlier;
  const std::uint32_t t = earlier.table(5);
  const eval::E row = earlier.b.param(0);
  earlier.formula(t, "square", {row * row}, Kind::Number);
  earlier.formula(t, "waves", {sin(row), cos(row), row + earlier.b.time()});
  const Open other(earlier);
  Everything s(70);
  const Open o(s);
  ASSERT_TRUE(o.tables && other.tables);
  const std::vector<std::uint32_t> both{0, 1};
  const auto before = std::make_shared<const RowAsk>(other.tables->keeping(t, both));
  const auto ask = std::make_shared<const RowAsk>(o.tables->keeping(s.t, s.all));
  ASSERT_EQ(Package::open({&before, 1})->structures().size(), 2u);
  const auto at = instants({0, 1.75});
  const auto alone = run(o, ask, at);
  ASSERT_FALSE(alone.empty());
  EXPECT_EQ(run(o, ask, at, nullptr, 0, before), alone);
}

TEST_F(RowsOnTheGpu, AFormulaReadsFunctionsOfOneNumber) {
  Everything s(500);
  std::vector<double> curve, other;
  for (int k = 0; k < 40; ++k) curve.push_back(std::sin(k * .4)), curve.push_back(k * .25 - 3);
  for (int k = 0; k < 7; ++k) other.push_back(k * k * .1), other.push_back(-k);
  const std::uint32_t a = s.resource(sampled_function(-3, 3, 2, curve)), b = s.resource(sampled_function(-1, 2, 2, other));
  const auto of = [&](std::uint32_t r, std::uint32_t component, eval::E x) {
    return s.b.sampled(std::make_shared<const eval::SampledTable>(*eval::sampled_table(s.resources[r])), r, x, component);
  };
  const eval::E x = s.b.column(s.reads(s.t, 1, 0)), y = s.b.column(s.reads(s.t, 1, 1)), row = s.b.param(0);
  // One after another, two that differ in their tables alone, and one that reads a value beside it as well.
  s.formula(s.t, "first", {of(a, 0, x), of(a, 1, y), of(b, 1, x + y)});                                            // 12
  s.formula(s.t, "same", {of(b, 1, x)});                                                                             // 13
  s.formula(s.t, "but", {of(a, 0, x)});                                                                              // 14
  s.formula(s.t, "then", {of(a, 0, s.b.column(s.reads(s.t, 12, 2))) * s.b.column(s.reads(s.t, 12, 0), row - 1)});  // 15
  const std::vector<std::uint32_t> all{12, 13, 14, 15};
  const Open o(s);
  ASSERT_TRUE(o.tables);
  const auto ask = std::make_shared<const RowAsk>(o.tables->keeping(s.t, all));
  const auto at = instants({0, .3, 1.75});
  RowWork w;
  const auto got = run(o, ask, at, &w);
  ASSERT_FALSE(got.empty());
  const Layout l = layout_of(w);
  for (std::size_t c = 0; c < all.size(); ++c) {
    const std::uint32_t width = o.tables->width(s.t, all[c]);
    double worst = 0;
    std::size_t numbers = 0;
    for (std::uint32_t step = 0; step < l.steps; ++step)
      for (std::uint32_t r = 0; r < l.rows; ++r) {
        double v[4]{};
        const bool there = o.tables->value(s.t, all[c], r, at[step], {v, width});
        for (std::uint32_t k = 0; k < width; ++k) {
          const std::uint32_t bits = got[l.kept[c] + (std::size_t(step) * l.rows + r) * width + k];
          ASSERT_EQ(there && std::isfinite(v[k]), number(bits)) << all[c] << " " << r;
          if (number(bits)) ++numbers, worst = std::max(worst, std::abs(double(std::bit_cast<float>(bits)) - v[k]));
        }
      }
    EXPECT_GT(numbers, 500u);
    EXPECT_LT(worst, 1e-4) << "column " << all[c];
  }
}

TEST_F(RowsOnTheGpu, CopiesStandWhereTheirRowsSay) {
  Everything s(300);
  s.constants(s.t, "size", Kind::Number, 1, [] {
    std::vector<float> v(300);
    for (std::size_t k = 0; k < v.size(); ++k) v[k] = .1f + float(k) / 100;
    return v;
  }());
  S::CopiesT c;
  c.table = s.t, c.place = 1, c.turn = 4, c.size = 12, c.which = 8;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(k), 0, "Copies");
  s.camera(), s.mesh(copies), s.mesh(copies), s.mesh(copies);
  const Open o(s);
  ASSERT_TRUE(o.tables);
  const auto ask = std::make_shared<const RowAsk>(o.tables->placing(*o.built->container->package()->composition()->nodes()->Get(copies)->kind_as_Copies(), 3));
  const auto at = instants({.25, .75});
  RowWork w;
  const auto got = run(o, ask, at, &w);
  ASSERT_FALSE(got.empty());
  const Layout l = layout_of(w);
  std::uint32_t copied = 0;
  for (std::uint32_t step = 0; step < 2; ++step)
    for (std::uint32_t r = 0; r < l.rows; ++r) {
      double p[3], q[4], size, which = 0;
      const bool there = o.tables->value(s.t, 1, r, at[step], p);
      const std::uint32_t is = got[l.which_of(step) + r];
      if (there) o.tables->value(s.t, 8, r, at[step], {&which, 1});
      const double child = std::floor(which + .5);
      ASSERT_EQ(is, there && child >= 0 && child < 3 ? std::uint32_t(child) : kNoCopy) << r;
      if (is == kNoCopy) continue;
      ++copied;
      o.tables->value(s.t, 4, r, at[step], q), o.tables->value(s.t, 12, r, at[step], {&size, 1});
      const double m[12] = {1 - 2 * (q[1] * q[1] + q[2] * q[2]), 2 * (q[0] * q[1] - q[2] * q[3]), 2 * (q[0] * q[2] + q[1] * q[3]), p[0],
                            2 * (q[0] * q[1] + q[2] * q[3]), 1 - 2 * (q[0] * q[0] + q[2] * q[2]), 2 * (q[1] * q[2] - q[0] * q[3]), p[1],
                            2 * (q[0] * q[2] - q[1] * q[3]), 2 * (q[1] * q[2] + q[0] * q[3]), 1 - 2 * (q[0] * q[0] + q[1] * q[1]), p[2]};
      for (int j = 0; j < 12; ++j)
        ASSERT_NEAR(std::bit_cast<float>(got[l.matrices_of(step) + 12 * r + j]), m[j] * (j % 4 == 3 ? 1 : size), 1e-5) << r << " " << j;
    }
  EXPECT_GT(copied, 100u);
}

TEST_F(RowsOnTheGpu, FarFromTheOriginAPlaceKeepsItsBits) {
  Rows s;
  const auto t = s.table(3);
  s.column(t, "at", Kind::Place, 3, Column::Sampled);
  s.formula(t, "seen", {s.b.column(s.reads(t, 0))});
  s.samples(t, {{1e6, 0, 0, 1e6 + .001, 0, 0, 1e6 + 1, 0, 0}});
  s.samples(t, {{1e6, 0, 0, 1e6 + .002, 0, 0, 1e6 + 1, 0, 0}});
  S::CopiesT c;
  c.table = t, c.place = 0, c.shown = 1;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(k), 0, "Copies");
  s.camera(), s.mesh(copies);
  const Open o(s);
  ASSERT_TRUE(o.tables);
  const auto ask = std::make_shared<const RowAsk>(o.tables->placing(*o.built->container->package()->composition()->nodes()->Get(copies)->kind_as_Copies(), 1));
  EXPECT_EQ(ask->placing->origin[0], 1e6);
  RowWork w;
  const auto got = run(o, ask, instants({.5}), &w);
  ASSERT_FALSE(got.empty());
  EXPECT_EQ(std::bit_cast<float>(got[12 + 3]), .0015f);
  EXPECT_EQ(std::bit_cast<float>(got[24 + 3]), 1.f);
  EXPECT_EQ(got[layout_of(w).which], 0u);
}

TEST_F(RowsOnTheGpu, ItsHashSaysWhatChanges) {
  Everything s(40, false);
  const Open o(s);
  ASSERT_TRUE(o.tables);
  const auto hash = [&](std::vector<std::uint32_t> columns, std::initializer_list<double> at, std::uint32_t* steps = nullptr) {
    const RowWork w = RowTables::work(o.tables, std::make_shared<const RowAsk>(o.tables->keeping(s.t, columns)), instants(at));
    if (steps) *steps = w.steps;
    return w.hash;
  };
  std::uint32_t steps = 0;
  EXPECT_EQ(hash({0}, {0}), hash({0}, {2.5, 2.75}, &steps));
  EXPECT_EQ(steps, 1u) << "what does not change has one step";
  EXPECT_NE(hash({1}, {0}), hash({1}, {.5}));
  EXPECT_EQ(hash({1}, {4}), hash({1}, {9})) << "past the last sample";
  EXPECT_NE(hash({9}, {4}), hash({9}, {9})) << "it reads time";
  EXPECT_NE(hash({0, 6}, {0}), hash({6, 0}, {0}));
}

}  // namespace
}  // namespace palladion::render::rows
