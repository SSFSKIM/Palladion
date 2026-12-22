// pld-overlay2d-frames: frame-level identity through the graph (the plan's D13b and D13c) and N3's reuse property on
// engine.overlay2d. The production chain is the loop's: this node, the production composite and the loop's own
// engine.out.rgba8, so what is compared is the frame a cache or a raw sink stores.
//
// Every frame of the corpus (check_corpus.h: the fixtures, the packages, the W-math capture; the covering subset under
// PLD_OVERLAY2D_FRAMES=cover) is rendered as its overlay-only projection (its 3D section emptied on both sides: the
// plan's frames without 3D) four ways on one physical device:
// - today's FrameRenderer on cpp/rhi (the legacy picture: RGBA8 and the entity buffer), with a preset of the same
//   settings;
// - the graph with N4's one control, which restores both things production changes: the composite compiled with default
//   contraction (regions::testing::default_contraction) and engine.out.rgba8 with today's transfer (writeFinal's pow,
//   shaders/loop/present.slang). Neither alone gives today's frame;
// - the graph as production has it (contraction pinned off in both), twice.
// Each new chain also roots a test-only engine.out.nv12 that reads the display-linear words back
// (overlay2d_frame_words.slang).
// D13b (binding): the control's RGBA8 equals the legacy picture in every channel, and its ids equal the legacy entity
// buffer. D13c (binding): the production chain equals itself run to run in every code, display-linear word and id, and
// its ids equal the legacy entity buffer; each channel where it differs from the legacy picture is printed with its
// location, the three codes and the production and control display-linear words, and classed where the codes are
// adjacent, the control equals the legacy picture at that pixel, and production's code is the one the specification
// gives its word (the loop's CPU reference, output_reference.h): "contraction" where the display-linear words differ,
// else "transfer" (equal words given another code). Anything else, alpha included, is unexplained, goes to the
// coordinator and the advisor, and fails the case. Counts per class per entry.
// On a device that runs no kernels the flows run and nothing is compared. PLD_OVERLAY2D_REFERENCE=determinism, and only
// it, makes the control chain run again the reference (the determinism fallback, said on a line; Frames).
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdio>

#include "check_corpus.h"
#include "closedform_render.h"
#include "output_reference.h"
#include "palladion/render/frame/frame.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/reference.h"
#include "palladion/shaders/pld_loop_present_shaders.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;
namespace words = controls::push::overlay2d_frame_words;

constexpr char kWordsForm[] = "check.overlay2d.linear-words.v1";

struct WordsPush {
  std::uint64_t words;
  std::uint32_t width, height;
  std::uint64_t picture;
};
static_assert(sizeof(WordsPush) == words::gW::size && offsetof(WordsPush, words) == words::gW::offset::words &&
              offsetof(WordsPush, width) == words::gW::offset::width &&
              offsetof(WordsPush, height) == words::gW::offset::height &&
              offsetof(WordsPush, picture) == words::gW::offset::picture);

/// The frame's outputs: engine.out.rgba8 as the loop implements it, or with today's transfer in place of its thresholds
/// (the same recording and cut); and engine.out.nv12 as a fixture that reads the display-linear words back.
void register_outputs(Registry& r, bool control) {
  using enum gpu::Access;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  loop::register_output_forms(r);
  Component c;
  c.name = "linear-words";
  c.kind = gpu::SlotKind::Bytes;
  c.memory = gpu::Memory::Readback;
  c.record_bytes = 16;
  require(r.add_form({kWordsForm, {c}, "exact"}, &error));
  Implementation codes = loop::output_implementation_of(OutputKind::Rgba8);
  if (control) {
    const auto module = loop::present::present();
    codes.id = "check.overlay2d.present-transfer";
    codes.exec.modules = {module};
    codes.exec.pipelines = {gpu::ComputePipelineDesc{module, "csWriteFinal", codes.id}};
  }
  Implementation i;
  i.kind = output_kind_id(OutputKind::Nv12);
  i.id = "check.overlay2d.words";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kWordsForm, "", {{regions::kPicture}}};
  const auto module = controls::overlay2d_frame_words();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "frame_words", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "check.words";
    p.kind = gpu::PassKind::Compute;
    p.uses.push_back({SlotRef::input(0), Read, gpu::kStageCompute});
    p.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
    // A test pass's estimate, generous for one copy a texel, so apple_tile's lowering admits it (a 4K frame, 1.7 ms).
    p.cost = Cost{Cost::Fs::fs(6'500'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(200'000)}}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    WordsPush p{e->address(c.uses[1][0]), c.width, c.height, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines.front(), &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  for (const Implementation& x : {codes, i}) {
    require(r.add_implementation(x, &error));
    for (auto cls : x.classes) require(r.prefer(x.kind, cls, {x.id}, &error));
  }
}

/// The frame registry: this node with the production composite and output, or with N4's control in their place.
std::shared_ptr<const RegistrySnapshot> frame_registry(bool control) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  // The production composite registers the overlay form itself and refuses one registered before it, so it comes
  // first and this node checks the form it finds; the control accepts an equal form registered first (#402), so the
  // node comes first there. regions::ensure_overlay_form (the advisor's follow-up row) makes the order free.
  if (control) {
    register_overlay2d(r);
    regions::testing::default_contraction(r);
  } else {
    regions::register_composite(r);
    register_overlay2d(r);
  }
  register_outputs(r, control);
  return r.freeze();
}

/// `d` as a frame without 3D, for both sides: its 3D section emptied (overlay_only) and its view holding the one
/// sentinel camera step and zero exposure, as a snapshot with an empty Tier-1 section must (snapshot.cpp); the frame
/// size, background and overlay steps kept, `d` pinned. Neither the camera nor the exposure shows without 3D.
std::shared_ptr<const scene::FrameDescription> without_3d(const std::shared_ptr<const scene::FrameDescription>& d) {
  auto p = std::make_shared<scene::FrameDescription>(*overlay_only(d));
  auto v = std::make_shared<scene::View>(*p->view);
  v->steps = {scene::CameraStep{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}};
  v->exposure_ev100 = 0;
  v->hash = scene::view_hash(*v);
  p->view = std::move(v);
  std::vector<scene::Hash> steps;
  for (const auto& o : p->overlay) steps.push_back(o->hash);
  p->digest = scene::sections_digest(p->view->hash, p->scene3->hash, steps);
  p->pins.push_back(d);
  return p;
}

/// A frame as both new chains give it: codes (RGBA8, row-major, alpha 255), display-linear words, opening ids.
struct Picture {
  std::uint32_t width = 0, height = 0;
  std::vector<std::uint8_t> rgba8;
  std::vector<std::uint32_t> linear, ids;
};

/// Runs every unit of one frame's instance in order, its resolver shared with other frames when `resolver` is given.
struct FrameRun {
  std::optional<graph::ResolvedPreset> preset;
  schema::PresetSettingsT settings;
  std::shared_ptr<const FrameData> data;
  std::string error;

  Picture run(gpu::Device& dev, const std::shared_ptr<const RegistrySnapshot>& reg,
              const std::shared_ptr<const graph::Pipelines>& pipes,
              const std::shared_ptr<const scene::FrameDescription>& d, const Resources& resources, std::uint32_t steps,
              std::uint32_t width, std::uint32_t height, LocalResolver& resolver) {
    Picture out;
    out.width = width;
    out.height = height;
    // Today's renderer takes the frame's snapshot, which must be in its one encoding: checked here on every executor
    // (the trace device's included), so a projection or a fixture that today's side would refuse fails before any GPU.
    if (const ir::Diagnostics v = scene::validate_description(*d, steps); v.has_errors())
      return fail("today's renderer would refuse the frame: " + v.items().front().message), out;
    auto p = builtin_preset("preview", *reg);
    if (!p) return fail("no preview preset"), out;
    p->settings->shutter_steps = steps;
    p->settings->output_width = width;
    p->settings->output_height = height;
    settings = *p->settings;
    preset = resolve_preset(*p, *reg, dev.deviceClass(), dev.facts(), &error);
    if (!preset) return out;
    data = FrameData::make(*d);
    regions::FrameContext ctx(d, settings, resources, regions::Producers{data, nullptr, nullptr});
    auto built = build_today(*d, *reg, {{OutputKind::Rgba8, OutputKind::Nv12}, false, true});
    if (!built.graph) return fail(built.errors.at(0).to_string()), out;
    const Canonical canon = canonical(*built.graph);
    auto lowered = lower(canon.shape, *preset, *reg);
    if (!lowered.plan) return fail(lowered.error), out;
    InstanceContext ic;
    ic.graph = &*built.graph;
    ic.canonical = &canon;
    ic.plan = lowered.plan.get();
    ic.registry = reg;
    ic.preset = &*preset;
    ic.resolver = &resolver;
    ic.pipelines = pipes;
    ic.device = &dev;
    ic.frame = ctx.context();
    ic.count_dispatches = true;  // test-only: a record call over its Cost::dispatches fails by name
    const Instantiated in = instantiate(ic);
    if (!in.instance) return fail(in.error), out;
    const std::uint64_t plane = std::uint64_t(width) * height;
    std::vector<std::shared_ptr<gpu::Frame>> frames;
    gpu::Serial last = 0;
    for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
      const Unit& u = in.instance->units[ui];
      auto a = dev.admit(dev.frameBudget(), u.reservation);
      if (!a.frame) return fail("unit " + std::to_string(ui) + " not admitted: " + a.what), release(frames), out;
      frames.push_back(a.frame);
      if (!prepare(*in.instance, ui, *a.frame, ic, &error)) return release(frames), out;
      auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
      if (rec->state() != gpu::RecordingState::Recording) return fail("refused: " + rec->refusal()), release(frames), out;
      if (!record(*in.instance, ui, *rec, dev, ic, &error)) return release(frames), out;
      rec->onSegment([&, raw = rec.get(), unit = &u](gpu::SegmentEvent&) {
        for (std::uint32_t i = 0; i < unit->graph.slots.size(); ++i) {
          if (unit->graph.slots[i].memory != gpu::Memory::Readback) continue;
          const auto bytes = raw->readback(i);
          const std::string& label = unit->labels.slots[i];
          const auto take = [&](auto& into, std::uint64_t elements) {
            if (bytes.size() != elements * sizeof into[0]) return fail(label + ": read back at another size");
            if (!into.empty()) return fail(label + ": read back twice");
            into.resize(elements);
            std::memcpy(into.data(), bytes.data(), bytes.size());
          };
          if (label.starts_with("engine.out.rgba8#")) take(out.rgba8, plane * 4);
          else if (label.starts_with("engine.out.nv12#")) take(out.linear, plane * 4);
          else if (label.starts_with("engine.composite#")) take(out.ids, plane);  // its ids root
          else fail(label + ": a root this frame does not ask for");
        }
      });
      for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef seg{rec, s};
        last = dev.submit({&seg, 1});
        if (!last) return fail("submit refused: " + rec->refusal()), release(frames), out;
      }
    }
    try {
      const gpu::Completion done = dev.wait(last);
      if (done.outcome != gpu::Outcome::Completed) fail("not completed: " + done.what);
    } catch (const std::exception& x) {
      fail(std::string("not completed: ") + x.what());
    }
    release(frames);
    if (!error.empty()) return out;
    if (out.rgba8.empty() || out.linear.empty() || out.ids.empty()) return fail("not captured"), out;
    return out;
  }

 private:
  void fail(std::string e) {
    if (error.empty()) error = std::move(e);
  }
  static void release(std::vector<std::shared_ptr<gpu::Frame>>& frames) {
    for (auto& f : frames) f->release();
    frames.clear();
  }
};

/// Today's whole frame for `d` (its snapshot), with a preset of `settings` resolved for the rhi device.
frame::CpuFrame legacy_frame(rhi::Device& dev, const schema::PresetSettingsT& settings, const scene::FrameDescription& d,
                             const Resources& resources) {
  schema::PresetT p;
  p.settings = std::make_unique<schema::PresetSettingsT>(settings);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::Preset::Pack(b, &p));
  const auto resolved = frame::testing::resolve({b.GetBufferPointer(), b.GetSize()}, dev.caps());
  frame::FrameOptions o;
  o.slots = 1;
  o.worker_threads = 4;
  frame::FrameRenderer legacy(dev, resolved, o);
  const std::vector<std::uint8_t> snapshot = scene::to_snapshot(d);
  frame::FrameInput in;
  in.snapshot = snapshot;
  in.resources = [&](const ir::Hash& h) { return resources(h); };
  in.entity = true;
  return legacy.read(legacy.render(in));
}

struct ChannelMiss {
  std::uint64_t frame = 0;
  std::uint32_t x = 0, y = 0, channel = 0;
  int legacy = 0, production = 0, control = 0;
  std::uint32_t production_word = 0, control_word = 0;
  const char* why = "";
};

struct FrameTotals {
  std::uint64_t frames = 0, pixels = 0;
  std::uint64_t control_channels = 0, control_ids = 0;           // D13b: differing from legacy
  std::uint64_t repeat_codes = 0, repeat_words = 0, repeat_ids = 0;  // D13c: run to run
  std::uint64_t production_ids = 0;                              // D13c: ids against legacy
  std::uint64_t contraction = 0, transfer = 0;                    // D13c classes (channels), explained
  std::uint64_t adjacent_control_differs = 0, not_adjacent = 0, miscoded = 0;  // and not
  std::uint64_t words_same_code = 0;  // production words that differ from the control's under an equal code
  std::uint64_t most_contraction = 0, most_words_same_code = 0;  // the largest of each in one frame
  std::vector<ChannelMiss> control_first, production_first;
  std::uint64_t unexplained() const { return adjacent_control_differs + not_adjacent + miscoded; }
};

void compare_frame(const frame::CpuFrame& legacy, const Picture& control, const Picture& production,
                   const Picture& repeat, std::uint64_t frame, FrameTotals& t) {
  const std::uint64_t plane = std::uint64_t(control.width) * control.height;
  const std::uint64_t contraction_before = t.contraction, words_before = t.words_same_code;
  ++t.frames;
  t.pixels += plane;
  for (std::uint64_t j = 0; j < plane * 4; ++j) {
    const std::uint32_t px = std::uint32_t(j / 4), x = px % control.width, y = px / control.width,
                        ch = std::uint32_t(j % 4);
    const int l = legacy.rgba8[j], c = control.rgba8[j], p = production.rgba8[j];
    if (c != l) {
      ++t.control_channels;
      if (t.control_first.size() < kMisses)
        t.control_first.push_back({frame, x, y, ch, l, p, c, production.linear[j], control.linear[j], "control"});
    }
    if (p != repeat.rgba8[j]) ++t.repeat_codes;
    if (production.linear[j] != repeat.linear[j]) ++t.repeat_words;
    if (p == l) {
      if (production.linear[j] != control.linear[j]) ++t.words_same_code;
      continue;
    }
    const bool adjacent = std::abs(p - l) == 1;
    const bool control_equal = std::memcmp(&control.rgba8[px * 4], &legacy.rgba8[px * 4], 4) == 0;
    // Production's code is the one the specification gives its own word (the loop's reference; alpha is never explained).
    const bool coded = ch < 3 && p == loop::reference::srgb_code(std::bit_cast<float>(production.linear[j]));
    const char* why = "not adjacent";
    if (!adjacent) ++t.not_adjacent;
    else if (!control_equal) why = "adjacent, control differs", ++t.adjacent_control_differs;
    else if (!coded) why = "not its word's code", ++t.miscoded;
    else if (production.linear[j] != control.linear[j]) why = "contraction", ++t.contraction;
    else why = "transfer", ++t.transfer;
    if (t.production_first.size() < kMisses)
      t.production_first.push_back({frame, x, y, ch, l, p, c, production.linear[j], control.linear[j], why});
  }
  for (std::uint64_t i = 0; i < plane; ++i) {
    if (control.ids[i] != legacy.entity[i]) ++t.control_ids;
    if (production.ids[i] != legacy.entity[i]) ++t.production_ids;
    if (production.ids[i] != repeat.ids[i]) ++t.repeat_ids;
  }
  t.most_contraction = std::max(t.most_contraction, t.contraction - contraction_before);
  t.most_words_same_code = std::max(t.most_words_same_code, t.words_same_code - words_before);
}

void print_frames(const std::string& entry, const FrameTotals& t, std::uint64_t expected_frames, std::uint64_t expected_pixels,
           double seconds) {
  std::printf("{\"arm\": \"frames\", \"entry\": \"%s\", \"frames\": %llu, \"frames_expected\": %llu, \"pixels\": %llu, "
              "\"pixels_expected\": %llu, \"control_channels_differing\": %llu, \"control_ids_differing\": %llu, "
              "\"repeat_codes_differing\": %llu, \"repeat_words_differing\": %llu, \"repeat_ids_differing\": %llu, "
              "\"production_ids_differing\": %llu, \"production_channels\": {\"contraction\": %llu, \"transfer\": %llu, "
              "\"adjacent, control differs\": %llu, \"not adjacent\": %llu, \"not its word's code\": %llu}, "
              "\"contraction_most_in_one_frame\": %llu, "
              "\"production_words_differing_same_code\": %llu, \"production_words_differing_same_code_most_in_one_frame\": "
              "%llu, \"seconds\": %.1f}\n",
              entry.c_str(), (unsigned long long)t.frames, (unsigned long long)expected_frames,
              (unsigned long long)t.pixels, (unsigned long long)expected_pixels,
              (unsigned long long)t.control_channels, (unsigned long long)t.control_ids,
              (unsigned long long)t.repeat_codes, (unsigned long long)t.repeat_words, (unsigned long long)t.repeat_ids,
              (unsigned long long)t.production_ids, (unsigned long long)t.contraction, (unsigned long long)t.transfer,
              (unsigned long long)t.adjacent_control_differs, (unsigned long long)t.not_adjacent,
              (unsigned long long)t.miscoded,
              (unsigned long long)t.most_contraction, (unsigned long long)t.words_same_code,
              (unsigned long long)t.most_words_same_code, seconds);
  for (const auto* list : {&t.control_first, &t.production_first})
    for (const ChannelMiss& m : *list)
      std::printf("{\"entry\": \"%s\", \"differs\": \"%s\", \"frame\": %llu, \"x\": %u, \"y\": %u, \"channel\": %u, "
                  "\"legacy\": %d, \"production\": %d, \"control\": %d, \"production_word\": \"0x%08x\", "
                  "\"control_word\": \"0x%08x\"}\n",
                  entry.c_str(), m.why, (unsigned long long)m.frame, m.x, m.y, m.channel, m.legacy, m.production,
                  m.control, m.production_word, m.control_word);
  std::fflush(stdout);
}

/// The fixed state of a run: the device, the oracle's rhi device, and both registries warmed. The reference is today's
/// renderer, and an oracle that cannot open fails the run. Only PLD_OVERLAY2D_REFERENCE=determinism (check.sh sets it
/// on lavapipe alone, where today's cpp/rhi cannot open) makes it the control chain's own second run instead, said on a
/// line: the control against its repeat, production run to run, production's ids against the control's, and
/// production's channels classified against the control by the same rule; nothing is compared with today's renderer.
/// Never automatic: a device whose oracle failed to open for a new cause would pass with the weaker check unseen.
struct Frames {
  gpu::Device* dev;
  std::unique_ptr<Oracle> oracle;
  bool determinism = false;
  std::shared_ptr<const RegistrySnapshot> control, production;
  std::shared_ptr<const graph::Pipelines> control_pipes, production_pipes;

  explicit Frames(gpu::Device& d) : dev(&d) {}
  bool open() {
    say_validation(*dev);
    std::string why;
    control = frame_registry(true);
    production = frame_registry(false);
    control_pipes = graph::Pipelines::warm(*control, *dev, nullptr, &why);
    production_pipes = graph::Pipelines::warm(*production, *dev, nullptr, &why);
    EXPECT_TRUE(control_pipes && production_pipes) << why;
    const char* v = std::getenv("PLD_OVERLAY2D_REFERENCE");
    const std::string asked = v ? v : "";
    if (!asked.empty() && asked != "determinism") {
      ADD_FAILURE() << "PLD_OVERLAY2D_REFERENCE is unset or determinism, not '" << asked << "'";
      return false;
    }
    if (asked == "determinism") {
      determinism = true;
    } else if (tk::runsKernels(*dev)) {
      std::string reason;
      oracle = Oracle::open(tk::executor(), tk::options().validation, reason);
      EXPECT_TRUE(oracle) << reason;
    }
    std::printf("{\"reference\": \"%s\"}\n", determinism ? "determinism (asked): control against its repeat and production "
                                                        "against the control only; not compared with today's renderer"
                                                      : oracle ? "today's renderer" : "none (no kernels run)");
    std::fflush(stdout);
    return control_pipes && production_pipes;
  }
  bool compares() const { return oracle || determinism; }

  /// The reference frame: today's (the oracle), or the control chain run again (determinism).
  frame::CpuFrame reference(const schema::PresetSettingsT& settings, const std::shared_ptr<const scene::FrameDescription>& d,
                            const Entry& e, std::string& error) {
    if (oracle) return legacy_frame(oracle->device(), settings, *d, e.resources);
    Picture again = picture(true, d, e, error);
    return frame::CpuFrame{again.width, again.height, std::move(again.rgba8), std::move(again.ids)};
  }

  Picture picture(bool use_control, const std::shared_ptr<const scene::FrameDescription>& d, const Entry& e,
                  std::string& error, schema::PresetSettingsT* settings = nullptr) {
    LocalResolver resolver(*dev, dev->derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    FrameRun r;
    Picture p = r.run(*dev, use_control ? control : production, use_control ? control_pipes : production_pipes, d,
                      e.resources, e.steps, e.width, e.height, resolver);
    if (settings) *settings = r.settings;
    error = r.error;
    return p;
  }
};

TEST(Overlay2dFrames, TheControlEqualsTodaysFrameAndTheProductionChainIsClassified) {
  PLD_GPU_OPEN(device, tk::options());
  Frames f(*device);
  ASSERT_TRUE(f.open());
  PathStore store;
  const auto entries = corpus(store, f.dev->deviceClass());
  std::uint64_t unexplained = 0, frames_run = 0;
  for (const Entry& e : entries) {
    const auto t0 = Clock::now();
    FrameTotals t;
    for (std::uint32_t i : e.pick) {
      const auto d = without_3d(e.frames[i]);
      std::string error;
      schema::PresetSettingsT settings;
      const Picture control = f.picture(true, d, e, error, &settings);
      ASSERT_TRUE(error.empty()) << e.name << " frame " << i << ": the control chain: " << error;
      const Picture production = f.picture(false, d, e, error);
      ASSERT_TRUE(error.empty()) << e.name << " frame " << i << ": the production chain: " << error;
      const Picture repeat = f.picture(false, d, e, error);
      ASSERT_TRUE(error.empty()) << e.name << " frame " << i << ": the production chain again: " << error;
      ++frames_run;
      if (!f.compares()) continue;
      const frame::CpuFrame legacy = f.reference(settings, d, e, error);
      ASSERT_TRUE(error.empty()) << e.name << " frame " << i << ": the control chain's second run: " << error;
      ASSERT_EQ(legacy.rgba8.size(), control.rgba8.size()) << e.name;
      ASSERT_EQ(legacy.entity.size(), control.ids.size()) << e.name;
      compare_frame(legacy, control, production, repeat, i, t);
    }
    if (!f.compares()) continue;
    print_frames(e.name, t, e.pick.size(), std::uint64_t(e.pick.size()) * e.width * e.height, since(t0));
    EXPECT_EQ(t.frames, e.pick.size()) << e.name;
    EXPECT_EQ(t.control_channels + t.control_ids, 0u) << e.name << ": D13b, the control against today's frame";
    EXPECT_EQ(t.repeat_codes + t.repeat_words + t.repeat_ids, 0u) << e.name << ": D13c, run to run";
    EXPECT_EQ(t.production_ids, 0u) << e.name << ": D13c, ids against today's";
    unexplained += t.unexplained();
    if (f.oracle) EXPECT_EQ(f.oracle->errors(), 0u) << "the oracle's device errors";
  }
  std::printf("{\"arm\": \"frames\", \"frames_run\": %llu, \"compared\": %s, \"unexplained_channels\": %llu}\n",
              (unsigned long long)frames_run, f.compares() ? "true" : "false", (unsigned long long)unexplained);
  std::fflush(stdout);
  EXPECT_EQ(unexplained, 0u) << "production channels neither switch explains: to the coordinator and the advisor";
  EXPECT_TRUE(tk::noErrors(*f.dev));
}

TEST(Overlay2dFrames, TheControlComparisonSeesOneCodeMovedInItsReadback) {
  // The control's negative control (the plan's list): the control is the advisor's target, not generated here, so one
  // pixel's channel is moved by one code in the harness's readback; the control comparison fails there alone, and
  // the ids comparison passes.
  PLD_GPU_OPEN(device, tk::options());
  Frames f(*device);
  ASSERT_TRUE(f.open());
  if (!f.compares()) GTEST_SKIP() << "no kernels run on " << tk::executor();
  PathStore store;
  const auto all = fixtures(store);
  const Fixture& one = all.front();
  const Entry e{"fixture " + one.name, {one.d}, {0}, one.steps, 160, 90, [&store](const ir::Hash& h) { return store(h); }, {}};
  std::string error;
  schema::PresetSettingsT settings;
  Picture control = f.picture(true, one.d, e, error, &settings);
  ASSERT_TRUE(error.empty()) << error;
  const frame::CpuFrame legacy = f.reference(settings, one.d, e, error);
  ASSERT_TRUE(error.empty()) << error;
  const std::uint64_t at = (std::uint64_t(e.height / 2) * e.width + e.width / 2) * 4 + 1;  // the centre's green
  control.rgba8[at] = std::uint8_t(control.rgba8[at] + 1);
  FrameTotals t;
  compare_frame(legacy, control, control, control, 0, t);
  print_frames("negative control: " + e.name, t, 1, std::uint64_t(e.width) * e.height, 0);
  EXPECT_EQ(t.control_channels, 1u);
  ASSERT_EQ(t.control_first.size(), 1u);
  EXPECT_EQ(t.control_first[0].x, e.width / 2);
  EXPECT_EQ(t.control_first[0].y, e.height / 2);
  EXPECT_EQ(t.control_first[0].channel, 1u);
  EXPECT_EQ(t.control_ids, 0u);
}

TEST(Overlay2dFrames, AHeldOverlayGivesTheSameFrameReadFromTheStorePublishedOrKept) {
  // N3's reuse property on this node: two frames whose overlay sections are equal (the hash leaves entities out) and
  // whose entities differ. The second frame read from the store (its overlay a hit on the first's published product),
  // produced and published, and produced and kept gives the same frame each way, and its ids are its own each time
  // (produced in the frame), never the first frame's.
  PLD_GPU_OPEN(device, tk::options());
  Frames f(*device);
  ASSERT_TRUE(f.open());
  PathStore store;
  const Resources res = [&store](const ir::Hash& h) { return store(h); };
  for (std::uint32_t steps : {1u, 8u}) {
    SCOPED_TRACE("steps " + std::to_string(steps));
    const auto make = [&](std::uint32_t entity_base) {
      scene::DescriptionBuilder b;
      b.view(view());
      b.overlay_step(scene_draws(store, entity_base));  // one described step: a held overlay, broadcast over the steps
      return b.finish();
    };
    const auto first = make(10), second = make(500);
    ASSERT_EQ(first->overlay[0]->hash, second->overlay[0]->hash);
    const std::uint32_t w = 160, h = 90;
    const auto run = [&](const std::shared_ptr<const scene::FrameDescription>& d, LocalResolver& r) {
      FrameRun fr;
      regions::ProducerCounts counts;
      regions::CounterScope scope(&counts);
      Picture p = fr.run(*f.dev, f.production, f.production_pipes, d, res, steps, w, h, r);
      EXPECT_TRUE(fr.error.empty()) << fr.error;
      EXPECT_EQ(counts.strip_builds, 1u) << "one section, built once";
      return p;
    };
    LocalResolver kept(*f.dev, f.dev->derivedBudget());
    kept.policy = [](const ProductRequest&) { return Answer::Keep; };
    const Picture keep = run(second, kept);
    LocalResolver published(*f.dev, f.dev->derivedBudget());
    published.policy = [](const ProductRequest&) { return Answer::Publish; };
    const Picture publish = run(second, published);
    // The store answers Read for a key it holds (LocalResolver consults its policy only for an absent one): the second
    // frame reads every product the first published under a key it asks again.
    LocalResolver shared(*f.dev, f.dev->derivedBudget());
    shared.policy = [](const ProductRequest&) { return Answer::Publish; };
    const Picture opener = run(first, shared);
    std::set<ir::Hash> held;
    for (const ir::Hash& k : shared.asked())
      if (shared.find(k)) held.insert(k);
    const std::size_t asked_before = shared.asked().size();
    const Picture read = run(second, shared);
    std::uint64_t reads = 0;
    for (std::size_t i = asked_before; i < shared.asked().size(); ++i) reads += held.count(shared.asked()[i]);
    EXPECT_GE(reads, 1u) << "the second frame's overlay was not read from the store";
    if (!f.compares()) continue;
    EXPECT_EQ(keep.rgba8, publish.rgba8);
    EXPECT_EQ(keep.linear, publish.linear);
    EXPECT_EQ(keep.rgba8, read.rgba8);
    EXPECT_EQ(keep.linear, read.linear);
    EXPECT_EQ(keep.ids, publish.ids);
    EXPECT_EQ(keep.ids, read.ids) << "a hit's ids are produced in the frame";
    EXPECT_NE(read.ids, opener.ids) << "the fixture's entities differ, so the ids must";
    if (!f.oracle) continue;  // determinism: the equalities above are the whole check
    schema::PresetSettingsT settings;
    std::string error;
    const Entry e{"held", {second}, {0}, steps, w, h, res, {}};
    (void)f.picture(false, second, e, error, &settings);
    const frame::CpuFrame legacy = legacy_frame(f.oracle->device(), settings, *second, res);
    EXPECT_EQ(read.ids, legacy.entity) << "the read frame's ids are today's for its own entities";
  }
  EXPECT_TRUE(tk::noErrors(*f.dev));
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
