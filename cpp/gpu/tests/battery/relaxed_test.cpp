// Metal's relaxed math ([RelaxedMath], shaders/gpu/palladion/gpu/push.slang) beside safe math in one module: an entry that
// says nothing is safe, what is exact stays so inside a relaxed entry, and no kept pipeline of one mode is handed to the
// other (shaders/gpu/battery/relaxed.slang). On Vulkan the mark says nothing, and every number is the same.
#include "battery.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <random>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kPairs = 65536;
enum Word { OwnQuotient, OwnSum, SharedQuotient, ExactQuotient, ExactRest, kWords };
using Found = std::array<std::vector<uint32_t>, kWords>;

struct QuotientPush {
    uint64_t pairs = 0, found = 0;
    uint32_t n = 0, pad = 0;
};
static_assert(sizeof(QuotientPush) == push::relaxed::gQuotient::size);

// Dividend and divisor of ordinary size, from 1 to 2 by any of their 24 bits and then scaled.
std::vector<float> pairs() {
    std::mt19937 random(20261227);
    std::vector<float> v(2 * kPairs);
    for (float& x : v) x = std::ldexp(1.f + float(random() >> 9) * 0x1p-23f, int(random() % 9) - 4);
    return v;
}

Found run(Device& d, const std::shared_ptr<const ShaderModule>& module, const std::string& entry) {
    Kernels k(d);
    const auto kernel = k.compute(module, entry);
    if (!kernel) return {};
    const std::vector<float> in = pairs();
    Builder b;
    const uint32_t I = b.stream(kPairs * 8), O = b.scratch(kPairs * 4 * kWords), RB = b.readback(kPairs * 4 * kWords);
    const uint32_t p0 = b.compute({{I, R, kStageCompute}, {O, W, kStageCompute}}), p1 = b.copy(O, RB);
    const PassGraph g = b.build();
    const auto out = runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == p1) return l.copy(p, 0, 0, kPairs * 4 * kWords);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            QuotientPush q;
            q.pairs = e->address(useOf(g, p0, I)), q.found = e->address(useOf(g, p0, O)), q.n = kPairs;
            e->dispatch(kernel.get(), &q, sizeof q, kPairs / 64);
            e->end();
            return true;
        },
        {RB}, {},
        [&](Frame& f) {
            const auto s = f.stream(g.slots[I].key, kPairs * 8).bytes;
            ASSERT_EQ(s.size(), kPairs * 8);
            std::memcpy(s.data(), in.data(), s.size());
        });
    Found found;
    if (out.empty()) return found;
    const std::vector<uint32_t> all = words(out[0]);
    for (uint32_t i = 0; i < all.size(); ++i) found[i % kWords].push_back(all[i]);
    return found;
}

uint32_t apart(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size() || a.empty()) return ~0u;
    uint32_t n = 0;
    for (size_t i = 0; i < a.size(); ++i) n += a[i] != b[i];
    return n;
}

// What each word is worth, for both entries: all of a safe one's are those of `safe`, a safe run of the other module.
void expectSafe(const Found& got, const Found& safe) {
    for (uint32_t w = 0; w < kWords; ++w) EXPECT_EQ(apart(got[w], safe[w]), 0u) << "word " << w;
}
void expectRelaxed(const Found& got, const Found& safe, bool metal) {
    // The control: without it, two safe entries would pass for a safe and a relaxed one.
    if (metal) EXPECT_GT(apart(got[OwnQuotient], safe[OwnQuotient]), kPairs / 100) << "the entry is not relaxed";
    else EXPECT_EQ(apart(got[OwnQuotient], safe[OwnQuotient]), 0u);
    EXPECT_EQ(apart(got[OwnSum], safe[OwnSum]), 0u) << "a sum's operations were reordered or fused";
    EXPECT_EQ(apart(got[SharedQuotient], safe[SharedQuotient]), 0u) << "a helper that a safe entry reaches too is relaxed";
    EXPECT_EQ(apart(got[ExactQuotient], safe[ExactQuotient]), 0u) << "a `precise` quotient is relaxed";
    EXPECT_EQ(apart(got[ExactRest], safe[ExactRest]), 0u) << "what a rounding left out is no longer exact";
}

TEST(RelaxedMath, AnEntryIsSafeUnlessItSaysOtherwiseAndWhatIsExactStaysSo) {
    PLD_GPU_OPEN(d, testkit::options());
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    const bool metal = d->facts().backend == Backend::Metal;
    const Found first = run(*d, shaders::relaxed(), "csFirst"), second = run(*d, shaders::relaxed(), "csSecond");
    const Found firstMarked = run(*d, shaders::relaxed_other(), "csFirst"), secondBare = run(*d, shaders::relaxed_other(), "csSecond");
    // The processor divides and adds as IEEE 754 has it, and so does a safe kernel here.
    const std::vector<float> in = pairs();
    uint32_t sums = 0, shared = 0;
    ASSERT_EQ(first[OwnSum].size(), kPairs);
    for (uint32_t i = 0; i < kPairs; ++i) {
        const float a = in[2 * i + 1], b = in[2 * i], s = a + b, back = s - a, lost = (a - (s - back)) + (b - back);
        const float q = b / a;
        sums += std::bit_cast<uint32_t>(lost) != first[OwnSum][i];
        shared += std::bit_cast<uint32_t>(q) != first[SharedQuotient][i];
    }
    EXPECT_EQ(sums, 0u);
    if (metal) EXPECT_EQ(shared, 0u) << "safe math divides as IEEE 754 has it";  // Vulkan promises 2.5 ulp
    expectSafe(first, secondBare);
    expectRelaxed(second, secondBare, metal);
    expectRelaxed(firstMarked, first, metal);
    std::printf("[gpu-battery] %s: of %u quotients %u differ in relaxed math\n", testkit::executor().c_str(), kPairs,
                apart(second[OwnQuotient], secondBare[OwnQuotient]));
    EXPECT_TRUE(testkit::noErrors(*d));
}

// One entry of one name in two modules of one name, whose texts differ in the mode alone: as before and after an edit that
// marks it. Each device finds the cache as the one before left it.
TEST(PipelineCache, AModeIsNeverHandedTheOthersPipeline) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    const std::string kept = testkit::artifacts();
    const std::string dir = (kept.empty() ? std::filesystem::temp_directory_path().string() : kept) + "/pipeline-cache-modes";
    DeviceOptions o = testkit::options();
    o.pipelineCache = dir;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto bare = shaders::relaxed();
    auto renamed = std::make_shared<ShaderModule>(*shaders::relaxed_other());
    renamed->id = bare->id;
    ASSERT_EQ(bare->spirv, renamed->spirv);
    Found safe;
    for (const bool marked : {false, true, false, true}) {
        SCOPED_TRACE(marked ? "marked" : "bare");
        PLD_GPU_OPEN(d, o);
        PLD_GPU_COMPARES_KERNEL_BYTES(*d);
        if (const std::string why = testkit::exclusion(*d, "pipelineCache"); !why.empty())
            GTEST_SKIP() << testkit::executor() << ": the manifest's exclusion pipelineCache: " << why;
        const Found got = run(*d, marked ? std::shared_ptr<const ShaderModule>(renamed) : bare, "csFirst");
        if (safe[0].empty()) safe = got;
        if (marked) expectRelaxed(got, safe, d->facts().backend == Backend::Metal);
        else expectSafe(got, safe);
        const auto s = testkit::pipelineCacheStats(*d);
        std::printf("[gpu-battery] %s: %s: %llu hits, %llu misses\n", testkit::executor().c_str(), marked ? "marked" : "bare",
                    (unsigned long long)s.hits, (unsigned long long)s.misses);
        EXPECT_TRUE(testkit::noErrors(*d));
    }
    std::filesystem::remove_all(dir);
}

}  // namespace
}  // namespace palladion::gpu::battery
