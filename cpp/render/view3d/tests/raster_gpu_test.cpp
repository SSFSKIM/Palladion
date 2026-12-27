// The forms that read a view's raster (raster_outputs.h) on a GPU: for every output kind, at extents that take every
// kernel of it, whole and cut, each writes the bytes that the view, the composite and the output kind write one after
// another on the same device.
#include <deque>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/check/reuse.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

// One frame by the form and by the passes it replaces.
struct Pair {
  std::vector<std::uint8_t> chain, fused;
};
void draw(gpu::Device& d, const std::shared_ptr<const RegistrySnapshot>& reg, const std::shared_ptr<const Pipelines>& pl,
          const Meshes& meshes, TestStore& store, const Scene& scene, Ask ask, Pair& out) {
  const auto desc = describe(meshes, scene, ask.width, ask.height);
  for (bool on : {false, true}) {
    ask.fused = on;
    Frame f;
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, desc, meshes, store, ask, f));
    const bool whole = ask.output != std::string("PQ");  // (raster_test.cpp, PqIsNotComposedWithItsView)
    ASSERT_EQ(f.ran().contains(raster_output_id(ask.form, d.deviceClass())), on && whole);
    loop::FoldedRows rows;
    auto& bytes = on ? out.fused : out.chain;
    ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, bytes, nullptr, nullptr, &rows));
    if (planar(ask.form)) EXPECT_EQ(rows.small, loop::test::small_of(bytes, ask.width, ask.height, bits_of(ask.form), true));
    if (!linear(ask.form)) continue;
    const auto cells = loop::test::cells_of(bytes, ask.width, ask.height, bits_of(ask.form));
    EXPECT_EQ(rows.rows, loop::fold_row_cells(loop::kWideCells, std::as_bytes(std::span(cells)), ask.width, ask.height).rows) << "fused " << on;
    EXPECT_EQ(rows.small, loop::test::small_of(bytes, ask.width, ask.height, bits_of(ask.form))) << "fused " << on;
  }
  ASSERT_FALSE(out.chain.empty());
  if (linear(ask.form))
    for (auto* bytes : {&out.chain, &out.fused}) *bytes = tight(*bytes, bits_of(ask.form), ask.width, ask.height);
  ASSERT_EQ(out.fused.size(), out.chain.size());
}
// How many bytes differ, and the most that one does.
::testing::AssertionResult same(const Pair& p) {
  std::size_t differ = 0, first = 0;
  int most = 0;
  for (std::size_t i = p.chain.size(); i-- > 0;)
    if (const int by = std::abs(int(p.chain[i]) - int(p.fused[i]))) ++differ, first = i, most = std::max(most, by);
  if (!differ) return ::testing::AssertionSuccess();
  return ::testing::AssertionFailure() << differ << " of " << p.chain.size() << " bytes differ, by " << most
                                       << " at most, the first at " << first;
}

// How far the two are apart: the most by a channel, in codes of 255, and how many channels differ, of how many. Of ten bits
// each channel is a word, its code above six zeros.
struct Apart {
  double most = 0;
  std::size_t differ = 0, of = 0;
};
Apart apart(const Pair& p, std::uint32_t bits) {
  Apart out;
  const std::size_t bytes = bits == 8 ? 1 : 2;
  const auto code = [bytes](const auto& b, std::size_t i) { return bytes == 1 ? int(b[i]) : (int(b[i]) | int(b[i + 1]) << 8) >> 6; };
  for (std::size_t i = 0; i + bytes <= p.chain.size(); i += bytes, ++out.of)
    if (const int by = std::abs(code(p.chain, i) - code(p.fused, i))) ++out.differ, out.most = std::max(out.most, bytes == 1 ? by : by / 4.);
  return out;
}

TEST(RasterOutputsGpu, EveryFormWritesTheBytesOfThePassesItReplaces) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  const Meshes meshes;
  TestStore store(*dev);
  // Whole words, a width of 2 mod 4, padded columns and rows, one block; the last with work for more than one chunk.
  constexpr std::pair<U, U> extents[] = {{256, 144}, {130, 74}, {65, 33}, {2, 2}, {1366, 91}, {1367, 45}};
  struct Look {
    Scene scene;
    const char* transform;
  };
  constexpr Look looks[] = {{{}, "AgX"}, {{.overlay = true}, "AgX"}, {{.empty = true}, "AgX"}, {{.overlay = true}, "test:reinhard-w4"},
                            {{.overlay = true, .formula = true}, "AgX"}};
  for (FusedOutput form : loop::kFusedOutputs) {
    if (linear(form) && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    const auto reg = registry(linear(form));
    std::string why;
    const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
    ASSERT_TRUE(pl) << why;
    const auto tiled = registry(linear(form), true, true);
    const auto tiled_pl = Pipelines::begin(*tiled, *dev, nullptr, &why, 0);
    ASSERT_TRUE(tiled_pl) << why;
    U shown = 0;  // frames in which the overlay's or the scene's many colours reach the bytes
    for (const char* output : outputs_of(form)) for (const Look& look : looks)
      for (const auto& [width, height] : extents)
        for (A ns : {0, 20'000}) {
          SCOPED_TRACE(std::string(loop::name(form)) + " " + output + (look.scene.overlay ? " overlay" : "") + (look.scene.empty ? " empty" : "") + (look.scene.formula ? " formula" : "") + " " +
                       look.transform + " " + std::to_string(width) + "x" + std::to_string(height) + " dispatch_ns " + std::to_string(ns));
          Pair p;
          ASSERT_NO_FATAL_FAILURE(draw(*dev, reg, pl, meshes, store, look.scene,
                                       {.form = form, .width = width, .height = height, .dispatch_ns = ns, .transform = look.transform, .output = output}, p));
          EXPECT_TRUE(same(p));
          if (look.scene.overlay) {
            Pair t;
            ASSERT_NO_FATAL_FAILURE(draw(*dev, tiled, tiled_pl, meshes, store, look.scene,
                                         {.form = form, .width = width, .height = height, .dispatch_ns = ns, .transform = look.transform, .output = output}, t));
            EXPECT_TRUE(same({p.chain, t.fused})) << "from the overlay's tiles";
            EXPECT_TRUE(same({p.chain, t.chain})) << "the chain from the overlay's tiles";
          }
          shown += std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size() > 32;
        }
    EXPECT_GE(shown, 24u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The forms take the place of a stored view, which another frame may read. So the frame must have the same bytes whether
// the view came from the store, in any state, or was drawn again, or was never made (reuse.h lists the runs).
TEST(RasterOutputsGpu, AFrameHasOnePictureWhereverItsViewCameFrom) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  namespace reuse = graph::check::reuse;
  const Meshes meshes;
  TestStore store(*dev);
  for (const auto& [one_plane, output] : {std::pair{false, "sRGB"}, {true, "sRGB"}, {false, "Rec.709"}, {true, "Display P3"}}) {
    if (one_plane && dev->deviceClass() != gpu::DeviceClass::VulkanCore) continue;
    const auto reg = registry(one_plane, true, false, {}, false, output != std::string("sRGB"));
    std::string why;
    const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
    ASSERT_TRUE(pl) << why;
    // The linear plane's rows without padding at either depth: nobody writes it, and here every byte is compared.
    const Ask size{.width = one_plane ? 256u : 130u, .height = 74, .output = output};
    std::deque<Frame> frames;
    reuse::Bench bench{.device = dev.get(), .registry = reg, .pipelines = pl, .kernels = true};
    bench.preset = [&](const reuse::Tuning& extra, std::string*) {
      std::optional<ResolvedPreset> out;
      preset_of(*dev, *reg, size, extra, out);
      if (out)
        for (Frame& f : frames) learn_edges(*dev, size, *out, f.capacities);
      return out;
    };
    std::vector<reuse::Case> cases;
    const std::string lists = view_implementation(dev->deviceClass(), CountLinks::Granted);
    for (const FusedOutput form : loop::kFusedOutputs) {
      if ((one_plane ? planar(form) : linear(form)) || std::ranges::count(outputs_of(form), std::string(output)) == 0) continue;
      const auto subject = [&](float camera) {
        Ask ask = size;
        ask.form = form;
        Frame& f = frames.emplace_back();
        build_frame(*dev, reg, describe(meshes, {.overlay = true, .camera = camera}, ask.width, ask.height), meshes, store, ask, f);
        return reuse::Subject{std::string(loop::name(form)) + (camera ? " elsewhere" : ""), f.built.graph ? &*f.built.graph : nullptr,
                              f.data ? f.data->context() : nullptr, {}, &f.capacities};
      };
      cases.push_back({raster_output_id(form, dev->deviceClass()), subject(0), subject(.2f), {lists + ".air", lists + ".opaque.air", lists + ".pictures"}});
      ASSERT_FALSE(HasFatalFailure());
    }
    const reuse::Compared c = reuse::compare_forms(bench, cases);
    for (const auto& f : c.failures) ADD_FAILURE() << f;
    for (const auto& l : c.lines) std::printf("[outputs] %s\n", l.c_str());
    EXPECT_GT(c.read, 0u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The view's raster module may be compiled otherwise with one target than with the two that the stored view has, and no
// API promises equal positions then. Here a camera moves over triangles smaller than a pixel, so that any vertex put
// elsewhere moves samples.
TEST(RasterOutputsGpu, AMovingCameraOverTrianglesSmallerThanAPixel) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[outputs] device %s\n", tk::validationTag(*dev).c_str());
  const bool hardware = dev->facts().executor == gpu::Executor::Hardware;
  const Meshes meshes;
  TestStore store(*dev);
  const auto reg = registry(dev->deviceClass() == gpu::DeviceClass::VulkanCore);
  std::string why;
  const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pl) << why;
  for (const auto& [width, height] : {std::pair{640u, 360u}, {1920u, 1080u}}) {
    if (!hardware && width > 640) continue;
    for (int k = 0; k < (hardware ? 24 : 3); ++k) {
      SCOPED_TRACE(::testing::Message() << width << "x" << height << " camera " << k);
      Pair p;
      const Scene scene{.overlay = k % 2 == 1, .hills = true, .camera = .0137f * float(k - 8)};
      ASSERT_NO_FATAL_FAILURE(draw(*dev, reg, pl, meshes, store, scene, {.width = width, .height = height}, p));
      EXPECT_TRUE(same(p));
      EXPECT_GT(std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size(), 128u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where no lamp's shadow is drawn (a Mac), a rectangle's light is drawn whole, by every implementation that lights a view: a
// small panel far off is the sun it stands in for, on what is opaque, on a sheet's back and on what is transparent; and one
// that gives no light changes nothing. cpp/render/light holds the lamps' own functions to the integral.
TEST(WholeLampsGpu, APanelFarOffIsASunAndADarkOneIsNothing) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::AppleTile) GTEST_SKIP() << "engine.lit3d draws rectangles here";
  const Meshes meshes;
  TestStore store(*dev);
  struct Case {
    const char* name;
    Scene scene;
    bool fused;
    TailSort sort = TailSort::Serial;
    bool tile = false;  // the layers in tile memory (tile.cpp)
  };
  const Case cases[] = {{"a sheet's back", {.back = true, .matte = true}, true},
                        {"a sheet's back", {.back = true, .matte = true}, false},
                        {"hills", {.hills = true, .matte = true}, true},
                        {"hills", {.hills = true, .matte = true}, false},
                        {"glossy hills", {.hills = true}, true},
                        {"see-through", {.translucent = true, .hills = true, .matte = true}, false},
                        {"see-through, in tile memory", {.translucent = true, .hills = true, .matte = true}, false, TailSort::Serial, true},
                        {"glass", {.hills = true, .glass = true, .matte = true}, false, TailSort::Parallel},
                        {"a pile", {.matte = true, .pile = 30}, false},
                        {"at another step", {.hills = true, .steps = 4, .matte = true}, false}};
  const auto reg = registry(false, true, false, {}, true);
  std::string why;
  const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pl) << why;
  constexpr U width = 256, height = 144;
  // By a picture of every form that shades: the output's own where nothing is transparent, for each output, and the view's.
  for (const Case& x : cases)
    for (const FusedOutput form : loop::kFusedOutputs) {
      if (linear(form) || (!x.fused && form != FusedOutput::Rgba8)) continue;
      const auto plain = describe(meshes, x.scene, width, height);
      // The light of both lamps within the picture's range: a sun without a width and a panel end their highlights apart.
      auto suns = std::make_shared<scene::FrameDescription>(*plain);
      auto within = std::make_shared<scene::Scene3>(*plain->scene3);
      for (scene::LampValue& v : within->lamps.at(1).value.values) v.strength = 2;
      suns->scene3 = within;
      auto dark = std::make_shared<scene::FrameDescription>(*suns);
      {
        auto lamps = std::make_shared<scene::Scene3>(*within);
        scene::Lamp panel = panels_for(*suns)->scene3->lamps.at(0);
        for (scene::LampValue& v : panel.value.values) v.strength = 0;
        lamps->lamps.push_back(panel), dark->scene3 = lamps;
      }
      std::vector<std::uint8_t> seen[3];
      for (const auto& [k, desc] : {std::pair<int, std::shared_ptr<const scene::FrameDescription>>{0, suns}, {1, panels_for(*suns)}, {2, dark}}) {
        Ask ask{.form = form, .width = width, .height = height, .steps = x.scene.steps, .fused = x.fused, .output = outputs_of(form)[0]};
        if (x.sort != TailSort::Serial) ask.view = tail_implementation(dev->deviceClass(), CountLinks::Granted, x.sort);
        // The pools are learned by the member's name, and the frame's own choice would be the one with tile memory.
        else if (x.scene.translucent || x.scene.glass || x.scene.pile) ask.view = std::string(view_implementation(dev->deviceClass(), CountLinks::Granted)) + (x.tile ? ".tile" : "");
        if (x.scene.pile) ask.pools = {{"nodes", A(width) * height * x.scene.pile}, {"tail32", 1}, {"tail128", 1}};
        for (std::size_t known = ~std::size_t(0); known != ask.pools.size();) {  // drawn again where a list's room was too small
          ASSERT_LT(ask.pools.size(), 12u) << "its room is never enough";
          known = ask.pools.size();
          Frame f;
          ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, desc, meshes, store, ask, f));
          if (x.tile) ASSERT_TRUE(f.ran().contains(ask.view));
          ASSERT_EQ(f.ran().contains(raster_output_id(form, dev->deviceClass())), x.fused);
          ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, seen[k], nullptr, &ask.pools));
        }
        ASSERT_EQ(seen[k].size(), seen[0].size());
      }
      for (const int k : {1, 2}) {
        SCOPED_TRACE(::testing::Message() << x.name << " " << loop::name(form) << (x.fused ? " in one pass" : "") << (k == 1 ? ", panels for its suns" : ", a dark panel beside them"));
        const double few = k == 1 ? 4 : 1;
        const std::size_t each = bits_of(form) > 8 ? 2 : 1;  // bytes; of ten bits, the upper ones of a word
        const auto at = [&](const std::vector<std::uint8_t>& v, std::size_t i) { return each == 1 ? double(v[i]) : (v[2 * i + 1] * 256. + v[2 * i]) / 256; };
        const double size = double(seen[0].size() / each);
        std::size_t far = 0;
        double off = 0, most = 0;
        for (std::size_t i = 0; i < seen[0].size() / each; ++i) {
          const double by = std::abs(at(seen[0], i) - at(seen[k], i));
          off += by, far += by > few, most = std::max(most, by);
        }
        std::printf("[lamps] %s, %s%s, %s: %.3f of 255 apart on average, %.1f at most, %.2f %% of the numbers by more than %.0f\n", x.name, std::string(loop::name(form)).c_str(), x.fused ? " in one pass" : "",
                    k == 1 ? "panels" : "a dark one", off / size, most, 100 * double(far) / size, few);
        // A sun without a width and a panel end their highlights apart: a glossy surface has wider limits.
        EXPECT_LT(off, (k == 2 ? .02 : x.scene.matte ? .25 : .45) * size);
        EXPECT_LT(double(far), (k == 2 ? .001 : x.scene.matte ? .01 : .03) * size);
        EXPECT_GT(std::set<std::uint8_t>(seen[k].begin(), seen[k].end()).size(), 32u);
      }
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Whichever kernel sorts the lists of 9 to 128 links, the frame has the same bytes.
TEST(TransparentListsGpu, EitherSortGivesOnePicture) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[lists] device %s\n", tk::validationTag(*dev).c_str());
  const Meshes meshes;
  TestStore store(*dev);
  const auto reg = registry(false, false, false, {}, true);
  std::string why;
  const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pl) << why;
  constexpr U width = 128, height = 72;
  for (const U pile : {30u, 128u}) {
    SCOPED_TRACE(pile);
    const auto desc = describe(meshes, {.pile = pile}, width, height);
    Pair p;
    for (const TailSort sort : {TailSort::Serial, TailSort::Parallel}) {
      Ask ask{.width = width, .height = height, .view = tail_implementation(dev->deviceClass(), CountLinks::Granted, sort)};
      ask.pools = {{"nodes", A(width) * height * pile}, {"tail32", 1}, {"tail128", 1}};
      auto& bytes = sort == TailSort::Serial ? p.chain : p.fused;
      std::map<std::string, A> lists;
      for (std::size_t known = 0; known != ask.pools.size();) {
        known = ask.pools.size();
        Frame f;
        ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, desc, meshes, store, ask, f));
        ASSERT_TRUE(f.ran().contains(ask.view));
        ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, bytes, nullptr, &ask.pools));
      }
      for (const auto& [name, records] : ask.pools) lists[name] = std::max(lists[name], records);
      std::printf("[lists] %u cubes: %u lists of 9 to 32 links, %u of 33 to 128\n", pile, U(lists["tail32"]), U(lists["tail128"]));
      EXPECT_GT(lists["tail32"], 500u);
      if (pile > 32) EXPECT_GT(lists["tail128"], 500u);
    }
    EXPECT_TRUE(same(p));
    EXPECT_GT(std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size(), 32u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The layers kept in tile memory (tile.cpp) are blended to the bytes that the lists give, or to within a code of 255 where the
// lists' fragments are marked [RelaxedMath] (gpu/push.slang): the tile's are not, so the colours that the two shade differ by the
// last bits of a division; which samples are covered, how deep a layer lies and the order are safe math in both. No preset keeps
// layers in tile memory today. One that comes to do so needs both in the same math, and this bound back at equal bytes. Under
// and over solid surfaces, on surfaces given as a formula and with images, few and many to a sample, over a shutter, after a part
// of the nodes ran out, in bands of rows, and in the light of rectangles.
TEST(TransparentLayersGpu, TileMemoryGivesTheListsPicture) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::AppleTile || !dev->facts().tile.pixelBytes16x16) GTEST_SKIP() << "the device has no tile kernels";
  const std::vector<gpu::Format> targets(2, gpu::Format::RGBA32Uint);
  const auto fold = dev->tilePipeline({shaders::view_tile_fold(), "tkTileFold", targets, 4, "fold"});
  ASSERT_TRUE(fold);
  std::printf("[tile] device %s; the kernel takes up to %u threads\n", tk::validationTag(*dev).c_str(), fold->groupThreads());
  const Meshes meshes;
  TestStore store(*dev);
  const auto reg = registry(false, false);
  std::string why;
  const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pl) << why;
  struct Case {
    const char* what;
    Scene scene;
    Ask ask;
    A nodes = 1 << 20;  // to begin with
    U attempts = 1;     // a part's need is known whole after one: the second one holds
    A slot_bytes = 0;   // of the form in tile memory
    bool panels = false;  // for the suns
  };
  const Case cases[] = {
      {"one cube", {.translucent = true}, {}},
      {"over hills", {.hills = true, .pile = 6}, {.width = 333, .height = 187}},
      {"no solid surface", {.empty = true, .pile = 9}, {}},
      {"ten bits", {.formula = true, .pile = 9}, {.form = FusedOutput::Planes10}},
      {"images", {.translucent = true, .formula = true, .images = true}, {}},
      {"three steps", {.camera = .02f, .steps = 3, .pile = 12}, {.steps = 3}},
      {"few nodes", {.pile = 30}, {}, 64, 2},
      {"long lists", {.pile = 128}, {}, 1 << 20, 2},
      {"longer ones", {.pile = 600}, {.width = 48, .height = 27}, 1 << 20, 2},
      {"in bands", {.pile = 128}, {}, 1 << 20, 2, 32 << 20},
      {"in bands, over hills", {.hills = true, .pile = 60}, {.width = 333, .height = 187}, 1 << 20, 2, 64 << 20},
      {"under panels", {.translucent = true, .hills = true, .pile = 6}, {.width = 256, .height = 144}, 1 << 20, 1, 0, true},
  };
  const auto marked = [](const auto& module) { return std::ranges::any_of(module->entries, [](const auto& e) { return e.relaxedMath; }); };
  const bool relaxed = dev->facts().backend == gpu::Backend::Metal && (marked(shaders::view_opaque()) || marked(shaders::view_count_build_metal()));
  const std::string lists = view_implementation(gpu::DeviceClass::AppleTile, CountLinks::Granted);
  for (Case c : cases) {
    SCOPED_TRACE(c.what);
    auto desc = describe(meshes, c.scene, c.ask.width, c.ask.height);
    if (c.panels) desc = panels_for(*desc);
    Pair p;
    for (const bool tile : {false, true}) {
      Ask ask = c.ask;
      ask.fused = false;
      ask.view = lists + (tile ? ".tile" : "");
      if (tile) ask.slot_bytes = c.slot_bytes;
      ask.pools = {{"nodes", tile ? c.nodes : A(ask.width) * ask.height * std::max(9u, c.scene.pile)}};
      U attempts = 0;
      for (std::size_t known = 0; known != ask.pools.size(); ++attempts) {
        ASSERT_LT(attempts, 8u);
        known = ask.pools.size();
        Frame f;
        ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, desc, meshes, store, ask, f));
        ASSERT_TRUE(f.ran().contains(ask.view));
        ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, tile ? p.fused : p.chain, nullptr, &ask.pools));
      }
      if (tile) EXPECT_EQ(attempts, c.attempts);
    }
    ASSERT_EQ(p.fused.size(), p.chain.size());
    const Apart by = apart(p, loop::bits_of(c.ask.form));
    std::printf("[tile] %s: %zu of %zu channels differ, by %.2f codes of 255 at most\n", c.what, by.differ, by.of, by.most);
    EXPECT_LE(by.most, relaxed ? 1 : 0);
    EXPECT_GT(std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size(), 32u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where nothing is mirrored, a Mac's raster leaves out the faces turned away and the fragments ask for no side. With a mirrored
// surface out of sight they ask, and the picture is the same.
TEST(RasterOutputsGpu, TheFacesTurnedAwayAreTheSameWhoeverLeavesThemOut) {
  PLD_GPU_OPEN(dev, tk::options());
  const bool apple = dev->deviceClass() == gpu::DeviceClass::AppleTile;
  const Meshes meshes;
  TestStore store(*dev);
  const auto reg = registry(false);
  std::string why;
  const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
  ASSERT_TRUE(pl) << why;
  struct Case {
    const char* what;
    Scene scene;
    Ask ask;
    bool panels = false;
  };
  const Case cases[] = {
      {"solid ones", {.back = true, .hills = true, .formula = true}, {.width = 256, .height = 144}},
      {"with images", {.formula = true, .images = true}, {}},
      {"turned about", {.formula = true, .turned = true}, {}},
      {"three steps", {.hills = true, .formula = true, .camera = .02f, .steps = 3}, {.steps = 3}},
      {"seen through", {.back = true, .hills = true, .formula = true, .images = true, .glass = true, .pile = 9}, {.width = 256, .height = 144}},
      {"under panels", {.hills = true, .formula = true, .glass = true, .pile = 6}, {.width = 256, .height = 144}, true},
  };
  const std::string lists = view_implementation(dev->deviceClass(), CountLinks::Granted);
  const bool tile_kernels = apple && dev->facts().tile.pixelBytes16x16;
  for (const Case& c : cases)
    for (const char* way : {"fused", "own", "tile"}) {
      const bool clear = c.scene.glass, tile = way == std::string("tile");
      if (c.panels && !apple) continue;  // where a lamp's whole light is drawn by the light's own nodes
      if (clear ? way == std::string("fused") || (tile && !tile_kernels) : tile) continue;
      SCOPED_TRACE(std::string(c.what) + ", " + way);
      Pair p;
      for (const bool aside : {false, true}) {
        Scene scene = c.scene;
        scene.unmirrored = true, scene.mirrored_aside = aside;
        auto desc = describe(meshes, scene, c.ask.width, c.ask.height);
        if (c.panels) desc = panels_for(*desc);
        Ask ask = c.ask;
        ask.fused = way == std::string("fused");
        if (clear) ask.view = lists + (tile ? ".tile" : ""), ask.pools = {{"nodes", 1 << 20}};
        LocalCapacityTable learned;  // of every node of the frame: panels have pools of their own
        std::vector<std::pair<std::string, A>> short_of;
        U attempts = 0;
        do {
          ASSERT_LT(attempts++, 8u) << short_of.back().first << " " << short_of.back().second;
          short_of.clear();
          Frame f;
          f.capacities = learned;
          ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, desc, meshes, store, ask, f));
          EXPECT_EQ(f.data->producers.view->mirrors, aside);
          EXPECT_EQ(f.ran().contains(raster_output_id(ask.form, dev->deviceClass())), ask.fused && ask.steps == 1);
          ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, aside ? p.fused : p.chain, nullptr, &short_of));
          learned = f.capacities;
        } while (!short_of.empty());
      }
      ASSERT_EQ(p.fused.size(), p.chain.size());
      EXPECT_TRUE(same(p));
      EXPECT_GT(std::set<std::uint8_t>(p.chain.begin(), p.chain.end()).size(), 32u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
