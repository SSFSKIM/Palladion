// The child of PipelineCache.ReloadsAcrossProcesses (submission_test.cpp): makes the battery's five pipelines with the
// pipeline cache in PALLADION_GPU_CACHE_DIR (off when it is empty or unset) and prints its hits and misses, what making
// them cost (testkit::CacheStats) and its close time (where the cache is written). On macOS it is linked with an
// Info.plist section whose bundle identifier (reload_cache.h, kReloadChildIdentifier) gives Apple's caches a folder of
// this program's own, which the parent empties before its first process (reload_cache.h's checked removal), so the
// cold figure starts from a known state. It deletes nothing itself.
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_gpu_battery_shaders.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

int main() {
    using namespace palladion::gpu;
    namespace shaders = palladion::gpu::battery;
    DeviceOptions o = testkit::options();
    const char* dir = std::getenv("PALLADION_GPU_CACHE_DIR");
    o.pipelineCache = dir ? dir : "";
    std::string why;
    auto d = testkit::open(o, &why);
    if (!d) {
        std::fprintf(stderr, "pld-gpu-reload-child: no device: %s\n", why.c_str());
        return 3;
    }
    const auto t0 = std::chrono::steady_clock::now();
    bool made = true;
    for (const char* e : {"csWrite", "csScaleAdd"}) made = made && d->computePipeline({shaders::basics(), e, e});
    for (const char* e : {"csPointers", "csBump"}) made = made && d->computePipeline({shaders::forms(), e, e});
    RenderPipelineDesc r;
    r.module = shaders::basics(), r.vertex = "vsFull", r.fragment = "fsValue", r.label = "vsFull/fsValue";
    r.colors.push_back({Format::R32Uint});
    made = made && d->renderPipeline(r);
    const double wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!made) {
        std::fprintf(stderr, "pld-gpu-reload-child: a pipeline was not made\n");
        return 4;
    }
    const auto s = testkit::pipelineCacheStats(*d);
    std::printf("pipeline-cache hits %llu misses %llu; wall %.2f ms; front ends %llu, %.2f ms; builds hit %llu, "
                "%.2f ms, missed %llu, %.2f ms; archive lookups %llu, %.2f ms; driver %.2f ms\n",
                (unsigned long long)s.hits, (unsigned long long)s.misses, wallMs, (unsigned long long)s.frontEnds,
                s.frontEndNs / 1e6, (unsigned long long)s.hitBuilds, s.hitBuildNs / 1e6,
                (unsigned long long)s.missBuilds, s.missBuildNs / 1e6, (unsigned long long)s.archiveLookups,
                s.archiveLookupNs / 1e6, s.driverNs / 1e6);
    if (s.hitBuilds + s.missBuilds != 5) {
        std::fprintf(stderr, "pld-gpu-reload-child: %llu pipeline-state creations, not one per pipeline\n",
                     (unsigned long long)(s.hitBuilds + s.missBuilds));
        return 5;
    }
    if (!testkit::noErrors(*d)) {
        std::fprintf(stderr, "pld-gpu-reload-child: the device counted errors\n");
        return 6;
    }
    const auto closing = std::chrono::steady_clock::now();
    d.reset();  // the cache is written as the device closes
    std::printf("pipeline-cache close %.2f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - closing).count());
    std::fflush(stdout);
    return 0;
}
