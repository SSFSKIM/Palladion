// The delegate's Tier-1 half on every backend this host has, under its validation (FD2: zero
// backend errors): a package holding K9.b's Tier-1 elements (tier1_package.h), built by the
// daemon's build, rendered through render_frames as the daemon's jobs render.
//   - The elements render, and the entity buffer maps known pixels to their nodes: the lit
//     surface, the in-world card's text, the screen label, the glyphs of a screen equation.
//     Same-host identity holds over them: replay, 1 to 3 frames in flight (over a hold, and over
//     distinct frames rendered each), oracle mode.
//   - The lit surface under each expression evaluator, chosen by preset (`preview`: tape,
//     `master-1080p`: kernel).
//   - Both transparency variants on Metal (a preset that lists only `abuf_px_cs` beside the
//     built-in `tile`), bit-identical; Vulkan resolves `abuf_px_cs`.
//   - Scrambling the order of the nodes changes the entity ids, never the node a pixel maps to.
//   - A typeset node that declares glyphs draws as the same node without them.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "gpu_devices.h"
#include "palladion/render/delegate/delegate.h"
#include "tier1_package.h"

namespace dl = palladion::render::delegate;
namespace rhi = palladion::rhi;
namespace ir = palladion::ir;
namespace fr = palladion::render::frame;

namespace {

using namespace palladion::render::delegate::test;

constexpr std::uint32_t kW = 320, kH = 180;
constexpr std::int64_t kMoving = 6;  // frames of the moving package: more than 3 in flight

struct Frame {
  ir::Hash key;
  std::vector<std::uint8_t> rgba;
  std::vector<std::uint32_t> entity;
};

rhi::ResolvedPreset builtin(rhi::Device& dev, const char* name) {
  std::string error;
  auto p = dl::resolve_builtin(name, dev.caps(), kW, kH, &error);
  if (!p) throw std::runtime_error(error);
  return std::move(*p);
}

// `preview` with its Metal line for tier1.transparency replaced by {variant}: a preset carries
// its own lines (FD8), so it fixes the variant as a built-in preset fixes `tile`.
std::optional<rhi::ResolvedPreset> with_transparency(rhi::Device& dev, const char* variant) {
  std::optional<S::PresetT> p = rhi::builtinPreset("preview", dl::registry());
  p->settings->output_width = kW;
  p->settings->output_height = kH;
  for (auto& line : p->preferences)
    if (line->pass == "tier1.transparency" && line->backend == S::Backend::Metal) line->variants = {variant};
  std::string error;
  auto r = rhi::resolvePreset(*p, dl::registry(), dev.caps(), &error);
  EXPECT_TRUE(r) << error;
  return r;
}

// Frame 0 of `package` (frames 0 and 1 rendered; 1 holds, so it is reused).
Frame render(rhi::Device& dev, const std::vector<std::uint8_t>& package, rhi::ResolvedPreset preset,
             std::uint32_t slots = 0) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
  if (!pkg) throw std::runtime_error("the package does not open");
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 2;
  dl::RenderDelegate delegate(dev, std::move(preset), o);
  Frame f;
  const std::int64_t frames[] = {0, 1};
  const dl::RenderStats stats = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& r) {
    if (r.frame != 0) return;
    f.key = r.frame_key;
    f.rgba = r.pixels().rgba8;
    f.entity = r.pixels().entity;
  }, true, true);
  EXPECT_EQ(stats.rendered, 1u) << "the hold renders once";
  EXPECT_EQ(f.entity.size(), std::size_t(kW) * kH);
  return f;
}

// Every frame of `package` in order, each through the frame entry point (reuse off), with
// `slots` frames in flight.
std::vector<Frame> render_all(rhi::Device& dev, const std::vector<std::uint8_t>& package, rhi::ResolvedPreset preset,
                              std::uint32_t slots) {
  ir::Diagnostics d;
  auto pkg = dl::PackageFrames::open(std::vector<std::uint8_t>(package), d);
  if (!pkg) throw std::runtime_error("the package does not open");
  fr::FrameOptions o;
  o.slots = slots;
  o.worker_threads = 2;
  dl::RenderDelegate delegate(dev, std::move(preset), o);
  std::vector<std::int64_t> frames;
  for (std::int64_t f = 0; f < pkg->frame_count(); ++f) frames.push_back(f);
  std::vector<Frame> out(frames.size());
  const dl::RenderStats stats = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& r) {
    out[std::size_t(r.frame)] = {r.frame_key, r.pixels().rgba8, r.pixels().entity};
  }, true, false);
  EXPECT_EQ(stats.rendered, frames.size()) << "reuse is off";
  return out;
}

// The package's entity id of the node keyed `key` (FD5: entry i + 1 names node i).
std::uint32_t entity_of(const std::vector<std::uint8_t>& package, const char* key) {
  ir::Diagnostics d;
  auto c = ir::parse_container(package, ir::Verify::Full, d);
  const auto* nodes = c->package()->composition()->nodes();
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (nodes->Get(i)->key() && nodes->Get(i)->key()->str() == key) return i + 1;
  throw std::runtime_error(std::string("no node keyed ") + key);
}

// Per pixel, the node id and sub-element its entity names in the package (0, -1 for none).
std::vector<std::pair<std::uint64_t, std::int32_t>> node_map(const std::vector<std::uint8_t>& package,
                                                             const std::vector<std::uint32_t>& entity) {
  ir::Diagnostics d;
  auto c = ir::parse_container(package, ir::Verify::Full, d);
  const auto* entities = c->package()->entities();
  std::vector<std::pair<std::uint64_t, std::int32_t>> out;
  for (std::uint32_t e : entity) {
    if (e == 0 || e >= entities->size()) {
      out.emplace_back(0, -1);
      continue;
    }
    out.emplace_back(entities->Get(e)->node_id(), entities->Get(e)->sub_element());
  }
  return out;
}

// How many pixels hold one of `ids`, and how many of those lie outside `box` (fractions).
std::pair<std::size_t, std::size_t> where(const Frame& f, const std::set<std::uint32_t>& ids, std::array<double, 4> box) {
  std::size_t in = 0, out = 0;
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x) {
      if (!ids.count(f.entity[std::size_t(y) * kW + x])) continue;
      const double fx = (x + 0.5) / kW, fy = (y + 0.5) / kH;
      (fx >= box[0] && fx <= box[2] && fy >= box[1] && fy <= box[3] ? in : out) += 1;
    }
  return {in, out};
}

int brightness(const Frame& f, std::array<double, 2> at) {
  const std::size_t p = (std::size_t(at[1] * kH) * kW + std::size_t(at[0] * kW)) * 4;
  return int(f.rgba[p]) + f.rgba[p + 1] + f.rgba[p + 2];
}

std::uint32_t entity_at(const Frame& f, std::array<double, 2> at) {
  return f.entity[std::size_t(at[1] * kH) * kW + std::size_t(at[0] * kW)];
}

// The largest difference of one 8-bit code over the colour channels, and how many pixels differ
// by more than one code.
std::pair<int, std::size_t> difference(const Frame& a, const Frame& b) {
  int most = 0;
  std::size_t beyond1 = 0;
  for (std::size_t p = 0; p < std::size_t(kW) * kH; ++p) {
    int d = 0;
    for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a.rgba[p * 4 + c]) - int(b.rgba[p * 4 + c])));
    most = std::max(most, d);
    beyond1 += d > 1;
  }
  return {most, beyond1};
}

#define FOR_EACH_DEVICE(dev)                                                   \
  for (rhi::Backend backend : backends())                                      \
    if (auto dev = device(backend); !dev) {                                    \
      if (required(backend)) ADD_FAILURE() << "no " << rhi::backendName(backend) << " device"; \
    } else

TEST(Tier1Gpu, TheFixturesElementsRenderAndKnownPixelsMapToTheirNodes) {
  const auto package = tier1_package();
  const auto unlit = tier1_package({.lit = false});
  const auto moving = tier1_package({.moving = kMoving});
  const std::uint32_t surface = entity_of(package, kSurface.key), card_text = entity_of(package, kCardText.key),
                      label = entity_of(package, kLabel.key), equation = entity_of(package, kEquation.key);
  std::set<std::uint32_t> glyphs;
  for (std::uint32_t e = equation + 1; e < equation + 1 + equation_keys().size(); ++e) glyphs.insert(e);
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(backend));
    const Frame f = render(*dev, package, builtin(*dev, "preview"));
    // The surface fills the frame's centre, lit: without the light it is black.
    EXPECT_EQ(entity_at(f, kSurfaceCentre), surface);
    EXPECT_GT(brightness(f, kSurfaceCentre), 60);
    const Frame dark = render(*dev, unlit, builtin(*dev, "preview"));
    EXPECT_EQ(entity_at(dark, kSurfaceCentre), entity_of(unlit, kSurface.key));
    EXPECT_LT(brightness(dark, kSurfaceCentre), brightness(f, kSurfaceCentre) / 4);
    // Shaded by its normals: across the middle of the surface the wave shows.
    int lo = 999, hi = 0;
    for (double x = 0.32; x < 0.68; x += 0.01) {
      lo = std::min(lo, brightness(f, {x, 0.5}));
      hi = std::max(hi, brightness(f, {x, 0.5}));
    }
    EXPECT_GT(hi - lo, 40) << "flat shading";
    // The card's text, the label and the equation's glyphs each ink their place and only it;
    // the equation draws through its glyphs, never as itself.
    for (const auto& [ids, box, what] :
         {std::tuple{std::set<std::uint32_t>{card_text}, kCardTextBox, "card text"},
          std::tuple{std::set<std::uint32_t>{label}, kLabelBox, "label"},
          std::tuple{glyphs, kEquationBox, "glyphs"}}) {
      const auto [in, out] = where(f, ids, box);
      EXPECT_GT(in, 20u) << what;
      EXPECT_EQ(out, 0u) << what;
    }
    EXPECT_EQ(where(f, {equation}, {0, 0, 1, 1}).first, 0u);
    std::set<std::uint32_t> glyphs_seen;
    for (std::uint32_t e : f.entity)
      if (glyphs.count(e)) glyphs_seen.insert(e);
    EXPECT_EQ(glyphs_seen.size(), glyphs.size()) << "every glyph inks some pixel";

    // Same-host identity: replay, frames in flight, oracle mode.
    const Frame again = render(*dev, package, builtin(*dev, "preview"));
    EXPECT_EQ(again.rgba, f.rgba) << "replay";
    EXPECT_EQ(again.entity, f.entity) << "replay";
    for (std::uint32_t slots : {1u, 2u, 3u}) EXPECT_EQ(render(*dev, package, builtin(*dev, "preview"), slots).rgba, f.rgba) << slots;
    // Distinct frames in flight at once: each delivered frame equals the one-slot result, so a
    // Tier-1 resource the next in-flight frame overwrites before this one resolves shows.
    const std::vector<Frame> one = render_all(*dev, moving, builtin(*dev, "preview"), 1);
    ASSERT_EQ(one.size(), std::size_t(kMoving));
    for (std::size_t i = 1; i < one.size(); ++i) {
      EXPECT_NE(one[i].key, one[i - 1].key) << "frame " << i << " repeats the one before it";
      EXPECT_NE(one[i].rgba, one[i - 1].rgba) << "frame " << i << " looks like the one before it";
    }
    for (std::uint32_t slots : {2u, 3u}) {
      const std::vector<Frame> many = render_all(*dev, moving, builtin(*dev, "preview"), slots);
      ASSERT_EQ(many.size(), one.size());
      for (std::size_t i = 0; i < one.size(); ++i) {
        EXPECT_EQ(many[i].rgba, one[i].rgba) << slots << " in flight, frame " << i;
        EXPECT_EQ(many[i].entity, one[i].entity) << slots << " in flight, frame " << i;
      }
    }
    auto oracle = device(backend, rhi::SyncMode::Oracle);
    ASSERT_NE(oracle, nullptr);
    const Frame o = render(*oracle, package, builtin(*oracle, "preview"), 1);
    EXPECT_EQ(o.rgba, f.rgba) << "derived against oracle mode";
    EXPECT_EQ(o.entity, f.entity) << "derived against oracle mode";
    EXPECT_EQ(dev->errorCount(), 0u);
    EXPECT_EQ(oracle->errorCount(), 0u);
  }
}

TEST(Tier1Gpu, TheLitSurfaceUnderEachExpressionEvaluatorByPreset) {
  const auto package = tier1_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(backend));
    const rhi::ResolvedPreset tape = builtin(*dev, "preview"), kernel = builtin(*dev, "master-1080p");
    ASSERT_EQ(tape.table.settings->expr_evaluator, S::ExprEvaluator::Tape);
    ASSERT_EQ(kernel.table.settings->expr_evaluator, S::ExprEvaluator::Kernel);
    EXPECT_NE(tape.key, kernel.key) << "the evaluator is in the preset key";
    const Frame a = render(*dev, package, tape), b = render(*dev, package, kernel);
    EXPECT_EQ(a.key, b.key) << "one snapshot";
    EXPECT_GT(brightness(b, kSurfaceCentre), 60);
    // K8's bar between the evaluators (S5), as K6.b's frame test holds it.
    const auto [most, beyond1] = difference(a, b);
    EXPECT_LE(beyond1, std::size_t(kW) * kH / 1000) << "largest difference " << most;
    EXPECT_LE(most, 8);
    EXPECT_EQ(a.entity, b.entity);
    std::printf("[ evaluators ] %s: largest difference %d code(s), %zu pixels beyond one\n", rhi::backendName(backend), most,
                beyond1);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST(Tier1Gpu, BothTransparencyVariantsOnMetalAndAbufOnVulkan) {
  const auto package = tier1_package({.surface_opacity = 0.6}), opaque = tier1_package();
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(backend));
    const rhi::ResolvedPreset standard = builtin(*dev, "preview");
    // Translucent over the black background: darker than the opaque surface, and its pixel.
    const Frame t = render(*dev, package, standard);
    EXPECT_EQ(entity_at(t, kSurfaceCentre), entity_of(package, kSurface.key));
    EXPECT_LT(brightness(t, kSurfaceCentre) * 10, brightness(render(*dev, opaque, standard), kSurfaceCentre) * 9);
    const auto* tile = dl::registry().find("tier1.transparency", "tile");
    ASSERT_NE(tile, nullptr);
    if (backend == rhi::Backend::Vulkan || !rhi::VariantRegistry::supports(dev->caps(), *tile)) {
      EXPECT_EQ(standard.variant("tier1.transparency"), "abuf_px_cs");
      continue;
    }
    EXPECT_EQ(standard.variant("tier1.transparency"), "tile");
    const auto abuf = with_transparency(*dev, "abuf_px_cs");
    ASSERT_TRUE(abuf);
    EXPECT_EQ(abuf->variant("tier1.transparency"), "abuf_px_cs");
    EXPECT_NE(abuf->key, standard.key) << "the variant is in the preset key";
    const Frame a = render(*dev, package, *abuf);
    EXPECT_EQ(t.rgba, a.rgba) << "tile and abuf_px_cs are bit-identical (K6.b)";
    EXPECT_EQ(t.entity, a.entity);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST(Tier1Gpu, ScramblingTheNodesChangesEntityIdsButNotTheNodeAPixelMapsTo) {
  const auto a = tier1_package(), b = tier1_package({.scrambled = true});
  ASSERT_NE(entity_of(a, kSurface.key), entity_of(b, kSurface.key)) << "the scramble moved the nodes";
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(backend));
    const Frame fa = render(*dev, a, builtin(*dev, "preview")), fb = render(*dev, b, builtin(*dev, "preview"));
    EXPECT_NE(fa.entity, fb.entity) << "the ids differ";
    const auto ma = node_map(a, fa.entity), mb = node_map(b, fb.entity);
    std::size_t differ = 0;
    for (std::size_t p = 0; p < ma.size(); ++p) differ += ma[p] != mb[p];
    EXPECT_EQ(differ, 0u) << "pixels mapped to another node or sub-element";
    std::set<std::pair<std::uint64_t, std::int32_t>> nodes(ma.begin(), ma.end());
    EXPECT_GE(nodes.size(), 1u + 3u + equation_keys().size()) << "none, surface, card text, label and every glyph";
    const auto [most, beyond1] = difference(fa, fb);
    EXPECT_LE(most, 1) << "the same picture";
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

TEST(Tier1Gpu, AnEquationThatDeclaresGlyphsDrawsAsTheEquationWithout) {
  const auto split = tier1_package(), whole = tier1_package({.glyphs = false});
  FOR_EACH_DEVICE(dev) {
    SCOPED_TRACE(rhi::backendName(backend));
    const Frame s = render(*dev, split, builtin(*dev, "preview")), w = render(*dev, whole, builtin(*dev, "preview"));
    const auto [most, beyond1] = difference(s, w);
    EXPECT_LE(most, 1) << beyond1 << " pixels beyond one code";
    std::printf("[ glyphs ] %s: largest difference %d code(s) against the whole equation\n", rhi::backendName(backend), most);
    EXPECT_EQ(dev->errorCount(), 0u);
  }
}

}  // namespace
