// engine.rows on a GPU against eval/tables.h's own values: what is stored, mixed at a moment between two samples, formulas
// one behind the other, rows that come and go, and where copies stand.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/resources.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/package/node.h"
#include "palladion/scene/frame_program.h"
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
    auto w = std::make_shared<const RowWork>(RowTables::work(o.tables, ask, at));
    if (work) *work = *w;
    return run_work(w, std::uint32_t(at.size()), dispatch_ns, before);
  }

  std::vector<std::uint32_t> run_work(std::shared_ptr<const RowWork> w, std::uint32_t steps, std::uint64_t dispatch_ns,
                                      std::shared_ptr<const RowAsk> before, const scene::OpenedScene* scene = nullptr,
                                      std::shared_ptr<const scene::FrameDescription> frame = nullptr) {
    std::string error;
    const auto fail = [&](const std::string& why) { return ADD_FAILURE() << why, std::vector<std::uint32_t>(); };
    graph::Registry r;
    graph::register_graph_tuning(r);
    std::shared_ptr<const package::Package> shaders;
    if (scene) {
      shaders = package::Package::open(scene->container());
      if (!shaders) shaders = std::make_shared<const package::Package>();
      package::register_kinds(r);
      package::add_shaders(r, shaders);
    }
    register_kind(r);
    const auto package = Package::open({&w->ask, 1});
    const std::shared_ptr<const Package> shots[] = {before ? Package::open({&before, 1}) : nullptr, package};
    add_rows(r, before ? Package::join(shots) : package);
    register_reader(r);
    const auto reg = r.freeze();
    const auto pipelines = graph::Pipelines::warm(*reg, *dev_, nullptr, &error);
    if (!pipelines) return fail(error);
    auto p = graph::builtin_preset("master-1080p", *reg);
    if (!p) return fail("no preset");
    p->settings->shutter_steps = steps, p->settings->output_width = 16, p->settings->output_height = 8;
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
    if (scene) {
      const auto asked = package::pictures(*frame, *shaders, [&](const ir::Hash& h) { return scene->evaluator().resource(h).value_or(std::span<const std::uint8_t>()); });
      producers.shaders = std::make_shared<const package::FrameData>(*frame, shaders, asked.empty() ? nullptr : store.request(asked), 0, store, std::array{16u, 8u});
    }
    const regions::FrameContext ctx(frame ? frame : db.finish(), *p->settings, {}, producers);
    const Layout layout = layout_of(*w);
    graph::GraphBuilder b(*reg);
    const auto node = rows::add(b, *w);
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

TEST_F(RowsOnTheGpu, AScalesColoursAreTheProcessorsAndChanceIsToTheBit) {
  constexpr std::uint32_t n = 100000;
  using Stop = Rows::Stop;
  const std::vector<Stop> ways{{0, {0, 0, .3}}, {.3, {.1, .6, .8}}, {.55, {.95, .9, .2}}, {1, {.8, 0, 0}}},
      bands{{.1, {1, 0, 0}}, {.4, {1, 0, 0}}, {.4, {0, 1, 0}}, {.6, {0, 1, 0}}, {.6, {0, 0, 1}}, {.8, {1, 1, 1}}};
  Rows s;
  const auto t = s.table(n);
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> u(-10, 110);
  std::vector<float> v(n);
  for (float& x : v) x = float(u(rng));
  s.constants(t, "value", Kind::Number, 1, v);
  const eval::E value = sqrt(s.b.column(s.reads(t, 0))) * 10.0, row = s.b.param(0);  // a tenth of the rows have none
  std::vector<std::uint32_t> all;
  for (const auto& stops : {ways, bands})
    for (const auto mix : {S::Interpolation::Encoded, S::Interpolation::Linear, S::Interpolation::OkLab})
      for (const auto spacing : {S::ScaleSpacing::Even, S::ScaleSpacing::Ratio}) {
        const auto scale = s.color_scale(stops, {2, 97}, spacing, spacing == S::ScaleSpacing::Ratio ? std::optional(std::array<double, 3>{.5, .5, .4}) : std::nullopt, mix);
        all.push_back(std::uint32_t(s.of(t).columns.size()));
        std::vector<eval::E> c;
        for (std::uint32_t k = 0; k < 4; ++k) c.push_back(s.scale_color(scale, value, k));
        s.formula(t, "colour" + std::to_string(all.size()), c, Kind::Color);
      }
  const std::size_t colours = all.size();
  const eval::E at[3] = {row, floor(row / 100.0), s.b.constant(-7)};
  for (std::size_t k = 1; k <= 3; ++k) all.push_back(std::uint32_t(s.of(t).columns.size())), s.formula(t, "chance" + std::to_string(k), {s.b.random(3000000000u + std::uint32_t(k), {at, k})});
  const Open o(s);
  ASSERT_TRUE(o.tables);
  const auto ask = std::make_shared<const RowAsk>(o.tables->keeping(t, all));
  std::vector<double> range;  // each scale's own two reads
  while (range.size() < s.pkg->composition->reads.size()) range.insert(range.end(), {2, 97});
  RowWork w;
  const auto got = run(o, ask, instants({0}, range), &w);
  ASSERT_FALSE(got.empty());
  const Layout l = layout_of(w);
  for (std::size_t c = 0; c < all.size(); ++c) {
    const std::uint32_t width = o.tables->width(t, all[c]);
    double worst = 0;
    std::size_t wrong = 0, near_edge = 0;
    for (std::uint32_t r = 0; r < n; ++r) {
      double want[4]{};
      ASSERT_TRUE(o.tables->value(t, all[c], r, {0, range}, {want, width}));
      for (std::uint32_t k = 0; k < width; ++k) {
        const std::uint32_t bits = got[l.kept[c] + std::size_t(r) * width + k];
        const double is = double(std::bit_cast<float>(bits));
        if (c >= colours) wrong += is != want[k];
        else if (std::isfinite(want[k]) != number(bits)) ++wrong;
        else if (std::isfinite(want[k]) && std::fabs(is - want[k]) > .01) ++near_edge;  // a value whose last bits put it on the other side of an edge
        else if (std::isfinite(want[k])) worst = std::max(worst, std::fabs(is - want[k]));
      }
    }
    EXPECT_EQ(wrong, 0u) << c;
    EXPECT_LE(near_edge, c < colours && c >= colours / 2 ? 12u : 0u) << c;
    EXPECT_LT(worst, c < colours ? .1 / 1023 : 0x1p-60) << c;
    std::printf("column %zu: off by %.3f of a step of 10 bits at the most\n", c, worst * 1023);
  }
}

/// The number a colour is put at has that colour, and the one below it in 32 bits the colour before, whatever the range is
/// that a kernel is handed: the edges are worked out before it runs (eval/scales.h without_scales).
TEST_F(RowsOnTheGpu, ARowWithTheNumberOfAnEdgeIsOnItsSide) {
  struct Case {
    std::vector<double> at;
    double low, high;
    S::ScaleSpacing spacing = S::ScaleSpacing::Even;
  };
  std::vector<Case> cases{{{0, 5}, 0, 25}, {{0, 3, 7}, 0, 11}, {{0, .1, .3, .7}, 0, 1}, {{-20, -3, .7, 13}, -20, 37}, {{25, 12, 5}, 25, 0}, {{0, 100000, 700000}, 0, 1e6},
                          {{1, 10, 100}, 1, 1000, S::ScaleSpacing::Ratio}, {{1, 3, 30, 70}, 1, 700, S::ScaleSpacing::Ratio}, {{-100, -3, -1.7}, -100, -1, S::ScaleSpacing::Ratio}};
  std::mt19937 rng(7);
  for (int k = 0; k < 20; ++k) {  // eleven parts between two numbers of a few digits
    Case& c = cases.emplace_back();
    c.low = double(rng() % 1000) / 10 - 50, c.high = c.low + 1 + double(rng() % 1000) / 10;
    for (int i = 0; i < 11; ++i) c.at.push_back(c.low + (c.high - c.low) * i / 11);
  }
  constexpr double kInks[4][3] = {{.9, .1, .1}, {.1, .8, .2}, {.2, .3, 1}, {1, .9, .3}};
  Rows s;
  std::vector<float> numbers;
  for (const Case& c : cases)
    for (const double v : c.at) numbers.insert(numbers.end(), {float(v), std::nextafter(float(v), 1e30f), std::nextafter(float(v), -1e30f)});
  for (float& x : numbers)  // next to 0 lie numbers that a card takes for it
    if (x != 0 && std::fabs(x) < 1e-30f) x = std::copysign(1e-30f, x);
  numbers.insert(numbers.end(), {2e30f, -2e30f, 0});
  const auto t = s.table(std::uint32_t(numbers.size()));
  s.constants(t, "value", Kind::Number, 1, numbers);
  std::vector<std::uint32_t> all;
  std::vector<double> range;
  for (const Case& c : cases) {
    std::vector<Rows::Stop> stops;
    const auto place = [&](double v) { return c.spacing == S::ScaleSpacing::Ratio ? std::log(v / c.low) / std::log(c.high / c.low) : (v - c.low) / (c.high - c.low); };
    for (std::size_t i = 0; i < c.at.size(); ++i)
      for (const double p : {place(c.at[i]), i + 1 < c.at.size() ? place(c.at[i + 1]) : 1.}) stops.push_back({p, {kInks[i % 4][0], kInks[i % 4][1], kInks[i % 4][2]}});
    const auto scale = s.color_scale(stops, {c.low, c.high}, c.spacing);
    range.insert(range.end(), {c.low, c.high});
    std::vector<eval::E> colour;
    for (std::uint32_t k = 0; k < 4; ++k) colour.push_back(s.scale_color(scale, s.b.column(s.reads(t, 0)), k));
    all.push_back(std::uint32_t(s.of(t).columns.size())), s.formula(t, "colour" + std::to_string(all.size()), colour, Kind::Color);
  }
  const Open o(s);
  ASSERT_TRUE(o.tables);
  ASSERT_EQ(s.pkg->composition->reads.size(), range.size());
  RowWork w;
  const auto got = run(o, std::make_shared<const RowAsk>(o.tables->keeping(t, all)), instants({0}, range), &w);
  ASSERT_FALSE(got.empty());
  const Layout l = layout_of(w);
  for (std::size_t c = 0; c < all.size(); ++c)
    for (std::uint32_t r = 0; r < numbers.size(); ++r) {
      double want[4];
      ASSERT_TRUE(o.tables->value(t, all[c], r, {0, range}, want));
      for (std::uint32_t k = 0; k < 4; ++k) {
        const std::uint32_t bits = got[l.kept[c] + std::size_t(r) * 4 + k];
        if (std::isnan(want[k])) ASSERT_FALSE(number(bits)) << "from " << cases[c].low << " to " << cases[c].high << ", " << numbers[r];
        else ASSERT_NEAR(std::bit_cast<float>(bits), want[k], 1e-4) << "from " << cases[c].low << " to " << cases[c].high << ", " << numbers[r];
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
  // So does one that is kept, where it is asked for so; what reads it has it from 0 on.
  const auto kept = std::make_shared<const RowAsk>(o.tables->keeping(t, std::array{1u, 0u}, 1));
  EXPECT_EQ(kept->origin[0], 1e6);
  const auto places = run(o, kept, instants({.5}), &w);
  ASSERT_FALSE(places.empty());
  const Layout l = layout_of(w);
  EXPECT_EQ(std::bit_cast<float>(places[l.kept[1] + 3]), .0015f);
  EXPECT_EQ(std::bit_cast<float>(places[l.kept[1] + 6]), 1.f);
  EXPECT_EQ(std::bit_cast<float>(places[l.kept[0]]), 1e6f);
  EXPECT_NE(w.hash, RowTables::work(o.tables, std::make_shared<const RowAsk>(o.tables->keeping(t, std::array{1u, 0u})), instants({.5})).hash);
}

TEST_F(RowsOnTheGpu, LinesReadAStoredFieldAtItsOwnMomentWithoutAnyShader) {
  Rows s;
  s.camera();
  auto& b = s.b;
  const auto g = s.grid({axis(3)}, kStep * 4);
  s.grid_column(g, "z", 1);
  s.grid_column(g, "label", 1, {}, Kind::Whole);
  s.grid_samples(g, 2, {numbers({}, {1, 3, 2, 4, 0, 1}), numbers({2, 5, 8, 1, 4, 7})});
  s.base(g, S::PropertyId::SampleTime, eval::test::expr({(.5 * b.time()).id}));
  auto read = std::make_unique<S::ReadT>();
  read->node = g, read->channel = S::ReadChannel::Property, read->property = S::PropertyId::SampleTime;
  s.pkg->composition->reads.push_back(std::move(read));
  const auto t = s.table(5);
  const auto x = b.param(0) * .5;
  // The nearest neighbour of no place, or at no moment, is no number, not the first texel or sample.
  const auto zero = b.constant(0);
  const auto label = s.reads(g, 1);
  const auto here = b.field(nullptr, label, std::array{x / x, b.read(0)});
  const auto then = b.field(nullptr, label, std::array{x, zero / zero});
  s.formula(t, "place", {here, then, b.field(nullptr, s.reads(g, 0), std::array{x, b.read(0)})}, Kind::Place);
  const auto line = s.lines(t, 0);
  s.base(line, S::PropertyId::Emission, constant({4, 2, 1}));
  s.base(line, S::PropertyId::StrokeWidth, constant({.02}));
  ir::Diagnostics d;
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto scene = scene::OpenedScene::open(built->file, d);
  ASSERT_TRUE(scene) << messages(d);
  const auto frame = scene::Worker(scene).describe(3, {2, 180}, d);
  ASSERT_TRUE(frame && frame->scene3) << messages(d);
  const auto works = works_of(*frame->scene3);
  ASSERT_EQ(works.size(), 1u);
  const auto got = run_work(works[0], 2, 0, nullptr, scene.get(), frame);
  ASSERT_EQ(got.size(), 30u);
  const auto at = scene->evaluator().step_times(3, {2, 180});
  for (std::uint32_t j = 0; j < 2; ++j) {
    const double moment = .5 * eval::FrameGrid::seconds(at[j]);
    for (std::uint32_t row = 0; row < 5; ++row) {
      double want[3];
      ASSERT_TRUE(works[0]->tables->value(t, 0, row, {at[j], {&moment, 1}, {}}, want));
      for (int k = 0; k < 3; ++k) {
        const auto value = std::bit_cast<float>(got[3 * (j * 5 + row) + k]);
        if (std::isnan(want[k])) EXPECT_TRUE(std::isnan(value)) << row << " " << k;
        else EXPECT_NEAR(value, want[k], 1e-5);
      }
    }
  }
}

TEST_F(RowsOnTheGpu, FieldsAtEachRowsPlaceAtEachShutterStep) {
  Rows s;
  s.camera();
  auto& b = s.b;
  const auto g = s.grid({axis(4)}, kStep * 4);
  s.grid_column(g, "level", 1);
  s.grid_samples(g, 2, {numbers({1, 3, 2, 0, 4, 0, 1, 2})});
  const auto f = s.grid({axis(4), axis(4)});
  const auto shader = s.shader(S::ShaderPoint::DataTexel, "Grid", R"(import palladion.shader;
struct Grid : IDataTexel {
    struct Params { float t; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        return float4(float(xy.x) + p.t, float(xy.y) - p.t, 0, 1);
    }
};
)");
  s.shader_of(shader).width = s.shader_of(shader).height = 4;
  s.shader_of(shader).format = S::TexelFormat::Float4;
  const auto time = s.shader_value(shader, "t", {0});
  s.pkg->composition->nodes[time]->properties.clear();
  const auto zero = b.constant(0);
  s.base(time, S::PropertyId::ShaderElement, eval::test::expr({b.time().id, zero.id, zero.id, zero.id}));
  auto& made = s.grid_column(f, "made", 4);
  made.source = Column::Made, made.maker = shader, made.least.assign(4, -8), made.greatest.assign(4, 8);
  const auto t = s.table(3);
  s.constants(t, "x", Kind::Number, 1, {.5f, 1.5f, 2.5f});
  const auto x = b.column(s.reads(t, 0));
  s.formula(t, "level", {b.field(nullptr, s.reads(g, 0), std::array{x, b.time()})});
  const auto a = b.field(nullptr, s.reads(f, 0), std::array{x, x, zero});
  const auto mean = b.field(nullptr, s.reads(f, 0, 1), std::array{x, x, zero, b.constant(4)});
  s.formula(t, "place", {a, mean, b.column(s.reads(t, 1)) + b.time()}, Kind::Place);
  S::CopiesT copies;
  copies.table = t, copies.place = 2;
  S::NodeKindUnion k;
  k.Set(std::move(copies));
  const auto copies_node = s.add(std::move(k), 0, "Copies");
  const auto mesh = s.mesh(copies_node);
  s.base(mesh, S::PropertyId::Roughness, eval::test::expr({(a * .2).id}));
  ir::Diagnostics d;
  auto built = daemon::jobs::build_package(s.wire(), d);
  ASSERT_TRUE(built) << messages(d);
  const auto scene = scene::OpenedScene::open(std::move(built->file), d);
  ASSERT_TRUE(scene) << messages(d);
  scene::Worker worker(scene);
  const auto frame = worker.describe(3, {2, 180}, d);
  ASSERT_TRUE(frame && frame->scene3) << messages(d);
  const auto works = works_of(*frame->scene3);
  ASSERT_EQ(works.size(), 2u);
  const auto got = run_work(works[0], 2, 0, nullptr, scene.get(), frame);
  ASSERT_FALSE(got.empty());
  ASSERT_EQ(works[0]->steps, 2u);
  const auto at = scene->evaluator().step_times(3, {2, 180});
  for (std::uint32_t j = 0; j < 2; ++j) {
    const double seconds = eval::FrameGrid::seconds(at[j]);
    for (std::uint32_t row = 0; row < 3; ++row) {
      double level;
      ASSERT_TRUE(works[0]->tables->value(t, 1, row, {at[j], {}, {}}, {&level, 1}));
      const auto word = [&](int n) { return std::bit_cast<float>(got[12 * (j * 3 + row) + n]); };
      EXPECT_NEAR(word(3), row + .5 + seconds, 1e-5);
      EXPECT_NEAR(word(7), 1.5 - seconds, 1e-5);
      EXPECT_NEAR(word(11), level + seconds, 1e-5);
    }
  }
  const auto next = worker.describe(4, {2, 180}, d);
  ASSERT_TRUE(next && next->scene3) << messages(d);
  // The roughness reads no time itself: only the field's maker does.
  EXPECT_NE(works[1]->hash, works_of(*next->scene3).at(1)->hash);
  const auto looks = run_work(works[1], 2, 0, nullptr, scene.get(), frame);
  ASSERT_EQ(looks.size(), 3u);
  for (std::uint32_t row = 0; row < 3; ++row)
    EXPECT_NEAR(std::bit_cast<float>(looks[row]), .2 * (row + .5 + eval::FrameGrid::seconds(scene->evaluator().step_times(3, {})[0])), 1e-5);

  // The processor cannot answer where the copies are, even through a box of them.
  auto read = std::make_unique<S::ReadT>();
  read->node = copies_node, read->channel = S::ReadChannel::PointsBox;
  s.pkg->composition->reads.push_back(std::move(read));
  s.base(s.group(), S::PropertyId::Translation, eval::test::expr({b.read(0).id, zero.id, zero.id}));
  auto asked = daemon::jobs::build_package(s.wire(), d);
  if (asked) EXPECT_FALSE(scene::OpenedScene::open(std::move(asked->file), d));
  EXPECT_NE(messages(d).find("card's alone"), std::string::npos) << messages(d);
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
