// The points of copies that bend by their rows (engine.forms), the boxes and the stretch of their forms (engine.form_boxes) and the
// frame's table of which copy has which (engine.copy_forms), against as many nodes that each bend by numbers of their own.
#include <array>
#include <cstring>

#include "blades.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/source/package.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using namespace shapes::testing::blades;
constexpr char kRead[] = "check.forms", kWords[] = "check.forms.words";

/// A product, read back as a picture.
void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  PortDecl in;
  in.name = "of", in.domain = Domain::Data, in.structure = Structure::Records;
  k.inputs = {in};
  ParamDecl bytes;
  bytes.name = "bytes", bytes.type = ParamType::U32;
  k.params = {bytes};
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{shapes::kForm, shapes::kBoxesForm, shapes::kTableForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{c.nodes.front()->params[0].u}}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.nodes.front()->params[0].u); };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(kRead, cls, {kRead}, &why)) << why;
}

/// One frame of a film, whose nodes' products can be read.
struct Shown {
  gpu::Device& dev;
  std::shared_ptr<const scene::OpenedScene> scene;
  source::Brought brought;
  std::shared_ptr<const scene::FrameDescription> d;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pipelines;
  std::shared_ptr<const schema::PresetSettingsT> settings;
  std::shared_ptr<TestStore> store;
  regions::Producers producers;
  U steps;

  Shown(gpu::Device& device, Film& film, Way way, U n) : dev(device), scene(film.open(way)), steps(n) { init(film); }
  void init(const Film& film) {
    ASSERT_TRUE(scene);
    brought = source::brought_by(scene);
    ir::Diagnostics said;
    scene::Worker worker(scene);
    d = worker.describe(1, {steps, 360}, said);
    ASSERT_TRUE(d && !said.has_errors()) << eval::test::messages(said);
    Registry r;
    std::string why;
    register_today_kinds(r), register_engine_forms(r), register_graph_tuning(r);
    exprnodes::register_kind(r), shapes::register_kind(r), shapes::register_shapes(r), rows::register_kind(r);
    exprnodes::register_tape(r), exprnodes::add_kernel_evaluator(r, brought.formulas);
    if (brought.rows) rows::add_rows(r, brought.rows);
    register_reader(r);
    reg = r.freeze(&why);
    ASSERT_TRUE(reg) << why;
    pipelines = Pipelines::begin(*reg, dev, nullptr, &why, 0);
    ASSERT_TRUE(pipelines) << why;
    store = std::make_shared<TestStore>(dev);
    const ResourceFn resources = [&](const ir::Hash& h) { return scene->evaluator().resource(h).value_or(std::span<const std::uint8_t>{}); };
    const scene::Scene3* const all[] = {d->scene3.get()};
    producers.shapes = shapes::FrameData::make(*d->scene3, shapes::Residents::of(*store, all, resources, film.blobs, false));
    producers.expressions = exprnodes::FrameData::make(*d, brought.formulas);
    if (const auto works = rows::works_of(*d->scene3); !works.empty()) {
      auto residents = std::make_shared<rows::Residents>(works, d);
      residents->found(store->request(residents->requests()), 0);
      producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{brought.rows, works, residents});
    }
  }
  /// The words of the product that `add` gives.
  void read(const std::function<NodeRef(GraphBuilder&)>& add, std::uint64_t bytes, std::vector<U>& out) {
    Frame f;
    ASSERT_NO_FATAL_FAILURE(preset_of(dev, *reg, {.width = 16, .height = 9, .steps = steps, .kernels = true}, {}, f.preset, &settings));
    f.data = std::make_shared<const regions::FrameContext>(d, *settings, ResourceFn{}, producers);
    GraphBuilder b(*reg);
    b.picture(b.add(kRead, {Value::u32(U(bytes))}, {{Input::of(add(b))}}));
    f.built = b.build();
    ASSERT_TRUE(f.built.graph) << f.built.errors.at(0).to_string();
    f.canon = canonical(*f.built.graph);
    f.lowered = lower(f.canon.shape, *f.preset, *reg);
    ASSERT_TRUE(f.lowered.plan) << f.lowered.error;
    f.resolver = std::make_unique<LocalResolver>(dev, dev.derivedBudget());
    f.resolver->policy = [](const ProductRequest&) { return Answer::Keep; };
    f.ctx.graph = &*f.built.graph, f.ctx.canonical = &f.canon, f.ctx.plan = f.lowered.plan.get(), f.ctx.registry = reg, f.ctx.preset = &*f.preset;
    f.ctx.resolver = f.resolver.get(), f.ctx.capacities = &f.capacities, f.ctx.pipelines = pipelines, f.ctx.device = &dev;
    f.ctx.frame = f.data->context(), f.ctx.count_dispatches = true, f.ctx.lifetime_fill = 0xA5A5A5A5u;
    f.inst = instantiate(f.ctx);
    ASSERT_TRUE(f.inst.instance) << f.inst.error;
    std::vector<std::uint8_t> got;
    ASSERT_NO_FATAL_FAILURE(run(dev, nullptr, f, got));
    ASSERT_EQ(got.size(), bytes);
    out.resize(bytes / 4);
    std::memcpy(out.data(), got.data(), bytes);
  }
};

using P3 = std::array<double, 3>;
P3 place(std::span<const U> words, std::size_t i) {
  P3 out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = std::bit_cast<float>(words[6 * i + k]);
  return out;
}
// The most that any way in a triangle grows by, tried in many of them.
double grown(const std::array<P3, 3>& a, const std::array<P3, 3>& b) {
  double most = 0;
  for (int k = 0; k < 720; ++k) {
    const double u = std::cos(k * M_PI / 720), v = std::sin(k * M_PI / 720);
    double was = 0, is = 0;
    for (int j = 0; j < 3; ++j) {
      const double x = u * (a[1][j] - a[0][j]) + v * (a[2][j] - a[0][j]), y = u * (b[1][j] - b[0][j]) + v * (b[2][j] - b[0][j]);
      was += x * x, is += y * y;
    }
    most = std::max(most, std::sqrt(is / was));
  }
  return most;
}

class FormsOnTheGpu : public ::testing::Test {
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
  void check(Way way, U steps, U forms) {
    Film copied, single;
    way.copies = true;
    Shown field(*dev_, copied, way, steps);
    way.copies = false;
    Shown nodes(*dev_, single, way, steps);
    if (HasFatalFailure()) return;
    // Every node's points, by its row: nodes are numbered as they are written.
    std::map<U, std::vector<U>> alone;  // by entity
    const scene::Scene3 &one = *nodes.d->scene3, &all = *field.d->scene3;
    shapes::PosedLayout of_one;
    for (const shapes::Group& g : shapes::groups_of(one)) {
      std::vector<U> words;
      ASSERT_NO_FATAL_FAILURE(nodes.read([&](GraphBuilder& b) { return posed_node(b, one, g); }, g.bytes, words));
      for (const shapes::Member& m : g.members) {
        of_one = m.layout;
        alone[one.draw(m.draw).entity].assign(words.begin() + std::ptrdiff_t(m.offset / 4), words.begin() + std::ptrdiff_t((m.offset + m.layout.bytes()) / 4));
      }
    }
    ASSERT_EQ(alone.size(), kRows);
    std::vector<const std::vector<U>*> by_row;
    for (const auto& [entity, words] : alone) by_row.push_back(&words);

    const std::vector<shapes::FormWords> table = shapes::forms_table(all);
    ASSERT_EQ(table.size(), 2u);
    std::vector<U> of;
    ASSERT_NO_FATAL_FAILURE(field.read([&](GraphBuilder& b) { return graph::forms_table(b, all).at(0).node; }, 4 * 2 * kRows, of));
    const st::Mesh mesh = st::grid(kAcross, kUp);
    std::size_t copies = 0;
    for (const shapes::Group& g : shapes::groups_of(all)) {
      ASSERT_TRUE(g.formed && g.copied);
      ASSERT_EQ(g.members.size(), 1u);
      const shapes::Member& m = g.members[0];
      ASSERT_EQ(m.forms, forms);
      ASSERT_EQ(m.layout.steps, way.sways && steps > 1 ? steps : 1);
      std::vector<U> points, boxes, rest;
      ASSERT_NO_FATAL_FAILURE(field.read([&](GraphBuilder& b) { return posed_node(b, all, g); }, g.bytes, points));
      ASSERT_NO_FATAL_FAILURE(field.read([&](GraphBuilder& b) { return boxes_node(b, all, g); }, A(forms) * shapes::kBoxBytes, boxes));
      ASSERT_NO_FATAL_FAILURE(field.read([&](GraphBuilder& b) { return b.add(shapes::kKind, {Value::of(shapes::rest_hash(all, g))}); }, g.rest_bytes, rest));
      const shapes::FormWords& words = *shapes::words_of(table, m.draw);
      const U child = all.draw(m.draw).copied->child;
      for (U row = 0; row < kRows; ++row) {
        const U form = of[words.first + row];
        ASSERT_LT(form, forms) << "row " << row << ": the upper bits are nobody's yet";
        ASSERT_EQ(form, words.forms->of_row.empty() ? row : words.forms->of_row[row]);
        if (copied.rows[row].which != child) continue;
        ++copies;
        for (U k = 0; k < m.layout.steps; ++k) {
          const auto got = std::span(points).subspan((form * m.layout.bytes() + m.layout.vertices_at(k)) / 4, 6 * m.layout.vertices);
          const auto want = std::span(*by_row[row]).subspan(of_one.vertices_at(std::min(k, of_one.steps - 1)) / 4, 6 * m.layout.vertices);
          ASSERT_TRUE(std::ranges::equal(got, want)) << "row " << row << " of child " << child << ", step " << k << ": not the points of a node that says the same";
        }
      }
      for (U form = 0; form < forms; ++form) {
        P3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
        double stretch = 0;
        for (U k = 0; k < m.layout.steps; ++k) {
          const auto at = std::span(points).subspan((form * m.layout.bytes() + m.layout.vertices_at(k)) / 4, 6 * m.layout.vertices);
          for (U i = 0; i < m.layout.vertices; ++i)
            for (int j = 0; j < 3; ++j) lo[j] = std::min(lo[j], place(at, i)[j]), hi[j] = std::max(hi[j], place(at, i)[j]);
          for (std::size_t t = 0; t < mesh.indices.size(); t += 3) {
            std::array<P3, 3> a, b;
            for (int c = 0; c < 3; ++c) a[c] = place(rest, mesh.indices[t + c]), b[c] = place(at, mesh.indices[t + c]);
            stretch = std::max(stretch, grown(a, b));
          }
        }
        const float* box = reinterpret_cast<const float*>(boxes.data() + 7 * form);
        for (int j = 0; j < 6; ++j) EXPECT_EQ(box[j], j < 3 ? lo[j] : hi[j - 3]) << "form " << form;
        EXPECT_NEAR(box[6], stretch, 2e-3 * stretch) << "form " << form;
        EXPECT_GE(box[6], 1);
      }
    }
    EXPECT_EQ(copies, kRows);
  }
  std::unique_ptr<gpu::Device> dev_;
};

TEST_F(FormsOnTheGpu, RowsThatSayTheSameHaveOneForm) { check({.sways = false}, 1, 4); }
TEST_F(FormsOnTheGpu, EachRowsOwnAtEveryStep) { check({}, 4, kRows); }

}  // namespace
}  // namespace palladion::render::view3d::raster_test
