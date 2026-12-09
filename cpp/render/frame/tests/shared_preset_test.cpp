// K2's test, beside the registry it iterates (C1's leave). Every pass the renderer registers resolves under the built-in "shared" preset on both backends: a pass added
// without a variant registered for every backend fails here, where it is added (the registry is iterated, not listed).
#include "closedform_render.h"
#include "palladion/rhi/preset.h"

#include <gtest/gtest.h>

namespace palladion::rhi {
namespace {

TEST(SharedPreset, EveryRegisteredPassResolvesOnBothBackends) {
    const VariantRegistry& r = render::frame::testing::registry();
    ASSERT_FALSE(r.passes().empty());
    auto p = builtinPreset("shared", r);
    ASSERT_TRUE(p);
    for (const Backend backend : {Backend::Vulkan, Backend::Metal}) {
        Caps device;  // no optional capability: a shared-source variant needs none
        device.backend = backend;
        device.sampleCounts = 1 | 4;
        std::string error;
        auto resolved = resolvePreset(*p, r, device, &error);
        ASSERT_TRUE(resolved) << (backend == Backend::Metal ? "Metal: " : "Vulkan: ") << error;
        for (const std::string& pass : r.passes()) {
            const PassVariant* v = r.find(pass, resolved->variant(pass));
            ASSERT_TRUE(v) << pass;
            EXPECT_EQ(v->backends & (kBackendVulkan | kBackendMetal), kBackendVulkan | kBackendMetal) << pass;
        }
    }
}

}  // namespace
}  // namespace palladion::rhi
