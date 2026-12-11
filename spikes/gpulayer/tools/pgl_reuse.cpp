// Coverage reuse on paint-only changes (design 4.6 v3 / 4.12 "Memoise"): how many frames of a PDL workload could keep
// the previous frame's strip buffer and upload only its paints, and whether the key that decides it is sound.
//
//   pgl-reuse FILE.pdl [--scale S] [--threads N] [--verify]
//
// The geometry key of a frame is what the strip buffer depends on apart from paints: the frame size and, in paint order,
// every draw that is built (alpha > 0: a zero-alpha draw is left out, so a fade from or to zero changes the key) with
// its path (index into the file's paths, which frames share), its device transform's bits and its fill rule.
// --verify builds every frame's strips and checks that frames with the previous frame's key have the previous frame's
// tiles, commands, data and lists word for word (what reuse assumes). Timings printed here are wall times on whatever
// host runs it: a figure for the findings comes from a timed run only.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

using namespace palladion;
using render::tier0::DisplayList;
using render::tier0::StripBuffer;

namespace {

struct Hasher {
    uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    }
    template <class T>
    void add(const T& v) { bytes(&v, sizeof v); }
};

uint64_t geometryKey(const perf::pdl::File& f, const DisplayList& dl) {
    Hasher h;
    h.add(dl.width);
    h.add(dl.height);
    for (const auto& d : dl.draws) {
        if (d.color[3] == 0 || d.path->empty()) continue;
        const uint64_t path = uint64_t(d.path - f.paths.data());
        h.add(path);
        const float m[6] = {d.transform.a, d.transform.b, d.transform.c, d.transform.d, d.transform.e, d.transform.f};
        h.bytes(m, sizeof m);
        h.add(d.rule);
    }
    return h.h;
}
uint64_t paintKey(const DisplayList& dl) {
    Hasher h;
    for (const auto& d : dl.draws) {
        h.bytes(d.color.data(), sizeof(float) * 4);
        h.add(d.entity);
    }
    return h.h;
}
bool sameGeometry(const StripBuffer& a, const StripBuffer& b) {
    return a.width == b.width && a.height == b.height && a.tiles == b.tiles && a.commands == b.commands &&
           a.data == b.data && a.simple == b.simple && a.complex == b.complex && a.paints.size() == b.paints.size();
}
double ms(std::chrono::steady_clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pgl-reuse FILE.pdl [--scale S] [--threads N] [--verify]\n");
        return 2;
    }
    float scale = 1;
    int threads = 0;
    bool verify = false;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--scale" && i + 1 < argc) scale = std::stof(argv[++i]);
        else if (a == "--threads" && i + 1 < argc) threads = std::stoi(argv[++i]);
        else if (a == "--verify") verify = true;
    }
    const perf::pdl::File f = perf::pdl::read(argv[1]);
    render::tier0::ThreadPool pool(threads);
    render::tier0::StripBuilder builder(pool);
    uint64_t prevG = 0, prevP = 0;
    uint32_t sameG = 0, sameAll = 0, paintOnly = 0, seenG = 0, unsound = 0;
    std::unordered_map<uint64_t, uint32_t> seen;
    StripBuffer prev, cur;
    double buildMs = 0, keyMs = 0, reusableBuildMs = 0;
    for (uint32_t fr = 0; fr < f.frame_count; ++fr) {
        const DisplayList dl = perf::pdl::frame(f, fr, scale);
        const auto k0 = std::chrono::steady_clock::now();
        const uint64_t g = geometryKey(f, dl), p = paintKey(dl);
        keyMs += ms(std::chrono::steady_clock::now() - k0);
        const bool reuse = fr > 0 && g == prevG;
        sameG += reuse;
        sameAll += reuse && p == prevP;
        paintOnly += reuse && p != prevP;
        seenG += seen.count(g) != 0;
        seen[g] = fr;
        if (verify) {
            const auto b0 = std::chrono::steady_clock::now();
            builder.build(dl, {render::tier0::Mode::Hybrid64, 64, nullptr}, cur);
            const double b = ms(std::chrono::steady_clock::now() - b0);
            buildMs += b;
            if (reuse) {
                reusableBuildMs += b;
                if (!sameGeometry(cur, prev)) ++unsound;
            }
            std::swap(prev, cur);
        }
        prevG = g;
        prevP = p;
    }
    std::printf("{\"frames\": %u, \"width\": %d, \"height\": %d, \"same_geometry_as_previous\": %u, "
                "\"of_which_paint_only\": %u, \"identical_to_previous\": %u, \"geometry_seen_before\": %u, "
                "\"key_ms_total\": %.2f",
                f.frame_count, perf::pdl::frame_width(f, scale), perf::pdl::frame_height(f, scale), sameG, paintOnly,
                sameAll, seenG, keyMs);
    if (verify)
        std::printf(", \"verified\": true, \"unsound_keys\": %u, \"build_ms_total\": %.2f, \"build_ms_reusable\": %.2f",
                    unsound, buildMs, reusableBuildMs);
    std::printf("}\n");
    return unsound ? 1 : 0;
}
