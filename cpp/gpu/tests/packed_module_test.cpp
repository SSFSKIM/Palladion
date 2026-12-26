// A module's code lies packed in the program (packed_module.h): what comes out is what the shader tool wrote.
#include "palladion/gpu/packed_module.h"
#include "palladion/shaders/pld_gpu_battery_shaders.h"

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using namespace palladion::gpu;

namespace {
std::string file(const std::string& name) {
    std::ifstream f(std::string(PLD_BATTERY_CODE) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

TEST(PackedModule, IsTheCodeTheToolWrote) {
    for (const auto& [name, m] : {std::pair{"basics", battery::basics()}, {"tile", battery::tile()}, {"rays", battery::rays()}}) {
        EXPECT_EQ(m->id, std::string("palladion::gpu::battery::") + name);
        EXPECT_EQ(std::string(m->spirv.begin(), m->spirv.end()), file(std::string(name) + ".spv")) << name;
        EXPECT_EQ(m->msl, file(std::string(name) + ".metal")) << name;
        EXPECT_FALSE(m->spirv.empty() || m->msl.empty() || m->entries.empty()) << name;
    }
}

TEST(PackedModuleDeathTest, ADamagedOneEndsTheProgramAndSaysWhich) {
    const std::vector<uint8_t> zeros(64);  // what a file holds that a machine lost power under
    EXPECT_DEATH((void)unpackedModule("a::b", zeros, zeros), "a::b.*damaged, build it again");
    EXPECT_DEATH((void)unpackedModule("a::b", {}, {}), "a::b.*damaged, build it again");
}
