// The tripwire between the two registries (the plan's D12): cpp/rhi's, frozen for the present path until N7, and
// cpp/graph's. The built-in presets have the same names and the same settings in both, and a difference fails naming
// the preset and the setting; a new built-in or a changed setting lands in both in one pull request. This test links
// pld_rhi_preset read-only, as the oracle; nothing under cpp/graph/src or include does.
//
// It also resolves every built-in preset of cpp/rhi for each backend, as the present path does, and compares its
// preset key with the value pinned at schema 39: the same eight values as cpp/ir/tests/keys_test.cpp
// (PresetKey.BuiltinPresetKeysAreUnmovedByTablesAddedBesideResolvedPreset), duplicated here because cpp/ir's tests
// cannot depend on cpp/graph. There the tables are written by hand; here they come from cpp/rhi's resolution, so a
// fifth built-in, or a hand-written table that drifted from it, fails by name.
#include <gtest/gtest.h>

#include <map>
#include <string>

#include "palladion/graph/preset.h"
#include "palladion/rhi/preset.h"

namespace palladion::graph::test {
namespace {

namespace S = palladion::schema;

/// The settings, field by field, by name.
std::map<std::string, std::string> settings(const S::PresetSettingsT& s) {
  return {
      {"output_width", std::to_string(s.output_width)},
      {"output_height", std::to_string(s.output_height)},
      {"samples_3d", std::to_string(s.samples_3d)},
      {"shutter_steps", std::to_string(s.shutter_steps)},
      {"shutter_angle", std::to_string(s.shutter_angle)},
      {"view_transform", s.view_transform},
      {"output_transform", s.output_transform},
      {"expr_evaluator", S::EnumNameExprEvaluator(s.expr_evaluator)},
      {"tier0_mode", S::EnumNameTier0Mode(s.tier0_mode)},
  };
}

std::map<std::string, std::string> tuning(const S::TuningT& t) {
  return {
      {"frames_in_flight", std::to_string(t.frames_in_flight)},
      {"copy_queue", std::to_string(t.copy_queue)},
      {"worker_threads", std::to_string(t.worker_threads)},
  };
}

/// Every setting that differs, as "preset 'x': setting 'y' is A in cpp/rhi and B in cpp/graph".
std::vector<std::string> differences(const std::string& preset, const char* what,
                                     const std::map<std::string, std::string>& rhi,
                                     const std::map<std::string, std::string>& graph) {
  std::vector<std::string> out;
  for (const auto& [field, value] : rhi) {
    auto it = graph.find(field);
    const std::string other = it == graph.end() ? "(missing)" : it->second;
    if (other != value)
      out.push_back("preset '" + preset + "': " + what + " '" + field + "' is " + value + " in cpp/rhi and " + other +
                    " in cpp/graph");
  }
  return out;
}

TEST(BuiltinPresets, NamesAndSettingsEqualThePresentRegistrys) {
  const rhi::VariantRegistry present;
  const Registry fresh;
  const std::vector<std::string> names = rhi::builtinPresetNames();
  EXPECT_EQ(builtin_preset_names(), names);
  // Names the comparison holds itself to, so that the test cannot pass by comparing nothing.
  EXPECT_FALSE(differences("p", "setting", {{"a", "1"}}, {{"a", "2"}}).empty());
  for (const std::string& name : names) {
    auto old = rhi::builtinPreset(name, present);
    auto now = builtin_preset(name, *fresh.freeze());
    ASSERT_TRUE(old) << name;
    ASSERT_TRUE(now) << "preset '" << name << "' is built in to cpp/rhi and not to cpp/graph";
    ASSERT_TRUE(old->settings && now->settings) << name;
    for (const std::string& d : differences(name, "setting", settings(*old->settings), settings(*now->settings)))
      ADD_FAILURE() << d;
    ASSERT_TRUE(old->tuning && now->tuning) << name;
    for (const std::string& d : differences(name, "tuning field", tuning(*old->tuning), tuning(*now->tuning)))
      ADD_FAILURE() << d;
    EXPECT_EQ(now->name, name);
  }
  for (const std::string& name : builtin_preset_names())
    EXPECT_TRUE(rhi::builtinPreset(name, present)) << "preset '" << name << "' is built in to cpp/graph and not to cpp/rhi";
}

TEST(BuiltinPresets, ThePresentPathsPresetKeysAreThePinnedOnes) {
  // The production registry's lines (cpp/render/tier1's registerTier1Variants, which this directory may not link).
  rhi::VariantRegistry r;
  ASSERT_TRUE(r.add({"tier1.transparency", "abuf_px_cs", rhi::kBackendVulkan | rhi::kBackendMetal}));
  ASSERT_TRUE(r.add({"tier1.transparency", "tile", rhi::kBackendMetal, rhi::kCapTileMemory}));
  ASSERT_TRUE(r.prefer("tier1.transparency", S::Backend::Vulkan, {"abuf_px_cs"}));
  ASSERT_TRUE(r.prefer("tier1.transparency", S::Backend::Metal, {"tile", "abuf_px_cs"}));
  // Duplicated from cpp/ir/tests/keys_test.cpp (see the header).
  const std::map<std::pair<std::string, rhi::Backend>, std::string> pinned = {
      {{"preview", rhi::Backend::Vulkan}, "dea2ff5af1a0fd9888e79e132f9b2fe468cd924c06c74fd129faaab204cbc2f8"},
      {{"preview", rhi::Backend::Metal}, "979513ab107f3ff89dadc158a2456cc344e996d01bd6d5237e3ac7bba1dac09c"},
      {{"master-1080p", rhi::Backend::Vulkan}, "75df3d3bdbee01bf7d2d74bc182f5680cdb0fa508150d88087449a9f8b4d6fb8"},
      {{"master-1080p", rhi::Backend::Metal}, "090db75bb54761ebf1b6b12f444038c578a1dc70948ae90a0b2f6b400755c4cf"},
      {{"master-4k", rhi::Backend::Vulkan}, "35df85359417a72f54eefa8be70d7e70bed4715a3a81492f0882d2773df57521"},
      {{"master-4k", rhi::Backend::Metal}, "745d7ae9a2dab983dd8a5cc72f4c19e24af9aa51482526996d39c4347b70433e"},
      {{"shared", rhi::Backend::Vulkan}, "dea2ff5af1a0fd9888e79e132f9b2fe468cd924c06c74fd129faaab204cbc2f8"},
      {{"shared", rhi::Backend::Metal}, "7067eb224a10664ae80e39e5cdf0fa2aa9777a36f76561cef5f79757a3249817"},
  };
  for (const std::string& name : rhi::builtinPresetNames())
    for (const rhi::Backend backend : {rhi::Backend::Vulkan, rhi::Backend::Metal}) {
      const char* on = backend == rhi::Backend::Metal ? "Metal" : "Vulkan";
      rhi::Caps device;
      device.backend = backend;
      device.tileMemory = backend == rhi::Backend::Metal;
      device.sampleCounts = 1 | 4;
      auto p = rhi::builtinPreset(name, r);
      ASSERT_TRUE(p) << name;
      EXPECT_EQ(p->settings->view_transform, "") << name;  // the package's look
      p->settings->view_transform = "AgX";  // the presets' own when the keys were pinned, and the look "soft" today
      std::string error;
      auto resolved = rhi::resolvePreset(*p, r, device, &error);
      ASSERT_TRUE(resolved) << "preset '" << name << "' on " << on << ": " << error;
      auto it = pinned.find({name, backend});
      if (it == pinned.end()) {
        ADD_FAILURE() << "preset '" << name << "' on " << on << " has no pinned key (" << resolved->key.hex()
                      << "): pin it here and in cpp/ir/tests/keys_test.cpp";
        continue;
      }
      EXPECT_EQ(resolved->key.hex(), it->second) << "the preset key of '" << name << "' on " << on << " moved";
    }
}

}  // namespace
}  // namespace palladion::graph::test
