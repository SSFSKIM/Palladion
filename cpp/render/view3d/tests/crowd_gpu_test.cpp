// Copies of flat pictures by themselves (crowd.h) on a GPU: the list against the rows' own values, and the slabs against a
// picture worked out in double at many moments and places in each pixel, where every copy lies in its true order.
#include <array>
#include <functional>
#include <numbers>
#include <random>

#include "palladion/gpu/testkit.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/crowd.h"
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
using D3 = std::array<double, 3>;
using D4 = std::array<double, 4>;
constexpr char kRead[] = "check.crowd", kWords[] = "check.crowd.words", kPane[] = "check.crowd.pane";
constexpr U kMargin = 16;

double linear_of(double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); }
double encoded(double v) { return v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055; }

struct Picture {
  U side = 64;
  std::vector<std::uint8_t> px;
  D4 at(int x, int y) const {  // light times opacity, and that
    const std::uint8_t* p = &px[4 * (std::size_t(std::clamp(y, 0, int(side) - 1)) * side + std::size_t(std::clamp(x, 0, int(side) - 1)))];
    const double a = p[3] / 255.;
    return {linear_of(p[0] / 255.) * a, linear_of(p[1] / 255.) * a, linear_of(p[2] / 255.) * a, a};
  }
  D4 read(double u, double v) const {
    const double x = u * side - .5, y = v * side - .5, fx = x - std::floor(x), fy = y - std::floor(y);
    const int i = int(std::floor(x)), j = int(std::floor(y));
    D4 out{};
    for (int k = 0; k < 4; ++k) {
      const D4 t = at(i + (k & 1), j + (k >> 1));
      for (int c = 0; c < 4; ++c) out[c] += t[c] * (k & 1 ? fx : 1 - fx) * (k & 2 ? fy : 1 - fy);
    }
    return out;
  }
};
Picture made(U side, const std::function<D4(double, double)>& of) {
  Picture p;
  p.side = side;
  for (U y = 0; y < side; ++y)
    for (U x = 0; x < side; ++x)
      for (const double c : of((x + .5) / side * 2 - 1, (y + .5) / side * 2 - 1)) p.px.push_back(std::uint8_t(std::lround(255 * std::clamp(c, 0., 1.))));
  return p;
}
/// A leaf with veins and a sharp edge; and a puff with nothing fine.
Picture leaf() {
  return made(64, [](double x, double y) {
    const double r = std::hypot(x / .95, y / .55), vein = std::abs(std::remainder(x * 3 + std::abs(y) * 2, 1.)) < .12 ? .5 : 1;
    return D4{.9 * vein, .7 * vein, .3 + .3 * x, std::clamp((1 - r) * 20, 0., 1.)};
  });
}
Picture puff() {
  return made(64, [](double x, double y) {
    const double r = std::hypot(x, y), a = r < 1 ? .55 * std::pow(std::cos(r * std::numbers::pi / 2), 2) : 0;
    return D4{.8 + .2 * x, .8, .8 - .2 * y, a};
  });
}

struct Shot {
  U rows = 150;
  bool moves = true;
  U steps = 4;
  Picture picture = leaf();
  double large = .35, shift = .5, spin = 1.2;   // half a side; how far a row goes in a frame, and how far it turns, radians
  double from = 4, to = 12;                      // how far away they are
  double lean = 1;                               // 0: they all face the camera
  double opacity = .9;
  std::array<float, 2> camera{};                 // how far it goes to the side and ahead in the shutter
  double solid = 0;                              // a panel over the picture's left half, so far away; 0: none
  double pane = 0;                               // the crowd is parted there
  bool shown = true, light = false;              // as they are; or light: of a draw each where both, the second one beside the first
  bool everywhere = false;                       // the batches are not used, however many there are
  U width = 160, height = 96;
  U moments = 12, places = 3;                    // of the truth, in a slice and a side of a pixel
};
constexpr float kFov = .9f;
constexpr D3 kBeside{.21, .1, .13}, kGives{.9, .7, .5};
constexpr double kOpens = .3, kLong = .5;  // of the shutter, in the table's steps

struct Flock : table::Rows {
  U table, copies;
  Flock(const Shot& s, double half_w, double half_h) {
    using eval::test::Kind;
    table = table::Rows::table(s.rows);
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(-1, 1);
    column(table, "place", Kind::Place, 3, S::ColumnSource::Sampled);
    column(table, "turn", Kind::Turn, 4, S::ColumnSource::Sampled);
    std::vector<float> size, tint;
    for (U r = 0; r < s.rows; ++r) {
      size.push_back(float(s.large * (1 + .5 * u(rng))));
      for (int k = 0; k < 3; ++k) tint.push_back(float(.55 + .45 * u(rng)));
    }
    constants(table, "size", Kind::Number, 1, size);
    constants(table, "tint", Kind::Color, 3, tint);
    std::vector<double> at, turn, at2, turn2;
    for (U r = 0; r < s.rows; ++r) {
      const double z = s.from + (s.to - s.from) * (.5 + .5 * u(rng));
      const double p[3] = {1.1 * half_w * z * u(rng), 1.1 * half_h * z * u(rng), -z};
      for (const double x : p) at.push_back(x), at2.push_back(x + (s.moves ? s.shift * z / s.to * u(rng) : 0));
      double q[4], n = 0;
      for (double& x : q) x = &x == q + 3 ? u(rng) + 1.5 : s.lean * u(rng), n += x * x;
      for (double& x : q) x /= std::sqrt(n);
      // By a turn about an axis of its own.
      double w[4], m = 0;
      for (int k = 0; k < 3; ++k) w[k] = u(rng), m += w[k] * w[k];
      const double a = s.moves ? s.spin * u(rng) / 2 : 0;
      for (int k = 0; k < 3; ++k) w[k] *= std::sin(a) / std::sqrt(m);
      w[3] = std::cos(a);
      const double r2[4] = {w[3] * q[0] + w[0] * q[3] + w[1] * q[2] - w[2] * q[1], w[3] * q[1] - w[0] * q[2] + w[1] * q[3] + w[2] * q[0],
                            w[3] * q[2] + w[0] * q[1] - w[1] * q[0] + w[2] * q[3], w[3] * q[3] - w[0] * q[0] - w[1] * q[1] - w[2] * q[2]};
      turn.insert(turn.end(), q, q + 4), turn2.insert(turn2.end(), r2, r2 + 4);
    }
    samples(table, {at, turn}), samples(table, {at2, turn2});
    S::CopiesT c;
    c.table = table, c.place = 0, c.turn = 1, c.size = 2;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    camera();
    mesh(copies);
  }
};

/// Its products read back as one picture: the list's two, the slabs one after another, the coarse layer's sums.
struct Layout {
  A head = 0, copies = 0, slabs = 0, slab = 0, low = 0, all = 0;
  U count = 0;
  static Layout of(const Crowd& c, const CrowdPlan& p) {
    Layout l;
    l.copies = (c.head_bytes() + 255) / 256 * 256, l.slabs = l.copies + (c.copy_bytes() + 255) / 256 * 256;
    l.slab = A(p.size[0]) * p.size[1] * 8, l.count = (1 + p.more) * (1 + p.parted);
    l.low = l.slabs + l.count * l.slab, l.all = l.low + (p.low ? A(p.low_size[0]) * p.low_size[1] * 8 : 0);
    return l;
  }
};
struct Asked {
  CrowdPlan plan;
  float pane = 0;  // its depth
} asked;

void register_reader(Registry& r) {
  std::string why;
  {
    NodeKind k;
    k.id = kRead;
    k.stage = Stage::Frame;
    const auto port = [](const char* name, Structure structure) {
      PortDecl p;
      p.name = name, p.domain = Domain::Data, p.structure = structure, p.list = true;
      return p;
    };
    k.inputs = {port("list", Structure::Records), port("slabs", Structure::PerPixel), port("low", Structure::PerPixel)};
    k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
    ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
    Component c;
    c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
    ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  }
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kCrowdListForm}, {crowd_form(false, false), crowd_form(true, false), crowd_form(false, true), crowd_form(true, true)}, {kCrowdLowForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    const auto pass = [&](SlotRef from) {
      PassTemplate p;
      p.name = "read" + std::to_string(f.passes.size()), p.kind = gpu::PassKind::Copy;
      p.uses = {{from, gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(p));
    };
    pass(SlotRef::input(0, 0, CrowdListHead)), pass(SlotRef::input(0, 0, CrowdListCopies));
    for (U k = 0; k < (1 + asked.plan.more) * (1 + asked.plan.parted); ++k) pass(SlotRef::input(1, 0, k));
    if (asked.plan.low) pass(SlotRef::input(2));
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{Layout::of(Crowd::of_frame(c.frame), asked.plan).all}}; };
  i.exec.record = [](RecordContext& c) {
    const Crowd& crowd = Crowd::of_frame(c.frame);
    const Layout l = Layout::of(crowd, asked.plan);
    const U pass = c.template_index;
    if (pass == 0) c.list.copy(c.pass, 0, 0, crowd.head_bytes());
    else if (pass == 1) c.list.copy(c.pass, 0, l.copies, crowd.copy_bytes());
    else if (pass < 2 + l.count) c.list.copy(c.pass, 0, l.slabs + (pass - 2) * l.slab, l.slab, 0, asked.plan.size[0] * 8);
    else c.list.copy(c.pass, 0, l.low, l.all - l.low, 0, asked.plan.low_size[0] * 8);
  };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {kRead}, &why)) << why;
  // A pane that fills the picture.
  {
    NodeKind k;
    k.id = kPane;
    k.stage = Stage::Data;
    for (const char* side : {"width", "height"}) {
      ParamDecl p;
      p.name = side, p.type = ParamType::U32, p.shape = true;
      k.params.push_back(p);
    }
    k.output = [](const TypeArgs& a) {
      ProductType t{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
      t.raster.grid = Grid::extent(a.params[0].u, a.params[1].u);
      return t;
    };
    ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  }
  Implementation p;
  p.kind = p.id = p.group = kPane;
  p.classes = {gpu::DeviceClass::VulkanCore};
  p.forms = {kGlassForm, "", {}};
  p.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate t;
    t.name = "pane", t.kind = gpu::PassKind::Render;
    t.uses = {{SlotRef::output(Port::Main, GlassNear), gpu::Access::Write, gpu::kStageColorTarget}};
    f.passes = {t};
    return f;
  };
  p.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<A>>{{0, 0, 0, 16, 0, 0, 0, 64}}; };
  p.exec.record = [](RecordContext& c) {
    gpu::Attachment near;
    near.use = c.use(SlotRef::output(Port::Main, GlassNear)), near.clear[0] = asked.pane;
    if (auto* e = c.list.render(c.pass, std::span<const gpu::Attachment>(&near, 1))) e->end();
  };
  ASSERT_TRUE(r.add_implementation(p, &why)) << why;
  ASSERT_TRUE(r.prefer(kPane, gpu::DeviceClass::VulkanCore, {kPane}, &why)) << why;
}

float half(std::uint16_t h) {
  const U e = h >> 10 & 31, m = h & 1023;
  const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(float(1024 + m), int(e) - 25);
  return h >> 15 ? -v : v;
}

using Image = std::vector<D4>;
struct Slabs {
  Image light, second, under, under_second;  // a slice's after another's
  Image low, low_under;                      // what of the coarse layer lies before the farthest, or before the pane and behind it: over the frame's pixels
  abi::CrowdFound found;
  abi::CrowdHead head;
  U several = 0;
};

class CrowdOnTheGpu : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (!dev_) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (dev_->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "the crowd is Vulkan's";
  }
  void TearDown() override {
    if (!dev_) return;
    EXPECT_TRUE(tk::noErrors(*dev_));
    tk::drain(dev_);
  }

  // ---- the shot's truth
  struct Leaves {  // each row's sides in the camera's space, right, down and ahead, at a moment
    std::vector<std::array<D3, 3>> of;
  };
  double focal(const Shot& s) const { return s.height / 2. / std::tan(double(kFov) / 2); }
  Leaves leaves(const Shot& s, double when, U draw = 0) const {  // 0 where the shutter opens, 1 where it closes
    Leaves out;
    const D3 by = draw ? kBeside : D3{};
    const RowTables::Instant at{std::int64_t(std::llround(double(table::kStep) * (s.moves ? kOpens + kLong * when : kOpens))), {}};
    for (U row = 0; row < s.rows; ++row) {
      double p[3], q[4], size;
      tables_->value(table_, 0, row, at, p), tables_->value(table_, 1, row, at, q), tables_->value(table_, 2, row, at, {&size, 1});
      const D3 x{size * (1 - 2 * (q[1] * q[1] + q[2] * q[2])), size * 2 * (q[0] * q[1] + q[2] * q[3]), size * 2 * (q[0] * q[2] - q[1] * q[3])};
      const D3 y{size * 2 * (q[0] * q[1] - q[2] * q[3]), size * (1 - 2 * (q[0] * q[0] + q[2] * q[2])), size * 2 * (q[1] * q[2] + q[0] * q[3])};
      const auto seen = [](double a, double b, double c) { return D3{a, -b, -c}; };
      const double go = s.moves ? when : .5;
      out.of.push_back({seen(by[0] + p[0] - x[0] - y[0] - s.camera[0] * (go - .5), by[1] + p[1] - x[1] - y[1], by[2] + p[2] - x[2] - y[2] + s.camera[1] * (go - .5)), seen(2 * x[0], 2 * x[1], 2 * x[2]), seen(2 * y[0], 2 * y[1], 2 * y[2])});
    }
    return out;
  }
  /// What the crowd shows and covers in each pixel of a slice, of `n` moments and `m` by `m` places in each pixel; `under`:
  /// behind the pane. Of what it shows all, or what is no light, or each copy's times its opacity.
  enum class Of { All, Shown, Light, TimesOwn };
  void truth(const Shot& s, U slice, U slices, U n, U m, Of what, Image& before, Image& under) const {
    const std::size_t pixels = std::size_t(s.width) * s.height;
    before.assign(pixels, {}), under.assign(pixels, {});
    struct Hit {
      double z;
      D4 c;
    };
    std::vector<std::vector<Hit>> hits(pixels * m * m);
    std::vector<D3> tint(s.rows);
    for (U row = 0; row < s.rows; ++row) tables_->value(table_, 3, row, {}, tint[row]);
    const double f = focal(s), cx = s.width / 2., cy = s.height / 2., weight = 1. / (n * m * m);
    for (U k = 0; k < n; ++k) {
      const double when = (slice + (k + .5) / n) / slices;
      const U draws = U(s.shown) + s.light;
      const std::array all{leaves(s, when), leaves(s, when, draws - 1)};
      for (auto& h : hits) h.clear();
      for (U i = 0; i < s.rows * draws; ++i) {
        const U row = i % s.rows, draw = i / s.rows;
        const bool lights = !s.shown || draw == 1;
        const auto& [o, a, b] = all[draw].of[row];
        const auto cross = [](const D3& u, const D3& v) { return D3{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]}; };
        const auto dot = [](const D3& u, const D3& v) { return u[0] * v[0] + u[1] * v[1] + u[2] * v[2]; };
        const D3 ra = cross(b, o), rb = cross(o, a), rz = cross(a, b);
        const double det = dot(a, ra);
        double lo[2] = {1e30, 1e30}, hi[2] = {-1e30, -1e30};
        for (int c = 0; c < 4; ++c) {
          double p[3];
          for (int j = 0; j < 3; ++j) p[j] = o[j] + (c & 1 ? a[j] : 0) + (c & 2 ? b[j] : 0);
          lo[0] = std::min(lo[0], p[0] / p[2] * f + cx), hi[0] = std::max(hi[0], p[0] / p[2] * f + cx);
          lo[1] = std::min(lo[1], p[1] / p[2] * f + cy), hi[1] = std::max(hi[1], p[1] / p[2] * f + cy);
        }
        const int x0 = std::max(0, int(std::floor(lo[0] * m)) - 1), x1 = std::min(int(s.width * m), int(std::ceil(hi[0] * m)) + 1);
        const int y0 = std::max(0, int(std::floor(lo[1] * m)) - 1), y1 = std::min(int(s.height * m), int(std::ceil(hi[1] * m)) + 1);
        for (int y = y0; y < y1; ++y)
          for (int x = x0; x < x1; ++x) {
            const double px = (x + .5) / m, py = (y + .5) / m;
            const D3 ray{(px - cx) / f, (py - cy) / f, 1};
            const double q = dot(ray, rz) / det;  // one over the distance
            if (!(q > 0)) continue;
            const double z = 1 / q, u = dot(ray, ra) / det * z, v = dot(ray, rb) / det * z;
            if (u < 0 || u > 1 || v < 0 || v > 1) continue;
            if (s.solid > 0 && px < cx && z > s.solid) continue;
            D4 c = s.picture.read(u, 1 - v);
            for (int j = 0; j < 3; ++j) c[j] *= s.opacity * (lights ? kGives[j] : tint[row][j]);
            c[3] *= s.opacity;
            const double part = what == Of::All ? 1 : what == Of::TimesOwn ? c[3] : lights == (what == Of::Light);
            for (int j = 0; j < 3; ++j) c[j] *= part;
            if (c[3] > 0) hits[(std::size_t(y / int(m)) * s.width + std::size_t(x / int(m))) * m * m + std::size_t(y % int(m)) * m + std::size_t(x % int(m))].push_back({z, c});
          }
      }
      for (std::size_t i = 0; i < hits.size(); ++i) {
        std::ranges::sort(hits[i], {}, &Hit::z);
        D4 sum[2] = {};
        for (const Hit& h : hits[i]) {
          D4& to = sum[s.pane > 0 && h.z > s.pane];
          for (int c = 0; c < 4; ++c) to[c] += h.c[c] * (1 - to[3]);  // the cover last
        }
        for (int c = 0; c < 4; ++c) before[i / (m * m)][c] += sum[0][c] * weight, under[i / (m * m)][c] += sum[1][c] * weight;
      }
    }
  }

  // ---- the shot drawn
  void draw(const Shot& s, Slabs& out) {
    const double half_h = std::tan(double(kFov) / 2), half_w = half_h * s.width / s.height;
    Flock flock(s, half_w, half_h);
    tables_ = nullptr, built_ = table::build(flock);
    ASSERT_TRUE(built_);
    const ir::Container& container = *built_->container;
    const eval::PackageResources from{[&](U i) { return container.resource(i); }, U(container.resources.size())};
    std::string why;
    auto opened = RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
    ASSERT_TRUE(opened) << why;
    const auto tables = std::make_shared<const RowTables>(std::move(*opened));
    tables_ = tables, table_ = flock.table;
    const auto* node = container.package()->composition()->nodes()->Get(flock.copies)->kind_as_Copies();
    const auto ask = std::make_shared<const RowAsk>(tables->placing(*node, 1));
    const U steps = s.moves ? s.steps : 1;
    const auto when = [&](U k) { return (k + .5) / steps; };
    std::vector<RowTables::Instant> at;
    for (U k = 0; k < steps; ++k) at.push_back({std::int64_t(std::llround(double(table::kStep) * (s.moves ? kOpens + kLong * when(k) : kOpens))), {}});
    const auto work = std::make_shared<const RowWork>(RowTables::work(tables, ask, at));
    const auto kept = std::make_shared<const RowAsk>(tables->keeping(flock.table, std::array{3u}));
    const auto looks = std::make_shared<const RowWork>(RowTables::work(tables, kept, std::span(at).first(1)));
    const auto& origin = ask->placing->origin;

    Meshes meshes;
    const auto keep = [&](const flatbuffers::FlatBufferBuilder& fb) {
      const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
      const auto h = ir::blake3(b);
      meshes.bytes[h].assign(b.begin(), b.end());
      return h;
    };
    ir::Hash square, image;
    {
      const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, uv{0, 0, 1, 0, 1, 1, 0, 1};
      const std::vector<U> index{0, 1, 2, 0, 2, 3};
      flatbuffers::FlatBufferBuilder fb;
      fb.Finish(S::CreateMeshDataDirect(fb, &p, nullptr, &uv, &index));
      square = keep(fb);
      flatbuffers::FlatBufferBuilder im;
      im.Finish(S::CreateImageDataDirect(im, s.picture.side, s.picture.side, &s.picture.px));
      image = keep(im);
    }

    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {16, 16.f * float(s.height) / float(s.width)};
    v.exposure_ev100 = -std::log2(1.2f);  // light as it is
    for (U k = 0; k < steps; ++k) {
      const float go = s.moves ? float(when(k)) - .5f : 0;
      v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -s.camera[0] * go, 0, s.camera[1] * go, 1}, S::Projection::Perspective, kFov, 0, .1f, 100.f});
    }
    db.view(v);
    if (s.solid > 0) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      const float wide = float(s.solid * half_w * 1.5), z = float(-s.solid - 1);  // its face that is seen is there, and its edge in the middle
      d.model = {scene::Mat4{wide, 0, 0, 0, 0, 4 * wide, 0, 0, 0, 0, 1, 0, -wide, 0, z, 1}};
      d.domain = S::RadiometricDomain::SceneReferred;
      d.material = {{.8f, .3f, .2f, 1}, 0, .4f, {}};
      d.entity = 1;
      db.draw3(d);
    }
    for (int which = 0; which < 2; ++which) {
      if (!(which ? s.light : s.shown)) continue;
      scene::Draw3 d;
      d.mesh = square;
      std::vector<scene::Pose> poses;
      for (U k = 0; k < steps; ++k) {
        scene::Pose p{scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
        for (int j = 0; j < 3; ++j) p.at[j] = origin[j] + (which && s.shown ? kBeside[j] : 0);
        poses.push_back(p);
      }
      for (const scene::Pose& p : poses) d.model.push_back(p);
      auto copied = std::make_shared<scene::Copied>();
      copied->places = work, copied->child = 0, copied->looks = looks;
      if (!which) copied->own[0] = 0;
      d.copied = copied;
      d.domain = which ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred;
      d.material = {{1, 1, 1, float(s.opacity)}, 0, 1, {}};
      if (which) d.material = {{0, 0, 0, float(s.opacity)}, 0, 1, {float(kGives[0]), float(kGives[1]), float(kGives[2])}};
      d.translucent = d.double_sided = true;
      scene::SurfaceMap m;
      m.kind = S::SurfaceMapKind::Color, m.alpha = true, m.image = image, m.to_image = {1, 0, 0, -1, 0, 1};
      d.maps.push_back(m);
      if (which) m.kind = S::SurfaceMapKind::Emission, m.alpha = false, d.maps.push_back(m);
      d.entity = U(10 + which);
      db.draw3(d);
    }
    const ResourceFn resources = [&](const ir::Hash& h) { return meshes(h); };
    FlatPictures flat;
    const auto desc = scene::with_crowds(*db.finish(), [&](const scene::Draw3& d) { return flat.of(d, resources); });
    ASSERT_TRUE(desc);
    ASSERT_TRUE(has_crowd(*desc));

    Registry r;
    register_today_kinds(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_surfaces_kind(r), register_surfaces(r);
    rows::register_kind(r);
    const auto package = rows::Package::open(std::array{ask, kept});
    rows::add_rows(r, package);
    register_crowd_kinds(r), register_crowd(r);
    register_reader(r);
    const auto reg = r.freeze(&why);
    ASSERT_TRUE(reg) << why;
    const auto pl = Pipelines::warm(*reg, *dev_, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    Frame f;
    std::shared_ptr<const S::PresetSettingsT> settings;
    ASSERT_NO_FATAL_FAILURE(preset_of(*dev_, *reg, {.width = s.width, .height = s.height, .steps = steps}, {}, f.preset, &settings));
    TestStore store(*dev_);
    regions::Producers producers;
    producers.view = std::make_shared<const FrameData>(desc, *settings, resources, store);
    CrowdView hides;
    hides.step = steps / 2;
    if (s.solid > 0 || s.pane > 0) hides.size = {s.width + 2 * kMargin, s.height + 2 * kMargin}, hides.margin = kMargin;
    auto crowd = std::make_shared<Crowd>(*Crowd::of(producers.view, hides));
    if (s.everywhere) crowd->head.dense = 1e9f;
    producers.crowd = crowd;
    auto residents = std::make_shared<rows::Residents>(crowd->works, nullptr);
    residents->found(store.request(residents->requests()), 0);
    producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{package, crowd->works, residents});
    f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
    asked.plan = CrowdPlan::of(*desc, s.width, s.height, s.pane > 0);
    asked.pane = s.pane > 0 ? float(crowd->head.depth[0] + crowd->head.depth[1] / s.pane) : 0;
    GraphBuilder b(*reg);
    std::optional<NodeRef> solids, pane;
    if (s.solid > 0)
      solids = b.add(kWideDrawnSurfaces, {Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(hides.step), Value::u32(hides.size[0]), Value::u32(hides.size[1])}, {{}, {}});
    if (s.pane > 0) pane = b.add(kPane, {Value::u32(hides.size[0]), Value::u32(hides.size[1])}, {});
    const CrowdNodes nodes = add_crowd(b, *desc, s.width, s.height, hides, solids, pane);
    b.picture(b.add(kRead, {}, {{Input::of(nodes.list)}, {Input::of(nodes.crowd)}, nodes.low ? std::vector{Input::of(*nodes.low)} : std::vector<Input>{}}));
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
    const Layout l = Layout::of(*crowd, asked.plan);
    ASSERT_EQ(bytes.size(), l.all);
    std::memcpy(&out.head, bytes.data(), sizeof out.head), std::memcpy(&out.found, bytes.data() + sizeof out.head, sizeof out.found);
    const auto image_of = [&](A from, U wide) {
      return [&bytes, from, wide](U x, U y) {
        std::uint16_t t[4];
        std::memcpy(t, bytes.data() + from + (A(y) * wide + x) * 8, 8);
        return D4{half(t[0]), half(t[1]), half(t[2]), half(t[3])};
      };
    };
    Image* const to[4] = {&out.light, asked.plan.more ? &out.second : &out.under, &out.under, &out.under_second};
    for (U k = 0; k < l.count; ++k) {
      const auto read = image_of(l.slabs + k * l.slab, asked.plan.size[0]);
      to[k]->clear();
      for (U slice = 0; slice < out.head.slices; ++slice)
        for (U y = 0; y < s.height; ++y)
          for (U x = 0; x < s.width; ++x) to[k]->push_back(read(x + s.width * (slice % out.head.beside[0]), y + s.height * (slice / out.head.beside[0])));
    }
    if (asked.plan.low) {
      const auto read = image_of(l.low, asked.plan.low_size[0]);
      const auto before = [&](U x, U y, double distance) {  // crowdLow
        U k = 0;
        while (k < abi::kCrowdLevels && out.found.levels[k][1] < distance) ++k;
        const auto level = [&](U n) {
          const double u = std::clamp((x + .5) / out.head.coarse, .5, out.head.low[0] - .5) - .5, v = std::clamp((y + .5) / out.head.coarse, .5, out.head.low[1] - .5) - .5;
          D4 sum{};
          for (U c = 0; c < 4; ++c) {
            const U i = std::min(U(u) + (c & 1), out.head.low[0] - 1), j = std::min(U(v) + (c >> 1), out.head.low[1] - 1);
            const double fx = u - std::floor(u), fy = v - std::floor(v), w = (c & 1 ? fx : 1 - fx) * (c & 2 ? fy : 1 - fy);
            const D4 t = read(i + out.head.low[0] * (n % out.head.low_beside[0]), j + out.head.low[1] * (n / out.head.low_beside[0]));
            for (int q = 0; q < 4; ++q) sum[q] += w * t[q];
          }
          return sum;
        };
        D4 near = k ? level(k - 1) : D4{0, 0, 0, 1};
        if (k == abi::kCrowdLevels) return near;
        const double a = out.found.levels[k][0], z = out.found.levels[k][1], share = std::clamp((distance - a) / std::max(z - a, 1e-6 * z), 0., 1.);
        const D4 next = level(k);
        for (int q = 0; q < 4; ++q) near[q] += share * (next[q] - near[q]);
        return near;
      };
      for (U y = 0; y < s.height; ++y)
        for (U x = 0; x < s.width; ++x) {
          const double far = s.solid > 0 && x < s.width / 2 ? s.solid : 1e9;
          const D4 all = before(x, y, far), first = s.pane > 0 ? before(x, y, s.pane) : all;
          D4 rest{};
          for (int q = 0; q < 4; ++q) rest[q] = (q < 3 ? std::max(all[q] - first[q], 0.) : all[q]) / first[3];
          out.low.push_back(first), out.low_under.push_back(rest);
        }
    }
    check_list(s, *crowd, reinterpret_cast<const float*>(bytes.data() + l.copies), out);
  }

  /// Every copy that the frame shows is in the list once, in its order, and where it is.
  void check_list(const Shot& s, const Crowd& crowd, const float* words, const Slabs& out) const {
    const U poses = crowd.head.poses, n = out.found.fine + out.found.coarse, draws = U(crowd.draws.size());
    ASSERT_LE(n, s.rows * draws);
    std::vector<Leaves> all;  // each draw's
    for (U draw = 0; draw < draws; ++draw)
      for (U p = 0; p < poses; ++p) all.push_back(leaves(s, poses == 1 ? .5 : double(p) / (poses - 1), draw));
    std::vector<std::uint8_t> listed(s.rows * draws);
    double last = 0;
    for (U i = 0; i < n; ++i) {
      const float* at = words + std::size_t(i) * crowd.stride();
      U draw, row;
      std::memcpy(&draw, at + 9 * poses + 7, 4), std::memcpy(&row, at + 9 * poses + 11, 4);
      draw &= 0x7FFFFFFF;
      ASSERT_LT(draw, draws);
      ASSERT_LT(row, s.rows);
      ASSERT_FALSE(listed[draw * s.rows + row]++) << row;
      for (U p = 0; p < poses; ++p)
        for (int part = 0; part < 3; ++part)
          for (int j = 0; j < 3; ++j) {  // a pose lies beyond the rows' first and last steps
            const auto& [o, a, b] = all[draw * poses + p].of[row];  // the list begins at the corner that only one of the two triangles has
            ASSERT_NEAR(at[9 * p + 3 * part + j], part == 0 ? o[j] + a[j] : part == 1 ? b[j] : -a[j], 3e-3 * s.large + 2e-5 * s.to) << "row " << row << " pose " << p << " part " << part << " of " << j;
          }
      const auto& m = all[draw * poses + poses / 2].of[row];
      const double z = m[0][2] + .5 * (m[1][2] + m[2][2]);
      if (i == out.found.fine) last = 0;
      ASSERT_GE(z, last - 1e-5 * z) << i;
      last = z;
    }
    // What is not there lies outside of the picture.
    const double f = focal(s);
    for (U i = 0; i < listed.size(); ++i) {
      if (listed[i]) continue;
      const U row = i % s.rows;
      for (U pose = 0; pose < poses; ++pose)
        for (int c = 0; c < 4; ++c) {
          const Leaves& l = all[i / s.rows * poses + pose];
          double p[3];
          for (int j = 0; j < 3; ++j) p[j] = l.of[row][0][j] + (c & 1 ? l.of[row][1][j] : 0) + (c & 2 ? l.of[row][2][j] : 0);
          const double x = p[0] / p[2] * f + s.width / 2., y = p[1] / p[2] * f + s.height / 2.;
          ASSERT_FALSE(x > 0 && x < s.width && y > 0 && y < s.height) << "row " << row << " is not listed";
        }
    }
  }

  struct Error {
    double mean = 0, worst = 0;  // steps of 255 of what is shown over a grey: the root of the mean square, and the largest
  };
  static Error between(const Shot& s, const Slabs& got, U slices, const std::function<double(U slice, std::size_t pixel, int c)>& other, bool whole) {
    Error e;
    std::size_t n = 0;
    const std::size_t pixels = std::size_t(s.width) * s.height;
    const auto over = [](double& b, const D4& c, int k) { b = b * c[3] + c[k]; };
    for (std::size_t i = 0; i < pixels; ++i)
      for (int k = 0; k < 3; ++k) {
        double mine = 0, theirs = 0;
        for (U slice = 0; slice < slices; ++slice) {
          double b = kBehind;
          if (s.pane > 0) {
            if (!got.low_under.empty()) over(b, got.low_under[i], k);
            over(b, got.under[slice * pixels + i], k);
            b = kThrough * b + kPaneLight;
          }
          if (!got.low.empty()) over(b, got.low[i], k);
          over(b, got.light[slice * pixels + i], k);
          const double t = other(slice, i, k);
          if (!whole) {
            const double d = 255 * (encoded(b) - encoded(t));
            e.mean += d * d, e.worst = std::max(e.worst, std::abs(d)), ++n;
          }
          mine += b / slices, theirs += t / slices;
        }
        if (whole) {
          const double d = 255 * (encoded(mine) - encoded(theirs));
          e.mean += d * d, e.worst = std::max(e.worst, std::abs(d)), ++n;
        }
      }
    e.mean = std::sqrt(e.mean / double(n));
    return e;
  }
  static constexpr double kBehind = .18, kThrough = .5, kPaneLight = .1;

  /// The slabs against the truth, slice by slice and as the mean of them.
  void against_truth(const Shot& s, const Slabs& got, double mean, double worst, double whole, Of what = Of::All) {
    const U slices = got.head.slices;
    std::vector<Image> before(slices), under(slices);
    for (U k = 0; k < slices; ++k) truth(s, k, slices, s.moves ? s.moments : 1, s.moves ? s.places : 6, what, before[k], under[k]);
    const auto of = [&](U slice, std::size_t i, int k) {
      double b = kBehind;
      if (s.pane > 0) b = kThrough * (b * (1 - under[slice][i][3]) + under[slice][i][k]) + kPaneLight;
      return b * (1 - before[slice][i][3]) + before[slice][i][k];
    };
    const Error each = between(s, got, slices, of, false), all = between(s, got, slices, of, true);
    std::printf("%-60s each %.2f, at most %.1f; the mean of the slices %.2f, at most %.1f (steps of 255); %u sharp, %u coarse, %u heavy\n",
                ::testing::UnitTest::GetInstance()->current_test_info()->name(), each.mean, each.worst, all.mean, all.worst, got.found.fine, got.found.coarse, got.found.heavy);
    EXPECT_LE(each.mean, mean);
    EXPECT_LE(each.worst, worst);
    EXPECT_LE(all.mean, whole);
  }

  std::unique_ptr<gpu::Device> dev_;
  decltype(table::build(std::declval<Flock&>())) built_;  // which the tables read from
  std::shared_ptr<const RowTables> tables_;
  U table_ = 0;
};

TEST_F(CrowdOnTheGpu, StillLeavesAreAsTheyLie) {
  Shot s;
  s.moves = false;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_EQ(got.head.slices, 1u);
  against_truth(s, got, 3.5, 60, 3.5);
}

TEST_F(CrowdOnTheGpu, LeavesThatGoAndTurn) {
  Shot s;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_EQ(got.head.slices, 4u);
  EXPECT_GT(got.found.heavy, 0u);
  against_truth(s, got, 4.5, 80, 3.5);
}

TEST_F(CrowdOnTheGpu, SolidThingsHideThem) {
  Shot s;
  s.solid = 7;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  against_truth(s, got, 4.5, 80, 3.5);
}

TEST_F(CrowdOnTheGpu, UnderACameraThatGoes) {
  Shot s;
  s.camera = {.3f, .5f}, s.shift = .1;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  against_truth(s, got, 5, 80, 3.5);
}

TEST_F(CrowdOnTheGpu, APaneParts) {
  Shot s;
  s.pane = 8, s.solid = 10;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  against_truth(s, got, 4.5, 80, 3.5);
}

TEST_F(CrowdOnTheGpu, LargeSoftSlowOnesAreCoarse) {
  Shot s;
  s.picture = puff(), s.large = 4, s.shift = .15, s.spin = .1, s.lean = .05, s.rows = 50, s.from = 6, s.moments = 6, s.places = 2;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_GT(got.found.coarse, 20u);
  against_truth(s, got, 2, 20, 2);
}

TEST_F(CrowdOnTheGpu, OfBothClassesAndAPane) {
  Shot s;
  s.picture = puff(), s.large = 3, s.shift = .3, s.spin = .1, s.lean = .05, s.pane = 9, s.solid = 11, s.rows = 100, s.moments = 6, s.places = 2;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_GT(got.found.coarse, 10u);
  EXPECT_GT(got.found.fine, 10u);
  against_truth(s, got, 2, 20, 2);
}

// Of light: its second slab is what the look asks for beside it, the light times the opacity of what sent it.
TEST_F(CrowdOnTheGpu, OfLightWithItsOpacity) {
  Shot s;
  s.shown = false, s.light = true, s.pane = 8, s.opacity = .6;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_EQ(got.head.holds, abi::kHoldsLight | abi::kHoldsSecond);
  against_truth(s, got, 4.5, 80, 3.5);
  got.light = got.second, got.under = got.under_second;
  against_truth(s, got, 4.5, 80, 3.5, Of::TimesOwn);
}

// Of light and of what is shown as it is, one among the other: each has a slab, and each hides the other.
TEST_F(CrowdOnTheGpu, OfBothKindsOfLight) {
  Shot s;
  s.light = true, s.rows = 90, s.pane = 8;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_EQ(got.head.holds, abi::kHoldsLight | abi::kHoldsShown | abi::kHoldsSecond);
  against_truth(s, got, 5.5, 130, 4, Of::Light);
  got.light = got.second, got.under = got.under_second;
  against_truth(s, got, 5.5, 130, 4, Of::Shown);
}

TEST_F(CrowdOnTheGpu, ManyScreensOfThemByParts) {
  Shot s;
  s.rows = 1500, s.large = .6, s.width = 96, s.height = 64, s.moments = 8;
  Slabs got, one;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  EXPECT_GT(got.found.shut[1][0], 0u) << "it is not in parts";
  against_truth(s, got, 9, 120, 6.5);  // twenty of them one behind another, a few pixels each
  s.everywhere = true;
  ASSERT_NO_FATAL_FAILURE(draw(s, one));
  EXPECT_EQ(one.found.shut[0][0], 0u);
  const std::size_t pixels = std::size_t(s.width) * s.height;
  const Error e = between(s, got, 4, [&](U slice, std::size_t i, int k) { return kBehind * one.light[slice * pixels + i][3] + one.light[slice * pixels + i][k]; }, false);
  std::printf("in parts and whole: %.3f, at most %.3f\n", e.mean, e.worst);
  EXPECT_LE(e.worst, .5);
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
