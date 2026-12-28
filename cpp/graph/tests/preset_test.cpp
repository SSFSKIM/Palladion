// Resolution by device class into ClassPreset (preset.h; the plan's M1, "The preset"), over made-up facts.
#include <gtest/gtest.h>

#include <functional>
#include <set>
#include <tuple>

#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "test_kinds.h"

namespace palladion::graph::test {
namespace {

namespace S = palladion::schema;
using gpu::DeviceClass;
constexpr DeviceClass kApple = DeviceClass::AppleTile, kVulkan = DeviceClass::VulkanCore;

Need need(std::string name, std::function<bool(const gpu::DeviceFacts&)> holds) { return {std::move(name), std::move(holds)}; }
const Need kSubgroup32 = need("a subgroup of 32", [](const gpu::DeviceFacts& f) { return f.subgroupSize == 32; });
const Need kMsaa4 = need("4x multisampling", [](const gpu::DeviceFacts& f) { return (f.sampleCounts & 4) != 0; });
const Need kNever = need("a feature no device has", [](const gpu::DeviceFacts&) { return false; });

gpu::DeviceFacts facts(DeviceClass c) {
  gpu::DeviceFacts f;
  f.backend = c == kApple ? gpu::Backend::Metal : gpu::Backend::Vulkan;
  f.subgroupSize = 32;
  f.sampleCounts = 1 | 4;
  f.unifiedMemory = c == kApple;
  f.limits.maxSlotBytes = std::uint64_t(1) << 30;
  f.limits.maxDispatch[0] = 65535;
  return f;
}

/// t.blur: group "portable" (one member on both classes, needing a subgroup of 32, and one on apple_tile needing
/// nothing); "tile" (apple_tile only); "never" (both classes, a need no device has); "wide" (vulkan_core only, 4x).
/// t.grade: one implementation on both classes.
Registry registry() {
  Registry r;
  register_test_kinds(r);
  register_graph_tuning(r);
  std::string e;
  EXPECT_TRUE(r.add_implementation({"t.blur", "cs", {kApple, kVulkan}, {kSubgroup32}, "portable"}, &e)) << e;
  EXPECT_TRUE(r.add_implementation({"t.blur", "cs_apple", {kApple}, {}, "portable"}, &e)) << e;
  EXPECT_TRUE(r.add_implementation({"t.blur", "tile", {kApple}, {}, ""}, &e)) << e;
  EXPECT_TRUE(r.add_implementation({"t.blur", "never", {kApple, kVulkan}, {kNever}, ""}, &e)) << e;
  EXPECT_TRUE(r.add_implementation({"t.blur", "wide", {kVulkan}, {kMsaa4}, ""}, &e)) << e;
  EXPECT_TRUE(r.add_implementation({"t.grade", "cs", {kApple, kVulkan}, {}, ""}, &e)) << e;
  EXPECT_TRUE(r.prefer("t.blur", kApple, {"tile", "portable"}, &e)) << e;
  EXPECT_TRUE(r.prefer("t.blur", kVulkan, {"portable"}, &e)) << e;
  EXPECT_TRUE(r.prefer("t.grade", kApple, {"cs"}, &e)) << e;
  EXPECT_TRUE(r.prefer("t.grade", kVulkan, {"cs"}, &e)) << e;
  return r;
}

S::PresetT preset(const Registry& r) { return *builtin_preset("preview", *r.freeze()); }

/// Replaces the line of `kind` on `c`.
void line(S::PresetT& p, std::string kind, DeviceClass c, std::vector<std::string> groups) {
  std::erase_if(p.class_preferences, [&](const auto& l) { return l->node == kind && l->device_class == schema_class(c); });
  auto l = std::make_unique<S::ClassPreferenceT>();
  l->node = std::move(kind);
  l->device_class = schema_class(c);
  l->implementations = std::move(groups);
  p.class_preferences.push_back(std::move(l));
}

std::optional<ResolvedPreset> resolve(const S::PresetT& p, const Registry& r, DeviceClass c, std::string* error,
                                      gpu::DeviceFacts f) {
  return resolve_preset(p, *r.freeze(), c, f, error);
}
std::optional<ResolvedPreset> resolve(const S::PresetT& p, const Registry& r, DeviceClass c, std::string* error = nullptr) {
  return resolve_preset(p, *r.freeze(), c, facts(c), error);
}

TEST(Resolution, TheFirstGroupWithAMemberOnTheClassWins) {
  const Registry r = registry();
  std::string e;
  auto apple = resolve(preset(r), r, kApple, &e);
  ASSERT_TRUE(apple) << e;
  EXPECT_EQ(apple->group("t.blur"), "tile");
  EXPECT_EQ(apple->table.device_class, S::DeviceClass::apple_tile);
  auto vulkan = resolve(preset(r), r, kVulkan, &e);
  ASSERT_TRUE(vulkan) << e;
  EXPECT_EQ(vulkan->group("t.blur"), "portable");
  // A line whose first group has no member on the class: the next is taken ("first within the class's guarantees").
  S::PresetT p = preset(r);
  line(p, "t.blur", kVulkan, {"tile", "wide", "portable"});
  vulkan = resolve(p, r, kVulkan, &e);
  ASSERT_TRUE(vulkan) << e;
  EXPECT_EQ(vulkan->group("t.blur"), "wide");
  // Sorted by kind, one per kind the class implements.
  ASSERT_EQ(vulkan->table.implementations.size(), 2u);
  EXPECT_EQ(vulkan->table.implementations[0]->node, "t.blur");
  EXPECT_EQ(vulkan->table.implementations[1]->node, "t.grade");
}

TEST(Resolution, AKindThatIsLeftOutIsDrawnWhereAPresetNamesAGroupForIt) {
  Registry r = registry();
  std::string e;
  NodeKind extra = *r.kind("t.blur");
  extra.id = "t.extra";
  ASSERT_TRUE(r.add_kind(extra, &e)) << e;
  ASSERT_TRUE(r.add_implementation({"t.extra", "cs", {kApple, kVulkan}, {}, ""}, &e)) << e;
  EXPECT_FALSE(resolve(preset(r), r, kVulkan, &e)) << "neither a line nor left out";
  for (const DeviceClass c : {kApple, kVulkan}) EXPECT_TRUE(r.leave_out("t.extra", c, &e)) << e;
  EXPECT_FALSE(r.leave_out("t.extra", kVulkan, &e));
  EXPECT_FALSE(r.prefer("t.extra", kVulkan, {"cs"}, &e));
  for (const std::string& name : builtin_preset_names()) {
    const auto off = resolve(*builtin_preset(name, *r.freeze()), r, kVulkan, &e);
    ASSERT_TRUE(off) << name << ": " << e;
    EXPECT_TRUE(off->group("t.extra").empty()) << name;
  }
  S::PresetT p = preset(r);
  line(p, "t.extra", kVulkan, {"cs"});
  const auto on = resolve(p, r, kVulkan, &e);
  ASSERT_TRUE(on) << e;
  EXPECT_EQ(on->group("t.extra"), "cs");
  EXPECT_NE(on->key, resolve(preset(r), r, kVulkan)->key);

  // On one class alone, "shared", which draws one group on every class, has none on either.
  Registry one = registry();
  extra.id = "t.half";
  ASSERT_TRUE(one.add_kind(extra, &e)) << e;
  ASSERT_TRUE(one.add_implementation({"t.half", "cs", {kApple, kVulkan}, {}, ""}, &e)) << e;
  ASSERT_TRUE(one.leave_out("t.half", kApple, &e) && one.prefer("t.half", kVulkan, {"cs"}, &e)) << e;
  for (const DeviceClass c : {kApple, kVulkan}) {
    const auto shared = resolve(*builtin_preset("shared", *one.freeze()), one, c, &e);
    ASSERT_TRUE(shared) << e;
    EXPECT_TRUE(shared->group("t.half").empty());
  }
  EXPECT_EQ(resolve(preset(one), one, kVulkan)->group("t.half"), "cs");
}

TEST(Resolution, AGroupNoneOfWhoseMembersNeedsHoldFailsByNameAndALaterEntryIsNotTaken) {
  const Registry r = registry();
  S::PresetT p = preset(r);
  line(p, "t.blur", kVulkan, {"never", "portable"});
  std::string e;
  EXPECT_FALSE(resolve(p, r, kVulkan, &e));
  EXPECT_NE(e.find("t.blur"), std::string::npos) << e;
  EXPECT_NE(e.find("'never' needs a feature no device has"), std::string::npos) << e;
  // And a group whose members all fail, each named with its need.
  gpu::DeviceFacts f = facts(kVulkan);
  f.subgroupSize = 64;
  e.clear();
  EXPECT_FALSE(resolve(preset(r), r, kVulkan, &e, f));
  EXPECT_NE(e.find("'cs' needs a subgroup of 32"), std::string::npos) << e;
}

TEST(Resolution, AGroupResolvesWhenOneMembersNeedsHold) {
  const Registry r = registry();
  S::PresetT p = preset(r);
  line(p, "t.blur", kApple, {"portable"});
  gpu::DeviceFacts f = facts(kApple);
  f.subgroupSize = 64;  // cs's need fails; cs_apple needs nothing
  std::string e;
  auto out = resolve(p, r, kApple, &e, f);
  ASSERT_TRUE(out) << e;
  EXPECT_EQ(out->group("t.blur"), "portable");
  ASSERT_EQ(out->runnable[0].first, "t.blur");
  EXPECT_EQ(out->runnable[0].second, (std::vector<std::string>{"cs_apple"}));
  out = resolve(p, r, kApple, &e, facts(kApple));
  ASSERT_TRUE(out) << e;
  EXPECT_EQ(out->runnable[0].second, (std::vector<std::string>{"cs", "cs_apple"}));
}

TEST(Resolution, LinesThatNameWhatTheRegistryDoesNotHoldFail) {
  const Registry r = registry();
  std::string e;
  {
    S::PresetT p = preset(r);
    std::erase_if(p.class_preferences, [](const auto& l) { return l->node == "t.grade" && l->device_class == S::DeviceClass::vulkan_core; });
    EXPECT_FALSE(resolve(p, r, kVulkan, &e));
    EXPECT_NE(e.find("no vulkan_core line for kind 't.grade'"), std::string::npos) << e;
    EXPECT_TRUE(resolve(p, r, kApple, &e)) << e << " (the other class's line is there)";
  }
  {
    S::PresetT p = preset(r);
    line(p, "t.blur", kVulkan, {"portable", "nonesuch"});
    EXPECT_FALSE(resolve(p, r, kVulkan, &e));
    EXPECT_NE(e.find("nonesuch"), std::string::npos) << e;
  }
  {
    S::PresetT p = preset(r);
    line(p, "t.nothing", kVulkan, {"x"});
    EXPECT_FALSE(resolve(p, r, kVulkan, &e));
    EXPECT_NE(e.find("t.nothing"), std::string::npos) << e;
  }
  {
    S::PresetT p = preset(r);
    p.class_preferences.push_back(std::make_unique<S::ClassPreferenceT>(*p.class_preferences[0]));
    EXPECT_FALSE(resolve(p, r, kApple, &e));
    EXPECT_NE(e.find("two lines"), std::string::npos) << e;
  }
  {
    S::PresetT p = preset(r);
    p.settings.reset();
    EXPECT_FALSE(resolve(p, r, kApple, &e));
  }
}

TEST(Resolution, TuningTakesThePresetsValueElseTheFactsAndRefusesANameWithNoSweep) {
  const Registry r = registry();
  S::PresetT p = preset(r);
  auto entry = std::make_unique<S::TuningEntryT>();
  entry->name = "lists_per_frame";
  entry->value = 3;
  p.tuning->entries.push_back(std::move(entry));
  std::string e;
  auto apple = resolve(p, r, kApple, &e);
  ASSERT_TRUE(apple) << e;
  EXPECT_EQ(apple->tuning("lists_per_frame"), 3u);
  EXPECT_EQ(apple->tuning("target_memory"), 1u) << "unified memory: the target in readback memory";
  EXPECT_EQ(apple->tuning("slot_bytes_limit"), std::uint64_t(1) << 30);
  EXPECT_EQ(apple->tuning("unfused"), 0u);
  EXPECT_EQ(apple->tuning("capacities"), 1u);
  EXPECT_EQ(apple->table.tuning->frames_in_flight, 3u);
  EXPECT_EQ(apple->table.tuning->entries.size(), r.tuning_fields().size());
  auto vulkan = resolve(p, r, kVulkan, &e);
  ASSERT_TRUE(vulkan) << e;
  EXPECT_EQ(vulkan->tuning("target_memory"), 0u);

  S::PresetT unknown = preset(r);
  auto bad = std::make_unique<S::TuningEntryT>();
  bad->name = "faster";
  unknown.tuning->entries.push_back(std::move(bad));
  EXPECT_FALSE(resolve(unknown, r, kApple, &e));
  EXPECT_NE(e.find("'faster' is no field the registry holds a sweep for"), std::string::npos) << e;

  S::PresetT twice = preset(r);
  for (int k = 0; k < 2; ++k) {
    auto x = std::make_unique<S::TuningEntryT>();
    x->name = "timed";
    twice.tuning->entries.push_back(std::move(x));
  }
  EXPECT_FALSE(resolve(twice, r, kApple, &e));

  Registry fields;
  EXPECT_FALSE(fields.add_tuning({"x", [](const gpu::DeviceFacts&, gpu::DeviceClass) { return std::uint64_t(0); }, {}}, &e))
      << "a field with no sweep";
  register_graph_tuning(fields);
  for (const char* name : {"unfused", "no_reuse", "timed", "lists_per_frame", "slot_bytes_limit", "dispatch_limit",
                           "target_memory", "capacities"}) {
    const TuningField* f = fields.tuning(name);
    ASSERT_TRUE(f) << name;
    EXPECT_GE(f->sweep.size(), 2u) << name;
  }
}

// dispatch_ns, the bound on one dispatch's estimated GPU time (exec.h, Cost): 8 ms on apple_tile, where a bound is always
// held and is at most 25 ms (provisional: a quarter of the shortest dispatch the watchdog was seen to end); none on
// vulkan_core until the L4's probe. Its sweep holds values
// either class may run.
TEST(Resolution, DispatchNsDefaultsPerClassAndAppleTileHoldsABoundOfAtMost25Ms) {
  const Registry r = registry();
  const TuningField* f = r.tuning("dispatch_ns");
  ASSERT_TRUE(f);
  EXPECT_GE(f->sweep.size(), 2u);
  for (std::uint64_t v : f->sweep) {
    EXPECT_GT(v, 0u);
    EXPECT_LE(v, 25'000'000u);
  }
  std::string e;
  const auto apple = resolve(preset(r), r, kApple, &e);
  ASSERT_TRUE(apple) << e;
  EXPECT_EQ(apple->tuning("dispatch_ns"), 8'000'000u);
  const auto vulkan = resolve(preset(r), r, kVulkan, &e);
  ASSERT_TRUE(vulkan) << e;
  EXPECT_EQ(vulkan->tuning("dispatch_ns"), 0u);
  const auto with = [&](std::uint64_t v) {
    S::PresetT p = preset(r);
    auto entry = std::make_unique<S::TuningEntryT>();
    entry->name = "dispatch_ns";
    entry->value = v;
    p.tuning->entries.push_back(std::move(entry));
    return p;
  };
  for (std::uint64_t v : {std::uint64_t(0), std::uint64_t(25'000'001)}) {
    EXPECT_FALSE(resolve(with(v), r, kApple, &e)) << v;
    EXPECT_NE(e.find("'dispatch_ns'"), std::string::npos) << e;
    EXPECT_NE(e.find("25 ms"), std::string::npos) << e;
  }
  const auto ceiling = resolve(with(25'000'000), r, kApple, &e);
  ASSERT_TRUE(ceiling) << e;
  EXPECT_EQ(ceiling->tuning("dispatch_ns"), 25'000'000u);
  EXPECT_EQ(f->sweep, (std::vector<std::uint64_t>{100'000, 1'000'000, 8'000'000, 25'000'000}));
  EXPECT_EQ(ceiling->key, apple->key) << "tuning, outside the preset key";
  EXPECT_TRUE(resolve(with(0), r, kVulkan, &e)) << e;
}

TEST(PresetKey, ChangesWithEverySettingTheClassAndAGroupAndNotWithTheNameOrTuning) {
  const Registry r = registry();
  std::string e;
  const auto key = [&](const S::PresetT& p, DeviceClass c = kApple) {
    auto out = resolve(p, r, c, &e);
    EXPECT_TRUE(out) << e;
    return out ? out->key : ir::Hash{};
  };
  const S::PresetT base = preset(r);
  const ir::Hash k0 = key(base);
  EXPECT_EQ(resolve(base, r, kApple)->key,
            ir::canonical_hash(*flatbuffers::GetRoot<S::ClassPreset>(resolve(base, r, kApple)->buffer.data())));

  using Edit = std::function<void(S::PresetT&)>;
  const std::vector<std::pair<std::string, Edit>> semantic = {
      {"output_width", [](auto& p) { p.settings->output_width = 3840; }},
      {"output_height", [](auto& p) { p.settings->output_height = 2160; }},
      {"samples_3d", [](auto& p) { p.settings->samples_3d = 1; }},
      {"shutter_steps", [](auto& p) { p.settings->shutter_steps = 8; }},
      {"shutter_angle", [](auto& p) { p.settings->shutter_angle = 180; }},
      {"moving_places", [](auto& p) { p.settings->moving_places = S::MovingPlaces::full; }},
      {"view_transform", [](auto& p) { p.settings->view_transform = "ACES 2.1"; }},
      {"output_transform", [](auto& p) { p.settings->output_transform = "Rec.709"; }},
      {"expr_evaluator", [](auto& p) { p.settings->expr_evaluator = S::ExprEvaluator::Kernel; }},
      {"tier0_mode", [](auto& p) { p.settings->tier0_mode = S::Tier0Mode::Analytic; }},
      {"a group", [](auto& p) { line(p, "t.blur", kApple, {"portable"}); }},
  };
  std::set<ir::Hash> keys{k0};
  for (const auto& [what, edit] : semantic) {
    S::PresetT p = preset(r);
    edit(p);
    EXPECT_TRUE(keys.insert(key(p)).second) << what << " does not change the key";
  }
  EXPECT_TRUE(keys.insert(key(base, kVulkan)).second) << "the class does not change the key";

  const std::vector<std::pair<std::string, Edit>> neutral = {
      {"name", [](auto& p) { p.name = "master-1080p"; }},
      {"frames_in_flight", [](auto& p) { p.tuning->frames_in_flight = 1; }},
      {"copy_queue", [](auto& p) { p.tuning->copy_queue = false; }},
      {"worker_threads", [](auto& p) { p.tuning->worker_threads = 28; }},
  };
  for (const auto& [what, edit] : neutral) {
    S::PresetT p = preset(r);
    edit(p);
    EXPECT_EQ(key(p), k0) << what;
  }
  for (const TuningField* f : r.tuning_fields())
    for (std::uint64_t v : f->sweep) {
      S::PresetT p = preset(r);
      auto x = std::make_unique<S::TuningEntryT>();
      x->name = f->name;
      x->value = v;
      p.tuning->entries.push_back(std::move(x));
      EXPECT_EQ(key(p), k0) << f->name << " = " << v;
    }
}

TEST(Resolution, ALineForNoDeviceClassIsRefusedByName) {
  const Registry r = registry();
  for (const S::DeviceClass bad : {S::DeviceClass::unset, S::DeviceClass(7)}) {
    S::PresetT p = preset(r);
    auto l = std::make_unique<S::ClassPreferenceT>(*p.class_preferences[0]);
    l->device_class = bad;
    p.class_preferences.push_back(std::move(l));
    std::string e;
    EXPECT_FALSE(resolve(p, r, kApple, &e)) << unsigned(bad);
    EXPECT_NE(e.find("no device class"), std::string::npos) << e;
  }
}

TEST(Resolution, ADeviceClassTheSchemaDoesNotNameIsRefusedByName) {
  const Registry r = registry();
  // 0 would resolve as `unset`, 7 as a class nobody claims, 0x10001 would be truncated to apple_tile.
  for (const std::uint32_t v : {0u, 7u, 0x10001u}) {
    const auto c = static_cast<DeviceClass>(v);
    std::string e;
    EXPECT_FALSE(resolve_preset(preset(r), *r.freeze(), c, facts(kApple), &e)) << v;
    EXPECT_NE(e.find("resolved for class " + std::to_string(v) + ", which is no device class"), std::string::npos) << e;
  }
  EXPECT_TRUE(named_class(kApple) && named_class(kVulkan));
}

TEST(Registry, RefusesAnImplementationOrALineOnAClassTheSchemaDoesNotName) {
  Registry r = registry();
  std::string e;
  for (const std::uint32_t v : {0u, 7u, 0x10001u}) {
    const auto c = static_cast<DeviceClass>(v);
    EXPECT_FALSE(r.add_implementation({"t.grade", "odd" + std::to_string(v), {kApple, c}, {}, ""}, &e)) << v;
    EXPECT_NE(e.find("which is no device class"), std::string::npos) << e;
    EXPECT_FALSE(r.prefer("t.temporal", c, {"x"}, &e)) << v;
    EXPECT_NE(e.find("which is no device class"), std::string::npos) << e;
  }
  // Nothing was stored: every built-in still resolves.
  for (const std::string& name : builtin_preset_names())
    for (DeviceClass c : {kApple, kVulkan}) EXPECT_TRUE(resolve(*builtin_preset(name, *r.freeze()), r, c, &e)) << name << ": " << e;
}

TEST(DeviceClasses, TheSchemasAndTheLayersAgreeInEveryValueAndName) {
  // Every class the schema names (but `unset`) is the layer's class of the same id and name, and back.
  std::size_t named = 0;
  for (const S::DeviceClass c : S::EnumValuesDeviceClass()) {
    if (c == S::DeviceClass::unset) {
      EXPECT_FALSE(gpu_class(c));
      continue;
    }
    const auto g = gpu_class(c);
    ASSERT_TRUE(g) << S::EnumNameDeviceClass(c) << " has no class in the layer";
    EXPECT_EQ(std::uint32_t(*g), std::uint32_t(c));
    EXPECT_STREQ(gpu::className(*g), S::EnumNameDeviceClass(c));
    EXPECT_EQ(schema_class(*g), c);
    ++named;
  }
  // Every class the layer names is one the schema names (a class appended to either side alone fails here).
  std::size_t layer = 0;
  for (std::uint32_t v = 0; v < 1024; ++v) {
    const auto g = static_cast<gpu::DeviceClass>(v);
    if (std::string(gpu::className(g)) == "unknown") continue;
    ++layer;
    const S::DeviceClass c = schema_class(g);
    EXPECT_STREQ(S::EnumNameDeviceClass(c), gpu::className(g)) << v;
    EXPECT_EQ(gpu_class(c), std::optional<gpu::DeviceClass>(g)) << v;
    EXPECT_EQ(gpu::classNamed(S::EnumNameDeviceClass(c)), std::optional<gpu::DeviceClass>(g)) << v;
  }
  EXPECT_EQ(named, layer);
  EXPECT_EQ(named, 2u);
}

/// A resolved preset's table, packed as it would be stored, after `edit`.
std::vector<std::uint8_t> packed(const ResolvedPreset& p, const std::function<void(S::ClassPresetT&)>& edit) {
  S::ClassPresetT t;
  flatbuffers::GetRoot<S::ClassPreset>(p.buffer.data())->UnPackTo(&t);
  edit(t);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::ClassPreset::Pack(fbb, &t));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

TEST(AdmitClassPreset, AResolvedPresetIsAdmittedWithItsKey) {
  const Registry r = registry();
  for (DeviceClass c : {kApple, kVulkan}) {
    const auto p = resolve(preset(r), r, c);
    ASSERT_TRUE(p);
    std::string e;
    const auto in = admit_class_preset(p->buffer, &e);
    ASSERT_TRUE(in) << e;
    EXPECT_EQ(in->key, p->key);
    EXPECT_EQ(in->group("t.blur"), p->group("t.blur"));
  }
}

TEST(Resolution, ANativePresetWithAnEnumValueNoMemberNamesIsRefusedByName) {
  const Registry r = registry();
  for (DeviceClass c : {kApple, kVulkan}) {
    S::PresetT p = preset(r);
    p.settings->tier0_mode = S::Tier0Mode(9);
    std::string e;
    EXPECT_FALSE(resolve(p, r, c, &e)) << "resolution returned a table admission refuses";
    EXPECT_NE(e.find("preset 'preview'"), std::string::npos) << e;
    EXPECT_NE(e.find("tier0_mode"), std::string::npos) << e;
  }
}

TEST(AdmitClassPreset, WhatResolutionReturnsAdmissionAcceptsWithTheSameKey) {
  const Registry r = registry();
  using Edit = std::function<void(S::PresetT&)>;
  std::vector<std::pair<std::string, S::PresetT>> presets;
  for (const std::string& name : builtin_preset_names()) presets.emplace_back(name, *builtin_preset(name, *r.freeze()));
  const std::vector<std::pair<std::string, Edit>> edits = {
      {"tier0_mode Analytic", [](auto& p) { p.settings->tier0_mode = S::Tier0Mode::Analytic; }},
      {"expr_evaluator Kernel", [](auto& p) { p.settings->expr_evaluator = S::ExprEvaluator::Kernel; }},
      {"another group", [](auto& p) { line(p, "t.blur", kApple, {"portable"}); }},
      {"no tuning", [](auto& p) { p.tuning.reset(); }},
  };
  for (const auto& [what, edit] : edits) {
    S::PresetT p = preset(r);
    edit(p);
    presets.emplace_back("preview, " + what, std::move(p));
  }
  for (const TuningField* f : r.tuning_fields())
    for (std::uint64_t v : f->sweep) {
      S::PresetT p = preset(r);
      auto x = std::make_unique<S::TuningEntryT>();
      x->name = f->name;
      x->value = v;
      p.tuning->entries.push_back(std::move(x));
      presets.emplace_back("preview, " + f->name + " = " + std::to_string(v), std::move(p));
    }
  for (const auto& [what, p] : presets)
    for (DeviceClass c : {kApple, kVulkan}) {
      std::string e;
      const auto out = resolve(p, r, c, &e);
      ASSERT_TRUE(out) << what << ": " << e;
      const auto in = admit_class_preset(out->buffer, &e);
      ASSERT_TRUE(in) << what << ": " << e;
      EXPECT_EQ(in->key, out->key) << what;
      EXPECT_EQ(in->buffer, out->buffer) << what << ": admission repacks what resolution packed to the same bytes";
    }
}

TEST(AdmitClassPreset, RefusesWhatResolutionCouldNotHaveMadeByName) {
  const Registry r = registry();
  const auto p = resolve(preset(r), r, kVulkan);
  ASSERT_TRUE(p);
  ASSERT_EQ(p->table.implementations.size(), 2u);
  using Edit = std::function<void(S::ClassPresetT&)>;
  const std::vector<std::tuple<std::string, Edit, std::string>> cases = {
      {"unsorted", [](auto& t) { std::swap(t.implementations[0], t.implementations[1]); }, "is out of order after 't.grade'"},
      {"a kind twice",
       [](auto& t) { t.implementations[1]->node = t.implementations[0]->node; }, "'t.blur' is held twice"},
      {"an empty node", [](auto& t) { t.implementations[0]->node.clear(); }, "has an empty node"},
      {"an empty group", [](auto& t) { t.implementations[1]->group.clear(); }, "'t.grade' has an empty group"},
      {"class unset", [](auto& t) { t.device_class = S::DeviceClass::unset; }, "(unset) is no device class"},
      {"class 7", [](auto& t) { t.device_class = S::DeviceClass(7); }, "device_class: 7, not a member of DeviceClass"},
      {"no settings", [](auto& t) { t.settings.reset(); }, "has no settings"},
      {"a tier0_mode no member names", [](auto& t) { t.settings->tier0_mode = S::Tier0Mode(9); }, "tier0_mode"},
      {"an expr_evaluator no member names", [](auto& t) { t.settings->expr_evaluator = S::ExprEvaluator(9); },
       "expr_evaluator"},
  };
  for (const auto& [what, edit, message] : cases) {
    std::string e;
    EXPECT_FALSE(admit_class_preset(packed(*p, edit), &e)) << what;
    EXPECT_NE(e.find(message), std::string::npos) << what << ": " << e;
  }
  const std::uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  std::string e;
  EXPECT_FALSE(admit_class_preset(garbage, &e));
}

// Admission holds apple_tile to the range resolution holds it to (design 4.6): an imported table whose dispatch_ns is 0
// (no bound) or past the 25 ms ceiling is refused by name; one without the entry is admitted, and the class default
// applies to it (the instance falls back to kAppleTileDispatchNs). vulkan_core may hold no bound.
TEST(AdmitClassPreset, HoldsAppleTileToTheDispatchBoundsRange) {
  const Registry r = registry();
  const auto with = [](std::optional<std::uint64_t> ns) {
    return [ns](S::ClassPresetT& t) {
      std::erase_if(t.tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
      if (!ns) return;
      auto e = std::make_unique<S::TuningEntryT>();
      e->name = "dispatch_ns";
      e->value = *ns;
      t.tuning->entries.push_back(std::move(e));
    };
  };
  const auto apple = resolve(preset(r), r, kApple), vulkan = resolve(preset(r), r, kVulkan);
  ASSERT_TRUE(apple && vulkan);
  for (const std::uint64_t ns : {std::uint64_t(0), kDispatchNsCeiling + 1}) {
    std::string e;
    EXPECT_FALSE(admit_class_preset(packed(*apple, with(ns)), &e)) << ns;
    EXPECT_NE(e.find("tuning 'dispatch_ns' of " + std::to_string(ns) + " ns on apple_tile"), std::string::npos) << e;
  }
  for (const std::optional<std::uint64_t> ns : {std::optional<std::uint64_t>(1), std::optional(kDispatchNsCeiling),
                                                std::optional<std::uint64_t>()}) {
    std::string e;
    const auto in = admit_class_preset(packed(*apple, with(ns)), &e);
    ASSERT_TRUE(in) << e;
    EXPECT_EQ(in->tuning("dispatch_ns"), ns);
  }
  std::string e;
  EXPECT_TRUE(admit_class_preset(packed(*vulkan, with(0)), &e)) << e;
}

// The hard ceiling is its device's: a measured Vulkan adapter's own figure, whatever its driver, no other device's, and
// today none is measured, so every device has its class's. The cut holds the smaller of it and dispatch_ns.
TEST(HardCeiling, IsTheClassesFigureOrTheMeasuredAdapters) {
  static_assert(kMeasuredVulkanCeilings.empty());
  gpu::DeviceFacts l4;
  l4.adapter = "Card A";
  l4.driver = "2";
  for (const std::string& adapter : {std::string("Card A"), std::string()}) {
    gpu::DeviceFacts f;
    f.adapter = adapter;
    EXPECT_EQ(hard_dispatch_ns(kApple, f), 25'000'000u);
    EXPECT_EQ(hard_dispatch_ns(kVulkan, f), 0u);
  }
  EXPECT_EQ(hard_dispatch_twice_ns(kApple), 150'000'000u);
  EXPECT_EQ(hard_dispatch_twice_ns(kVulkan), 0u);
  const std::vector<MeasuredCeiling> measured{{"Card B", "1", 40'000'000}, {"Card A", "1", 60'000'000}};
  EXPECT_EQ(hard_dispatch_ns(kVulkan, l4, measured), 60'000'000u) << "another driver than it was measured under";
  EXPECT_EQ(hard_dispatch_ns(kApple, l4, measured), 25'000'000u) << "a measured Vulkan device lifts no apple_tile limit";
  l4.adapter = "Card A Ti";
  EXPECT_EQ(hard_dispatch_ns(kVulkan, l4, measured), 0u);
  EXPECT_EQ(held_dispatch_ns(0, 0), 0u);
  EXPECT_EQ(held_dispatch_ns(8, 0), 8u);
  EXPECT_EQ(held_dispatch_ns(0, 25), 25u) << "a preset with no bound is held to the ceiling";
  EXPECT_EQ(held_dispatch_ns(8, 25), 8u);
  EXPECT_EQ(held_dispatch_ns(30, 25), 25u);
}

// One tuning key, one entry: an imported table holding a key twice is refused by name, on any class. (On apple_tile,
// dispatch_ns 8 ms then 0 would otherwise be admitted by its first entry and lowered by its smallest.)
TEST(AdmitClassPreset, RefusesATuningKeyGivenTwice) {
  const Registry r = registry();
  const auto twice = [](std::string key, std::uint64_t first, std::uint64_t second) {
    return [=](S::ClassPresetT& t) {
      std::erase_if(t.tuning->entries, [&](const auto& e) { return e->name == key; });
      for (const std::uint64_t v : {first, second}) {
        auto e = std::make_unique<S::TuningEntryT>();
        e->name = key;
        e->value = v;
        t.tuning->entries.push_back(std::move(e));
      }
    };
  };
  const auto apple = resolve(preset(r), r, kApple), vulkan = resolve(preset(r), r, kVulkan);
  ASSERT_TRUE(apple && vulkan);
  std::string e;
  EXPECT_FALSE(admit_class_preset(packed(*apple, twice("dispatch_ns", 8'000'000, 0)), &e));
  EXPECT_NE(e.find("tuning 'dispatch_ns' is given twice"), std::string::npos) << e;
  e.clear();
  EXPECT_FALSE(admit_class_preset(packed(*vulkan, twice("band_bytes", 4096, 4096)), &e));
  EXPECT_NE(e.find("tuning 'band_bytes' is given twice"), std::string::npos) << e;
}

TEST(AdmitClassPreset, ReturnsAFreshPackingNeverTheCallersBytes) {
  const Registry r = registry();
  const auto p = resolve(preset(r), r, kApple);
  ASSERT_TRUE(p);
  // The same table with trailing bytes, and laid out by another builder (defaults forced): one key, one stored form.
  std::vector<std::uint8_t> trailing = p->buffer;
  trailing.resize(trailing.size() + 16, 0xAB);
  S::ClassPresetT t;
  flatbuffers::GetRoot<S::ClassPreset>(p->buffer.data())->UnPackTo(&t);
  flatbuffers::FlatBufferBuilder forced;
  forced.ForceDefaults(true);
  forced.Finish(S::ClassPreset::Pack(forced, &t));
  const std::vector<std::uint8_t> other(forced.GetBufferPointer(), forced.GetBufferPointer() + forced.GetSize());
  ASSERT_NE(other, p->buffer);
  for (const std::vector<std::uint8_t>* input : {static_cast<const std::vector<std::uint8_t>*>(&trailing), &other}) {
    std::string e;
    const auto in = admit_class_preset(*input, &e);
    ASSERT_TRUE(in) << e;
    EXPECT_EQ(in->buffer, p->buffer);
    EXPECT_EQ(in->key, p->key);
  }
}

TEST(AdmitClassPreset, ATableWithNoTuningIsAdmittedWithTheSameKeyAndNoTuningValues) {
  const Registry r = registry();
  const auto p = resolve(preset(r), r, kApple);
  ASSERT_TRUE(p);
  std::string e;
  const auto in = admit_class_preset(packed(*p, [](auto& t) { t.tuning.reset(); }), &e);
  ASSERT_TRUE(in) << e;
  EXPECT_EQ(in->key, p->key);
  EXPECT_FALSE(in->table.tuning);
  EXPECT_FALSE(in->tuning("lists_per_frame"));
  EXPECT_TRUE(p->tuning("lists_per_frame"));
}

TEST(Builtins, HaveTheirSettingsAndSharedPinsEachKindToOneGroupOnEveryClassThatNeedsNothing) {
  const Registry r = registry();
  auto shared = builtin_preset("shared", *r.freeze());
  ASSERT_TRUE(shared);
  std::string e;
  for (DeviceClass c : {kApple, kVulkan}) {
    auto out = resolve(*shared, r, c, &e);
    ASSERT_TRUE(out) << e;
    // "portable" is the first with a member on both classes; "never" needs what no device has.
    EXPECT_EQ(out->group("t.blur"), "portable");
    EXPECT_EQ(out->group("t.grade"), "cs");
  }
  EXPECT_EQ(builtin_preset_names(), (std::vector<std::string>{"preview", "master-1080p", "master-4k", "shared"}));
  EXPECT_FALSE(builtin_preset("nonesuch", *r.freeze()));
  for (const std::string& name : builtin_preset_names()) {
    const auto built = builtin_preset(name, *r.freeze());
    ASSERT_TRUE(built) << name;
    const S::PresetSettingsT& s = *built->settings;
    const bool uhd = name == "master-4k", master = uhd || name == "master-1080p";
    EXPECT_EQ(s.output_width, uhd ? 3840u : 1920u) << name;
    EXPECT_EQ(s.output_height, uhd ? 2160u : 1080u) << name;
    EXPECT_EQ(s.expr_evaluator, master ? S::ExprEvaluator::Kernel : S::ExprEvaluator::Tape) << name;
    EXPECT_EQ(s.view_transform, "") << name << ": the package's look";
    EXPECT_EQ(s.output_transform, "sRGB") << name;
    EXPECT_EQ(s.samples_3d, 4u) << name;
    EXPECT_EQ(s.shutter_steps, 1u) << name;
    EXPECT_EQ(s.tier0_mode, S::Tier0Mode::Hybrid64) << name;
    ASSERT_TRUE(built->tuning) << name;
    EXPECT_EQ(built->tuning->frames_in_flight, 3u) << name;
    EXPECT_TRUE(built->tuning->copy_queue) << name;
    EXPECT_EQ(built->tuning->worker_threads, 0u) << name << ": as many as the machine has";
  }
}

/// `registry()` with a stand-in for engine.expr_surface: groups "tape" (two members) and "kernel", registered in the
/// order `kernel_first` gives, on both classes; the kernel's member needs a feature where `kernel_needs`. With a line
/// of the registry's own where `lines` names a group.
Registry with_expr(bool kernel_first = false, bool kernel_needs = true, std::string_view lines = {}) {
  Registry r = registry();
  NodeKind k = *r.kind("t.grade");
  k.id = kExprSurface;
  std::string e;
  EXPECT_TRUE(r.add_kind(std::move(k), &e)) << e;
  const std::string id(kExprSurface);
  for (const bool kernel : {kernel_first, !kernel_first}) {
    if (kernel) {
      EXPECT_TRUE(r.add_implementation({id, "expr.jit", {kApple, kVulkan}, kernel_needs ? std::vector<Need>{kSubgroup32} : std::vector<Need>{}, "kernel"}, &e)) << e;
    } else {
      EXPECT_TRUE(r.add_implementation({id, "expr.walk", {kApple, kVulkan}, {}, "tape"}, &e)) << e;
      EXPECT_TRUE(r.add_implementation({id, "kernel", {kApple, kVulkan}, {}, "tape"}, &e)) << e;  // an id is no group
    }
  }
  if (!lines.empty())
    for (DeviceClass c : {kApple, kVulkan}) EXPECT_TRUE(r.prefer(id, c, {lines}, &e)) << e;
  return r;
}

// Each built-in preset draws expressions with the group its evaluator names, on both classes, whatever line the
// registry holds; its other lines are as they were.
TEST(ExprEvaluator, EachBuiltinPresetTakesTheGroupItsSettingNames) {
  for (const std::string_view lines : {"", "tape", "kernel"}) {
    const Registry r = with_expr(false, true, lines), without = registry();
    for (const std::string& n : builtin_preset_names()) {
      const auto p = builtin_preset(n, *r.freeze()), plain = builtin_preset(n, *without.freeze());
      ASSERT_TRUE(p && plain);
      for (DeviceClass c : {kApple, kVulkan}) {
        std::string e;
        const auto out = resolve(*p, r, c, &e), as_was = resolve(*plain, without, c, &e);
        ASSERT_TRUE(out && as_was) << n << ": " << e;
        EXPECT_EQ(out->group(kExprSurface), p->settings->expr_evaluator == S::ExprEvaluator::Kernel ? "kernel" : "tape") << n;
        for (const std::string kind : {"t.blur", "t.grade"}) EXPECT_EQ(out->group(kind), as_was->group(kind)) << n;
        EXPECT_NE(out->key, as_was->key);
      }
    }
  }
}

// So does the line of any other kind that the registry gives "tape" alone; a line that names something else is left.
TEST(ExprEvaluator, AnotherKindWhoseLineIsTheTapeFollowsTheSetting) {
  Registry r = with_expr();
  std::string e;
  for (const char* id : {"t.asks", "t.asks.not"}) {
    NodeKind k = *r.kind("t.grade");
    k.id = id;
    ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
    for (const char* group : {"tape", "kernel"}) ASSERT_TRUE(r.add_implementation({id, std::string("asks.") + group, {kApple, kVulkan}, {}, group}, &e)) << e;
    for (DeviceClass c : {kApple, kVulkan})
      ASSERT_TRUE(std::string_view(id) == "t.asks" ? r.prefer(id, c, {"tape"}, &e) : r.prefer(id, c, {"tape", "kernel"}, &e)) << e;
  }
  for (const char* n : {"preview", "master-1080p", "master-4k"}) {
    const auto p = builtin_preset(n, *r.freeze());
    ASSERT_TRUE(p);
    const bool kernel = p->settings->expr_evaluator == S::ExprEvaluator::Kernel;
    EXPECT_EQ(kernel, std::string_view(n) != "preview");
    for (const auto& l : p->class_preferences) {
      if (l->node == "t.asks") EXPECT_EQ(l->implementations, std::vector<std::string>{kernel ? "kernel" : "tape"}) << n;
      if (l->node == "t.asks.not") EXPECT_EQ(l->implementations, (std::vector<std::string>{"tape", "kernel"})) << n;
    }
    // And where the two disagree it is refused, whichever kind it is.
    EXPECT_EQ(resolve(*p, r, kVulkan, &e).has_value(), !kernel) << n;
    if (kernel) EXPECT_NE(e.find("'t.asks.not'"), std::string::npos) << e;
  }
}

// "shared" keeps its own rule, the first group that needs nothing: where that is not the group its setting names, it
// does not resolve, and says so.
TEST(ExprEvaluator, SharedArrivesAtItsSettingsGroupByItsOwnRuleOrIsRefused) {
  for (const auto& [kernel_first, kernel_needs, resolves] : {std::tuple{false, false, true}, {true, true, true}, {true, false, false}}) {
    const Registry r = with_expr(kernel_first, kernel_needs);
    const auto shared = builtin_preset("shared", *r.freeze());
    ASSERT_TRUE(shared);
    for (DeviceClass c : {kApple, kVulkan}) {
      std::string e;
      EXPECT_EQ(resolve(*shared, r, c, &e).has_value(), resolves) << e;
      if (!resolves)
        for (const char* want : {"preset 'shared'", "'engine.expr_surface'", "'kernel'", "expr_evaluator names 'tape'"})
          EXPECT_NE(e.find(want), std::string::npos) << want << ": " << e;
    }
  }
}

// A line and a setting that disagree are refused by name, whichever was changed: at resolution, and in a resolved
// table from outside. A member whose id is the other group's name is no disagreement.
TEST(ExprEvaluator, ALineAndASettingThatDisagreeAreRefusedByName) {
  const Registry r = with_expr();
  const std::string id(kExprSurface);
  for (DeviceClass c : {kApple, kVulkan})
    for (const auto& [evaluator, groups, resolves] : std::vector<std::tuple<S::ExprEvaluator, std::vector<std::string>, bool>>{
             {S::ExprEvaluator::Tape, {"tape"}, true},
             {S::ExprEvaluator::Kernel, {"kernel"}, true},
             {S::ExprEvaluator::Tape, {"tape", "kernel"}, true},  // the first that runs is the line's
             {S::ExprEvaluator::Tape, {"kernel"}, false},
             {S::ExprEvaluator::Kernel, {"tape"}, false},
             {S::ExprEvaluator::Tape, {"kernel", "tape"}, false}}) {
      S::PresetT p = preset(r);
      p.settings->expr_evaluator = evaluator;
      line(p, id, c, groups);
      std::string e;
      EXPECT_EQ(resolve(p, r, c, &e).has_value(), resolves) << groups[0] << ": " << e;
      if (resolves) continue;
      const std::string other = groups[0] == "tape" ? "kernel" : "tape";
      for (const std::string& want : {"preset '" + p.name + "'", "kind '" + id + "'", "group '" + groups[0] + "'", "expr_evaluator names '" + other + "'"})
        EXPECT_NE(e.find(want), std::string::npos) << want << ": " << e;
    }
  const auto resolved = resolve(preset(r), r, kVulkan);
  ASSERT_TRUE(resolved);
  std::string e;
  EXPECT_TRUE(admit_class_preset(packed(*resolved, [](auto&) {}), &e)) << e;
  EXPECT_FALSE(admit_class_preset(packed(*resolved, [](auto& t) { t.settings->expr_evaluator = S::ExprEvaluator::Kernel; }), &e));
  EXPECT_NE(e.find("expr_evaluator names 'kernel'"), std::string::npos) << e;
}

// Where no package registers the kind no built-in preset has a line for it. A kind implemented on one class has one
// there, and none on the other.
TEST(ExprEvaluator, ThereIsNoLineWhereTheKindIsNotImplemented) {
  Registry r = registry();
  const auto lines = [](const Registry& of, const std::string& n) {
    std::vector<S::DeviceClass> out;
    for (const auto& l : builtin_preset(n, *of.freeze())->class_preferences)
      if (l->node == kExprSurface) out.push_back(l->device_class);
    return out;
  };
  for (const std::string& n : builtin_preset_names()) EXPECT_TRUE(lines(r, n).empty()) << n;
  NodeKind k = *r.kind("t.grade");
  k.id = kExprSurface;
  std::string e;
  ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
  for (const std::string& n : builtin_preset_names()) EXPECT_TRUE(lines(r, n).empty()) << n;
  ASSERT_TRUE(r.add_implementation({std::string(kExprSurface), "expr.walk", {kVulkan}, {}, "tape"}, &e)) << e;
  EXPECT_EQ(lines(r, "preview"), (std::vector<S::DeviceClass>{S::DeviceClass::vulkan_core}));
  for (DeviceClass c : {kApple, kVulkan}) EXPECT_TRUE(resolve(preset(r), r, c, &e)) << e;
}

TEST(Registry, RefusesWhatItCannotHold) {
  Registry r = registry();
  std::string e;
  EXPECT_FALSE(r.add_implementation({"t.nothing", "x", {kApple}, {}, ""}, &e));
  EXPECT_FALSE(r.add_implementation({"t.blur", "tile", {kApple}, {}, ""}, &e)) << "a taken id";
  EXPECT_FALSE(r.add_implementation({"t.blur", "y", {}, {}, ""}, &e)) << "no class";
  EXPECT_FALSE(r.prefer("t.blur", kApple, {"tile"}, &e)) << "a second line";
  EXPECT_FALSE(r.prefer("t.fill", kVulkan, {"tile"}, &e)) << "a group with no member";
  EXPECT_FALSE(r.prefer("t.temporal", kVulkan, {}, &e)) << "an empty line";
}

// The records of such a form are read by the places of the input's, which an input made again lays out anew: a kept product would
// be read by places that are another's.
TEST(Registry, RefusesAKeptProductThatLiesAsItsInputsDo) {
  Registry r = registry();
  std::string e;
  Component records;
  records.name = "records", records.kind = gpu::SlotKind::Bytes, records.record_bytes = 4;
  ASSERT_TRUE(r.add_form({.id = "t.by_places", .components = {records}, .rounding = "", .lies_as_inputs = true}, &e)) << e;
  for (const Reuse reuse : {Reuse::Frame, Reuse::Shared}) {
    NodeKind k = *r.kind("t.blur");
    k.id = reuse == Reuse::Shared ? "t.kept" : "t.anew", k.reuse = reuse;
    const std::string id = k.id;
    ASSERT_TRUE(r.add_kind(std::move(k), &e)) << e;
    EXPECT_EQ(r.add_implementation({id, id, {kVulkan}, {}, "", {"t.by_places", "", {}}}, &e), reuse == Reuse::Frame) << e;
  }
  EXPECT_NE(e.find("t.by_places"), std::string::npos) << e;
}

}  // namespace
}  // namespace palladion::graph::test
