// pgl-frames: spike B's frame harness (spikes/gpulayer/notes/harness.md). One binary runs a frame list through one of
// three paths, with every execution-model change a switch, so each is measured apart and in combination:
//   layer     today's 2D frame on the GPU layer (frame/frame2d.h): N worker threads each producing whole frames (display
//             list, strips on its own pool, pack, record), B frames per command list recorded phase by phase, one
//             submitting thread, completion by serial or a wait per list
//   prod      the production reference (frame/prod2d.h): GpuResolve and production's composite on palladion::rhi, one
//             recording thread, frames in flight, each frame finished and read back as today
//   renderer  FrameRenderer itself (packages only): render() then read(), as a render job does
// Output: one JSON line per run; with --hashes FILE, BLAKE3 of each frame's tight bytes (RGBA8 rows, or NV12).
// Nothing printed names an input path (the repository is public): inputs are named by their file stem.
#include <blake3.h>
#include <flatbuffers/flatbuffers.h>
#include <sys/resource.h>
#include <time.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "common/sync.h"
#include "frame2d.h"
#include "palladion/gpu/gpu.h"
#include "palladion/ir/schema.h"
#include "palladion/perf/pdl.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/render/frame/frame.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/render/tier1/tier1.h"
#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"
#include "prod2d.h"
#ifdef PGL_HAVE_C0PLUS
#include "tier0n/cpu/fast.h"
#endif

using namespace palladion;
namespace fs = std::filesystem;
namespace t0 = palladion::render::tier0;
namespace S = palladion::schema;
namespace gpu = palladion::gpu;

namespace {

const char* kUsage = R"(usage: pgl-frames (--pdl FILE [--scale S] | --package FILE [--size WxH]) [options]
paths:   --path layer|prod|renderer        (default layer; renderer: packages only)
frames:  --frames LIST (a,b-c; default all) --repeat R --count N (the list cycled to N frames) --shuffle SEED
device:  --backend metal|vulkan --validation --sync derived|oracle|drop-pass|drop-join|retire-reads
         --allow-hang (Metal: run drop-pass or drop-join, which can hang the GPU)
layer:   --threads N (workers; 0: one per core) --pool P (strip threads per worker; 0: cores / workers)
         --pack B (frames per list) --depth D (lists in flight per worker; slots per worker = B x D)
         --lists-per-submit L (0: all waiting) --serialize --wait frame|none
         --deliverers N (--wait none: threads that wait for submissions and deliver their frames; default 1)
         --upload direct|copy --binding root|groups --fused --target texture|buffer|buffer-readback
         --output rgba8|nv12 --nv12-table --package-paint form=F every=K --no-contract
         --ring-mb M (Stream ring per worker; default 64) --mem-gb G (slot budget; default 8)
         --builder prod|fast (the strip builder: production's StripBuilder, or spike A's C0+ FastBuilder when built in)
prod:    --depth D (frames in flight; default 3) --pool P
all:     --delivery none|copy|hash (default hash) --hashes FILE --dump DIR (each frame's tight bytes, DIR/<frame>.raw)
         --wide W (wide tile width; default 64)
         --pipeline-times (layer: time each kernel's pipeline creation, then exit)
         --reuse-stats (print each frame's geometry key stats: no device)
         --builder-check (every frame's strips from production's builder and C0+'s, compared: no device)
)";

double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double threadCpuMs() {
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return double(ts.tv_sec) * 1e3 + double(ts.tv_nsec) * 1e-6;
}
double processCpuMs() {
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
    return double(r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + double(r.ru_utime.tv_usec + r.ru_stime.tv_usec) * 1e-3;
}
std::string fmt(double v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}
std::string loadAverage() {
    double l[3] = {0, 0, 0};
    if (getloadavg(l, 3) != 3) return "null";
    return "[" + fmt(l[0]) + ", " + fmt(l[1]) + ", " + fmt(l[2]) + "]";
}
std::string jsonStr(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (uint8_t(c) < 0x20) continue;
        o += c;
    }
    return o + "\"";
}
std::vector<std::string> split(const std::string& s, char sep = ',') {
    std::vector<std::string> out;
    size_t a = 0;
    while (a <= s.size()) {
        size_t b = s.find(sep, a);
        if (b == std::string::npos) b = s.size();
        if (b > a) out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Arguments
// ---------------------------------------------------------------------------------------------------------------------

struct Args {
    std::string path = "layer", pdl, package, frames, backend, sync = "derived", wait = "none", delivery = "hash", hashes, dump, label;
    float scale = 1;
    uint32_t width = 0, height = 0;
    std::string builder = "prod";
    int repeat = 1, threads = 1, pool = 0, pack = 1, depth = 2, listsPerSubmit = 0, wide = 64, count = 0, deliverers = 1;
    uint64_t shuffle = 0;
    bool shuffled = false, validation = false, serialize = false, pipelineTimes = false, reuseStats = false, allowHang = false,
         builderCheck = false;
    double memGb = 8, ringMb = 64;
    pgl::Frame2DOptions opt;
    bool depthSet = false;
};

Args parse(int argc, char** argv) {
    Args a;
    std::vector<std::string> v(argv + 1, argv + argc);
    for (size_t i = 0; i < v.size(); ++i) {
        const std::string& s = v[i];
        auto next = [&]() -> const std::string& {
            if (i + 1 >= v.size()) throw std::runtime_error(s + " needs a value");
            return v[++i];
        };
        if (s == "--path") a.path = next();
        else if (s == "--pdl") a.pdl = next();
        else if (s == "--package") a.package = next();
        else if (s == "--scale") a.scale = std::stof(next());
        else if (s == "--size") {
            const std::string& z = next();
            const size_t x = z.find('x');
            if (x == std::string::npos) throw std::runtime_error("--size is WxH");
            a.width = uint32_t(std::stoul(z.substr(0, x)));
            a.height = uint32_t(std::stoul(z.substr(x + 1)));
        } else if (s == "--frames") a.frames = next();
        else if (s == "--repeat") a.repeat = std::max(1, std::stoi(next()));
        else if (s == "--count") a.count = std::max(0, std::stoi(next()));
        else if (s == "--builder") a.builder = next();
        else if (s == "--deliverers") a.deliverers = std::max(1, std::stoi(next()));
        else if (s == "--shuffle") {
            a.shuffle = std::stoull(next());
            a.shuffled = true;
        } else if (s == "--backend") a.backend = next();
        else if (s == "--validation") a.validation = true;
        else if (s == "--allow-hang") a.allowHang = true;
        else if (s == "--sync") a.sync = next();
        else if (s == "--threads") a.threads = std::stoi(next());
        else if (s == "--pool") a.pool = std::stoi(next());
        else if (s == "--pack") a.pack = std::max(1, std::stoi(next()));
        else if (s == "--depth") {
            a.depth = std::max(1, std::stoi(next()));
            a.depthSet = true;
        } else if (s == "--lists-per-submit") a.listsPerSubmit = std::stoi(next());
        else if (s == "--serialize") a.serialize = true;
        else if (s == "--wait") a.wait = next();
        else if (s == "--upload") {
            const std::string& u = next();
            if (u != "direct" && u != "copy") throw std::runtime_error("--upload direct|copy");
            a.opt.upload = u == "direct" ? pgl::Upload::Direct : pgl::Upload::Copy;
        } else if (s == "--binding") {
            const std::string& b = next();
            if (b != "root" && b != "groups") throw std::runtime_error("--binding root|groups");
            a.opt.binding = b == "root" ? pgl::Binding::Root : pgl::Binding::Groups;
        } else if (s == "--fused") a.opt.fused = true;
        else if (s == "--target") {
            const std::string& t = next();
            if (t == "texture") a.opt.target = pgl::Target::Texture;
            else if (t == "buffer") a.opt.target = pgl::Target::Buffer;
            else if (t == "buffer-readback") a.opt.target = pgl::Target::BufferReadback;
            else throw std::runtime_error("--target texture|buffer|buffer-readback");
        } else if (s == "--output") {
            const std::string& o = next();
            if (o != "rgba8" && o != "nv12") throw std::runtime_error("--output rgba8|nv12");
            a.opt.output = o == "rgba8" ? pgl::Output::Rgba8 : pgl::Output::Nv12;
        } else if (s == "--nv12-table") a.opt.nv12Table = true;
        else if (s == "--package-paint") {
            // form=F every=K, as separate words or one word joined by a comma
            bool any = false;
            while (i + 1 < v.size() && v[i + 1].find('=') != std::string::npos && v[i + 1].rfind("--", 0) != 0) {
                for (const std::string& kv : split(v[++i])) {
                    const size_t e = kv.find('=');
                    const std::string k = kv.substr(0, e), val = kv.substr(e + 1);
                    if (k == "form") a.opt.paintForm = std::stoi(val);
                    else if (k == "every") a.opt.paintEvery = uint32_t(std::stoul(val));
                    else throw std::runtime_error("--package-paint form=F every=K");
                    any = true;
                }
            }
            if (!any) throw std::runtime_error("--package-paint form=F every=K");
        } else if (s == "--no-contract") a.opt.noContract = true;
        else if (s == "--delivery") a.delivery = next();
        else if (s == "--hashes") a.hashes = next();
        else if (s == "--dump") a.dump = next();
        else if (s == "--label") a.label = next();
        else if (s == "--wide") a.wide = std::stoi(next());
        else if (s == "--mem-gb") a.memGb = std::stod(next());
        else if (s == "--ring-mb") a.ringMb = std::stod(next());
        else if (s == "--pipeline-times") a.pipelineTimes = true;
        else if (s == "--reuse-stats") a.reuseStats = true;
        else if (s == "--builder-check") a.builderCheck = true;
        else if (s == "-h" || s == "--help") {
            std::fputs(kUsage, stdout);
            std::exit(0);
        } else throw std::runtime_error("unknown option " + s);
    }
    if (!a.pipelineTimes && a.pdl.empty() == a.package.empty()) throw std::runtime_error("give one of --pdl and --package");
    if (a.path != "layer" && a.path != "prod" && a.path != "renderer") throw std::runtime_error("--path layer|prod|renderer");
    if (a.path == "renderer" && a.package.empty()) throw std::runtime_error("--path renderer renders packages only");
    if (a.wait != "frame" && a.wait != "none") throw std::runtime_error("--wait frame|none");
    if (a.delivery != "none" && a.delivery != "copy" && a.delivery != "hash") throw std::runtime_error("--delivery none|copy|hash");
    if (!a.hashes.empty() && a.delivery != "hash") throw std::runtime_error("--hashes needs --delivery hash");
    if (a.path == "prod" && !a.depthSet) a.depth = 3;
    if (a.builder != "prod" && a.builder != "fast") throw std::runtime_error("--builder prod|fast");
    if (a.builder == "fast" && a.path != "layer") throw std::runtime_error("--builder fast: the layer path only (prod and renderer are production)");
#ifndef PGL_HAVE_C0PLUS
    if (a.builder == "fast") throw std::runtime_error("--builder fast: this build has no C0+ builder (spikes/tier0n/cpu)");
#endif
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    if (a.threads <= 0) a.threads = int(hw);
    if (a.pool <= 0) a.pool = std::max(1, int(hw) / (a.path == "layer" ? a.threads : 1));
    return a;
}

gpu::SyncMode syncMode(const std::string& s) {
    if (s == "derived") return gpu::SyncMode::Derived;
    if (s == "oracle") return gpu::SyncMode::Oracle;
    if (s == "drop-pass") return gpu::SyncMode::DropPassBarriers;
    if (s == "drop-join") return gpu::SyncMode::DropListJoins;
    if (s == "retire-reads") return gpu::SyncMode::RetireWritesForReads;
    throw std::runtime_error("--sync derived|oracle|drop-pass|drop-join|retire-reads");
}

bool metalDefault() {
#ifdef __APPLE__
    return true;
#else
    return false;
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
// Inputs: W-math (a PDL) or a built package
// ---------------------------------------------------------------------------------------------------------------------

std::vector<uint8_t> readFile(const std::string& path, const char* what) {
    std::error_code ec;
    std::FILE* fp = fs::is_regular_file(path, ec) && !ec ? std::fopen(path.c_str(), "rb") : nullptr;
    if (!fp) throw std::runtime_error(std::string(what) + " is not a readable file");
    std::vector<uint8_t> bytes;
    uint8_t tmp[1 << 16];
    for (size_t k; (k = std::fread(tmp, 1, sizeof tmp, fp)) > 0;) bytes.insert(bytes.end(), tmp, tmp + k);
    const bool bad = std::ferror(fp);
    std::fclose(fp);
    if (bad) throw std::runtime_error(std::string(what) + " cannot be read");
    return bytes;
}

// The background as a 3D view holds it (Tier1Pass::background_linear: dec(code) display-linear, rounded to a half),
// from sRGB-encoded floats, through production's own function on a ViewSection.
std::array<float, 3> backgroundLinear(float r, float g, float b) {
    flatbuffers::FlatBufferBuilder fbb;
    const S::Vec3f bg(r, g, b);
    S::ViewSectionBuilder vb(fbb);
    vb.add_background(&bg);
    fbb.Finish(vb.Finish());
    return render::tier1::Tier1Pass::background_linear(*flatbuffers::GetRoot<S::ViewSection>(fbb.GetBufferPointer()));
}

struct Input {
    std::string name;
    bool package = false;
    perf::pdl::File pdl;
    float scale = 1;
    std::unique_ptr<render::delegate::PackageFrames> pkg;
    uint32_t W = 0, H = 0;
    std::array<float, 3> pdlBackground{};
    uint32_t viewId = 0;
    t0::Mode mode = t0::Mode::Hybrid64;
    std::vector<uint32_t> frames;  // the 2D frames asked for (a package's frames with Tier-1 content are left out)
    uint64_t tier1Frames = 0, multiStepFrames = 0;
    double setupMs = 0;
};

std::vector<uint32_t> parseFrames(const std::string& s, uint32_t count) {
    std::vector<uint32_t> out;
    if (s.empty()) {
        for (uint32_t f = 0; f < count; ++f) out.push_back(f);
        return out;
    }
    for (const auto& part : split(s)) {
        const size_t dash = part.find('-');
        const uint32_t a = uint32_t(std::stoul(part.substr(0, dash)));
        const uint32_t b = dash == std::string::npos ? a : uint32_t(std::stoul(part.substr(dash + 1)));
        for (uint32_t f = a; f <= b; ++f) {
            if (f >= count) throw std::runtime_error("no frame " + std::to_string(f));
            out.push_back(f);
        }
    }
    return out;
}

void loadInput(const Args& a, Input& in) {
    const double t0 = nowMs();
    // The preview preset's settings: the Tier-0 mode and the view transform FrameRenderer would read.
    const std::optional<S::PresetT> preset = rhi::builtinPreset("preview", render::delegate::registry());
    if (!preset || !preset->settings) throw std::runtime_error("no preview preset");
    const S::PresetSettingsT& st = *preset->settings;
    in.mode = st.tier0_mode == S::Tier0Mode::Mask64 ? t0::Mode::Mask64
            : st.tier0_mode == S::Tier0Mode::Analytic ? t0::Mode::Analytic : t0::Mode::Hybrid64;
    if (const render::frame::ViewTransformEntry* v = render::frame::find_view_transform(st.view_transform)) in.viewId = v->shader_id;
    if (!a.pdl.empty()) {
        in.name = fs::path(a.pdl).stem().string();
        const std::vector<uint8_t> bytes = readFile(a.pdl, "the PDL input");
        in.pdl = perf::pdl::parse(bytes);
        in.scale = a.scale;
        in.W = uint32_t(perf::pdl::frame_width(in.pdl, a.scale));
        in.H = uint32_t(perf::pdl::frame_height(in.pdl, a.scale));
        const std::array<float, 4> bg = perf::pdl::background(in.pdl);
        in.pdlBackground = backgroundLinear(bg[0], bg[1], bg[2]);
        in.frames = parseFrames(a.frames, in.pdl.frame_count);
    } else {
        in.package = true;
        // A package named scene.pldn (a scene script's output) is named by its directory: the scene's name.
        const fs::path pp(a.package);
        in.name = pp.stem() == "scene" && pp.has_parent_path() ? pp.parent_path().filename().string() : pp.stem().string();
        ir::Diagnostics d;
        in.pkg = render::delegate::PackageFrames::open(readFile(a.package, "the package input"), d);
        if (!in.pkg) throw std::runtime_error("the package did not open");
        in.W = a.width ? a.width : st.output_width;
        in.H = a.height ? a.height : st.output_height;
        // Only frames without Tier-1 content (and of one overlay step) are this harness's; the others are counted.
        for (uint32_t f : parseFrames(a.frames, uint32_t(in.pkg->frame_count()))) {
            ir::Diagnostics dd;
            auto snap = in.pkg->snapshot(f, 1, dd);
            if (!snap) throw std::runtime_error("frame " + std::to_string(f) + " has no snapshot");
            const S::FrameSnapshot& s = *flatbuffers::GetRoot<S::FrameSnapshot>(snap->data());
            if (render::tier1::Tier1Pass::has_content(s)) {
                ++in.tier1Frames;
                continue;
            }
            in.frames.push_back(f);
        }
    }
    in.setupMs = nowMs() - t0;
}

// One worker's evaluation: a frame's display list and background.
struct Evaluator {
    const Input& in;
    t0::OverlayLists lists;
    t0::DisplayList dl;
    explicit Evaluator(const Input& i) : in(i) {}
    const t0::DisplayList& eval(uint32_t frame, std::array<float, 3>& bg) {
        if (!in.package) {
            dl = perf::pdl::frame(in.pdl, frame, in.scale);
            bg = in.pdlBackground;
            return dl;
        }
        ir::Diagnostics d;
        auto snap = in.pkg->snapshot(frame, 1, d);
        if (!snap) throw std::runtime_error("frame " + std::to_string(frame) + " has no snapshot");
        const S::FrameSnapshot& s = *flatbuffers::GetRoot<S::FrameSnapshot>(snap->data());
        const t0::PathResource paths = [&](const S::Hash256& h) -> std::span<const uint8_t> {
            ir::Hash k;
            std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
            return in.pkg->resource(k);
        };
        t0::overlay_lists(s, int(in.W), int(in.H), paths, t0::kFlattenTolerance, lists);
        if (lists.steps.size() != 1) throw std::runtime_error("frame " + std::to_string(frame) + ": an overlay of more than one step");
        bg = render::tier1::Tier1Pass::background_linear(*s.view());
        return lists.steps[0];
    }
};

// ---------------------------------------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------------------------------------

struct Stages {
    double eval = 0, strips = 0, pack = 0, record = 0, submit = 0, delivery = 0, wait = 0;
    double waitWall = 0;  // wall-clock time the producing (or delivering) threads spent blocked on the GPU
    double stripsWall = 0;  // wall-clock time of the strip builds (with a pool, the build's latency)
    void add(const Stages& o) {
        eval += o.eval, strips += o.strips, pack += o.pack, record += o.record, submit += o.submit, delivery += o.delivery,
            wait += o.wait, waitWall += o.waitWall, stripsWall += o.stripsWall;
    }
};

std::string blake3Hex(const uint8_t* rows, uint32_t rowBytes, uint32_t pitch, uint32_t count) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    for (uint32_t y = 0; y < count; ++y) blake3_hasher_update(&h, rows + size_t(y) * pitch, rowBytes);
    uint8_t out[32];
    blake3_hasher_finalize(&h, out, 32);
    std::string s;
    char c[3];
    for (uint8_t x : out) {
        std::snprintf(c, sizeof c, "%02x", x);
        s += c;
    }
    return s;
}

struct Results {
    std::vector<uint32_t> order;       // the frame list, as run
    std::vector<std::string> hashes;   // by position in `order`
    uint64_t emptyOverlay = 0, errors = 0;
    Stages stages;
    double wallMs = 0, processCpuMs = 0;
    std::vector<std::pair<uint64_t, uint64_t>> gpuIntervals;
    std::vector<double> doneAt;        // by position in `order`: when the frame was delivered (steady_clock ms)
    uint64_t submissions = 0;
    std::string extra;  // path-specific JSON fields, each ", \"k\": v"
};

// Delivers one frame's bytes: copy out (what a render job's consumer pays) or hash (identity).
void deliver(const Args& a, uint32_t frame, const uint8_t* bytes, uint32_t rowBytes, uint32_t pitch, uint32_t rows,
             std::vector<uint8_t>& out, std::string& hash) {
    if (!a.dump.empty()) {  // identity.py's first differing pixel: the frame's tight bytes
        std::FILE* f = std::fopen((fs::path(a.dump) / (std::to_string(frame) + ".raw")).c_str(), "wb");
        if (f) {
            for (uint32_t y = 0; y < rows; ++y) std::fwrite(bytes + size_t(y) * pitch, 1, rowBytes, f);
            std::fclose(f);
        }
    }
    if (a.delivery == "copy") {
        out.resize(size_t(rowBytes) * rows);
        if (pitch == rowBytes) std::memcpy(out.data(), bytes, out.size());
        else
            for (uint32_t y = 0; y < rows; ++y) std::memcpy(&out[size_t(y) * rowBytes], bytes + size_t(y) * pitch, rowBytes);
    } else if (a.delivery == "hash") {
        hash = blake3Hex(bytes, rowBytes, pitch, rows);
    }
}

double gpuSumMs(const std::vector<std::pair<uint64_t, uint64_t>>& v) {
    double s = 0;
    for (auto [a, b] : v) s += double(b - a);
    return s * 1e-6;
}

double gpuBusyMs(std::vector<std::pair<uint64_t, uint64_t>> v) {
    std::sort(v.begin(), v.end());
    double total = 0;
    uint64_t s = 0, e = 0;
    bool open = false;
    for (auto [a, b] : v) {
        if (!open || a > e) {
            if (open) total += double(e - s);
            s = a, e = b, open = true;
        } else {
            e = std::max(e, b);
        }
    }
    if (open) total += double(e - s);
    return total * 1e-6;
}

// ---------------------------------------------------------------------------------------------------------------------
// The layer path
// ---------------------------------------------------------------------------------------------------------------------

struct LayerRun;

struct Worker {
    LayerRun& run;
    int id;
    std::unique_ptr<gpu::Recorder> rec;
    gpu::Arena* ringArena = nullptr;
    std::unique_ptr<pgl::TicketRing> ring;
    t0::ThreadPool pool;
    t0::StripBuilder builder;
#ifdef PGL_HAVE_C0PLUS
    std::unique_ptr<tier0n::cpu::FastBuilder> fast;  // --builder fast: its own pool of `poolThreads`
#endif
    t0::StripBuffer sb;
    Evaluator ev;
    std::vector<std::unique_ptr<pgl::Slot>> slots;
    std::vector<pgl::FrameJob> jobs;  // one per slot
    std::mutex m;
    std::condition_variable cv;
    std::vector<int> free;
    std::vector<uint32_t> host;
    std::vector<t0::Paint> hostPaints;
    Stages st;
    std::vector<uint8_t> copyOut;
    uint64_t listCount = 0;
    Worker(LayerRun& r, int i, int poolThreads, bool fastBuilder, const Input& in)
        : run(r), id(i), pool(fastBuilder ? 1 : poolThreads), builder(pool), ev(in) {
#ifdef PGL_HAVE_C0PLUS
        if (fastBuilder) fast = std::make_unique<tier0n::cpu::FastBuilder>(poolThreads);
#endif
    }
    void build(const t0::DisplayList& dl, const t0::Config& cfg) {
#ifdef PGL_HAVE_C0PLUS
        if (fast) {
            fast->build(dl, cfg, sb);
            return;
        }
#endif
        builder.build(dl, cfg, sb);
    }
    int takeSlot() {
        std::unique_lock<std::mutex> l(m);
        cv.wait(l, [&] { return !free.empty(); });
        const int s = free.back();
        free.pop_back();
        return s;
    }
    void giveSlot(int s) {
        std::lock_guard<std::mutex> g(m);
        free.push_back(s);
        cv.notify_one();
    }
    void loop();
};

struct Batch {
    Worker* worker = nullptr;
    gpu::CommandList* list = nullptr;
    std::shared_ptr<pgl::Ticket> ticket;
    std::vector<int> slots;
};

struct LayerRun {
    const Args& a;
    const Input& in;
    gpu::Device& dev;
    pgl::Frame2D& f2d;
    Results& res;
    t0::Config cfg;
    std::vector<uint32_t> order;
    std::atomic<size_t> next{0};
    gpu::Region* token = nullptr;  // --serialize
    std::atomic<uint32_t> touchValue{1};
    // submission queue
    std::mutex qm;
    std::condition_variable qcv;
    std::deque<Batch> queue;
    int producersLeft = 0;
    // delivery queue (--wait none)
    std::mutex dm;
    std::condition_variable dcv;
    std::deque<std::pair<gpu::SubmitSerial, std::vector<Batch>>> deliveries;
    bool submitterDone = false;
    std::mutex rm;  // results
    std::vector<gpu::SubmitSerial> serials;
    std::atomic<uint64_t> errors{0}, emptyOverlay{0};
    Stages submitStages;
    std::vector<Stages> deliveryStages;  // one per deliverer
    // Frames in flight: recorded and handed to the submitter, not yet delivered (their slot and ring bytes held).
    std::mutex fm;
    int inFlight = 0, inFlightPeak = 0;
    double flightLast = 0, flightArea = 0;
    void flight(int d) {
        std::lock_guard<std::mutex> g(fm);
        const double t = nowMs();
        if (flightLast > 0) flightArea += double(inFlight) * (t - flightLast);
        flightLast = t;
        inFlight += d;
        inFlightPeak = std::max(inFlightPeak, inFlight);
    }

    LayerRun(const Args& args, const Input& input, gpu::Device& d, pgl::Frame2D& f, Results& r)
        : a(args), in(input), dev(d), f2d(f), res(r) {}

    void deliverBatch(Worker& w, const Batch& b, gpu::SubmitSerial serial, Stages& st, std::vector<uint8_t>& out) {
        const double c0 = threadCpuMs();
        for (int si : b.slots) {
            pgl::FrameJob& j = w.jobs[size_t(si)];
            pgl::Slot& s = *j.slot;
            s.used(serial);
            std::string h;
            if (f2d.options().output == pgl::Output::Nv12)
                deliver(a, order[j.index], s.bytes(), f2d.width(), f2d.width(), f2d.height() * 3 / 2, out, h);
            else
                deliver(a, order[j.index], s.bytes(), f2d.width() * 4, s.pitch(), f2d.height(), out, h);
            if (!h.empty()) res.hashes[j.index] = h;
            res.doneAt[j.index] = nowMs();
            w.giveSlot(si);
            flight(-1);
        }
        st.delivery += threadCpuMs() - c0;
    }
    void waitSerial(gpu::SubmitSerial s) {
        try {
            dev.wait(s);
        } catch (const gpu::SubmissionFailed&) {
            errors.fetch_add(1);
        }
    }

    void submitter() {
        for (;;) {
            std::vector<Batch> take;
            {
                std::unique_lock<std::mutex> l(qm);
                qcv.wait(l, [&] { return !queue.empty() || producersLeft == 0; });
                if (queue.empty()) break;
                const size_t n = a.listsPerSubmit > 0 ? std::min(queue.size(), size_t(a.listsPerSubmit)) : queue.size();
                for (size_t i = 0; i < n; ++i) {
                    take.push_back(std::move(queue.front()));
                    queue.pop_front();
                }
            }
            std::vector<gpu::CommandList*> lists;
            for (Batch& b : take) lists.push_back(b.list);
            const double c0 = threadCpuMs();
            const gpu::SubmitSerial s = dev.submit(lists);
            submitStages.submit += threadCpuMs() - c0;
            for (Batch& b : take) b.ticket->set(s);
            {
                std::lock_guard<std::mutex> g(rm);
                serials.push_back(s);
            }
            if (a.wait == "none") {
                std::lock_guard<std::mutex> g(dm);
                deliveries.emplace_back(s, std::move(take));
                dcv.notify_one();
            }
        }
        std::lock_guard<std::mutex> g(dm);
        submitterDone = true;
        dcv.notify_all();
    }

    void deliverer(Stages& st) {
        std::vector<uint8_t> out;
        for (;;) {
            std::pair<gpu::SubmitSerial, std::vector<Batch>> d;
            {
                std::unique_lock<std::mutex> l(dm);
                dcv.wait(l, [&] { return !deliveries.empty() || submitterDone; });
                if (deliveries.empty()) break;
                d = std::move(deliveries.front());
                deliveries.pop_front();
            }
            const double w0 = threadCpuMs(), ww0 = nowMs();
            waitSerial(d.first);
            st.wait += threadCpuMs() - w0;
            st.waitWall += nowMs() - ww0;
            for (const Batch& b : d.second) deliverBatch(*b.worker, b, d.first, st, out);
        }
    }
};

void Worker::loop() {
    LayerRun& R = run;
    const bool serialize = R.a.serialize;
    for (;;) {
        std::vector<size_t> idx;
        for (int b = 0; b < R.a.pack; ++b) {
            const size_t i = R.next.fetch_add(1);
            if (i >= R.order.size()) break;
            idx.push_back(i);
        }
        if (idx.empty()) break;
        Batch batch;
        batch.worker = this;
        std::vector<pgl::FrameJob*> js;
        for (size_t i : idx) {
            const int si = takeSlot();
            pgl::FrameJob& j = jobs[size_t(si)];
            j.slot = slots[size_t(si)].get();
            j.index = uint32_t(i);
            j.slot->acquire();
            std::array<float, 3> bg{};
            double c0 = threadCpuMs();
            const t0::DisplayList& dl = ev.eval(R.order[i], bg);
            double c1 = threadCpuMs();
            st.eval += c1 - c0;
            const double b0 = nowMs();
            build(dl, R.cfg);
            st.stripsWall += nowMs() - b0;
            double c2 = threadCpuMs();
            st.strips += c2 - c1;
            R.f2d.pack(sb, bg, R.in.viewId, *ring, host, hostPaints, j);
            st.pack += threadCpuMs() - c2;
            if (!j.drawn) R.emptyOverlay.fetch_add(1);
            batch.slots.push_back(si);
            js.push_back(&j);
        }
        const double r0 = threadCpuMs();
        gpu::CommandList* l = rec->begin("frames");
        std::vector<gpu::Use> extra;
        if (serialize) extra.push_back({R.token, nullptr, gpu::Access::Read, gpu::kStageCompute});
        R.f2d.record(*l, js, extra);
        if (serialize) {
            std::vector<gpu::Use> uses = {{R.token, nullptr, gpu::Access::Write, gpu::kStageCompute}};
            for (const pgl::FrameJob* j : js) R.f2d.written(*j, uses);
            R.f2d.recordTouch(*l, uses, R.touchValue.fetch_add(1));
        }
        l->end();
        batch.list = l;
        batch.ticket = std::make_shared<pgl::Ticket>();
        ring->close(batch.ticket);
        st.record += threadCpuMs() - r0;
        ++listCount;
        auto ticket = batch.ticket;
        Batch mine = batch;  // for --wait frame (the queue takes the original)
        R.flight(int(js.size()));
        {
            std::lock_guard<std::mutex> g(R.qm);
            R.queue.push_back(std::move(batch));
            R.qcv.notify_one();
        }
        if (R.a.wait == "frame") {
            const double w0 = threadCpuMs(), ww0 = nowMs();
            const gpu::SubmitSerial s = ticket->get();
            R.waitSerial(s);
            st.wait += threadCpuMs() - w0;
            st.waitWall += nowMs() - ww0;
            R.deliverBatch(*this, mine, s, st, copyOut);
        } else {
            // The slots learn their serial when the delivery thread hands them back; acquire() then settles nothing.
        }
    }
    std::lock_guard<std::mutex> g(R.qm);
    --R.producersLeft;
    R.qcv.notify_all();
}

// The device's last error message (a failed allocation names itself there; the run's own message adds it).
std::mutex gLastErrorM;
std::string gLastError;
std::string lastDeviceError() {
    std::lock_guard<std::mutex> g(gLastErrorM);
    return gLastError.empty() ? "no device message" : gLastError;
}

std::unique_ptr<gpu::Device> makeLayerDevice(const Args& a, std::atomic<uint64_t>& errors) {
    gpu::DeviceOptions o;
    o.validation = a.validation;
    o.sync = syncMode(a.sync);
    const bool verbose = std::getenv("PGL_VERBOSE") && std::string(std::getenv("PGL_VERBOSE")) == "1";
    o.onError = [&errors, verbose](const char* m) {
        errors.fetch_add(1);
        {
            std::lock_guard<std::mutex> g(gLastErrorM);
            gLastError = m;
        }
        if (verbose) std::fprintf(stderr, "gpu: %s\n", m);
    };
    const bool metal = a.backend.empty() ? metalDefault() : a.backend == "metal";
    if (!a.backend.empty() && a.backend != "metal" && a.backend != "vulkan") throw std::runtime_error("--backend metal|vulkan");
    // On Metal a dropped barrier hung the GPU (the mini, 2026-12-11: notes/harness.md), not wrong pixels.
    if (metal && (o.sync == gpu::SyncMode::DropPassBarriers || o.sync == gpu::SyncMode::DropListJoins) && !a.allowHang)
        throw std::runtime_error("--sync " + a.sync + " on Metal can hang the GPU (notes/harness.md); give --allow-hang to run it");
    auto dev = gpu::createDevice(metal ? gpu::Backend::Metal : gpu::Backend::Vulkan, o);
    if (!dev) throw std::runtime_error("no device");
    return dev;
}

// Where the backend put Stream memory (its probe's manifest), e.g. the Vulkan type and why.
std::string streamPlacement(gpu::Device& dev) {
    for (const auto& [k, v] : dev.caps().manifest)
        if (k == "memory.stream") return v;
    return "not stated by the backend";
}

std::string syncJson(const gpu::SyncCounters& s) {
    return "{\"passes\": " + std::to_string(s.passes) + ", \"pass_barriers\": " + std::to_string(s.passBarriers) +
           ", \"joins\": " + std::to_string(s.joins) + ", \"lists\": " + std::to_string(s.lists) +
           ", \"submissions\": " + std::to_string(s.submissions) + ", \"host_barriers\": " + std::to_string(s.hostBarriers) + "}";
}

void runLayer(const Args& a, const Input& in, Results& res, std::string& deviceJson) {
    if (std::string why = pgl::unsupported(a.opt); !why.empty()) throw std::invalid_argument(why);
    std::atomic<uint64_t> devErrors{0};
    auto dev = makeLayerDevice(a, devErrors);
    pgl::Frame2D f2d(*dev, in.W, in.H, a.opt);
    const uint64_t slotsPerWorker = uint64_t(a.pack) * uint64_t(a.depth);
    const double gb = double(f2d.slotBytes()) * double(slotsPerWorker) * a.threads / double(1ull << 30) +
                      a.ringMb * a.threads / 1024.0;
    if (gb > a.memGb)
        throw std::runtime_error("the run needs about " + fmt(gb) + " GB of frame memory (" + std::to_string(a.threads) +
                                 " workers x " + std::to_string(slotsPerWorker) + " slots); raise --mem-gb or lower it");
    LayerRun R(a, in, *dev, f2d, res);
    R.order = res.order;
    R.cfg.mode = in.mode;
    R.cfg.wide_w = a.wide;
    gpu::Arena* tokenArena = nullptr;
    if (a.serialize) {
        tokenArena = dev->createArena({256, gpu::Memory::Scratch, "serialize.token"});
        R.token = tokenArena ? dev->createRegion(tokenArena, 0, 256, "serialize.token") : nullptr;
        if (!R.token) throw std::runtime_error("the --serialize token");
    }
    std::vector<std::unique_ptr<Worker>> workers;
    for (int w = 0; w < a.threads; ++w) {
        auto wk = std::make_unique<Worker>(R, w, a.pool, a.builder == "fast", in);
        wk->rec = dev->createRecorder();
        wk->ringArena = dev->createArena({uint64_t(a.ringMb * 1024 * 1024), gpu::Memory::Stream, "worker.ring"});
        // No fallback: a ring that does not fit stops the run, saying so (another memory would change what it measures).
        if (!wk->ringArena || !wk->ringArena->cpu)
            throw std::runtime_error("the Stream rings do not fit: worker " + std::to_string(w) + " of " +
                                     std::to_string(a.threads) + " could not get its " + fmt(a.ringMb) + " MB ring (" +
                                     fmt(a.ringMb * a.threads / 1024.0) + " GB of rings in all; Stream memory: " +
                                     streamPlacement(*dev) + "; device: " + lastDeviceError() + ")");
        wk->ring = std::make_unique<pgl::TicketRing>(*dev, wk->ringArena);
        for (uint64_t s = 0; s < slotsPerWorker; ++s) {
            wk->slots.push_back(f2d.makeSlot());
            if (!wk->slots.back()->complete())
                throw std::runtime_error("the frame slots do not fit: worker " + std::to_string(w) + " of " +
                                         std::to_string(a.threads) + ", slot " + std::to_string(s) + " of " +
                                         std::to_string(slotsPerWorker) + " (" + fmt(gb) +
                                         " GB of slots and rings in all; device: " + lastDeviceError() + ")");
            wk->free.push_back(int(slotsPerWorker - 1 - s));
        }
        wk->jobs.resize(slotsPerWorker);
        workers.push_back(std::move(wk));
    }
    R.producersLeft = a.threads;
    const gpu::SyncCounters sync0 = dev->syncCounters();
    gpu::detail::ShapeMemo& memo = gpu::detail::defaultMemo(syncMode(a.sync));
    const uint64_t hits0 = memo.hits(), misses0 = memo.misses();

    // A thread that throws stops the run (its peers may be waiting on it): the message, then exit status 2.
    auto guarded = [](const char* who, auto fn) {
        return [who, fn] {
            try {
                fn();
            } catch (const std::exception& e) {
                std::fprintf(stderr, "pgl-frames: stopped (%s: %s)\n", who, e.what());
                std::fflush(stderr);
                std::_Exit(2);
            }
        };
    };
    const double cpu0 = processCpuMs(), t0w = nowMs();
    R.flightLast = t0w;
    std::thread sub(guarded("submitter", [&] { R.submitter(); }));
    std::vector<std::thread> dels;
    R.deliveryStages.resize(a.wait == "none" ? size_t(a.deliverers) : 0);
    for (Stages& st : R.deliveryStages) dels.emplace_back(guarded("delivery", [&R, &st] { R.deliverer(st); }));
    std::vector<std::thread> ts;
    for (auto& w : workers) ts.emplace_back(guarded("worker", [&w] { w->loop(); }));
    for (auto& t : ts) t.join();
    sub.join();
    for (auto& t : dels) t.join();
    dev->wait(dev->lastSubmitted());
    res.wallMs = nowMs() - t0w;
    res.processCpuMs = processCpuMs() - cpu0;

    for (auto& w : workers) res.stages.add(w->st);
    res.stages.add(R.submitStages);
    Stages del;
    for (const Stages& st : R.deliveryStages) del.add(st);
    res.stages.add(del);
    for (gpu::SubmitSerial s : R.serials) {
        uint64_t a0 = 0, a1 = 0;
        if (dev->gpuTime(s, a0, a1)) res.gpuIntervals.push_back({a0, a1});
    }
    res.submissions = R.serials.size();
    res.emptyOverlay = R.emptyOverlay.load();
    const gpu::SyncCounters sync1 = dev->syncCounters();
    gpu::SyncCounters ds;
    ds.passes = sync1.passes - sync0.passes;
    ds.passBarriers = sync1.passBarriers - sync0.passBarriers;
    ds.joins = sync1.joins - sync0.joins;
    ds.lists = sync1.lists - sync0.lists;
    ds.submissions = sync1.submissions - sync0.submissions;
    ds.hostBarriers = sync1.hostBarriers - sync0.hostBarriers;
    uint64_t ringWaits = 0;
    for (auto& w : workers) ringWaits += w->ring->waits();
    res.errors = R.errors.load() + devErrors.load() + dev->errorCount();
    const gpu::Caps& c = dev->caps();
    deviceJson = "\"backend\": \"" + std::string(gpu::backendName(c.backend)) + "\", \"adapter\": " + jsonStr(c.adapter) +
                 ", \"validation\": " + (c.validation ? "true" : "false") +
                 ", \"device_local_mapped\": " + (c.deviceLocalMapped ? "true" : "false") +
                 ", \"stream_memory\": " + jsonStr(streamPlacement(*dev));
    res.extra += ", \"threads\": " + std::to_string(a.threads) + ", \"pool\": " + std::to_string(a.pool) +
                 ", \"pack\": " + std::to_string(a.pack) + ", \"depth\": " + std::to_string(a.depth) +
                 ", \"slots_per_worker\": " + std::to_string(slotsPerWorker) +
                 ", \"lists_per_submit\": " + std::to_string(a.listsPerSubmit) +
                 ", \"serialize\": " + (a.serialize ? "true" : "false") + ", \"wait\": " + jsonStr(a.wait) +
                 ", \"sync\": " + jsonStr(a.sync) + ", \"layer\": " + pgl::describe(a.opt) +
                 ", \"memo_hits\": " + std::to_string(memo.hits() - hits0) +
                 ", \"memo_misses\": " + std::to_string(memo.misses() - misses0) + ", \"sync_counters\": " + syncJson(ds) +
                 ", \"ring_waits\": " + std::to_string(ringWaits) + ", \"frame_memory_gb\": " + fmt(gb) +
                 ", \"ring_mb\": " + fmt(a.ringMb) + ", \"builder\": " + jsonStr(a.builder) +
                 ", \"frames_in_flight_cap\": " + std::to_string(uint64_t(a.threads) * slotsPerWorker) +
                 ", \"frames_in_flight_mean\": " + fmt(R.flightArea / std::max(1e-9, res.wallMs)) +
                 ", \"frames_in_flight_peak\": " + std::to_string(R.inFlightPeak) +
                 ", \"deliverers\": " + std::to_string(R.deliveryStages.size()) +
                 // The deliverers' busy share: their delivery CPU over their wall (near 1: the copy limits the run).
                 ", \"deliverer_cpu_share\": " +
                 (R.deliveryStages.empty() ? std::string("null")
                                           : fmt(del.delivery / (res.wallMs * double(R.deliveryStages.size()))));
    if (a.opt.output == pgl::Output::Nv12)
        res.extra += std::string(", \"unorm_table_is_division\": ") + (f2d.unormTableIsCpuDivision() ? "true" : "false");
    // Teardown: slots and rings before the device (destroy is deferred to completion).
    workers.clear();
    if (R.token) dev->destroy(R.token);
    if (tokenArena) dev->destroy(tokenArena);
}

// ---------------------------------------------------------------------------------------------------------------------
// The production paths
// ---------------------------------------------------------------------------------------------------------------------

std::unique_ptr<rhi::Device> makeRhiDevice(const Args& a, std::atomic<uint64_t>& errors) {
    rhi::DeviceOptions o;
    o.validation = a.validation;
    const bool verbose = std::getenv("PGL_VERBOSE") && std::string(std::getenv("PGL_VERBOSE")) == "1";
    o.onError = [&errors, verbose](const char* m) {
        errors.fetch_add(1);
        if (verbose) std::fprintf(stderr, "rhi: %s\n", m);
    };
    const bool metal = a.backend.empty() ? metalDefault() : a.backend == "metal";
    auto dev = rhi::createDevice(metal ? rhi::Backend::Metal : rhi::Backend::Vulkan, o);
    if (!dev) throw std::runtime_error("no device");
    return dev;
}

void runProd(const Args& a, const Input& in, Results& res, std::string& deviceJson) {
    std::atomic<uint64_t> errors{0};
    auto dev = makeRhiDevice(a, errors);
    pgl::Prod2D p(*dev, in.W, in.H, uint32_t(a.depth));
    t0::ThreadPool pool(a.pool);
    t0::StripBuilder builder(pool);
    t0::StripBuffer sb;
    Evaluator ev(in);
    t0::Config cfg;
    cfg.mode = in.mode;
    cfg.wide_w = a.wide;
    std::deque<std::pair<uint32_t, size_t>> inflight;
    std::vector<uint8_t> rgba, out;
    auto deliverOldest = [&] {
        const auto [slot, i] = inflight.front();
        inflight.pop_front();
        const double c0 = threadCpuMs();
        p.finish(slot);
        p.read(slot, rgba);
        std::string h;
        deliver(a, res.order[i], rgba.data(), in.W * 4, in.W * 4, in.H, out, h);
        if (!h.empty()) res.hashes[i] = h;
        res.doneAt[i] = nowMs();
        res.stages.delivery += threadCpuMs() - c0;
    };
    const double cpu0 = processCpuMs(), t0w = nowMs();
    for (size_t i = 0; i < res.order.size(); ++i) {
        std::array<float, 3> bg{};
        double c0 = threadCpuMs();
        const t0::DisplayList& dl = ev.eval(res.order[i], bg);
        double c1 = threadCpuMs();
        res.stages.eval += c1 - c0;
        const double b0 = nowMs();
        builder.build(dl, cfg, sb);
        res.stages.stripsWall += nowMs() - b0;
        double c2 = threadCpuMs();
        res.stages.strips += c2 - c1;
        if (sb.commands.empty()) ++res.emptyOverlay;
        if (inflight.size() == size_t(a.depth)) deliverOldest();
        const double c3 = threadCpuMs();
        const uint32_t slot = p.submit(sb, bg, in.viewId);  // pack, upload, record, submit
        res.stages.record += threadCpuMs() - c3;
        inflight.push_back({slot, i});
        ++res.submissions;
    }
    while (!inflight.empty()) deliverOldest();
    res.wallMs = nowMs() - t0w;
    res.processCpuMs = processCpuMs() - cpu0;
    res.errors = errors.load() + dev->errorCount();
    const rhi::Caps& c = dev->caps();
    deviceJson = "\"backend\": \"" + std::string(rhi::backendName(c.backend)) + "\", \"adapter\": " + jsonStr(c.adapter) +
                 ", \"validation\": " + (c.validation ? "true" : "false");
    res.extra += ", \"pool\": " + std::to_string(pool.size()) + ", \"depth\": " + std::to_string(a.depth);
}

void runRenderer(const Args& a, const Input& in, Results& res, std::string& deviceJson) {
    std::atomic<uint64_t> errors{0};
    auto dev = makeRhiDevice(a, errors);
    std::string why;
    auto preset = render::delegate::resolve_builtin("preview", dev->caps(), in.W, in.H, &why);
    if (!preset) throw std::runtime_error("the preview preset: " + why);
    render::frame::FrameOptions fo;
    if (a.depthSet) fo.slots = uint32_t(a.depth);
    render::frame::FrameRenderer fr(*dev, *preset, fo);
    std::vector<uint8_t> out;
    const double cpu0 = processCpuMs(), t0w = nowMs();
    for (size_t i = 0; i < res.order.size(); ++i) {
        double c0 = threadCpuMs();
        ir::Diagnostics d;
        auto snap = in.pkg->snapshot(res.order[i], 1, d);
        if (!snap) throw std::runtime_error("no snapshot");
        double c1 = threadCpuMs();
        res.stages.eval += c1 - c0;
        render::frame::FrameInput fi;
        fi.snapshot = *snap;
        fi.resources = in.pkg->resources();
        render::frame::FrameOutput o = fr.render(fi);
        if (o.stats.overlay_steps == 0) ++res.emptyOverlay;
        double c2 = threadCpuMs();
        res.stages.record += c2 - c1;
        render::frame::CpuFrame cf = fr.read(o);
        std::string h;
        deliver(a, res.order[i], cf.rgba8.data(), in.W * 4, in.W * 4, in.H, out, h);
        if (!h.empty()) res.hashes[i] = h;
        res.stages.delivery += threadCpuMs() - c2;
        res.submissions += 2;
    }
    res.wallMs = nowMs() - t0w;
    res.processCpuMs = processCpuMs() - cpu0;
    res.errors = errors.load() + dev->errorCount();
    const rhi::Caps& c = dev->caps();
    deviceJson = "\"backend\": \"" + std::string(rhi::backendName(c.backend)) + "\", \"adapter\": " + jsonStr(c.adapter) +
                 ", \"validation\": " + (c.validation ? "true" : "false");
    res.extra += ", \"slots\": " + std::to_string(fr.slots());
}

// --pipeline-times: createComputePipeline's wall time per kernel, each module in a device of its own (no pipeline
// cache: DeviceOptions::pipelineCache is empty), so no module's compile is served by another's.
int pipelineTimes(const Args& a) {
    struct K {
        const char* module;
        const char* entry;
        uint32_t tx, ty;
    };
    const K ks[] = {{"resolve", "resolve_simple", 256, 1},       {"resolve_p2", "resolve_simple", 256, 1},
                    {"fused2d", "fused_simple", 256, 1},         {"fused2d_p2", "fused_simple", 256, 1},
                    {"paint_product", "paint_product", 8, 8},    {"composite2d", "csComposite2D", 8, 8},
                    {"fused_nv12", "fused_nv12_simple", 256, 1}, {"convert_nv12", "csBuffer", 16, 8}};
    std::string backend, adapter;
    std::printf("{\"tool\": \"pgl-frames\", \"pipeline_times_ms\": {");
    bool first = true;
    for (const K& k : ks) {
        std::atomic<uint64_t> errors{0};
        auto dev = makeLayerDevice(a, errors);
        backend = gpu::backendName(dev->caps().backend);
        adapter = dev->caps().adapter;
        const double ms = pgl::createPipelineMs(*dev, k.module, k.entry, k.tx, k.ty);
        const double again = pgl::createPipelineMs(*dev, k.module, k.entry, k.tx, k.ty);
        std::printf("%s\"%s\": {\"first\": %.3f, \"again\": %.3f}", first ? "" : ", ", k.module, ms, again);
        first = false;
    }
    const char* token = std::getenv("PGL_UPTIME_TOKEN");
    std::printf("}, \"backend\": %s, \"adapter\": %s, \"load\": %s, \"uptime_token\": %s}\n", jsonStr(backend).c_str(),
                jsonStr(adapter).c_str(), loadAverage().c_str(), token ? jsonStr(token).c_str() : "null");
    return 0;
}

// --reuse-stats: spikes/gpulayer/tools/pgl_reuse.cpp's geometry and paint keys over the input's display lists, a
// path named by its content (a package's paths are built per frame), and whether a frame whose geometry key equals
// the previous one's also has the previous one's strips (the key's soundness).
struct Fnv {
    uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, size_t n) {
        for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 1099511628211ull;
    }
    template <class T>
    void add(const T& v) { bytes(&v, sizeof v); }
};
uint64_t pathKey(const curve::Path& p) {
    Fnv h;
    h.add(p.verbs().size());
    h.bytes(p.verbs().data(), p.verbs().size() * sizeof(p.verbs()[0]));
    h.add(p.points().size());
    h.bytes(p.points().data(), p.points().size() * sizeof(p.points()[0]));
    return h.h;
}
int reuseStats(const Args& a, const Input& in) {
    Evaluator ev(in);
    t0::ThreadPool pool(a.pool);
    t0::StripBuilder builder(pool);
    t0::StripBuffer prev, cur;
    t0::Config cfg;
    cfg.mode = in.mode;
    cfg.wide_w = a.wide;
    uint64_t prevG = 0, prevP = 0, sameG = 0, paintOnly = 0, sameAll = 0, seenG = 0, unsound = 0, n = 0;
    double keyMs = 0, buildMs = 0, reusableBuildMs = 0;
    uint64_t uploadMax = 0, uploadSum = 0;  // a frame's words and paints, as Frame2D::pack uploads them
    std::map<uint64_t, uint32_t> seen;
    for (uint32_t fr : in.frames) {
        std::array<float, 3> bg{};
        const t0::DisplayList& dl = ev.eval(fr, bg);
        const double k0 = nowMs();
        Fnv g, p;
        g.add(dl.width);
        g.add(dl.height);
        for (const auto& d : dl.draws) {
            if (d.color[3] == 0 || d.path->empty()) continue;
            g.add(pathKey(*d.path));
            const float m[6] = {d.transform.a, d.transform.b, d.transform.c, d.transform.d, d.transform.e, d.transform.f};
            g.bytes(m, sizeof m);
            g.add(d.rule);
        }
        for (const auto& d : dl.draws) {
            p.bytes(d.color.data(), sizeof(float) * 4);
            p.add(d.entity);
        }
        keyMs += nowMs() - k0;
        const bool reuse = n > 0 && g.h == prevG;
        sameG += reuse;
        sameAll += reuse && p.h == prevP;
        paintOnly += reuse && p.h != prevP;
        seenG += seen.count(g.h) != 0;
        seen[g.h] = fr;
        const double b0 = nowMs();
        builder.build(dl, cfg, cur);
        const double b = nowMs() - b0;
        buildMs += b;
        const uint64_t up = (cur.tiles.size() + cur.commands.size() + cur.data.size() + cur.simple.size() + cur.complex.size()) * 4 +
                            cur.paints.size() * sizeof(t0::Paint);
        uploadMax = std::max(uploadMax, up);
        uploadSum += up;
        if (reuse) {
            reusableBuildMs += b;
            const bool same = cur.width == prev.width && cur.height == prev.height && cur.tiles == prev.tiles &&
                              cur.commands == prev.commands && cur.data == prev.data && cur.simple == prev.simple &&
                              cur.complex == prev.complex && cur.paints.size() == prev.paints.size();
            unsound += !same;
        }
        std::swap(prev, cur);
        prevG = g.h;
        prevP = p.h;
        ++n;
    }
    std::printf("{\"tool\": \"pgl-frames\", \"reuse_stats\": true, \"input\": %s, \"frames\": %llu, "
                "\"tier1_frames_left_out\": %llu, \"width\": %u, \"height\": %u, \"same_geometry_as_previous\": %llu, "
                "\"of_which_paint_only\": %llu, \"identical_to_previous\": %llu, \"geometry_seen_before\": %llu, "
                "\"unsound\": %llu, \"key_ms_total\": %.2f, \"build_ms_total\": %.2f, \"reusable_build_ms_total\": %.2f, "
                "\"upload_mb_max\": %.3f, \"upload_mb_mean\": %.3f, \"pool\": %d}\n",
                jsonStr(in.name).c_str(), (unsigned long long)n, (unsigned long long)in.tier1Frames, in.W, in.H,
                (unsigned long long)sameG, (unsigned long long)paintOnly, (unsigned long long)sameAll,
                (unsigned long long)seenG, (unsigned long long)unsound, keyMs, buildMs, reusableBuildMs, double(uploadMax) / 1048576.0,
                double(uploadSum) / 1048576.0 / double(std::max<uint64_t>(1, n)), pool.size());
    return unsound ? 1 : 0;
}

// --builder-check: production's StripBuilder and C0+'s FastBuilder on every frame, each with a pool of --pool threads;
// their strip buffers must be equal (StripBuffer::same_content). Prints the count and each builder's mean wall ms.
int builderCheck(const Args& a, const Input& in) {
#ifdef PGL_HAVE_C0PLUS
    Evaluator ev(in);
    t0::ThreadPool pool(a.pool);
    t0::StripBuilder prod(pool);
    tier0n::cpu::FastBuilder fast(a.pool);
    t0::StripBuffer x, y;
    t0::Config cfg;
    cfg.mode = in.mode;
    cfg.wide_w = a.wide;
    uint64_t equal = 0, n = 0;
    double prodMs = 0, fastMs = 0;
    std::string firstDiff = "null";
    for (uint32_t fr : in.frames) {
        std::array<float, 3> bg{};
        const t0::DisplayList& dl = ev.eval(fr, bg);
        double t0 = nowMs();
        prod.build(dl, cfg, x);
        prodMs += nowMs() - t0;
        t0 = nowMs();
        fast.build(dl, cfg, y);
        fastMs += nowMs() - t0;
        const bool same = x.same_content(y);
        equal += same;
        if (!same && firstDiff == "null") firstDiff = std::to_string(fr);
        ++n;
    }
    std::printf("{\"tool\": \"pgl-frames\", \"builder_check\": true, \"input\": %s, \"width\": %u, \"height\": %u, "
                "\"frames\": %llu, \"equal\": %llu, \"first_differing_frame\": %s, \"pool\": %d, "
                "\"prod_build_ms_mean\": %.3f, \"fast_build_ms_mean\": %.3f}\n",
                jsonStr(in.name).c_str(), in.W, in.H, (unsigned long long)n, (unsigned long long)equal, firstDiff.c_str(),
                pool.size(), prodMs / double(std::max<uint64_t>(1, n)), fastMs / double(std::max<uint64_t>(1, n)));
    return equal == n ? 0 : 1;
#else
    (void)a;
    (void)in;
    std::fprintf(stderr, "pgl-frames: --builder-check: this build has no C0+ builder\n");
    return 2;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2) {
            std::fputs(kUsage, stderr);
            return 2;
        }
        const Args a = parse(argc, argv);
        const std::string loadStart = loadAverage();
        if (a.pipelineTimes) return pipelineTimes(a);
        Input in;
        loadInput(a, in);
        if (a.reuseStats) return reuseStats(a, in);
        if (a.builderCheck) return builderCheck(a, in);
        Results res;
        if (a.count > 0) {  // the frame list cycled to `count` frames (rows of equal work per worker)
            if (in.frames.empty()) throw std::runtime_error("--count: no frames");
            for (int i = 0; i < a.count; ++i) res.order.push_back(in.frames[size_t(i) % in.frames.size()]);
        } else {
            for (int r = 0; r < a.repeat; ++r) res.order.insert(res.order.end(), in.frames.begin(), in.frames.end());
        }
        if (a.shuffled) {
            // Fisher-Yates over mt19937_64 (whose output the standard fixes), so an order is the same on every host.
            std::mt19937_64 rng(a.shuffle);
            for (size_t i = res.order.size(); i > 1; --i) std::swap(res.order[i - 1], res.order[size_t(rng() % i)]);
        }
        res.hashes.assign(res.order.size(), "");
        res.doneAt.assign(res.order.size(), 0.0);
        std::string deviceJson;
        if (a.path == "layer") runLayer(a, in, res, deviceJson);
        else if (a.path == "prod") runProd(a, in, res, deviceJson);
        else runRenderer(a, in, res, deviceJson);

        // Per frame: every repeat of a frame must agree.
        std::map<uint32_t, std::string> byFrame;
        uint64_t mismatches = 0;
        for (size_t i = 0; i < res.order.size(); ++i) {
            if (res.hashes[i].empty()) continue;
            auto [it, fresh] = byFrame.emplace(res.order[i], res.hashes[i]);
            if (!fresh && it->second != res.hashes[i]) ++mismatches;
        }
        if (!a.hashes.empty()) {
            std::FILE* f = std::fopen(a.hashes.c_str(), "w");
            if (!f) throw std::runtime_error("cannot write the hash file");
            for (const auto& [fr, h] : byFrame) std::fprintf(f, "%u\t%s\n", fr, h.c_str());
            if (std::fclose(f) != 0) throw std::runtime_error("cannot write the hash file");
        }
        const double n = double(std::max<size_t>(1, res.order.size()));
        // The steady rate: frames delivered between the 10th and the 90th percentile of delivery times, over that
        // time (leaves out the ramp as workers start and the tail as they run out of frames).
        std::string fpsSteady = "null";
        {
            std::vector<double> t;
            for (double x : res.doneAt)
                if (x > 0) t.push_back(x);
            std::sort(t.begin(), t.end());
            if (t.size() >= 10) {
                const size_t i0 = t.size() / 10, i1 = t.size() * 9 / 10;
                if (t[i1] > t[i0]) fpsSteady = fmt(double(i1 - i0) * 1000.0 / (t[i1] - t[i0]));
            }
        }
        const char* token = std::getenv("PGL_UPTIME_TOKEN");
        std::printf(
            "{\"tool\": \"pgl-frames\", \"label\": %s, \"path\": %s, %s, \"input\": %s, \"package\": %s, \"width\": %u, \"height\": %u, "
            "\"scale\": %s, \"wide\": %d, \"frames\": %zu, \"distinct_frames\": %zu, \"tier1_frames_left_out\": %llu, "
            "\"empty_overlay_frames\": %llu, \"repeat\": %d, \"shuffle\": %s, \"delivery\": %s, \"wall_ms\": %.3f, "
            "\"fps\": %.2f, \"fps_steady\": %s, \"cpu_ms_per_frame\": {\"eval\": %.4f, \"strips\": %.4f, \"pack\": %.4f, \"record\": %.4f, "
            "\"submit\": %.4f, \"delivery\": %.4f, \"wait\": %.4f}, \"wait_wall_ms_per_frame\": %.4f, "
            "\"wall_ms_per_frame\": %.4f, \"process_cpu_ms_per_frame\": %.4f, \"cpu_unattributed_ms_per_frame\": %.4f, "
            "\"strips_cpu_exact\": %s, \"strips_wall_ms_per_frame\": %.4f, \"gpu_busy_ms_per_frame\": %s, \"gpu_sum_ms_per_frame\": %s, "
            "\"gpu_busy_share\": %s, \"process_cpu_cores\": %.3f, \"submissions\": %llu, \"errors\": %llu, \"repeat_mismatches\": %llu, "
            "\"setup_ms\": %.1f, \"load_start\": %s, \"load\": %s, \"uptime_token\": %s%s}\n",
            jsonStr(a.label).c_str(), jsonStr(a.path).c_str(), deviceJson.c_str(), jsonStr(in.name).c_str(), in.package ? "true" : "false", in.W, in.H,
            fmt(in.scale).c_str(), a.wide, res.order.size(), byFrame.size() ? byFrame.size() : in.frames.size(),
            (unsigned long long)in.tier1Frames, (unsigned long long)res.emptyOverlay, a.repeat,
            a.shuffled ? std::to_string(a.shuffle).c_str() : "null", jsonStr(a.delivery).c_str(), res.wallMs,
            n * 1000.0 / std::max(1e-9, res.wallMs), fpsSteady.c_str(), res.stages.eval / n, res.stages.strips / n, res.stages.pack / n,
            res.stages.record / n, res.stages.submit / n, res.stages.delivery / n, res.stages.wait / n,
            res.stages.waitWall / n, res.wallMs / n, res.processCpuMs / n,
            (res.processCpuMs - (res.stages.eval + res.stages.strips + res.stages.pack + res.stages.record + res.stages.submit +
                                 res.stages.delivery + res.stages.wait)) / n,
            a.pool == 1 ? "true" : "false", res.stages.stripsWall / n,
            res.gpuIntervals.empty() ? "null" : fmt(gpuBusyMs(res.gpuIntervals) / n).c_str(),
            res.gpuIntervals.empty() ? "null" : fmt(gpuSumMs(res.gpuIntervals) / n).c_str(),
            res.gpuIntervals.empty() ? "null" : fmt(gpuBusyMs(res.gpuIntervals) / std::max(1e-9, res.wallMs)).c_str(),
            res.processCpuMs / std::max(1e-9, res.wallMs),
            (unsigned long long)res.submissions, (unsigned long long)res.errors, (unsigned long long)mismatches, in.setupMs,
            loadStart.c_str(), loadAverage().c_str(), token ? jsonStr(token).c_str() : "null", res.extra.c_str());
        std::fflush(stdout);
        return res.errors || mismatches ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "pgl-frames: stopped (%s)\n", e.what());
        return 2;
    }
}
