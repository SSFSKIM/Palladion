// The child of PipelineCache.ASerialiseInAPrivateCacheFolderIsCounted (submission_test.cpp), macOS only: linked with an
// Info.plist section whose bundle identifier gives Apple's caches a folder of this program's own under the user's
// cache directory, so the parent can count what one archive serialisation leaves there and nothing else's. It opens
// a device with the pipeline cache in the directory it is given, makes one pipeline, and closes the device (which
// serialises the archive). It prints its hits and misses; it deletes nothing.
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_gpu_battery_shaders.h"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    using namespace palladion::gpu;
    if (argc != 2) {
        std::fprintf(stderr, "usage: pld-gpu-archive-child <pipeline cache directory>\n");
        return 2;
    }
    DeviceOptions o = testkit::options();
    o.pipelineCache = argv[1];
    std::string why;
    auto d = testkit::open(o, &why);
    if (!d) {
        std::fprintf(stderr, "pld-gpu-archive-child: no device: %s\n", why.c_str());
        return 3;
    }
    if (!d->computePipeline({palladion::gpu::battery::basics(), "csWrite", "csWrite"})) {
        std::fprintf(stderr, "pld-gpu-archive-child: no pipeline\n");
        return 4;
    }
    const testkit::CacheStats s = testkit::pipelineCacheStats(*d);
    d.reset();  // the archive is serialised as the device closes
    std::printf("archive child: hits %llu misses %llu\n", (unsigned long long)s.hits, (unsigned long long)s.misses);
    return 0;
}
