// Every closed-form fixture of the registry (tests/reference/closedform) through the frame loop: the registry, the preset
// and the 2D function that a finished video is drawn with, a frame made as a package's is (FrameMaker), and the engine's
// own job, sink and readback. Beside them the engine's view transforms, each on K4's patch set against OpenColorIO's CPU
// processor or its formula in float64. What each picture must be is computed on the CPU, from root I4, by code that shares
// nothing with a renderer.
//   pld-loop-closedform --out DIR [NAME...]
// PALLADION_2D=tier0 in the environment draws the overlays with today's 2D function, as it does in the daemon.
// Each fixture is drawn with the fused forms that production takes and again without any (the graph's tuning `unfused`),
// and the two must be the same bytes; the registry's run() judges them. Its entity ids are drawn beside, by a job of their
// own, because production asks for none and a frame that does takes other forms.
// Not drawn: engine.shutter, by which a finished video on Vulkan takes a moving 3D shutter of four steps or more from two
// views. It sweeps what moves through the whole shutter, and a fixture's expectation is of steps that stand still, as
// a number of steps asked for is drawn (`--shutter-steps`): c9-label-on-emitter's red ends 10 px further. It needs a closed form
// of its own.
// By a video's preset, so without edges by area (view3d/view.h, kClean), which `areas` judges by what the fixtures state for them.
// One fixture is known to miss, by a bound that nothing else fits in (known_miss, below).
// Writes DIR/frames/<name>.png, for the comparison between hosts, and DIR/results.json. On the device that
// $PALLADION_GPU_ADAPTER names, or the host's GPU, always under its validation: on Metal export MTL_DEBUG_LAYER=1 or
// MTL_SHADER_VALIDATION=1, one a run. Beside the shader checks the API's count every kernel's group memory twice and
// refuse the clouds' and the front's, which take more than half of what Metal allows. Exit 0 when every fixture passes, 1
// when one doesn't, 2 where nothing could be judged.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "ocio_views.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/reference/closedform.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/reference/image.h"
#include "palladion/reference/ocio_check.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/scene/bridge.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
namespace cf = reference::closedform;
namespace fs = std::filesystem;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

// ---- the engine's view transforms, as fixtures ---------------------------------------------------------------------

// The patch set, a pixel a patch: an opaque surface that emits the patch's colour.
cf::Built patches_under(const std::string& view) {
  const auto patches = reference::ocio::patches();
  const U width = reference::ocio::kPatchWidth, height = U(patches.size()) / width;
  cf::kit::Scene s(width, height, 1);
  cf::Built b;
  const cf::ToneMap shown = cf::tone_map(view, cf::kit::Scene::unit_exposure_ev100());
  const ir::Hash pixel = s.quad_mesh({0, 0, 1, 1}, 10);  // the first one, which each draw moves to its own
  for (U i = 0; i < patches.size(); ++i) {
    // Nothing emits less than nothing: a surface's emission is held to 0 and up, so the three patches with a channel below
    // 0 are seen as with that channel at 0. A colour outside sRGB reaches a look through a matte colour (lit_gpu_test).
    const auto up = [](double v) { return std::max(v, 0.); };
    const cf::Rgb light{up(patches[i].rgb[0]), up(patches[i].rgb[1]), up(patches[i].rgb[2])};
    const U d = s.draw(pixel, i + 1, schema::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, light);
    const float to[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(i % width), -float(i / width), 0, 1};
    s.snapshot().tier1->draws[d]->model = {schema::Mat4f(flatbuffers::span<const float, 16>(to))};
    b.expect.linear.push_back(shown(light));
    b.expect.entity.push_back(i + 1);
  }
  b.expect.width = width;
  b.expect.height = height;
  s.finish(b, view, 4);
  return b;
}

// One fixture for each view of the build's table. The one of that table that no file names, the fixtures' own stand-in,
// is what they hold. A view that the closed-form runner has no tone map for fails by name.
void register_views() {
  const auto& table = frame::detail::kOcio;
  for (std::size_t i = 0; i < table.count; ++i) {
    const std::string view = table.views[i].name;
    std::string name = "view-" + view;
    std::ranges::replace(name, ' ', '-');
    const cf::Registrar add{{name, "K4's patch set under " + view, [view] { return patches_under(view); }}};
  }
}

// ---- a fixture's frame ---------------------------------------------------------------------------------------------

// A job of one position: the snapshot's frame.
class OneFrame final : public loop::JobSource {
 public:
  OneFrame(const cf::RenderInput& in, source::FrameMaker maker)
      : name_(in.name), snapshot_(in.snapshot), resources_(in.resources), maker_(std::move(maker)) {}
  std::shared_ptr<const loop::Described> describe(U, U) override {
    static const source::Brought nothing{std::make_shared<const exprnodes::Package>(), nullptr};
    auto made = maker_.make(
        name_, [&](ir::Diagnostics& d, std::span<const ir::Hash>) { return scene::describe_snapshot(snapshot_, d); },
        [&](const ir::Hash& id) {
          const auto it = resources_.find(id);
          return it == resources_.end() ? std::span<const std::uint8_t>{} : std::span<const std::uint8_t>(it->second);
        },
        nothing);
    if (made->plan)
      for (const graph::Root& r : made->plan->roots)
        if (r.kind == graph::RootKind::Ids) ids_ = made->plan->nodes[r.node].ids;
    return made;
  }
  // The plan's product that holds the entity ids: none until the frame is described, or where none were asked for.
  std::optional<U> ids() const { return ids_; }

 private:
  const std::string name_;
  const cf::Bytes& snapshot_;
  const std::map<ir::Hash, cf::Bytes>& resources_;
  const source::FrameMaker maker_;
  std::optional<U> ids_;
};

struct Loop {
  std::unique_ptr<gpu::Device> device;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::Pipelines> pipelines[2];  // without edges by area, and with
  ir::Hash epoch;
  std::string overlay = coverage2d::kGroup;  // the 2D function: the daemon's, where nobody names another
  std::set<std::string> forms;               // every fused form of the registry, by its id

  explicit Loop(const char* self) {
    std::string why;
    gpu::DeviceOptions o;
#ifndef __APPLE__  // a device on Metal asked for its validation wants both of its tools at once
    o.validation = true;
#endif
    if (const char* asked = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = asked;
    device = gpu::Device::create(o, &why);
    require(device != nullptr, why);
    require(device->validationState().on(), "validation is not on: " + device->validationState().detail);
    if (const char* asked = std::getenv("PALLADION_2D"); asked && *asked) overlay = asked;
    source::Parts parts;
    parts.overlay = overlay;
    const auto base = source::make_registry(device->deviceClass(), parts);
    registry = source::add_kernels(*base, std::make_shared<const exprnodes::Package>());
    epoch = source::render_epoch(ir::blake3(ir::read_file(self, why).value()), *base, *device);
    for (const graph::FusedForm* f : registry->fused_forms())
      if (f->runs_on(device->deviceClass())) forms.insert(f->id);
  }

  std::shared_ptr<const graph::ResolvedPreset> preset(const cf::Bytes& asked, bool fused, bool areas) const {
    schema::PresetT fixture;
    flatbuffers::GetRoot<schema::Preset>(asked.data())->UnPackTo(&fixture);
    return source::make_preset("master-1080p", *registry, *device, [&](schema::PresetT& p) {
      // The fixture says what is drawn; which evaluator and which function draw it stay the preset's.
      fixture.settings->expr_evaluator = p.settings->expr_evaluator;
      fixture.settings->tier0_mode = p.settings->tier0_mode;
      p.settings = std::move(fixture.settings);
      for (auto& line : p.class_preferences) {
        if (!view3d::cleans(line->node)) continue;
        line->implementations.clear();
        if (areas) line->implementations.push_back(view3d::edge_group(2));
      }
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "unfused";
      t->value = !fused;
      p.tuning->entries.push_back(std::move(t));
    });
  }

  struct Drawn {
    cf::Bytes bytes;  // four a pixel: the colour, or the entity
    std::set<std::string> forms;
  };
  // An engine of its own for each, so that no frame reads what another made of the same content.
  Drawn draw(const cf::RenderInput& in, bool fused, bool ids, bool areas = false) {
    loop::EngineJob job;
    job.registry = registry;
    job.preset = preset(in.preset, fused, areas);
    auto& made = pipelines[areas];
    if (!made) made = source::warm_pipelines(*registry, *job.preset, *device, pipelines[!areas].get());
    job.pipelines = made;
    job.renderEpoch = epoch;
    Drawn out;
    std::mutex m;
    std::shared_ptr<OneFrame> frame;
    loop::EngineOptions options;
    options.onInstance = [&](loop::JobId, U, bool, const graph::Instance& i) {
      const std::lock_guard l(m);
      for (const auto& w : i.works)
        if (forms.contains(w.implementation)) out.forms.insert(w.implementation);
    };
    // The engine holds an output root's bytes for a sink and has no such thing for the entity buffer, which no shipping
    // command asks the loop for yet. The buffer is a readback product like the output's, of the same size, so this names
    // its slot in the output's place.
    if (ids)
      options.outputSlots = [&](loop::AttemptId, U, const graph::Unit& u) {
        std::vector<U> slots;
        for (U s = 0; s < u.slots.size(); ++s)
          if (u.slots[s].role == graph::SlotSite::Role::Product && frame->ids() == u.slots[s].index) slots.push_back(s);
        return slots;
      };
    loop::Engine engine(*device, std::move(options));
    const auto& settings = *job.preset->table.settings;
    media::LoopRawSinkOptions raw;
    raw.format = {settings.output_width, settings.output_height, {30, 1}};
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) {
      out.bytes.assign(bytes.begin(), bytes.end());
      return true;
    };
    std::string why;
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    frame = std::make_shared<OneFrame>(in, source::FrameMaker(registry, job.preset, engine.residents(),
                                                             {{graph::OutputKind::Rgba8}, false, ids}));
    job.spec.id = 1;
    job.spec.streams.push_back({1, 0});
    job.source = frame;
    job.sinks.push_back(std::move(sink));
    engine.add(std::move(job));
    if (!engine.wait(1, 600s) || !engine.settle(60s)) {
      std::fprintf(stderr, "%s: the job did not end\n", in.name.c_str());
      std::_Exit(2);
    }
    require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
    require(!out.bytes.empty(), ids ? "the frame has no entity ids" : "the frame has no bytes");
    require(fused || out.forms.empty(), "a fused form was taken where none may be");
    return out;
  }
};

// coverage2d counts a closed shape smaller than a pixel by its 64 samples (N5's design,
// docs/doperpowers/specs/2026-12-22-c12-n5-2d-function-design.md, line 42), and the labels of this fixture cover 57.5 of
// them: it gives 57 or 58, two codes off where one is allowed. That alone is let pass: the four labels of one straight
// edge each, by two codes. c4-edge-over-90 holds the same rule with edges whose area is exact.
constexpr const char* kKnown = "c9-overlay-over-90";
bool known_miss(const cf::Result& r, const std::string& overlay) {
  if (r.name != kKnown || overlay != coverage2d::kGroup || !r.error.empty() || r.entity_missing || r.entity_mismatches ||
      r.pixels_beyond_tolerance > 4 || r.max_code_diff > 2)
    return false;
  // Four pixels beyond are twelve channels at most, and `worst` has the sixteen that are farthest off.
  return std::ranges::all_of(r.worst, [&](const cf::WorstPixel& w) {
    return std::abs(w.got - w.expected) <= r.tolerance_codes || (w.y == 50 && w.x >= 40 && w.x < 40 + 4 * 48 && (w.x - 40) % 48 == 0);
  });
}

// The fixtures that state what they show by area, drawn so: the shares of 64 places, and so the light of a pixel's surfaces to within two of them. How many
// failed.
int areas(Loop& loop, const std::vector<std::string>& names, const std::function<void(const std::string&, const cf::Rendered&)>& save) {
  int failed = 0;
  for (const cf::Fixture& f : cf::fixtures()) {
    if (!names.empty() && std::ranges::find(names, f.name) == names.end()) continue;
    cf::Built b;
    try {
      b = f.build();
    } catch (const std::exception&) {
      continue;  // cf::run has said so
    }
    const cf::Expectation& e = b.expect;
    if (e.by_area.empty()) continue;
    const cf::RenderInput in{f.name, b.snapshot, b.preset, b.resources};
    const cf::Bytes plain = loop.draw(in, true, false).bytes;
    const cf::Rendered by{e.width, e.height, loop.draw(in, true, false, true).bytes, std::nullopt};
    const bool alike = by.rgba8 == loop.draw(in, false, false, true).bytes;
    save(f.name + ".areas", by);
    // `near`: as the areas have it, by the closed forms' own measure. `mended`: nearer to that than the samples' picture. A drawing's record says how much of
    // a pixel it covers and which of the four samples, not where in the pixel, so not all that lies under its edge can be near; none may be farther, but
    // for a step of light. `kept`: the samples' picture where nothing finds an edge to clean, as between a pixel's side and its outermost samples.
    const auto off = [&](const cf::Bytes& of, U i) {
      double most = 0;
      for (int c = 0; c < 3; ++c) most = std::max(most, std::abs(cf::srgb_decode(of[4 * i + c] / 255.) - e.by_area[i][c]));
      return most;
    };
    U near = 0, mended = 0, kept = 0, worse = 0;
    for (U i = 0; i < e.by_area.size(); ++i) {
      const double now = off(by.rgba8, i), was = off(plain, i);
      if (std::equal(&by.rgba8[4 * i], &by.rgba8[4 * i] + 4, &plain[4 * i])) kept += now > 2. / 64;
      else if (now <= 2. / 64) ++near;
      else if (now <= was + 1. / 64) ++mended;
      else if (worse++ < 6)
        std::printf("  pixel (%u, %u): %d, by area %.1f, without areas %d\n", i % e.width, i / e.width, by.rgba8[4 * i], 255 * cf::srgb_encode(e.by_area[i][0]), plain[4 * i]);
    }
    const bool pass = near && !worse && alike;
    std::printf("%-36s %s  of the pixels whose areas differ from their samples %u by area, %u nearer to it, %u as they were, %u farther from it%s\n", (f.name + ", edges by area").c_str(),
                pass ? "pass" : "FAIL", near, mended, kept, worse, alike ? "" : "; the unfused frame is another one");
    failed += !pass;
  }
  return failed;
}

std::string joined(const std::set<std::string>& names) {
  std::string out;
  for (const std::string& n : names) out += (out.empty() ? "" : ", ") + n;
  return out.empty() ? "no fused form" : out;
}

int run(int argc, char** argv) {
  std::string out;
  std::vector<std::string> names;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--out" && i + 1 < argc) out = argv[++i];
    else if (a.starts_with("--")) out.clear(), i = argc;
    else names.push_back(a);
  }
  if (out.empty()) {
    std::fprintf(stderr, "usage: pld-loop-closedform --out DIR [NAME...]\n");
    return 2;
  }
  fs::create_directories(fs::path(out) / "frames");
  register_views();
  Loop loop(argv[0]);

  std::map<std::string, cf::Rendered> unfused;  // of the fixtures where it is not the fused frame
  std::map<std::string, std::set<std::string>> took;
  const auto save = [&](const std::string& name, const cf::Rendered& r) {
    reference::write_png((fs::path(out) / "frames" / (name + ".png")).string(), {int(r.width), int(r.height), 4, r.rgba8});
  };
  auto results = cf::run(
      [&](const cf::RenderInput& in) {
        cf::Rendered by[2];
        const auto& settings = *flatbuffers::GetRoot<schema::Preset>(in.preset.data())->settings();
        for (const bool fused : {false, true}) {
          auto colour = loop.draw(in, fused, false);
          by[fused] = {settings.output_width(), settings.output_height(), std::move(colour.bytes), std::nullopt};
          if (fused) took[in.name] = std::move(colour.forms);
        }
        const cf::Bytes ids = loop.draw(in, true, true).bytes;
        by[true].entity.emplace(ids.size() / 4);
        std::memcpy(by[true].entity->data(), ids.data(), ids.size());
        save(in.name, by[true]);
        if (by[true].rgba8 != by[false].rgba8) {
          by[false].entity = by[true].entity;
          save(in.name + ".unfused", by[false]);
          unfused.emplace(in.name, std::move(by[false]));
        }
        return std::move(by[true]);
      },
      names);

  int failed = 0, known = 0;
  const auto say = [&](const cf::Result& r, const std::string& how) {
    const bool let = !r.pass && known_miss(r, loop.overlay);
    std::printf("%-36s %s  max %.0f code(s), %llu beyond, entity %llu/%llu mismatched (%s)%s%s\n", r.name.c_str(),
                r.pass ? "pass" : let ? "KNOWN" : "FAIL", r.max_code_diff, (unsigned long long)r.pixels_beyond_tolerance,
                (unsigned long long)r.entity_mismatches, (unsigned long long)r.entity_checked, how.c_str(),
                r.error.empty() ? "" : ": ", r.error.c_str());
    if (let) std::printf("  known: a closed shape smaller than a pixel is counted by 64 samples (N5's design, line 42)\n");
    if (r.pass && r.name == kKnown && loop.overlay == coverage2d::kGroup)
      std::printf("  %s passes now: take its exception (known_miss) out of cpp/render/source/tests/closedform.cpp\n", kKnown);
    for (std::size_t i = 0; !r.pass && i < std::min<std::size_t>(r.worst.size(), 4); ++i) {
      const auto& w = r.worst[i];
      std::printf("  pixel (%u, %u) channel %d: %d, not %d (%.3f)\n", w.x, w.y, w.channel, w.got, w.expected, w.expected_code);
    }
    failed += !r.pass && !let;
    known += let;
  };
  std::set<std::string> taken;
  for (const cf::Result& r : results) {
    say(r, joined(took[r.name]));
    taken.insert(took[r.name].begin(), took[r.name].end());
  }
  if (!unfused.empty()) {
    std::vector<std::string> which;
    for (const auto& [name, _] : unfused) which.push_back(name);
    std::printf("the unfused frame is another one, judged by itself:\n");
    for (const cf::Result& r : cf::run([&](const cf::RenderInput& in) { return unfused.at(in.name); }, which)) {
      say(r, "unfused");
      results.push_back(r);
      results.back().name += ".unfused";
    }
  }
  std::ofstream(fs::path(out) / "results.json") << cf::to_json(results);
  if (loop.registry->kind(view3d::kClean) && loop.device->deviceClass() == gpu::DeviceClass::VulkanCore) failed += areas(loop, names, save);

  // The fixtures speak for the forms they took. One that no fixture takes any more would go unjudged and nobody hear of it.
  std::string unjudged;
  for (const graph::FusedForm* f : loop.registry->fused_forms())
    if (names.empty() && loop.forms.contains(f->id) && f->chain.back().kind == graph::output_kind_id(graph::OutputKind::Rgba8) &&
        !taken.contains(f->id))
      unjudged += " " + f->id;
  if (!unjudged.empty()) std::printf("no fixture took%s\n", unjudged.c_str());

  if (names.empty() && loop.device->deviceClass() == gpu::DeviceClass::VulkanCore)
    std::printf("not judged here: engine.shutter, a video's moving 3D shutter from two views (no fixture has its closed form)\n");
  loop.device->wait(loop.device->mark());
  const auto errors = loop.device->errorCount();
  for (const gpu::Incident& i : loop.device->errors(0).incidents)
    std::fprintf(stderr, "backend error: %s: %s\n", i.codeName.c_str(), i.text.c_str());
  const auto& facts = loop.device->facts();
  std::printf("%s (%s): %zu fixtures, %d failed, %d known to miss, %zu with an unfused frame of its own, %llu backend errors\n",
              gpu::backendName(facts.backend), facts.adapter.c_str(), results.size(), failed, known, unfused.size(),
              (unsigned long long)errors);
  return failed || errors || !unfused.empty() || !unjudged.empty() || results.empty() ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) try {
  return run(argc, argv);
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-loop-closedform: %s\n", e.what());
  return 2;
}
