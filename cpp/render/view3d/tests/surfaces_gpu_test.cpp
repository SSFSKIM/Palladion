// engine.surfaces on a GPU: what its readers get, against the scene's triangles met by each sample's line of sight, in
// double.
#include <array>
#include <random>

#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"
#include "placed.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
using V = std::array<double, 3>;
V operator-(V a, V b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V operator+(V a, V b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V operator*(V a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
double dot(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(V a, V b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(V a) { return std::sqrt(dot(a, a)); }
V unit(V a) { return a * (1 / length(a)); }
constexpr double kPlaces[4][2] = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};

// ---- What a reader gets -----------------------------------------------------------------------------------------

struct Got {
  float at[3], flat[3], normal[3], place[2], depth;
  U samples, lit, triangle, index, draw, found;
};
struct Pixel {
  U count;
  Got surfaces[4];
};
static_assert(sizeof(Got) == 18 * 4 && sizeof(Pixel) == 73 * 4);
struct Push {
  A camera, chunks, words;
  U size[2];
  Surfaces surfaces;
};
static_assert(sizeof(Push) == check::push::control::gSurfaces::size);
constexpr char kRead[] = "check.read_surfaces", kWords[] = "check.words";

void register_reader(Registry& r) {
  std::string why;
  NodeKind k;
  k.id = kRead;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Ingest;
  PortDecl in;
  in.name = "surfaces";
  k.inputs = {in};
  k.output = [](const TypeArgs& a) { return ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, a.first(0)->raster}; };
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4, words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = kRead, i.id = "read";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{kSurfacesForm}}};
  i.exec.modules = {check::control()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csSurfaces", "check.surfaces"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    using enum gpu::Access;
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    Fragment f;
    f.cpu = true;
    f.slots = {{"camera", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"chunks", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"words"}};
    PassTemplate p, q;
    p.name = "read", p.cost = loop::test::fixture_cost(pc);
    p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::own(1), Read, cs}, {SlotRef::own(2), Write, cs}};
    for (const U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(0, 0, component), Read, cs});
    q.name = "back", q.kind = gpu::PassKind::Copy;
    q.uses = {{SlotRef::own(2), Read, copy}, {SlotRef::output(), Write, copy}};
    f.passes = {p, q};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{A(c.width) * c.height * sizeof(Pixel)}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {sizeof(SurfaceCamera), chunk_draws(*regions::FrameContext::from(c.frame).producers.view).size() * 4, A(c.width) * c.height * sizeof(Pixel)};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const auto& f = *regions::FrameContext::from(c.frame).producers.view;
    const SurfaceCamera camera = surface_camera(f.source->view->steps[0], f.width, f.height, (c.width - f.width) / 2);
    std::memcpy(c.stream[0].data(), &camera, sizeof camera);
    const auto chunks = chunk_draws(f);
    std::memcpy(c.stream[1].data(), chunks.data(), chunks.size() * 4);
  };
  i.exec.record = [](RecordContext& c) {
    if (c.template_index) {
      c.list.copy(c.pass, 0, 0, c.sizes.slots[2]);
      return;
    }
    auto* e = c.open();
    if (!e) return;
    const auto in = [&](U component) { return c.uses[3 + component][0]; };
    const Push push{e->address(c.uses[0][0]), e->address(c.uses[1][0]), e->address(c.uses[2][0]), {c.width, c.height},
                    {e->address(in(SurfacesRest)), e->handle(in(SurfacesK)), e->handle(in(SurfacesS)), e->handle(in(SurfacesMore))}};
    e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {"read"}, &why)) << why;
}

// ---- What opens the tiles ---------------------------------------------------------------------------------------

enum class Of { View, Front, Glass, Under, Opened };  // Front: of what fades
struct OpenPush {
  A from, tiles;
  U size[2], count, pad;
  A near;
};
static_assert(sizeof(OpenPush) == check::push::control::gOpen::size);
constexpr char kOpen[] = "check.open_tiles";
using OpenWords = std::function<std::vector<U>(const FrameData&)>;  // the form's words, then one a pixel

void register_open(Registry& r, const OpenWords& words) {
  std::string why;
  NodeKind k = *r.kind(kWideSurfaces);
  k.id = kOpen;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Implementation i;
  i.kind = kOpen, i.id = "open";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kOpenForm, "", {std::vector<std::string>{exprnodes::kForm}, {kOpenForm}}};
  i.exec.modules = {check::control()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csOpen", "check.open"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "open", p.cost = loop::test::fixture_cost(pc);
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    f.passes = {p};
    return f;
  };
  const auto tiles = [](const SizeContext& c) { return A(kOpenWords) + (c.width + 15) / 16 * ((c.height + 15) / 16); };
  i.exec.outputs = [=](const SizeContext& c) { return std::vector<std::vector<A>>{{tiles(c) * 4, 0}}; };
  i.exec.sizes = [=](const SizeContext& c) {
    Sizes s;
    s.slots = {(tiles(c) + A(c.width) * c.height) * 4};
    return s;
  };
  i.exec.cpu = [&words](const CpuContext& c) {
    const auto all = words(*regions::FrameContext::from(c.frame).producers.view);
    ASSERT_EQ(all.size() * 4, c.stream[0].size());
    std::memcpy(c.stream[0].data(), all.data(), all.size() * 4);
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto& out = c.uses[1];
    const OpenPush push{e->address(c.uses[0][0]), e->address(out[OpenTiles]), {c.width, c.height}, U(c.sizes.output_bytes[0][OpenTiles] / 4), 0, e->handle(out[OpenNear])};
    e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kOpen, gpu::DeviceClass::VulkanCore, {"open"}, &why)) << why;
}

struct Reader {
  gpu::Device& d;
  OpenWords words;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  TestStore store;
  std::shared_ptr<const FrameData> data;
  bool over = false;  // engine.surfaces.front has the raster of what is opaque from the view's own surfaces
  U attempts = 0;
  const bool kernels;  // whether formulas are answered for by kernels of their own, those of `package`
  explicit Reader(gpu::Device& device, std::shared_ptr<const exprnodes::Package> package = nullptr) : d(device), store(device), kernels(package != nullptr) {
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    register_surfaces_kind(r);
    register_surfaces(r);
    register_under_surfaces_kind(r);
    register_open(r, words);
    register_under_surfaces(r);
    if (package) register_surfaces_kernels(r, *package), exprnodes::add_kernel_evaluator(r, package);
    register_reader(r);
    std::string why;
    reg = r.freeze(&why);
    EXPECT_TRUE(reg) << why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const std::shared_ptr<const scene::FrameDescription>& desc, const Meshes& meshes, U width, U height, std::vector<Pixel>& out,
                  A dispatch_ns = 0, U margin = 0, Of of = Of::View) {
    Frame f;
    std::shared_ptr<const schema::PresetSettingsT> settings;
    ASSERT_NO_FATAL_FAILURE(preset_of(d, *reg, {.width = width, .height = height, .dispatch_ns = dispatch_ns, .kernels = kernels}, {}, f.preset, &settings));
    GraphBuilder b(*reg);
    const std::vector<Input> formulas = formula_surfaces(b, *desc->scene3);
    Params view{Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(0)};
    const U across = width + 2 * margin, down = height + 2 * margin;
    if (margin) view.push_back(Value::u32(across)), view.push_back(Value::u32(down));
    if (of == Of::Front || of == Of::Glass) view.push_back(Value::u32(of == Of::Glass));
    const std::string kind = of == Of::Under ? kWideUnderSurfaces : of == Of::Front || of == Of::Glass ? margin ? kWideFrontSurfaces : kFrontSurfaces : margin ? kWideSurfaces : kSurfaces;
    std::vector<std::vector<Input>> inputs{formulas};
    if (margin) inputs.emplace_back();  // `open`
    if (of == Of::Under || of == Of::Opened) inputs.back().push_back(Input::of(b.add(kOpen, view, {formulas, {}})));
    if (of == Of::Under) inputs.push_back(inputs.back());
    const char* const own = margin ? kWideDrawnSurfaces : kDrawnSurfaces;
    if (of == Of::Front || of == Of::Glass) {
      const Params same(view.begin(), view.end() - 1);
      inputs.push_back(over ? std::vector<Input>{Input::of(b.add(own, same, inputs))} : std::vector<Input>{});
    }
    const auto found = b.add(kind, view, inputs);
    b.picture(b.add(kRead, {}, {{Input::of(found)}}));
    f.built = b.build();
    ASSERT_TRUE(f.built.graph) << f.built.errors.at(0).message;
    f.canon = canonical(*f.built.graph);
    f.lowered = lower(f.canon.shape, *f.preset, *reg);
    ASSERT_TRUE(f.lowered.plan) << f.lowered.error;
    const ResourceFn resources = [&meshes](const ir::Hash& h) { return meshes(h); };
    regions::Producers producers;
    producers.view = data = std::make_shared<const FrameData>(desc, *settings, resources, store);
    producers.expressions = exprnodes::FrameData::make(*desc, exprnodes::Package::open(resources, exprnodes::surfaces_of({&desc, 1})));
    f.data = std::make_shared<const regions::FrameContext>(desc, *settings, resources, producers);
    for (attempts = 1;; ++attempts) {
      ASSERT_LE(attempts, 2u) << "drawn again with what it asked for, and that was too small";
      f.resolver = std::make_unique<LocalResolver>(d, d.derivedBudget());
      f.resolver->policy = [](const ProductRequest&) { return Answer::Keep; };
      f.ctx = {};
      f.ctx.graph = &*f.built.graph, f.ctx.canonical = &f.canon, f.ctx.plan = f.lowered.plan.get();
      f.ctx.registry = reg, f.ctx.preset = &*f.preset, f.ctx.resolver = f.resolver.get(), f.ctx.capacities = &f.capacities;
      f.ctx.pipelines = pl, f.ctx.device = &d, f.ctx.frame = f.data->context(), f.ctx.count_dispatches = true;
      f.inst = instantiate(f.ctx);
      ASSERT_TRUE(f.inst.instance) << f.inst.error;
      std::vector<std::uint8_t> bytes;
      std::vector<std::pair<std::string, A>> demands;
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, bytes, nullptr, &demands));
      if (!demands.empty()) {
        for (const auto& [role, demand] : demands) for (const std::string& one : {kind, std::string(own)}) f.capacities.learn({one, kernels ? "surfaces.ids.kernel" : surfaces_implementation(d.deviceClass()), role, f.preset->key}, demand);
        continue;
      }
      ASSERT_EQ(bytes.size(), std::size_t(across) * down * sizeof(Pixel));
      out.resize(std::size_t(across) * down);
      std::memcpy(out.data(), bytes.data(), bytes.size());
      return;
    }
  }
};

// ---- What is there ----------------------------------------------------------------------------------------------

struct Oracle {
  struct Hit {
    double w = 1e300;       // the clip w, which is the depth: all cameras here are perspective
    double second = 1e300;  // the next one's
    int draw = -1;
    U triangle = 0;  // of the draw
    V at{}, flat{}, normal{};
    bool behind = false;    // seen from the side that its normals leave
    double inside = 0;      // px to the nearest edge of the triangle
    double touch = 0;       // how far off another surface still touches it (tier1_depth.slang)
  };
  U width, height;
  std::vector<std::array<Hit, 4>> pixels;
  V eye;

  // Of a frame of `frame_w` by `frame_h`, with `margin` more on each side. `front`: what engine.surfaces.front shows.
  Oracle(const FrameData& f, const Meshes& meshes, U frame_w, U frame_h, U margin, Of of, const std::vector<U>* nearest = nullptr)
      : width(frame_w + 2 * margin), height(frame_h + 2 * margin), pixels(std::size_t(width) * height) {
    const U w = width, h = height;
    for (int a = 0; a < 3; ++a) eye[a] = f.view3d.steps[0].camPos[a];
    const bool front = of == Of::Front || of == Of::Glass;
    const DrawList& list = *f.view3d.list;
    std::vector<U> draws(list.opaque().begin(), list.opaque().end());
    if (front) draws.insert(draws.end(), list.order.begin() + (of == Of::Glass ? list.glass : list.fading), list.order.begin() + (of == Of::Glass ? list.others : list.glass));
    for (const U draw : draws) {
      const DrawRecord r = record_of(f.view3d, 0, draw);
      const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(meshes(f.source->scene3->draw(draw).mesh).data());
      const auto& p = *mesh->positions();
      const auto& at = *mesh->indices();
      for (U t = 0; t < at.size(); t += 3) {
        V local[3], world[3], n[3];
        double clip[3][3];
        for (int c = 0; c < 3; ++c) {
          for (int a = 0; a < 3; ++a) local[c][a] = float(p.Get(3 * at.Get(t + c) + a));
          for (int a = 0; a < 3; ++a) {
            world[c][a] = r.model[a] * local[c][0] + r.model[4 + a] * local[c][1] + r.model[8 + a] * local[c][2] + r.model[12 + a];
            const int row = a == 2 ? 3 : a;
            clip[c][a] = r.mvp[row] * local[c][0] + r.mvp[4 + row] * local[c][1] + r.mvp[8 + row] * local[c][2] + r.mvp[12 + row];
          }
        }
        const V local_flat = cross(local[1] - local[0], local[2] - local[0]);
        for (int c = 0; c < 3; ++c) {
          V from = local_flat;
          if (mesh->normals() && mesh->normals()->size())
            for (int a = 0; a < 3; ++a) from[a] = float(mesh->normals()->Get(3 * at.Get(t + c) + a));
          for (int a = 0; a < 3; ++a) n[c][a] = r.normal[a] * from[0] + r.normal[4 + a] * from[1] + r.normal[8 + a] * from[2];
        }
        double x[3], y[3];
        bool behind = false;
        for (int c = 0; c < 3; ++c) {
          behind |= clip[c][2] <= .1;
          x[c] = (clip[c][0] / clip[c][2] + 1) * frame_w / 2 + margin, y[c] = (1 - clip[c][1] / clip[c][2]) * frame_h / 2 + margin;
        }
        if (behind) continue;  // none here
        const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        const bool front = area < 0;  // counter-clockwise with y down
        if (!f.view3d.double_sided(draw) && front == ((r.meta[1] & 1) != 0)) continue;
        if (area == 0) continue;
        V flat = unit(cross(world[1] - world[0], world[2] - world[0]));
        if (dot(flat, eye - world[0]) < 0) flat = flat * -1;
        const int x0 = std::max(0, int(std::floor(std::ranges::min(x)))), x1 = std::min(int(w) - 1, int(std::floor(std::ranges::max(x))));
        const int y0 = std::max(0, int(std::floor(std::ranges::min(y)))), y1 = std::min(int(h) - 1, int(std::floor(std::ranges::max(y))));
        for (int py = y0; py <= y1; ++py)
          for (int px = x0; px <= x1; ++px)
            for (int s = 0; s < 4; ++s) {
              const double sx = px + kPlaces[s][0], sy = py + kPlaces[s][1];
              double b[3], inside = 1e300;
              for (int c = 0; c < 3; ++c) {
                const int i = (c + 1) % 3, j = (c + 2) % 3;
                const double e = (x[j] - x[i]) * (sy - y[i]) - (sx - x[i]) * (y[j] - y[i]);
                b[c] = e / area;
                inside = std::min(inside, e / area * std::abs(area) / std::hypot(x[j] - x[i], y[j] - y[i]));
              }
              if (inside < -.01) continue;
              double sum = 0;
              for (int c = 0; c < 3; ++c) b[c] /= clip[c][2], sum += b[c];
              for (double& each : b) each /= sum;
              double along = 0, down = 0;  // what 1/w changes by over a pixel
              for (int c = 0; c < 3; ++c) {
                const int i = (c + 1) % 3, j = (c + 2) % 3;
                along -= (y[j] - y[i]) / area / clip[c][2], down += (x[j] - x[i]) / area / clip[c][2];
              }
              Hit hit;
              hit.w = 1 / sum, hit.draw = int(draw), hit.triangle = t / 3, hit.flat = flat, hit.inside = inside, hit.behind = front == ((r.meta[1] & 1) != 0);
              hit.touch = hit.w * hit.w * (std::abs(along) + std::abs(down)) / 256;
              hit.at = world[0] * b[0] + world[1] * b[1] + world[2] * b[2];
              hit.normal = unit(n[0] * b[0] + n[1] * b[1] + n[2] * b[2]) * (front == ((r.meta[1] & 1) != 0) ? -1. : 1.);
              Hit& have = pixels[std::size_t(py) * w + px][s];
              if (nearest && (*nearest)[std::size_t(py) * w + px] == draw + 1) continue;
              if (hit.w <= have.w) hit.second = have.w - have.touch, have = hit;
              else have.second = std::min(have.second, hit.w - hit.touch);
            }
      }
    }
    if (front)
      for (auto& pixel : pixels)
        for (Hit& hit : pixel)
          if (std::ranges::contains(list.opaque(), U(hit.draw))) hit.draw = -1;
  }
  // One more than each pixel's nearest draw, 0 for none.
  std::vector<U> nearest() const {
    std::vector<U> out;
    for (const auto& hits : pixels) out.push_back(U(std::ranges::min(hits, {}, &Hit::w).draw + 1));
    return out;
  }
  // Whether the raster may see something else at a sample than this did: an edge or another surface is that near.
  static bool close(const Hit& h) {
    if (h.w > 1e299) return false;
    return h.inside < .02 || h.second - h.w < 1e-4 * h.w + h.touch;
  }
};

TEST(SurfacesGpu, APixelHasTheSurfacesThatItsSamplesSee) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Reader read(*dev);
  for (const auto& [scene, frame_width, frame_height, ns, margin, of] :
       {std::tuple{Scene{.back = true}, 128u, 72u, A(0), 0u, Of::View}, {Scene{.hills = true}, 250u, 141u, A(0), 0u, Of::View}, {Scene{.hills = true, .camera = .3f}, 128u, 72u, A(300'000), 0u, Of::View},
        {Scene{.back = true, .fov = .5f}, 128u, 72u, A(0), 48u, Of::View}, {Scene{.hills = true, .camera = .3f}, 131u, 61u, A(300'000), 21u, Of::View},
        {Scene{.back = true, .glass = true}, 250u, 141u, A(0), 0u, Of::Front}, {Scene{.glass = true, .camera = .3f}, 128u, 72u, A(300'000), 21u, Of::Front}, {Scene{.glass = true}, 250u, 141u, A(0), 0u, Of::Glass}, {Scene{.glass = true, .camera = .3f}, 128u, 72u, A(0), 21u, Of::Glass}, {Scene{.glass = true}, 128u, 72u, A(0), 0u, Of::View},
        {Scene{.back = true, .hills = true}, 250u, 141u, A(0), 24u, Of::Under}, {Scene{.hills = true, .camera = .3f}, 128u, 72u, A(300'000), 13u, Of::Under},
        {Scene{.back = true, .hills = true}, 250u, 141u, A(0), 24u, Of::Opened}, {Scene{.hills = true}, 44u, 25u, A(0), 0u, Of::View}}) {
    const bool small = frame_height < 30;  // where hardly a pixel of the hills shows one triangle
    SCOPED_TRACE(::testing::Message() << frame_width << "x" << frame_height << " hills " << scene.hills << " margin " << margin << " of " << int(of));
    std::vector<Pixel> got;
    // Two tiles of three are opened, and for Of::Under each of their pixels is without its nearest draw.
    std::vector<U> nearest;
    const auto opened = [](U tile) { return tile % 3 != 1; };
    read.words = [&, frame_width = frame_width, frame_height = frame_height, margin = margin](const FrameData& f) {
      const Oracle all(f, meshes, frame_width, frame_height, margin, Of::View);
      nearest = all.nearest();
      const U across = (all.width + 15) / 16, down = (all.height + 15) / 16;
      std::vector<U> words(kOpenWords + across * down);
      U n = 0;
      for (U t = 0; t < across * down; ++t)
        if (opened(t)) words[kOpenWords + n++] = t % across | t / across << 16;
      const U first[kOpenWords] = {6, n, 0, 0, n, 1, 1, 0};
      std::ranges::copy(first, words.begin());
      words.insert(words.end(), nearest.begin(), nearest.end());
      return words;
    };
    ASSERT_NO_FATAL_FAILURE(read(describe(meshes, scene, frame_width, frame_height), meshes, frame_width, frame_height, got, ns, margin, of));
    if (of == Of::Front || of == Of::Glass) {
      std::vector<Pixel> alone = got;
      read.over = true;
      ASSERT_NO_FATAL_FAILURE(read(describe(meshes, scene, frame_width, frame_height), meshes, frame_width, frame_height, got, ns, margin, of));
      read.over = false;
      U differ = 0;
      for (std::size_t i = 0; i < got.size(); ++i) {
        bool same = got[i].count == alone[i].count;
        for (U k = 0; same && k < got[i].count; ++k) same = got[i].surfaces[k].samples == alone[i].surfaces[k].samples && got[i].surfaces[k].triangle == alone[i].surfaces[k].triangle;
        differ += !same;
      }
      std::printf("[surfaces] over the view's own raster: %u of %zu pixels differ\n", differ, got.size());
      EXPECT_LE(differ, got.size() / 1000);  // at one depth with something opaque
    }
    if (of == Of::Front || of == Of::Glass) {  // of describe()'s six see-through things, by the first one's number
      const U first = read.data->source->scene3->draw_count - 6;
      const ChunkRange range = read.data->front(of == Of::Glass);
      const std::vector<abi::Chunk>& chunks = read.data->set->chunks;
      std::set<U> drawn;
      for (U k = 0; k < range.count; ++k) drawn.insert(chunks[range.first + k].draw);
      EXPECT_EQ(drawn, of == Of::Glass ? (std::set<U>{first + 1, first + 3}) : (std::set<U>{first, first + 2}));
    }
    const bool tiled = of == Of::Under || of == Of::Opened;
    const Oracle oracle(*read.data, meshes, frame_width, frame_height, margin, of == Of::Opened ? Of::View : of, of == Of::Under ? &nearest : nullptr);
    const U width = oracle.width, height = oracle.height;
    const double pixel = surface_camera(read.data->source->view->steps[0], frame_width, frame_height, margin).pixel;
    std::array<U, 5> counts{};
    std::set<U> indices;
    U closed = 0, checked = 0, wrong = 0, named = 0, exact = 0, unlit = 0, skipped = 0, parted = 0, joined = 0, rest = 0, behind = 0;
    const auto fail = [&](U px, U py, const std::string& what) {
      if (++wrong <= 8) ADD_FAILURE() << "at " << px << "," << py << ": " << what;
    };
    for (U py = 0; py < height; ++py)
      for (U px = 0; px < width; ++px) {
        const Pixel& p = got[std::size_t(py) * width + px];
        if (tiled && !opened(py / 16 * ((width + 15) / 16) + px / 16)) {
          EXPECT_EQ(p.count, 0u);
          ++closed;
          continue;
        }
        const auto& hits = oracle.pixels[std::size_t(py) * width + px];
        for (const auto& hit : hits) behind += hit.behind;
        ASSERT_LE(p.count, 4u);
        ++counts[p.count];
        U covered = 0, expected = 0;
        for (U s = 0; s < 4; ++s) expected |= U(hits[s].draw >= 0) << s;
        for (U k = 0; k < p.count; ++k) {
          EXPECT_FALSE(covered & p.surfaces[k].samples) << "a sample on two surfaces";
          EXPECT_TRUE(p.surfaces[k].samples) << "a surface of no sample";
          covered |= p.surfaces[k].samples;
          EXPECT_EQ(p.surfaces[k].index == ~0u, k == 0);
          if (!k) continue;
          EXPECT_TRUE(indices.insert(p.surfaces[k].index).second) << "two surfaces in one place";
          ++rest;
        }
        if (std::ranges::any_of(hits, Oracle::close)) {
          ++skipped;
          continue;
        }
        ++checked;
        if (covered != expected) {
          fail(px, py, "samples " + std::to_string(covered) + " for " + std::to_string(expected));
          continue;
        }
        for (U k = 0; k < p.count; ++k) {
          const Got& g = p.surfaces[k];
          const V at{g.at[0], g.at[1], g.at[2]}, flat{g.flat[0], g.flat[1], g.flat[2]}, normal{g.normal[0], g.normal[1], g.normal[2]};
          double off = 1e300, tilt = 0, shade = -1;
          double nearest = 1e300, farthest = 0;
          V mean{};
          for (U s = 0; s < 4; ++s) {
            if (!(g.samples >> s & 1)) continue;
            const auto& hit = hits[s];
            if (U(hit.draw) != g.draw) fail(px, py, "draw " + std::to_string(g.draw) + " for " + std::to_string(hit.draw));
            off = std::min(off, std::abs(dot(at - hit.at, hit.flat)));
            tilt = std::max(tilt, dot(flat, hit.flat)), shade = std::max(shade, dot(normal, hit.normal));
            nearest = std::min(nearest, hit.w), farthest = std::max(farthest, hit.w);
            mean = mean + hit.at;
          }
          mean = mean * (1. / std::popcount(g.samples));
          const double near = pixel * nearest;
          for (U a = 0; a < 4; ++a)
            for (U b = 0; b < a; ++b)
              if ((g.samples >> a & 1) && (g.samples >> b & 1) && hits[a].triangle != hits[b].triangle) {
                ++joined;
                if (dot(hits[a].normal, hits[b].normal) < .6 || std::abs(dot(hits[a].at - hits[b].at, hits[a].flat)) > 6 * near) fail(px, py, "two surfaces in one");
              }
          bool plane = p.count > 1;  // of one triangle, at a pixel of several surfaces: the point is on it, not only near
          U one = ~0u;
          for (U s = 0; s < 4; ++s)
            if (g.samples >> s & 1) plane &= one == ~0u || one == hits[s].triangle, one = hits[s].triangle;
          if (plane && ++exact && off > .05 * near) fail(px, py, "its point is " + std::to_string(off / near) + " px off its triangle");
          if (off > .8 * near) fail(px, py, "its point is " + std::to_string(off / near) + " px off");
          if (tilt < .9) fail(px, py, "its flat normal is another's");
          if (shade < .95) fail(px, py, "its shading normal is another's");
          if (g.depth < nearest * (1 - 2e-4) || g.depth > farthest * (1 + 2e-4)) fail(px, py, "its depth is past its samples'");
          if (dot(flat, oracle.eye - at) < 0) fail(px, py, "its flat normal looks away");
          const bool lit = read.data->source->scene3->draw(g.draw).domain == schema::RadiometricDomain::SceneReferred;
          if (bool(g.lit) != lit) fail(px, py, "whether it is lit");
          if (!g.found) fail(px, py, "its own fragment does not find it, or another's does");
          unlit += !lit;
          double middle[2]{};
          for (U s = 0; s < 4; ++s)
            if (g.samples >> s & 1) for (int a = 0; a < 2; ++a) middle[a] += kPlaces[s][a] / std::popcount(g.samples);
          named += std::abs(g.place[0] - middle[0]) + std::abs(g.place[1] - middle[1]) > 1e-6;
          for (U other = k + 1; other < p.count; ++other)
            for (U a = 0; a < 4; ++a)
              for (U b = 0; b < 4; ++b)
                if ((g.samples >> a & 1) && (p.surfaces[other].samples >> b & 1) && g.draw == p.surfaces[other].draw) {
                  ++parted;
                  if (hits[a].triangle == hits[b].triangle) fail(px, py, "one triangle in two surfaces");
                }
        }
      }
    std::printf("[surfaces] %ux%u: %u pixels checked, %u too close to tell; by surfaces %u %u %u %u %u; %u in the list, %u at a named sample, %u unlit, %u pairs parted and %u joined, %u wrong, %u attempts\n",
                width, height, checked, skipped, counts[0], counts[1], counts[2], counts[3], counts[4], rest, named, unlit, parted, joined, wrong, read.attempts);
    EXPECT_EQ(wrong, 0u);
    if (small) {
      EXPECT_GT(joined, 100u);
    } else {
      EXPECT_GT(checked, (width * height - closed) / 2);
      if (tiled) EXPECT_GT(closed, width * height / 4);
      EXPECT_GT(counts[1], 100u);
      EXPECT_GT(counts[2], of == Of::Glass ? 50u : 100u);
      if (of == Of::Front || of == Of::Glass) EXPECT_EQ(unlit, 0u);
      if (of == Of::View) EXPECT_GT(unlit, 100u);
      EXPECT_GT(exact, of == Of::View ? 500u : 100u);
      if (scene.back && of == Of::View) EXPECT_GT(behind, 100u);
      if (scene.hills) EXPECT_GT(joined, 100u);
    }
    if (!indices.empty()) EXPECT_EQ(*indices.rbegin() + 1, indices.size()) << "the list has holes";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The rings of describe(), which are given as a formula: at each pixel the normal is the ring's where the line of sight meets
// it, however coarse the triangles are that said where to look. One whose u is read from samples has its corners' normals.
TEST(SurfacesGpu, AHitOnAFormulaIsMovedOntoIt) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  const auto desc_of = [&](const Scene& s, U w, U h) { return describe(meshes, s, w, h); };
  const std::shared_ptr<const scene::FrameDescription> all[] = {desc_of({.formula = true, .crowd = true}, 128, 72), desc_of({.formula = true, .turned = true}, 128, 72)};
  const auto package = exprnodes::Package::open([&meshes](const ir::Hash& h) { return meshes(h); }, exprnodes::surfaces_of(all));
  double today = 0;  // the share of the pixels whose normal is the ring's where it stays the corners'
  struct Case {
    const char* name;
    bool kernels = false, sampled = false, turned = false, crowd = false;
    float camera = 0;
    U margin = 0;
  };
  for (const auto& [name, kernels, sampled, turned, crowd, camera, margin] :
       {Case{.name = "samples", .sampled = true}, {.name = "tape"}, {.name = "tape, from aside, with a margin", .camera = .3f, .margin = 16}, {.name = "kernel", .kernels = true},
        {.name = "kernel, from aside, with a margin", .kernels = true, .camera = .3f, .margin = 16}, {.name = "kernel, the backs seen, u running down", .kernels = true, .turned = true},
        {.name = "tape, the backs seen, u running down", .turned = true}, {.name = "kernel, of 41", .kernels = true, .crowd = true}}) {
    SCOPED_TRACE(name);
    Reader read(*dev, kernels ? package : nullptr);
    constexpr U width = 400, height = 225;
    std::vector<Pixel> got;
    ASSERT_NO_FATAL_FAILURE(read(desc_of({.formula = true, .sampled = sampled, .turned = turned, .crowd = crowd, .camera = camera}, width, height), meshes, width, height, got, 0, margin));
    const FrameData& f = *read.data;
    const double pixel = surface_camera(f.source->view->steps[0], width, height, margin).pixel;
    V eye;
    for (int a = 0; a < 3; ++a) eye[a] = f.view3d.steps[0].camPos[a];
    U seen = 0, exact = 0, off = 0, past = 0;
    for (const Pixel& p : got)
      for (U k = 0; k < p.count; ++k) {
        const Got& g = p.surfaces[k];
        const scene::Draw3& draw = f.source->scene3->draw(g.draw);
        if (draw.kind != scene::Draw3::Kind::Kernel) continue;
        ++seen;
        const DrawRecord r = record_of(f.view3d, 0, g.draw);
        const double wide = 1 + .15 * std::sin(double(draw.kernel.params[0]));
        // In the ring's own space, which is turned and moved alone.
        const auto own = [&](V w) { return V{dot(w, {r.model[0], r.model[1], r.model[2]}), dot(w, {r.model[4], r.model[5], r.model[6]}), dot(w, {r.model[8], r.model[9], r.model[10]})}; };
        const V at{g.at[0], g.at[1], g.at[2]}, way = own(unit(at - eye));
        V on = own(at - V{r.model[12], r.model[13], r.model[14]}), n{};
        double gap = 1;
        for (int i = 0; i < 30; ++i) {
          const double rho = std::hypot(on[0], on[1]), tube = std::hypot(rho - wide, on[2]);
          gap = tube - .35;
          n = unit({(rho - wide) * on[0] / rho, (rho - wide) * on[1] / rho, on[2]});
          on = on - way * (gap / dot(n, way));
        }
        const V got_normal = own({g.normal[0], g.normal[1], g.normal[2]});
        // Where the line leaves the ring, or passes it, no place is asked for.
        if (!(std::abs(gap) < 1e-9) || dot(n, way) > -.1 || length(on - own(at - V{r.model[12], r.model[13], r.model[14]})) > 20 * pixel * g.depth) {
          ++past;
          continue;
        }
        // What 11 bits a side leave of a normal, and a sixteenth of a pixel, across the line of sight, on a tube of .35.
        length(got_normal - n) < 1.5e-3 + pixel * g.depth / 16 / .35 / -dot(n, way) ? ++exact : ++off;
      }
    std::printf("[formula] %s: %u of a ring, %u with its normal, %u not, %u past it\n", name, seen, exact, off, past);
    EXPECT_GT(exact + off, 8000u);
    EXPECT_LT(past, seen / 8);
    if (sampled) today = double(exact) / (exact + off);
    else EXPECT_GT(exact, (exact + off) * 95 / 100);  // but along the outline, where a line may find no place, or a pixel several normals
  }
  EXPECT_LT(today, .5);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
