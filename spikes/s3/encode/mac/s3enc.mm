// Palladion S3 follow-up, workstream enc-mac: zero-copy hand-off of the renderer's final target to the hardware video
// encoder on Apple GPUs, measured against the readback path, through rhi.h (importTexture, notifyCompleted).
//
//   s3enc probe [--size WxH]
//       which surface formats the hardware HEVC encoder takes, what its session pool hands out, whether Metal 4 can
//       render into each plane.
//   s3enc run --shader-dir D --list w3d.bin --source cheap|w3d --path readback|bgra|yuv8|yuv10|rgbaf16 [--size WxH]
//             [--frames N] [--reps R] [--handoff sync|async] [--depth D] [--pool session|own] [--quality Q]
//             [--bitrate MBPS] [--no-encode] [--sources K] [--first F] [--technique T] [--no-validation]
//             [--out FILE.hevc] [--verify] [--check-surface] [--unsafe-early] [--unsafe-ring N] [--inter rgba8|f16]
//             [--compressed] [--json FILE] [--tag T]
//
// Paths: readback = final pass into a private BGRA8 texture, copyTextureToBuffer, wait, CPU copy into a pool surface,
// encode (the first round's path plus the copy a production encoder needs); bgra = final pass straight into the pool
// surface ('BGRA'), encoder converts; yuv8 / yuv10 = final pass into a private intermediate, then GPU passes write the
// Y' and CbCr planes of a '420v' / 'x420' pool surface (HEVC Main / Main10). --compressed: the pool's surfaces are the
// lossless-compressed forms ('&BGA', '&8v0'). rgbaf16 = final pass straight into a half-float RGBA surface ('RGhA'),
// HEVC Main10, the encoder converts.
// Sources: cheap = K pre-rendered W-3d frames, each frame a full-screen pass that copies one of them and stamps the
// frame number as a barcode (the encode path is the bottleneck); w3d = the real renderer on W-3d, every frame.
// Hand-off: sync = one frame in flight, the render thread waits and hands off (GPU timestamps on); async = up to
// --depth frames in flight, hand-off in the device's completion callback (no timestamps).
#import <Foundation/Foundation.h>
#include <IOSurface/IOSurface.h>

#include "app/common.h"
#include "renderer/renderer.h"
#include "vt_encoder.h"

#include <IOKit/IOKitLib.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <sys/stat.h>

#include <algorithm>
#include <cinttypes>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

using namespace s3;
using enc::SurfaceKind;

namespace {

bool parseSize(const char* s, uint32_t& w, uint32_t& h) { return sscanf(s, "%ux%u", &w, &h) == 2 && w && h; }

struct Spread {
    double mn = 1e300, mx = 0, sum = 0;
    uint32_t n = 0;
    void add(double v) { mn = std::min(mn, v); mx = std::max(mx, v); sum += v; n++; }
    double mean() const { return n ? sum / n : 0; }
    std::string str(int prec = 2) const {
        char b[128];
        if (!n) return "-";
        snprintf(b, sizeof b, "%.*f [%.*f-%.*f]", prec, mean(), prec, mn, prec, mx);
        return b;
    }
};

uint64_t fnv(const void* data, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

// ---------------------------------------------------------------------------------------------------------
// CPU reference: the stamp and the conversion, with the shader's float arithmetic (shaders/encode.slang).
// ---------------------------------------------------------------------------------------------------------
constexpr uint32_t kCell = 32;
bool barcodeCell(uint32_t x, uint32_t y, uint32_t height, uint32_t frame, uint8_t& v) {
    const uint32_t strips[3] = {16u, height / 2u - 16u, height - 48u};
    if (x < kCell || x >= kCell * 17u) return false;
    for (uint32_t s : strips)
        if (y >= s && y < s + kCell) {
            uint32_t b = x / kCell - 1u;
            v = ((frame >> b) & 1u) ? 255 : 0;
            return true;
        }
    return false;
}
void stampCpu(const uint8_t* src, uint32_t w, uint32_t h, uint32_t frame, std::vector<uint8_t>& out) {
    out.assign(src, src + size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = kCell; x < kCell * 17u; ++x) {
            uint8_t v;
            if (barcodeCell(x, y, h, frame, v)) {
                uint8_t* p = &out[(size_t(y) * w + x) * 4];
                p[0] = p[1] = p[2] = v;
            }
        }
    for (size_t i = 0; i < size_t(w) * h; ++i) out[i * 4 + 3] = 255;
}

// Y'CbCr codes of an RGBA8 frame (sRGB-encoded R'G'B'), BT.709, video range, 2x2 box chroma.
struct YuvRef {
    uint32_t w = 0, h = 0, bits = 8;
    std::vector<uint16_t> y, cb, cr;
};
inline float lumaOf(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
void convertCpu(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t bits, YuvRef& o) {
    o.w = w; o.h = h; o.bits = bits;
    o.y.resize(size_t(w) * h);
    o.cb.resize(size_t(w / 2) * (h / 2));
    o.cr.resize(o.cb.size());
    const float ys = bits == 8 ? 219.0f : 876.0f, yo = bits == 8 ? 16.0f : 64.0f, cs = bits == 8 ? 224.0f : 896.0f, co = bits == 8 ? 128.0f : 512.0f;
    auto px = [&](uint32_t x, uint32_t y, float c[3]) {
        const uint8_t* p = rgba + (size_t(y) * w + x) * 4;
        for (int k = 0; k < 3; ++k) c[k] = float(p[k]) / 255.0f;
    };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            float c[3];
            px(x, y, c);
            o.y[size_t(y) * w + x] = uint16_t(std::round(yo + ys * lumaOf(c[0], c[1], c[2])));
        }
    for (uint32_t y = 0; y < h / 2; ++y)
        for (uint32_t x = 0; x < w / 2; ++x) {
            float a[3], b[3], c[3], d[3], m[3];
            px(2 * x, 2 * y, a); px(2 * x + 1, 2 * y, b); px(2 * x, 2 * y + 1, c); px(2 * x + 1, 2 * y + 1, d);
            for (int k = 0; k < 3; ++k) m[k] = (((a[k] + b[k]) + c[k]) + d[k]) * 0.25f;
            float l = lumaOf(m[0], m[1], m[2]);
            o.cb[size_t(y) * (w / 2) + x] = uint16_t(std::round(co + cs * ((m[2] - l) / 1.8556f)));
            o.cr[size_t(y) * (w / 2) + x] = uint16_t(std::round(co + cs * ((m[0] - l) / 1.5748f)));
        }
}

// ---------------------------------------------------------------------------------------------------------
// CPU time of this process and of the encoder's XPC service.
// ---------------------------------------------------------------------------------------------------------
double processCpuMs() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-3;
}
double serviceCpuMs(const char* name) {
    static mach_timebase_info_data_t tb{};
    if (!tb.denom) mach_timebase_info(&tb);
    std::vector<pid_t> pids(4096);
    int n = proc_listallpids(pids.data(), int(pids.size() * sizeof(pid_t)));
    double total = 0;
    for (int i = 0; i < n; ++i) {
        char pname[256] = {};
        if (proc_name(pids[i], pname, sizeof pname) <= 0 || strcmp(pname, name) != 0) continue;
        rusage_info_v2 ri{};
        if (proc_pid_rusage(pids[i], RUSAGE_INFO_V2, (rusage_info_t*)&ri) == 0) total += double(ri.ri_user_time + ri.ri_system_time) * tb.numer / tb.denom * 1e-6;
    }
    return total;
}

// GPU busy fraction as the driver reports it ("Device Utilization %" of the IOAccelerator's PerformanceStatistics),
// sampled every 20 ms on a thread: covers every GPU client, including any GPU work VideoToolbox does for the session.
class GpuUtilSampler {
public:
    GpuUtilSampler() {
        io_iterator_t it = 0;
        if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it) == KERN_SUCCESS) {
            service_ = IOIteratorNext(it);
            IOObjectRelease(it);
        }
    }
    ~GpuUtilSampler() { stop(); if (service_) IOObjectRelease(service_); }
    void start() {
        run_ = true;
        sum_ = 0; n_ = 0;
        th_ = std::thread([this] {
            while (run_) {
                double v = read();
                if (v >= 0) { sum_ += v; n_++; }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
    }
    double stop() {
        if (run_) { run_ = false; th_.join(); }
        return n_ ? sum_ / n_ : -1;
    }
private:
    double read() {
        if (!service_) return -1;
        CFTypeRef p = IORegistryEntryCreateCFProperty(service_, CFSTR("PerformanceStatistics"), kCFAllocatorDefault, 0);
        if (!p) return -1;
        double v = -1;
        CFNumberRef n = (CFNumberRef)CFDictionaryGetValue((CFDictionaryRef)p, CFSTR("Device Utilization %"));
        if (n) { int64_t x = 0; CFNumberGetValue(n, kCFNumberSInt64Type, &x); v = double(x); }
        CFRelease(p);
        return v;
    }
    io_service_t service_ = 0;
    std::atomic<bool> run_{false};
    std::thread th_;
    double sum_ = 0;
    uint32_t n_ = 0;
};

// ---------------------------------------------------------------------------------------------------------
// GPU side: pipelines of encode.slang, surface textures.
// ---------------------------------------------------------------------------------------------------------
struct EncGpu {
    rhi::Device* dev;
    app::ShaderLib* lib;
    rhi::BindGroupLayout* layout = nullptr;
    std::map<std::pair<std::string, rhi::Format>, rhi::RenderPipeline*> pipes;
    EncGpu(rhi::Device* d, app::ShaderLib* l) : dev(d), lib(l) {
        const rhi::BindGroupLayoutEntry e[] = {{0, rhi::kStageFragment, rhi::BindingType::Texture, rhi::TextureSampleType::UnfilterableFloat, false}};
        layout = dev->createBindGroupLayout({e, "enc source"});
    }
    rhi::RenderPipeline* pipe(const char* fs, rhi::Format f) {
        auto& p = pipes[{fs, f}];
        if (!p) {
            rhi::BindGroupLayout* layouts[] = {layout};
            rhi::ColorTargetState t[] = {{f}};
            rhi::RenderPipelineDesc d;
            d.vertex = lib->get("vsEnc", rhi::kStageVertex);
            d.fragment = lib->get(fs, rhi::kStageFragment);
            d.bindGroupLayouts = layouts;
            d.colorTargets = t;
            d.label = fs;
            p = dev->createRenderPipeline(d);
            if (!p) { fprintf(stderr, "pipeline %s failed\n", fs); exit(1); }
        }
        return p;
    }
    rhi::BindGroup* group(rhi::Texture* t) {
        rhi::BindGroupEntry e;
        e.binding = 0;
        e.texture = t;
        return dev->createBindGroup({layout, std::span<const rhi::BindGroupEntry>(&e, 1), "enc source"});
    }
    // One full-screen pass of `fs` into `target`, reading `src`; the instance index carries `frame`.
    void pass(rhi::CommandEncoder* e, const char* fs, rhi::Texture* target, rhi::BindGroup* src, uint32_t frame) {
        rhi::ColorAttachment ca[1];
        ca[0].texture = target;
        ca[0].load = rhi::LoadOp::DontCare;
        rhi::RenderPassDesc rp;
        rp.color = ca;
        rp.label = fs;
        rhi::RenderPass* p = e->beginRenderPass(rp);
        p->setPipeline(pipe(fs, target->desc.format));
        p->setBindGroup(0, src);
        p->draw(3, 1, 0, frame);
        p->end();
    }
};

// Textures over the planes of the pool's surfaces, created once per surface (the pool recycles a small set). They hold
// the IOSurface memory, not the CVPixelBuffer, so they never keep a surface out of the pool.
struct SurfaceTextures { rhi::Texture* plane[2] = {}; };
class SurfaceCache {
public:
    SurfaceCache(rhi::Device* d, SurfaceKind k, uint32_t w, uint32_t h) : dev_(d), kind_(k), w_(w), h_(h) {}
    ~SurfaceCache() { for (auto& [id, t] : map_) for (rhi::Texture* x : t.plane) if (x) dev_->destroy(x); }
    const SurfaceTextures& get(CVPixelBufferRef pb, double* importMs) {
        IOSurfaceRef s = CVPixelBufferGetIOSurface(pb);
        if (!s) { fprintf(stderr, "pixel buffer has no IOSurface\n"); exit(1); }
        IOSurfaceID id = IOSurfaceGetID(s);
        auto it = map_.find(id);
        if (it != map_.end()) return it->second;
        double t0 = enc::nowMs();
        SurfaceTextures t;
        const uint32_t usage = rhi::kTexRenderAttachment;
        if (kind_ == SurfaceKind::BGRA8 || kind_ == SurfaceKind::RGBA16F) {
            const bool half = kind_ == SurfaceKind::RGBA16F;
            t.plane[0] = dev_->importTexture({half ? rhi::Format::RGBA16Float : rhi::Format::BGRA8Unorm, w_, h_, 1, usage, "surface RGB"}, {s, 0});
        } else {
            const bool ten = kind_ == SurfaceKind::YUV420_10;
            t.plane[0] = dev_->importTexture({ten ? rhi::Format::R16Unorm : rhi::Format::R8Unorm, w_, h_, 1, usage, "surface Y"}, {s, 0});
            t.plane[1] = dev_->importTexture({ten ? rhi::Format::RG16Unorm : rhi::Format::RG8Unorm, w_ / 2, h_ / 2, 1, usage, "surface CbCr"}, {s, 1});
            if (!t.plane[1]) { fprintf(stderr, "chroma plane import failed\n"); exit(1); }
        }
        if (!t.plane[0]) { fprintf(stderr, "surface import failed\n"); exit(1); }
        if (importMs) *importMs += enc::nowMs() - t0;
        return map_[id] = t;
    }
    size_t size() const { return map_.size(); }
private:
    rhi::Device* dev_;
    SurfaceKind kind_;
    uint32_t w_, h_;
    std::unordered_map<IOSurfaceID, SurfaceTextures> map_;
};

// ---------------------------------------------------------------------------------------------------------
// Surface checks: what the hand-off is about to give the encoder, against the CPU reference.
// ---------------------------------------------------------------------------------------------------------
struct CheckResult { uint64_t differing = 0, over1 = 0; int maxDiff = 0; };
CheckResult checkBgra(const uint8_t* base, size_t rowBytes, const std::vector<uint8_t>& refRgba, uint32_t w, uint32_t h) {
    CheckResult r;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* row = base + y * rowBytes;
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* q = &refRgba[(size_t(y) * w + x) * 4];
            const uint8_t* p = row + x * 4;
            int d = std::max({abs(int(p[2]) - q[0]), abs(int(p[1]) - q[1]), abs(int(p[0]) - q[2])});
            if (d) { r.differing++; if (d > 1) r.over1++; r.maxDiff = std::max(r.maxDiff, d); }
        }
    }
    return r;
}
CheckResult checkYuv(CVPixelBufferRef pb, const YuvRef& ref) {
    CheckResult r;
    const bool ten = ref.bits == 10;
    auto cmp = [&](int v, int want) { int d = abs(v - want); if (d) { r.differing++; if (d > 1) r.over1++; r.maxDiff = std::max(r.maxDiff, d); } };
    const uint8_t* y = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 0));
    const uint8_t* uv = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pb, 1));
    size_t ry = CVPixelBufferGetBytesPerRowOfPlane(pb, 0), ruv = CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
    for (uint32_t j = 0; j < ref.h; ++j)
        for (uint32_t i = 0; i < ref.w; ++i)
            cmp(ten ? reinterpret_cast<const uint16_t*>(y + j * ry)[i] >> 6 : y[j * ry + i], ref.y[size_t(j) * ref.w + i]);
    for (uint32_t j = 0; j < ref.h / 2; ++j)
        for (uint32_t i = 0; i < ref.w / 2; ++i) {
            int cb = ten ? reinterpret_cast<const uint16_t*>(uv + j * ruv)[2 * i] >> 6 : uv[j * ruv + 2 * i];
            int cr = ten ? reinterpret_cast<const uint16_t*>(uv + j * ruv)[2 * i + 1] >> 6 : uv[j * ruv + 2 * i + 1];
            cmp(cb, ref.cb[size_t(j) * (ref.w / 2) + i]);
            cmp(cr, ref.cr[size_t(j) * (ref.w / 2) + i]);
        }
    return r;
}

// ---------------------------------------------------------------------------------------------------------
// probe
// ---------------------------------------------------------------------------------------------------------
int cmdProbe(int argc, char** argv) {
    uint32_t W = 1920, H = 1080;
    parseSize(app::argValue(argc, argv, "--size", "1920x1080"), W, H);
    rhi::DeviceOptions dopt;
    auto dev = rhi::createMetal4Device(dopt);
    printf("device: %s\n", dev->caps().adapter.c_str());
    struct Case { OSType fmt; bool ten; rhi::Format planes[2]; const char* note; };
    const Case cases[] = {
        {kCVPixelFormatType_32BGRA, false, {rhi::Format::BGRA8Unorm}, "8-bit RGB"},
        {kCVPixelFormatType_32RGBA, false, {rhi::Format::RGBA8Unorm}, "8-bit RGB, R first"},
        {kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, false, {rhi::Format::R8Unorm, rhi::Format::RG8Unorm}, "8-bit 4:2:0"},
        {kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, true, {rhi::Format::R16Unorm, rhi::Format::RG16Unorm}, "10-bit 4:2:0"},
        {kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange, false, {rhi::Format::R16Unorm, rhi::Format::RG16Unorm}, "10-bit 4:2:0 into Main"},
        {kCVPixelFormatType_32BGRA, true, {rhi::Format::BGRA8Unorm}, "8-bit RGB into Main10"},
        {kCVPixelFormatType_Lossless_420YpCbCr8BiPlanarVideoRange, false, {rhi::Format::R8Unorm, rhi::Format::RG8Unorm}, "lossless-compressed 8-bit 4:2:0"},
        {kCVPixelFormatType_Lossless_32BGRA, false, {rhi::Format::BGRA8Unorm}, "lossless-compressed BGRA"},
        {kCVPixelFormatType_Lossless_420YpCbCr10PackedBiPlanarVideoRange, true, {rhi::Format::R16Unorm, rhi::Format::RG16Unorm}, "lossless-compressed packed 10-bit 4:2:0"},
        {kCVPixelFormatType_64RGBAHalf, true, {rhi::Format::RGBA16Float}, "half-float RGBA into Main10"},
    };
    for (const Case& c : cases) {
        char fourcc[5] = {char(c.fmt >> 24), char(c.fmt >> 16), char(c.fmt >> 8), char(c.fmt), 0};
        printf("\n== source '%s' (%s), HEVC %s, %ux%u\n", fourcc, c.note, c.ten ? "Main10" : "Main", W, H);
        NSDictionary* spec = @{(id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder: @YES};
        NSDictionary* attrs = @{(id)kCVPixelBufferPixelFormatTypeKey: @(c.fmt), (id)kCVPixelBufferWidthKey: @(W), (id)kCVPixelBufferHeightKey: @(H),
                                (id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferMetalCompatibilityKey: @YES};
        VTCompressionSessionRef s = nullptr;
        OSStatus st = VTCompressionSessionCreate(kCFAllocatorDefault, int32_t(W), int32_t(H), kCMVideoCodecType_HEVC, (__bridge CFDictionaryRef)spec, (__bridge CFDictionaryRef)attrs,
                                                 kCFAllocatorDefault, nullptr, nullptr, &s);
        if (st != noErr) { printf("  session: FAILED %d\n", int(st)); continue; }
        VTSessionSetProperty(s, kVTCompressionPropertyKey_ProfileLevel, c.ten ? kVTProfileLevel_HEVC_Main10_AutoLevel : kVTProfileLevel_HEVC_Main_AutoLevel);
        VTSessionSetProperty(s, kVTCompressionPropertyKey_RealTime, kCFBooleanFalse);
        VTCompressionSessionPrepareToEncodeFrames(s);
        CFTypeRef v = nullptr;
        auto show = [&](CFStringRef key, const char* name) {
            v = nullptr;
            OSStatus r = VTSessionCopyProperty(s, key, kCFAllocatorDefault, &v);
            NSString* d = r == noErr && v ? [(__bridge id)v description] : [NSString stringWithFormat:@"(status %d)", int(r)];
            printf("  %s: %s\n", name, [[d stringByReplacingOccurrencesOfString:@"\n" withString:@" "] UTF8String]);
            if (v) CFRelease(v);
        };
        show(kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, "UsingHardwareAcceleratedVideoEncoder");
        show(kVTCompressionPropertyKey_EncoderID, "EncoderID");
        show(kVTCompressionPropertyKey_ProfileLevel, "ProfileLevel");
        show(kVTCompressionPropertyKey_AllowFrameReordering, "AllowFrameReordering");
        show(kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes, "VideoEncoderPixelBufferAttributes");
        show(kVTCompressionPropertyKey_RecommendedParallelizationLimit, "RecommendedParallelizationLimit");
        show(kVTCompressionPropertyKey_RecommendedParallelizedSubdivisionMinimumFrameCount, "RecommendedParallelizedSubdivisionMinimumFrameCount");
        CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(s);
        if (!pool) { printf("  pool: none\n"); VTCompressionSessionInvalidate(s); CFRelease(s); continue; }
        printf("  pool attributes: %s\n", [[[(__bridge id)CVPixelBufferPoolGetPixelBufferAttributes(pool) description] stringByReplacingOccurrencesOfString:@"\n" withString:@" "] UTF8String]);
        CVPixelBufferRef pb = nullptr;
        CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &pb);
        if (!pb) { printf("  pool buffer: FAILED\n"); continue; }
        OSType got = CVPixelBufferGetPixelFormatType(pb);
        char gotcc[5] = {char(got >> 24), char(got >> 16), char(got >> 8), char(got), 0};
        IOSurfaceRef surf = CVPixelBufferGetIOSurface(pb);
        size_t planes = CVPixelBufferGetPlaneCount(pb);
        printf("  pool buffer: format '%s' planes=%zu iosurface=%s", gotcc, planes, surf ? "yes" : "no");
        if (surf) {
            printf(" allocSize=%zu", IOSurfaceGetAllocSize(surf));
            for (size_t p = 0; p < std::max<size_t>(IOSurfaceGetPlaneCount(surf), 1); ++p)
                printf(" | iosurface plane %zu: %zux%zu bytesPerElement=%zu elementWidth=%zu", p, IOSurfaceGetWidthOfPlane(surf, p), IOSurfaceGetHeightOfPlane(surf, p),
                       IOSurfaceGetBytesPerElementOfPlane(surf, p), IOSurfaceGetElementWidthOfPlane(surf, p));
        }
        for (size_t p = 0; p < std::max<size_t>(planes, 1); ++p)
            printf(" | plane %zu %zux%zu rowBytes=%zu", p, planes ? CVPixelBufferGetWidthOfPlane(pb, p) : CVPixelBufferGetWidth(pb), planes ? CVPixelBufferGetHeightOfPlane(pb, p) : CVPixelBufferGetHeight(pb),
                   planes ? CVPixelBufferGetBytesPerRowOfPlane(pb, p) : CVPixelBufferGetBytesPerRow(pb));
        printf("\n");
        if (surf) {
            for (size_t p = 0; p < std::max<size_t>(planes, 1) && p < 2; ++p) {
                uint32_t pw = uint32_t(planes ? CVPixelBufferGetWidthOfPlane(pb, p) : W), ph = uint32_t(planes ? CVPixelBufferGetHeightOfPlane(pb, p) : H);
                rhi::Texture* t = dev->importTexture({c.planes[p], pw, ph, 1, rhi::kTexRenderAttachment | rhi::kTexSampled, "probe"}, {surf, uint32_t(p)});
                printf("  Metal 4 texture over plane %zu as %s: %s\n", p, rhi::formatInfo(c.planes[p]).name, t ? "ok" : "REJECTED");
                if (t) dev->destroy(t);
            }
        }
        if (surf) {
            // Who holds the surface: a pool buffer keeps the IOSurface "in use" (system-wide use count), a Metal texture
            // over it does not.
            rhi::Texture* t = dev->importTexture({c.planes[0], uint32_t(planes ? CVPixelBufferGetWidthOfPlane(pb, 0) : W), uint32_t(planes ? CVPixelBufferGetHeightOfPlane(pb, 0) : H), 1,
                                                  rhi::kTexRenderAttachment, "probe hold"}, {surf, 0});
            CFRetain(surf);
            printf("  use: pool buffer held -> IOSurfaceIsInUse=%d useCount=%d", int(IOSurfaceIsInUse(surf)), int(IOSurfaceGetUseCount(surf)));
            CVPixelBufferRelease(pb);
            printf(" | buffer released, texture alive -> IOSurfaceIsInUse=%d useCount=%d", int(IOSurfaceIsInUse(surf)), int(IOSurfaceGetUseCount(surf)));
            CVPixelBufferRef again = nullptr;
            CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &again);
            printf(" | next pool buffer is the same surface: %d\n", again && CVPixelBufferGetIOSurface(again) == surf);
            pb = again;
            if (t) dev->destroy(t);
            CFRelease(surf);
        }
        // Three frames through the encoder.
        __block int outputs = 0, failures = 0;
        for (int f = 0; f < 3; ++f) {
            OSStatus r = VTCompressionSessionEncodeFrameWithOutputHandler(s, pb, CMTimeMake(f, 60), CMTimeMake(1, 60), nullptr, nullptr,
                                                                          ^(OSStatus status, VTEncodeInfoFlags, CMSampleBufferRef sb) { if (status == noErr && sb) outputs++; else failures++; });
            if (r != noErr) { printf("  encode: FAILED %d\n", int(r)); failures++; break; }
        }
        VTCompressionSessionCompleteFrames(s, kCMTimeInvalid);
        printf("  encode 3 frames: outputs=%d failures=%d\n", outputs, failures);
        CVPixelBufferRelease(pb);
        VTCompressionSessionInvalidate(s);
        CFRelease(s);
    }
    printf("\nbackend errors=%u\n", dev->errorCount());
    return 0;
}

// ---------------------------------------------------------------------------------------------------------
// run
// ---------------------------------------------------------------------------------------------------------
enum class Path { Readback, Bgra, Yuv8, Yuv10, RgbaF16 };
const char* pathName(Path p) { return p == Path::Readback ? "readback" : p == Path::Bgra ? "bgra" : p == Path::Yuv8 ? "yuv8" : p == Path::Yuv10 ? "yuv10" : "rgbaf16"; }
// Paths whose surface is one RGB plane the final pass renders into (the encoder converts).
bool rgbSurface(Path p) { return p == Path::Bgra || p == Path::RgbaF16; }

struct FrameTimes {
    double record = 0, waitGpu = 0, copy = 0, encodeCall = 0, check = 0;
    double gpuProduce = 0, gpuAfter = 0, gpuFrame = 0, renderWall = 0;
};

struct Pending {
    uint64_t serial;
    uint32_t frame, slot;
    CVPixelBufferRef pb;           // bgra / yuv: the surface the GPU wrote; readback: null (acquired at hand-off)
    std::vector<uint8_t> refRgba;  // --check-surface with the w3d source
};

int cmdRun(int argc, char** argv) {
    const std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    const std::string listPath = app::argValue(argc, argv, "--list", "w3d.bin");
    const std::string source = app::argValue(argc, argv, "--source", "cheap");
    const std::string pathArg = app::argValue(argc, argv, "--path", "bgra");
    const std::string handoff = app::argValue(argc, argv, "--handoff", "sync");
    const std::string outPath = app::argValue(argc, argv, "--out", "");
    const std::string jsonPath = app::argValue(argc, argv, "--json", "");
    const std::string tag = app::argValue(argc, argv, "--tag", "");
    uint32_t W = 1920, H = 1080;
    if (!parseSize(app::argValue(argc, argv, "--size", "1920x1080"), W, H)) return 2;
    const uint32_t N = uint32_t(atoi(app::argValue(argc, argv, "--frames", "120")));
    const uint32_t reps = uint32_t(atoi(app::argValue(argc, argv, "--reps", "1")));
    const uint32_t K = uint32_t(atoi(app::argValue(argc, argv, "--sources", "16")));
    const uint32_t first = uint32_t(atoi(app::argValue(argc, argv, "--first", "0")));
    const bool async = handoff == "async";
    const uint32_t depth = async ? std::max(1, atoi(app::argValue(argc, argv, "--depth", "3"))) : 1;
    const bool noEncode = app::argFlag(argc, argv, "--no-encode");
    const bool verify = app::argFlag(argc, argv, "--verify");
    const bool checkSurface = app::argFlag(argc, argv, "--check-surface");
    const bool unsafeEarly = app::argFlag(argc, argv, "--unsafe-early");
    const uint32_t unsafeRing = uint32_t(atoi(app::argValue(argc, argv, "--unsafe-ring", "0")));
    const bool inter16 = std::string(app::argValue(argc, argv, "--inter", "rgba8")) == "f16";
    Path path;
    if (pathArg == "readback") path = Path::Readback;
    else if (pathArg == "bgra") path = Path::Bgra;
    else if (pathArg == "yuv8") path = Path::Yuv8;
    else if (pathArg == "yuv10") path = Path::Yuv10;
    else if (pathArg == "rgbaf16") path = Path::RgbaF16;
    else { fprintf(stderr, "unknown --path\n"); return 2; }
    const bool zeroCopy = path != Path::Readback;
    if ((unsafeEarly || unsafeRing) && !zeroCopy) { fprintf(stderr, "the unsafe controls apply to the zero-copy paths\n"); return 2; }
    if (checkSurface && source == "w3d" && async) { fprintf(stderr, "--check-surface with --source w3d needs --handoff sync\n"); return 2; }
    if (inter16 && (checkSurface || verify)) { fprintf(stderr, "--inter f16 has no exact 8-bit reference; drop --check-surface/--verify\n"); return 2; }

    enc::EncoderConfig ecfg;
    ecfg.width = W;
    ecfg.height = H;
    ecfg.input = path == Path::Yuv8 ? SurfaceKind::YUV420_8 : path == Path::Yuv10 ? SurfaceKind::YUV420_10 : path == Path::RgbaF16 ? SurfaceKind::RGBA16F : SurfaceKind::BGRA8;
    ecfg.tenBit = path == Path::Yuv10 || path == Path::RgbaF16;
    if (path == Path::RgbaF16 && checkSurface) { fprintf(stderr, "--check-surface reads 8-bit and Y'CbCr surfaces only\n"); return 2; }
    ecfg.compressed = app::argFlag(argc, argv, "--compressed");
    if (ecfg.compressed && (path == Path::Readback || checkSurface)) { fprintf(stderr, "--compressed surfaces are GPU-only: not with readback or --check-surface\n"); return 2; }
    ecfg.quality = atof(app::argValue(argc, argv, "--quality", "0"));
    ecfg.bitrateMbps = atof(app::argValue(argc, argv, "--bitrate", "0"));
    if (ecfg.quality == 0 && ecfg.bitrateMbps == 0) ecfg.bitrateMbps = W >= 3840 ? 160 : 40;
    ecfg.keepStream = verify || !outPath.empty();
    ecfg.ownPool = std::string(app::argValue(argc, argv, "--pool", "session")) == "own";

    w3d::DisplayList list;
    std::string err;
    if (!w3d::load(list, listPath, &err)) { fprintf(stderr, "cannot load %s: %s\n", listPath.c_str(), err.c_str()); return 2; }
    rhi::DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    // GPU timing makes the renderer wait for each submission: off when frames overlap (async) and for the early hand-off control.
    dopt.timestamps = !async && !unsafeEarly;
    auto dev = rhi::createMetal4Device(dopt);
    app::ShaderLib lib(dev.get(), shaderDir, "metal");
    EncGpu gpu(dev.get(), &lib);

    RenderOptions ropt;
    ropt.width = W;
    ropt.height = H;
    ropt.steps = 1;
    if (!parseTechnique(app::argValue(argc, argv, "--technique", "abuf"), ropt.technique)) return 2;
    Renderer renderer(dev.get(), &lib, &list, ropt);
    if (!renderer.ok() || dev->errorCount()) { fprintf(stderr, "renderer setup failed\n"); return 1; }

    // Cheap source: K rendered frames, kept as textures and on the CPU (the reference).
    std::vector<rhi::Texture*> srcTex;
    std::vector<rhi::BindGroup*> srcGroup;
    std::vector<std::vector<uint8_t>> srcRgba;
    if (source == "cheap") {
        for (uint32_t k = 0; k < K; ++k) {
            FrameOutput out;
            FrameStats st;
            if (!renderer.renderFrame((first + k) % list.header.frameCount, out, st)) return 1;
            rhi::Texture* t = dev->createTexture({rhi::Format::RGBA8Unorm, W, H, 1, rhi::kTexSampled | rhi::kTexCopyDst, "cheap source"});
            dev->writeTexture(t, out.rgba8.data(), W * 4);
            srcTex.push_back(t);
            srcGroup.push_back(gpu.group(t));
            srcRgba.push_back(std::move(out.rgba8));
        }
    } else if (source != "w3d") { fprintf(stderr, "unknown --source\n"); return 2; }

    // Targets that are not surfaces.
    const uint32_t rowBytes = (W * 4 + 255) / 256 * 256;
    rhi::Texture* finalT = nullptr;      // readback: the final target
    rhi::Texture* inter = nullptr;       // yuv: the final pass's output, input of the conversion
    rhi::BindGroup* interGroup = nullptr;
    std::vector<rhi::Buffer*> rb;
    std::vector<const uint8_t*> rbPtr;
    if (path == Path::Readback) {
        finalT = dev->createTexture({rhi::Format::BGRA8Unorm, W, H, 1, rhi::kTexRenderAttachment | rhi::kTexCopySrc, "final BGRA"});
        for (uint32_t i = 0; i < depth; ++i) {
            rb.push_back(dev->createBuffer({uint64_t(rowBytes) * H, rhi::kBufReadback | rhi::kBufCopyDst, "readback"}));
            rbPtr.push_back(static_cast<const uint8_t*>(dev->mapRead(rb.back())));
        }
    } else if (!rgbSurface(path)) {
        // --inter f16: the final pass writes half-float so a 10-bit conversion has more than 8 bits to work from (an
        // HDR master needs it); the default rgba8 keeps the surface check exact against the 8-bit reference.
        rhi::Format f = inter16 ? rhi::Format::RGBA16Float : rhi::Format::RGBA8Unorm;
        inter = dev->createTexture({f, W, H, 1, rhi::kTexRenderAttachment | rhi::kTexSampled, "intermediate"});
        interGroup = gpu.group(inter);
    }
    printf("backend=%s adapter=\"%s\" source=%s path=%s size=%ux%u frames=%u reps=%u handoff=%s depth=%u pool=%s encode=%s rate=%s%.2f\n", dev->caps().backend.c_str(),
           dev->caps().adapter.c_str(), source.c_str(), pathName(path), W, H, N, reps, handoff.c_str(), depth, ecfg.ownPool ? "own" : "session", noEncode ? "off" : "on",
           ecfg.quality > 0 ? "quality=" : "Mbps=", ecfg.quality > 0 ? ecfg.quality : ecfg.bitrateMbps);

    FILE* jf = jsonPath.empty() ? nullptr : fopen(jsonPath.c_str(), "a");
    Spread fpsAll, cpuAll, svcAll, utilAll;
    std::map<std::string, Spread> stage;
    uint64_t lastHash = 0;
    size_t surfaces = 0;
    CheckResult checkTotal;
    uint64_t checkedFrames = 0;
    bool ok = true;

    for (uint32_t rep = 0; rep < reps; ++rep) {
        enc::Encoder encoder(ecfg);
        if (!encoder.ok()) return 1;
        if (rep == 0)
            printf("encoder: %s id=%s profile=%s reordering=%s\n  encoder pixel attributes: %s\n  pool attributes: %s\n", encoder.describe().c_str(), encoder.encoderId.c_str(),
                   encoder.profile.c_str(), encoder.allowReordering.c_str(), encoder.encoderPixelAttrs.c_str(), encoder.poolAttrs.c_str());
        if (!encoder.usingHardware) { fprintf(stderr, "the hardware encoder is not in use\n"); return 1; }
        encoder.records.resize(N);
        SurfaceCache cache(dev.get(), ecfg.input, W, H);
        std::vector<FrameTimes> times(N);
        std::vector<CVPixelBufferRef> ring;
        for (uint32_t i = 0; i < unsafeRing; ++i) ring.push_back(encoder.acquire());

        std::mutex m;
        std::condition_variable cv;
        std::deque<Pending> pending;
        uint32_t inflight = 0;
        double importMs = 0;
        std::atomic<double> lastHandoff{0};

        // Hand-off of one finished frame. Runs on the render thread (sync, unsafe-early) or on the device's completion
        // thread (async); never calls the device.
        auto doHandoff = [&](Pending& p) {
            FrameTimes& ft = times[p.frame];
            CVPixelBufferRef pb = p.pb;
            if (path == Path::Readback) {
                pb = encoder.acquire();
                double t0 = enc::nowMs();
                CVPixelBufferLockBaseAddress(pb, 0);
                uint8_t* dst = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pb));
                size_t dstRow = CVPixelBufferGetBytesPerRow(pb);
                const uint8_t* src = rbPtr[p.slot];
                for (uint32_t y = 0; y < H; ++y) memcpy(dst + y * dstRow, src + size_t(y) * rowBytes, size_t(W) * 4);
                CVPixelBufferUnlockBaseAddress(pb, 0);
                ft.copy = enc::nowMs() - t0;
            }
            if (checkSurface) {
                double t0 = enc::nowMs();
                std::vector<uint8_t> stamped;
                const std::vector<uint8_t>* ref = &p.refRgba;
                if (source == "cheap") { stampCpu(srcRgba[p.frame % K].data(), W, H, p.frame, stamped); ref = &stamped; }
                CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
                CheckResult r;
                if (path == Path::Yuv8 || path == Path::Yuv10) {
                    YuvRef yr;
                    convertCpu(ref->data(), W, H, path == Path::Yuv10 ? 10 : 8, yr);
                    r = checkYuv(pb, yr);
                } else {
                    r = checkBgra(static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pb)), CVPixelBufferGetBytesPerRow(pb), *ref, W, H);
                }
                CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
                checkTotal.differing += r.differing;
                checkTotal.over1 += r.over1;
                checkTotal.maxDiff = std::max(checkTotal.maxDiff, r.maxDiff);
                checkedFrames++;
                ft.check = enc::nowMs() - t0;
            }
            double t0 = enc::nowMs();
            if (!noEncode) encoder.encode(pb, p.frame, t0);
            else encoder.records[p.frame].handoffMs = t0 - encoder.nowOrigin;
            double t1 = enc::nowMs();
            ft.encodeCall = t1 - t0;
            lastHandoff = t1;
            if (unsafeRing == 0) CVPixelBufferRelease(pb);   // the ring keeps its own references
        };
        auto handoffUpTo = [&](uint64_t serial) {
            for (;;) {
                Pending p;
                {
                    std::lock_guard<std::mutex> lock(m);
                    if (pending.empty() || pending.front().serial > serial) return;
                    p = std::move(pending.front());
                    pending.pop_front();
                }
                doHandoff(p);
                {
                    std::lock_guard<std::mutex> lock(m);
                    inflight--;
                }
                cv.notify_all();
            }
        };

        GpuUtilSampler util;
        util.start();
        const double cpu0 = processCpuMs(), svc0 = serviceCpuMs("VTEncoderXPCService");
        const double t0 = enc::nowMs();
        encoder.nowOrigin = t0;
        for (uint32_t f = 0; f < N; ++f) {
            {
                std::unique_lock<std::mutex> lock(m);
                cv.wait(lock, [&] { return inflight < depth; });
            }
            FrameTimes& ft = times[f];
            const double fs = enc::nowMs();
            Pending p{};
            p.frame = f;
            p.slot = f % depth;
            rhi::Texture* target = finalT;
            SurfaceTextures st;
            if (zeroCopy) {
                p.pb = unsafeRing ? ring[f % unsafeRing] : encoder.acquire();
                if (!p.pb) return 1;
                st = cache.get(p.pb, &importMs);
                target = rgbSurface(path) ? st.plane[0] : inter;
            }
            if (checkSurface && source == "w3d") {
                FrameOutput out;
                FrameStats rs;
                renderer.renderFrame((first + f) % list.header.frameCount, out, rs);
                p.refRgba = std::move(out.rgba8);
            }
            // What follows the producing pass in the same submission.
            auto after = [&](rhi::CommandEncoder* e) {
                if (path == Path::Readback) e->copyTextureToBuffer(finalT, rb[p.slot], 0, rowBytes);
                else if (!rgbSurface(path)) {
                    const bool ten = path == Path::Yuv10;
                    gpu.pass(e, ten ? "fsLuma10" : "fsLuma8", st.plane[0], interGroup, f);
                    gpu.pass(e, ten ? "fsChroma10" : "fsChroma8", st.plane[1], interGroup, f);
                }
            };
            if (source == "cheap") {
                rhi::CommandEncoder* e = dev->beginCommands();
                e->writeTimestamp(0);
                gpu.pass(e, "fsStamp", target, srcGroup[f % K], f);
                e->writeTimestamp(1);
                after(e);
                e->writeTimestamp(2);
                p.serial = dev->submit(e);
            } else {
                FrameStats rs;
                const double r0 = enc::nowMs();
                p.serial = renderer.renderFrameInto((first + f) % list.header.frameCount, target, after, rs);
                ft.renderWall = enc::nowMs() - r0;
                if (!p.serial) { fprintf(stderr, "render failed at frame %u\n", f); return 1; }
                ft.gpuFrame = rs.gpuMsTotal;
                ft.gpuProduce = rs.gpuMs.count("final") ? rs.gpuMs["final"] : 0;
                ft.gpuAfter = rs.gpuMs.count("handoff") ? rs.gpuMs["handoff"] : 0;
            }
            ft.record = enc::nowMs() - fs;
            {
                std::lock_guard<std::mutex> lock(m);
                pending.push_back(std::move(p));
                inflight++;
            }
            const uint64_t serial = pending.back().serial;
            if (unsafeEarly) {
                handoffUpTo(serial);   // control: hand the surface over before the GPU finished writing it
            } else if (async) {
                dev->notifyCompleted(serial, [&handoffUpTo, serial] { handoffUpTo(serial); });
            } else {
                const double w0 = enc::nowMs();
                dev->wait(serial);
                ft.waitGpu = enc::nowMs() - w0;
                if (source == "cheap" && dev->caps().timestamps) {
                    uint64_t ts[3] = {};
                    if (dev->readTimestamps(ts)) {
                        ft.gpuProduce = double(ts[1] - ts[0]) * 1e-6;
                        ft.gpuAfter = double(ts[2] - ts[1]) * 1e-6;
                        ft.gpuFrame = double(ts[2] - ts[0]) * 1e-6;
                    }
                }
                handoffUpTo(serial);
            }
        }
        {
            std::unique_lock<std::mutex> lock(m);
            cv.wait(lock, [&] { return inflight == 0; });
        }
        if (!noEncode) encoder.finish();
        const double t1 = enc::nowMs();
        const double gpuUtil = util.stop();
        for (CVPixelBufferRef pb : ring) CVPixelBufferRelease(pb);
        const double cpu = processCpuMs() - cpu0, svc = serviceCpuMs("VTEncoderXPCService") - svc0;
        const double end = noEncode ? lastHandoff.load() : t1;
        const double fps = N / ((end - t0) * 1e-3);
        surfaces = cache.size();
        const bool encOk = noEncode || (encoder.framesOut == N && encoder.errors == 0);
        ok = ok && encOk && dev->errorCount() == 0;
        if (ecfg.keepStream) lastHash = fnv(encoder.stream.data(), encoder.stream.size());
        // Latency from hand-off to encoded output, and the encoder's own pace.
        Spread lat;
        for (uint32_t f = 8; f < N && !noEncode; ++f) lat.add(encoder.records[f].outputMs - encoder.records[f].handoffMs);
        printf("rep %u: fps=%.1f wall=%.1f ms cpu=%.2f ms/frame encoderService=%.2f ms/frame gpuUtil=%.0f%% surfaces=%zu import=%.2f ms frames out=%u bytes=%" PRIu64
               " latency(handoff->output)=%s ms streamHash=%016" PRIx64 " errors=%u%s\n",
               rep, fps, end - t0, cpu / N, svc / N, gpuUtil, surfaces, importMs, encoder.framesOut.load(), encoder.bytesOut.load(), lat.str(1).c_str(), lastHash, dev->errorCount(),
               encOk ? "" : " ENCODE INCOMPLETE");
        if (rep > 0 || reps == 1) {
            fpsAll.add(fps);
            cpuAll.add(cpu / N);
            svcAll.add(svc / N);
            utilAll.add(gpuUtil);
            for (uint32_t f = 8; f < N; ++f) {
                const FrameTimes& t = times[f];
                stage["cpu record+submit"].add(t.record);
                if (!async) stage["cpu wait gpu"].add(t.waitGpu);
                if (path == Path::Readback) stage["cpu copy"].add(t.copy);
                stage[noEncode ? "cpu handoff (no encode)" : "cpu encode call"].add(t.encodeCall);
                if (dev->caps().timestamps) {
                    stage["gpu produce"].add(t.gpuProduce);
                    if (!rgbSurface(path)) stage[path == Path::Readback ? "gpu readback copy" : "gpu convert"].add(t.gpuAfter);
                    stage["gpu frame"].add(t.gpuFrame);
                }
                if (source == "w3d") stage["render wall"].add(t.renderWall);
                if (!noEncode) stage["latency"].add(encoder.records[f].outputMs - encoder.records[f].handoffMs);
            }
        }
        if (jf) {
            fprintf(jf, "{\"tag\":\"%s\",\"source\":\"%s\",\"path\":\"%s\",\"w\":%u,\"h\":%u,\"frames\":%u,\"rep\":%u,\"handoff\":\"%s\",\"depth\":%u,\"pool\":\"%s\",\"encode\":%d,"
                        "\"fps\":%.2f,\"cpuMsPerFrame\":%.3f,\"serviceMsPerFrame\":%.3f,\"gpuUtil\":%.1f,\"compressed\":%d,\"surfaces\":%zu,\"bytes\":%" PRIu64 ",\"errors\":%u,\"adapter\":\"%s\"}\n",
                    tag.c_str(), source.c_str(), pathName(path), W, H, N, rep, handoff.c_str(), depth, ecfg.ownPool ? "own" : "session", int(!noEncode), fps, cpu / N, svc / N,
                    gpuUtil, int(ecfg.compressed), surfaces, encoder.bytesOut.load(), dev->errorCount(), dev->caps().adapter.c_str());
        }
        if (!outPath.empty() && rep == reps - 1) {
            FILE* f = fopen(outPath.c_str(), "wb");
            if (f) { fwrite(encoder.stream.data(), 1, encoder.stream.size(), f); fclose(f); }
        }
    }
    if (jf) fclose(jf);
    printf("SUMMARY source=%s path=%s%s %ux%u handoff=%s depth=%u encode=%s frames=%u reps(timed)=%u | fps %s | cpu ms/frame %s | encoder service ms/frame %s | gpu util %% %s | surfaces=%zu\n",
           source.c_str(), pathName(path), ecfg.compressed ? "+lossless" : "", W, H, handoff.c_str(), depth, noEncode ? "off" : "on", N, fpsAll.n, fpsAll.str(1).c_str(), cpuAll.str(2).c_str(),
           svcAll.str(2).c_str(), utilAll.str(0).c_str(), surfaces);
    for (auto& [name, s] : stage) printf("  %-24s %s ms (n=%u)\n", name.c_str(), s.str(3).c_str(), s.n);
    if (checkSurface)
        printf("SURFACE CHECK frames=%" PRIu64 " differing=%" PRIu64 " over1=%" PRIu64 " max=%d %s\n", checkedFrames, checkTotal.differing, checkTotal.over1, checkTotal.maxDiff,
               checkTotal.over1 == 0 ? "PASS" : "FAIL");
    printf("errors=%u %s\n", dev->errorCount(), ok ? "RUN OK" : "RUN FAILED");
    if (!ok) return 1;

    if (verify) {
        // Decode what was encoded and compare every frame with its source.
        if (outPath.empty()) { fprintf(stderr, "--verify needs --out\n"); return 2; }
        const bool ten = ecfg.tenBit;
        std::string cmd = "ffmpeg -v error -f hevc -i '" + outPath + "' -f rawvideo -pix_fmt " + (ten ? "p010le" : "nv12") + " -";
        FILE* dec = popen(cmd.c_str(), "r");
        if (!dec) { fprintf(stderr, "cannot run ffmpeg\n"); return 1; }
        const size_t bpc = ten ? 2 : 1;
        const size_t frameBytes = size_t(W) * H * 3 / 2 * bpc;
        std::vector<uint8_t> buf(frameBytes);
        const int bits = ten ? 10 : 8;
        const double peak = ten ? 1023.0 : 255.0;
        // References for frames f-1, f, f+1.
        std::map<uint32_t, YuvRef> refs;
        auto reference = [&](uint32_t f) -> const YuvRef& {
            auto it = refs.find(f);
            if (it != refs.end()) return it->second;
            std::vector<uint8_t> rgba;
            if (source == "cheap") stampCpu(srcRgba[f % K].data(), W, H, f, rgba);
            else {
                FrameOutput out;
                FrameStats rs;
                renderer.renderFrame((first + f) % list.header.frameCount, out, rs);
                rgba = std::move(out.rgba8);
            }
            YuvRef& r = refs[f];
            convertCpu(rgba.data(), W, H, bits, r);
            return r;
        };
        Spread psnrY, psnrCb, psnrCr;
        uint32_t decoded = 0, barcodeOk = 0, barcodeBad = 0, stale = 0, tornBands = 0, nearerNeighbour = 0;
        std::vector<uint16_t> Y(size_t(W) * H), Cb(size_t(W / 2) * (H / 2)), Cr(Cb.size());
        const uint32_t bands = 8;
        uint64_t decodedHash = 1469598103934665603ull;
        while (fread(buf.data(), 1, frameBytes, dec) == frameBytes) {
            const uint32_t f = decoded++;
            decodedHash = fnv(buf.data(), buf.size(), decodedHash);
            for (size_t i = 0; i < Y.size(); ++i) Y[i] = ten ? reinterpret_cast<const uint16_t*>(buf.data())[i] >> 6 : buf[i];
            const uint8_t* uv = buf.data() + size_t(W) * H * bpc;
            for (size_t i = 0; i < Cb.size(); ++i) {
                Cb[i] = ten ? reinterpret_cast<const uint16_t*>(uv)[2 * i] >> 6 : uv[2 * i];
                Cr[i] = ten ? reinterpret_cast<const uint16_t*>(uv)[2 * i + 1] >> 6 : uv[2 * i + 1];
            }
            if (f >= N) continue;
            refs.erase(f >= 2 ? f - 2 : ~0u);
            const YuvRef& r = reference(f);
            auto mse = [](const std::vector<uint16_t>& a, const std::vector<uint16_t>& b, size_t from, size_t to) {
                double s = 0;
                for (size_t i = from; i < to; ++i) { double d = double(a[i]) - double(b[i]); s += d * d; }
                return s / double(std::max<size_t>(1, to - from));
            };
            auto psnr = [&](double e) { return e > 0 ? 10.0 * log10(peak * peak / e) : 99.0; };
            psnrY.add(psnr(mse(Y, r.y, 0, Y.size())));
            psnrCb.add(psnr(mse(Cb, r.cb, 0, Cb.size())));
            psnrCr.add(psnr(mse(Cr, r.cr, 0, Cr.size())));
            // Which frame each band of the decoded picture is closest to: its own source, or a neighbour's.
            const YuvRef* nb[2] = {f > 0 ? &reference(f - 1) : nullptr, f + 1 < N ? &reference(f + 1) : nullptr};
            bool nearer = false;
            for (uint32_t b = 0; b < bands; ++b) {
                size_t from = size_t(H) * b / bands * W, to = size_t(H) * (b + 1) / bands * W;
                double own = mse(Y, r.y, from, to);
                for (const YuvRef* n : nb)
                    if (n && mse(Y, n->y, from, to) < own * 0.5) { tornBands++; nearer = true; }
            }
            if (nearer) nearerNeighbour++;
            if (source == "cheap") {
                // Barcode: three strips must all read f.
                const uint32_t strips[3] = {16u, H / 2u - 16u, H - 48u};
                const double mid = ten ? 502.0 : 125.5;
                uint32_t got[3] = {};
                for (int s = 0; s < 3; ++s)
                    for (uint32_t b = 0; b < 16; ++b) {
                        double sum = 0;
                        for (uint32_t y = strips[s] + 8; y < strips[s] + 24; ++y)
                            for (uint32_t x = kCell * (b + 1) + 8; x < kCell * (b + 1) + 24; ++x) sum += Y[size_t(y) * W + x];
                        if (sum / 256.0 > mid) got[s] |= 1u << b;
                    }
                if (got[0] == f && got[1] == f && got[2] == f) barcodeOk++;
                else {
                    barcodeBad++;
                    if (got[0] < f || got[1] < f || got[2] < f) stale++;
                    if (barcodeBad <= 10) printf("  frame %u: barcode strips read %u %u %u\n", f, got[0], got[1], got[2]);
                }
            }
        }
        pclose(dec);
        printf("VERIFY decoded=%u (encoded %u) decodedHash=%016" PRIx64 " | PSNR Y %s Cb %s Cr %s dB | frames nearer a neighbour in some band=%u (bands %u)", decoded, N, decodedHash, psnrY.str(2).c_str(),
               psnrCb.str(2).c_str(), psnrCr.str(2).c_str(), nearerNeighbour, tornBands);
        if (source == "cheap") printf(" | barcode ok=%u wrong=%u stale=%u", barcodeOk, barcodeBad, stale);
        const bool pass = decoded == N && nearerNeighbour == 0 && (source != "cheap" || barcodeBad == 0);
        printf(" | %s\n", pass ? "VERIFY PASS" : "VERIFY FAIL");
        if (!pass) return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    @autoreleasepool {
        std::string cmd = argc > 1 ? argv[1] : "";
        if (cmd == "probe") return cmdProbe(argc, argv);
        if (cmd == "run") return cmdRun(argc, argv);
    }
    fprintf(stderr, "usage: s3enc probe|run ... (see encode/mac/s3enc.mm)\n");
    return 2;
}
