// Palladion S3 spike — the Tier-1 prototype's command line.
//   s3 render   --backend B --shader-dir D [--shaders V] --list w3d.bin [--technique T] [--size WxH] [--steps N]
//               [--layer-cap N] [--frames first:count:stride] [--repeat R] [--out DIR] [--dump-raw] [--keep-float]
//               [--abuf-mib M] [--bands N] [--edge-fraction F] [--no-overlay] [--stats FILE] [--tag LABEL] [--samples 4|8] [--half]
//   s3 fixtures --backend B --shader-dir D [--shaders V] [--technique T[,T...]|all] [--only NAME] [--out DIR] [--samples 4|8]
//   s3 diff     --a PREFIX --b PREFIX --size WxH [--png FILE]
//   s3 s1       --backend B --shader-dir D [--shaders V] --capture X.s1cap --expected X.expected.rgba8 --expected-b4 X.expected-b4.rgba8 [--repeat R] [--out PNG]
// render also takes --s1-overlay X.s1cap: the Screen overlay is S1's Tier-0 resolve of that capture.
// --samples 8 defaults --shaders to the 8x variant (spirv8 / metal8, built by tools/build_shaders.py --samples 8).
// Techniques: peel, peelkey, dual, abuf, abufpix, each optionally followed by +modifiers (renderer.h, TranspVariant).
// --half: the A-buffer build shades in half precision (fixtures: S3_FIX_HALF=1).
// Techniques: peel, peelkey, dual, abuf, abufpix; on Metal 4 also tile, tiler, tilec (Apple tile memory, renderer/tile_step.h)
// with [--tile-k K] [--tile-block N] [--tile-stripes N] [--tile-nearest] [--tile-stored]; their overflow pool is
// --abuf-mib (default 256, or 128 bytes per pixel if that is more).
#include "common.h"
#include "renderer/renderer.h"
#include "renderer/s1_overlay.h"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <sys/stat.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

using namespace s3;

namespace {

bool parseSize(const char* s, uint32_t& w, uint32_t& h) { return sscanf(s, "%ux%u", &w, &h) == 2 && w && h; }

// --sync full|derived|fences (rhi-caps): how the backend implements pass-to-pass visibility (rhi::SyncMode).
rhi::SyncMode parseSync(int argc, char** argv) {
    std::string v = app::argValue(argc, argv, "--sync", "full");
    if (v == "derived") return rhi::SyncMode::Derived;
    if (v == "fences") return rhi::SyncMode::Fences;
    if (v != "full") { fprintf(stderr, "unknown --sync %s\n", v.c_str()); exit(2); }
    return rhi::SyncMode::Full;
}
const char* syncName(rhi::SyncMode m) { return m == rhi::SyncMode::Full ? "full" : m == rhi::SyncMode::Derived ? "derived" : "fences"; }

void writeBin(const std::string& path, const void* data, size_t bytes) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { fprintf(stderr, "cannot write %s\n", path.c_str()); exit(2); }
    fwrite(data, 1, bytes, f);
    fclose(f);
}

void writeEntityPng(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint32_t>& e) {
    std::vector<uint8_t> px(size_t(w) * h * 3);
    for (size_t i = 0; i < e.size(); ++i) {
        uint32_t x = e[i] * 2654435761u;
        px[i * 3 + 0] = e[i] ? uint8_t(64 + (x & 0xBF)) : 0;
        px[i * 3 + 1] = e[i] ? uint8_t(64 + ((x >> 8) & 0xBF)) : 0;
        px[i * 3 + 2] = e[i] ? uint8_t(64 + ((x >> 16) & 0xBF)) : 0;
    }
    stbi_write_png(path.c_str(), int(w), int(h), 3, px.data(), int(w) * 3);
}

uint64_t fnv(const void* data, size_t n) {
    uint64_t h = 1469598103934665603ull;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

struct Spread { double mn = 1e300, mx = 0, sum = 0; uint32_t n = 0; void add(double v) { mn = std::min(mn, v); mx = std::max(mx, v); sum += v; n++; } double mean() const { return n ? sum / n : 0; } };

std::string variantFor(int argc, char** argv, const std::string& backend, uint32_t samples) {
    return app::argValue(argc, argv, "--shaders", (app::defaultVariant(backend) + (samples == 4 ? "" : std::to_string(samples))).c_str());
}

int cmdRender(int argc, char** argv) {
    std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    const uint32_t samples = uint32_t(atoi(app::argValue(argc, argv, "--samples", "4")));
    std::string variant = variantFor(argc, argv, backend, samples);
    std::string listPath = app::argValue(argc, argv, "--list", "w3d.bin");
    std::string outDir = app::argValue(argc, argv, "--out", "");
    std::string statsPath = app::argValue(argc, argv, "--stats", "");
    std::string tag = app::argValue(argc, argv, "--tag", "");
    RenderOptions opt;
    if (!parseTechniqueSpec(app::argValue(argc, argv, "--technique", "peel"), opt.technique, opt.variant)) { fprintf(stderr, "unknown technique\n"); return 2; }
    if (!parseSize(app::argValue(argc, argv, "--size", "1920x1080"), opt.width, opt.height)) { fprintf(stderr, "bad --size\n"); return 2; }
    opt.steps = uint32_t(atoi(app::argValue(argc, argv, "--steps", "1")));
    opt.layerCap = uint32_t(atoi(app::argValue(argc, argv, "--layer-cap", "0")));
    opt.overlay = !app::argFlag(argc, argv, "--no-overlay");
    opt.keepFloat = app::argFlag(argc, argv, "--keep-float");
    opt.abufNodeBytes = uint64_t(atof(app::argValue(argc, argv, "--abuf-mib", "0")) * 1048576.0);
    opt.abufBands = uint32_t(atoi(app::argValue(argc, argv, "--bands", "1")));
    opt.edgeFraction = float(atof(app::argValue(argc, argv, "--edge-fraction", "1.0")));
    // rhi-caps: --no-gpu-timing, --coarse-timing, --inflight F (frames in flight through submitFrame/finishFrame, F <= 4)
    opt.gpuTiming = !app::argFlag(argc, argv, "--no-gpu-timing");
    opt.coarseTiming = app::argFlag(argc, argv, "--coarse-timing");
    const uint32_t inflight = uint32_t(atoi(app::argValue(argc, argv, "--inflight", "0")));
    const bool noHash = app::argFlag(argc, argv, "--no-hash");   // throughput runs: no 16 MB byte-wise hash per frame on the CPU
    if (inflight > 4) { fprintf(stderr, "--inflight is at most 4\n"); return 2; }
    opt.framesInFlight = std::max(1u, inflight);
    opt.copyQueue = app::argFlag(argc, argv, "--copy-queue");          // with --inflight: readback on the copy queue
    opt.asyncCompute = app::argFlag(argc, argv, "--async-compute");    // with --inflight: Screen composite on the compute queue
    opt.samples = samples;
    if (samples != 4 && opt.variant.any()) { fprintf(stderr, "technique modifiers are built for 4 samples only\n"); return 2; }
    if (parseSync(argc, argv) != rhi::SyncMode::Full && isTileTechnique(opt.technique)) { fprintf(stderr, "the tile techniques run with --sync full only (their native pass is outside the barrier derivation)\n"); return 2; }
    // Technique modifiers with derived synchronisation or frames in flight: only the combinations gated in
    // spikes/s3/notes/integ.md (abufpix+cs+nc, +g on Metal; without --async-compute, whose composite overlap assumes the 3D resolve
    // runs in the resolve submission, which the fused resolve does not).
    const bool composed = opt.technique == Technique::ABufPixel && opt.variant.compute && opt.variant.noCount && !opt.variant.subgroup &&
                          opt.variant.early == TranspVariant::Early::Off && !opt.variant.vecLoads && !opt.asyncCompute;
    if ((inflight || parseSync(argc, argv) != rhi::SyncMode::Full) && opt.variant.any() && !composed) {
        fprintf(stderr, "technique modifiers run with --sync full and without --inflight, except abufpix+cs+nc (no --async-compute)\n");
        return 2;
    }
    opt.halfShading = app::argFlag(argc, argv, "--half");
    opt.tileK = uint32_t(atoi(app::argValue(argc, argv, "--tile-k", "0")));
    opt.tileBlock = uint32_t(atoi(app::argValue(argc, argv, "--tile-block", "1")));
    opt.tileStripes = uint32_t(atoi(app::argValue(argc, argv, "--tile-stripes", "64")));
    opt.tileNearest = app::argFlag(argc, argv, "--tile-nearest");
    opt.tileStored = app::argFlag(argc, argv, "--tile-stored");
    uint32_t first = 0, count = 1, stride = 1;
    sscanf(app::argValue(argc, argv, "--frames", "0:1:1"), "%u:%u:%u", &first, &count, &stride);
    uint32_t repeat = uint32_t(atoi(app::argValue(argc, argv, "--repeat", "1")));
    bool dumpRaw = app::argFlag(argc, argv, "--dump-raw");

    w3d::DisplayList list;
    std::string err;
    if (!w3d::load(list, listPath, &err)) { fprintf(stderr, "cannot load %s: %s\n", listPath.c_str(), err.c_str()); return 2; }
    S1Capture s1cap;
    std::string s1Path = app::argValue(argc, argv, "--s1-overlay", "");
    if (!s1Path.empty()) {
        if (!loadS1Capture(s1Path, s1cap, &err)) { fprintf(stderr, "cannot load %s: %s\n", s1Path.c_str(), err.c_str()); return 2; }
        opt.s1Overlay = &s1cap;
    }
    rhi::DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    dopt.sync = parseSync(argc, argv);
    dopt.copyQueue = opt.copyQueue;
    dopt.computeQueue = opt.asyncCompute;
    auto dev = app::createDevice(backend, dopt);
    app::ShaderLib lib(dev.get(), shaderDir, variant);
    Renderer r(dev.get(), &lib, &list, opt);
    if (!r.ok() || dev->errorCount()) { fprintf(stderr, "renderer setup failed (errors=%u)\n", dev->errorCount()); return 1; }
    const RenderOptions& o = r.options();
    printf("backend=%s adapter=\"%s\" shaders=%s technique=%s size=%ux%u steps=%u layerCap=%u samples=%u sync=%s\n", dev->caps().backend.c_str(), dev->caps().adapter.c_str(),
           variant.c_str(), techniqueSpec(o.technique, o.variant).c_str(), o.width, o.height, o.steps, o.layerCap, o.samples, syncName(dopt.sync));
    if (!outDir.empty()) mkdir(outDir.c_str(), 0755);

    FILE* sf = statsPath.empty() ? nullptr : fopen(statsPath.c_str(), "a");
    std::map<std::string, Spread> phase;
    Spread gpu, wall;
    bool ok = true;
    // Throughput: steady-state frames handed out per second of wall clock, from the first hand-out of a repeat >= 1 to
    // the last hand-out (the per-frame work below, hashing and the stats line, included); the pipeline is not drained
    // between repeats, so with --inflight it stays full.
    double tStart = 0;
    uint32_t timedFrames = 0;
    auto nowMs = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    Spread interval;
    double lastOut = 0;
    auto report = [&](uint32_t rep, uint32_t frame, FrameOutput& out, FrameStats& st) {
            if (rep > 0) {
                double t = nowMs();
                if (tStart == 0) tStart = t;
                else { timedFrames++; interval.add(t - lastOut); }
                lastOut = t;
            }
            std::string phases;
            for (auto& [name, ms] : st.gpuMs) {
                char b[96];
                snprintf(b, sizeof b, "%s\"%s\":%.3f", phases.empty() ? "" : ",", name.c_str(), ms);
                phases += b;
                if (rep > 0 || repeat == 1) phase[name].add(ms);
            }
            if (rep > 0 || repeat == 1) { gpu.add(st.gpuMsTotal); wall.add(st.wallMs); }   // the first repeat warms pipelines and caches
            rhi::MemoryStats ms = dev->memoryStats();
            char line[2048];
            snprintf(line, sizeof line,
                     "{\"tag\":\"%s\",\"backend\":\"%s\",\"sync\":\"%s\",\"shaders\":\"%s\",\"technique\":\"%s\",\"w\":%u,\"h\":%u,\"steps\":%u,\"layerCap\":%u,\"rep\":%u,\"frame\":%u,"
                     "\"gpuMs\":%.3f,\"wallMs\":%.3f,\"phases\":{%s},\"layers\":%u,\"maxDepthComplexity\":%u,\"peelCapExceeded\":%d,\"edgePixels\":%u,\"edgeOverflow\":%d,"
                     "\"abufNodes\":%" PRIu64 ",\"abufBands\":%u,\"abufRetries\":%u,\"submits\":%u,\"peakTextureBytes\":%" PRIu64 ",\"peakBufferBytes\":%" PRIu64
                     ",\"driverBytes\":%" PRIu64 ",\"errors\":%u,\"imageHash\":\"%016" PRIx64 "\",\"entityHash\":\"%016" PRIx64 "\",\"samples\":%u}",
                     tag.c_str(), dev->caps().backend.c_str(), syncName(dopt.sync), variant.c_str(), techniqueSpec(o.technique, o.variant).c_str(), o.width, o.height, o.steps, o.layerCap, rep, frame, st.gpuMsTotal,
                     st.wallMs, phases.c_str(), st.layersRendered, st.maxDepthComplexity, int(st.peelCapExceeded), st.edgePixels, int(st.edgeOverflow), st.abufNodes,
                     st.abufBands, st.abufRetries, st.submits, ms.peakTextureBytes, ms.peakBufferBytes, ms.driverBytes, dev->errorCount(),
                     noHash ? 0 : fnv(out.rgba8.data(), out.rgba8.size()), noHash ? 0 : fnv(out.entity.data(), out.entity.size() * 4), o.samples);
            puts(line);
            if (sf) { fputs(line, sf); fputc('\n', sf); }
            if (st.peelCapExceeded) printf("PEEL_CAP_EXCEEDED frame=%u cap=%u depthComplexity=%u\n", frame, o.layerCap, st.maxDepthComplexity);
            if (st.edgeOverflow) { printf("EDGE_STORE_OVERFLOW frame=%u pixels=%u\n", frame, st.edgePixels); ok = false; }
            if (!outDir.empty() && rep == 0) {
                char name[512];
                snprintf(name, sizeof name, "%s/%s%s_%s_f%03u", outDir.c_str(), tag.empty() ? "" : (tag + "_").c_str(), dev->caps().backend.c_str(), techniqueSpec(o.technique, o.variant).c_str(), frame);
                std::string base = name;
                std::vector<uint8_t> rgb(size_t(o.width) * o.height * 3);
                for (size_t i = 0; i < size_t(o.width) * o.height; ++i) memcpy(&rgb[i * 3], &out.rgba8[i * 4], 3);
                stbi_write_png((base + ".png").c_str(), int(o.width), int(o.height), 3, rgb.data(), int(o.width) * 3);
                if (dumpRaw) {
                    writeEntityPng(base + ".entity.png", o.width, o.height, out.entity);
                    writeBin(base + ".rgba8", out.rgba8.data(), out.rgba8.size());
                    writeBin(base + ".entity", out.entity.data(), out.entity.size() * 4);
                    if (o.keepFloat) {
                        writeBin(base + ".edge", out.edge.data(), out.edge.size() * 4);
                        writeBin(base + ".edgesamples", out.edgeSamples.data(), out.edgeSamples.size() * 4);
                        if (!out.s1.empty()) writeBin(base + ".s1out", out.s1.data(), out.s1.size() * 4);
                        writeBin(base + ".ow", out.ow.data(), out.ow.size() * 4);
                        writeBin(base + ".s", out.s.data(), out.s.size() * 4);
                    }
                }
            }
    };
    // integ: one FrameOutput for the whole run (S3_FRESH_OUTPUT=1: a new one per frame, as before). A fresh 4K output
    // (33 MB, above glibc's largest mmap threshold) is page-faulted in on every frame: ~45 ms of kernel time per frame
    // on the L4 VM, which bounded the pipelined 4K runs (spikes/s3/notes/integ.md).
    const bool freshOutput = getenv("S3_FRESH_OUTPUT") != nullptr;
    FrameOutput reused;
    if (!inflight) {
        for (uint32_t rep = 0; rep < repeat; ++rep) {
            for (uint32_t k = 0; k < count; ++k) {
                uint32_t frame = first + k * stride;
                if (frame >= list.header.frameCount) break;
                FrameOutput fresh;
                FrameOutput& out = freshOutput ? fresh : reused;
                FrameStats st;
                bool fine = r.renderFrame(frame, out, st);
                ok = ok && fine && r.ok();
                if (!r.ok()) break;
                report(rep, frame, out, st);
            }
        }
    } else {
        std::vector<std::pair<uint32_t, uint32_t>> order;   // (rep, frame) of the submitted frames, oldest first
        auto finishOne = [&] {
            FrameOutput fresh;
            FrameOutput& out = freshOutput ? fresh : reused;
            FrameStats st;
            bool fine = r.finishFrame(out, st);
            ok = ok && fine && r.ok();
            report(order.front().first, order.front().second, out, st);
            order.erase(order.begin());
        };
        for (uint32_t rep = 0; rep < repeat && ok; ++rep) {
            for (uint32_t k = 0; k < count && ok; ++k) {
                uint32_t frame = first + k * stride;
                if (frame >= list.header.frameCount) break;
                if (r.framesPending() == inflight) finishOne();
                if (!r.submitFrame(frame)) { ok = false; break; }
                order.push_back({rep, frame});
            }
        }
        while (r.framesPending()) finishOne();
    }
    if (timedFrames && tStart > 0) {
        double ms = lastOut - tStart;
        printf("THROUGHPUT technique=%s %ux%u steps=%u inflight=%u frames=%u wallMs=%.1f fps=%.2f interval mean=%.2f min=%.2f max=%.2f ms\n", techniqueName(o.technique), o.width,
               o.height, o.steps, inflight, timedFrames, ms, 1000.0 * timedFrames / ms, interval.mean(), interval.mn, interval.mx);
    }
    if (sf) fclose(sf);
    if (gpu.n) {
        printf("SUMMARY technique=%s %ux%u steps=%u frames=%u gpuMs mean=%.2f min=%.2f max=%.2f | wallMs mean=%.2f min=%.2f max=%.2f | fps(wall)=%.2f\n", techniqueSpec(o.technique, o.variant).c_str(),
               o.width, o.height, o.steps, gpu.n, gpu.mean(), gpu.mn, gpu.mx, wall.mean(), wall.mn, wall.mx, 1000.0 / std::max(1e-9, wall.mean()));
        for (auto& [name, s] : phase) printf("  phase %-10s mean=%.3f min=%.3f max=%.3f ms\n", name.c_str(), s.mean(), s.mn, s.mx);
    }
    rhi::MemoryStats ms = dev->memoryStats();
    printf("MEMORY peakTextures=%.1f MiB peakBuffers=%.1f MiB driver=%.1f MiB errors=%u\n", ms.peakTextureBytes / 1048576.0, ms.peakBufferBytes / 1048576.0,
           ms.driverBytes / 1048576.0, dev->errorCount());
    ok = ok && dev->errorCount() == 0;
    printf("%s\n", ok ? "RENDER OK" : "RENDER FAILED");
    return ok ? 0 : 1;
}

int cmdFixtures(int argc, char** argv) {
    std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    const uint32_t samples = uint32_t(atoi(app::argValue(argc, argv, "--samples", "4")));
    std::string variant = variantFor(argc, argv, backend, samples);
    std::string techs = app::argValue(argc, argv, "--technique", "all");
    std::string only = app::argValue(argc, argv, "--only", "");
    std::string outDir = app::argValue(argc, argv, "--out", "");
    rhi::DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    dopt.sync = parseSync(argc, argv);
    auto dev = app::createDevice(backend, dopt);
    app::ShaderLib lib(dev.get(), shaderDir, variant);
    printf("backend=%s adapter=\"%s\" shaders=%s samples=%u\n", dev->caps().backend.c_str(), dev->caps().adapter.c_str(), variant.c_str(), samples);
    if (!outDir.empty()) mkdir(outDir.c_str(), 0755);
    std::vector<std::pair<Technique, TranspVariant>> list;
    if (techs == "all") {
        // "all" = the first-round exact techniques; dual depth peeling is run by name (it is not exact under the tie-break rule).
        for (Technique t : {Technique::Peel, Technique::PeelKey, Technique::ABufSample, Technique::ABufPixel}) list.push_back({t, TranspVariant{}});
    } else {
        for (size_t a = 0; a <= techs.size();) {
            size_t b = techs.find(',', a);
            if (b == std::string::npos) b = techs.size();
            Technique t;
            TranspVariant v;
            if (!parseTechniqueSpec(techs.substr(a, b - a), t, v)) { fprintf(stderr, "unknown technique '%s'\n", techs.substr(a, b - a).c_str()); return 2; }
            list.push_back({t, v});
            a = b + 1;
        }
    }
    int failed = 0, run = 0;
    for (auto [t, v] : list) {
        for (const std::string& name : fixtureNames()) {
            if (!only.empty() && only != name) continue;
            const std::string spec = techniqueSpec(t, v);
            FixtureResult res = runFixture(name, dev.get(), &lib, t, v, [&](const std::string& n, uint32_t w, uint32_t h, const std::vector<uint8_t>& px) {
                if (outDir.empty()) return;
                std::vector<uint8_t> rgb(size_t(w) * h * 3);
                for (size_t i = 0; i < size_t(w) * h; ++i) memcpy(&rgb[i * 3], &px[i * 4], 3);
                stbi_write_png((outDir + "/" + n + "_" + dev->caps().backend + "_" + spec + ".png").c_str(), int(w), int(h), 3, rgb.data(), int(w) * 3);
            }, samples);
            run++;
            if (!res.pass) failed++;
            printf("FIXTURE %-14s technique=%-8s %s  %s\n", name.c_str(), spec.c_str(), res.pass ? "PASS" : "FAIL", res.report.c_str());
        }
    }
    printf("errors=%u\n%s (%d of %d failed)\n", dev->errorCount(), failed == 0 && dev->errorCount() == 0 ? "FIXTURES PASS" : "FIXTURES FAIL", failed, run);
    return failed == 0 && dev->errorCount() == 0 ? 0 : 1;
}

template <class T> std::vector<T> readAll(const std::string& path, size_t expect, bool required) {
    std::vector<uint8_t> raw = app::readFile(path, required);
    std::vector<T> v;
    if (raw.size() != expect * sizeof(T)) { if (required) { fprintf(stderr, "%s: unexpected size\n", path.c_str()); exit(2); } return v; }
    v.resize(expect);
    memcpy(v.data(), raw.data(), raw.size());
    return v;
}

// Compares two raw dumps and attributes every differing pixel to the entity under it and to its neighbourhood
// (a pixel next to an entity boundary is an edge pixel).
int cmdDiff(int argc, char** argv) {
    std::string a = app::argValue(argc, argv, "--a", ""), b = app::argValue(argc, argv, "--b", ""), png = app::argValue(argc, argv, "--png", "");
    uint32_t w = 0, h = 0;
    if (!parseSize(app::argValue(argc, argv, "--size", "1920x1080"), w, h)) return 2;
    const size_t n = size_t(w) * h;
    auto pa = readAll<uint8_t>(a + ".rgba8", n * 4, true), pb = readAll<uint8_t>(b + ".rgba8", n * 4, true);
    auto ea = readAll<uint32_t>(a + ".entity", n, true), eb = readAll<uint32_t>(b + ".entity", n, true);
    struct Bucket { uint64_t pixels = 0, differ = 0, over1 = 0, edgeDiffer = 0; int maxDiff = 0; };
    std::map<uint32_t, Bucket> byEntity;
    uint64_t differ = 0, over1 = 0, entityDiffer = 0, hist[6] = {};
    uint64_t interiorDiffer = 0, interiorOver1 = 0;
    int maxDiff = 0, interiorMax = 0;
    std::vector<uint8_t> heat(png.empty() ? 0 : n * 3, 0);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            size_t i = size_t(y) * w + x;
            int d = 0;
            for (int c = 0; c < 3; ++c) d = std::max(d, abs(int(pa[i * 4 + c]) - int(pb[i * 4 + c])));
            bool edge = false;
            for (int dy = -1; dy <= 1 && !edge; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int xx = int(x) + dx, yy = int(y) + dy;
                    if (xx < 0 || yy < 0 || xx >= int(w) || yy >= int(h)) continue;
                    if (ea[size_t(yy) * w + xx] != ea[i]) { edge = true; break; }
                }
            Bucket& bk = byEntity[ea[i]];
            bk.pixels++;
            if (ea[i] != eb[i]) entityDiffer++;
            if (d) {
                differ++;
                bk.differ++;
                bk.maxDiff = std::max(bk.maxDiff, d);
                maxDiff = std::max(maxDiff, d);
                hist[d == 1 ? 0 : d == 2 ? 1 : d <= 4 ? 2 : d <= 8 ? 3 : d <= 16 ? 4 : 5]++;
                if (d > 1) { over1++; bk.over1++; }
                if (edge) bk.edgeDiffer++;
                else { interiorDiffer++; interiorMax = std::max(interiorMax, d); if (d > 1) interiorOver1++; }
                if (!heat.empty()) { heat[i * 3] = uint8_t(std::min(255, 60 + d * 24)); heat[i * 3 + 1] = edge ? 0 : uint8_t(std::min(255, 60 + d * 24)); }
            }
        }
    printf("DIFF %s vs %s (%ux%u)\n", a.c_str(), b.c_str(), w, h);
    printf("  8-bit: differing=%" PRIu64 " (%.4f%%) over1=%" PRIu64 " max=%d | diff 1:%" PRIu64 " 2:%" PRIu64 " 3-4:%" PRIu64 " 5-8:%" PRIu64 " 9-16:%" PRIu64 " >16:%" PRIu64 "\n",
           differ, 100.0 * double(differ) / double(n), over1, maxDiff, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5]);
    printf("  away from entity boundaries: differing=%" PRIu64 " over1=%" PRIu64 " max=%d\n", interiorDiffer, interiorOver1, interiorMax);
    printf("  entity ids differing=%" PRIu64 "\n", entityDiffer);
    for (auto& [id, bk] : byEntity)
        if (bk.differ) printf("  entity %-3u pixels=%-8" PRIu64 " differing=%-7" PRIu64 " over1=%-6" PRIu64 " atBoundary=%-7" PRIu64 " max=%d\n", id, bk.pixels, bk.differ, bk.over1, bk.edgeDiffer, bk.maxDiff);
    for (const char* ext : {".ow", ".s"}) {
        auto fa = readAll<float>(a + ext, n * 4, false), fb = readAll<float>(b + ext, n * 4, false);
        if (fa.empty() || fb.empty()) continue;
        double mx = 0, sum = 0;
        uint64_t cnt = 0;
        for (size_t i = 0; i < n * 4; ++i) {
            double d = std::fabs(double(fa[i]) - double(fb[i]));
            if (d > 0) cnt++;
            mx = std::max(mx, d);
            sum += d;
        }
        printf("  float %s: differing values=%" PRIu64 " max abs=%.6g mean abs=%.3g\n", ext, cnt, mx, sum / double(n * 4));
    }
    if (!png.empty()) stbi_write_png(png.c_str(), int(w), int(h), 3, heat.data(), int(w) * 3);
    return 0;
}

// Runs S1's Tier-0 resolve over a captured strip buffer and compares colour and per-sample alpha with S1's
// expected output.
int cmdS1(int argc, char** argv) {
    std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    std::string variant = app::argValue(argc, argv, "--shaders", app::defaultVariant(backend).c_str());
    std::string capPath = app::argValue(argc, argv, "--capture", ""), expPath = app::argValue(argc, argv, "--expected", ""), expB4Path = app::argValue(argc, argv, "--expected-b4", "");
    std::string outPng = app::argValue(argc, argv, "--out", "");
    const int repeat = atoi(app::argValue(argc, argv, "--repeat", "5"));
    S1Capture cap;
    std::string err;
    if (!loadS1Capture(capPath, cap, &err)) { fprintf(stderr, "cannot load %s: %s\n", capPath.c_str(), err.c_str()); return 2; }
    rhi::DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    dopt.sync = parseSync(argc, argv);
    auto dev = app::createDevice(backend, dopt);
    app::ShaderLib lib(dev.get(), shaderDir, variant);
    S1Resolve res(dev.get(), &lib, &cap, 0);
    if (!res.ok() || dev->errorCount()) { fprintf(stderr, "S1 resolve setup failed (errors=%u)\n", dev->errorCount()); return 1; }
    const size_t n = size_t(cap.width) * cap.height;
    rhi::Buffer* read = dev->createBuffer({res.output()->desc.size, rhi::kBufReadback | rhi::kBufCopyDst, "s1 readback"});
    Spread gpu;
    for (int k = 0; k < repeat; ++k) {
        rhi::CommandEncoder* e = dev->beginCommands();
        e->writeTimestamp(0);
        res.encode(e);
        e->writeTimestamp(1);
        e->copyBufferToBuffer(res.output(), 0, read, 0, res.output()->desc.size);
        dev->wait(dev->submit(e));
        uint64_t ts[2] = {};
        if (dev->caps().timestamps && dev->readTimestamps(ts) && k > 0) gpu.add(double(ts[1] - ts[0]) * 1e-6);
    }
    std::vector<uint32_t> words(n * 2);
    memcpy(words.data(), dev->mapRead(read), n * 8);
    dev->unmap(read);
    auto expect = readAll<uint32_t>(expPath, n, true), expectB4 = readAll<uint32_t>(expB4Path, n, true);
    uint64_t differ[2] = {}, over1[2] = {}, nonzero = 0;
    int maxDiff[2] = {};
    std::vector<uint8_t> rgba(outPng.empty() ? 0 : n * 4);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t got[2] = {words[i * 2], words[i * 2 + 1]}, want[2] = {expect[i], expectB4[i]};
        if (got[0]) nonzero++;
        for (int w = 0; w < 2; ++w) {
            int d = 0;
            for (int c = 0; c < 4; ++c) d = std::max(d, abs(int((got[w] >> (8 * c)) & 255) - int((want[w] >> (8 * c)) & 255)));
            if (d) differ[w]++;
            if (d > 1) over1[w]++;
            maxDiff[w] = std::max(maxDiff[w], d);
        }
        if (!rgba.empty()) memcpy(&rgba[i * 4], &got[0], 4);
    }
    if (!outPng.empty()) stbi_write_png(outPng.c_str(), int(cap.width), int(cap.height), 4, rgba.data(), int(cap.width) * 4);
    const bool pass = over1[0] == 0 && over1[1] == 0 && dev->errorCount() == 0 && nonzero > 0;
    printf("S1 %s backend=%s shaders=%s %ux%u: colour differing=%llu over1=%llu max=%d | b4 differing=%llu over1=%llu max=%d | covered pixels=%llu | gpu ms mean=%.3f min=%.3f max=%.3f (n=%u) | errors=%u | %s\n",
           capPath.substr(capPath.find_last_of('/') + 1).c_str(), dev->caps().backend.c_str(), variant.c_str(), cap.width, cap.height, (unsigned long long)differ[0],
           (unsigned long long)over1[0], maxDiff[0], (unsigned long long)differ[1], (unsigned long long)over1[1], maxDiff[1], (unsigned long long)nonzero, gpu.mean(), gpu.n ? gpu.mn : 0.0,
           gpu.mx, gpu.n, dev->errorCount(), pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}

} // namespace

namespace s3 { int cmdDraws(int argc, char** argv); }   // renderer/draws_bench.cpp (draws workstream)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "render") return cmdRender(argc, argv);
    if (cmd == "fixtures") return cmdFixtures(argc, argv);
    if (cmd == "diff") return cmdDiff(argc, argv);
    if (cmd == "s1") return cmdS1(argc, argv);
    if (cmd == "draws") return s3::cmdDraws(argc, argv);
    fprintf(stderr, "usage: s3 render|fixtures|diff ... (see app/main.cpp)\n");
    return 2;
}
