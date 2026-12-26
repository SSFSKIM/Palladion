// Key composition (C1 FD6): the frame key hashes the three section hashes; the
// render key hashes the frame key, the preset key and the render epoch, and the
// epoch hashes the engine build id, the shader pack, the colour configuration and
// the device fingerprint. Each input changes the key it enters; nothing else does.
#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "palladion/ir/keys.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;

Hash h(std::uint8_t b) {
  Hash out;
  out.bytes.fill(b);
  return out;
}

std::vector<std::uint8_t> pack_snapshot(const S::FrameSnapshotT& s) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::unique_ptr<S::FrameSnapshotT> snapshot() {
  auto s = std::make_unique<S::FrameSnapshotT>();
  s->view = std::make_unique<S::ViewSectionT>();
  s->view->background = std::make_unique<S::Vec3f>(0, 0, 0);
  s->view->frame_size = std::make_unique<S::Vec2f>(14.2f, 8);
  s->tier1 = std::make_unique<S::Tier1SectionT>();
  s->overlay = std::make_unique<S::OverlaySectionT>();
  s->overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  return s;
}

TEST(FrameKey, HashesTheThreeSectionHashesInOrder) {
  auto s = snapshot();
  const auto bytes = pack_snapshot(*s);
  const S::FrameSnapshot& view = *flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
  const SectionHashes sections = section_hashes(view);
  EXPECT_EQ(sections.view, canonical_hash(*view.view()));
  EXPECT_EQ(sections.tier1, canonical_hash(*view.tier1()));
  EXPECT_EQ(sections.overlay, canonical_hash(*view.overlay()));
  EXPECT_EQ(frame_key(view), frame_key(sections));
  EXPECT_EQ(frame_key(std::span<const std::uint8_t>(bytes)), frame_key(sections));
  EXPECT_EQ(frame_key(view).hex().size(), 64u);

  // Each section hash enters, in its place.
  const Hash base = frame_key(sections);
  std::set<Hash> keys{base};
  for (Hash SectionHashes::*field : {&SectionHashes::view, &SectionHashes::tier1, &SectionHashes::overlay}) {
    SectionHashes changed = sections;
    changed.*field = h(0x42);
    EXPECT_TRUE(keys.insert(frame_key(changed)).second);
  }
  SectionHashes swapped{sections.tier1, sections.view, sections.overlay};
  EXPECT_NE(frame_key(swapped), base);

  // A change in any one section reaches the key through its hash.
  s->view->exposure_ev100 = 1;
  EXPECT_NE(frame_key(std::span<const std::uint8_t>(pack_snapshot(*s))), std::optional<Hash>(base));

  const std::uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  EXPECT_FALSE(frame_key(std::span<const std::uint8_t>(garbage)).has_value());
}

std::unique_ptr<S::ResolvedPresetT> preset() {
  auto p = std::make_unique<S::ResolvedPresetT>();
  p->name = "preview";
  p->settings = std::make_unique<S::PresetSettingsT>();
  p->settings->output_width = 1920;
  p->settings->output_height = 1080;
  p->settings->samples_3d = 4;
  p->settings->shutter_steps = 1;
  p->settings->view_transform = "AgX";
  p->settings->output_transform = "sRGB";
  p->backend = S::Backend::Vulkan;
  auto v = std::make_unique<S::ResolvedVariantT>();
  v->pass = "tier1.transparency";
  v->variant = "abuf_px_cs";
  p->variants.push_back(std::move(v));
  p->tuning = std::make_unique<S::TuningT>();
  p->tuning->frames_in_flight = 2;
  return p;
}

Hash preset_key_of(const S::ResolvedPresetT& p) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::ResolvedPreset::Pack(fbb, &p));
  return preset_key(*flatbuffers::GetRoot<S::ResolvedPreset>(fbb.GetBufferPointer()));
}

TEST(PresetKey, OutputAffectingFieldsChangeItAndTuningDoesNot) {
  const Hash base = preset_key_of(*preset());
  using Edit = std::function<void(S::ResolvedPresetT&)>;
  const std::vector<std::pair<std::string, Edit>> semantic = {
      {"output_width", [](auto& p) { p.settings->output_width = 3840; }},
      {"output_height", [](auto& p) { p.settings->output_height = 2160; }},
      {"samples_3d", [](auto& p) { p.settings->samples_3d = 1; }},
      {"shutter_steps", [](auto& p) { p.settings->shutter_steps = 2; }},
      {"shutter_angle", [](auto& p) { p.settings->shutter_angle = 180; }},
      {"moving_places", [](auto& p) { p.settings->moving_places = S::MovingPlaces::full; }},
      {"view_transform", [](auto& p) { p.settings->view_transform = "ACES 2.1"; }},
      {"output_transform", [](auto& p) { p.settings->output_transform = "Rec.709"; }},
      {"expr_evaluator", [](auto& p) { p.settings->expr_evaluator = S::ExprEvaluator::Kernel; }},
      {"tier0_mode", [](auto& p) { p.settings->tier0_mode = S::Tier0Mode::Analytic; }},
      {"backend", [](auto& p) { p.backend = S::Backend::Metal; }},
      {"variant", [](auto& p) { p.variants[0]->variant = "tile"; }},
  };
  for (const auto& [what, edit] : semantic) {
    auto p = preset();
    edit(*p);
    EXPECT_NE(preset_key_of(*p), base) << what;
  }
  const std::vector<std::pair<std::string, Edit>> neutral = {
      {"name", [](auto& p) { p.name = "master-1080p"; }},
      {"frames_in_flight", [](auto& p) { p.tuning->frames_in_flight = 3; }},
      {"copy_queue", [](auto& p) { p.tuning->copy_queue = true; }},
      {"worker_threads", [](auto& p) { p.tuning->worker_threads = 28; }},
  };
  for (const auto& [what, edit] : neutral) {
    auto p = preset();
    edit(*p);
    EXPECT_EQ(preset_key_of(*p), base) << what;
  }
}

// The preset key of each built-in preset (cpp/rhi's builtinPreset, resolved by resolvePreset over the production
// registry, which registers tier1.transparency's abuf_px_cs for both backends and tile for Metal with tile memory),
// on each backend, pinned: a schema change that moves an existing preset key fails here, and tables added beside
// ResolvedPreset do not. A field added to PresetSettings moves them all at once (shutter_angle's, moving_places'). The tables are written as the resolution gives them (the name and the tuning included, which the key skips);
// a tuning entry leaves them.
TEST(PresetKey, BuiltinPresetKeysAreUnmovedByTablesAddedBesideResolvedPreset) {
  struct Builtin {
    const char* name;
    std::uint32_t width, height;
    S::ExprEvaluator evaluator;
    const char* metal;  // the variant Metal resolves (tile on a device with tile memory; "shared" pins abuf_px_cs)
    const char* vulkan_key;
    const char* metal_key;
  };
  const Builtin builtins[] = {
      {"preview", 1920, 1080, S::ExprEvaluator::Tape, "tile",
       "98766a769789a5d0ce05c79912ae3fb006bd91503d0764ae8de4a56b21141774",
       "928d7ffb6da08d39029734cdcd20d95be355570fe0b0430a1e2c1f84646824b3"},
      {"master-1080p", 1920, 1080, S::ExprEvaluator::Kernel, "tile",
       "34568a2be414fca6ede6457aa5baf458372b5530e8676831f03863441e93d204",
       "6e2a492b79a4fb5d0f89d49631a530491c6e60282efe74536b5b59d55dcb5471"},
      {"master-4k", 3840, 2160, S::ExprEvaluator::Kernel, "tile",
       "fe49abdad67f960ba529fcd27100b9941ac38391b65e869b47f7a7c0cee3594d",
       "8eb0f9334acaf5b875b364087c85788b9eb3f7ec405c556ea5657cf06aa11619"},
      {"shared", 1920, 1080, S::ExprEvaluator::Tape, "abuf_px_cs",
       "98766a769789a5d0ce05c79912ae3fb006bd91503d0764ae8de4a56b21141774",
       "1921a62739c75a359a84c01a747fc7e95953f9efe104ab09ae3bdcdbb517a87d"},
  };
  for (const Builtin& b : builtins)
    for (const S::Backend backend : {S::Backend::Vulkan, S::Backend::Metal}) {
      S::ResolvedPresetT p;
      p.name = b.name;
      p.settings = std::make_unique<S::PresetSettingsT>();
      p.settings->output_width = b.width;
      p.settings->output_height = b.height;
      p.settings->samples_3d = 4;
      p.settings->shutter_steps = 1;
      p.settings->view_transform = "AgX";
      p.settings->output_transform = "sRGB";
      p.settings->expr_evaluator = b.evaluator;
      p.settings->tier0_mode = S::Tier0Mode::Hybrid64;
      p.backend = backend;
      auto v = std::make_unique<S::ResolvedVariantT>();
      v->pass = "tier1.transparency";
      v->variant = backend == S::Backend::Metal ? b.metal : "abuf_px_cs";
      p.variants.push_back(std::move(v));
      p.tuning = std::make_unique<S::TuningT>();
      p.tuning->frames_in_flight = 3;
      p.tuning->copy_queue = true;
      p.tuning->worker_threads = 0;
      const char* on = backend == S::Backend::Metal ? "Metal" : "Vulkan";
      const char* pinned = backend == S::Backend::Metal ? b.metal_key : b.vulkan_key;
      EXPECT_EQ(preset_key_of(p).hex(), pinned) << "the preset key of '" << b.name << "' on " << on << " moved";
      // A named tuning value rides in the tuning the key skips.
      auto entry = std::make_unique<S::TuningEntryT>();
      entry->name = "lists_per_frame";
      entry->value = 4;
      p.tuning->entries.push_back(std::move(entry));
      EXPECT_EQ(preset_key_of(p).hex(), pinned) << "a tuning entry moves the preset key of '" << b.name << "' on " << on;
    }
}

RenderEpochInputs epoch_inputs() {
  return {h(1), h(2), h(3), {S::Backend::Vulkan, "NVIDIA L4", "615.71.10"}};
}

TEST(RenderKey, PresetEpochAndDeviceFingerprintEachChangeIt) {
  const Hash frame = h(9), preset = h(8);
  const Hash epoch = render_epoch(epoch_inputs());
  const Hash base = render_key(frame, preset, epoch);
  EXPECT_EQ(base, render_key(frame, preset, render_epoch(epoch_inputs())));

  std::set<Hash> keys{base};
  EXPECT_TRUE(keys.insert(render_key(h(10), preset, epoch)).second) << "frame key";
  EXPECT_TRUE(keys.insert(render_key(frame, h(11), epoch)).second) << "preset key";
  EXPECT_TRUE(keys.insert(render_key(frame, preset, h(12))).second) << "render epoch";
  EXPECT_NE(render_key(preset, frame, epoch), base) << "the inputs have places";

  using Edit = std::function<void(RenderEpochInputs&)>;
  const std::vector<std::pair<std::string, Edit>> edits = {
      {"engine build id", [](auto& e) { e.engine_build_id = h(21); }},
      {"shader pack", [](auto& e) { e.shader_pack = h(22); }},
      {"colour configuration", [](auto& e) { e.colour_config = h(23); }},
      {"device backend", [](auto& e) { e.device.backend = S::Backend::Metal; }},
      {"device adapter", [](auto& e) { e.device.adapter = "Apple M2 Pro"; }},
      {"device driver", [](auto& e) { e.device.driver = "580.196.07"; }},
      // Length-prefixed strings: moving a character between the two is a change.
      {"adapter/driver boundary", [](auto& e) { e.device = {S::Backend::Vulkan, "NVIDIA L4615", ".71.10"}; }},
  };
  for (const auto& [what, edit] : edits) {
    RenderEpochInputs in = epoch_inputs();
    edit(in);
    const Hash changed = render_epoch(in);
    EXPECT_NE(changed, epoch) << what;
    EXPECT_TRUE(keys.insert(render_key(frame, preset, changed)).second) << what << " does not change the render key";
  }
  EXPECT_NE(device_fingerprint_hash({S::Backend::Vulkan, "a", "b"}), device_fingerprint_hash({S::Backend::Metal, "a", "b"}));
}

}  // namespace
}  // namespace palladion::ir
