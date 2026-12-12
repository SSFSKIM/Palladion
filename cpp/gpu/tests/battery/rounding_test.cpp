// How a device rounds a float it stores into a low-precision texture (issue #326): a fact every child that stores floats
// meets, recorded per executor and asserted only as far as the store being one of the value's two neighbours. Each value
// lies between two adjacent values of the format: halfway (with an even and with an odd neighbour below, which tells
// nearest-even from toward-zero and from nearest-up), a quarter and three quarters of the way, in both signs for the
// 16-bit float, and between subnormal halves. It is stored once from a fragment (a colour-target store) and once from a
// compute thread (a storage-image store), since a driver may round the two differently. The record is
// <artifacts>/store-rounding.jsonl, beside the manifest: a line per value, which neighbour it went to, so a reader can
// diff executors and driver versions. Not in facts() until a consumer names a choice it would make by it; measuring it
// at device open would cost one one-texel job per format and stage.
#include "flow.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kTexels = 16;

struct RoundPush {  // rounding.slang's
    uint32_t bits[kTexels] = {};
    uint32_t n = 0, pad = 0;
    uint64_t target = 0;
};
static_assert(sizeof(RoundPush) == 80);

uint32_t bitsOf(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
// A half's value, exactly (every half is a float).
double halfValue(uint16_t h) {
    const int e = (h >> 10) & 0x1F, m = h & 0x3FF;
    const double v = e == 0 ? std::ldexp(double(m), -24) : std::ldexp(double(1024 + m), e - 25);
    return (h & 0x8000) ? -v : v;
}

// A value between two adjacent values of the format: its neighbours (the one nearer zero first), the float stored, and
// where the float lies (frac: 0 at the lower neighbour, 1 at the upper).
struct Probe {
    std::string name;
    uint32_t lower = 0, upper = 0;
    float value = 0;
    double frac = 0;
    bool subnormal = false;  // between subnormal halves: a store may flush it to zero (recorded, not a failure)
};

// The 16-bit float's values, from the neighbours' bit patterns: lo + frac of a step is exact in a float (13 bits).
std::vector<Probe> halfProbes() {
    struct Base {
        const char* name;
        uint16_t lo;
        double frac;
    };
    const Base bases[] = {{"mid, even below", 0x3C00, 0.5}, {"mid, odd below", 0x3C01, 0.5},
                          {"quarter", 0x3C00, 0.25},         {"three quarters", 0x3C00, 0.75},
                          {"subnormal mid, odd below", 0x0201, 0.5}, {"three quarters of the least subnormal", 0x0000, 0.75}};
    std::vector<Probe> out;
    for (const uint16_t sign : {uint16_t(0), uint16_t(0x8000)})
        for (const Base& b : bases) {
            const uint16_t lo = uint16_t(sign | b.lo), up = uint16_t(lo + 1);
            const double v = halfValue(lo) + b.frac * (halfValue(up) - halfValue(lo));
            Probe p;
            p.name = std::string(sign ? "-" : "+") + b.name;
            p.lower = lo, p.upper = up, p.value = float(v), p.frac = b.frac, p.subnormal = (b.lo & 0x7C00) == 0;
            EXPECT_EQ(double(p.value), v) << p.name << " is not exact in a float";
            out.push_back(p);
        }
    return out;
}

// The 8-bit normalised format's: (k + frac) / 255 has no exact float, so frac is where the float itself lies.
std::vector<Probe> unormProbes() {
    struct Base {
        const char* name;
        uint32_t k;
        double frac;
    };
    const Base bases[] = {{"mid, even below", 100, 0.5}, {"mid, odd below", 101, 0.5},
                          {"quarter", 100, 0.25}, {"three quarters", 100, 0.75}};
    std::vector<Probe> out;
    for (const Base& b : bases) {
        Probe p;
        p.name = b.name, p.lower = b.k, p.upper = b.k + 1, p.value = float((b.k + b.frac) / 255.0);
        p.frac = double(p.value) * 255.0 - b.k;
        out.push_back(p);
    }
    return out;
}

// The store of `probes` into a one-row target of `format`, from a fragment or a compute thread, read back (texel x
// holds probe x; empty on failure).
std::vector<uint8_t> stored(Device& d, Format format, bool fragment, const std::vector<Probe>& probes) {
    Kernels k(d);
    auto pipe = fragment ? k.render(shaders::rounding(), "vsRound", "fsRound", format)
                         : k.compute(shaders::rounding(), "csRound");
    if (!pipe) return {};
    const uint32_t texel = format == Format::R16Float ? 2 : 1;
    Builder b;
    const uint32_t T = b.texture((fragment ? kTexColorTarget : kTexStorage) | kTexCopySrc, format, kTexels, 1),
                   RB = b.readback(kTexels * texel);
    if (fragment) b.render({{T, W, kStageColorTarget}});
    else b.compute({{T, W, kStageCompute}});
    b.copy(T, RB);
    RoundPush push;
    for (size_t i = 0; i < probes.size(); ++i) push.bits[i] = bitsOf(probes[i].value);
    push.n = uint32_t(probes.size());
    const Captures c = runGraph(
        d, b.build(),
        [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.copy(p, 0, 0, 0);
            PassEncoder* e = nullptr;
            if (fragment) {
                Attachment a;
                e = l.render(p, {&a, 1});
                if (!e) return false;
                e->draw(pipe.get(), &push, sizeof push, 3);
            } else {
                e = l.compute(p);
                if (!e) return false;
                push.target = e->handle(0);
                e->dispatch(pipe.get(), &push, sizeof push, 1);
            }
            e->end();
            return true;
        },
        {RB});
    return c.size() == 1 ? c[0] : std::vector<uint8_t>{};
}

std::string hex(uint32_t v, int digits) {
    char s[16];
    std::snprintf(s, sizeof s, "0x%0*X", digits, v);
    return s;
}

TEST(StoreRounding, EachStoreIsOneOfItsNeighboursAndWhichIsRecorded) {
    PLD_GPU_OPEN(d, testkit::options());
    const bool kernels = testkit::runsKernels(*d);
    const std::string dir = testkit::artifacts();
    std::ofstream rec;
    if (kernels && !dir.empty()) rec.open(dir + "/store-rounding.jsonl");
    struct Target {
        Format format;
        const char* name;
        std::vector<Probe> probes;
    };
    const Target targets[] = {{Format::R16Float, "r16float", halfProbes()}, {Format::R8Unorm, "r8unorm", unormProbes()}};
    for (const Target& t : targets)
        for (const bool fragment : {true, false}) {
            const char* stage = fragment ? "fragment" : "compute";
            const std::vector<uint8_t> out = stored(*d, t.format, fragment, t.probes);
            const uint32_t texel = t.format == Format::R16Float ? 2 : 1;
            ASSERT_EQ(out.size(), kTexels * texel) << t.name << " " << stage;
            if (!kernels) continue;  // a trace device computes nothing: the flow ran, nothing is read
            std::string line;
            uint32_t up = 0, nearestEven = 0, towardZero = 0;
            for (size_t i = 0; i < t.probes.size(); ++i) {
                const Probe& p = t.probes[i];
                uint32_t got = 0;
                std::memcpy(&got, out.data() + i * texel, texel);
                // A zero of either sign is the lower neighbour of a value below the least subnormal; a subnormal
                // flushed to zero is recorded as such.
                const bool zero = (got & 0x7FFF) == 0 && texel == 2;
                const bool lower = got == p.lower || (zero && (p.lower & 0x7FFF) == 0);
                const bool flushed = zero && !lower && p.subnormal;
                EXPECT_TRUE(lower || got == p.upper || flushed)
                    << t.name << " " << stage << ", " << p.name << ": stored " << hex(got, 2 * texel) << ", not "
                    << hex(p.lower, 2 * texel) << " or " << hex(p.upper, 2 * texel);
                const bool wentUp = got == p.upper && !lower;
                // Nearest, ties to the even neighbour (the lower bit pattern's low bit says which is even).
                const bool rne = p.frac > 0.5 || (p.frac == 0.5 && (p.lower & 1));
                up += wentUp, nearestEven += !flushed && wentUp == rne, towardZero += lower;
                line += (i ? ", " : "") + p.name + (wentUp ? " up" : flushed ? " flushed to zero" : " down");
                if (rec.is_open())
                    rec << "{\"executor\":\"" << testkit::executor() << "\",\"format\":\"" << t.name << "\",\"stage\":\""
                        << stage << "\",\"value\":\"" << p.name << "\",\"source\":\"" << hex(bitsOf(p.value), 8)
                        << "\",\"lower\":\"" << hex(p.lower, 2 * texel) << "\",\"upper\":\"" << hex(p.upper, 2 * texel)
                        << "\",\"stored\":\"" << hex(got, 2 * texel) << "\",\"went\":\""
                        << (lower ? "lower" : wentUp ? "upper" : flushed ? "flushed to zero" : "neither") << "\"}\n";
            }
            const size_t n = t.probes.size();
            const char* verdict = nearestEven == n ? "nearest, ties to even"
                                  : towardZero == n ? "toward zero"
                                                    : "neither nearest-even nor toward zero";
            std::printf("[gpu-battery] %s: store rounding, %s from a %s: %s (%u of %zu up; %s)\n",
                        testkit::executor().c_str(), t.name, stage, verdict, up, n, line.c_str());
        }
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
