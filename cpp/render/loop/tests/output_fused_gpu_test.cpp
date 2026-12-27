// The composite and an output kind in one pass (fused_outputs.h) on a GPU: at every extent, cut and set of inputs, the
// form writes the bytes that engine.composite and then the output kind write on the same device. The inputs are fixture
// producers of a view and an overlay whose pixels take every branch of the composite's arithmetic.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <set>

#include "output_planes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using namespace test;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;

struct ViewPush {
  A store;
  U width, height, records, pad;
  A ow, s, edge;
};
struct OverlayPush {
  A records;
  U width, height;
  A tiles;
  U shift = 0, pad = 0;
};
static_assert(sizeof(ViewPush) == check::push::check::gView::size && sizeof(OverlayPush) == check::push::check::gOverlay::size);

void producer(Registry& r, const char* kind, const char* form, const char* entry,
              std::function<void(RecordContext&, gpu::PassEncoder*)> dispatch,
              std::function<std::vector<std::vector<A>>(const SizeContext&)> outputs = {}) {
  Implementation i;
  i.kind = kind;
  i.id = std::string("check.") + entry;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {form, r.kind(kind)->ids ? kIds : "", {}};
  const auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, entry, i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "producer";
    p.cost = fixture_cost(pc);
    p.uses = {{SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs = std::move(outputs);
  i.exec.record = [dispatch](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    dispatch(c, e);
    e->end();
  };
  std::string why;
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

constexpr char kGlow[] = "check.glow source";
std::string finished_name(FusedOutput o) { return std::string("loop.finished.") + name(o); }

// With the surface kinds' two planes, or the linear ones, and engine.out.surface10 as `form` has it; the overlay as
// motion.overlay.v1, or as v2.
// `finishes`: also the finish, the forms that have it between the two, and a small picture for it.
std::shared_ptr<const RegistrySnapshot> registry(FusedOutput form, bool tiled, bool finishes = false) {
  const bool one_plane = linear(form);
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  regions::register_composite(r);
  regions::register_composite_views(r);
  register_output_forms(r);
  register_readback_forms(r);
  std::string why;
  const auto add = [&](const Implementation& i) {
    ASSERT_TRUE(r.add_implementation(i, &why)) << why;
    for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
  };
  add(output_implementation_of(OutputKind::Rgba8));
  add(output_implementation_of(OutputKind::Nv12));
  const auto surface = [&](OutputKind k) {
    const bool beside = k == OutputKind::Surface10 && wide(form);
    return one_plane ? linear_check(k, beside) : planes_check(k, beside);
  };
  for (OutputKind k : {OutputKind::Surface, OutputKind::Surface10}) add(surface(k));
  for (FusedOutput o : kFusedOutputs) {
    if ((one_plane ? planar(o) : linear(o)) || (bits_of(o) == 10 && wide(o) != wide(form))) continue;
    FusedForm f = fused_output(o);
    f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    if (planar(o)) f.exec = captured(std::move(f.exec), f.id, bits_of(o), 1);
    if (linear(o) || planar(o)) f.chain.back().group = surface(kind_of(o)).id;
    EXPECT_TRUE(r.add_fused(std::move(f), &why)) << why;
  }
  if (finishes) {
    register_finish(r, [&](FusedForm& f) {
      if (f.chain.size() != 3) return false;
      for (FusedOutput o : kFusedOutputs) {
        if (f.id != finished_name(o)) continue;
        if (one_plane ? planar(o) : linear(o)) return false;
        f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
        if (planar(o)) f.exec = captured(std::move(f.exec), f.id, bits_of(o), 2);
        if (linear(o) || planar(o)) f.chain.back().group = surface(kind_of(o)).id;
      }
      return true;
    });
    NodeKind k = *r.kind(kFinishSource);
    k.id = kGlow, k.inputs.clear(), k.params.clear();
    EXPECT_TRUE(r.add_kind(std::move(k), &why)) << why;
    producer(r, kGlow, kGlowSource, "csGlow", [](RecordContext& c, gpu::PassEncoder* e) {
      const OverlayPush p{e->address(c.uses[0][0]), U(glow_source_bytes(c.width, c.height) / 12), 1, 0};
      e->dispatch(c.pipelines[0], &p, sizeof p, (p.width + 63) / 64);
    }, [](const SizeContext& c) { return std::vector<std::vector<A>>{{glow_source_bytes(c.width, c.height)}, {}}; });
  }
  producer(r, "engine.view3d", kStoredView, "csView", [](RecordContext& c, gpu::PassEncoder* e) {
    const auto& u = c.uses[0];
    const ViewPush p{e->address(u[3]), c.width, c.height, c.width * c.height, 0, e->handle(u[0]), e->handle(u[1]), e->handle(u[2])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  });
  if (tiled) {
    producer(r, "engine.overlay2d", regions::kOverlayTiled, "csOverlayTiled", [](RecordContext& c, gpu::PassEncoder* e) {
      const auto& u = c.uses[0];
      const OverlayPush p{e->address(u[regions::OverlayPixels]), c.width, c.height, e->address(u[regions::OverlayTiles])};
      e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 15) / 16, (c.height + 15) / 16);
    }, [](const SizeContext& c) {
      return std::vector<std::vector<A>>{{regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}};
    });
    return r.freeze();
  }
  producer(r, "engine.overlay2d", regions::kOverlay, "csOverlay", [](RecordContext& c, gpu::PassEncoder* e) {
    const OverlayPush p{e->address(c.uses[0][0]), c.width, c.height, 0};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  });
  return r.freeze();
}

struct Inputs {
  bool view, overlay;
  const char* transform;
  const char* output = "sRGB";
  float background = 0;  // grey, sRGB-encoded
  bool finish = false;
};

std::shared_ptr<const scene::FrameDescription> describe(const Inputs& in, U width, U height) {
  scene::DescriptionBuilder b;
  if (in.view) {
    scene::View v;
    v.frame_size = {float(width), float(height)};
    constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    v.steps.push_back({identity, schema::Projection::Perspective, 1, 0, .1f, 100.f});
    b.view(v);
    scene::Draw3 m;
    m.domain = schema::RadiometricDomain::SceneReferred;
    m.model.push_back(identity);
    b.draw3(m);
  }
  if (in.background > 0) {
    scene::View v;
    v.background = {in.background, in.background, in.background};
    v.frame_size = {float(width), float(height)};
    b.view(v);
  }
  if (in.overlay) b.overlay_step({scene::Draw2{}});
  return b.finish();
}

// The bytes of one frame's output, by the form or by the chain it replaces.
void frame(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
           FusedOutput form, const Inputs& in, U width, U height, A dispatch_ns, bool fused, std::vector<std::uint8_t>& out, U& chunks) {
  std::vector<std::uint8_t> cells;
  auto p = builtin_preset("preview", *reg);
  ASSERT_TRUE(p);
  p->settings->output_width = width;
  p->settings->output_height = height;
  p->settings->shutter_steps = 1;
  p->settings->view_transform = in.transform;
  p->settings->output_transform = in.output;
  const auto tune = [&](const char* name, A value) {
    std::erase_if(p->tuning->entries, [&](const auto& e) { return e->name == name; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = name;
    t->value = value;
    p->tuning->entries.push_back(std::move(t));
  };
  if (dispatch_ns) tune("dispatch_ns", dispatch_ns);
  tune("unfused", !fused);
  std::string why;
  const auto preset = resolve_preset(*p, *reg, dev.deviceClass(), dev.facts(), &why);
  ASSERT_TRUE(preset) << why;
  auto desc = describe(in, width, height);
  FinishBy finish;
  if (in.finish) {
    auto d = std::make_shared<scene::FrameDescription>(*desc);
    auto its = std::make_shared<scene::Finish>();
    its->exposure = 1.5f;
    d->finish = its, d->above_white = true;
    desc = d;
    finish = [&](GraphBuilder& b, NodeRef light, const auto&, const std::optional<Seen>& seen, auto) {
      Finish f;
      f.exposure = 1.5f, f.bloom = .2f, f.bloom_from = .6f, f.contrast = 1.2f, f.saturation = 1.1f, f.grain = .01f, f.vignette = .4f;
      std::optional<NodeRef> fixed;
      if (seen && seen->overlay.from == Input::From::Node) fixed = seen->overlay.node;
      return add_finish(b, light, b.add(kGlow, {}, {}), fixed, f, {.grain_seed = 7, .above_white = true, .bits = bits_of(form), .look = in.view ? 1u : 0u});
    };
  }
  const auto built = build_today(*desc, *reg, {{kind_of(form)}, false, false}, {}, {}, {}, {}, nullptr, finish);
  ASSERT_TRUE(built.graph) << built.errors.at(0).message;
  const Canonical canon = canonical(*built.graph);
  const Lowered lowered = lower(canon.shape, *preset, *reg);
  ASSERT_TRUE(lowered.plan) << lowered.error;
  const regions::CompositeFrame data(*desc, *p->settings);
  LocalResolver resolver(dev, dev.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = lowered.plan.get();
  ctx.registry = reg;
  ctx.preset = &*preset;
  ctx.resolver = &resolver;
  ctx.pipelines = pl;
  ctx.device = &dev;
  ctx.frame = &data;
  ctx.count_dispatches = true;
  const Instantiated inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  const Unit& unit = inst.instance->units[0];
  std::set<std::string> ran;
  chunks = 0;
  const std::string one = in.finish ? finished_name(form) : name(form);
  U coding = 0;  // the pass that writes the output, after those of the finish
  for (int count = 0; count < 2; ++count)
    for (const PassSite& s : unit.passes)
      if (s.kind == PassSite::Kind::Work) {
        const std::string& id = inst.instance->works[s.work].implementation;
        ran.insert(id);
        if (id != one) continue;
        if (count) chunks += s.tmpl == coding;
        else if (!planar(form)) coding = std::max(coding, U(s.tmpl));
      }
  ASSERT_EQ(ran.contains(one), fused);
  ASSERT_EQ(ran.contains("motion.composite"), !fused);
  auto a = dev.admit(dev.frameBudget(), unit.reservation);
  ASSERT_TRUE(a.frame) << a.what;
  ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
  auto rec = dev.record(a.frame, unit.graph, unit.bindings, unit.labels);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  ASSERT_TRUE(record(*inst.instance, 0, *rec, dev, ctx, &why)) << why;
  out.clear();
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    for (U i = 0; i < unit.slots.size(); ++i) {
      if (unit.graph.slots[i].memory != gpu::Memory::Readback) continue;
      const auto bytes = raw->readback(i);
      if (bytes.empty()) continue;
      auto& to = unit.slots[i].role == SlotSite::Role::Product ? out : cells;
      to.resize(bytes.size());
      std::memcpy(to.data(), bytes.data(), bytes.size());
    }
  });
  std::vector<gpu::SegmentRef> segs;
  for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
  const auto serial = dev.submit(segs);
  ASSERT_NE(serial, 0u) << rec->refusal();
  dev.wait(serial);
  a.frame->release();
  // Over a stored view the form's groups are squares.
  if (planar(form)) {
    EXPECT_EQ(fold_row_cells(kPlaneCells, std::as_bytes(std::span(cells)), width, height).small,
              small_of(out, width, height, bits_of(form), true));
  } else if (linear(form)) {
    const auto& of = fused && in.view && !wide(form) ? kSquareCells : kWideCells;
    EXPECT_TRUE(cells == cells_of(out, width, height, bits_of(form), of));
    EXPECT_EQ(fold_row_cells(of, std::as_bytes(std::span(cells)), width, height).small, small_of(out, width, height, bits_of(form)));
  }
}

// A linear plane without what its rows hold past the even width, which is unspecified.
std::vector<std::uint8_t> tight(const std::vector<std::uint8_t>& plane, FusedOutput form, U width, U height) {
  const Extent e = even_extent(width, height);
  const U bits = bits_of(form), pitch = surface_pitch(width, bits), row = e.width * (bits > 8 ? 2 : 1);
  std::vector<std::uint8_t> out;
  for (std::size_t at = 0; at + pitch <= plane.size(); at += pitch)
    out.insert(out.end(), plane.begin() + at, plane.begin() + at + row);
  EXPECT_EQ(out.size(), std::size_t(row) * e.height * 3 / 2);
  return out;
}

TEST(FusedOutputsGpu, EveryFormWritesTheChainsBytes) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  // Whole words, straddling words, padded columns and rows, a frame of one block; a background alone has no input.
  constexpr std::pair<U, U> extents[] = {{128, 72}, {1366, 35}, {1367, 37}, {1368, 11}, {65, 33}, {1, 1}, {2, 2}, {130, 7}, {17, 9}};
  constexpr Inputs inputs[] = {{true, true, "AgX"}, {true, false, "AgX"}, {false, true, "AgX"}, {false, false, "AgX"},
                               {true, true, "test:reinhard-w4"}};
  for (FusedOutput form : kFusedOutputs) {
    const auto reg = registry(form, false), tiled = registry(form, true);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why), tiled_pl = Pipelines::warm(*tiled, *dev, nullptr, &why);
    ASSERT_TRUE(pl && tiled_pl) << why;
    std::vector<const char*> outputs{"sRGB"};
    if (wide(form)) outputs = {"Rec.709", "Display P3"};
    if (form == FusedOutput::LinearWide) outputs.push_back("PQ");  // the chain's in two planes
    for (const char* output : outputs) for (Inputs in : inputs)
      for (const auto& [width, height] : extents)
        for (A ns : {0, 20'000}) {
          in.output = output;
          SCOPED_TRACE(std::string(name(form)) + " " + output + (in.view ? " view" : "") + (in.overlay ? " overlay " : " ") + in.transform + " " +
                       std::to_string(width) + "x" + std::to_string(height) + " dispatch_ns " + std::to_string(ns));
          std::vector<std::uint8_t> chain, fused;
          U chunks = 0;
          ASSERT_NO_FATAL_FAILURE(frame(*dev, reg, pl, form, in, width, height, ns, false, chain, chunks));
          ASSERT_NO_FATAL_FAILURE(frame(*dev, reg, pl, form, in, width, height, ns, true, fused, chunks));
          ASSERT_FALSE(chain.empty());
          if (linear(form)) chain = tight(chain, form, width, height), fused = tight(fused, form, width, height);
          ASSERT_EQ(fused.size(), chain.size());
          EXPECT_EQ(std::memcmp(fused.data(), chain.data(), chain.size()), 0);
          if (in.overlay) {
            std::vector<std::uint8_t> tiles;
            U same = 0;
            ASSERT_NO_FATAL_FAILURE(frame(*dev, tiled, tiled_pl, form, in, width, height, ns, true, tiles, same));
            EXPECT_EQ(same, chunks);
            if (linear(form)) tiles = tight(tiles, form, width, height);
            EXPECT_TRUE(tiles == fused) << "from the overlay's tiles";
          }
          if (ns && width >= 1366 && height > kChromaSquare) EXPECT_GT(chunks, 1u);
          if (in.view && width > 2) {  // of many colours, so that equal bytes say something
            EXPECT_GT(std::set<std::uint8_t>(chain.begin(), chain.end()).size(), 16u);
          }
        }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The same with a finish between the composite and the output.
TEST(FusedOutputsGpu, AFinishedPictureIsTheChainsWhereItIsComposedToo) {
  PLD_GPU_OPEN(dev, tk::options());
  for (FusedOutput form : kFusedOutputs) {
    if (wide(form)) continue;
    const auto reg = registry(form, false, true);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    for (Inputs in : {Inputs{true, true, "AgX"}, {true, false, "AgX"}, {false, true, "AgX"}})
      for (const auto& [width, height] : {std::pair<U, U>{128, 72}, {1366, 35}, {65, 33}, {17, 9}})
        for (A ns : {0, 20'000}) {
          in.finish = true;
          SCOPED_TRACE(std::string(name(form)) + (in.view ? " view" : "") + (in.overlay ? " overlay " : " ") + std::to_string(width) + "x" + std::to_string(height) +
                       " dispatch_ns " + std::to_string(ns));
          std::vector<std::uint8_t> chain, one;
          U chunks = 0;
          ASSERT_NO_FATAL_FAILURE(frame(*dev, reg, pl, form, in, width, height, ns, false, chain, chunks));
          ASSERT_NO_FATAL_FAILURE(frame(*dev, reg, pl, form, in, width, height, ns, true, one, chunks));
          ASSERT_FALSE(chain.empty());
          if (linear(form)) chain = tight(chain, form, width, height), one = tight(one, form, width, height);
          EXPECT_TRUE(one == chain);
          EXPECT_GT(std::set<std::uint8_t>(chain.begin(), chain.end()).size(), 16u);
        }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A drawing that adds light over what is brighter than white leaves it as bright, where an output shows more than white.
TEST(FusedOutputsGpu, AddedLightStopsAtTheBrighterOfWhiteAndWhatIsUnderIt) {
  PLD_GPU_OPEN(dev, tk::options());
  // Whether the fixture's overlay adds light to a pixel and covers none of it (shaders/loop/check.slang, inkAt).
  const auto only_light = [](U x, U y, U width) {
    const auto pcg = [](U v) {
      const U state = v * 747796405u + 2891336453u, word = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
      return (word >> 22) ^ word;
    };
    const U tile = pcg(y / 16 * 977 + x / 16), i = tile % 4 == 2 ? tile : y * width + x;
    return tile % 4 != 1 && pcg(i ^ 0x9e3779b9u) % 3 == 0 && pcg(i ^ 0x2545f491u) % 4 == 0;
  };
  constexpr U kWidth = 128, kHeight = 72;
  for (const auto& [form, output, white] : {std::tuple{FusedOutput::LinearWide, "PQ", 573u}, {FusedOutput::Linear10, "sRGB", 940u}}) {
    SCOPED_TRACE(output);
    const auto reg = registry(form, false);
    std::string why;
    const auto pl = Pipelines::warm(*reg, *dev, nullptr, &why);
    ASSERT_TRUE(pl) << why;
    for (const bool fused : {false, true}) {
      const auto luma = [&, form = form, output = output](bool overlay, std::vector<std::uint16_t>& codes) {
        std::vector<std::uint8_t> bytes;
        U chunks = 0;
        frame(*dev, reg, pl, form, {false, overlay, "AgX", output, 1.4f}, kWidth, kHeight, 0, fused, bytes, chunks);
        bytes = tight(bytes, form, kWidth, kHeight);
        codes.resize(kWidth * kHeight);
        ASSERT_GE(bytes.size(), codes.size() * 2);
        std::memcpy(codes.data(), bytes.data(), codes.size() * 2);
        for (std::uint16_t& c : codes) c >>= 6;
      };
      std::vector<std::uint16_t> under, over;
      ASSERT_NO_FATAL_FAILURE(luma(false, under));
      ASSERT_NO_FATAL_FAILURE(luma(true, over));
      EXPECT_EQ(std::set<std::uint16_t>(under.begin(), under.end()).size(), 1u);
      if (output == std::string("PQ")) EXPECT_GT(under[0], white + 50);
      else EXPECT_EQ(under[0], white);
      U lit = 0, wrong = 0;
      for (U i = 0; i < over.size(); ++i) {
        ASSERT_LE(over[i], under[i]) << i;
        if (only_light(i % kWidth, i / kWidth, kWidth)) ++lit, wrong += over[i] != under[i];
      }
      EXPECT_GT(lit, 300u);
      EXPECT_EQ(wrong, 0u) << "of " << lit;
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::loop
