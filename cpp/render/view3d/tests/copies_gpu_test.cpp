// engine.copies on a GPU: which copies it lists, in what order, with which triangles and where they stand, against the
// rows' own values and the picture's samples, in double.
#include <array>
#include <bit>
#include <random>
#include <utility>

#include "palladion/gpu/testkit.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/rungs.h"
#include "raster_frames.h"
#include "table_build.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
namespace table = eval::test;
namespace S = schema;
using eval::RowAsk;
using eval::RowTables;
using eval::RowWork;
using M = std::array<double, 16>;  // by columns
constexpr char kRead[] = "check.copies", kWords[] = "check.copies.words";

M mul(const M& a, const M& b) {
  M out{};
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r)
      for (int k = 0; k < 4; ++k) out[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
  return out;
}
M of(const scene::Mat4& m) {
  M out;
  std::copy(m.begin(), m.end(), out.begin());
  return out;
}

/// The words of the list, read back as a picture.
void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  PortDecl in;
  in.name = "copies";
  in.domain = Domain::Data;
  in.structure = Structure::Records;
  k.inputs = {in};
  k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kCopiesForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{regions::FrameContext::from(c.frame).producers.copies->bytes()}}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, regions::FrameContext::from(c.frame).producers.copies->bytes()); };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) {
    ASSERT_TRUE(r.prefer(kRead, cls, {kRead}, &why)) << why;
  }
}

/// A table whose rows go about a wide place, and Copies of three things over it.
struct Field : table::Rows {
  static constexpr U kPlace = 0, kTurn = 1, kSize = 2, kWhich = 3, kTint = 4;
  U table, copies;
  Field(U rows, double wide) {
    using eval::test::Kind;
    table = table::Rows::table(rows);
    std::mt19937 rng(11);
    std::uniform_real_distribution<double> u(-1, 1);
    std::vector<float> turn, size, tint;
    for (U r = 0; r < rows; ++r) {
      double q[4], n = 0;
      for (double& x : q) x = u(rng), n += x * x;
      for (const double x : q) turn.push_back(float(x / std::sqrt(n)));
      size.push_back(float(.05 + .2 * std::abs(u(rng))));
      for (int k = 0; k < 3; ++k) tint.push_back(float(std::abs(u(rng))));
    }
    column(table, "place", Kind::Place, 3, S::ColumnSource::Sampled);
    constants(table, "turn", Kind::Turn, 4, turn);
    constants(table, "size", Kind::Number, 1, size);
    column(table, "which", Kind::Whole, 1, S::ColumnSource::Sampled);
    constants(table, "tint", Kind::Color, 3, tint);
    std::vector<double> at(3 * rows), which(rows);
    for (double& x : at) x = 1e4 + wide * u(rng);
    for (double& x : which) x = std::floor(2 + 1.99 * u(rng));  // 0 to 3; nothing is shown for 3
    for (int k = 0; k < 2; ++k) {
      samples(table, {at, which});
      for (double& x : at) x += .3 * u(rng);
      for (U r = 0; r < rows; r += 7) which[r] = std::floor(2 + 1.99 * u(rng));
    }
    S::CopiesT c;
    c.table = table, c.place = kPlace, c.turn = kTurn, c.size = kSize, c.which = kWhich;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    camera();
    for (int i = 0; i < 3; ++i) mesh(copies);
  }
};

struct Case {
  U rows = 5000;
  double wide = 12;
  U width = 160, height = 90, steps = 2, margin = 0;
  A dispatch_ns = 0;
  bool thins = false;
  bool coarser = false;  // those that are small are drawn by coarser lists
  bool hard = false;     // under a lamp whose shadows have hard edges
  float sees = 1;        // how long a metre is to the camera
};

class CopiesOnTheGpu : public ::testing::Test {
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

  void check(const Case& c) {
    const Meshes meshes;
    Field field(c.rows, c.wide);
    const auto built = table::build(field);
    ASSERT_TRUE(built);
    const ir::Container& container = *built->container;
    const eval::PackageResources from{[&](U i) { return container.resource(i); }, U(container.resources.size())};
    std::string why;
    auto opened = RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
    ASSERT_TRUE(opened) << why;
    const auto tables = std::make_shared<const RowTables>(std::move(*opened));
    const auto* node = container.package()->composition()->nodes()->Get(field.copies)->kind_as_Copies();
    const auto ask = std::make_shared<const RowAsk>(tables->placing(*node, 3));
    std::vector<RowTables::Instant> at;
    for (U k = 0; k < c.steps; ++k) at.push_back({std::int64_t(double(table::kStep) * (.5 + .75 * k)), {}});
    const auto work = std::make_shared<const RowWork>(RowTables::work(tables, ask, at));
    // The first two things have a colour of each row, the first its size as its opacity and the second as its roughness; the
    // others look alike.
    const auto kept = std::make_shared<const RowAsk>(tables->keeping(field.table, std::array{Field::kTint, Field::kSize}));
    const auto look = std::make_shared<const RowWork>(RowTables::work(tables, kept, std::span(at).first(1)));
    const auto& origin = ask->placing->origin;

    // ---- the frame
    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {16, 9};
    for (U k = 0; k < c.steps; ++k)
      v.steps.push_back({{c.sees, 0, 0, 0, 0, c.sees, 0, 0, 0, 0, c.sees, 0, .2f * c.sees * float(k), .1f * c.sees, -6 * c.sees, 1}, schema::Projection::Perspective, .8f, 0, .1f, 100.f});
    db.view(v);
    struct Thing {
      ir::Hash mesh;
      U child;
      Copies::Draw* listed = nullptr;
      DrawList::Copied::Kind kind;
      double lo[3], hi[3];
    };
    using Kind = DrawList::Copied::Kind;
    std::vector<Thing> things = {{meshes.fan, 0, nullptr, Kind::Fading, {-1, -1, 0}, {1, 1, 0}},
                                 {meshes.cube, 0, nullptr, Kind::Opaque, {-1, -1, -1}, {1, 1, 1}},
                                 {meshes.cube, 2, nullptr, Kind::Holes, {-1, -1, -1}, {1, 1, 1}},
                                 {c.coarser ? meshes.dunes : meshes.hills, 1, nullptr, Kind::Opaque, {-1, -1, -.14}, {1, 1, .14}}};
    {
      scene::Draw3 d;  // one that is no copy
      d.mesh = meshes.cube;
      d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
      d.domain = schema::RadiometricDomain::SceneReferred;
      d.material = {{.8f, .3f, .2f, 1}, 0, .4f, {}};
      d.entity = 1;
      db.draw3(d);
    }
    std::vector<std::vector<M>> below, model;  // of each thing, at each step
    for (std::size_t i = 0; i < things.size(); ++i) {
      const Thing& t = things[i];
      scene::Draw3 d;
      d.mesh = t.mesh;
      const float a = .3f * float(i + 1), co = std::cos(a), si = std::sin(a), mirror = i == 1 ? -1.f : 1.f;
      std::vector<scene::Pose> poses;
      std::vector<scene::Mat4> lower;
      for (U k = 0; k < c.steps; ++k) {
        scene::Pose p{scene::Mat4{co, si, 0, 0, -si, co, 0, 0, 0, 0, mirror, 0, 0, 0, 0, 1}};
        // The rows' places are about 10,000 on each axis: the things' own space takes them back before the camera.
        double r[3] = {co * 1e4 - si * 1e4, si * 1e4 + co * 1e4, mirror * 1e4};
        for (int j = 0; j < 3; ++j) p.at[j] = -r[j] + .05 * k + (co * (j == 0) + si * (j == 1)) * origin[0] + (-si * (j == 0) + co * (j == 1)) * origin[1] + mirror * (j == 2) * origin[2];
        poses.push_back(p);
        lower.push_back(scene::Mat4{.8f, 0, .1f, 0, 0, 1.1f, 0, 0, 0, .2f, .9f, 0, .3f * float(i), -.2f, .1f * float(k), 1});
      }
      for (const scene::Pose& p : poses) d.model.push_back(p);
      auto copied = std::make_shared<scene::Copied>();
      copied->places = work, copied->child = t.child, copied->below = lower, copied->thins = c.thins;
      if (c.coarser) copied->triangles = i == 3 ? 28800 : i == 0 ? 40 : 12;
      if (i < 2) copied->looks = look, copied->own[0] = 0;
      if (i == 1) copied->own[2] = 1;
      if (i == 0) copied->own[4] = 1;
      if (i == 3) {  // wears a shader two of whose three numbers are the row's
        auto call = std::make_shared<scene::ShaderCall>();
        call->point = schema::ShaderPoint::SurfaceMaterial, call->values = {7, 8, 9};
        d.shader = call;
        copied->looks = look, copied->params = {{0, 1, 0}, {2, 0, 2}};
      }
      d.copied = copied;
      d.domain = schema::RadiometricDomain::SceneReferred;
      d.material = {{.4f, .5f, .6f, 1}, 0, .4f, {}};
      d.translucent = t.kind == Kind::Fading;
      if (t.kind == Kind::Holes) {
        scene::SurfaceMap m;
        m.kind = schema::SurfaceMapKind::Cut, m.image = meshes.pattern, m.to_image = {1, 0, 0, 1, 0, 0};
        d.maps.push_back(m), d.cut = .5f;
      }
      d.entity = U(10 + i);
      auto& b = below.emplace_back();
      auto& m = model.emplace_back();
      for (U k = 0; k < c.steps; ++k) {
        b.push_back(of(lower[k]));
        M w = of(poses[k].turn);
        for (int j = 0; j < 3; ++j) w[12 + j] = poses[k].at[j];
        m.push_back(w);
      }
      db.draw3(d);
    }
    if (c.coarser) {
      scene::Lamp l;
      l.kind = schema::LightKind::Directional, l.angular_size = c.hard ? 0 : .0093f, l.casts_shadows = true;
      db.lamp(l);
    }
    auto desc = db.finish();
    if (c.coarser) {
      auto known = std::make_shared<scene::FrameDescription>(*desc);
      known->picture_height = c.height;
      desc = known;
      ASSERT_TRUE(scene::has_coarser(*desc));
    }

    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    rows::register_kind(r);
    const auto package = rows::Package::open(std::array{ask, kept});
    rows::add_rows(r, package);
    shapes::ensure_table_form(r);
    register_copies_kind(r), register_copies(r);
    register_rungs_kind(r), register_rungs(r);
    register_reader(r);
    const auto reg = r.freeze(&why);
    ASSERT_TRUE(reg) << why;
    const auto pl = Pipelines::begin(*reg, *dev_, nullptr, &why, 0);
    ASSERT_TRUE(pl) << why;
    Frame f;
    std::shared_ptr<const schema::PresetSettingsT> settings;
    ASSERT_NO_FATAL_FAILURE(preset_of(*dev_, *reg, {.width = c.width, .height = c.height, .steps = c.steps, .dispatch_ns = c.dispatch_ns}, {}, f.preset, &settings));
    TestStore store(*dev_);
    const ResourceFn resources = [&](const ir::Hash& h) { return meshes(h); };
    regions::Producers producers;
    producers.view = std::make_shared<const FrameData>(desc, *settings, resources, store);
    const auto listed = Copies::of(producers.view, c.margin);
    producers.copies = listed;
    ASSERT_EQ(listed->works.size(), 2u);
    const std::vector<std::shared_ptr<const RowWork>> works = listed->works;
    auto residents = std::make_shared<rows::Residents>(works, nullptr);
    residents->found(store.request(residents->requests()), 0);
    producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{package, works, residents});
    f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
    GraphBuilder b(*reg);
    const auto list = add_copies(b, *desc, c.width, c.height, c.margin);
    b.picture(b.add(kRead, {}, {{Input::of(list)}}));
    f.built = b.build();
    ASSERT_TRUE(f.built.graph) << f.built.errors.at(0).to_string();
    f.canon = canonical(*f.built.graph);
    f.lowered = lower(f.canon.shape, *f.preset, *reg);
    ASSERT_TRUE(f.lowered.plan) << f.lowered.error;
    f.resolver = std::make_unique<LocalResolver>(*dev_, dev_->derivedBudget());
    f.resolver->policy = [](const ProductRequest&) { return Answer::Keep; };
    f.ctx.graph = &*f.built.graph, f.ctx.canonical = &f.canon, f.ctx.plan = f.lowered.plan.get(), f.ctx.registry = reg, f.ctx.preset = &*f.preset;
    f.ctx.resolver = f.resolver.get(), f.ctx.capacities = &f.capacities, f.ctx.pipelines = pl, f.ctx.device = dev_.get();
    f.ctx.frame = f.data->context(), f.ctx.count_dispatches = true, f.ctx.lifetime_fill = 0xA5A5A5A5u;
    f.inst = instantiate(f.ctx);
    ASSERT_TRUE(f.inst.instance) << f.inst.error;
    std::vector<std::uint8_t> bytes;
    ASSERT_NO_FATAL_FAILURE(run(*dev_, nullptr, f, bytes));
    ASSERT_EQ(bytes.size(), listed->bytes());
    std::vector<U> words(bytes.size() / 4);
    std::memcpy(words.data(), bytes.data(), bytes.size());

    // ---- what it must be
    const abi::CopyHead& head = listed->head;
    const auto* chunks = reinterpret_cast<const abi::Chunk*>(words.data() + head.chunks_at);
    const auto* places = reinterpret_cast<const abi::Place*>(words.data() + head.places_at);
    const auto* looks = reinterpret_cast<const abi::Look*>(words.data() + head.looks_at);
    U place = 0, next[3] = {};
    std::size_t left_out = 0, half = 0, thinned = 0, widened = 0, shrinking = 0;
    // The box about all that a row shows, in its child's space: its middle and half its size.
    const auto whole_of = [&](U child, U k) {
      std::array<double, 3> lo{HUGE_VAL, HUGE_VAL, HUGE_VAL}, hi{-HUGE_VAL, -HUGE_VAL, -HUGE_VAL};
      for (std::size_t j = 0; j < things.size(); ++j)
        for (int corner = 0; things[j].child == child && corner < 8; ++corner)
          for (int a = 0; a < 3; ++a) {
            double x = below[j][k][12 + a];
            for (int b = 0; b < 3; ++b) x += below[j][k][4 * b + a] * (corner >> b & 1 ? things[j].hi[b] : things[j].lo[b]);
            lo[a] = std::min(lo[a], x), hi[a] = std::max(hi[a], x);
          }
      std::array<std::array<double, 3>, 2> out;
      for (int a = 0; a < 3; ++a) out[0][a] = (lo[a] + hi[a]) / 2, out[1][a] = (hi[a] - lo[a]) / 2;
      return out;
    };
    bool turned[3] = {};
    for (const Copies::Draw& d : listed->draws) {
      const U draw = d.draw.chunk.draw, i = draw - 1;
      const Thing& t = things[i];
      ASSERT_EQ(d.draw.kind, U(t.kind));
      if (!c.coarser) ASSERT_EQ(d.draw.rungs[0][1], 0u);
      for (U row = 0; row < c.rows; ++row) {
        // Where it stands and whether a sample lies in its box, with the edges a 32nd of a pixel in and out.
        std::array<M, 2> stands;
        std::array<bool, 2> there{};
        bool must = false, may = false, first = true, near = false;
        double share = 1, larger[3] = {1, 1, 1};
        for (U k = 0; k < c.steps; ++k) {
          double p[3], q[4], size, which;
          tables->value(field.table, Field::kPlace, row, at[k], p), tables->value(field.table, Field::kTurn, row, at[k], q);
          tables->value(field.table, Field::kSize, row, at[k], {&size, 1}), tables->value(field.table, Field::kWhich, row, at[k], {&which, 1});
          if (!(there[k] = std::floor(which + .5) == t.child)) continue;
          const M own = {size * (1 - 2 * (q[1] * q[1] + q[2] * q[2])), size * 2 * (q[0] * q[1] + q[2] * q[3]), size * 2 * (q[0] * q[2] - q[1] * q[3]), 0,
                         size * 2 * (q[0] * q[1] - q[2] * q[3]), size * (1 - 2 * (q[0] * q[0] + q[2] * q[2])), size * 2 * (q[1] * q[2] + q[0] * q[3]), 0,
                         size * 2 * (q[0] * q[2] + q[1] * q[3]), size * 2 * (q[1] * q[2] - q[0] * q[3]), size * (1 - 2 * (q[0] * q[0] + q[1] * q[1])), 0,
                         p[0] - origin[0], p[1] - origin[1], p[2] - origin[2], 1};
          if (c.thins) {
            const auto [mid, size3] = whole_of(t.child, k);
            if (std::exchange(first, false)) {  // as it stands where it is first there
              const M at_eye = mul(of(desc->view->steps[k].view_from_world), mul(model[i][k], own));
              const double away = -(at_eye[2] * mid[0] + at_eye[6] * mid[1] + at_eye[10] * mid[2] + at_eye[14]);
              std::array<double, 3> side;
              for (int a = 0; a < 3; ++a)
                side[a] = 2 * size3[a] * std::hypot(at_eye[4 * a], at_eye[4 * a + 1], at_eye[4 * a + 2]) / std::tan(double(desc->view->steps[k].vertical_fov) / 2) * c.height / 2 / away;
              const int longest = int(std::ranges::max_element(side) - side.begin());
              auto sorted = side;
              std::ranges::sort(sorted);
              const double wide = sorted[1], high = sorted[2];
              U v = row * 747796405u + 2891336453u;
              v = ((v >> ((v >> 28) + 4)) ^ v) * 277803737u;
              const double chance = double(((v >> 22) ^ v) >> 8) / 16777216;
              if (away > 0 && wide < .7) {
                share = std::max(.7 / wide <= high / wide ? wide / .7 : wide * high / .49, std::min(1., 64. / c.rows));
                if (share < 1) {
                  const double last = .1 * share * (1 - share), grown = 1 / (share - last * 2 / 3), across = std::min(grown, high / wide);
                  const double both = std::sqrt(grown / across) * std::clamp((share - chance) / last, 0., 1.);
                  for (int a = 0; a < 3; ++a) larger[a] = both * (a == longest ? 1 : across);
                  shrinking += chance < share && chance > share - last;
                }
              }
              near = std::abs(chance - share) < 1e-5;  // where rounding decides
              if (chance >= share && !near) {
                ++thinned;
                break;
              }
              widened += share < 1;
            }
            const M wider = {larger[0], 0, 0, 0, 0, larger[1], 0, 0, 0, 0, larger[2], 0, mid[0] * (1 - larger[0]), mid[1] * (1 - larger[1]), mid[2] * (1 - larger[2]), 1};
            stands[k] = mul(model[i][k], mul(own, mul(wider, below[i][k])));
          } else {
            stands[k] = mul(model[i][k], mul(own, below[i][k]));
          }
          const M seen = mul(of(desc->view->steps[k].view_from_world), stands[k]);
          const double f1 = 1 / std::tan(double(desc->view->steps[k].vertical_fov) / 2), aspect = double(c.width) / c.height;
          double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30}, nearest = 1e30, farthest = -1e30;
          double out[4] = {1e30, 1e30, 1e30, 1e30};
          for (int corner = 0; corner < 8; ++corner) {
            double x[3];
            for (int a = 0; a < 3; ++a) x[a] = corner >> a & 1 ? t.hi[a] : t.lo[a];
            double e[3];
            for (int a = 0; a < 3; ++a) e[a] = seen[a] * x[0] + seen[4 + a] * x[1] + seen[8 + a] * x[2] + seen[12 + a];
            const double w = -e[2], cx = e[0] * f1 / aspect, cy = e[1] * f1;
            const double wx = w * (1 + 2. * c.margin / c.width), wy = w * (1 + 2. * c.margin / c.height);
            const double past[4] = {wx + cx, wx - cx, wy + cy, wy - cy};
            nearest = std::min(nearest, w), farthest = std::max(farthest, w);
            for (int s = 0; s < 4; ++s) out[s] = std::max(out[s] == 1e30 ? -1e30 : out[s], past[s]);
            const double px[2] = {(cx / w + 1) / 2 * c.width, (1 - cy / w) / 2 * c.height};
            for (int a = 0; a < 2; ++a) lo[a] = std::min(lo[a], px[a]), hi[a] = std::max(hi[a], px[a]);
          }
          const auto within = [&](double more) {
            for (const double s : out)
              if (s < -more / c.height * 4) return false;
            if (farthest <= 0) return false;
            if (nearest < 1e-3 * farthest) return true;
            for (const auto& s : {std::array{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}})
              if (std::ceil(lo[0] - more - s[0]) <= std::floor(hi[0] + more - s[0]) && std::ceil(lo[1] - more - s[1]) <= std::floor(hi[1] + more - s[1])) return true;
            return false;
          };
          must |= within(-1. / 32), may |= within(1. / 32);
        }
        const bool is = place < head.places && [&] {  // the next one in the list
          const abi::Chunk& k = chunks[head.first_chunk[U(t.kind)] + next[U(t.kind)]];
          return next[U(t.kind)] < words[4 * U(t.kind)] / 3 >> head.bits && k.draw == draw && k.place == place && places[place].word >> 3 == row;
        }();
        if (near) may = true, must = false;
        if (is) ASSERT_TRUE(may) << "draw " << draw << " row " << row << " is listed for no sample";
        else ASSERT_FALSE(must) << "draw " << draw << " row " << row << " is not listed, or not where it should be: " << place;
        if (!is) {
          left_out += there[0] || there[1];
          continue;
        }
        half += c.steps == 2 && there[0] != there[1];
        // By the coarsest list that is off by a quarter of a pixel at most where the copy is nearest to the eye, in the shutter's middle.
        U first_index = d.draw.chunk.indices, triangles = d.draw.chunk.triangles;
        if (const U k = c.steps / 2; c.coarser && scene::coarsens(desc->scene3->draw(draw)) && there[k]) {
          const M seen = mul(of(desc->view->steps[k].view_from_world), stands[k]);
          double middle[3], reach = 0, most = 0;
          for (int a = 0; a < 3; ++a) {
            middle[a] = seen[12 + a];
            for (int b = 0; b < 3; ++b) middle[a] += seen[4 * b + a] * (t.lo[b] + t.hi[b]) / 2;
          }
          for (int corner = 0; corner < 8; ++corner) {
            double l = 0;
            for (int a = 0; a < 3; ++a) {
              double x = 0;
              for (int b = 0; b < 3; ++b) x += seen[4 * b + a] * (corner >> b & 1 ? 1 : -1) * (t.hi[b] - t.lo[b]) / 2;
              l += x * x;
            }
            reach = std::max(reach, std::sqrt(l));
          }
          for (int n = 0; n < 2000; ++n) {  // the way that it lengthens the most
            const double z = 1 - (2 * n + 1) / 2000., r = std::sqrt(1 - z * z), w = 2.399963 * n, way[3] = {r * std::cos(w), r * std::sin(w), z};
            double l = 0;
            for (int a = 0; a < 3; ++a) {
              const double x = seen[a] * way[0] + seen[4 + a] * way[1] + seen[8 + a] * way[2];
              l += x * x;
            }
            most = std::max(most, std::sqrt(l));
          }
          const double at_tan = std::tan(double(desc->view->steps[k].vertical_fov) / 2), corner_way = 1 + at_tan * at_tan * (1 + double(c.width * c.width) / (c.height * c.height));
          const double away = std::hypot(middle[0], middle[1], middle[2]) - reach, off = most * c.height / (2 * at_tan) * corner_way / away * (c.hard ? 4 : 1);
          const PackedMesh& mesh = producers.view->mesh(draw);
          U is_by = 0;
          for (U n = 1; n <= shapes::kRungs; ++n)
            if (chunks[head.first_chunk[U(t.kind)] + next[U(t.kind)]].indices == mesh.rungs[n - 1].first && mesh.rungs[n - 1].count) is_by = n;
          if (is_by) {
            ASSERT_GT(away, 0);
            ASSERT_LE(off * mesh.rungs[is_by - 1].far, .25 * 1.001) << "row " << row;
            first_index = mesh.rungs[is_by - 1].first, triangles = mesh.rungs[is_by - 1].count / 3;
          }
          // And by no finer one than it must: what the kernel takes for its reach and its stretch is somewhat more where a copy is sheared.
          for (U n = is_by + 1; !c.thins && n <= shapes::kRungs && away > 0; ++n) ASSERT_GT(off * mesh.rungs[n - 1].far, .25 * .5) << "row " << row << " by " << is_by << " and not " << n;
          ++drawn_by[is_by];
        }
        const U of_it = (triangles + (1u << head.bits) - 1) >> head.bits;
        for (U n = 0, got = 0; n < of_it; ++n) {
          const abi::Chunk& k = chunks[head.first_chunk[U(t.kind)] + next[U(t.kind)]++];
          ASSERT_EQ(k.draw, draw);
          ASSERT_EQ(k.place, place);
          ASSERT_EQ(k.mesh, d.draw.chunk.mesh);
          ASSERT_EQ(k.indices, first_index + 3 * got);
          ASSERT_EQ(k.triangles, std::min(triangles - got, 1u << head.bits));
          got += k.triangles;
          if (n + 1 == of_it) ASSERT_EQ(got, triangles);
        }
        if (i < 2) {
          double tint[3], size;
          tables->value(field.table, Field::kTint, row, at[0], tint), tables->value(field.table, Field::kSize, row, at[0], {&size, 1});
          const abi::Look& l = looks[place];
          const auto light = ir::to_light(std::array{tint[0], tint[1], tint[2]});
          for (int a = 0; a < 3; ++a) ASSERT_NEAR(l.base[a], light[a], 1e-6) << "row " << row << " place " << place << " thing " << i << " own " << d.draw.own[0] << " values " << d.values << ": " << l.base[0] << " " << l.base[1] << " " << l.base[2] << " " << l.base[3] << " " << l.emission[3] << " of " << tint[0] << " " << tint[1] << " " << tint[2];
          ASSERT_EQ(l.base[3], i == 0 ? float(size) : 1.f);
          ASSERT_EQ(l.emission[3], i == 1 ? float(size) : .4f);
        }
        ASSERT_EQ(head.own_stride, 3u);
        const U* own = words.data() + head.own_at + place * head.own_stride;
        ASSERT_EQ(own[0], draw);
        if (i == 3) {
          double tint[3], size;
          tables->value(field.table, Field::kTint, row, at[0], tint), tables->value(field.table, Field::kSize, row, at[0], {&size, 1});
          ASSERT_EQ(std::bit_cast<float>(own[1]), float(size)) << "row " << row;
          ASSERT_EQ(std::bit_cast<float>(own[2]), float(tint[2])) << "row " << row;
        }
        ASSERT_EQ((d.draw.chunk.looks >> abi::kRunFrom == d.draw.chunk.places >> abi::kRunFrom), i < 2);
        for (U k = 0; k < c.steps; ++k) {
          const abi::Place& p = places[k * head.places + place];
          ASSERT_EQ(p.word >> 3, row);
          if (!there[k]) {
            for (const float x : p.turn) ASSERT_EQ(x, 0);
            continue;
          }
          const M& m = stands[k];
          for (int a = 0; a < 9; ++a) ASSERT_NEAR(p.turn[a], m[a / 3 * 4 + a % 3], c.thins ? 3e-3 * std::hypot(m[a / 3 * 4], m[a / 3 * 4 + 1], m[a / 3 * 4 + 2]) + 1e-6 : 1e-6);
          for (int a = 0; a < 3; ++a) ASSERT_NEAR(double(p.high[a]) + p.low[a], m[12 + a], (c.thins ? 3e-5 : 3e-6) * (1 + c.wide));
          const double det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]);
          ASSERT_EQ(p.word & 1, U(det < 0));
          turned[d.draw.kind] |= det < 0;
        }
        ++place;
      }
    }
    for (U k = 0; k < 3; ++k) {
      EXPECT_EQ(words[4 * k], next[k] * 3 << head.bits) << k;
      EXPECT_EQ(words[4 * k + 1], 1u);
      EXPECT_EQ(words[4 * k + 2], 0u);
      EXPECT_EQ(words[4 * k + 3], 0u);
      if (c.rows > 100) EXPECT_GT(next[k], 0u);
      EXPECT_EQ(words[abi::kCopiesFacing + 4 * k], turned[k] ? 0u : words[4 * k]) << k;
      EXPECT_EQ(words[abi::kCopiesAsking + 4 * k], turned[k] ? words[4 * k] : 0u) << k;
    }
    EXPECT_EQ(words[abi::kCopiesShown], place);
    if (c.rows > 100) {
      EXPECT_GT(left_out, 100u);
      EXPECT_GT(place, c.thins ? 20u : 100u);
    }
    if (c.thins) {
      EXPECT_GT(thinned, 300u);
      EXPECT_GT(widened, 300u);
      EXPECT_GT(shrinking, 3u);
    }
    if (c.rows > 100 && c.steps == 2) EXPECT_GT(half, 0u) << "one that is there at one step only";
  }
  std::unique_ptr<gpu::Device> dev_;
  std::array<std::size_t, 1 + shapes::kRungs> drawn_by{};  // how many were drawn by each list, in all of a test's cases
};

TEST_F(CopiesOnTheGpu, ThoseThatASampleCanMeetAreListedInOrder) { check({}); }
TEST_F(CopiesOnTheGpu, OfOneStepAndPastTheEdges) { check({.rows = 3000, .steps = 1, .margin = 24}); }
TEST_F(CopiesOnTheGpu, OfOneRow) { check({.rows = 1, .wide = .1, .steps = 1}); }
TEST_F(CopiesOnTheGpu, OfMoreThanABlockOfUnitsAndCutAnywhere) { check({.rows = 40000, .wide = 30, .dispatch_ns = 100'000}); }

TEST_F(CopiesOnTheGpu, SmallOnesAreDrawnByCoarserListsOfTheirMesh) {
  check({.rows = 20000, .wide = 60, .coarser = true});
  check({.rows = 20000, .wide = 60, .width = 640, .height = 360, .steps = 1, .margin = 24, .dispatch_ns = 100'000, .coarser = true});
  check({.rows = 20000, .wide = 120, .coarser = true, .hard = true});
  check({.rows = 20000, .wide = 60, .coarser = true, .sees = .25f});
  check({.rows = 4000, .wide = 9, .width = 960, .height = 540, .coarser = true, .hard = true});
  for (const std::size_t n : drawn_by) EXPECT_GT(n, 3u) << drawn_by[0] << " " << drawn_by[1] << " " << drawn_by[2] << " " << drawn_by[3];
  check({.rows = 20000, .wide = 600, .thins = true, .coarser = true});  // some of those drawn larger
}
TEST_F(CopiesOnTheGpu, OfThoseThatStandCloseFarOnesAreFewerAndLarger) {
  check({.rows = 20000, .wide = 600, .thins = true});
  check({.rows = 20000, .wide = 250, .width = 480, .height = 270, .steps = 1, .thins = true});
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
