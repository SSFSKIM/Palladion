// Copies of flat pictures by themselves (crowd.h) on a GPU: the list against the rows' own values, and the slabs against a
// picture worked out in double at many moments and places in each pixel, where every copy lies in its true order.
#include "crowd_flock.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/view3d/solids.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr char kRead[] = "check.crowd", kWords[] = "check.crowd.words", kTiles[] = "check.crowd.tiles", kStands[] = "check.crowd.stands";

/// Its products read back as one picture: the list's two, the slabs one after another, the coarse layer's sums, and what it asks.
struct Layout {
  A head = 0, copies = 0, slabs = 0, slab = 0, low = 0, asks = 0, all = 0;
  U count = 0;
  static Layout of(const Crowd& c, const CrowdPlan& p) {
    Layout l;
    l.copies = (c.head_bytes() + 255) / 256 * 256, l.slabs = l.copies + (c.copy_bytes() + 255) / 256 * 256;
    l.slab = A(p.size[0]) * p.size[1] * 8, l.count = (1 + p.more) * (1 + p.parted);
    l.low = l.slabs + l.count * l.slab, l.asks = l.low + (p.low ? A(p.low_size[0]) * p.low_size[1] * 8 : 0), l.all = l.asks + A(4) * c.head.tiles[0] * c.head.tiles[1];
    return l;
  }
};
struct Asked {
  CrowdPlan plan;
  // What stands there, as engine.solids.tiles and engine.solids have it (solids.h.slang), of all tiles.
  struct Tile { float least, most, farthest; U veiled; float lean; };
  struct Word { U word; float nearest, octaves; };
  struct Pixel { std::uint16_t near[8]; std::uint8_t lean[8][2]; };
  struct Veil { std::uint16_t of[4][2]; };
  std::vector<Tile> tiles;
  std::vector<Word> words;
  std::vector<Pixel> solid;
  std::vector<Veil> veil;
  bool stands = false;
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
    k.inputs = {port("list", Structure::Records), port("slabs", Structure::PerPixel), port("low", Structure::PerPixel), port("asks", Structure::Records)};
    k.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
    ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
    Component c;
    c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
    ASSERT_TRUE(r.add_form({kWords, {c}, ""}, &why)) << why;
  }
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kCrowdListForm}, {crowd_form(false, false), crowd_form(true, false), crowd_form(false, true), crowd_form(true, true)}, {kCrowdLowForm}, {kCrowdAsksForm}}};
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
    if (asked.stands) pass(SlotRef::input(3));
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
    else if (asked.plan.low && pass == 2 + l.count) c.list.copy(c.pass, 0, l.low, l.asks - l.low, 0, asked.plan.low_size[0] * 8);
    else c.list.copy(c.pass, 0, l.asks, l.all - l.asks);
  };
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {kRead}, &why)) << why;
  // What engine.solids and its tiles make of a frame's own things, here as the test has it.
  for (const bool tiles : {true, false}) {
    const char* const id = tiles ? kTiles : kStands;
    NodeKind k;
    k.id = id;
    k.stage = Stage::Data;
    k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
    ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
    Implementation t;
    t.kind = t.id = t.group = id;
    t.classes = {gpu::DeviceClass::VulkanCore};
    t.forms = {tiles ? kSolidTilesForm : kSolidsForm, "", {}};
    const auto parts = [tiles] {
      using Bytes = std::span<const std::byte>;
      return tiles ? std::vector<Bytes>{std::as_bytes(std::span(asked.tiles))} : std::vector<Bytes>{std::as_bytes(std::span(asked.words)), std::as_bytes(std::span(asked.solid)), std::as_bytes(std::span(asked.veil))};
    };
    t.exec.plan = [n = tiles ? 1u : 3u](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      for (U k = 0; k < n; ++k) {
        f.slots.push_back({"stands", gpu::SlotKind::Bytes, gpu::Memory::Stream});
        f.passes.push_back({"stands", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(k), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main, k), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
      }
      return f;
    };
    t.exec.sizes = [parts](const SizeContext&) {
      Sizes s;
      for (const auto& p : parts()) s.slots.push_back(p.size());
      return s;
    };
    t.exec.outputs = [parts, tiles](const SizeContext&) {
      std::vector<A> bytes;
      for (const auto& p : parts()) bytes.push_back(p.size());
      if (tiles) bytes.push_back(16);
      return std::vector<std::vector<A>>{bytes};
    };
    t.exec.cpu = [parts](const CpuContext& c) {
      for (std::size_t k = 0; const auto& p : parts()) std::memcpy(c.stream[k++].data(), p.data(), p.size());
    };
    t.exec.record = [parts](RecordContext& c) { c.list.copy(c.pass, 0, 0, parts()[c.template_index].size()); };
    ASSERT_TRUE(r.add_implementation(t, &why)) << why;
    ASSERT_TRUE(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &why)) << why;
  }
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
            if (s.solid > 0 && px < cx + s.slide * (when - .5) && z > s.solid) continue;
            D4 c = s.picture.read(u, 1 - v);
            for (int j = 0; j < 3; ++j) c[j] *= s.opacity * (lights ? kGives[j] : tint[row][j]);
            c[3] *= s.opacity;
            if (lights) {  // a colour that is stated, on its way into light
              const D3 light = ir::to_light(D3{c[0], c[1], c[2]});
              for (int j = 0; j < 3; ++j) c[j] = light[j];
            }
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

  /// The panel and the pane as engine.solids has them: in the middle of each eighth of the shutter how near the panel is, at one of the pixel's places.
  static void stand(const Shot& s) {
    static constexpr double kPlaces[4] = {.375, .875, .125, .625};
    const U w = s.width, h = s.height;
    const auto [across, down] = solid_tiles(w, h);
    const float solid = s.solid > 0 ? float(1 / s.solid) : 0;
    asked.tiles.assign(across * down, {1e30f, 0, 1e30f, s.pane > 0, 0}), asked.words.clear();
    asked.solid.assign(std::size_t(256) * across * down, {}), asked.veil.assign(asked.solid.size(), {});
    for (U k = 0; k < across * down; ++k) asked.words.push_back({(k + 1) << 2 | 3, std::max(solid, 1e-20f), 0});  // one distance: its code is the last one
    for (U y = 0; y < h; ++y)
      for (U x = 0; x < w; ++x) {
        const U tile = y / 16 * across + x / 16;
        const std::size_t own = std::size_t(tile) * 256 + y % 16 * 16 + x % 16;
        for (U m = 0; m < 8; ++m) {
          const double when = s.moves ? (m + .5) / 8 : .5, px = x + kPlaces[m / 2 % 2 ? 1 + m % 2 : 3 * (m % 2)];
          const float near = px < w / 2. + s.slide * (when - .5) ? solid : 0;
          asked.solid[own].near[m] = near > 0 ? 65535 : 0;
          auto& t = asked.tiles[tile];
          t.least = std::min(t.least, near), t.most = std::max(t.most, near), t.farthest = near > 0 ? near : t.farthest;
        }
        if (s.pane > 0)
          for (auto& of : asked.veil[own].of) of[0] = half_of(float(1 / s.pane)), of[1] = half_of(float(kThrough));
      }
  }
  static std::uint16_t half_of(float v) { return std::bit_cast<std::uint16_t>(_Float16(v)); }
  /// Of every place on a copy at which it is neither before all that is in a tile nor behind it, that tile's pixels are asked for; and of the others a part.
  void check_asks(const Shot& s, const U* asks) const {
    const auto [across, down] = solid_tiles(s.width, s.height);
    std::vector<U> need(across * down);
    const double f = focal(s), cx = s.width / 2., cy = s.height / 2.;
    const U draws = U(s.shown) + s.light;
    for (U t = 0; t < (s.moves ? 41 : 1); ++t)
      for (U draw = 0; draw < draws; ++draw)
        for (const auto& [o, a, b] : leaves(s, s.moves ? t / 40. : .5, draw).of)
          for (int c = 0; c < 21 * 21; ++c) {
            double p[3];
            for (int j = 0; j < 3; ++j) p[j] = o[j] + a[j] * (c % 21) / 20 + b[j] * (c / 21) / 20;
            const double x = p[0] / p[2] * f + cx, y = p[1] / p[2] * f + cy;
            if (!(p[2] > .1 && x > 0 && x < s.width && y > 0 && y < s.height)) continue;
            const U tile = U(y / 16) * across + U(x / 16);
            const auto& is = asked.tiles[tile];
            if (1 / p[2] < is.least) continue;
            need[tile] |= (1 / p[2] <= is.most ? 1 : 0) | (is.veiled ? 2 : 0);
          }
    U n = 0, all = 0;
    for (U k = 0; k < need.size(); ++k) {
      ASSERT_EQ(need[k] & ~asks[k], 0u) << "tile " << k % across << ", " << k / across << " asks " << asks[k] << " and needs " << need[k];
      ASSERT_LT(asks[k], 4u);
      n += need[k] != 0, all += asks[k] != 0;
    }
    std::printf("[asks] %u of %zu tiles, and %u are needed\n", all, need.size(), n);
    EXPECT_LE(all, n + need.size() / 3);  // by a rectangle round each copy's way, a little past it
  }

  // ---- the shot drawn
  void draw(const Shot& s, Slabs& out) {
    Meshes meshes;
    flocked_.emplace(s, meshes);
    ASSERT_TRUE(flocked_->tables);
    tables_ = flocked_->tables, table_ = flocked_->table;
    const auto ask = flocked_->ask, kept = flocked_->kept;
    const U steps = s.moves ? s.steps : 1;
    std::vector<float> when;
    for (U k = 0; k < steps; ++k) when.push_back(float((k + .5) / steps));

    scene::DescriptionBuilder db;
    scene::View v;
    v.frame_size = {16, 16.f * float(s.height) / float(s.width)};
    v.exposure_ev100 = -std::log2(1.2f);  // light as it is
    for (U k = 0; k < steps; ++k) {
      const float go = s.moves ? when[k] - .5f : 0;
      v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -s.camera[0] * go, 0, s.camera[1] * go, 1}, S::Projection::Perspective, kFov, 0, .1f, 100.f});
    }
    db.view(v);
    for (scene::Draw3& d : flocked_->draws(s, when)) db.draw3(std::move(d));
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
    std::string why;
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
    const CrowdView over{.step = steps / 2};
    auto crowd = std::make_shared<Crowd>(*Crowd::of(producers.view, over));
    if (s.everywhere) crowd->head.dense = 1e9f;
    producers.crowd = crowd;
    auto residents = std::make_shared<rows::Residents>(crowd->works, nullptr);
    residents->found(store.request(residents->requests()), 0);
    producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{package, crowd->works, residents});
    f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
    asked.plan = CrowdPlan::of(*desc, s.width, s.height, s.pane > 0);
    asked.stands = s.solid > 0 || s.pane > 0;
    GraphBuilder b(*reg);
    std::optional<CrowdBehind> behind;
    std::vector<Input> asks;
    if (asked.stands) {
      stand(s);
      behind = {b.add(kTiles, {}, {}), b.add(kStands, {}, {})};
      asks.push_back(Input::of(add_crowd_asks(b, *desc, over, behind->tiles)));
    }
    const CrowdNodes nodes = add_crowd(b, *desc, s.width, s.height, over, behind, s.pane > 0);
    b.picture(b.add(kRead, {}, {{Input::of(nodes.list)}, {Input::of(nodes.crowd)}, nodes.low ? std::vector{Input::of(*nodes.low)} : std::vector<Input>{}, std::move(asks)}));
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
    if (asked.stands) check_asks(s, reinterpret_cast<const U*>(bytes.data() + l.asks));
    check_list(s, *crowd, reinterpret_cast<const float*>(bytes.data() + l.copies), out);
  }

  /// Every copy that the frame shows is in the list, whole or by the squares that it can be seen in, each once, in its order, and where it is.
  void check_list(const Shot& s, const Crowd& crowd, const float* words, const Slabs& out) const {
    const U poses = crowd.head.poses, n = out.found.fine + out.found.coarse, draws = U(crowd.draws.size());
    ASSERT_LE(n, crowd.records());
    std::vector<Leaves> all;  // each draw's
    for (U draw = 0; draw < draws; ++draw)
      for (U p = 0; p < poses; ++p) all.push_back(leaves(s, poses == 1 ? .5 : double(p) / (poses - 1), draw));
    U grid = 0;
    while (grid < abi::kCrowdGrids && out.found.cells[grid] > crowd.head.room) ++grid;
    const double f = focal(s), cx = s.width / 2., cy = s.height / 2.;
    std::vector<std::map<std::pair<U, U>, U>> listed(s.rows * draws);  // by squares; of a whole one, one far off
    std::vector<U> rows(n), of_rank(out.found.seen, ~0u), rank_of(listed.size(), ~0u);  // which row each is, by its place; and what the list calls it
    constexpr std::pair<U, U> kWhole{1u << 20, 0};
    U pieces = 0;
    double last = 1e30;
    for (U i = 0; i < n; ++i) {
      const float* at = words + std::size_t(i) * crowd.stride();
      U draw, rank, cell, row = 0;
      std::memcpy(&draw, at + 9 * poses + 4, 4), std::memcpy(&rank, at + 9 * poses + 5, 4), std::memcpy(&cell, at + 9 * poses + 6, 4);
      draw &= 0x7FFFFFFF;
      ASSERT_LT(draw, draws);
      for (double least = 1e30, far; const U r : std::views::iota(0u, s.rows)) {
        const auto& [o, a, b] = all[draw * poses].of[r];
        far = 0;
        for (int j = 0; j < 3; ++j) far += std::abs(at[j] - o[j] - a[j]) + std::abs(at[3 + j] - b[j]);
        if (far < least) least = far, row = r;
      }
      rows[i] = row;
      ASSERT_LT(rank, out.found.seen);  // each copy that is seen has one number, whichever piece it is
      if (of_rank[rank] == ~0u) of_rank[rank] = draw * s.rows + row;
      if (rank_of[draw * s.rows + row] == ~0u) rank_of[draw * s.rows + row] = rank;
      ASSERT_EQ(of_rank[rank], draw * s.rows + row);
      ASSERT_EQ(rank_of[draw * s.rows + row], rank);
      const std::pair<U, U> square = cell ? std::pair{(cell - 1) & 0x7FFF, (cell - 1) >> 15} : kWhole;
      ASSERT_EQ(listed[draw * s.rows + row][square]++, 0u) << row;
      for (U p = 0; p < poses; ++p)
        for (int part = 0; part < 3; ++part)
          for (int j = 0; j < 3; ++j) {  // a pose lies beyond the rows' first and last steps
            const auto& [o, a, b] = all[draw * poses + p].of[row];  // the list begins at the corner that only one of the two triangles has
            ASSERT_NEAR(at[9 * p + 3 * part + j], part == 0 ? o[j] + a[j] : part == 1 ? b[j] : -a[j], 3e-3 * s.large + 2e-5 * s.to) << "row " << row << " pose " << p << " part " << part << " of " << j;
          }
      // A whole one's order is its middle's, a piece's that of its plane in the middle of its square: one over the distance, less where farther.
      const auto& m = all[draw * poses + poses / 2].of[row];
      const double middle = m[0][2] + .5 * (m[1][2] + m[2][2]);
      double w = 1 / middle;
      const bool coarse = i >= out.found.fine;
      if (i == out.found.fine) last = 1e30;
      const double side = (coarse ? 16 : 8) << grid;
      if (cell) {
        ++pieces;
        const D3 u = m[1], v = m[2], q{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const double x = (side * (square.first + .5) - cx) / f, y = (side * (square.second + .5) - cy) / f, by = q[0] * m[0][0] + q[1] * m[0][1] + q[2] * m[0][2];
        w = (q[0] * x + q[1] * y + q[2]) / by;
        // Seen from its edge a plane runs off so fast that what it says depends on the last digits.
        if (std::abs(by) < 2e-2 * std::sqrt((q[0] * q[0] + q[1] * q[1] + q[2] * q[2]) * (m[0][0] * m[0][0] + m[0][1] * m[0][1] + m[0][2] * m[0][2]))) continue;
      }
      ASSERT_LE(w, last + 2e-3 * (std::abs(last) + 1 / middle)) << i;
      last = w;
    }
    EXPECT_EQ(pieces, out.found.pieces);
    // What is not there lies outside of the picture, all of it or in that square: asked at places all over a copy.
    const auto cut = [&](U i) { return !listed[i].empty() && !listed[i].contains(kWhole); };
    for (U i = 0; i < listed.size(); ++i) {
      if (listed[i].contains(kWhole)) {
        ASSERT_EQ(listed[i].size(), 1u) << "row " << i % s.rows << " is there whole and in pieces";
        continue;
      }
      const U row = i % s.rows;
      const double side = [&] {  // the coarse ones' squares are twice as wide
        for (U k = out.found.fine; cut(i) && k < n; ++k) {
          const float* at = words + std::size_t(k) * crowd.stride();
          U draw;
          std::memcpy(&draw, at + 9 * poses + 4, 4);
          if ((draw & 0x7FFFFFFF) == i / s.rows && rows[k] == row) return 16 << grid;
        }
        return 8 << grid;
      }();
      for (U pose = 0; pose < poses; ++pose)
        for (int c = 0; c < 13 * 13; ++c) {
          const auto& [o, a, b] = all[i / s.rows * poses + pose].of[row];
          double p[3];
          for (int j = 0; j < 3; ++j) p[j] = o[j] + a[j] * (c % 13) / 12 + b[j] * (c / 13) / 12;
          const double x = p[0] / p[2] * f + cx, y = p[1] / p[2] * f + cy;
          if (!(x > 0 && x < s.width && y > 0 && y < s.height)) continue;
          ASSERT_TRUE(cut(i) && listed[i].contains({U(x / side), U(y / side)})) << "row " << row << " is not listed at " << x << ", " << y;
        }
    }
    std::printf("%u copies whole, %u pieces on grid %u\n", n - pieces, pieces, grid);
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
  std::optional<Flocked> flocked_;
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
  s.moves = false, s.solid = 7;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  against_truth(s, got, 3.5, 60, 3.5);
}

TEST_F(CrowdOnTheGpu, ASolidThingThatGoesHidesThem) {
  Shot s;
  s.solid = 7, s.slide = 16;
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

TEST_F(CrowdOnTheGpu, AStillPaneParts) {
  Shot s;
  s.moves = false, s.pane = 8;
  Slabs got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  against_truth(s, got, 3.5, 60, 3.5);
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
