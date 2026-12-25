// The frame pipeline's CPU-side contract: the view-transform table, K6's diagnostic codes, and K6's
// closed-form fixtures (valid snapshots, expectations that say what their summaries say).
#include <gtest/gtest.h>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/look.h"
#include "palladion/reference/closedform.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/shaders/pld_frame_shaders.h"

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
  ASSERT_EQ(fr::view_transforms().size(), 9u);
  const fr::ViewTransformEntry* e = fr::find_view_transform("test:reinhard-w4");
  ASSERT_NE(e, nullptr);
  EXPECT_EQ(e->kind, fr::ViewTransformKind::Formula);
  EXPECT_EQ(e->shader_id, 1u);
  uint32_t id = 2;  // composite_common.slang's ids, in the build's order
  for (const char* n : {"AgX", "ACES 2.1", "AgX film"}) {
    const fr::ViewTransformEntry* v = fr::find_view_transform(n);
    ASSERT_NE(v, nullptr) << n;
    EXPECT_EQ(v->kind, fr::ViewTransformKind::OpenColorIO) << n;
    EXPECT_EQ(v->shader_id, id++) << n;
    EXPECT_NE(v->definition.find("OpenColorIO "), std::string_view::npos) << v->definition;
  }
  const fr::ViewTransformEntry* neutral = fr::find_view_transform("Khronos PBR Neutral");
  ASSERT_NE(neutral, nullptr);
  EXPECT_EQ(neutral->kind, fr::ViewTransformKind::Formula);
  EXPECT_EQ(neutral->shader_id, id++);
  for (const char* n : {"film 2", "film 2 on PQ", "Khronos PBR Neutral on PQ", "AgX on PQ"}) {
    ASSERT_NE(fr::find_view_transform(n), nullptr) << n;
    EXPECT_EQ(fr::find_view_transform(n)->shader_id, id++) << n;
  }
  EXPECT_EQ(fr::find_view_transform("no-such-view"), nullptr);
  for (const palladion::ir::Look& l : palladion::ir::kLooks) EXPECT_NE(fr::find_view_transform(l.view_transform), nullptr) << l.name;
  EXPECT_FALSE(palladion::ir::shown_by({}, palladion::schema::Look::Film).empty());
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
  EXPECT_NE(d.find("cpp/render/frame/colour/agx_film_contrast.spi1d"), std::string::npos) << d;
  EXPECT_NE(d.find("shaders/frame/pbr_neutral.slang"), std::string::npos) << d;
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
  // 18% grey at 1000 lux: diffuse 0.98773 x 0.18 / pi plus the specular of a head-on dielectric, 0.04 x (1 / pi) x 0.25,
  // times what it bounces more than once.
  const double L = (0.98772589 * 0.18 / pi + 0.04 / pi * 0.25 * 1.05096) * 1000.0;
  const double x = L / (1.2 * 64.0);
  const double expected = std::clamp(x * (1 + x / 16) / (1 + x), 0.0, 1.0);
  EXPECT_NEAR(b.expect.linear[size_t(H / 2) * W + W / 2][1], expected, 1e-6);
  EXPECT_EQ(code_of(expected), 181);
  EXPECT_EQ(b.expect.linear[0][0], 0.0);
}
