// A module's code lies packed in the program (packed_module.h): what comes out is what the shader tool wrote. And what a
// pipeline is handed of it (src/one_entry.h).
#include "../src/one_entry.h"
#include "palladion/gpu/packed_module.h"
#include "palladion/shaders/pld_gpu_battery_shaders.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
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

namespace {
struct Told {
    std::vector<std::string> entries;
    size_t functions = 0;
};
Told told(const std::vector<uint8_t>& code) {
    Told out;
    std::vector<uint32_t> w(code.size() / 4);
    std::memcpy(w.data(), code.data(), code.size());
    for (size_t i = 5; i < w.size() && w[i] >> 16; i += w[i] >> 16) {
        if ((w[i] & 0xffff) == 15) out.entries.emplace_back(reinterpret_cast<const char*>(&w[i + 3]));
        out.functions += (w[i] & 0xffff) == 54;
    }
    return out;
}
}  // namespace

TEST(OneEntry, HoldsThatEntryAloneAndWhatItReads) {
    for (const auto& m : {battery::basics(), battery::tile(), battery::rays()}) {
        size_t sum = 0;
        const Told whole = told(m->spirv);
        ASSERT_FALSE(whole.entries.empty()) << m->id;  // fewer than the module's: a tile's are Metal's alone
        for (const ShaderEntry& e : m->entries) {
            const std::vector<uint8_t> own = withEntries(m->spirv, std::array{std::string_view(e.name)});
            if (std::ranges::find(whole.entries, e.name) == whole.entries.end()) {
                EXPECT_TRUE(own.empty()) << m->id << " " << e.name;
                continue;
            }
            ASSERT_FALSE(own.empty()) << m->id << " " << e.name;
            const Told its = told(own);
            EXPECT_EQ(its.entries, std::vector{e.name});
            EXPECT_LE(its.functions + whole.entries.size() - 1, whole.functions) << e.name;
            EXPECT_EQ(withEntries(own, std::array{std::string_view(e.name)}), own) << "there is nothing left to leave out";
            sum += own.size();
        }
        EXPECT_LT(sum / whole.entries.size(), m->spirv.size()) << m->id;
    }
}

TEST(OneEntry, IsNothingForWhatItCannotCut) {
    const auto m = battery::basics();
    const std::string_view first = m->entries[0].name;
    EXPECT_TRUE(withEntries(m->spirv, std::array{first, std::string_view("no such entry")}).empty());
    EXPECT_TRUE(withEntries(std::span(m->spirv).first(m->spirv.size() / 2 & ~size_t(3)), std::array{first}).empty()) << "its end is missing";
    EXPECT_TRUE(withEntries({}, std::array{first}).empty());
    const std::vector<uint8_t> none(64);
    EXPECT_TRUE(withEntries(none, std::array{first}).empty());
    // A size that a decorated constant states: no kernel reads it.
    std::vector<uint32_t> w(m->spirv.size() / 4);
    std::memcpy(w.data(), m->spirv.data(), m->spirv.size());
    size_t at = 5;
    while (at < w.size() && (w[at] & 0xffff) != 71) at += w[at] >> 16;  // OpDecorate
    ASSERT_LT(at, w.size());
    w.insert(w.begin() + ptrdiff_t(at), {4u << 16 | 71, w[at + 1], 11, 25});  // BuiltIn WorkgroupSize
    std::vector<uint8_t> sized(4 * w.size());
    std::memcpy(sized.data(), w.data(), sized.size());
    EXPECT_TRUE(withEntries(sized, std::array{first}).empty());
}
