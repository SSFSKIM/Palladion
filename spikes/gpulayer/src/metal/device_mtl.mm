// The Metal 4 backend of palladion/gpu/gpu.h: the device (memory, pipelines, submission, completion, the watchdog).
// Recording is in list_mtl.mm; what both share, and the backend's shape, is in mtl.h.
#include "mtl.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace palladion::gpu::detail::mtl {

NSString* str(const char* s) { return [[NSString alloc] initWithUTF8String:s ? s : ""]; }

void Errors::report(const char* fmt, ...) {
    char text[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    count_.fetch_add(1, std::memory_order_relaxed);
    if (sink)
        sink(text);
    else
        std::fprintf(stderr, "[gpu][metal] %s\n", text);
}

MTLStages mtlStages(uint32_t s) {
    MTLStages m = 0;
    if (s & kStageCompute) m |= MTLStageDispatch;
    if (s & kStageVertex) m |= MTLStageVertex;
    if (s & (kStageFragment | kStageColorTarget | kStageDepthTarget)) m |= MTLStageFragment;
    if (s & kStageCopy) m |= MTLStageBlit;
    if (s & kStageIndirect) m |= MTLStageDispatch | MTLStageVertex;
    return m;
}

void PassNames::add(const char* label) {
    if (!label || !*label || more) return;
    const size_t n = std::strlen(label), at = used + (used ? 2 : 0);
    if (at + n + 1 > sizeof text) {
        more = true;
        return;
    }
    if (used) std::memcpy(text + used, ", ", 2);
    std::memcpy(text + at, label, n + 1);
    used = uint32_t(at + n);
}
void PassNames::add(const PassNames& o) {
    if (o.used) add(o.text);
    more = more || o.more;
}

namespace {

// The stall clock of cpp/rhi's watchdogs (cpp/rhi/src/common.h): time observed with work outstanding and no progress;
// a gap between observations longer than kObservedGap is discounted.
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            return false;
        }
        if (gap <= kObservedGap) stalled_ += gap;
        return stalled_ >= kStallBound;
    }
    Clock::duration stalled() const { return stalled_; }

private:
    bool seen_ = false, outstanding_ = false;
    uint64_t progress_ = 0;
    Clock::time_point last_{};
    Clock::duration stalled_{};
};

// cpp/rhi's stall abort: a diagnostic on stderr that cannot block (a full pipe drops it), then abort().
[[noreturn]] __attribute__((format(printf, 1, 2))) void stallAbort(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    sigset_t sigpipe;
    sigemptyset(&sigpipe);
    sigaddset(&sigpipe, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &sigpipe, nullptr);
    struct stat st{};
    const bool regular = fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode);
    const int flags = regular ? -1 : fcntl(STDERR_FILENO, F_GETFL);
    const bool nonBlocking = flags != -1 && fcntl(STDERR_FILENO, F_SETFL, flags | O_NONBLOCK) != -1;
    if (n > 0 && (regular || nonBlocking))
        (void)!write(STDERR_FILENO, text, std::min<size_t>(size_t(n), sizeof text - 1));
    if (nonBlocking) (void)fcntl(STDERR_FILENO, F_SETFL, flags);
    std::abort();
}

bool envOn(const char* v) {
    const char* x = std::getenv(v);
    return x && std::strcmp(x, "1") == 0;
}

MTLPixelFormat toMtl(Format f) {
    switch (f) {
        case Format::R8Unorm: return MTLPixelFormatR8Unorm;
        case Format::RG8Unorm: return MTLPixelFormatRG8Unorm;
        case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
        case Format::BGRA8Unorm: return MTLPixelFormatBGRA8Unorm;
        case Format::R16Float: return MTLPixelFormatR16Float;
        case Format::RG16Float: return MTLPixelFormatRG16Float;
        case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
        case Format::R32Uint: return MTLPixelFormatR32Uint;
        case Format::R32Float: return MTLPixelFormatR32Float;
        case Format::RG32Float: return MTLPixelFormatRG32Float;
        case Format::RGBA32Float: return MTLPixelFormatRGBA32Float;
        case Format::Depth32Float: return MTLPixelFormatDepth32Float;
        case Format::Undefined: break;
    }
    return MTLPixelFormatInvalid;
}
MTLBlendFactor toMtl(BlendFactor f) {
    switch (f) {
        case BlendFactor::Zero: return MTLBlendFactorZero;
        case BlendFactor::One: return MTLBlendFactorOne;
        case BlendFactor::SrcAlpha: return MTLBlendFactorSourceAlpha;
        case BlendFactor::OneMinusSrcAlpha: break;
    }
    return MTLBlendFactorOneMinusSourceAlpha;
}
MTLCompareFunction toMtl(CompareOp c) {
    switch (c) {
        case CompareOp::Less: return MTLCompareFunctionLess;
        case CompareOp::LessEqual: return MTLCompareFunctionLessEqual;
        case CompareOp::Greater: return MTLCompareFunctionGreater;
        case CompareOp::GreaterEqual: return MTLCompareFunctionGreaterEqual;
        case CompareOp::Equal: return MTLCompareFunctionEqual;
        case CompareOp::Always: break;
    }
    return MTLCompareFunctionAlways;
}

// The buffer indices an entry point's MSL declares ([[buffer(i)]] in its parameter list). Slang names the entry as
// given (-fvk-use-entrypoint-name) on a line that starts with its stage attribute; the parameter list ends at the body.
// found: whether the entry point was found at all.
uint32_t entrySlots(std::string_view msl, const char* entry, bool& found) {
    const std::string name = std::string(" ") + entry + "(";
    found = false;
    for (size_t at = msl.find(name); at != std::string_view::npos; at = msl.find(name, at + 1)) {
        const size_t lineStart = msl.rfind('\n', at);
        const std::string_view line = msl.substr(lineStart == std::string_view::npos ? 0 : lineStart + 1,
                                                 at - (lineStart == std::string_view::npos ? 0 : lineStart + 1));
        if (line.find("[[kernel]]") == std::string_view::npos && line.find("[[vertex]]") == std::string_view::npos &&
            line.find("[[fragment]]") == std::string_view::npos)
            continue;
        found = true;
        const size_t body = msl.find('{', at);
        const std::string_view params = msl.substr(at, body == std::string_view::npos ? std::string_view::npos : body - at);
        uint32_t slots = 0;
        static constexpr std::string_view kBuffer = "[[buffer(";
        for (size_t b = params.find(kBuffer); b != std::string_view::npos; b = params.find(kBuffer, b + 1)) {
            const unsigned long i = std::strtoul(params.data() + b + kBuffer.size(), nullptr, 10);
            slots |= i < 32 ? 1u << i : 0x80000000u;
        }
        return slots;
    }
    return 0;
}

// The 32-bit fill for values whose four bytes differ (Metal's fillBuffer writes one byte value), pushed like any
// dispatch: { device uint* dst; uint count; uint value; } at buffer(0).
constexpr const char* kFill32Msl = R"msl(#include <metal_stdlib>
using namespace metal;
struct PglFill { device uint* dst; uint count; uint value; };
[[kernel]] void pgl_fill32(uint i [[thread_position_in_grid]], constant PglFill* p [[buffer(0)]]) {
    if (i < p->count) p->dst[i] = p->value;
}
)msl";

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Feedback (outcomes, GPU times, notifications): cpp/rhi's Metal backend, one commit per submission
// ---------------------------------------------------------------------------------------------------------------------

void Feedback::fail(SubmitSerial s, const std::string& message) {
    if (failed.emplace(s, message).second) gpuErrors.push_back(message);
}

void Feedback::report(SubmitSerial s) {
    if (s > through) early.insert(s);
    while (early.erase(through + 1)) ++through;
}

// Every serial up to `t` has finished, so the event may stand at `t`: a fault that loses the queue's own signal still
// completes the submission. Metal ignores a value at or below the event's, so the queue's later signal cannot lower it.
void Feedback::raise(SubmitSerial t) {
    if (event && event.signaledValue < t) event.signaledValue = t;
}

// Past the bound: each serial in (through, s] still without an outcome fails, for good.
void Feedback::close(SubmitSerial s) {
    while (through < s) {
        const SubmitSerial x = through + 1;
        fail(x, "submission " + std::to_string(x) + ": its commit feedback did not arrive within " +
                    std::to_string(bound.count()) + " ms, so its outcome is unknown");
        closed.insert(x);
        report(x);
    }
}

// Waits, up to the bound, until every serial up to s has its outcome; then closes those still without. True if any
// serial in (after, s] failed (with `first`, its error). With `firstDecides`, a failure found decides at once.
bool Feedback::outcomes(SubmitSerial after, SubmitSerial s, std::string* first, bool firstDecides) {
    SubmitSerial raiseTo = 0;
    bool hit = false;
    {
        std::unique_lock lock(mutex);
        auto decided = [&] {
            if (through >= s) return true;
            if (!firstDecides) return false;
            const auto f = failed.upper_bound(after);
            return f != failed.end() && f->first <= s;
        };
        if (!decided() && !cv.wait_for(lock, bound, decided)) {
            close(s);
            raiseTo = through;
        }
        const auto f = failed.upper_bound(after);
        hit = f != failed.end() && f->first <= s;
        if (hit && first) *first = f->second;
    }
    if (raiseTo) {
        raise(raiseTo);
        cv.notify_all();
    }
    return hit;
}

// Delivers every pending notification whose serial the event has reached, lowest first. Runs on the listener's serial
// queue only, so notifications go out in serial order whatever order Metal fires the blocks in.
void Feedback::deliver(SubmitSerial reached) {
    for (;;) {
        SubmitSerial s = 0;
        std::vector<std::function<void(SubmitOutcome)>> fns;
        {
            std::lock_guard lock(notesMutex);
            const auto it = notes.begin();
            if (it == notes.end() || it->first > reached) return;
            s = it->first;
            fns = std::move(it->second);
            notes.erase(it);
        }
        const SubmitOutcome o = failedOne(s) ? SubmitOutcome::Failed : SubmitOutcome::Completed;
        for (auto& fn : fns) fn(o);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The device
// ---------------------------------------------------------------------------------------------------------------------

MtlDevice::MtlDevice() = default;

void MtlDevice::operator delete(MtlDevice* d, std::destroying_delete_t) {
    Pool pool;
    d->~MtlDevice();
    ::operator delete(d);
}

bool MtlDevice::init(const DeviceOptions& opt) {
    errors.sink = opt.onError;
    sync = opt.sync;
    device = MTLCreateSystemDefaultDevice();
    if (!device) {
        std::fprintf(stderr, "[gpu][metal] no Metal device in this session\n");
        return false;
    }
    if (![device supportsFamily:MTLGPUFamilyMetal4] || ![device supportsFamily:MTLGPUFamilyApple7]) {
        std::fprintf(stderr, "[gpu][metal] %s is not a Metal 4, Apple7 GPU\n", device.name.UTF8String);
        return false;
    }
    debugLayer = envOn("MTL_DEBUG_LAYER");
    caps_.validation = debugLayer && envOn("MTL_SHADER_VALIDATION");
    if (opt.validation && !caps_.validation)
        std::fprintf(stderr, "[gpu][metal] validation requested, but MTL_DEBUG_LAYER=1 and MTL_SHADER_VALIDATION=1 are "
                             "not both set for this process\n");
    NSError* err = nil;
    queue = [device newMTL4CommandQueue];
    MTL4CompilerDescriptor* cd = [MTL4CompilerDescriptor new];
    // The pipeline cache (cpp/rhi's): the archive the last device wrote is looked up; a serializer captures every
    // pipeline this device builds for the next. Off under shader validation (instrumented binaries do not load again).
    if (opt.pipelineCache && *opt.pipelineCache && !envOn("MTL_SHADER_VALIDATION")) {
        std::string key = device.name.UTF8String;
        key += std::string("-") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
        for (char& c : key)
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '-';
        cachePath = std::string(opt.pipelineCache) + "/pgl-metal-" + key + ".mtl4archive";
        NSURL* url = [NSURL fileURLWithPath:str(cachePath.c_str())];
        if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) {
            archive = [device newArchiveWithURL:url error:&err];
            if (!archive)
                std::fprintf(stderr, "[gpu][metal] pipeline cache unreadable, ignored (error %ld)\n",
                             err ? long(err.code) : 0L);
            err = nil;
            if (archive) {
                taskOptions = [MTL4CompilerTaskOptions new];
                taskOptions.lookupArchives = @[ archive ];
            }
        }
        MTL4PipelineDataSetSerializerDescriptor* sd = [MTL4PipelineDataSetSerializerDescriptor new];
        sd.configuration = MTL4PipelineDataSetSerializerConfigurationCaptureBinaries;
        serializer = [device newPipelineDataSetSerializerWithDescriptor:sd];
        cd.pipelineDataSetSerializer = serializer;
    }
    compiler = [device newCompilerWithDescriptor:cd error:&err];
    residency = [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:&err];
    if (!queue || !compiler || !residency) {
        std::fprintf(stderr, "[gpu][metal] queue, compiler or residency set: %s\n",
                     err ? err.localizedDescription.UTF8String : "failed");
        return false;
    }
    [queue addResidencySet:residency];
    event = [device newSharedEvent];
    feedback->event = event;
    // Each notification drains a pool, whatever Metal runs on the queue around the block.
    listener = [[MTLSharedEventListener alloc]
        initWithDispatchQueue:dispatch_queue_create("palladion.gpu.metal.completion",
                                                    dispatch_queue_attr_make_with_autorelease_frequency(
                                                        DISPATCH_QUEUE_SERIAL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM))];
    fill32.reset(makeComputePipeline({{}, kFill32Msl, "pgl_fill32", {256, 1, 1}}, "pgl fill32"));
    if (!fill32) return false;
    watchdog = std::thread([this] { watch(); });

    caps_.backend = Backend::Metal;
    caps_.adapter = device.name.UTF8String;
    caps_.driverVersion = std::string("macOS ") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String;
    caps_.timestamps = true;  // commit feedback's GPU start and end
    caps_.deviceLocalMapped = true;
    caps_.deviceLocalMappedBytes = device.recommendedMaxWorkingSetSize;
    caps_.sampleCounts = 1u | ([device supportsTextureSampleCount:2] ? 2u : 0u) |
                         ([device supportsTextureSampleCount:4] ? 4u : 0u) |
                         ([device supportsTextureSampleCount:8] ? 8u : 0u);
    caps_.subgroupSize = 32;
    caps_.maxPushBytes = kMaxPushBytes;
    auto yes = [](bool b) { return std::string(b ? "yes" : "no"); };
    auto& m = caps_.manifest;
    m.emplace_back("family.metal4", "yes");
    m.emplace_back("family.apple7", "yes");
    m.emplace_back("family.apple8", yes([device supportsFamily:MTLGPUFamilyApple8]));
    m.emplace_back("family.apple9", yes([device supportsFamily:MTLGPUFamilyApple9]));
    m.emplace_back("family.apple10", yes([device supportsFamily:MTLGPUFamilyApple10]));
    m.emplace_back("argument_buffers.tier", device.argumentBuffersSupport == MTLArgumentBuffersTier2 ? "2" : "1");
    m.emplace_back("unified_memory", yes(device.hasUnifiedMemory));
    m.emplace_back("max_buffer_length", std::to_string(device.maxBufferLength));
    m.emplace_back("recommended_working_set", std::to_string(device.recommendedMaxWorkingSetSize));
    m.emplace_back("max_threadgroup_memory", std::to_string(device.maxThreadgroupMemoryLength));
    m.emplace_back("validation", caps_.validation ? "api+shader" : debugLayer ? "api" : "off");
    m.emplace_back("binding", "argument table: pushed block address at the entry's buffer indices");
    return true;
}

MtlDevice::~MtlDevice() {
    const SubmitSerial last = lastSerial.load();
    if (last) settle(last);
    drainFeedback(last);  // the GPU errors of every submission
    if (watchdog.joinable()) {
        {
            std::lock_guard lock(watchMutex);
            watchStop = true;
        }
        watchCv.notify_all();
        watchdog.join();
    }
    collect();
    {
        // Every submission has completed; what is left is pinned by a list never recycled (its recorder outlived the
        // device, which is the caller's error): released all the same.
        std::lock_guard lock(garbageMutex);
        for (Garbage& g : garbage)
            if (g.cpu) g.cpu();
        garbage.clear();
    }
    for (JoinPending& j : joinPending) joinFree.push_back(j.allocator);
    joinPending.clear();
    savePipelineCache();
    if (!debugLayer) awaitMetalsReleases();
}

// Metal's completion and submission queues drop their holds on the queue, the allocators and the residency set in
// blocks that can run after the completion the destructor saw; a block holding the last reference would deallocate the
// object on Metal's thread with no pool (cpp/rhi's Metal backend found it under load). So the destructor waits, up to
// 2 s, until only the device's own references remain. A hint only: past the bound the device goes on.
void MtlDevice::awaitMetalsReleases() {
    auto count = [](__unsafe_unretained id o) { return o ? CFGetRetainCount((__bridge CFTypeRef)o) : CFIndex(0); };
    auto held = [&] {
        if (count(queue) > 1 || count(residency) > (queue ? 2 : 1)) return true;
        for (__unsafe_unretained id a : joinFree)
            if (count(a) > 1) return true;
        return false;
    };
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (held() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::microseconds(100));
}

void MtlDevice::savePipelineCache() {
    if (!serializer || cachePath.empty()) return;
    // Written beside, then moved over the old archive: a reader never sees half of one.
    NSString* tmp = [NSString stringWithFormat:@"%s.%d.tmp", cachePath.c_str(), getpid()];
    NSError* err = nil;
    const bool written = [serializer serializeAsArchiveAndFlushToURL:[NSURL fileURLWithPath:tmp] error:&err];
    if (!written || std::rename(tmp.UTF8String, cachePath.c_str()) != 0) {
        const long code = written ? long(errno) : err ? long(err.code) : 0L;
        std::remove(tmp.UTF8String);
        std::fprintf(stderr, "[gpu][metal] pipeline cache not saved: %s failed (error %ld)\n",
                     written ? "replacing it" : "writing it", code);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------------------------------------------

void MtlDevice::track(id<MTLAllocation> a) {
    std::lock_guard lock(residencyMutex);
    [residency addAllocation:a];
    residencyDirty = true;
}

void MtlDevice::releaseLater(id<MTLAllocation> allocation, id object, std::function<void()> cpu,
                             const std::atomic<uint32_t>* pins) {
    {
        std::lock_guard lock(garbageMutex);
        garbage.push_back({lastSerial.load(), allocation, object, std::move(cpu), pins});
    }
    collect();
}

void MtlDevice::collect() {
    Pool pool;
    const SubmitSerial done = event.signaledValue;
    std::vector<Garbage> ready;
    {
        std::lock_guard lock(garbageMutex);
        size_t keep = 0;
        for (size_t i = 0; i < garbage.size(); ++i) {
            Garbage& g = garbage[i];
            if (g.serial <= done && (!g.pins || g.pins->load(std::memory_order_acquire) == 0))
                ready.push_back(std::move(g));
            else if (keep != i)
                garbage[keep++] = std::move(g);
            else
                ++keep;
        }
        garbage.resize(keep);
    }
    if (ready.empty()) return;
    {
        std::lock_guard lock(residencyMutex);
        for (const Garbage& g : ready)
            if (g.allocation) {
                [residency removeAllocation:g.allocation];
                residencyDirty = true;
            }
    }
    for (Garbage& g : ready)
        if (g.cpu) g.cpu();
}

Arena* MtlDevice::createArena(const ArenaDesc& d) {
    Pool pool;
    if (d.size == 0 || d.size > device.maxBufferLength) {
        errors.report("arena '%s': %llu bytes (1 to %llu)", d.label, (unsigned long long)d.size,
                      (unsigned long long)device.maxBufferLength);
        return nullptr;
    }
    // Unified memory: shared storage is device memory the CPU maps (Resident, Stream, Readback); Scratch is private.
    // Default CPU cache mode for all (cpp/rhi's choice; write-combined Stream memory is a measurement candidate).
    const MTLResourceOptions o =
        d.memory == Memory::Scratch ? MTLResourceStorageModePrivate : MTLResourceStorageModeShared;
    id<MTLBuffer> b = [device newBufferWithLength:d.size options:o];
    if (!b) {
        errors.report("arena '%s' (%llu bytes): allocation failed", d.label, (unsigned long long)d.size);
        return nullptr;
    }
    if (d.label && *d.label) b.label = str(d.label);
    track(b);
    auto* a = new MtlArena;
    a->desc = d;
    a->buf = b;
    a->cpu = d.memory == Memory::Scratch ? nullptr : static_cast<uint8_t*>(b.contents);
    a->gpu = b.gpuAddress;
    return a;
}

Region* MtlDevice::createRegion(Arena* a, uint64_t offset, uint64_t size, const char* label) {
    if (!a || size == 0 || offset > a->desc.size || size > a->desc.size - offset) {
        errors.report("region '%s': [%llu, +%llu) is not inside its arena", label ? label : "",
                      (unsigned long long)offset, (unsigned long long)size);
        return nullptr;
    }
    auto* r = new RegionBase;
    r->arena = a;
    r->offset = offset;
    r->size = size;
    r->label = label ? label : "";
    r->readback = a->desc.memory == Memory::Readback;
    r->sync.label = r->label;
    return r;
}

Texture* MtlDevice::createTexture(const TextureDesc& d) {
    Pool pool;
    const MTLPixelFormat f = toMtl(d.format);
    if (f == MTLPixelFormatInvalid || !d.width || !d.height || !(d.samples == 1 || d.samples == 4) ||
        (d.samples > 1 && (d.usage & kTexStorage))) {
        errors.report("texture '%s': format, size, sample count or usage not allowed", d.label);
        return nullptr;
    }
    MTLTextureDescriptor* td = [MTLTextureDescriptor new];
    td.textureType = d.samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
    td.pixelFormat = f;
    td.width = d.width;
    td.height = d.height;
    td.sampleCount = d.samples;
    MTLTextureUsage u = 0;
    if (d.usage & (kTexSampled | kTexStorage)) u |= MTLTextureUsageShaderRead;
    if (d.usage & kTexStorage) u |= MTLTextureUsageShaderWrite;
    if (d.usage & (kTexColorTarget | kTexDepthTarget)) u |= MTLTextureUsageRenderTarget;
    td.usage = u;
    td.storageMode = MTLStorageModePrivate;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    if (!tex) {
        errors.report("texture '%s': creation failed", d.label);
        return nullptr;
    }
    if (d.label && *d.label) tex.label = str(d.label);
    track(tex);
    auto* t = new MtlTexture;
    t->desc = d;
    t->tex = tex;
    t->sync.label = d.label;
    // One resource id serves every access: the shader's type (texture2d<T, access::...>) says how it is used.
    const uint64_t id = tex.gpuResourceID._impl;
    t->sampled = (d.usage & kTexSampled) ? id : 0;
    t->storage = (d.usage & kTexStorage) ? id : 0;
    return t;
}

Sampler* MtlDevice::createSampler(const SamplerDesc& d) {
    Pool pool;
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = d.minFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    sd.magFilter = d.magFilter == Filter::Linear ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
    const MTLSamplerAddressMode m =
        d.address == AddressMode::Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
    sd.sAddressMode = m;
    sd.tAddressMode = m;
    sd.rAddressMode = m;
    sd.supportArgumentBuffers = YES;  // reached through its resource id
    if (d.label && *d.label) sd.label = str(d.label);
    id<MTLSamplerState> st = [device newSamplerStateWithDescriptor:sd];
    if (!st) {
        errors.report("sampler '%s': creation failed", d.label);
        return nullptr;
    }
    auto* s = new MtlSampler;
    s->state = st;
    s->handle = st.gpuResourceID._impl;
    return s;
}

void MtlDevice::destroy(Arena* a) {
    if (!a) return;
    auto* x = static_cast<MtlArena*>(a);
    id<MTLBuffer> b = x->buf;
    releaseLater(b, b, [x] { delete x; });
}
void MtlDevice::destroy(Region* r) {
    if (!r) return;
    auto* x = static_cast<RegionBase*>(r);
    releaseLater(nil, nil, [x] { delete x; }, &x->sync.pins);
}
void MtlDevice::destroy(Texture* t) {
    if (!t) return;
    auto* x = static_cast<MtlTexture*>(t);
    if (x->held) {
        errors.report("destroy: texture '%s' is handed off (take it back first)", t->desc.label);
        return;
    }
    id<MTLTexture> tex = x->tex;
    releaseLater(tex, tex, [x] { delete x; }, &x->sync.pins);
}
void MtlDevice::destroy(Sampler* s) {
    if (!s) return;
    auto* x = static_cast<MtlSampler*>(s);
    id<MTLSamplerState> st = x->state;
    releaseLater(nil, st, [x] { delete x; });
}
void MtlDevice::destroy(ComputePipeline* p) {
    if (!p) return;
    auto* x = static_cast<MtlComputePipeline*>(p);
    id<MTLComputePipelineState> st = x->state;
    releaseLater(nil, st, [x] { delete x; });
}
void MtlDevice::destroy(RenderPipeline* p) {
    if (!p) return;
    auto* x = static_cast<MtlRenderPipeline*>(p);
    id<MTLRenderPipelineState> st = x->state;
    releaseLater(nil, st, [x] { delete x; });
}

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------------------------------------------------

// One library per distinct MSL text (a module's entry points share it).
id<MTLLibrary> MtlDevice::library(std::string_view msl, const char* label) {
    std::lock_guard lock(libraryMutex);
    std::string key(msl);
    if (auto it = libraries.find(key); it != libraries.end()) return it->second;
    MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
    ld.source = [[NSString alloc] initWithBytes:msl.data() length:msl.size() encoding:NSUTF8StringEncoding];
    MTLCompileOptions* co = [MTLCompileOptions new];
    co.mathMode = MTLMathModeSafe;  // results must not depend on reassociation (cpp/rhi's options)
    co.preserveInvariance = YES;
    ld.options = co;
    ld.name = str(label);
    NSError* err = nil;
    id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
    if (!lib) {
        errors.report("shader '%s' does not compile: %s", label, err ? err.localizedDescription.UTF8String : "unknown");
        return nil;
    }
    libraries.emplace(std::move(key), lib);
    return lib;
}

MtlComputePipeline* MtlDevice::makeComputePipeline(const ShaderCode& code, const char* label) {
    Pool pool;
    if (code.msl.empty() || !code.entry || !*code.entry) {
        errors.report("compute pipeline '%s': no Metal Shading Language or entry point", label);
        return nullptr;
    }
    bool found = false;
    const uint32_t slots = entrySlots(code.msl, code.entry, found);
    if (!found) {
        errors.report("compute pipeline '%s': no kernel '%s' in its MSL", label, code.entry);
        return nullptr;
    }
    if (slots >> kTableSlots) {
        errors.report("compute pipeline '%s': entry '%s' declares a buffer index of %u or more", label, code.entry,
                      kTableSlots);
        return nullptr;
    }
    id<MTLLibrary> lib = library(code.msl, label);
    if (!lib) return nullptr;
    MTL4LibraryFunctionDescriptor* fn = [MTL4LibraryFunctionDescriptor new];
    fn.library = lib;
    fn.name = str(code.entry);
    MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
    pd.computeFunctionDescriptor = fn;
    if (label && *label) pd.label = str(label);
    NSError* err = nil;
    id<MTLComputePipelineState> state = [compiler newComputePipelineStateWithDescriptor:pd
                                                                   compilerTaskOptions:taskOptions
                                                                                 error:&err];
    if (!state) {
        errors.report("compute pipeline '%s' rejected: %s", label, err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    const uint64_t threads = uint64_t(code.threads[0]) * code.threads[1] * code.threads[2];
    if (threads == 0 || threads > state.maxTotalThreadsPerThreadgroup) {
        errors.report("compute pipeline '%s': %llu threads per group (the pipeline allows %lu)", label,
                      (unsigned long long)threads, (unsigned long)state.maxTotalThreadsPerThreadgroup);
        return nullptr;
    }
    auto* p = new MtlComputePipeline;
    p->state = state;
    p->threads = MTLSizeMake(code.threads[0], code.threads[1], code.threads[2]);
    p->slots = slots;
    return p;
}

ComputePipeline* MtlDevice::createComputePipeline(const ComputePipelineDesc& d) {
    return makeComputePipeline(d.code, d.label);
}

RenderPipeline* MtlDevice::createRenderPipeline(const RenderPipelineDesc& d) {
    Pool pool;
    const bool hasFragment = d.fragment.entry && *d.fragment.entry;
    bool vfound = false, ffound = !hasFragment;
    const uint32_t vslots = entrySlots(d.vertex.msl, d.vertex.entry, vfound);
    const uint32_t fslots = hasFragment ? entrySlots(d.fragment.msl, d.fragment.entry, ffound) : 0;
    if (!vfound || !ffound || ((vslots | fslots) >> kTableSlots) || d.colors.size() > 8 ||
        !(d.samples == 1 || d.samples == 4)) {
        errors.report("render pipeline '%s': entry points not found, a buffer index of %u or more, more than 8 colour "
                      "targets, or a sample count other than 1 or 4",
                      d.label, kTableSlots);
        return nullptr;
    }
    id<MTLLibrary> vlib = library(d.vertex.msl, d.label);
    id<MTLLibrary> flib = hasFragment ? library(d.fragment.msl, d.label) : nil;
    if (!vlib || (hasFragment && !flib)) return nullptr;
    MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
    if (d.label && *d.label) pd.label = str(d.label);
    MTL4LibraryFunctionDescriptor* vf = [MTL4LibraryFunctionDescriptor new];
    vf.library = vlib;
    vf.name = str(d.vertex.entry);
    pd.vertexFunctionDescriptor = vf;
    if (hasFragment) {
        MTL4LibraryFunctionDescriptor* ff = [MTL4LibraryFunctionDescriptor new];
        ff.library = flib;
        ff.name = str(d.fragment.entry);
        pd.fragmentFunctionDescriptor = ff;
    }
    pd.rasterSampleCount = d.samples;
    pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    for (size_t i = 0; i < d.colors.size(); ++i) {
        const ColorTarget& c = d.colors[i];
        MTL4RenderPipelineColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.pixelFormat = toMtl(c.format);
        a.blendingState = c.blend ? MTL4BlendStateEnabled : MTL4BlendStateDisabled;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = toMtl(c.src);
        a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = toMtl(c.dst);
        a.rgbBlendOperation = a.alphaBlendOperation = MTLBlendOperationAdd;
        MTLColorWriteMask wm = MTLColorWriteMaskNone;
        if (c.writeMask & 1) wm |= MTLColorWriteMaskRed;
        if (c.writeMask & 2) wm |= MTLColorWriteMaskGreen;
        if (c.writeMask & 4) wm |= MTLColorWriteMaskBlue;
        if (c.writeMask & 8) wm |= MTLColorWriteMaskAlpha;
        a.writeMask = wm;
    }
    NSError* err = nil;
    id<MTLRenderPipelineState> state = [compiler newRenderPipelineStateWithDescriptor:pd
                                                                 compilerTaskOptions:taskOptions
                                                                               error:&err];
    if (!state) {
        errors.report("render pipeline '%s' rejected: %s", d.label, err ? err.localizedDescription.UTF8String : "unknown");
        return nullptr;
    }
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    if (d.depth != Format::Undefined) {
        dd.depthCompareFunction = toMtl(d.depthCompare);
        dd.depthWriteEnabled = d.depthWrite;
    }
    auto* p = new MtlRenderPipeline;
    p->state = state;
    p->depth = [device newDepthStencilStateWithDescriptor:dd];
    p->cull = d.cull == CullMode::None ? MTLCullModeNone : d.cull == CullMode::Back ? MTLCullModeBack : MTLCullModeFront;
    p->slots = vslots | fslots;
    return p;
}

std::unique_ptr<Recorder> MtlDevice::createRecorder() {
    Pool pool;
    auto r = std::make_unique<MtlRecorder>(this);
    if (!r->table) return nullptr;
    return r;
}

// ---------------------------------------------------------------------------------------------------------------------
// Submission
// ---------------------------------------------------------------------------------------------------------------------

// The command buffer ahead of a list whose join needs a dependency: one compute encoder with a producer barrier, whose
// first scope is everything encoded before it on the queue (MTL4CommandEncoder.h: "all commands you previously encode
// in the current encoder (and prior encoders)") and whose second is every later encoder at the dependency's stages.
id<MTL4CommandBuffer> MtlDevice::joinCommandBuffer(const Dep& d, __strong id<MTL4CommandAllocator>& allocator) {
    if (!allocator) {
        const SubmitSerial done = event.signaledValue;
        while (!joinPending.empty() && joinPending.front().serial <= done) {
            joinFree.push_back(joinPending.front().allocator);
            joinPending.pop_front();
        }
        if (!joinFree.empty()) {
            allocator = joinFree.back();
            joinFree.pop_back();
            [allocator reset];
        } else {
            allocator = [device newCommandAllocator];
        }
    }
    id<MTL4CommandBuffer> cb;
    if (!joinCommandBuffers.empty()) {
        cb = joinCommandBuffers.back();
        joinCommandBuffers.pop_back();
    } else {
        cb = [device newCommandBuffer];
    }
    [cb beginCommandBufferWithAllocator:allocator];
    id<MTL4ComputeCommandEncoder> enc = [cb computeCommandEncoder];
    if (debugLayer) enc.label = @"pgl join";
    MTLStages after = mtlStages(d.srcStages), before = mtlStages(d.dstStages);
    if (!after) after = kEveryStage;
    if (!before) before = kEveryStage;
    [enc barrierAfterStages:after beforeQueueStages:before visibilityOptions:visibilityOf(d)];
    [enc endEncoding];
    [cb endCommandBuffer];
    return cb;
}

SubmitSerial MtlDevice::submit(std::span<CommandList* const> lists) {
    Pool pool;
    collect();
    std::unique_lock lock(submitMutex);
    for (CommandList* c : lists) {
        auto* l = static_cast<MtlList*>(c);
        if (!l || l->state != MtlList::State::Ended || l->serial.load(std::memory_order_relaxed)) {
            errors.report("submit: a list that is %s", !l                                          ? "null"
                                                       : l->state != MtlList::State::Ended ? "not ended"
                                                                                           : "already submitted");
            return 0;
        }
    }
    const SubmitSerial last = lastSerial.load();
    const SubmitSerial serial = last + 1;
    const SubmitSerial done = std::min<SubmitSerial>(event.signaledValue, last);
    const bool publishing = !lists.empty() && publishPending.exchange(false);
    std::vector<id<MTL4CommandBuffer>> cmds;
    cmds.reserve(lists.size() * 2);
    id<MTL4CommandAllocator> joinAllocator = nil;
    size_t joinsMade = 0;
    PassNames names;
    SyncCounters k;
    for (size_t i = 0; i < lists.size(); ++i) {
        auto* l = static_cast<MtlList*>(lists[i]);
        Dep d = l->sync.join(done);
        if (i == 0 && publishing) d.merge(kFullDep);
        if (d.any()) {
            cmds.push_back(joinCommandBuffer(d, joinAllocator));
            ++joinsMade;
        }
        l->sync.commit(serial);
        cmds.push_back(l->cmd);
        names.add(l->names);
        k.passes += l->passes;
        k.passBarriers += l->passBarriers;
    }
    {
        std::lock_guard rl(residencyMutex);
        if (residencyDirty) {
            [residency commit];
            residencyDirty = false;
        }
    }
    MTL4CommitOptions* opts = [MTL4CommitOptions new];
    {
        // The block's own copies: it may outlive the device.
        std::shared_ptr<Feedback> fb = feedback;
        const SubmitSerial ser = serial;
        [opts addFeedbackHandler:^(id<MTL4CommitFeedback> f) {
          @autoreleasepool {  // on Metal's thread, which has none: f.error is autoreleased
              SubmitSerial through = 0;
              {
                  std::lock_guard fl(fb->mutex);
                  if (fb->closed.count(ser)) return;  // closed after the bound: its outcome stands
                  if (NSError* error = f.error)
                      fb->fail(ser, "submission " + std::to_string(ser) +
                                        (names.used ? std::string(" (passes ") + names.text + (names.more ? ", ...)" : ")")
                                                    : std::string()) +
                                        ": " + error.localizedDescription.UTF8String);
                  else
                      ++fb->commitsIn;
                  fb->times[ser] = {f.GPUStartTime, f.GPUEndTime};
                  while (!fb->times.empty() && fb->times.begin()->first + Feedback::kTimesKept < ser)
                      fb->times.erase(fb->times.begin());
                  fb->report(ser);
                  through = fb->through;
              }
              fb->raise(through);
              fb->cv.notify_all();
          }
        }];
    }
    if (!cmds.empty()) {
        [queue commit:cmds.data() count:cmds.size() options:opts];
    } else {  // nothing to run: its outcome is known now
        std::lock_guard fl(feedback->mutex);
        feedback->report(serial);
    }
    [queue signalEvent:event value:serial];
    lastSerial.store(serial);
    committed.store(serial);
    // A committed command buffer is reusable at once; its allocator only once the work completed.
    for (size_t i = 0, j = 0; i < cmds.size(); ++i)
        if (j < lists.size() && cmds[i] == static_cast<MtlList*>(lists[j])->cmd)
            ++j;
        else
            joinCommandBuffers.push_back(cmds[i]);
    if (joinAllocator) joinPending.push_back({serial, joinAllocator});
    for (CommandList* c : lists) {
        auto* l = static_cast<MtlList*>(c);
        for (MtlTexture* t : l->handedOff) t->heldFrom = serial;
        l->handedOff.clear();
        l->serial.store(serial, std::memory_order_release);  // the submitter's last write to the list
    }
    {
        std::lock_guard cl(countersMutex);
        counters.passes += k.passes;
        counters.passBarriers += k.passBarriers;
        counters.joins += joinsMade;
        counters.lists += lists.size();
        ++counters.submissions;
    }
    lock.unlock();
    if (oracle()) settle(serial);  // one submission in flight
    return serial;
}

// ---------------------------------------------------------------------------------------------------------------------
// Completion
// ---------------------------------------------------------------------------------------------------------------------

void MtlDevice::settle(SubmitSerial s) {
    if (!s) return;
    if (s > lastSerial.load()) {
        errors.report("settle: submission %llu was never made", (unsigned long long)s);
        return;
    }
    Pool pool;
    // The event reaches s by the queue's signal or, once every serial up to s has its outcome, from the CPU
    // (Feedback::raise); what can reach it neither way the watchdog ends.
    for (uint32_t waited = 1; ![event waitUntilSignaledValue:s timeoutMS:1000]; ++waited)
        if (waited % 60 == 0) std::fprintf(stderr, "[gpu][metal] still waiting for submission %llu\n", (unsigned long long)s);
}

void MtlDevice::wait(SubmitSerial s) {
    if (!s) return;
    settle(s);
    std::string first;
    if (s <= lastSerial.load() && feedback->failedOne(s, &first)) {
        drainFeedback(0);  // its error reaches the sink before the caller learns of it
        throw SubmissionFailed(s, "metal command buffer: " + first);
    }
}

bool MtlDevice::failedBetween(SubmitSerial after, SubmitSerial through) {
    if (through <= after) return false;
    settle(through);
    const bool hit = feedback->outcomes(after, through);
    if (hit) drainFeedback(0);
    return hit;
}

void MtlDevice::notifyCompleted(SubmitSerial s, std::function<void(SubmitOutcome)> fn) {
    Pool pool;
    {
        std::lock_guard lock(feedback->notesMutex);
        feedback->notes[s].push_back(std::move(fn));
    }
    std::shared_ptr<Feedback> fb = feedback;  // the block may outlive the device
    [event notifyListener:listener
                  atValue:s
                    block:^(id<MTLSharedEvent> e, uint64_t value) {
                      fb->deliver(std::max<uint64_t>(value, e.signaledValue));
                    }];
}

bool MtlDevice::gpuTime(SubmitSerial s, uint64_t& startNs, uint64_t& endNs) {
    startNs = endNs = 0;
    if (!s || s > lastSerial.load() || !completed(s)) return false;
    if (feedback->failedOne(s)) return false;
    std::lock_guard lock(feedback->mutex);
    const auto t = feedback->times.find(s);
    if (t == feedback->times.end() || !(t->second.first > 0) || t->second.second < t->second.first) return false;
    // Host time in seconds (mach_absolute_time's clock), so every submission's interval is on one clock.
    startNs = uint64_t(std::llround(t->second.first * 1e9));
    endNs = uint64_t(std::llround(t->second.second * 1e9));
    return true;
}

bool MtlDevice::drainFeedback(SubmitSerial upTo) {
    std::vector<std::string> gpuErrors;
    bool arrived;
    {
        std::unique_lock lock(feedback->mutex);
        arrived = feedback->cv.wait_for(lock, feedback->bound, [&] { return feedback->through >= upTo; });
        gpuErrors.swap(feedback->gpuErrors);
    }
    for (const std::string& e : gpuErrors) errors.report("metal command buffer: %s", e.c_str());
    if (!arrived)
        errors.report("commit feedback for submissions up to %llu did not arrive", (unsigned long long)upTo);
    return arrived;
}

uint32_t MtlDevice::errorCount() {
    drainFeedback(std::min<SubmitSerial>(event.signaledValue, lastSerial.load()));
    return errors.count();
}

SyncCounters MtlDevice::syncCounters() const {
    std::lock_guard lock(countersMutex);
    return counters;
}

// The device's watchdog (cpp/rhi's): applies the feedback bound to the serials the event proves finished, and aborts
// when nothing moves for kStallBound with work outstanding.
void MtlDevice::watch() {
    using Clock = std::chrono::steady_clock;
    SubmitSerial proven = 0;
    Clock::time_point provenAt{};
    StallClock stall;
    std::unique_lock lock(watchMutex);
    while (!watchCv.wait_for(lock, std::chrono::milliseconds(250), [&] { return watchStop; })) {
        Pool pool;
        const SubmitSerial sub = committed.load();
        const SubmitSerial done = std::min<SubmitSerial>(event.signaledValue, sub);
        SubmitSerial through, raiseTo = 0;
        uint64_t commits;
        const Clock::time_point now = Clock::now();
        {
            std::lock_guard fl(feedback->mutex);
            through = feedback->through;
            commits = feedback->commitsIn;
            if (proven && through >= proven) proven = 0;
            if (!proven && done > through) proven = done, provenAt = now;
            if (proven && now - provenAt >= feedback->bound) {
                feedback->close(proven);
                raiseTo = through = feedback->through;
                proven = 0;
            }
        }
        if (raiseTo) {
            feedback->raise(raiseTo);
            feedback->cv.notify_all();
        }
        const bool outstanding = std::min(done, through) < sub;
        if (stall.observe(done + through + commits, outstanding, now))
            stallAbort("[gpu][metal] watchdog: submission %llu is outstanding with no progress observed for %.1f s "
                       "(completed through %llu, outcomes through %llu, last submitted %llu; bound %lld s): aborting "
                       "(crash-only)\n",
                       (unsigned long long)(std::min(done, through) + 1),
                       std::chrono::duration<double>(stall.stalled()).count(), (unsigned long long)done,
                       (unsigned long long)through, (unsigned long long)sub, (long long)kStallBound.count());
    }
}

}  // namespace palladion::gpu::detail::mtl

namespace palladion::gpu::detail {

std::unique_ptr<Device> createMetalDevice(const DeviceOptions& opt) {
    @autoreleasepool {
        std::unique_ptr<mtl::MtlDevice> d(new mtl::MtlDevice);
        if (!d->init(opt)) return nullptr;
        return d;
    }
}

}  // namespace palladion::gpu::detail
