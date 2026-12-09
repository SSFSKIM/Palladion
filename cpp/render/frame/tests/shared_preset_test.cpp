// K2's test, beside the registry it iterates (C1's leave). Every pass the renderer registers (the production registry,
// render::delegate::registry()) resolves under the built-in "shared" preset on both backends, through the delegate's
// resolve_builtin, to the same variant, one registered for every backend: a pass added without a shared-source
// variant fails here, where it is added (the registry is iterated, not listed).
#include "palladion/render/delegate/delegate.h"
#include "palladion/rhi/preset.h"

#include <gtest/gtest.h>

namespace palladion::rhi {
namespace {

TEST(SharedPreset, EveryRegisteredPassResolvesToOneSharedVariantOnBothBackends) {
    const VariantRegistry& r = render::delegate::registry();
    ASSERT_FALSE(r.passes().empty());
    std::optional<ResolvedPreset> resolved[2];
    for (const Backend backend : {Backend::Vulkan, Backend::Metal}) {
        Caps device;  // no optional capability: the shared variant of each pass registered today needs none
        device.backend = backend;
        device.sampleCounts = 1 | 4;
        std::string error;
        auto& out = resolved[backend == Backend::Metal];
        out = render::delegate::resolve_builtin("shared", device, 0, 0, &error);
        ASSERT_TRUE(out) << (backend == Backend::Metal ? "Metal: " : "Vulkan: ") << error;
    }
    for (const std::string& pass : r.passes()) {
        const PassVariant* v = r.find(pass, resolved[0]->variant(pass));
        ASSERT_TRUE(v) << pass;
        EXPECT_EQ(v->backends & (kBackendVulkan | kBackendMetal), kBackendVulkan | kBackendMetal) << pass;
        EXPECT_EQ(resolved[1]->variant(pass), resolved[0]->variant(pass)) << pass;
    }
}

}  // namespace
}  // namespace palladion::rhi
