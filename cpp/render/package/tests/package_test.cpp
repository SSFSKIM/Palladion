// A package's shaders in a frame (C12 N6, M3): a scene's build compiles them, the engine opens them from the package, and
// each picture they draw is what the checker's own reading of the same code gives on the same picture before it
// (cpp/shaderc's Runner), on whichever device runs this.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/key.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/package/node.h"
#include "palladion/render/package/package.h"
#include "palladion/render/pictures/pictures.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/shaders.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaderc/spirv.h"
#include "scene_build.h"
#include "store.h"

namespace palladion::render::package {
namespace {

namespace S = schema;
namespace et = eval::test;
namespace sc = shaderc;
namespace tk = gpu::testkit;
using namespace graph;
using P = S::PropertyId;
using At = S::ShaderPoint;
using U = std::uint32_t;
using Pixel = std::array<float, 4>;
using Picture = std::vector<Pixel>;
using Call = std::shared_ptr<const scene::ShaderCall>;

constexpr U kWide = 96, kHigh = 54;
constexpr double kFrameHeight = 8;

// Backdrop draws over the frame, so that what follows has a picture to change.
const std::string kLook = R"(import palladion.shader;
struct Backdrop : IFrameEffect {
    struct Params { float grain; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float r = random(seed, 0, int3(at.pixel / 3, 0));
        return float4(r * p.grain, at.position.x * 0.125 + 0.5, at.position.y * at.position.y * 0.25 + c.b, 1.0);
    }
};
struct Paper : IDataTexel {
    struct Params { int cells; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return random(seed, 0, int3(int2(xy) / p.cells, 0)) * float2(1.0, 0.5); }
};
struct Marks : IDataTexel {
    struct Params { Tex2D under; uint most; };
    typealias Texel = uint;
    static uint eval(Params p, uint2 xy, uint2 extent, uint seed) { return min(uint(p.under.Load(int3(int2(xy), 0)).x * 1000.0), p.most) + xy.y * extent.x; }
};
struct Grade : IFrameEffect {
    struct Params { [Range(0.0, 1.0)] float amount; [Color] float3 ink; Tex2D paper; Tex2DUint marks; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const int2 q = at.pixel & int2(15, 7);
        const float2 t = p.paper.Load(int3(q, 0)).xy;
        return float4(lerp(c.rgb, p.ink * t.x + t.y, p.amount), float(p.marks.Load(int3(q, 0)) & 7u) * 0.125);
    }
};
struct Photo : IFrameEffect {
    struct Params { [Color] Tex2D photo; Sampler smp; float level; Tex2D plain; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float4 a = p.photo.SampleLevel(p.smp, at.position * 0.37, p.level);
        return float4(a.rgb * a.a + 0.25 * c.rgb, p.plain.Load(int3(at.pixel % 5, 0)).g);
    }
};
struct Smear : IFrameFilter {
    struct Params { float radius; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const int n = min(int(p.radius / at.step), 64);
        float4 s = 0.0;
        for (int k = -n; k <= n; ++k) s += frame.load(int2(k, 0));
        return s / float(2 * n + 1);
    }
};
struct Many : IFrameEffect {
    struct Params { float4 weight[6]; Tex2D paper; Sampler smp; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float2 q = (float2(at.pixel & int2(15, 7)) + 0.5) / float2(16.0, 8.0);
        return float4(c.rgb * p.weight[uint(at.pixel.x) % 6u].wzy + p.paper.SampleLevel(p.smp, q, 0.0).xyx, c.a);
    }
};
)";
constexpr double kInk[3] = {0.8, 0.3, 0.1};

// Shaders of several passes. Flood finds each pixel's nearest bright one, by halved steps from the picture's longer side;
// Glow goes down to a small picture and up again; Grow is a pattern that grows for `steps`; GrowStep is one step of it as
// a shader of its own; Life has whole numbers. Laid shows them.
const std::string kPasses = R"(import palladion.shader;
struct Backdrop : IFrameEffect {
    struct Params { float grain; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        return float4(random(seed, 0, int3(at.pixel / 3, 0)) * p.grain, at.uv, 1.0);
    }
};
struct Flood : IFramePasses {
    struct Params { float above; };
    static int passes(Params p, int2 extent, float step) { return firstbithigh(uint(max(extent.x, extent.y) - 1)) + 2; }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float none = 60000.0;
        if (pass.first) return frame.load(at.pixel).r > p.above ? float4(0.0, 0.0, 0.0, 1.0) : float4(none, 0.0, 0.0, 1.0);
        const int by = 1 << (pass.count - 1 - pass.index);
        float2 best = float2(none, 0.0);
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                const int2 d = int2(x, y) * by;
                if (any(at.pixel + d < 0) || any(at.pixel + d >= at.extent)) continue;
                const float2 to = before.load(at.pixel + d).xy;
                if (to.x < none && dot(to + float2(d), to + float2(d)) < dot(best, best)) best = to + float2(d);
            }
        return pass.last ? float4(length(best) * at.step, frame.load(at.pixel).gb, 1.0) : float4(best, 0.0, 1.0);
    }
};
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 2.0)] float radius; float4 weight[4]; Sampler smooth; };
    static int levels(Params p, float step) { return clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10); }
    static int passes(Params p, int2 extent, float step) { return 2 * levels(p, step) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        const float4 s = 0.25 * (before.sample(p.smooth, at.uv + h) + before.sample(p.smooth, at.uv - h) + before.sample(p.smooth, at.uv + float2(h.x, -h.y)) + before.sample(p.smooth, at.uv - float2(h.x, -h.y)));
        return pass.last ? frame.load(at.pixel) + float4(s.rgb * p.weight[1].xyz, 0.0) : s;
    }
};
float2 grown(float2 c, float2 l, float feed) {
    const float r = c.x * c.y * c.y;
    return c + float2(0.2 * l.x - r + feed * (1.0 - c.x), 0.1 * l.y + r - (feed + 0.06) * c.y);
}
float2 sown(uint number, int2 q) { return float2(1.0, random(5u, number, int3(q / 4, 0)) > 0.7 ? 1.0 : 0.0); }
struct Grow : IDataPasses {
    struct Params { int steps; float feed; };
    typealias Texel = float2;
    static int passes(Params p, int2 extent) { return p.steps; }
    static float2 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float2> before, uint seed) {
        const int2 q = int2(xy);
        if (pass.first) return sown(1u, q);
        const float2 c = before.load(q);
        return grown(c, before.load(q + int2(1, 0)) + before.load(q - int2(1, 0)) + before.load(q + int2(0, 1)) + before.load(q - int2(0, 1)) - 4.0 * c, p.feed);
    }
};
struct GrowStep : IDataTexel {
    struct Params { bool first; float feed; Tex2D before; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int2 q = int2(xy);
        if (p.first) return sown(1u, q);
        const Picture before = Picture(p.before, int2(extent));
        const float2 c = before.load(q).xy;
        return grown(c, before.load(q + int2(1, 0)).xy + before.load(q - int2(1, 0)).xy + before.load(q + int2(0, 1)).xy + before.load(q - int2(0, 1)).xy - 4.0 * c, p.feed);
    }
};
struct Life : IDataPasses {
    struct Params { int steps; };
    typealias Texel = uint;
    static int passes(Params p, int2 extent) { return p.steps + int(extent.x) / 16; }
    static uint eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<uint> before, uint seed) {
        if (pass.first) return random(seed, 0, int3(int2(xy), 0)) > 0.6 ? 1u : 0u;
        uint n = 0;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) n += before.load(int2(xy) + int2(x, y));
        return n == 3u || (n == 4u && before.load(int2(xy)) != 0u) ? 1u : 0u;
    }
};
struct Laid : IFrameEffect {
    struct Params { Tex2D pattern; Tex2DUint cells; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const int3 q = int3(at.pixel % int2(32, 16), 0);
        return float4(p.pattern.Load(q).xy, float(p.cells.Load(q)), 1.0);
    }
};
)";
constexpr U kSteps = 6;

std::vector<std::uint8_t> photo_pixels() {
  std::vector<std::uint8_t> p;
  for (U y = 0; y < 6; ++y)
    for (U x = 0; x < 9; ++x) p.insert(p.end(), {std::uint8_t(x * 31), std::uint8_t(y * 50), std::uint8_t((x * 7 + y * 13) % 5 * 60), std::uint8_t(255 - x * 20)});
  return p;
}

std::string said(const ir::Diagnostics& d) {
  std::string s;
  for (const ir::Diagnostic& x : d.items()) s += std::string(x.code->code) + " " + x.file + ":" + std::to_string(x.line) + " " + x.message + "\n";
  return s;
}

/// A film of all of them, one after another over an empty frame, and what its first frame asks for.
struct Film {
  std::shared_ptr<const scene::OpenedScene> scene;
  std::shared_ptr<const Package> package;
  std::shared_ptr<const scene::FrameDescription> frame;
  std::string error;

  explicit Film(double height = kFrameHeight) : Film(height, all_of_them) {}
  Film(double height, const std::function<void(et::Package&)>& fill) {
    et::Package s;
    s.pkg->composition->frame_size = std::make_unique<S::Vec2>(height * 16 / 9, height);
    s.camera();
    fill(s);
    ir::Diagnostics d;
    auto built = daemon::jobs::build_package(s.wire(), d);
    if (built) scene = scene::OpenedScene::open(std::move(built->file), d);
    if (scene) frame = scene::Worker(scene).describe(0, {1}, d);
    if (frame) package = Package::open(scene->container());
    error = said(d);
  }
  static void all_of_them(et::Package& s) {
    const U backdrop = s.shader(At::FrameEffect, "Backdrop", kLook);
    s.shader_value(backdrop, "grain", {0.75});
    const U paper = s.shader(At::DataTexel, "Paper", kLook);
    s.shader_of(paper).width = 16, s.shader_of(paper).height = 8;
    s.shader_value(paper, "cells", {2});
    const U marks = s.shader(At::DataTexel, "Marks", kLook);
    s.shader_of(marks).width = 16, s.shader_of(marks).height = 8;
    s.shader_value(marks, "most", {900});
    s.shader_texture(marks, "under", {}, paper);
    const U grade = s.shader(At::FrameEffect, "Grade", kLook);
    s.shader_value(grade, "amount", {0.625});
    s.shader_value(grade, "ink", {kInk[0], kInk[1], kInk[2]});
    s.shader_texture(grade, "paper", {}, paper);
    s.shader_texture(grade, "marks", {}, marks);
    const U photo = s.shader(At::FrameEffect, "Photo", kLook);
    s.shader_value(photo, "level", {0.5});
    s.shader_texture(photo, "photo", et::image_data(9, 6, photo_pixels()));
    s.shader_texture(photo, "plain", et::image_data(9, 6, photo_pixels()));
    auto smp = std::make_unique<S::ShaderSamplerT>();
    smp->field = "smp", smp->smooth = true, smp->wrap_u = S::TextureWrap::Repeat, smp->wrap_v = S::TextureWrap::Mirror;
    s.shader_of(photo).samplers.push_back(std::move(smp));
    const U smear = s.shader(At::FrameFilter, "Smear", kLook);
    s.shader_value(smear, "radius", {0.7});
    s.base(smear, P::ShaderReach, et::constant({0.75}));
    const U many = s.shader(At::FrameEffect, "Many", kLook);
    for (U k = 0; k < 6; ++k) s.shader_value(many, "weight", {0.1 * k, 0.5, 1.0 - 0.1 * k, 1.0}, k);
    s.shader_texture(many, "paper", {}, paper);
    s.pkg->composition->effects = {backdrop, grade, photo, smear, many};
  }
  /// Only the pattern's own, of so many steps.
  static void grown(et::Package& s, U steps, U width, U height) {
    const U grow = s.shader(At::DataTexel, "Grow", kPasses), laid = s.shader(At::FrameEffect, "Laid", kPasses), life = s.shader(At::DataTexel, "Life", kPasses);
    s.shader_of(grow).width = width, s.shader_of(grow).height = height, s.shader_of(grow).format = S::TexelFormat::Half2;
    s.shader_value(grow, "steps", {double(steps)});
    s.shader_value(grow, "feed", {0.04});
    s.shader_of(life).width = s.shader_of(life).height = 8, s.shader_of(life).format = S::TexelFormat::Uint;
    s.shader_value(life, "steps", {1});
    s.shader_texture(laid, "pattern", {}, grow);
    s.shader_texture(laid, "cells", {}, life);
    s.pkg->composition->effects = {laid};
  }
  /// Of kPasses: a backdrop, then the flood, the glow, the pattern in passes, and it again by a shader for each step.
  static void in_passes(et::Package& s) {
    const U backdrop = s.shader(At::FrameEffect, "Backdrop", kPasses);
    s.shader_value(backdrop, "grain", {0.75});
    const U flood = s.shader(At::FrameEffect, "Flood", kPasses);
    s.shader_value(flood, "above", {0.7});
    const U glow = s.shader(At::FrameEffect, "Glow", kPasses);
    s.shader_value(glow, "radius", {1});
    for (U k = 0; k < 4; ++k) s.shader_value(glow, "weight", {0.5, 0.25, 0.125, 1}, k);
    const auto texture = [&](const char* type, S::TexelFormat format) {
      const U t = s.shader(At::DataTexel, type, kPasses);
      s.shader_of(t).width = 32, s.shader_of(t).height = 16, s.shader_of(t).format = format;
      return t;
    };
    const U grow = texture("Grow", S::TexelFormat::Half2);
    s.shader_value(grow, "steps", {kSteps});
    s.shader_value(grow, "feed", {0.04});
    const U life = texture("Life", S::TexelFormat::Uint);
    s.shader_value(life, "steps", {3});
    U step = 0;
    for (U k = 0; k < kSteps; ++k) {
      const U next = texture("GrowStep", S::TexelFormat::Float2);  // as passes hand theirs on
      s.shader_value(next, "first", {double(k == 0)});
      s.shader_value(next, "feed", {0.04});
      if (k) s.shader_texture(next, "before", {}, step);
      else s.shader_texture(next, "before", et::image_data(9, 6, photo_pixels()));
      step = next;
    }
    std::vector<U> effects = {backdrop, flood, glow};
    for (const U pattern : {grow, step}) {
      const U laid = s.shader(At::FrameEffect, "Laid", kPasses);
      s.shader_texture(laid, "pattern", {}, pattern);
      s.shader_texture(laid, "cells", {}, life);
      effects.push_back(laid);
    }
    s.pkg->composition->effects = effects;
  }
  ResourceFn resources() const {
    return [scene = scene](const ir::Hash& h) { return scene->evaluator().resource(h).value_or(std::span<const std::uint8_t>{}); };
  }
};
const Film& film() {
  static const Film f;
  return f;
}
const Film& passes_film() {
  static const Film f(kFrameHeight, Film::in_passes);
  return f;
}
PassesOf passes_at(const Film& f, U width, U height) {
  return [&f, width, height](const scene::ShaderCall& c) {
    const auto all = f.package->passes(c, width, height, f.frame->view->frame_size[1]);
    return all ? ShaderPasses{U(all->each.size()), all->sized} : ShaderPasses{};
  };
}

/// The engine's registry as far as these frames go: the composite, the package's shaders, and an output that is the
/// picture's own bits.
std::shared_ptr<const RegistrySnapshot> registry(std::shared_ptr<const Package> package) {
  Registry r;
  register_today_kinds(r);
  register_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  regions::register_composite(r);
  std::string why;
  Component halves;
  halves.name = "halves", halves.kind = gpu::SlotKind::Bytes, halves.record_bytes = 4, halves.memory = gpu::Memory::Readback;
  EXPECT_TRUE(r.add_form({"check.halves", {halves}, ""}, &why)) << why;
  Implementation i;
  i.kind = "engine.out.rgba8", i.id = "check.out";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {"check.halves", "", {{regions::kPackagePicture}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "back", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.width) * c.height * 8}}; };
  i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, std::uint64_t(c.width) * c.height * 8, 0, c.width * 8); };
  EXPECT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) EXPECT_TRUE(r.prefer("engine.out.rgba8", c, {"check.out"}, &why)) << why;
  add_shaders(r, std::move(package));
  auto all = r.freeze(&why);
  EXPECT_TRUE(all) << why;
  return all;
}

float of_half(std::uint16_t h) {
  const int e = h >> 10 & 31, m = h & 1023;
  const float v = e == 31 ? (m ? NAN : INFINITY) : e ? std::ldexp(float(1024 + m), e - 25) : std::ldexp(float(m), -24);
  return h & 0x8000 ? -v : v;
}

/// The film's first frame with its first `effects` effects, drawn.
class Drawer {
 public:
  explicit Drawer(gpu::Device& d, std::shared_ptr<const Package> of = film().package) : device_(d), registry_(registry(std::move(of))), store_(d) {
    std::string why;
    pipelines_ = Pipelines::warm(*registry_, d, nullptr, &why);
    EXPECT_TRUE(pipelines_) << why;
  }
  struct Drawn {
    Picture picture;
    std::size_t passes = 0;  // of the package's shaders
    std::string* refused = nullptr;  // where a refusal of the frame is looked for
    double plan_ms = 0, make_ms = 0, record_ms = 0, gpu_ms = 0;  // by this process's clock; the last from submission to its end
  };
  void draw(std::size_t effects, Drawn& out, std::uint64_t dispatch_ns = 0, const Film& f = film()) {
    auto cut = std::make_shared<scene::FrameDescription>(*f.frame);
    cut->effects.resize(effects);
    auto p = builtin_preset("preview", *registry_);
    ASSERT_TRUE(p);
    p->settings->output_width = kWide, p->settings->output_height = kHigh, p->settings->shutter_steps = 1;
    if (dispatch_ns) {
      std::erase_if(p->tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
      auto t = std::make_unique<S::TuningEntryT>();
      t->name = "dispatch_ns", t->value = dispatch_ns;
      p->tuning->entries.push_back(std::move(t));
    }
    std::string why;
    const auto preset = resolve_preset(*p, *registry_, device_.deviceClass(), device_.facts(), &why);
    ASSERT_TRUE(preset) << why;
    const auto built = build_today(*cut, *registry_, {{OutputKind::Rgba8}}, {}, {}, {}, passes_at(f, kWide, kHigh));
    ASSERT_TRUE(built.graph) << built.errors.at(0).message;
    const auto asked = pictures(*cut, *f.package, f.resources());
    regions::Producers producers;
    producers.shaders = std::make_shared<const FrameData>(*cut, f.package, asked.empty() ? nullptr : store_.request(asked), 0, store_, std::array{kWide, kHigh});
    const regions::FrameContext frame(cut, *p->settings, f.resources(), producers);
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point& t) {
      const Clock::time_point now = Clock::now();
      return std::chrono::duration<double, std::milli>(now - std::exchange(t, now)).count();
    };
    Clock::time_point clock = Clock::now();
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry_);
    out.plan_ms = since(clock);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    LocalResolver resolver(device_, device_.derivedBudget());
    LocalCapacityTable capacities;
    InstanceContext c;
    c.graph = &*built.graph, c.canonical = &canon, c.plan = lowered.plan.get(), c.registry = registry_, c.preset = &*preset;
    c.resolver = &resolver, c.capacities = &capacities, c.pipelines = pipelines_, c.device = &device_, c.frame = frame.context();
    c.count_dispatches = true;
    since(clock);
    const Instantiated made = instantiate(c);
    out.make_ms = since(clock);
    out.record_ms = out.gpu_ms = 0;
    if (out.refused && !made.instance) return void(*out.refused = made.error);
    ASSERT_TRUE(made.instance) << made.error;
    for (U n = 0; n < made.instance->units.size(); ++n) {
      const Unit& unit = made.instance->units[n];
      for (const PassSite& s : unit.passes) out.passes += s.kind == PassSite::Kind::Work && made.instance->works[s.work].implementation.starts_with("package.");
      since(clock);
      const auto a = device_.admit(device_.frameBudget(), unit.reservation);
      ASSERT_TRUE(a.frame);
      ASSERT_TRUE(prepare(*made.instance, n, *a.frame, c, &why)) << why;
      const auto rec = device_.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_TRUE(record(*made.instance, n, *rec, device_, c, &why)) << why << rec->refusal();
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (U k = 0; k < unit.slots.size(); ++k) {
          if (unit.graph.slots[k].memory != gpu::Memory::Readback || unit.slots[k].role != SlotSite::Role::Product) continue;
          const auto bytes = raw->readback(k);
          if (bytes.size() < kWide * kHigh * 8) continue;
          out.picture.resize(kWide * kHigh);
          for (std::size_t x = 0; x < out.picture.size() * 4; ++x) {
            std::uint16_t h;
            std::memcpy(&h, bytes.data() + x * 2, 2);
            out.picture[x / 4][x % 4] = of_half(h);
          }
        }
      });
      std::vector<gpu::SegmentRef> segments;
      for (U s = 0; s < unit.graph.segments.size(); ++s) segments.push_back({rec, s});
      out.record_ms += since(clock);
      const auto serial = device_.submit(segments);
      ASSERT_NE(serial, 0u) << rec->refusal();
      ASSERT_EQ(device_.wait(serial).outcome, gpu::Outcome::Completed);
      out.gpu_ms += since(clock);
      a.frame->release();
      device_.reclaim();
    }
  }

 private:
  gpu::Device& device_;
  std::shared_ptr<const RegistrySnapshot> registry_;
  std::shared_ptr<const Pipelines> pipelines_;
  view3d::TestStore store_;
};

// ---- The same by the checker's reading of the code ----

using Bits = std::array<std::uint32_t, 4>;
Bits bits(const Pixel& p) { return {std::bit_cast<U>(p[0]), std::bit_cast<U>(p[1]), std::bit_cast<U>(p[2]), std::bit_cast<U>(p[3])}; }

class Read {
 public:
  explicit Read(const Call& call, const Film& f = film()) : call_(call), film_(f) {
    const Package& package = *f.package;
    const Shader& s = package.shaders().at(std::size_t(package.find(*call)));
    std::vector<U> words(s.module->spirv.size() / 4);
    std::memcpy(words.data(), s.module->spirv.data(), words.size() * 4);
    sc::Fault why;
    module_ = sc::parse(words, why);
    if (!module_) throw std::runtime_error(s.name + ": " + why.what);
    values_ = scene::params_words(*s.row, *call);
    values_.resize(values_.size() + values_.size() % 2);
    std::size_t texture = 0, sampler = 0;
    for (const S::ShaderField* f : *s.row->fields()) {
      if (eval::holds_numbers(f->type())) continue;
      sc::RunResource r;
      if (f->type() == S::ShaderFieldType::Sampler) {
        const auto& x = call->samplers.at(sampler++);
        r.sampler = {x.smooth, std::uint8_t(x.u), std::uint8_t(x.v)};
      } else if (const auto& t = call->textures.at(texture++); t.made) {
        r.texture = made(t.made);
      } else {
        r.texture = image(f->color());
      }
      resources_.push_back(std::move(r));
    }
    passes_ = package.passes(*call, kWide, kHigh, kFrameHeight);
    const U head = passes_ ? 10 : 8;
    given_ = {U(head + values_.size()), U(head + values_.size() + 2 * resources_.size() + (passes_ ? 6 : 4)), {}, {}};
    runner_ = std::make_unique<sc::Runner>(*module_, given_);
  }
  /// What it stores at each pixel, or texel, over `before`.
  std::vector<Bits> all(U width, U height, const Picture* before) {
    if (passes_) return in_passes(width, height, before);
    std::vector<sc::RunResource> with = resources_;
    with.push_back({sc::RunTexture{width, height, 1, [&](U, U x, U y) { return bits(before->at(y * width + x)); }}, {}});
    std::vector<U> push(8 + values_.size() + 2 * with.size() + 2);
    const U head[8] = {0, 0, width, height, width, height, call_->seed, scene::reach_pixels(*call_, height, kFrameHeight)};
    std::copy_n(head, 8, push.begin());
    std::copy(values_.begin(), values_.end(), push.begin() + 8);
    std::size_t at = 8 + values_.size();
    for (std::size_t k = 0; k + 1 < with.size(); ++k, at += 2) push[at] = U(k);
    push[at] = 0xffff, push[at + 2] = U(with.size() - 1);
    std::vector<Bits> out;
    for (U y = 0; y < height; ++y)
      for (U x = 0; x < width; ++x) {
        const sc::Outcome o = runner_->run(push, {x, y, 0}, with, 1 << 20);
        if (o.fault || !o.stored || o.at != std::array<U, 2>{x, y}) throw std::runtime_error(o.fault ? o.fault->what : "it stored nothing there");
        out.push_back(o.bits);
      }
    return out;
  }

 private:
  std::vector<Bits> in_passes(U width, U height, const Picture* frame) {
    std::vector<Bits> last;
    if (frame)
      for (const Pixel& p : *frame) last.push_back(bits(p));
    const sc::RunTexture picture{width, height, 1, [&](U, U x, U y) { return bits(frame->at(y * width + x)); }};
    std::array<U, 2> had = frame ? std::array{width, height} : std::array{0u, 0u};
    for (U pass = 0; pass < passes_->each.size(); ++pass) {
      const auto [w, h] = passes_->each[pass];
      std::vector<sc::RunResource> with = resources_;
      with.push_back({picture, {}});
      with.push_back({sc::RunTexture{had[0], had[1], 1, [&](U, U x, U y) { return last.at(y * had[0] + x); }}, {}});
      std::vector<U> push = {0, 0, w, h, w | h << 16, width | height << 16, call_->seed, had[0] | had[1] << 16, pass, U(passes_->each.size())};
      push.insert(push.end(), values_.begin(), values_.end());
      for (U k = 0; k < resources_.size(); ++k) push.insert(push.end(), {k, 0});
      push.insert(push.end(), {0xffff, 0, U(resources_.size()), 0, U(resources_.size()) + 1, 0});
      std::vector<Bits> now;
      for (U y = 0; y < h; ++y)
        for (U x = 0; x < w; ++x) {
          const sc::Outcome o = runner_->run(push, {x, y, 0}, with, 1 << 20);
          if (o.fault || !o.stored) throw std::runtime_error(o.fault ? o.fault->what : "it stored nothing there");
          now.push_back(o.bits);
        }
      if (!frame) complete(now, call_->format);
      last = std::move(now);
      had = {w, h};
    }
    return last;
  }
  static void complete(std::vector<Bits>& texels, S::TexelFormat format) {
    const std::size_t parts = std::size_t(1) << U(format) % 3;
    for (Bits& t : texels)
      for (std::size_t k = parts; k < 4; ++k) t[k] = k < 3 ? 0 : U(format) >= 6 ? 1u : std::bit_cast<U>(1.0f);
  }
  sc::RunTexture made(const Call& c) const {
    auto texels = std::make_shared<std::vector<Bits>>(Read(c, film_).all(c->width, c->height, nullptr));
    complete(*texels, c->format);
    return {c->width, c->height, 1, [texels, w = c->width](U, U x, U y) { return texels->at(y * w + x); }};
  }
  // The film's one photograph and its copies.
  static sc::RunTexture image(bool colors) {
    const auto kind = colors ? pictures::Kind::Color : pictures::Kind::Numbers;
    const gpu::TextureDesc d = pictures::texture(kind, 9, 6);
    auto bytes = std::make_shared<std::vector<std::uint8_t>>(gpu::textureBytes(d));
    pictures::write(kind, 9, 6, photo_pixels(), std::as_writable_bytes(std::span(*bytes)));
    return {9, 6, d.levels, [bytes, colors](U level, U x, U y) {
              std::size_t at = 0;
              U w = 9, h = 6;
              for (; level; --level) at += std::size_t(w) * h * 4, w = std::max(w / 2, 1u), h = std::max(h / 2, 1u);
              Pixel p;
              for (std::size_t k = 0; k < 4; ++k) {
                const double v = bytes->at(at + (std::size_t(y) * w + x) * 4 + k) / 255.0;
                p[k] = float(!colors || k == 3 ? v : v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
              }
              return bits(p);
            }};
  }

  Call call_;
  const Film& film_;
  std::shared_ptr<const Passes> passes_;
  std::optional<sc::Module> module_;
  std::vector<U> values_;
  std::vector<sc::RunResource> resources_;
  sc::Given given_;
  std::unique_ptr<sc::Runner> runner_;
};

/// The furthest a part of a pixel is from what it should be, in steps of a half there, or `least` where those are finer.
struct Off {
  double by = 0;
  std::string at;
};
Off off(const Picture& got, const Picture& want, double least) {
  Off o;
  for (std::size_t k = 0; k < got.size() * 4; ++k) {
    const float a = got[k / 4][k % 4], b = want[k / 4][k % 4];
    const double step = std::max(least, b == 0 ? 0x1p-24 : std::ldexp(1.0, std::max(std::ilogb(b), -14) - 10));
    const double by = std::isfinite(a) ? std::fabs(a - b) / step : 1e9;
    if (by > o.by) o = {by, std::to_string(k / 4 % kWide) + ", " + std::to_string(k / 4 / kWide) + " part " + std::to_string(k % 4) + ": " + std::to_string(a) + ", not " + std::to_string(b)};
  }
  return o;
}
Picture values_of(const std::vector<Bits>& all) {
  Picture p;
  for (const Bits& b : all) p.push_back({std::bit_cast<float>(b[0]), std::bit_cast<float>(b[1]), std::bit_cast<float>(b[2]), std::bit_cast<float>(b[3])});
  return p;
}

// ---- What is checked ----

TEST(Package, AShaderIsFoundByWhatACallNames) {
  const Film& f = film();
  ASSERT_TRUE(f.package) << f.error;
  ASSERT_EQ(f.frame->effects.size(), 5u);
  EXPECT_EQ(f.package->shaders().size(), 7u);  // each type once
  for (const Call& c : f.frame->effects) {
    const std::int64_t at = f.package->find(*c);
    ASSERT_GE(at, 0);
    EXPECT_FALSE(f.package->shaders()[std::size_t(at)].module->spirv.empty());
    EXPECT_FALSE(f.package->shaders()[std::size_t(at)].module->msl.empty());
    scene::ShaderCall other = *c;
    other.program.bytes[0] ^= 1;
    EXPECT_EQ(f.package->find(other), -1);
  }
  // Two packages of one job: what both have is there once, and nothing without shaders is joined.
  const std::shared_ptr<const Package> two[] = {f.package, nullptr, f.package};
  const auto both = Package::join(two);
  ASSERT_TRUE(both);
  EXPECT_EQ(both->shaders().size(), 7u);
  EXPECT_EQ(both->generators(), f.package->generators());
  EXPECT_FALSE(Package::join(std::span(two).subspan(1, 1)));
  // What the engine wrote round them is in the epoch.
  const ir::Hash epoch = ir::blake3(std::vector<std::uint8_t>{1});
  EXPECT_EQ(render_epoch(epoch, nullptr), epoch);
  EXPECT_NE(render_epoch(epoch, f.package.get()), epoch);
}

TEST(Package, TheGraphHasANodeForEachCall) {
  const Film& f = film();
  ASSERT_TRUE(f.package) << f.error;
  const auto r = registry(f.package);
  const auto all = build_today(*f.frame, *r, {{OutputKind::Rgba8}});
  ASSERT_TRUE(all.graph) << all.errors.at(0).message;
  std::map<std::string, int> kinds;
  for (const Node& n : all.graph->nodes()) ++kinds[n.kind->id];
  EXPECT_EQ(kinds["package.effect"], 4);
  EXPECT_EQ(kinds["package.filter"], 1);
  EXPECT_EQ(kinds["package.texel.half2"], 1);  // one paper for three that read it
  EXPECT_EQ(kinds["package.texel.uint"], 1);
}

TEST(PackageGpu, EachPictureIsWhatTheCheckerReadsInTheCode) {
  const Film& f = film();
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*device);
  Drawer drawer(*device);
  Drawer::Drawn before;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(1, before));
  ASSERT_EQ(before.picture.size(), kWide * kHigh);
  EXPECT_NE(before.picture.front(), before.picture.back());
  for (std::size_t k = 1; k < 4; ++k) {
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now));
    ASSERT_EQ(now.picture.size(), before.picture.size());
    const Picture want = values_of(Read(f.frame->effects[k]).all(kWide, kHigh, &before.picture));
    // A device blends texels, and levels, in 256 steps, where the reading does it exactly.
    const Off o = off(now.picture, want, k == 2 ? 1.0 / 256 : 0);
    EXPECT_LE(o.by, k == 2 ? 2.0 : 1.0) << "effect " << k << " at " << o.at;
    before = std::move(now);
  }
  // More values than are pushed: read from memory, which the checker's reading has no part of.
  Drawer::Drawn many;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(5, many));
  const std::vector<Bits> paper = Read(f.frame->effects[4]->textures.at(0).made).all(16, 8, nullptr);
  Picture want = before.picture;
  for (U y = 0; y < kHigh; ++y)
    for (U x = 0; x < kWide; ++x) {
      const float w[3] = {1.0f, float(1.0 - 0.1 * (x % 6)), 0.5f};
      for (std::size_t p = 0; p < 3; ++p) {
        float& v = want[y * kWide + x][p];
        v = v * w[p] + std::bit_cast<float>(paper[(y & 7) * 16 + (x & 15)][p & 1]);
      }
    }
  const Off o = off(many.picture, want, 0);
  EXPECT_LE(o.by, 1.0) << "at " << o.at;
  EXPECT_TRUE(tk::noErrors(*device));
}

// Each shows fields by one place a pixel; what is read at a sample's number goes to alpha, or beside.
const std::string kGrids = R"(import palladion.shader;
struct Line : IFrameEffect {
    struct Params { Field1<float3> f; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(p.f.at(at.position.x), p.f.sample(at.pixel.y - 9).y); }
};
struct Plane : IFrameEffect {
    struct Params { Field2<float4> f; float scale; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        if (at.pixel.y >= 48) return p.f.sample(at.pixel - int2(20, 45));
        return p.f.at(at.position * p.scale);
    }
};
struct Block : IFrameEffect {
    struct Params { float z; Field3<float> f; Field3<float2> g; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float3 place = float3(at.position, p.z * at.position.x);
        return float4(p.f.at(place), p.g.at(place), p.f.sample(int3(at.pixel, 3)));
    }
};
)";

/// A film whose effects each show columns of grids at a moment between two samples, and what each pixel then is.
struct Grids {
  struct Shown {
    U node;
    U column;
    U width;
  };
  std::vector<std::function<Pixel(const std::function<std::vector<double>(Shown, std::vector<double>)>&, double x, double y, int i, int j)>> want;
  std::map<U, double> moments;  // of its fields, seconds along their samples
  std::optional<Film> film;

  static std::vector<float> noise(std::size_t n, U seed, float scale = 1) {
    std::vector<float> v;
    U s = seed * 2654435761u + 1;
    for (std::size_t k = 0; k < n; ++k) s ^= s << 13, s ^= s >> 17, s ^= s << 5, v.push_back(float(s >> 8) * 0x1p-24f * scale);
    return v;
  }
  static std::vector<double> doubles(const std::vector<float>& v) { return {v.begin(), v.end()}; }

  Grids() {
    film.emplace(kFrameHeight, [&](et::Package& s) { fill(s); });
  }
  void fill(et::Package& s) {
    using et::axis;
    using et::column_data;
    std::vector<U> effects;
    const auto show = [&](const char* type, std::vector<std::pair<const char*, Shown>> of) {
      const U e = s.shader(At::FrameEffect, type, kGrids);
      for (const auto& [name, x] : of) s.shader_grid(e, name, x.node, x.column);
      effects.push_back(e);
      return e;
    };
    constexpr std::int64_t kStep = eval::kFlicksPerSecond / 4;
    const auto moment = [&](U f, double t) { s.base(f, P::SampleTime, et::constant({t})), moments[f] = t; };
    moments.clear();
    // Still colours on a line longer than a texture is wide, then on one that repeats.
    const U line = s.grid({axis(20000, -3, 0.0003, S::Spread::Reflect)});
    moments[line] = 0;
    s.grid_column(line, "c", 3, column_data(noise(60000, 1)), S::ColumnKind::Color);
    const U ring = s.grid({axis(5, 0.5, -0.75, S::Spread::Repeat)}, kStep);
    s.grid_column(ring, "kind", 3, {}, S::ColumnKind::Whole), s.grid_column(ring, "v", 3), s.grid_column(ring, "rate", 3), s.grid_column(ring, "eased", 3).rate = 2;
    s.grid_samples(ring, 1, {column_data(noise(15, 2)), column_data(noise(15, 3)), column_data(noise(15, 4)), column_data(noise(15, 5))});
    s.grid_samples(ring, 3, {column_data(noise(45, 6)), column_data(doubles(noise(45, 7))), column_data(noise(45, 8, 5)), column_data(noise(45, 9))});
    moment(ring, 0.35);
    for (const Shown x : {Shown{line, 0, 3}, {ring, 0, 3}, {ring, 1, 3}, {ring, 3, 3}}) {
      show("Line", {{"f", x}});
      const double first = x.node == line ? -3 : 0.5, step = x.node == line ? 0.0003 : -0.75;
      want.push_back([=](const auto& at, double px, double, int, int j) {
        const auto v = at(x, {px}), w = at(x, {first + step * (j - 9)});
        return Pixel{float(v[0]), float(v[1]), float(v[2]), float(w[1])};
      });
    }
    // Light by its alpha, and numbers of 16 bits, followed along the flow.
    const U plane = s.grid({axis(9, -4, 1), axis(6, 3, -1.25, S::Spread::Reflect)}, kStep);
    s.grid_column(plane, "flow", 2), s.grid_column(plane, "light", 4, {}, S::ColumnKind::Light), s.grid_column(plane, "v", 4);
    std::vector<std::uint16_t> halves;
    for (const float x : noise(3 * 54 * 4, 10)) halves.push_back(std::uint16_t(0x3400 + int(x * 0x0800)));  // 0.25 to 1
    s.grid_samples(plane, 3, {column_data(noise(3 * 54 * 2, 11, 3)), column_data(noise(3 * 54 * 4, 12)), column_data(halves)});
    s.grid_of(plane).flow = 0;
    moment(plane, 0.3);
    for (const Shown x : {Shown{plane, 1, 4}, {plane, 2, 4}}) {
      const U e = show("Plane", {{"f", x}});
      s.shader_value(e, "scale", {0.75});
      want.push_back([=](const auto& at, double px, double py, int i, int j) {
        const auto within = [](int k, int n) { return k < 0 ? -k : k >= n ? 2 * (n - 1) - k : k; };
        const auto v = j >= 48 ? at(x, {-4.0 + std::clamp(i - 20, 0, 8), 3 - 1.25 * within(j - 45, 6)}) : at(x, {px * 0.75, py * 0.75});
        return Pixel{float(v[0]), float(v[1]), float(v[2]), float(v[3])};
      });
    }
    const U block = s.grid({axis(12, -5, 1), axis(100, -4, 0.08), axis(170, -1, 0.02, S::Spread::Repeat)}, kStep);  // more planes than stand on one another
    s.grid_column(block, "still", 1, column_data(noise(12 * 100 * 170, 13))), s.grid_column(block, "v", 2);
    s.grid_samples(block, 2, {column_data(noise(2 * 2 * 12 * 100 * 170, 14))});
    moment(block, 0.1);
    s.shader_value(show("Block", {{"f", {block, 0, 1}}, {"g", {block, 1, 2}}}), "z", {0.5});
    want.push_back([=](const auto& at, double px, double py, int i, int j) {
      const std::vector<double> place{px, py, 0.5 * px};
      const auto v = at(Shown{block, 0, 1}, place), g = at(Shown{block, 1, 2}, place), w = at(Shown{block, 0, 1}, {-5.0 + std::min(i, 11), -4 + 0.08 * j, -1 + 0.02 * 3});
      return Pixel{float(v[0]), float(g[0]), float(g[1]), float(w[0])};
    });
    // One plane of three axes, one of them longer than a texture is wide.
    const U slice = s.grid({axis(20000, -3, 0.0003), axis(4, -1.5, 1), axis(1, 0, 1)});
    moments[slice] = 0;
    s.grid_column(slice, "a", 1, column_data(noise(80000, 15))), s.grid_column(slice, "b", 2, column_data(noise(160000, 16)));
    s.shader_value(show("Block", {{"f", {slice, 0, 1}}, {"g", {slice, 1, 2}}}), "z", {0.5});
    want.push_back([=](const auto& at, double px, double py, int i, int j) {
      const std::vector<double> place{px, py, 0.5 * px};
      const auto v = at(Shown{slice, 0, 1}, place), g = at(Shown{slice, 1, 2}, place), w = at(Shown{slice, 0, 1}, {-3 + 0.0003 * i, -1.5 + std::min(j, 3), 0});
      return Pixel{float(v[0]), float(g[0]), float(g[1]), float(w[0])};
    });
    s.pkg->composition->effects = effects;
  }
};

// The scalar view that flat paints and contour lines use. Compare all three numbers, not just the colours.
TEST(PackageGpu, AReadingHasTheNumbersSlopesThroughFlowAndRate) {
  const std::string shader = R"(import palladion.shader;
struct Relief : IFrameEffect {
    struct Params { Field2<float> f; Field1<float> line; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float2 q = float2(at.pixel) * 0.125 - 2.0;
        const float3 v = p.f.reading(q, 0);
        const float2 w = p.line.reading(q.x);
        return float4(v, saturate(0.5 + 0.125 * ((at.pixel.y & 1) != 0 ? w.y : w.x)));
    }
};
)";
  U plane = 0, line = 0;
  const Film f(kFrameHeight, [&](et::Package& s) {
    plane = s.grid({et::axis(7, 0, 1, S::Spread::Repeat), et::axis(4, 0, -2, S::Spread::Reflect)}, eval::kFlicksPerSecond);
    s.grid_column(plane, "land", 1).between = S::SamplesBetween::Curve;
    s.grid_column(plane, "flow", 2).between = S::SamplesBetween::Curve;
    s.grid_of(plane).flow = 1;
    s.grid_samples(plane, 2, {et::column_data(Grids::noise(56, 99)), et::column_data(Grids::noise(112, 77, 2))});
    line = s.grid({et::axis(6, 0, 1)}, eval::kFlicksPerSecond);
    auto& y = s.grid_column(line, "height", 1);
    y.rate = 1, y.between = S::SamplesBetween::Curve;
    s.grid_column(line, "rate", 1);  // straight, unlike the height
    s.grid_samples(line, 2, {et::column_data(std::vector<double>{0, 0, 1, 1, 2, 2, 0, 0, 1, 1, 0, 0}), et::column_data(Grids::noise(12, 67))});
    for (const U g : {plane, line}) s.base(g, P::SampleTime, et::constant({.375}));
    const U e = s.shader(At::FrameEffect, "Relief", shader);
    s.shader_grid(e, "f", plane, 0), s.shader_grid(e, "line", line, 0);
    s.pkg->composition->effects = {e};
  });
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, f.package);
  Drawer::Drawn got;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(1, got, 0, f));
  ASSERT_EQ(got.picture.size(), kWide * kHigh);
  const ir::Container& c = f.scene->container();
  const auto read = [&](U node) {
    return eval::FieldReading{eval::grid_field(*c.package()->composition()->nodes()->Get(node)->kind_as_SampledField(),
                                              {[&](U i) { return c.resource(i); }, U(c.resources.size())})};
  };
  const auto a = read(plane), b = read(line);
  for (U j = 0; j < kHigh; ++j)
    for (U i = 0; i < kWide; ++i) {
      const eval::Dual q[]{{i * .125 - 2, {1}}, {-2 * (j * .125 - 2), {0, -2}}, {.375, {}}}, x[]{q[0], q[2]};
      const auto v = a.value(q), w = b.value(x);
      const double want[]{v.v, v.d[0], v.d[1], .5 + .125 * ((j & 1) ? w.d[0] : w.v)};
      for (U k = 0; k < 4; ++k)
        ASSERT_NEAR(got.picture[j * kWide + i][k], want[k], .002) << i << ", " << j << " part " << k;
    }
  EXPECT_TRUE(tk::noErrors(*device));
}

TEST(PackageGpu, TheMapsSeamHasTheSameSlopesAsARepeatingGrid) {
  const Film f(kFrameHeight, [&](et::Package& s) {
    const U e = s.shader(At::FrameEffect, "Seam", R"(import palladion.shader;
struct Seam : IFrameEffect {
    struct Params { Field2<float> map, ring; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float2 q = float2(at.pixel) * 0.125 - 2.0;
        const float3 a = p.map.reading(q, 7), b = p.ring.reading(q, 0);
        return float4(a - b, saturate(b.x));
    }
};
)");
    const std::vector<float> row = Grids::noise(28, 97);
    for (const bool map : {false, true}) {
      std::vector<float> values;
      for (U j = 0; j < 4; ++j) {
        values.insert(values.end(), row.begin() + 7 * j, row.begin() + 7 * j + 7);
        if (map) values.push_back(11);  // should not enter even a mixed slope at the seam
      }
      const U g = s.grid({et::axis(map ? 8 : 7, 0, 1, map ? S::Spread::Pad : S::Spread::Repeat), et::axis(4)});
      s.grid_column(g, "land", 1, et::column_data(values)).between = S::SamplesBetween::Curve;
      s.shader_grid(e, map ? "map" : "ring", g, 0);
    }
    s.pkg->composition->effects = {e};
  });
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, f.package);
  Drawer::Drawn got;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(1, got, 0, f));
  ASSERT_EQ(got.picture.size(), kWide * kHigh);
  EXPECT_NE(got.picture.front()[3], got.picture.back()[3]);
  for (const auto& p : got.picture)
    for (U k = 0; k < 3; ++k) ASSERT_NEAR(p[k], 0, 2e-6);
  EXPECT_TRUE(tk::noErrors(*device));
}

TEST(PackageGpu, NumbersOnAGridAreWhatTheirDefinitionSays) {
  Grids g;
  ASSERT_TRUE(g.film->package) << g.film->error;
  const ir::Container& c = g.film->scene->container();
  const eval::PackageResources resources{[&c](U i) { return c.resource(i); }, U(c.resources.size())};
  std::map<U, eval::GridField> fields;
  const auto read = [&](Grids::Shown x, std::vector<double> place) {
    auto at = fields.find(x.node);
    if (at == fields.end()) at = fields.emplace(x.node, eval::GridField(*c.package()->composition()->nodes()->Get(x.node)->kind_as_SampledField(), resources)).first;
    std::vector<double> v(x.width);
    at->second.value(x.column, place, at->second.rows().after(g.moments.at(x.node)), v);
    if (c.package()->composition()->nodes()->Get(x.node)->kind_as_SampledField()->columns()->Get(x.column)->kind() == S::ColumnKind::Color)
      for (double& p : v) p = p <= 0.04045 ? p / 12.92 : std::pow((p + 0.055) / 1.055, 2.4);
    return v;
  };
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, g.film->package);
  for (std::size_t k = 0; k < g.want.size(); ++k) {
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now, 0, *g.film));
    ASSERT_EQ(now.picture.size(), kWide * kHigh);
    Picture want;
    const double step = kFrameHeight / kHigh;
    for (U y = 0; y < kHigh; ++y)
      for (U x = 0; x < kWide; ++x) want.push_back(g.want[k](read, (x + 0.5 - 0.5 * kWide) * step, (0.5 * kHigh - y - 0.5) * step, int(x), int(y)));
    const Off o = off(now.picture, want, 1.0 / 1024);
    // On the long line a place in 32 bits is up to a few thousandths of a step off, and its samples have nothing to do with one another.
    EXPECT_LE(o.by, k == 0 || k + 1 == g.want.size() ? 6.0 : 1.5) << "effect " << k << " at " << o.at;
  }
  EXPECT_TRUE(tk::noErrors(*device));
}

// Every expression that the evaluators are held to, as a field of a shader: one source, and for each a code of its own.
const std::string kAsks = R"(import palladion.shader;
float4 bytes(float v) { return float4(uint4(asuint(v) >> uint4(0u, 8u, 16u, 24u)) & 255u) / 256.0; }
struct Line : IFrameEffect {
    struct Params { Formula1<float3> f; float2 u; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        return bytes(p.f.at(p.u.x + p.u.y * ((float(at.pixel.x / 3 + 32 * at.pixel.y) + 0.5) / 1728.0))[at.pixel.x % 3]);
    }
};
struct Sheet : IFrameEffect {
    struct Params { Formula2<float3> f; float2 u, v; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        return bytes(p.f.at(float2(p.u.x + p.u.y * ((float(at.pixel.x / 3) + 0.5) / 32.0), p.v.x + p.v.y * ((float(at.pixel.y) + 0.5) / 54.0)))[at.pixel.x % 3]);
    }
};
struct Two : IFrameEffect {  // of several one is not there, one gives a colour, and one is handed on
    struct Params { Formula1<float> missing; [Color] Formula4<float4> ink; Formula1<float> twice, half; };
    static float most(Formula1<float> f, float x) { return f.at(f.at(x)); }
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float x = float(at.pixel.x) / 128.0;
        if (p.missing.given) return p.missing.at(1.0);
        return at.pixel.y < 27 ? p.ink.at(float4(x, 0.25, 0.5, 0.75)) : float4(most(p.twice, x), most(p.half, x), p.twice.at(1.0), 1.0);
    }
};
)";

TEST(PackageGpu, AFormulaIsWhatTheScriptsFunctionGives) {
  const auto all = eval::testing::reference_expressions();
  const Film film(kFrameHeight, [&](et::Package& s) {
    std::vector<U> effects;
    for (const auto& e : all) {
      const U x = s.shader(At::FrameEffect, e.params == 1 ? "Line" : "Sheet", kAsks);
      s.shader_formula(x, "f", e.params, e.graph, {e.outputs.begin(), e.outputs.end()});
      if (std::ranges::any_of(e.graph.nodes, [](const auto& n) { return n.op == eval::ExprOp::Time; })) s.shader_value(x, "f.given", {e.time});
      s.shader_value(x, "u", {e.u0, e.u1 - e.u0});
      if (e.params == 2) s.shader_value(x, "v", {e.v0, e.v1 - e.v0});
      effects.push_back(x);
    }
    const U two = s.shader(At::FrameEffect, "Two", kAsks);
    eval::Builder ink, twice, half;
    const auto r = ink.param(0), g = ink.param(1), b = ink.param(2), a = ink.param(3) + ink.param(4);  // of the scene's, 0.25
    s.shader_formula(two, "ink", 4, ink.graph, {r.id, g.id, b.id, a.id});
    s.shader_value(two, "ink.given", {0.25});
    const auto by_half = half.param(0) * half.param(1), by_two = twice.param(0) * 2.0;
    s.shader_formula(two, "half", 1, half.graph, {by_half.id});
    s.shader_value(two, "half.given", {0.5});
    s.shader_formula(two, "twice", 1, twice.graph, {by_two.id});
    effects.push_back(two);
    s.pkg->composition->effects = effects;
  });
  ASSERT_TRUE(film.package) << film.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, film.package);
  for (std::size_t k = 0; k < all.size(); ++k) {
    const auto& e = all[k];
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now, 0, film));
    std::string why;
    const auto program = eval::Program::compile(e.graph, e.outputs, e.params, why);
    ASSERT_TRUE(program) << why;
    double reach = e.extent;
    for (int r = 0; r < 3; ++r) reach = std::max(reach, e.hi[r] - e.lo[r]);
    int wrong = 0, seen = 0;
    std::string first;
    for (U i = 0; i < kWide * kHigh; ++i) {
      const U x = i % kWide, y = i / kWide, part = x % 3;
      U word = 0;
      for (int b = 0; b < 4; ++b) word |= U(std::lround(now.picture[i][b] * 256)) << 8 * b;
      const float got = std::bit_cast<float>(word);
      double at[2] = {e.u0 + (e.u1 - e.u0) * (e.params == 1 ? (x / 3 + 32 * y + 0.5) / 1728 : (x / 3 + 0.5) / 32), e.v0 + (e.v1 - e.v0) * (y + 0.5) / 54};
      // What it is there and a hair beside it: a place in 32 bits is not quite the one in 64, and may be past an edge.
      double low = INFINITY, high = -INFINITY;
      bool number = true;
      for (int side = -1; side <= 1; ++side) {
        const double near[2] = {at[0] + side * 2e-7 * (std::fabs(e.u0) + std::fabs(e.u1)), at[1] + side * 2e-7 * (std::fabs(e.v0) + std::fabs(e.v1))};
        double v[3];
        program->evaluate(eval::Point{e.time, std::span(near, e.params)}, v);
        number = number && std::isfinite(v[part]);
        low = std::min(low, v[part]), high = std::max(high, v[part]);
      }
      if (!number || low > 1e3 * reach || high < -1e3 * reach) continue;
      const double off = std::max({low - got, got - high, 0.0});
      ++seen;
      if (off <= 1e-4 * reach + 1e-5 * std::max(std::fabs(low), std::fabs(high))) continue;
      if (!wrong++) first = std::to_string(x) + ", " + std::to_string(y) + ": " + std::to_string(got) + ", not " + std::to_string(low) + " to " + std::to_string(high);
    }
    EXPECT_EQ(wrong, 0) << e.id << " " << e.name << " at " << first;
    EXPECT_GT(seen, 1000) << e.id;
  }
  Drawer::Drawn now;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(all.size() + 1, now, 0, film));
  const auto light = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
  for (U y : {3u, 40u})
    for (U x = 0; x < kWide; x += 5) {
      const double at = x / 128.0;
      const Pixel want = y < 27 ? Pixel{float(light(at)), float(light(0.25)), float(light(0.5)), 1} : Pixel{float(4 * at), float(at / 4), 2, 1};
      for (int c = 0; c < 4; ++c) EXPECT_NEAR(now.picture[y * kWide + x][c], want[c], 2e-3) << x << ", " << y << " part " << c;
    }
  EXPECT_TRUE(tk::noErrors(*device));
}

// At the film's first instant what a formula goes by is infinite, -0 and no number, in branches that it doesn't take there or does.
TEST(PackageGpu, WhatAFormulaGoesByIsGivenAsItIs) {
  const Film film(kFrameHeight, [&](et::Package& s) {
    const U odd = s.shader(At::FrameEffect, "Odd", R"(import palladion.shader;
struct Odd : IFrameEffect {
    struct Params { Formula1<float3> f; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(p.f.at(at.position.x), 1.0); }
};
)");
    eval::Builder b;
    const auto x = b.param(0), late = lt(b.constant(0.5), b.param(1));
    const auto far = select(late, x * b.param(2), b.constant(0)), turned = b.op(eval::ExprOp::Atan2, b.param(3), x), kept = select(late, x * b.param(4), x);
    s.shader_formula(odd, "f", 1, b.graph, {far.id, turned.id, kept.id});
    const auto t = s.b.time(), none = s.b.constant(0);
    const eval::E given[] = {select(lt(none, t), s.b.constant(1), none), s.b.constant(1) / t, -abs(t), t / t};
    for (U k = 0; k < 4; ++k) {
      const U v = s.shader_value(odd, "f.given", {0}, k);
      s.pkg->composition->nodes[v]->properties.clear();
      s.base(v, P::ShaderElement, et::expr({given[k].id, none.id, none.id, none.id}));
    }
    s.pkg->composition->effects = {odd};
  });
  ASSERT_TRUE(film.package) << film.error;
  EXPECT_EQ(film.frame->effects[0]->values, (std::vector<U>{0, 0x7f800000, 0x80000000, 0x7fc00000}));
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, film.package);
  Drawer::Drawn now;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(1, now, 0, film));
  for (U x = 0; x < kWide; ++x) {
    const double at = (x + 0.5 - 0.5 * kWide) * kFrameHeight / kHigh;
    EXPECT_EQ(now.picture[x][0], 0) << x;
    EXPECT_NEAR(now.picture[x][1], at < 0 ? -3.14159265 : 0, 2e-3) << x;  // from below, where +0 would come from above
    EXPECT_NEAR(now.picture[x][2], at, 5e-3) << x;
  }
}

// Makers of fields, past what their columns state in places, and who shows a level of their copies, one place a pixel.
const std::string kMakers = R"(import palladion.shader;
struct Hill : IDataTexel {
    struct Params { float up; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return float2(float(xy.x * 3u % 17u) - 4.0 + p.up, float((xy.x ^ xy.y * 5u) & 15u) / 4.0); }
};
struct Glow : IDataTexel {
    struct Params { Field2<float2> hill; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) { return float4(p.hill.sample(int2(xy)), float(xy.x & 3u), (xy.x + xy.y) % 3u == 0u ? 0.0 : 0.5); }
};
struct Level2 : IFrameEffect {
    struct Params { Field2<float2> f; [Range(0, 9)] int level; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float size = float(1u << uint(p.level));
        if (any(at.pixel > (p.f.count - 1) >> p.level)) return float4(0.0);
        return float4(p.f.mean(p.f.first + p.f.step * ((float2(at.pixel) + 0.5) * size - 0.5), float2(p.f.step.x * size, 0.0), float2(0.0, p.f.step.y * size)), p.f.at(at.position) * float2(1.0, 0.25));
    }
};
struct Level4 : IFrameEffect {
    struct Params { Field2<float4> f; [Range(0, 9)] int level; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float size = float(1u << uint(p.level));
        if (any(at.pixel > (p.f.count - 1) >> p.level)) return float4(0.0);
        return p.f.mean(p.f.first + p.f.step * ((float2(at.pixel) + 0.5) * size - 0.5), abs(p.f.step.x) * size);
    }
};
struct ByCard : IFrameEffect {  // how far the card's mixing is from the other, over cells of many shapes and across the seam
    struct Params { Field2<float2> f; Sampler s; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float2 place = p.f.first + p.f.step * (float2(at.pixel) * float2(1.37, 0.83) - 9.0);
        const float2 right = p.f.step * float2(0.3 + 0.21 * float(at.pixel.x), 0.4), down = p.f.step * float2(-0.6, 0.2 + 0.35 * float(at.pixel.y));
        return float4((p.f.mean(p.f.cell(place, right, down), p.s) - p.f.mean(place, right, down)) / 16.0 + 0.5, 0.5, 0.5);
    }
};
struct Along : IFrameEffect {
    struct Params { Field1<float2> f; float width; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(p.f.mean(float(at.pixel.x), p.width), p.f.sample(at.pixel.x) * float2(1.0, 0.25)); }
};
)";

TEST(PackageGpu, AMadeFieldIsHeldToWhatItStatesAndHasItsMeansBeside) {
  using Four = std::array<double, 4>;
  struct Shown {
    U width, height, level;
    bool light;
  };
  // The levels up to a mean of the first pass, then past it; higher than wide; and one whose grid no copy fits.
  const std::vector<Shown> all = {{37, 21, 0, false}, {37, 21, 1, false}, {37, 21, 3, true}, {37, 21, 6, false}, {512, 128, 6, false}, {512, 128, 9, true}, {60, 300, 2, true}, {60, 300, 7, false}};
  const auto hill = [](U x, U y) { return Four{std::clamp(double(x * 3 % 17) - 4 + 0.5, -2.0, 9.0), std::min(double((x ^ y * 5) & 15) / 4, 3.0), 0, 0}; };
  const auto glow = [&](U x, U y) { return Four{hill(x, y)[0], hill(x, y)[1], double(std::min(x & 3, 2u)), (x + y) % 3 ? 0.5 : 0.0}; };
  std::vector<U> makers;
  const Film f(kFrameHeight, [&](et::Package& s) {
    std::vector<U> effects;
    std::map<std::array<U, 2>, U> grids;
    const auto grid = [&](U width, U height) {
      const U g = height ? s.grid({et::axis(width, 1, 0.5, S::Spread::Repeat), et::axis(height, -2, -0.5)}) : s.grid({et::axis(width, 0, 1)});
      const auto column = [&](const char* type, S::TexelFormat format, U parts, std::vector<double> least, std::vector<double> greatest) {
        const U m = s.shader(At::DataTexel, type, kMakers);
        s.shader_of(m).width = width, s.shader_of(m).height = std::max(height, 1u), s.shader_of(m).format = format;
        S::ColumnT& c = s.grid_column(g, type, std::uint8_t(parts));
        c.source = S::ColumnSource::Made, c.maker = m, c.least = std::move(least), c.greatest = std::move(greatest);
        if (parts == 4) c.kind = S::ColumnKind::Light;
        return m;
      };
      makers.push_back(column("Hill", S::TexelFormat::Float2, 2, {-2, 0}, {9, 3}));
      s.shader_value(makers.back(), "up", {0.5});
      if (height) s.shader_grid(column("Glow", S::TexelFormat::Half4, 4, {-2, 0, 0, 0}, {9, 3, 2, 1}), "hill", g, 0);
      return g;
    };
    for (const Shown& x : all) {
      auto [at, fresh] = grids.try_emplace({x.width, x.height});
      if (fresh) at->second = grid(x.width, x.height);
      const U e = s.shader(At::FrameEffect, x.light ? "Level4" : "Level2", kMakers);
      s.shader_grid(e, "f", at->second, x.light ? 1 : 0);
      s.shader_value(e, "level", {double(x.level)});
      effects.push_back(e);
    }
    const U line = s.shader(At::FrameEffect, "Along", kMakers);
    s.shader_grid(line, "f", grid(64, 0), 0);
    s.shader_value(line, "width", {4});
    effects.push_back(line);
    for (const std::array<U, 2> g : {std::array<U, 2>{37, 21}, {512, 128}, {60, 300}}) {
      const U e = s.shader(At::FrameEffect, "ByCard", kMakers);
      s.shader_grid(e, "f", grids.at(g), 0);
      effects.push_back(e);
    }
    s.pkg->composition->effects = effects;
  });
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, f.package);
  const double step = kFrameHeight / kHigh;
  for (std::size_t k = 0; k <= all.size() + 3; ++k) {
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now, 0, f));
    if (k > all.size()) {
      const Off o = off(now.picture, Picture(kWide * kHigh, Pixel{.5f, .5f, .5f, .5f}), 1.0 / 256);
      EXPECT_LE(o.by, 1.5) << "effect " << k << " at " << o.at;
      continue;
    }
    Picture want(kWide * kHigh, Pixel{0, 0, 0, 0});
    const auto mean = [](const auto& of, U x0, U x1, U y0, U y1, bool light) {
      Four sum{};
      for (U y = y0; y < y1; ++y)
        for (U x = x0; x < x1; ++x) {
          const Four v = of(x, y);
          for (std::size_t c = 0; c < 4; ++c) sum[c] += v[c] * (light && c < 3 ? v[3] : 1);
        }
      const double places = double(x1 - x0) * (y1 - y0);
      for (std::size_t c = 0; c < 4; ++c) sum[c] /= light && c < 3 ? (sum[3] > 0 ? sum[3] : 1) : places;
      return sum;
    };
    for (U y = 0; y < kHigh; ++y)
      for (U x = 0; x < kWide; ++x) {
        Four v{};
        if (k == all.size()) {
          const auto at = [&](int i) { return hill(U(std::clamp(i, 0, 63)), 0); };
          // Level 2 of the copies: a mean of 4 about 1.5, 5.5 ..., mixed between.
          const double q = (x + 0.5) / 4 - 0.5, low = std::floor(q);
          const auto four = [&](double i) { const U c = U(std::clamp(i, 0.0, 15.0)); return mean([&](U a, U) { return at(int(a)); }, 4 * c, 4 * c + 4, 0, 1, false); };
          for (std::size_t c = 0; c < 2; ++c) v[c] = four(low)[c] + (four(low + 1)[c] - four(low)[c]) * (q - low), v[2 + c] = at(int(x))[c];
        } else {
          const Shown& s = all[k];
          if (x > (s.width - 1) >> s.level || y > (s.height - 1) >> s.level) continue;
          const auto of = [&](U a, U b) { return s.light ? glow(a, b) : hill(a, b); };
          v = mean(of, x << s.level, std::min((x + 1) << s.level, s.width), y << s.level, std::min((y + 1) << s.level, s.height), s.light);
          if (!s.light) {  // and what lies at the pixel's own place
            const double px = ((x + 0.5 - 0.5 * kWide) * step - 1) / 0.5, py = ((0.5 * kHigh - y - 0.5) * step + 2) / -0.5;
            const auto corner = [&](double i, double j) {
              const int n = int(s.width), r = (int(i) % n + n) % n;
              return hill(U(r), U(std::clamp(j, 0.0, s.height - 1.0)));
            };
            const double i = std::floor(px), j = std::floor(py);
            for (std::size_t c = 0; c < 2; ++c) {
              const double a = corner(i, j)[c] + (corner(i + 1, j)[c] - corner(i, j)[c]) * (px - i), b = corner(i, j + 1)[c] + (corner(i + 1, j + 1)[c] - corner(i, j + 1)[c]) * (px - i);
              v[2 + c] = a + (b - a) * (py - j);
            }
          }
        }
        want[y * kWide + x] = {float(v[0]), float(v[1]), float(v[2]), float(k < all.size() && all[k].light ? v[3] : v[3] / 4)};  // an alpha is 1 at the most
      }
    const Off o = off(now.picture, want, 1.0 / 256);
    EXPECT_LE(o.by, 2.0) << "effect " << k << " at " << o.at;
  }
  EXPECT_TRUE(tk::noErrors(*device));
}

// A table given to a Tex2D, and beside it a long one in Params: every bit of what each pixel reads.
const std::string kTables = R"(import palladion.shader;
float4 bytes(float v) { return float4(uint4(asuint(v) >> uint4(0u, 8u, 16u, 24u)) & 255u) / 256.0; }
struct Single : IFrameEffect {
    struct Params { Tex2D table; int part; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float4 v = p.table.Load(int3(at.pixel % int2(37, 23), 0));
        return bytes(p.part == 0 ? v.x : v.y) + float4(v.zw - float2(0.0, 1.0), 0.0, 0.0);
    }
};
struct Halves : IFrameEffect {
    struct Params { Tex2D table; Sampler smp; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        return at.pixel.x < 48 ? p.table.Load(int3(at.pixel % int2(16, 9), 0)) : p.table.SampleLevel(p.smp, (float2(at.pixel % int2(16, 9)) + 0.5) / float2(16.0, 9.0), 0.0);
    }
};
struct Rows : IFrameEffect {
    struct Params { float x; float3 rows[250]; Tex2D table; bool flags[33]; float2x3 turns[20]; int whole[70]; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const int k = at.pixel.x + 96 * at.pixel.y;
        if (at.pixel.y % 3 == 0) return bytes(p.rows[k % 250][k % 3]);
        return float4(p.turns[k % 20][k % 2][k % 3], float(p.whole[k % 70]), p.flags[k % 33] ? 1.0 : 0.0, p.x);
    }
};
)";

TEST(PackageGpu, ATableIsReadBitForBit) {
  const std::vector<float> one = Grids::noise(37 * 23, 21, 1000), two = Grids::noise(37 * 23 * 2, 22, 1e-3f), rows = Grids::noise(750, 23, 1e6f);
  std::vector<float> turns = Grids::noise(120, 24);
  for (float& x : turns) x = std::floor(x * 1024) / 1024;  // what a half holds
  std::vector<std::uint16_t> halves;
  for (const float x : Grids::noise(16 * 9 * 4, 25)) halves.push_back(std::uint16_t(0x1c00 + int(x * 0x2000)));
  const Film f(kFrameHeight, [&](et::Package& s) {
    const auto table = [&](U effect, U width, U height, std::uint8_t parts, std::vector<std::uint8_t> data) {
      const U t = s.grid({et::axis(width, 0, 1), et::axis(height, 0, 1)});
      s.grid_column(t, "numbers", parts, std::move(data));
      s.shader_grid(effect, "table", t, 0);
    };
    std::vector<U> effects;
    for (const int k : {0, 1, 2}) {
      effects.push_back(s.shader(At::FrameEffect, "Single", kTables));
      s.shader_value(effects.back(), "part", {k == 2 ? 1.0 : 0.0});
      if (k == 0) table(effects.back(), 37, 23, 1, et::column_data(one));
      else table(effects.back(), 37, 23, 2, et::column_data(two));
    }
    effects.push_back(s.shader(At::FrameEffect, "Halves", kTables));
    table(effects.back(), 16, 9, 4, et::column_data(halves));
    const U e = s.shader(At::FrameEffect, "Rows", kTables);
    effects.push_back(e);
    s.shader_value(e, "x", {0.375});
    for (U k = 0; k < 250; ++k) s.shader_value(e, "rows", {rows[3 * k], rows[3 * k + 1], rows[3 * k + 2]}, k);
    table(e, 37, 23, 1, et::column_data(one));
    for (U k = 0; k < 33; ++k) s.shader_value(e, "flags", {k % 5 == 1 ? 1.0 : 0.0}, k);
    for (U k = 0; k < 40; ++k) s.shader_value(e, "turns", {turns[3 * k], turns[3 * k + 1], turns[3 * k + 2]}, k);
    for (U k = 0; k < 70; ++k) s.shader_value(e, "whole", {double(k) - 30}, k);
    s.pkg->composition->effects = effects;
  });
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, f.package);
  const auto bytes = [](float v) {
    const U b = std::bit_cast<U>(v);
    return Pixel{float(b & 255) / 256, float(b >> 8 & 255) / 256, float(b >> 16 & 255) / 256, float(b >> 24) / 256};
  };
  for (std::size_t k = 0; k < 5; ++k) {
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now, 0, f));
    ASSERT_EQ(now.picture.size(), kWide * kHigh);
    std::size_t wrong = 0;
    for (U y = 0; y < kHigh; ++y)
      for (U x = 0; x < kWide; ++x) {
        const std::size_t at = y % 23 * 37 + x % 37, h = (y % 9 * 16 + x % 16) * 4, n = x + kWide * y;
        const Pixel want = k == 0   ? bytes(one[at])
                           : k < 3  ? bytes(two[2 * at + (k == 2 ? 1 : 0)])
                           : k == 3 ? Pixel{eval::half_value(halves[h]), eval::half_value(halves[h + 1]), eval::half_value(halves[h + 2]), eval::half_value(halves[h + 3])}
                           : y % 3 == 0 ? bytes(rows[3 * (n % 250) + n % 3])
                                        : Pixel{turns[6 * (n % 20) + 3 * (n % 2) + n % 3], float(n % 70) - 30, n % 33 % 5 == 1 ? 1.0f : 0.0f, 0.375f};
        wrong += now.picture[n] != want;
      }
    EXPECT_EQ(wrong, 0u) << "effect " << k;
  }
  EXPECT_TRUE(tk::noErrors(*device));
}

TEST(PackageGpu, APictureIsTheSameDrawnInParts) {
  const Film& f = film();
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device);
  Drawer::Drawn whole, parts;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(5, whole));
  ASSERT_NO_FATAL_FAILURE(drawer.draw(5, parts, 1000));
  EXPECT_GT(parts.passes, whole.passes);
  EXPECT_TRUE(tk::noErrors(*device));
  PLD_GPU_COMPARES_KERNEL_BYTES(*device);
  EXPECT_EQ(parts.picture, whole.picture);
}

TEST(PackageGpu, AShaderTooMuchForTheDeviceIsRefusedByName) {
  // The thinnest strip of a Mac's picture is held to 25 ms at 600 fs an operation: 54 million at a pixel of this width.
  ASSERT_TRUE(film().package) << film().error;
  PLD_GPU_OPEN(device, tk::options());
  for (const std::uint64_t operations : {50'000'000, 60'000'000}) {
    Film costly = film();
    const auto package = std::make_shared<Package>(*costly.package);
    Shader& shader = const_cast<Shader&>(package->shaders()[std::size_t(package->find(*costly.frame->effects[0]))]);
    S::BakedShaderT row;
    shader.row->UnPackTo(&row);
    row.operations = operations;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::BakedShader::Pack(b, &row));
    const auto bytes = std::make_shared<const flatbuffers::DetachedBuffer>(b.Release());
    shader.row = {bytes, flatbuffers::GetRoot<S::BakedShader>(bytes->data())};
    costly.package = package;
    Drawer drawer(*device, package);
    std::string why;
    Drawer::Drawn out;
    out.refused = &why;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(1, out, 0, costly));
    if (operations == 50'000'000 || device->deviceClass() != gpu::DeviceClass::AppleTile) EXPECT_EQ(why, "");
    else EXPECT_NE(why.find("the shader \"Backdrop\" may take 60000000 operations"), why.npos) << why;
  }
  EXPECT_TRUE(tk::noErrors(*device));
}

TEST(PackageGpu, TwoShotsOfOneShaderKeepTheirOwnCode) {
  // The frame's height is in the code and not in what a call names.
  const Film& f = film();
  const Film tall(2 * kFrameHeight);
  ASSERT_TRUE(f.package && tall.package) << f.error << tall.error;
  ASSERT_EQ(f.frame->effects[0]->program, tall.frame->effects[0]->program);
  const std::shared_ptr<const Package> both[] = {f.package, tall.package};
  PLD_GPU_OPEN(device, tk::options());
  Drawer apart(*device, tall.package), joined(*device, Package::join(both));
  for (const Film* shot : {&f, &tall}) {
    Drawer::Drawn alone, among;
    ASSERT_NO_FATAL_FAILURE((shot == &tall ? apart : joined).draw(1, alone, 0, *shot));
    ASSERT_NO_FATAL_FAILURE(joined.draw(1, among, 0, *shot));
    PLD_GPU_COMPARES_KERNEL_BYTES(*device);
    EXPECT_EQ(among.picture, alone.picture);
  }
  Drawer::Drawn small, large;
  ASSERT_NO_FATAL_FAILURE(joined.draw(1, small, 0, f));
  ASSERT_NO_FATAL_FAILURE(joined.draw(1, large, 0, tall));
  EXPECT_NE(small.picture, large.picture);
  EXPECT_TRUE(tk::noErrors(*device));
}

// ---- Several passes ----

TEST(PackagePasses, HowOftenAShaderRunsIsInThePlanAndInNoKey) {
  const Film& f = passes_film();
  ASSERT_TRUE(f.package) << f.error;
  const auto r = registry(f.package);
  const auto at = [&](U width, U height) { return build_today(*f.frame, *r, {{OutputKind::Rgba8}}, {}, {}, {}, passes_at(f, width, height)); };
  const auto small = at(kWide, kHigh), large = at(1920, 1080), unasked = build_today(*f.frame, *r, {{OutputKind::Rgba8}});
  ASSERT_TRUE(small.graph && large.graph && unasked.graph);
  EXPECT_EQ(frame_key(*small.graph), frame_key(*large.graph));
  EXPECT_EQ(frame_key(*small.graph), frame_key(*unasked.graph));
  EXPECT_NE(canonical(*small.graph).shape.hash, canonical(*large.graph).shape.hash);
  EXPECT_EQ(canonical(*small.graph).shape.hash, canonical(*at(kWide, kHigh).graph).shape.hash);
  const auto count = [&](std::size_t effect, U width, U height) { return f.package->passes(*f.frame->effects[effect], width, height, kFrameHeight)->each.size(); };
  EXPECT_FALSE(f.package->passes(*f.frame->effects[0], kWide, kHigh, kFrameHeight));
  EXPECT_EQ(count(1, kWide, kHigh), 8u);  // 64, 32, ... 1 after the first
  EXPECT_EQ(count(1, 1920, 1080), 12u);
  EXPECT_EQ(count(2, kWide, kHigh), 7u);  // a unit is 6.75 pixels, and 135
  EXPECT_EQ(count(2, 1920, 1080), 17u);
}

TEST(PackageGpu, APictureInPassesIsWhatTheCheckerReadsInTheCode) {
  const Film& f = passes_film();
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*device);
  Drawer drawer(*device, f.package);
  Drawer::Drawn before;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(1, before, 0, f));
  for (const std::size_t k : {1, 2, 3, 4}) {
    Drawer::Drawn now;
    ASSERT_NO_FATAL_FAILURE(drawer.draw(k + 1, now, 0, f));
    ASSERT_EQ(now.picture.size(), before.picture.size());
    if (k == 4) {  // the same by a shader for each step, bit for bit
      EXPECT_EQ(now.picture, before.picture);
      break;
    }
    Picture want;
    if (k == 2) {  // its values are in memory, which the checker's reading has no part of: what it does is a blur of the light
      double sums[3] = {}, light[3] = {};
      for (std::size_t p = 0; p < now.picture.size(); ++p)
        for (std::size_t c = 0; c < 3; ++c) sums[c] += now.picture[p][c] - before.picture[p][c], light[c] += before.picture[p][c];
      const double weight[3] = {0.5, 0.25, 0.125};
      for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(sums[c] / light[c], weight[c], 0.05 * weight[c]);
      EXPECT_NE(now.picture, before.picture);
    } else {
      want = values_of(Read(f.frame->effects[k], f).all(kWide, kHigh, &before.picture));
      const Off o = off(now.picture, want, 0);
      EXPECT_LE(o.by, 1.0) << "effect " << k << " at " << o.at;
    }
    before = std::move(now);
  }
  // It holds something: a pattern that grew, and cells that live.
  double grown = 0, cells = 0;
  for (const Pixel& p : before.picture) grown += p[1] > 0.05 && p[1] < 0.95, cells += p[2];
  EXPECT_GT(grown, 100);
  EXPECT_GT(cells, 100);
  EXPECT_LT(cells, kWide * kHigh);
  EXPECT_TRUE(tk::noErrors(*device));
}

// By hand: what a frame of many passes takes of the processor and of the GPU.
TEST(PackageGpu, DISABLED_WhatPassesTake) {
  PLD_GPU_OPEN(device, tk::options());
  for (const U steps : {1u, 64u, 1024u, 4096u}) {
    const Film f(kFrameHeight, [&](et::Package& s) { Film::grown(s, steps, 448, 252); });
    ASSERT_TRUE(f.package) << f.error;
    Drawer drawer(*device, f.package);
    std::vector<Drawer::Drawn> all(7);
    for (auto& one : all) ASSERT_NO_FATAL_FAILURE(drawer.draw(1, one, 0, f));
    const auto middle = [&](double Drawer::Drawn::* of) {
      std::vector<double> v;
      for (const auto& one : all) v.push_back(one.*of);
      std::nth_element(v.begin(), v.begin() + 3, v.end());
      return v[3];
    };
    std::printf("%4u passes: plan %.2f, make %.2f, record %.2f, GPU %.2f ms\n", steps, middle(&Drawer::Drawn::plan_ms), middle(&Drawer::Drawn::make_ms), middle(&Drawer::Drawn::record_ms),
                middle(&Drawer::Drawn::gpu_ms));
  }
}

TEST(PackageGpu, APictureInPassesIsTheSameDrawnInParts) {
  const Film& f = passes_film();
  ASSERT_TRUE(f.package) << f.error;
  PLD_GPU_OPEN(device, tk::options());
  Drawer drawer(*device, f.package);
  Drawer::Drawn whole, parts;
  ASSERT_NO_FATAL_FAILURE(drawer.draw(4, whole, 0, f));
  ASSERT_NO_FATAL_FAILURE(drawer.draw(4, parts, 1000, f));
  EXPECT_EQ(whole.passes, 1u + 8 + 7 + kSteps + 5 + 1);
  EXPECT_GT(parts.passes, whole.passes);
  EXPECT_TRUE(tk::noErrors(*device));
  PLD_GPU_COMPARES_KERNEL_BYTES(*device);
  EXPECT_EQ(parts.picture, whole.picture);
}

}  // namespace
}  // namespace palladion::render::package
