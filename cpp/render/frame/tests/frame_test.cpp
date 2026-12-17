// The frame pipeline's CPU-side contract: the view-transform table, K6's diagnostic codes, and K6's
// closed-form fixtures (valid snapshots, expectations that say what their summaries say).
#include <gtest/gtest.h>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/perf/w3d.h"
#include "palladion/reference/closedform.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/regions/composite.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/shaders/pld_frame_shaders.h"

#include "../../tier0/tests/scene.h"

extern char** environ;  // the tool runs in the test's own environment (posix_spawn)

namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

const cf::Fixture& fixture(const std::string& name) {
  for (const cf::Fixture& f : cf::fixtures())
    if (f.name == name) return f;
  throw std::runtime_error("no fixture " + name);
}

int code_of(double linear) { return int(std::floor(255.0 * cf::srgb_encode(std::clamp(linear, 0.0, 1.0)) + 0.5)); }

}  // namespace

TEST(ViewTransforms, TheTableHoldsTheFormulaAndTheOpenColorIOViews) {
  ASSERT_EQ(fr::view_transforms().size(), 3u);
  const fr::ViewTransformEntry* e = fr::find_view_transform("test:reinhard-w4");
  ASSERT_NE(e, nullptr);
  EXPECT_EQ(e->kind, fr::ViewTransformKind::Formula);
  EXPECT_EQ(e->shader_id, 1u);
  uint32_t id = 2;  // composite_common.slang's ids, in the build's order
  for (const char* n : {"AgX", "ACES 2.1"}) {
    const fr::ViewTransformEntry* v = fr::find_view_transform(n);
    ASSERT_NE(v, nullptr) << n;
    EXPECT_EQ(v->kind, fr::ViewTransformKind::OpenColorIO) << n;
    EXPECT_EQ(v->shader_id, id++) << n;
    EXPECT_NE(v->definition.find("OpenColorIO "), std::string_view::npos) << v->definition;
  }
  EXPECT_EQ(fr::find_view_transform("no-such-view"), nullptr);
  // The config named from the checkout's root, so nothing generated names a local directory.
  EXPECT_NE(fr::find_view_transform("AgX")->definition.find("config cpp/render/frame/colour/agx.ocio,"), std::string_view::npos);
  EXPECT_FALSE(fr::colour_configuration_hash().is_zero());
  EXPECT_EQ(fr::reinhard_w4(4.0), 1.0);
  EXPECT_EQ(fr::reinhard_w4(2.0), 0.75);
  EXPECT_EQ(fr::reinhard_w4(0.0), 0.0);
  EXPECT_EQ(fr::reinhard_w4(100.0), 1.0);
}

// A writable binding is a write (rhi.h rule 1), so each composite variant declares exactly what its
// kind of step writes: the target at a frame's only or last step, the run buffers before the last,
// the entity buffer at a first step that writes it; the 3D pass's group (Y10) is read only. And
// each declares only what its entry point uses (no binding visible to no stage).
TEST(CompositeVariants, EachDeclaresExactlyTheWritesOfItsStep) {
  namespace sh = palladion::render::frame::shaders;
  using palladion::rhi::BindingType;
  using palladion::rhi::ShaderSource;
  struct Want {
    const ShaderSource& (*src)();
    uint32_t textures, buffers;
  };
  for (const Want& w : std::initializer_list<Want>{{sh::composite_2d_one, 1, 0},
                                                   {sh::composite_2d_one_entity, 1, 1},
                                                   {sh::composite_2d_run, 0, 3},
                                                   {sh::composite_2d_run_entity, 0, 4},
                                                   {sh::composite_2d_last, 1, 0},
                                                   {sh::composite_3d_one, 1, 0},
                                                   {sh::composite_3d_one_entity, 1, 1},
                                                   {sh::composite_3d_run, 0, 3},
                                                   {sh::composite_3d_run_entity, 0, 4},
                                                   {sh::composite_3d_last, 1, 0}}) {
    const ShaderSource& m = w.src();
    const bool three_d = std::string(m.name).starts_with("composite_3d");
    ASSERT_EQ(m.groups.size(), three_d ? 2u : 1u) << m.name;
    uint32_t textures = 0, buffers = 0;
    for (const auto& g : m.groups)
      for (const auto& e : g.entries) EXPECT_NE(e.visibility, 0u) << m.name << " " << g.block << " binding " << e.binding;
    for (const auto& e : m.groups[0].entries) {
      textures += e.type == BindingType::StorageTexture;
      buffers += e.type == BindingType::StorageBuffer;
    }
    EXPECT_EQ(textures, w.textures) << m.name;
    EXPECT_EQ(buffers, w.buffers) << m.name;
    if (three_d)
      for (const auto& e : m.groups[1].entries)
        EXPECT_TRUE(e.type != BindingType::StorageTexture && e.type != BindingType::StorageBuffer) << m.name << " Y10 binding " << e.binding;
  }
}

// The build's depfile for the views names each config file and each LUT the configs read, so
// replacing agx_contrast.spi1d rebuilds and rehashes the views (shaders/frame/CMakeLists.txt).
TEST(ViewTransforms, TheBuildRebuildsTheViewsWhenAFileAConfigReadsChanges) {
  std::ifstream in(PLD_FRAME_VIEWS_DEPFILE);
  ASSERT_TRUE(in) << PLD_FRAME_VIEWS_DEPFILE;
  const std::string d{std::istreambuf_iterator<char>(in), {}};
  EXPECT_NE(d.find("view_transforms.slang:"), std::string::npos) << d;
  EXPECT_NE(d.find("cpp/render/frame/colour/agx.ocio"), std::string::npos) << d;
  EXPECT_NE(d.find("cpp/render/frame/colour/agx_contrast.spi1d"), std::string::npos) << d;
}

// Every path in the depfile, target and prerequisites, is one word of a Makefile rule: a space and
// '#' escaped with a backslash, '$' doubled (as tools/shaders/pld_shaderc.py writes its depfiles). The
// tool run on outputs and a checkout whose paths hold them ('$' only in an output's: OpenColorIO
// expands it in a config's search path).
TEST(ViewTransforms, TheDepfileEscapesEveryPathForMake) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("pld ocio#views" + std::to_string(::getpid()));
  const fs::path root = dir / "check out#1";
  fs::remove_all(dir);
  fs::create_directories(root / "cpp/render/frame");
  fs::copy(PLD_FRAME_COLOUR_DIR, root / "cpp/render/frame/colour", fs::copy_options::recursive);
  const std::vector<std::string> args = {PLD_OCIO_VIEWS_TOOL, "--root", root.string(), "--slang", (dir / "out $v.slang").string(),
                                         "--cpp", (dir / "out.cpp").string(), "--depfile", (dir / "v.d").string(), "--view",
                                         "AgX|cpp/render/frame/colour/agx.ocio|Linear Rec.709 (sRGB)|sRGB - Display|AgX"};
  std::vector<char*> argv;
  for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  pid_t pid = 0;
  ASSERT_EQ(posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ), 0) << argv[0];
  int status = 0;
  ASSERT_EQ(waitpid(pid, &status, 0), pid);
  ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "pld-ocio-views: status " << status;
  std::ifstream in(dir / "v.d");
  const std::string d{std::istreambuf_iterator<char>(in), {}};
  const auto make = [](const std::string& p) {
    std::string o;
    for (char c : p) o += c == ' ' ? std::string("\\ ") : c == '#' ? std::string("\\#") : c == '$' ? std::string("$$") : std::string(1, c);
    return o;
  };
  EXPECT_EQ(d.rfind(make((dir / "out $v.slang").string()) + ": ", 0), 0u) << d;
  EXPECT_NE(d.find(" " + make((root / "cpp/render/frame/colour/agx.ocio").string())), std::string::npos) << d;
  EXPECT_NE(d.find(" " + make((root / "cpp/render/frame/colour/agx_contrast.spi1d").string())), std::string::npos) << d;
  fs::remove_all(dir);
}

TEST(Diagnostics, EveryCodeTheFramePipelineRaisesIsRegistered) {
  for (const char* c : {"FRAME_VIEW_TRANSFORM_UNAVAILABLE", "FRAME_OUTPUT_TRANSFORM_UNAVAILABLE", "FRAME_SAMPLES_UNSUPPORTED",
                        "FRAME_VARIANT_UNAVAILABLE", "FRAME_OVERLAY_INVALID", "FRAME_OVERLAY_TOO_LARGE",
                        "TIER1_KERNEL_GEOMETRY_INVALID", "TIER1_CARD_UNSUPPORTED", "TIER1_LIGHTS_EXCEEDED",
                        "TIER1_DRAWS_EXCEEDED", "TIER1_RESOURCE_INVALID", "TIER1_POOL_EXHAUSTED", "SNAPSHOT_INVALID"}) {
    const auto* code = palladion::ir::find_diagnostic_code(c);
    ASSERT_NE(code, nullptr) << c;
    EXPECT_EQ(code->severity, palladion::ir::Severity::Error) << c;
  }
}

TEST(K6Fixtures, AreRegisteredAndPassTheRunnersOwnChecks) {
  std::set<std::string> mine;
  for (const cf::Fixture& f : cf::fixtures())
    if (f.name.rfind("k6-", 0) == 0) mine.insert(f.name);
  EXPECT_EQ(mine, (std::set<std::string>{"k6-grey-card", "k6-half-white-over-background", "k6-half-white-over-surface",
                                         "k6-partial-coverage", "k6-half-white-over-background-agx",
                                         "k6-half-white-over-surface-agx", "k6-half-white-over-background-aces21",
                                         "k6-half-white-over-surface-aces21"}));
  for (const std::string& n : mine) {
    const cf::Fixture& f = fixture(n);
    const cf::Built b = f.build();
    const cf::Result r = cf::prepare(f, b);
    EXPECT_TRUE(r.error.empty()) << n << ": " << r.error;
  }
}

TEST(K6Fixtures, HalfOpacityWhiteIsCode128OverTheBackgroundAndOverABlackSurface) {
  for (const char* n : {"k6-half-white-over-background", "k6-half-white-over-surface", "k6-half-white-over-background-agx",
                        "k6-half-white-over-surface-agx", "k6-half-white-over-background-aces21", "k6-half-white-over-surface-aces21"}) {
    const cf::Built b = fixture(n).build();
    for (const cf::Rgb& v : b.expect.linear) ASSERT_EQ(code_of(v[0]), 128) << n;
  }
}

TEST(K6Fixtures, PartialCoverageReadsFD10OverTheBackgroundAndTM2OverAWall) {
  const cf::Built b = fixture("k6-partial-coverage").build();
  const uint32_t W = b.expect.width, H = b.expect.height;
  const cf::Rgb bg = b.expect.linear[size_t(H - 1) * W + 0], wall = b.expect.linear[size_t(H - 1) * W + W - 1];
  EXPECT_NEAR(bg[0], 0.5 + 0.5 * cf::srgb_decode(0.5), 1e-6);  // c TM(R / c) + (1 - c) dec(background)
  EXPECT_NEAR(wall[0], 0.75, 1e-6);                             // TM(0.5 x 4 + 0.5 x 0)
}

TEST(K6Fixtures, TheGreyCardLandsOnItsCode) {
  const cf::Built b = fixture("k6-grey-card").build();
  const uint32_t W = b.expect.width, H = b.expect.height;
  const double pi = 3.14159265358979323846;
  // 18% grey at 1000 lux: diffuse 0.96 x 0.18 / pi plus the specular of a head-on dielectric, 0.04 x (1 / pi) x 0.25.
  const double L = (0.96 * 0.18 / pi + 0.04 / pi * 0.25) * 1000.0;
  const double x = L / (1.2 * 64.0);
  const double expected = std::clamp(x * (1 + x / 16) / (1 + x), 0.0, 1.0);
  EXPECT_NEAR(b.expect.linear[size_t(H / 2) * W + W / 2][1], expected, 1e-6);
  EXPECT_EQ(code_of(expected), 179);
  EXPECT_EQ(b.expect.linear[0][0], 0.0);
}

namespace {

struct Seam {
  std::array<uint16_t, 8> halves{};
  uint32_t entity;
  float red;
};

// Change only the contrast of two abutting fills, not their mean. The
// optional third draw has no edge anywhere near the pixel under test.
Seam seam(float contrast, bool veil) {
  using namespace tier0_test;
  Scene scene(8, 4);
  constexpr float red = 0.5f + 0x1p-12f;
  scene.add(polygon({{0, 0}, {3.5f, 0}, {3.5f, 4}, {0, 4}}), {red - contrast, 0, 0, 0.125f});
  scene.add(polygon({{3.5f, 0}, {8, 0}, {8, 4}, {3.5f, 4}}), {red + contrast, 0, 0, 0.125f});
  if (veil) scene.add(polygon({{0, 0}, {8, 0}, {8, 4}, {0, 4}}), {0, 0, 0, 0.5f});
  const auto o = render(scene.list, Mode::Hybrid64, 8, 1);
  EXPECT_EQ(o.overflows, 0u);
  constexpr size_t i = 8 + 3;
  Seam result{{}, o.entity[i], o.rgba[4 * i]};
  for (size_t k = 0; k < 4; ++k) {
    result.halves[k] = to_half(o.rgba[4 * i + k]);
    result.halves[4 + k] = to_half(o.alpha_at[4 * i + k]);
  }
  return result;
}

cf::Step step(const Seam& s, double light) {
  using palladion::render::tier0::from_half;
  cf::Step result;
  result.samples.resize(4);
  for (auto& sample : result.samples) sample.L = {light, light, light};
  for (size_t k = 0; k < 3; ++k) result.overlay.o_hat[k] = from_half(s.halves[k]);
  result.overlay.a = from_half(s.halves[3]);
  for (size_t k = 4; k < 8; ++k) result.overlay.b.push_back(from_half(s.halves[k]));
  return result;
}

}  // namespace

TEST(ShutterSeam, EqualPrefixesCanSplitAfterAUniformVeil) {
  constexpr float delta = 0x1p-21f;
  const auto a = seam(0, false), b = seam(delta, false);
  ASSERT_EQ(a.red, b.red);
  ASSERT_EQ(a.halves, b.halves);
  ASSERT_EQ(a.entity, b.entity);
  const auto c = seam(0, true), d = seam(delta, true);
  ASSERT_EQ(c.entity, d.entity);
  // Red 2^-5 + 2^-16 is a binary16 tie. Half-up rounding each
  // fragment, then their mean, shifts it by one Q24 unit in d.
  ASSERT_EQ(c.red, 0x1p-5f + 0x1p-16f);
  ASSERT_EQ(d.red, c.red + 0x1p-24f);
  ASSERT_EQ(c.halves[0], 0x2800);
  auto split = c.halves;
  split[0] = 0x2801;
  ASSERT_EQ(d.halves, split);

  // Only red differs. Measure green: it can only change through the
  // shutter run boundary. A reconstruction from either prefix mean
  // gives a constant overlay, so the two radiances are pooled.
  for (const char* view : {"test:reinhard-w4", "AgX", "ACES 2.1"}) {
    const auto tm = cf::tone_map(view, 0);
    for (double light : {0., 0.03, 0.12, 0.3, 1., 3., 6., 12., 24., 96.}) {
      const auto start = step(c, 0);
      const auto j = cf::resolve({start, step(c, light)}, tm);
      const auto s = cf::resolve({start, step(d, light)}, tm);
      const int joined = code_of(j[1]), separate = code_of(s[1]);
      if (light == 12.)
        std::printf("%s RGB %d,%d,%d -> %d,%d,%d\n", view, code_of(j[0]), joined, code_of(j[2]),
                    code_of(s[0]), separate, code_of(s[2]));
      const int steady = code_of(cf::resolve({step(c, light), step(c, light)}, tm)[1]);
      EXPECT_EQ(steady, code_of(cf::resolve({step(c, light), step(d, light)}, tm)[1]));
      std::printf("%s L=0/%g joined=%d split=%d steady=%d\n", view, light, joined, separate, steady);
      if (light == 12.) EXPECT_GT(joined - separate, 10) << view;
    }
  }
}

namespace {
namespace sc = palladion::scene;
using Rows = std::vector<bool>;
// Price one conservative interval, not a readback-derived mask. Any
// unsupported tail, even in an intermediate step, takes the general form.
Rows exception_rows(const sc::FrameDescription& d, int width, int height) {
  namespace curve = palladion::curve;
  const auto dense = [height] { return Rows(height, true); };
  if (!d.view || !(d.view->frame_size[0] > 0) || d.overlay.empty()) return dense();
  for (const auto& step : d.overlay)
    if (!step || step->header) return dense();

  // Compare by N1 colour value in paint order. IDs are read in full at
  // opening, never reconstructed here. Geometry retains N1 hash semantics.
  const auto first = d.overlay.front()->draws;
  size_t prefix = first.size();
  for (const auto& step : d.overlay) prefix = std::min(prefix, step->draws.size());
  for (size_t i = 0; i < prefix; ++i) {
    const auto ref = sc::draw2_encoding(*first[i]);
    for (size_t k = 1; k < d.overlay.size(); ++k) {
      if (sc::draw2_encoding(*d.overlay[k]->draws[i]) == ref) continue;
      prefix = i;
      break;
    }
  }

  const float scale = float(width) / d.view->frame_size[0];
  const curve::Affine pixels{scale, 0, 0, -scale, width * .5f, height * .5f};
  int lo = height, hi = 0;
  for (const auto& step : d.overlay) {
    for (const auto* item : step->draws.subspan(prefix)) {
      if (item->place != sc::Place::Direct || item->stroke || !item->geometry.path) return dense();
      const auto& path = *item->geometry.path;
      for (auto v : path.verbs)
        if (v != uint8_t(curve::Verb::Line) && v != uint8_t(curve::Verb::Move) &&
            v != uint8_t(curve::Verb::Close)) return dense();
      const auto& m = item->transform;
      const auto map = pixels * curve::Affine{m[0], m[1], m[2], m[3], m[4], m[5]};
      // Same float placement as overlay_lists. A closed line path has
      // no flattened vertex outside these endpoints. bucket_all includes
      // floor(max Y), even at an exact horizontal edge. Expand to whole
      // 8-row bands, which also contain the 4-row complexity decisions.
      for (const auto& xy : path.points) {
        const float y = map.apply({xy[0], xy[1]}).y;
        if (!std::isfinite(y)) return dense();
        const int start = int(std::clamp(y, 0.f, float(height))) / 8 * 8;
        lo = std::min(lo, start);
        hi = std::max(hi, std::min(height, start + 8));
      }
    }
  }
  Rows result(height);
  if (lo < hi) std::fill(result.begin() + lo, result.begin() + hi, true);
  return result;
}
}  // namespace

TEST(ShutterSeam, AProgressBarDoesNotNeedFullSizeRunHistory) {
  const palladion::perf::w3d::Workload w;
  palladion::ir::Diagnostics errors;
  const auto d = sc::describe_snapshot(w.snapshot(17), errors);
  ASSERT_TRUE(d);
  palladion::schema::PresetSettingsT settings;
  settings.output_width = 3840;
  settings.output_height = 2160;
  settings.samples_3d = 4;
  settings.shutter_steps = 8;
  settings.view_transform = "AgX";
  const palladion::render::regions::CompositeFrame stock(*d, settings, {}, true);
  const auto rows = exception_rows(*d, 3840, 2160);
  const auto n = std::count(rows.begin(), rows.end(), true);
  const size_t bytes = 32ull * 3840 * (2160 + n);
  const auto first = std::find(rows.begin(), rows.end(), true);
  const auto end = std::find(first, rows.end(), false);
  using namespace palladion::render::regions;
  const CompositeFrame mixed(*d, settings, {}, true,
                             OverlayRows{U(first - rows.begin()), U(end - rows.begin())});
  EXPECT_EQ(mixed.run_bytes(), bytes);
  EXPECT_LT(bytes, stock.run_bytes());
  EXPECT_LE(bytes, 256ull << 20);
  EXPECT_TRUE(rows.at(2080) && rows.at(2095));
}

TEST(ShutterSeam, ReturningInkAndDisappearingInkNeedAllReachedRows) {
  sc::View view;
  view.frame_size = {32, 31};
  sc::Draw2 box;
  box.transform = {1, 0, 0, 1, 0, 0};
  box.color = {1, 0, 0, 1};
  box.opacity = 1;
  box.geometry = sc::GeometryRef::generated(sc::make_path32(
      {0, 1, 1, 1, 4}, {{0, 10}, {1, 10}, {1, 8}, {0, 8}}));
  auto mid = box;
  mid.transform[5] = -22;
  auto check = [&](const sc::Draw2& other) {
    sc::DescriptionBuilder build;
    build.view(view);
    build.overlay_step({box});
    build.overlay_step({other});
    build.overlay_step({box});
    return exception_rows(*build.finish(), 32, 31);
  };
  const auto moving = check(mid);
  EXPECT_TRUE(moving.at(6) && moving.at(28) && moving.at(30));
  mid = box;
  mid.stroke = sc::Stroke{1.f};
  EXPECT_EQ(check(mid), Rows(31, true));
  sc::DescriptionBuilder gone;
  gone.view(view);
  gone.overlay_step({box});
  gone.overlay_step({});
  const auto lost = exception_rows(*gone.finish(), 32, 31);
  EXPECT_TRUE(lost.at(6));
  EXPECT_FALSE(lost.at(30));
}

// No 3D work. Count the actual runs and a transform ceiling (W' unknown).
TEST(ShutterSeam, DISABLED_StockOverlayCensus) {
  namespace t0 = palladion::render::tier0;
  namespace S = palladion::schema;
  const palladion::perf::w3d::Workload w;
  const auto paths = [&](const S::Hash256& h) -> std::span<const uint8_t> {
    palladion::ir::Hash k;
    std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
    return w.resources().at(k);
  };
  t0::ThreadPool pool(1);
  t0::StripBuilder builder(pool);
  t0::StripBuffer strips;
  for (int width : {320, 3840}) {
    if (width > 320 && std::getenv("PLD_SHUTTER_PREVIEW_ONLY")) break;
    const int height = width * 9 / 16;
    const size_t pixels = size_t(width) * height;
    using Record = std::array<uint16_t, 8>;
    std::vector<Record> prev(pixels);
    std::vector<uint8_t> changed(pixels);
    t0::Overlay o;
    size_t frames = 0, total = 0, tiny = 0, small = 0, outside = 0, distinct = 0;
    for (unsigned f = 0; f < w.options().frames; ++f) {
      const bool report = f == 17 || f == 51 || f == 83;
      if (width > 320 && !report) continue;
      const auto bytes = w.snapshot(f);
      palladion::ir::Diagnostics errors;
      const auto d = sc::describe_snapshot(bytes, errors);
      ASSERT_TRUE(d);
      const auto rows = exception_rows(*d, width, height);
      if (report)
        std::printf("f=%u row-count=%td of %d\n", f, std::count(rows.begin(), rows.end(), true), height);
      const auto& snap = *flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
      t0::OverlayLists lists;
      t0::overlay_lists(snap, width, height, paths, t0::kFlattenTolerance, lists);
      ASSERT_EQ(lists.steps.size(), 8u);
      ++frames;
      std::fill(changed.begin(), changed.end(), 0);
      size_t different = 0, nonopaque = 0, potential = 0, active_changes = 0;
      for (size_t k = 0; k < lists.steps.size(); ++k) {
        builder.build(lists.steps[k], {}, strips);
        t0::resolve(strips, pool, o);
        ASSERT_EQ(o.rgba.size(), pixels * 4);
        ASSERT_EQ(o.alpha_at.size(), pixels * 4);
        for (size_t i = 0; i < pixels; ++i) {
          Record now;
          for (size_t j = 0; j < 4; ++j) {
            now[j] = t0::to_half(o.rgba[4 * i + j]);
            now[4 + j] = t0::to_half(o.alpha_at[4 * i + j]);
          }
          const bool translucent = now[3] != 0x3c00;
          nonopaque += translucent;
          const bool boundary = !k || prev[i] != now;
          potential += boundary && translucent;
          if (k && boundary) {
            ++different;
            active_changes += translucent && prev[i][3] != 0x3c00;
            changed[i] = 1;
            const auto row = i / width;
            ASSERT_TRUE(rows.at(row)) << f << " step " << k << " missed row " << row;
            outside += row < size_t(1040 * width / 1920) || row >= size_t((1048 * width + 1919) / 1920);
            int distance = 0;
            float maximum = 0;
            for (size_t j = 0; j < now.size(); ++j) {
              distance += std::abs(int(prev[i][j]) - int(now[j]));
              maximum = std::max(maximum, std::abs(t0::from_half(prev[i][j]) - t0::from_half(now[j])));
            }
            tiny += distance == 1;
            if (maximum <= 1.f / 255) {
              ++small;
              std::printf("near f=%u k=%zu x=%zu y=%zu a=%g->%g delta=%g\n", f, k, i % width, row,
                          t0::from_half(prev[i][3]), t0::from_half(now[3]), maximum);
            }
          }
          prev[i] = now;
        }
      }
      const size_t moved = std::count(changed.begin(), changed.end(), 1);
      distinct += moved;
      total += different;
      if (report)
        std::printf("width=%d f=%u changedPairs=%zu pixels=%zu nonopaquePairsChanged=%zu runCap=%zu stepCap=%zu\n",
                    width, f, different, moved, active_changes, potential, nonopaque);
    }
    std::printf("width=%d frames=%zu pairs=%zu changed=%zu pixels=%zu oneHalf=%zu small=%zu outsideBarRows=%zu\n",
                width, frames, frames * pixels * 7, total, distinct, tiny, small, outside);
    EXPECT_EQ(frames, width == 320 ? 120u : 3u);
    EXPECT_GT(total, 0u);
    EXPECT_EQ(outside, 0u);
  }
}

TEST(ShutterSeam, AShortPulseDoesNotShareTheTwoStepSaturationLevel) {
  // Seven dark intervals and a bright eighth. With test Reinhard W4
  // both the pulse and its mean saturate at 1, so the expected green
  // is determined just by visible mass and the sRGB transfer function.
  const auto a = seam(0, true), b = seam(0x1p-21f, true);
  std::vector<cf::Step> poses(8, step(a, 0));
  const auto tm = cf::tone_map("test:reinhard-w4", 0);
  poses.back() = step(a, 96);
  EXPECT_EQ(code_of(cf::resolve(poses, tm)[1]), 112);
  poses.back() = step(b, 96);
  EXPECT_EQ(code_of(cf::resolve(poses, tm)[1]), 39);
}

#include "shutter_trace.h"
