// The tripwire between the two registries (the plan's D12): cpp/rhi's, frozen for the present path until N7, and
// cpp/graph's. The built-in presets have the same names and the same settings in both, and a difference fails naming
// the preset and the setting; a new built-in or a changed setting lands in both in one pull request. This test links
// pld_rhi_preset read-only, as the oracle; nothing under cpp/graph/src or include does.
//
// It also resolves every built-in preset of cpp/rhi for each backend, as the present path does, and compares its
// preset key with the value pinned before C12 N3's schema change: the same eight values as cpp/ir/tests/keys_test.cpp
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

TEST(BuiltinPresets, ThePresentPathsPresetKeysAreThoseBeforeTheClassPresetSchema) {
  // The production registry's lines (cpp/render/tier1's registerTier1Variants, which this directory may not link).
  rhi::VariantRegistry r;
  ASSERT_TRUE(r.add({"tier1.transparency", "abuf_px_cs", rhi::kBackendVulkan | rhi::kBackendMetal}));
  ASSERT_TRUE(r.add({"tier1.transparency", "tile", rhi::kBackendMetal, rhi::kCapTileMemory}));
  ASSERT_TRUE(r.prefer("tier1.transparency", S::Backend::Vulkan, {"abuf_px_cs"}));
  ASSERT_TRUE(r.prefer("tier1.transparency", S::Backend::Metal, {"tile", "abuf_px_cs"}));
  // Duplicated from cpp/ir/tests/keys_test.cpp (see the header).
  const std::map<std::pair<std::string, rhi::Backend>, std::string> pinned = {
      {{"preview", rhi::Backend::Vulkan}, "b79e0fc78f255820d7dcab6ff772d189b8f46ba3337922739413f82b489270f5"},
      {{"preview", rhi::Backend::Metal}, "0024b36fe7ec8271f55d907b2788dc31a281b0f42d5453ee556694b781664c5d"},
      {{"master-1080p", rhi::Backend::Vulkan}, "d8a1776c9b5908172b91ca544e0e72afb8c7dd419f7ad924d7714040983f74da"},
      {{"master-1080p", rhi::Backend::Metal}, "e5466610fd0bdb806ef70f354751fd44db04577731fe2ca06d39b74e8ac79019"},
      {{"master-4k", rhi::Backend::Vulkan}, "22d8f7e045a43d4185cc24beb63faf14d439b7bc362214c686a2a6045b3fab92"},
      {{"master-4k", rhi::Backend::Metal}, "bf36e0bec618c7bd617f4f387a9e6153d329222ff3dc17fcc71007b8a2659b11"},
      {{"shared", rhi::Backend::Vulkan}, "b79e0fc78f255820d7dcab6ff772d189b8f46ba3337922739413f82b489270f5"},
      {{"shared", rhi::Backend::Metal}, "89eddc0bb5492be4a573ffc2e60ee39dd6e9fcab01072c9ea3f150cd1607e97b"},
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
      EXPECT_EQ(p->settings->view_transform, "AgX film") << name;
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
