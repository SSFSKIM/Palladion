// A node that draws two views of a frame and keeps what glass_step.h says of their glass, for its tests: an opaque raster
// each, the glass's passes, and a kernel that writes the products down. Beside it, what they should be, from the draws'
// matrices alone.
#pragma once
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/glass_step.h"
#include "palladion/render/view3d/view.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"
#include "scratch.h"
#include "store.h"

namespace palladion::render::view3d::glass_test {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using raster_step::Target;
constexpr U kViews = 2, kWords = 10;

/// The frame, the margin of its views and how much larger than a view its textures are.
struct Extent {
  U width = 256, height = 144, margin = 32, room = 40;
  Target target() const { return {width + 2 * margin + room, height + 2 * margin + room / 2, margin}; }
  U across() const { return width + 2 * margin; }
  U down() const { return height + 2 * margin; }
  A bytes() const { return A(kViews) * across() * down() * kWords * 4; }
};

struct Push {
  A words;
  U width, height, linear, pad;
  A light, display, draw, near;
};
static_assert(sizeof(Push) == check::push::control::gGlass::size);

inline std::shared_ptr<const RegistrySnapshot> registry(const Extent& x) {
  Registry r;
  std::string why;
  const auto require = [&](bool ok) { EXPECT_TRUE(ok) << why; };
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  exprnodes::ensure_streams_form(r);
  Component words;
  words.name = "words";
  words.kind = gpu::SlotKind::Bytes;
  words.record_bytes = 4;
  require(r.add_form({"check.glass", {words}, "exact"}, &why));
  words.memory = gpu::Memory::Readback;
  require(r.add_form({"check.glass.read", {words}, "exact"}, &why));

  NodeKind k;
  k.id = "check.glass";
  k.stage = r.kind("engine.composite")->stage;
  k.conversion = r.kind("engine.composite")->conversion;
  k.inputs = {r.kind("engine.view3d")->inputs.at(0)};
  k.params = r.kind("engine.view3d")->params;
  k.output = r.kind("engine.composite")->output;
  require(r.add_kind(std::move(k), &why));

  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) {
    // Each view's own slots, then the raster's, one for both, the glass's shared ones and the views' own.
    constexpr U kRaster = 2 * kViews, kShared = kRaster + 2, kFirst = kShared + glass_step::kShared;
    const auto slots = [=](U v) { return glass_step::Slots{2 * v, 2 * v + 1, kRaster, kRaster + 1, kShared, kFirst + v * glass_step::kOwn}; };
    const std::array views{slots(0), slots(1)};
    constexpr U kPerView = 2 + glass_step::kPasses;  // the raster, the glass, the kernel
    const auto linear = [](const void* frame) { return glass_step::display(frame); };
    Implementation i;
    i.kind = "check.glass";
    i.id = cls == gpu::DeviceClass::AppleTile ? "check.glass.metal" : "check.glass.vulkan";
    i.classes = {cls};
    i.needs = glass_step::needs();
    i.forms = {"check.glass", "", {std::vector<std::string>{exprnodes::kForm}}};
    const auto raster = raster_step::coded_pipeline("check.view");
    i.exec.modules = glass_step::modules(cls);
    i.exec.modules.push_back(raster.module);
    i.exec.modules.push_back(check::control());
    i.exec.pipelines = {raster, gpu::ComputePipelineDesc{check::control(), "csGlass", "check.glass"}};
    for (auto& p : glass_step::pipelines(cls)) i.exec.pipelines.push_back(std::move(p));
    i.exec.plan = [=](std::span<const NodeShape> nodes, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      const auto own = raster_step::slots();
      for (U v = 0; v < kViews; ++v) f.slots.insert(f.slots.end(), {own[0], own[1]});
      f.slots.insert(f.slots.end(), {own[raster_step::kColor], own[raster_step::kDepth]});
      f.slots.back().usage |= gpu::kTexSampled;
      for (auto& s : glass_step::shared_slots()) f.slots.push_back(s);
      for (U v = 0; v < kViews; ++v)
        for (auto& s : glass_step::own_slots(cls)) f.slots.push_back(s);
      for (U v = 0; v < kViews; ++v) {
        auto draw = raster_step::pass(cls, nodes.front());
        const U to[] = {views[v].step, views[v].records, views[v].color, views[v].depth};
        for (auto& use : draw.uses)
          if (use.slot.space == SlotRef::Space::Own) use.slot.index = to[use.slot.index];
        f.passes.push_back(std::move(draw));
        for (auto& p : glass_step::passes(cls, nodes.front(), views[v])) f.passes.push_back(std::move(p));
        PassTemplate p;
        p.name = "check.words";
        p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(1'000'000)}}};
        for (U s : {glass_step::Light, glass_step::Display, glass_step::Draw, glass_step::Near})
          p.uses.push_back({SlotRef::own(views[v].own + s), gpu::Access::Read, gpu::kStageCompute});
        p.uses.push_back({SlotRef::output(), v ? gpu::Access::ReadWrite : gpu::Access::Write, gpu::kStageCompute});
        f.passes.push_back(std::move(p));
      }
      f.judged = {glass_step::judged(views)};
      f.capacities = glass_step::capacities();
      return f;
    };
    i.exec.outputs = [=](const SizeContext&) { return std::vector<std::vector<A>>{{x.bytes()}, {0}}; };
    i.exec.sizes = [=](const SizeContext& c) {
      Sizes s;
      s.slots.assign(c.fragment.slots.size(), 0);
      s.extents.assign(s.slots.size(), {0, 0});
      const Target t = x.target();
      for (const auto& v : views) {
        s.slots[v.step] = sizeof(StepUniforms);
        s.slots[v.records] = regions::FrameContext::from(c.frame).producers.view->view3d.record_count * sizeof(DrawRecord);
        s.extents[v.color] = s.extents[v.depth] = {t.width, t.height};
      }
      s.counts = raster_step::counts(c.frame, x.across(), x.down());
      glass_step::sizes(c, cls, views, t, 0, s);
      return s;
    };
    i.exec.cpu = [=](const CpuContext& c) {
      for (U v = 0; v < kViews; ++v) raster_step::upload(c.frame, v, x.target(), c.stream[views[v].step], c.stream[views[v].records]);
      glass_step::upload(c, views[0]);
    };
    i.exec.judge = [=](U, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      glass_step::judge(j, cls, 0, words);
      return j;
    };
    i.exec.record = [=](RecordContext& c) {
      const U v = c.template_index / kPerView, pass = c.template_index % kPerView;
      if (!pass) return raster_step::record(c, c.pipelines[0], v, x.target());
      if (pass <= glass_step::kPasses) return glass_step::record(c, pass - 1, 2, v, x.target(), views[v]);
      auto* e = c.open();
      if (!e) return;
      const auto tex = [&](U n) { return e->handle(c.uses[n][0]); };
      const Push p{e->address(c.uses[4][0]) + v * x.bytes() / kViews, x.across(), x.down(), linear(c.frame), 0, tex(0), tex(1), tex(2), tex(3)};
      e->dispatch(c.pipelines[1], &p, sizeof p, (x.across() + 7) / 8, (x.down() + 7) / 8);
      e->end();
    };
    require(r.add_implementation(std::move(i), &why));
    require(r.prefer("check.glass", cls, {cls == gpu::DeviceClass::AppleTile ? "check.glass.metal" : "check.glass.vulkan"}, &why));
  }

  Implementation out;
  out.kind = output_kind_id(OutputKind::Rgba8);
  out.id = "check.read";
  out.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  out.forms = {"check.glass.read", "", {{"check.glass"}}};
  out.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes.push_back({"check.read", gpu::PassKind::Copy, 0, Axis::None,
                        {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}}, {}, {}});
    return f;
  };
  out.exec.outputs = [=](const SizeContext&) { return std::vector<std::vector<A>>{{x.bytes()}}; };
  out.exec.record = [=](RecordContext& c) { c.list.copy(c.pass, 0, 0, x.bytes()); };
  require(r.add_implementation(out, &why));
  for (const auto cls : out.classes) require(r.prefer(out.kind, cls, {out.id}, &why));
  auto snapshot = r.freeze(&why);
  EXPECT_TRUE(snapshot) << why;
  return snapshot;
}

/// A square of side 2 about its origin, facing along z, and the resources of a frame that has it.
struct Sheets {
  std::vector<std::uint8_t> bytes;
  ir::Hash mesh;
  Sheets() {
    const std::vector<double> p{-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0};
    const std::vector<U> at{0, 1, 2, 0, 2, 3};
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, nullptr, nullptr, &at));
    bytes.assign(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
    mesh = ir::blake3(bytes);
  }
  std::span<const std::uint8_t> operator()(const ir::Hash& h) const {
    if (h != mesh) throw std::out_of_range("no such resource");
    return bytes;
  }
};

/// Where a pixel's words are in a frame's.
struct Pixel {
  std::array<float, 4> light, display;
  U draw;
  float near;
};
inline Pixel at(const Extent& x, const std::vector<std::uint8_t>& words, U view, U px, U py) {
  Pixel p;
  static_assert(sizeof p == kWords * 4);
  std::memcpy(&p, words.data() + sizeof p * (A(view) * x.across() * x.down() + A(py) * x.across() + px), sizeof p);
  return p;
}

/// A shot, prepared for a device's registry.
struct Prepared {
  std::shared_ptr<const scene::FrameDescription> desc;
  std::shared_ptr<const schema::PresetSettingsT> settings;
  std::optional<ResolvedPreset> preset;
  std::shared_ptr<const FrameData> data;
};
inline void prepare_shot(gpu::Device& d, const RegistrySnapshot& reg, const std::shared_ptr<const scene::FrameDescription>& desc,
                         const Sheets& sheets, TestStore& store, const Extent& x, Prepared& out, A dispatch_ns = 0) {
  auto p = builtin_preset("preview", reg);
  ASSERT_TRUE(p);
  p->settings->output_width = x.width;
  p->settings->output_height = x.height;
  p->settings->shutter_steps = kViews;
  p->settings->samples_3d = 4;
  if (dispatch_ns) {
    std::erase_if(p->tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "dispatch_ns";
    t->value = dispatch_ns;
    p->tuning->entries.push_back(std::move(t));
  }
  std::string why;
  out.preset = resolve_preset(*p, reg, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(out.preset) << why;
  out.settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
  out.desc = desc;
  out.data = std::make_shared<const FrameData>(desc, *out.settings, std::cref(sheets), store);
}

/// Draws the frame, again as long as a pool overflows. `attempts`: how often; `first`: the nodes it opens with, 0 for its own.
inline void draw(gpu::Device& d, gpu::trace::TraceDevice* trace, const Extent& x, const std::shared_ptr<const RegistrySnapshot>& reg,
                 const Prepared& shot, const Sheets& sheets, A first, std::vector<std::uint8_t>& out, U& attempts) {
  std::string why;
  GraphBuilder b(*reg);
  const NodeRef glass = b.add("check.glass", {Value::of(shot.desc->view->hash), Value::of(shot.desc->scene3->hash), Value::u32(0)}, {{}});
  b.picture(glass);
  b.root(RootKind::Output, b.add(output_kind_id(OutputKind::Rgba8), {}, {{Input::of(glass)}}));
  const auto built = b.build();
  ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
  const auto canon = canonical(*built.graph);
  const auto lowered = lower(canon.shape, *shot.preset, *reg);
  ASSERT_TRUE(lowered.plan) << lowered.error;
  const auto pipelines = Pipelines::warm(*reg, d, nullptr, &why);
  ASSERT_TRUE(pipelines) << why;
  regions::Producers producers;
  producers.view = shot.data;
  const regions::FrameContext context(shot.desc, *shot.settings, std::cref(sheets), producers);
  LocalCapacityTable capacities;
  if (first)
    capacities.learn({"check.glass", d.deviceClass() == gpu::DeviceClass::AppleTile ? "check.glass.metal" : "check.glass.vulkan", "nodes", shot.preset->key}, first);
  for (attempts = 1;; ++attempts) {
    ASSERT_LE(attempts, 6u);
    LocalResolver resolver(d, d.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = lowered.plan.get();
    ctx.registry = reg;
    ctx.preset = &*shot.preset;
    ctx.resolver = &resolver;
    ctx.capacities = &capacities;
    ctx.pipelines = pipelines;
    ctx.device = &d;
    ctx.frame = context.context();
    ctx.count_dispatches = true;
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    const Unit& unit = inst.instance->units.front();
    ASSERT_EQ(unit.judged.size(), 1u);
    auto a = testing::serial_admit(d, unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
    bool again = false;
    {
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_TRUE(record(*inst.instance, 0, *rec, d, ctx, &why)) << why;
      rec->onSegment([&](gpu::SegmentEvent& event) {
        if (trace) return;
        if (event.segment() == unit.judged.front().segment) {
          const auto verdict = judge(*inst.instance, 0, event.segment(), *rec);
          EXPECT_FALSE(verdict.reject);
          again = verdict.retry;
          for (const auto& [i, n] : std::span(verdict.demands).first(verdict.count)) capacities.learn(inst.instance->capacities.at(i), n);
        }
        for (U i = 0; i < unit.slots.size(); ++i) {
          if (unit.graph.slots[i].memory != gpu::Memory::Readback || unit.slots[i].role != SlotSite::Role::Product) continue;
          const auto bytes = rec->readback(i);
          if (bytes.size() == x.bytes()) out.assign(reinterpret_cast<const std::uint8_t*>(bytes.data()), reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
        }
      });
      std::vector<gpu::SegmentRef> segments;
      for (U s = 0; s < unit.graph.segments.size(); ++s) segments.push_back({rec, s});
      const auto serial = d.submit(segments);
      ASSERT_NE(serial, 0u) << rec->refusal();
      if (trace) trace->completeAll();
      const auto done = d.wait(serial);
      ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
    }
    a.frame->release();
    d.reclaim();
    ASSERT_EQ(d.errorCount(), 0u);
    if (!again) return;
  }
}

/// A frame of sheets, and of cards that each hold one filled square of the same side, at two steps with a camera each.
struct Shot {
  struct Sheet {
    float x, y, z, wide, high, turn;  // turned about its own vertical
    scene::Vec4 colour;
    bool display = false, opaque = false;
  };
  std::vector<Sheet> sheets, cards;
};
constexpr float kNear = 1, kFar = 40;

inline scene::Mat4 model_of(const Shot::Sheet& s) {
  const float c = std::cos(s.turn), n = std::sin(s.turn);
  return {{s.wide * c, 0, -s.wide * n, 0, 0, s.high, 0, 0, n, 0, c, 0, s.x, s.y, s.z, 1}};
}

inline std::shared_ptr<const scene::FrameDescription> describe(const Sheets& sheets, const Shot& shot, const Extent& x) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.2f, .3f, .4f};
  v.frame_size = {8.f * float(x.width) / float(x.height), 8.f};
  for (U k = 0; k < kViews; ++k)
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -.23f * float(k), .11f * float(k), -12, 1}, schema::Projection::Perspective, .7f, 0, kNear, kFar});
  b.view(v);
  for (const auto& s : shot.sheets) {
    scene::Draw3 d;
    d.mesh = sheets.mesh;
    d.model = {model_of(s)};
    d.domain = s.display ? schema::RadiometricDomain::DisplayReferred : schema::RadiometricDomain::SceneReferred;
    d.material = {s.display ? s.colour : scene::Vec4{0, 0, 0, s.colour[3]}, 0, .5f, s.display ? scene::Vec3{} : scene::Vec3{s.colour[0], s.colour[1], s.colour[2]}};
    d.double_sided = true;
    d.translucent = !s.opaque;
    d.entity = 1;
    b.draw3(d);
  }
  for (const auto& s : shot.cards) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0};
    d.color = s.colour;
    d.opacity = 1;
    b.card({model_of(s)}, schema::RadiometricDomain::DisplayReferred, {d}, 7);
  }
  b.overlay_step({});
  return b.finish();
}

/// What a pixel of a view shows of the shot's glass, from the matrices of the frame as it is prepared; none where rounding
/// could decide a sample: at a sheet's edge, or where two surfaces are as near as each other.
struct Expected {
  std::array<double, 4> light{}, display{};
  U draw = 0;
  double near = 0;
  U layers = 0;
};
class Oracle {
  struct Plane {
    double inverse[3][3];  // from (x, y, 1) of the view's clip space to the sheet's own homogeneous place
    double z[3];           // clip z over the sheet's place
    double colour[4];
    bool display, opaque, card;
    U draw;
    double lo[2], hi[2];  // px, with three more on each side
  };
  const Extent& x_;
  std::vector<Plane> planes_;

 public:
  Oracle(const Extent& x, const Shot& shot, const PreparedView& v, U step) : x_(x) {
    const auto add = [&](U draw, const Shot::Sheet& s, bool card) {
      const DrawRecord& r = v.records[std::size_t(step) * v.record_count + draw];
      Plane p{};
      double m[3][3];
      const int rows[] = {0, 1, 3}, columns[] = {0, 1, 3};
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i][j] = r.mvp[columns[j] * 4 + rows[i]];
      for (int j = 0; j < 3; ++j) p.z[j] = r.mvp[columns[j] * 4 + 2];
      const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                         m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
          const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
          p.inverse[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c]) / det;
        }
      p.lo[0] = p.lo[1] = 1e9, p.hi[0] = p.hi[1] = -1e9;
      for (int corner = 0; corner < 4; ++corner) {
        const double u = corner & 1 ? 1 : -1, w = corner & 2 ? 1 : -1;
        double c[3];
        for (int i = 0; i < 3; ++i) c[i] = m[i][0] * u + m[i][1] * w + m[i][2];
        const double at[] = {(c[0] / c[2] * .5 + .5) * x.width + x.margin, (.5 - c[1] / c[2] * .5) * x.height + x.margin};
        for (int a = 0; a < 2; ++a) p.lo[a] = std::min(p.lo[a], at[a] - 3), p.hi[a] = std::max(p.hi[a], at[a] + 3);
      }
      p.colour[3] = s.colour[3];
      for (int k = 0; k < 3; ++k) p.colour[k] = s.colour[3] * (card ? (s.colour[k] <= .04045 ? s.colour[k] / 12.92 : std::pow((s.colour[k] + .055) / 1.055, 2.4)) : s.display ? r.base[k] : r.emission[k]);
      p.display = card || s.display, p.opaque = s.opaque, p.card = card, p.draw = draw;
      planes_.push_back(p);
    };
    for (U i = 0; i < shot.sheets.size(); ++i) add(i, shot.sheets[i], false);
    for (U i = 0; i < shot.cards.size(); ++i) add(U(shot.sheets.size()) + i, shot.cards[i], true);
  }

  std::optional<Expected> operator()(U px, U py) const {
    constexpr double places[4][2] = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};
    Expected out;
    struct Hit {
      double z;
      const Plane* plane;
    };
    std::vector<const Plane*> near;
    for (const Plane& p : planes_)
      if (px + 1 > p.lo[0] && px < p.hi[0] && py + 1 > p.lo[1] && py < p.hi[1]) near.push_back(&p);
    for (const auto& place : places) {
      const double sx = ((px + place[0] - x_.margin) / x_.width) * 2 - 1, sy = 1 - ((py + place[1] - x_.margin) / x_.height) * 2;
      std::vector<Hit> hits;
      for (const Plane* p : near) {
        double q[3];
        for (int i = 0; i < 3; ++i) q[i] = p->inverse[i][0] * sx + p->inverse[i][1] * sy + p->inverse[i][2];
        const double u = q[0] / q[2], w = q[1] / q[2], edge = std::max(std::abs(u), std::abs(w)) - 1;
        // A card's edge is antialiased over a pixel's footprint; a sheet's is where the rasterizer puts it, whose places
        // are 256ths of a px.
        const double unit = (p->card ? 6 : .03) / std::max(1., std::min(p->hi[0] - p->lo[0], p->hi[1] - p->lo[1]) - 6);
        if (std::abs(edge) < unit) return std::nullopt;
        if (edge < 0) hits.push_back({p->z[0] * q[0] + p->z[1] * q[1] + p->z[2] * q[2], p});
      }
      std::ranges::sort(hits, [](const Hit& a, const Hit& b) { return a.z != b.z ? a.z > b.z : a.plane->draw > b.plane->draw; });
      double through = 1;
      bool first = true;
      for (std::size_t i = 0; i < hits.size(); ++i) {
        if (i + 1 < hits.size() && hits[i].z != hits[i + 1].z && hits[i].z - hits[i + 1].z < 2e-6) return std::nullopt;
        const Plane& p = *hits[i].plane;
        if (p.opaque) break;
        auto& to = p.display ? out.display : out.light;
        for (int k = 0; k < 3; ++k) to[k] += through * p.colour[k] / 4;
        if (!p.display) out.display[3] += through * p.colour[3] / 4;
        through *= 1 - p.colour[3];
        if (first && (!out.draw || hits[i].z > out.near || (hits[i].z == out.near && p.draw + 1 > out.draw))) out.draw = p.draw + 1, out.near = hits[i].z;
        first = false;
        ++out.layers;
      }
      out.light[3] += (1 - through) / 4;
    }
    return out;
  }
};

}  // namespace palladion::render::view3d::glass_test
