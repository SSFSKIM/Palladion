// Variant registry and preset resolution (C1 FD8), without a GPU.
#include "palladion/rhi/preset.h"

#include <gtest/gtest.h>

namespace palladion::rhi {
namespace {

// FD8's first variants, as K6 will register them.
VariantRegistry tier1() {
    VariantRegistry r;
    EXPECT_TRUE(r.add({"tier1.transparency", "abuf_px_cs", kBackendVulkan | kBackendMetal}));
    EXPECT_TRUE(r.add({"tier1.transparency", "tile", kBackendMetal, kCapTileMemory}));
    EXPECT_TRUE(r.prefer("tier1.transparency", schema::Backend::Vulkan, {"abuf_px_cs"}));
    EXPECT_TRUE(r.prefer("tier1.transparency", schema::Backend::Metal, {"tile", "abuf_px_cs"}));
    return r;
}

Caps device(Backend b, bool tile) {
    Caps c;
    c.backend = b;
    c.tileMemory = tile;
    c.sampleCounts = 1 | 4;
    return c;
}

TEST(Preset, BuiltinsCarryTheirSettingsAndTheRegistrysLines) {
    VariantRegistry r = tier1();
    EXPECT_EQ(builtinPresetNames(), (std::vector<std::string>{"preview", "master-1080p", "master-4k", "shared"}));
    auto p = builtinPreset("master-4k", r);
    ASSERT_TRUE(p);
    EXPECT_EQ(p->name, "master-4k");
    EXPECT_EQ(p->settings->output_width, 3840u);
    EXPECT_EQ(p->settings->output_height, 2160u);
    EXPECT_EQ(p->settings->samples_3d, 4u);
    EXPECT_EQ(p->settings->shutter_steps, 1u);
    EXPECT_EQ(p->settings->expr_evaluator, schema::ExprEvaluator::Kernel);
    EXPECT_EQ(p->settings->view_transform, "");  // the package's look
    EXPECT_EQ(p->settings->output_transform, "sRGB");
    ASSERT_EQ(p->preferences.size(), 2u);
    EXPECT_EQ(p->preferences[1]->variants, (std::vector<std::string>{"tile", "abuf_px_cs"}));
    auto pv = builtinPreset("preview", r);
    ASSERT_TRUE(pv);
    EXPECT_EQ(pv->settings->output_width, 1920u);
    EXPECT_EQ(pv->settings->expr_evaluator, schema::ExprEvaluator::Tape);
    EXPECT_FALSE(builtinPreset("master-8k", r));
}

TEST(Preset, UnderSharedEveryBackendResolvesTheSharedSourceVariant) {
    VariantRegistry r = tier1();
    ASSERT_TRUE(r.add({"tier0.raster", "metal_only", kBackendMetal}));
    ASSERT_TRUE(r.add({"tier0.raster", "common", kBackendVulkan | kBackendMetal}));
    auto p = builtinPreset("shared", r);
    ASSERT_TRUE(p);
    EXPECT_EQ(p->settings->output_width, 1920u);
    for (const auto& line : p->preferences) EXPECT_EQ(line->variants.size(), 1u) << line->pass;
    auto metal = resolvePreset(*p, r, device(Backend::Metal, true));
    auto vk = resolvePreset(*p, r, device(Backend::Vulkan, false));
    ASSERT_TRUE(metal && vk);
    EXPECT_EQ(metal->variant("tier1.transparency"), "abuf_px_cs");  // not "tile", the Metal default
    EXPECT_EQ(vk->variant("tier1.transparency"), "abuf_px_cs");
    EXPECT_EQ(metal->variant("tier0.raster"), "common");
    EXPECT_EQ(vk->variant("tier0.raster"), "common");
    // A pass with no shared-source variant has no line: resolution fails rather than choosing a backend's own.
    ASSERT_TRUE(r.add({"tier1.extra", "tile_only", kBackendMetal, kCapTileMemory}));
    std::string error;
    EXPECT_FALSE(resolvePreset(*builtinPreset("shared", r), r, device(Backend::Metal, true), &error));
    EXPECT_NE(error.find("'tier1.extra'"), std::string::npos) << error;
    EXPECT_NE(error.find("preset 'shared'"), std::string::npos) << error;
    EXPECT_NE(error.find("registered for every backend"), std::string::npos) << error;
}

TEST(Preset, UnderSharedBothBackendsResolveOneVariantWhateverTheirCapabilities) {
    // Two variants for every backend, the first needing a capability: one device has it and the other not. Both
    // resolve the capability-free one (a list of both would let them diverge).
    VariantRegistry r;
    ASSERT_TRUE(r.add({"tier1.transparency", "fast", kBackendVulkan | kBackendMetal, kCapTileMemory}));
    ASSERT_TRUE(r.add({"tier1.transparency", "plain", kBackendVulkan | kBackendMetal}));
    auto p = builtinPreset("shared", r);
    ASSERT_TRUE(p);
    auto metal = resolvePreset(*p, r, device(Backend::Metal, true));
    auto vk = resolvePreset(*p, r, device(Backend::Vulkan, false));
    ASSERT_TRUE(metal && vk);
    EXPECT_EQ(metal->variant("tier1.transparency"), "plain");
    EXPECT_EQ(vk->variant("tier1.transparency"), "plain");
    // A pass whose only variant for every backend needs a capability: resolved where the device has it, a failure
    // naming the preset, the pass and the cause where it does not, never another variant.
    ASSERT_TRUE(r.add({"tier1.extra", "tiled", kBackendVulkan | kBackendMetal, kCapTileMemory}));
    ASSERT_TRUE(r.add({"tier1.extra", "metal_plain", kBackendMetal}));
    p = builtinPreset("shared", r);
    auto both = resolvePreset(*p, r, device(Backend::Metal, true));
    ASSERT_TRUE(both);
    EXPECT_EQ(both->variant("tier1.extra"), "tiled");
    std::string error;
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Metal, false), &error));
    EXPECT_NE(error.find("preset 'shared'"), std::string::npos) << error;
    EXPECT_NE(error.find("'tier1.extra'"), std::string::npos) << error;
    EXPECT_NE(error.find("needs a capability this device lacks"), std::string::npos) << error;
}

TEST(Preset, ResolutionTakesTheFirstSupportedVariant) {
    VariantRegistry r = tier1();
    auto p = builtinPreset("master-1080p", r);
    auto metal = resolvePreset(*p, r, device(Backend::Metal, true));
    auto metalNoTile = resolvePreset(*p, r, device(Backend::Metal, false));
    auto vk = resolvePreset(*p, r, device(Backend::Vulkan, false));
    ASSERT_TRUE(metal && metalNoTile && vk);
    EXPECT_EQ(metal->variant("tier1.transparency"), "tile");
    EXPECT_EQ(metalNoTile->variant("tier1.transparency"), "abuf_px_cs");
    EXPECT_EQ(vk->variant("tier1.transparency"), "abuf_px_cs");
    EXPECT_EQ(metal->variant("tier0.raster"), "");
    EXPECT_EQ(metal->table.backend, schema::Backend::Metal);
    EXPECT_EQ(metal->table.name, "master-1080p");
}

TEST(Preset, TheKeyCoversResolvedVariantsAndSettingsButNotTuningOrName) {
    VariantRegistry r = tier1();
    auto p = builtinPreset("master-1080p", r);
    const ir::Hash tile = resolvePreset(*p, r, device(Backend::Metal, true))->key;
    const ir::Hash shared = resolvePreset(*p, r, device(Backend::Metal, false))->key;
    const ir::Hash vulkan = resolvePreset(*p, r, device(Backend::Vulkan, false))->key;
    EXPECT_NE(tile, shared);    // the variant id
    EXPECT_NE(shared, vulkan);  // the backend
    schema::PresetT q = *p;
    q.name = "renamed";
    q.tuning->frames_in_flight = 1;
    q.tuning->copy_queue = !q.tuning->copy_queue;
    q.tuning->worker_threads = 7;
    EXPECT_EQ(resolvePreset(q, r, device(Backend::Metal, true))->key, tile);
    q.settings->shutter_steps = 2;
    EXPECT_NE(resolvePreset(q, r, device(Backend::Metal, true))->key, tile);
    // The key is the canonical hash of the table the buffer holds.
    auto m = resolvePreset(*p, r, device(Backend::Metal, true));
    EXPECT_EQ(ir::canonical_hash(*flatbuffers::GetRoot<schema::ResolvedPreset>(m->buffer.data())), m->key);
    EXPECT_EQ(m->key.hex().size(), 64u);
}

TEST(Preset, ResolutionFailsRatherThanFallingBack) {
    VariantRegistry r;
    ASSERT_TRUE(r.add({"tier1.transparency", "abuf_px_cs"}));
    ASSERT_TRUE(r.add({"tier1.transparency", "tile", kBackendMetal, kCapTileMemory}));
    ASSERT_TRUE(r.prefer("tier1.transparency", schema::Backend::Metal, {"tile"}));
    ASSERT_TRUE(r.prefer("tier1.transparency", schema::Backend::Vulkan, {"abuf_px_cs"}));
    auto p = builtinPreset("preview", r);
    std::string why;
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Metal, false), &why));
    EXPECT_NE(why.find("tier1.transparency"), std::string::npos) << why;

    // A registered pass with no list for the device's backend.
    ASSERT_TRUE(r.add({"tier0.raster", "wide", kBackendVulkan | kBackendMetal}));
    ASSERT_TRUE(r.prefer("tier0.raster", schema::Backend::Metal, {"wide"}));
    p = builtinPreset("preview", r);
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));
    EXPECT_NE(why.find("tier0.raster"), std::string::npos) << why;
    EXPECT_TRUE(resolvePreset(*p, r, device(Backend::Metal, true), &why)) << why;

    // A sample count the device cannot render.
    p->settings->samples_3d = 8;
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Metal, true), &why));
    EXPECT_NE(why.find("8"), std::string::npos) << why;
}

TEST(Preset, APresetNamingWhatTheRegistryDoesNotHoldIsRefused) {
    VariantRegistry r = tier1();
    std::string why;
    auto p = builtinPreset("preview", r);
    p->preferences[0]->variants = {"abuf_px_fs"};  // a typo
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));
    EXPECT_NE(why.find("abuf_px_fs"), std::string::npos) << why;

    p = builtinPreset("preview", r);
    p->preferences[0]->variants = {"tile"};  // Metal-only, on a Vulkan list
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));

    p = builtinPreset("preview", r);
    p->preferences.push_back(std::make_unique<schema::PassPreferenceT>(*p->preferences[0]));  // two Vulkan lists
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));

    p = builtinPreset("preview", r);
    p->preferences[0]->pass = "tier1.transparancy";
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));

    p = builtinPreset("preview", r);
    p->settings.reset();
    EXPECT_FALSE(resolvePreset(*p, r, device(Backend::Vulkan, false), &why));
}

TEST(Preset, RegistrationRefusesDuplicatesAndBadLines) {
    VariantRegistry r = tier1();
    EXPECT_FALSE(r.add({"tier1.transparency", "tile", kBackendMetal}));
    EXPECT_FALSE(r.add({"", "x"}));
    EXPECT_FALSE(r.add({"p", ""}));
    EXPECT_FALSE(r.add({"p", "x", 0}));
    EXPECT_FALSE(r.prefer("tier1.transparency", schema::Backend::Metal, {"abuf_px_cs"}));  // already has a line
    EXPECT_FALSE(r.prefer("tier1.other", schema::Backend::Metal, {"tile"}));
    ASSERT_TRUE(r.add({"tier1.other", "a", kBackendVulkan}));
    EXPECT_FALSE(r.prefer("tier1.other", schema::Backend::Metal, {"a"}));  // does not run on Metal
    EXPECT_FALSE(r.prefer("tier1.other", schema::Backend::Vulkan, {}));
    EXPECT_EQ(r.passes(), (std::vector<std::string>{"tier1.other", "tier1.transparency"}));
}

TEST(Preset, ResolvedVariantsAreSortedByPass) {
    VariantRegistry r;
    for (const char* pass : {"z.last", "a.first", "m.middle"}) {
        ASSERT_TRUE(r.add({pass, "v"}));
        ASSERT_TRUE(r.prefer(pass, schema::Backend::Vulkan, {"v"}));
    }
    auto p = builtinPreset("preview", r);
    auto x = resolvePreset(*p, r, device(Backend::Vulkan, false));
    ASSERT_TRUE(x);
    ASSERT_EQ(x->table.variants.size(), 3u);
    EXPECT_EQ(x->table.variants[0]->pass, "a.first");
    EXPECT_EQ(x->table.variants[2]->pass, "z.last");
}

}  // namespace
}  // namespace palladion::rhi
