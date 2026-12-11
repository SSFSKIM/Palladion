// vtceil — the VideoToolbox encode ceiling (encode-ceiling spike): how fast can this Mac turn frames that are already
// resident in IOSurface-backed CVPixelBuffers into a finished file, by codec, settings and number of concurrent
// sessions. Untimed correctness on any Mac; timed figures only from the matrix (matrix.py) in a booked window.
//
//   vtceil probe [--size WxH] [--codecs hevc,h264,...] [--json FILE]
//       the encoders VideoToolbox lists; per codec: session, hardware, native input formats, the properties the
//       session reports as supported, the presets, and which settable properties it accepts or refuses.
//
//   vtceil run --src FILE.yuv --size WxH --codec C [options]
//     source     --frames N (default: all in the file)  --input auto|FOURCC  --force (allow a resident set over half
//                the machine's memory)
//     sessions   --sessions N (1)  --chunk K (frames per closed-GOP chunk; 0 = the whole clip, default 0)
//                --chunk-mode reuse|fresh (reuse: one session per thread, IDR forced at each chunk start, open GOP off;
//                fresh: a new session per chunk; default reuse)  --loops L (timed loops, 3)  --warmup W (1)
//                --duration S (instead of --loops: hand out chunks for S seconds of timed encoding)
//                --start-at EPOCH_S (start the timed loops at this wall-clock instant, after the warm-up; for
//                concurrent processes)  --depth D (frames outstanding per session, 16)  --stall-ms MS (250: a session at depth with no frame
//                out for this long is told to finish its frames, counted as a flush)  --fps F (60)
//     encoder    --hw require|allow|off (require; off = software encoder only)  --software (= --hw off)
//                --encoder-id ID  --base production|none (production: the sink's settings — RealTime 0, Main/High
//                profile, AllowFrameReordering 0, MaxKeyFrameInterval 120, Quality 0.8 unless a rate is given —
//                under the flags below; none: only what the flags set)  --preset HighSpeed|Balanced|HighQuality|
//                ConsistentQuality|VideoConferencing (the encoder's preset dictionary, applied first)
//                --quality Q  --cqf Q (ConstantQualityFactor)  --bitrate MBPS (AverageBitRate)  --cbr MBPS
//                --speed 0|1 (PrioritizeEncodingSpeedOverQuality)  --realtime 0|1  --power 0|1 (MaximizePowerEfficiency)
//                --reorder 0|1 (AllowFrameReordering)  --keyint N  --profile main|main10|high|...  --saqp -1|0
//                --lookahead N  --refs N  --open-gop 0|1  --prop Name=Value (any property of the table; repeatable)
//                --lenient (record a refused property and go on; default: a refused property fails the run)
//     output     --out DIR  --write none|first|all (first: the first loop's chunks; all: every loop's, timed loops
//                into DIR/loop0..loop<2W-1> in turn, deleted after the run unless --keep)  --no-write  --container auto|annexb|mov
//                --writers N (1)
//     surfaces   --surfaces resident|pool (pool: each picture taken from the session's pixel-buffer pool and filled on
//                the CPU as it is submitted — not a timing mode — with each surface's release tracked: pool size,
//                surfaces in flight, release order against submission and output)  --shuffle B (pool: take B surfaces
//                ahead and use them in shuffled order, not the order the pool handed them out)
//                --clip M (the clip is M pictures, picture i showing source frame i % --frames; --frames 1 --clip 120
//                sends one frame 120 times as one stream)
//     checks     --verify (decode the first loop's chunks one by one and joined; needs --write first|all)
//                --ffmpeg PATH  --concat PATH (concat.sh)  --test-swap (feeds source frames 1 and 2 of the first chunk
//                in swapped order in the first loop: --verify must fail)  --min-psnr DB (30)
//     record     --json FILE (append one line)  --tag T
//
// Frames: the source file is raw yuv420p (ffmpeg's I420), frames concatenated. All frames used are converted once,
// before any session exists, into IOSurface-backed CVPixelBuffers of the encoder's native input format; one resident
// set feeds every session. Nothing is read from disk or converted while timing.
//
// Figures (timed loops only; the warm-up loops are excluded): fps = frames / (last frame emitted - first frame
// submitted); per-session fps over each session slot's own span; process CPU and the VideoToolbox encoder service's CPU
// (processes named VTEncoderXPCService, read with proc_pid_rusage) over the timed span; coded bytes and the bit rate at
// --fps; the three other processes that used the most CPU meanwhile (interference).
#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurface.h>
#include <VideoToolbox/VideoToolbox.h>

#include <dlfcn.h>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "convert.h"

#ifndef VTCEIL_BUILD
#define VTCEIL_BUILD "unknown"
#endif

using namespace vtceil;

// Attached to a pool surface as it is submitted; its dealloc marks the moment the surface's last holder let it go
// (the pool clears a buffer's attachments when it takes the buffer back, or the buffer is freed).
static thread_local bool gTakingSurface = false;  // set while this thread takes a surface from the pool
@interface VTCeilSentinel : NSObject {
@public
    void (*onRelease)(void* ctx, uint64_t seq, bool duringTake);
    void* ctx;
    uint64_t seq;
}
@end
@implementation VTCeilSentinel
- (void)dealloc {
    if (onRelease) onRelease(ctx, seq, gTakingSurface);
}
@end

namespace {

// ------------------------------------------------------------------------------------------------ small utilities

double nowMs() {
    static mach_timebase_info_data_t tb{};
    if (!tb.denom) mach_timebase_info(&tb);
    return double(mach_absolute_time()) * tb.numer / tb.denom * 1e-6;
}

[[noreturn]] void die(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void die(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "vtceil: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(2);
}

std::string homeless(const std::string& p) {  // never record a /Users/<name> path
    const char* h = getenv("HOME");
    if (h && *h && p.rfind(h, 0) == 0) return "~" + p.substr(strlen(h));
    return p;
}

std::string sysctlStr(const char* name) {
    char buf[256] = {};
    size_t n = sizeof buf;
    if (sysctlbyname(name, buf, &n, nullptr, 0) != 0) return "";
    return buf;
}
int64_t sysctlInt(const char* name) {
    int64_t v = 0;
    size_t n = sizeof v;
    if (sysctlbyname(name, &v, &n, nullptr, 0) != 0) return 0;
    return n == 4 ? int64_t(*reinterpret_cast<int32_t*>(&v)) : v;
}
NSArray* loadAvg() {
    double l[3] = {0, 0, 0};
    getloadavg(l, 3);
    return @[ @(round(l[0] * 100) / 100), @(round(l[1] * 100) / 100), @(round(l[2] * 100) / 100) ];
}
NSDictionary* machineInfo() {
    return @{
        @"model" : @(sysctlStr("hw.model").c_str()),
        @"chip" : @(sysctlStr("machdep.cpu.brand_string").c_str()),
        @"os" : @(sysctlStr("kern.osproductversion").c_str()),
        @"mem_gb" : @(double(sysctlInt("hw.memsize")) / (1ull << 30)),
        @"pcores" : @(sysctlInt("hw.perflevel0.physicalcpu")),
        @"ecores" : @(sysctlInt("hw.perflevel1.physicalcpu")),
    };
}

// A CoreFoundation value as something NSJSONSerialization takes.
id jsonable(id v) {
    if (!v) return [NSNull null];
    if ([v isKindOfClass:[NSString class]] || [v isKindOfClass:[NSNumber class]]) return v;
    if ([v isKindOfClass:[NSArray class]]) {
        NSMutableArray* a = [NSMutableArray array];
        for (id x in (NSArray*)v) [a addObject:jsonable(x)];
        return a;
    }
    if ([v isKindOfClass:[NSDictionary class]]) {
        NSMutableDictionary* d = [NSMutableDictionary dictionary];
        for (id k in (NSDictionary*)v) d[[k description]] = jsonable(((NSDictionary*)v)[k]);
        return d;
    }
    if ([v isKindOfClass:[NSData class]]) return [NSString stringWithFormat:@"<%lu bytes>", (unsigned long)[(NSData*)v length]];
    return [[v description] stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
}
std::string toJsonLine(NSDictionary* d) {
    NSError* e = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:jsonable(d) options:NSJSONWritingSortedKeys error:&e];
    if (!data) die("JSON: %s", e.localizedDescription.UTF8String);
    return std::string(static_cast<const char*>(data.bytes), data.length);
}
void appendLine(const std::string& path, const std::string& line) {
    FILE* f = fopen(path.c_str(), "a");
    if (!f) die("cannot append to %s", path.c_str());
    fprintf(f, "%s\n", line.c_str());
    fclose(f);
}
double r3(double x) { return std::isfinite(x) ? round(x * 1000) / 1000 : -1; }

// ------------------------------------------------------------------------------------------------ arguments

struct Args {
    std::string cmd;
    std::map<std::string, std::string> kv;
    std::vector<std::string> props;  // --prop Name=Value, in order
    std::set<std::string> flags;
    bool has(const std::string& k) const { return kv.count(k) || flags.count(k); }
    std::string get(const std::string& k, const std::string& def = "") const {
        auto it = kv.find(k);
        return it == kv.end() ? def : it->second;
    }
    double num(const std::string& k, double def) const {
        auto it = kv.find(k);
        if (it == kv.end()) return def;
        char* end = nullptr;
        double v = strtod(it->second.c_str(), &end);
        if (!end || *end) die("%s: not a number: %s", k.c_str(), it->second.c_str());
        return v;
    }
};
const std::set<std::string> kFlagOnly = {"--verify", "--test-swap", "--software", "--lenient", "--no-write", "--keep", "--force"};

Args parseArgs(int argc, char** argv) {
    Args a;
    if (argc < 2) die("usage: vtceil probe|run [options] (see the head of vtceil.mm)");
    a.cmd = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string k = argv[i];
        if (k.rfind("--", 0) != 0) die("unexpected argument %s", k.c_str());
        if (kFlagOnly.count(k)) {
            a.flags.insert(k);
            continue;
        }
        if (i + 1 >= argc) die("%s needs a value", k.c_str());
        std::string v = argv[++i];
        if (k == "--prop") a.props.push_back(v);
        else a.kv[k] = v;
    }
    return a;
}

// ------------------------------------------------------------------------------------------------ codecs, properties

struct Codec {
    const char* name;
    CMVideoCodecType type;
    bool prores;
};
const Codec kCodecs[] = {
    {"hevc", kCMVideoCodecType_HEVC, false},
    {"h264", kCMVideoCodecType_H264, false},
    {"prores422proxy", kCMVideoCodecType_AppleProRes422Proxy, true},
    {"prores422lt", kCMVideoCodecType_AppleProRes422LT, true},
    {"prores422", kCMVideoCodecType_AppleProRes422, true},
    {"prores422hq", kCMVideoCodecType_AppleProRes422HQ, true},
    {"prores4444", kCMVideoCodecType_AppleProRes4444, true},
    {"prores4444xq", kCMVideoCodecType_AppleProRes4444XQ, true},
};
const Codec* codecByName(const std::string& n) {
    for (const Codec& c : kCodecs)
        if (n == c.name) return &c;
    return nullptr;
}

enum class PT { Bool, Int, Double, String };
struct PropDef {
    const char* name;
    CFStringRef key;
    PT type;
    const char* sample;  // the value probe tries
};
// Every settable speed/quality/rate/GOP key of this SDK's VTCompressionProperties.h that applies to a plain 2D
// encode (stereo, HDR metadata, field and aperture keys left out).
const PropDef kProps[] = {
    {"RealTime", kVTCompressionPropertyKey_RealTime, PT::Bool, "0"},
    {"PrioritizeEncodingSpeedOverQuality", kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality, PT::Bool, "1"},
    {"MaximizePowerEfficiency", kVTCompressionPropertyKey_MaximizePowerEfficiency, PT::Bool, "0"},
    {"AllowFrameReordering", kVTCompressionPropertyKey_AllowFrameReordering, PT::Bool, "0"},
    {"AllowOpenGOP", kVTCompressionPropertyKey_AllowOpenGOP, PT::Bool, "0"},
    {"AllowTemporalCompression", kVTCompressionPropertyKey_AllowTemporalCompression, PT::Bool, "1"},
    {"MaxKeyFrameInterval", kVTCompressionPropertyKey_MaxKeyFrameInterval, PT::Int, "120"},
    {"MaxKeyFrameIntervalDuration", kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, PT::Double, "2"},
    {"Quality", kVTCompressionPropertyKey_Quality, PT::Double, "0.8"},
    {"ConstantQualityFactor", kVTCompressionPropertyKey_ConstantQualityFactor, PT::Double, "0.8"},
    {"AverageBitRate", kVTCompressionPropertyKey_AverageBitRate, PT::Int, "40000000"},
    {"ConstantBitRate", kVTCompressionPropertyKey_ConstantBitRate, PT::Int, "40000000"},
    {"VariableBitRate", kVTCompressionPropertyKey_VariableBitRate, PT::Int, "40000000"},
    {"VBVMaxBitRate", kVTCompressionPropertyKey_VBVMaxBitRate, PT::Int, "60000000"},
    {"SpatialAdaptiveQPLevel", kVTCompressionPropertyKey_SpatialAdaptiveQPLevel, PT::Int, "0"},
    {"SuggestedLookAheadFrameCount", kVTCompressionPropertyKey_SuggestedLookAheadFrameCount, PT::Int, "8"},
    {"ReferenceBufferCount", kVTCompressionPropertyKey_ReferenceBufferCount, PT::Int, "2"},
    {"MinAllowedFrameQP", kVTCompressionPropertyKey_MinAllowedFrameQP, PT::Int, "10"},
    {"MaxAllowedFrameQP", kVTCompressionPropertyKey_MaxAllowedFrameQP, PT::Int, "40"},
    {"MaxFrameDelayCount", kVTCompressionPropertyKey_MaxFrameDelayCount, PT::Int, "8"},
    {"EnableLTR", kVTCompressionPropertyKey_EnableLTR, PT::Bool, "0"},
    {"CalculateMeanSquaredError", kVTCompressionPropertyKey_CalculateMeanSquaredError, PT::Bool, "0"},
    {"OutputBitDepth", kVTCompressionPropertyKey_OutputBitDepth, PT::Int, "8"},
    {"ProfileLevel", kVTCompressionPropertyKey_ProfileLevel, PT::String, ""},
    {"H264EntropyMode", kVTCompressionPropertyKey_H264EntropyMode, PT::String, "CABAC"},
    {"ExpectedFrameRate", kVTCompressionPropertyKey_ExpectedFrameRate, PT::Double, "60"},
    {"MaximumRealTimeFrameRate", kVTCompressionPropertyKey_MaximumRealTimeFrameRate, PT::Double, "240"},
    {"ExpectedDuration", kVTCompressionPropertyKey_ExpectedDuration, PT::Double, "2"},
    {"SourceFrameCount", kVTCompressionPropertyKey_SourceFrameCount, PT::Int, "120"},
    {"MoreFramesBeforeStart", kVTCompressionPropertyKey_MoreFramesBeforeStart, PT::Bool, "0"},
    {"MoreFramesAfterEnd", kVTCompressionPropertyKey_MoreFramesAfterEnd, PT::Bool, "0"},
    {"PreserveAlphaChannel", kVTCompressionPropertyKey_PreserveAlphaChannel, PT::Bool, "0"},
    {"TargetQualityForAlpha", kVTCompressionPropertyKey_TargetQualityForAlpha, PT::Double, "0.8"},
};
const PropDef* propByName(const std::string& n) {
    for (const PropDef& p : kProps)
        if (n == p.name) return &p;
    return nullptr;
}

// The CF value of `text` for property `p` of codec `c` (short names for profiles and entropy modes).
CFTypeRef propValue(const PropDef& p, const std::string& text, const Codec& c) {
    char* end = nullptr;
    switch (p.type) {
        case PT::Bool:
            if (text == "1" || text == "true") return kCFBooleanTrue;
            if (text == "0" || text == "false") return kCFBooleanFalse;
            die("%s wants 0 or 1, not %s", p.name, text.c_str());
        case PT::Int: {
            long long v = strtoll(text.c_str(), &end, 10);
            if (*end) die("%s wants an integer, not %s", p.name, text.c_str());
            return CFBridgingRetain(@(v));
        }
        case PT::Double: {
            double v = strtod(text.c_str(), &end);
            if (*end) die("%s wants a number, not %s", p.name, text.c_str());
            return CFBridgingRetain(@(v));
        }
        case PT::String:
            if (p.key == kVTCompressionPropertyKey_ProfileLevel) {
                if (c.type == kCMVideoCodecType_HEVC) {
                    if (text == "main") return kVTProfileLevel_HEVC_Main_AutoLevel;
                    if (text == "main10") return kVTProfileLevel_HEVC_Main10_AutoLevel;
                    if (text == "main42210") return kVTProfileLevel_HEVC_Main42210_AutoLevel;
                } else if (c.type == kCMVideoCodecType_H264) {
                    if (text == "high") return kVTProfileLevel_H264_High_AutoLevel;
                    if (text == "main") return kVTProfileLevel_H264_Main_AutoLevel;
                    if (text == "baseline") return kVTProfileLevel_H264_Baseline_AutoLevel;
                    if (text == "constrainedhigh") return kVTProfileLevel_H264_ConstrainedHigh_AutoLevel;
                }
            }
            if (p.key == kVTCompressionPropertyKey_H264EntropyMode) {
                if (text == "CABAC") return kVTH264EntropyMode_CABAC;
                if (text == "CAVLC") return kVTH264EntropyMode_CAVLC;
            }
            return CFBridgingRetain([NSString stringWithUTF8String:text.c_str()]);
    }
    return nullptr;
}

// ------------------------------------------------------------------------------------------------ sessions

struct SessionSpec {
    const Codec* codec = nullptr;
    uint32_t w = 1920, h = 1080;
    std::string hw = "require";
    std::string encoderId;
    OSType input = 0;  // 0: no source attributes (probe)
    std::string preset;
    std::vector<std::pair<std::string, std::string>> props;  // name, value; applied in order after the preset
    std::set<std::string> soft;                               // props whose refusal is only recorded
    bool lenient = false;
    double fps = 60;
};

struct SessionInfo {
    bool hardware = false;
    std::string encoderId;
    NSMutableDictionary* status = [NSMutableDictionary dictionary];  // prop -> OSStatus of the set
    NSMutableArray* refused = [NSMutableArray array];
    NSMutableDictionary* effective = [NSMutableDictionary dictionary];
    NSArray* nativeFormats = @[];
    id poolAttrs = nil;
    id parallelLimit = nil, parallelMinFrames = nil;
    std::string error;
};

NSDictionary* encoderSpecification(const SessionSpec& s) {
    NSMutableDictionary* d = [NSMutableDictionary dictionary];
    if (s.hw == "require") d[(id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder] = @YES;
    else if (s.hw == "off") d[(id)kVTVideoEncoderSpecification_EnableHardwareAcceleratedVideoEncoder] = @NO;
    else if (s.hw != "allow") die("--hw require|allow|off, not %s", s.hw.c_str());
    if (!s.encoderId.empty()) d[(id)kVTVideoEncoderSpecification_EncoderID] = @(s.encoderId.c_str());
    return d;
}

NSArray* formatsOf(id attrs) {  // the pixel formats of a pixel-buffer attributes dictionary, as four-character codes
    NSMutableArray* out = [NSMutableArray array];
    if (![attrs isKindOfClass:[NSDictionary class]]) return out;
    id f = ((NSDictionary*)attrs)[(id)kCVPixelBufferPixelFormatTypeKey];
    NSArray* list = [f isKindOfClass:[NSArray class]] ? f : (f ? @[ f ] : @[]);
    for (id n in list) [out addObject:@(fourccStr(OSType([n unsignedIntValue])).c_str())];
    return out;
}

// Colour tags as production writes them (kVideoTags: BT.709 primaries and matrix, sRGB transfer, video range).
CFStringRef tagPrimaries() { return CVColorPrimariesGetStringForIntegerCodePoint(1); }
CFStringRef tagTransfer() { return CVTransferFunctionGetStringForIntegerCodePoint(13); }
CFStringRef tagMatrix() { return CVYCbCrMatrixGetStringForIntegerCodePoint(1); }

// Creates and configures a session; on failure returns nullptr with info.error set.
VTCompressionSessionRef openSession(const SessionSpec& s, VTCompressionOutputCallback cb, void* ref, SessionInfo& info) {
    NSDictionary* src = nil;
    if (s.input)
        src = @{
            (id)kCVPixelBufferPixelFormatTypeKey : @(s.input),
            (id)kCVPixelBufferWidthKey : @(s.w),
            (id)kCVPixelBufferHeightKey : @(s.h),
            (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
        };
    VTCompressionSessionRef session = nullptr;
    OSStatus st = VTCompressionSessionCreate(kCFAllocatorDefault, int32_t(s.w), int32_t(s.h), s.codec->type,
                                             (__bridge CFDictionaryRef)encoderSpecification(s), (__bridge CFDictionaryRef)src,
                                             kCFAllocatorDefault, cb, ref, &session);
    if (st != noErr || !session) {
        info.error = "VTCompressionSessionCreate " + std::string(s.codec->name) + " hw=" + s.hw + ": " + std::to_string(st);
        return nullptr;
    }
    auto record = [&](const std::string& name, OSStatus r, bool soft) {
        info.status[@(name.c_str())] = @(r);
        if (r != noErr) {
            [info.refused addObject:@(name.c_str())];
            if (!soft && !s.lenient && info.error.empty()) info.error = "property " + name + " refused: " + std::to_string(r);
        }
    };
    if (!s.preset.empty()) {
        CFTypeRef presets = nullptr;
        OSStatus r = VTSessionCopyProperty(session, kVTCompressionPropertyKey_SupportedPresetDictionaries, kCFAllocatorDefault, &presets);
        NSDictionary* all = r == noErr ? (__bridge_transfer NSDictionary*)presets : nil;
        const std::map<std::string, CFStringRef> names = {
            {"HighSpeed", kVTCompressionPreset_HighSpeed}, {"Balanced", kVTCompressionPreset_Balanced},
            {"HighQuality", kVTCompressionPreset_HighQuality}, {"ConsistentQuality", kVTCompressionPreset_ConsistentQuality},
            {"VideoConferencing", kVTCompressionPreset_VideoConferencing}};
        NSDictionary* chosen = nil;
        if (auto it = names.find(s.preset); it != names.end()) chosen = all[(__bridge id)it->second];
        for (id k in all)  // or the key's own text
            if (!chosen && [[k description] isEqualToString:@(s.preset.c_str())]) chosen = all[k];
        if (!chosen) {
            record("preset:" + s.preset, r != noErr ? r : -1, false);
        } else {
            for (id k in chosen) record("preset:" + std::string([[k description] UTF8String]),
                                        VTSessionSetProperty(session, (__bridge CFStringRef)k, (__bridge CFTypeRef)chosen[k]), true);
        }
    }
    for (auto& [name, value] : s.props) {
        const PropDef* p = propByName(name);
        if (!p) die("unknown property %s (see kProps in vtceil.mm)", name.c_str());
        CFTypeRef v = propValue(*p, value, *s.codec);
        record(name, VTSessionSetProperty(session, p->key, v), s.soft.count(name) > 0);
    }
    record("ColorPrimaries", VTSessionSetProperty(session, kVTCompressionPropertyKey_ColorPrimaries, tagPrimaries()), true);
    record("TransferFunction", VTSessionSetProperty(session, kVTCompressionPropertyKey_TransferFunction, tagTransfer()), true);
    record("YCbCrMatrix", VTSessionSetProperty(session, kVTCompressionPropertyKey_YCbCrMatrix, tagMatrix()), true);
    OSStatus pr = VTCompressionSessionPrepareToEncodeFrames(session);
    if (pr != noErr && info.error.empty()) info.error = "PrepareToEncodeFrames: " + std::to_string(pr);

    auto copy = [&](CFStringRef key) -> id {
        CFTypeRef v = nullptr;
        if (VTSessionCopyProperty(session, key, kCFAllocatorDefault, &v) != noErr || !v) return nil;
        return (__bridge_transfer id)v;
    };
    id hw = copy(kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder);
    info.hardware = hw && [hw boolValue];
    id eid = copy(kVTCompressionPropertyKey_EncoderID);
    info.encoderId = eid ? [[eid description] UTF8String] : "";
    id native = copy(kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes);
    info.nativeFormats = formatsOf(native);
    CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(session);
    info.poolAttrs = pool ? jsonable((__bridge id)CVPixelBufferPoolGetPixelBufferAttributes(pool)) : [NSNull null];
    info.parallelLimit = copy(kVTCompressionPropertyKey_RecommendedParallelizationLimit);
    info.parallelMinFrames = copy(kVTCompressionPropertyKey_RecommendedParallelizedSubdivisionMinimumFrameCount);
    for (const PropDef& p : kProps)
        if (id v = copy(p.key)) info.effective[@(p.name)] = jsonable(v);
    if (s.hw == "require" && !info.hardware && info.error.empty()) info.error = "the session is not on the hardware encoder";
    return session;
}

void closeSession(VTCompressionSessionRef s) {
    if (!s) return;
    VTCompressionSessionInvalidate(s);
    CFRelease(s);
}

// ------------------------------------------------------------------------------------------------ CPU of other processes

struct ProcSample {
    std::string name;
    double cpuMs = 0;
    pid_t responsible = 0;
};
using ProcSnapshot = std::map<pid_t, ProcSample>;

ProcSnapshot snapshotProcs() {
    static mach_timebase_info_data_t tb{};
    if (!tb.denom) mach_timebase_info(&tb);
    using RespFn = pid_t (*)(pid_t);
    static RespFn resp = reinterpret_cast<RespFn>(dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid"));
    std::vector<pid_t> pids(8192);
    int n = proc_listallpids(pids.data(), int(pids.size() * sizeof(pid_t)));
    ProcSnapshot out;
    for (int i = 0; i < n; ++i) {
        if (pids[i] <= 0) continue;
        rusage_info_v2 ri{};
        if (proc_pid_rusage(pids[i], RUSAGE_INFO_V2, reinterpret_cast<rusage_info_t*>(&ri)) != 0) continue;
        char name[2 * MAXCOMLEN + 1] = {};
        proc_name(pids[i], name, sizeof name);
        ProcSample s;
        s.name = name;
        s.cpuMs = double(ri.ri_user_time + ri.ri_system_time) * tb.numer / tb.denom * 1e-6;
        s.responsible = resp ? resp(pids[i]) : 0;
        out[pids[i]] = s;
    }
    return out;
}

double processCpuMs() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-3;
}

bool isEncoderService(const std::string& n) { return n.find("VTEncoderXPCService") != std::string::npos; }

// ------------------------------------------------------------------------------------------------ probe

int cmdProbe(const Args& a) {
    uint32_t W = 1920, H = 1080;
    if (sscanf(a.get("--size", "1920x1080").c_str(), "%ux%u", &W, &H) != 2) die("--size WxH");
    std::vector<const Codec*> codecs;
    std::string list = a.get("--codecs", "hevc,h264,prores422proxy,prores422lt,prores422,prores422hq,prores4444,prores4444xq");
    for (size_t p = 0; p <= list.size();) {
        size_t q = list.find(',', p);
        if (q == std::string::npos) q = list.size();
        const Codec* c = codecByName(list.substr(p, q - p));
        if (!c) die("unknown codec %s", list.substr(p, q - p).c_str());
        codecs.push_back(c);
        p = q + 1;
    }
    NSMutableDictionary* out = [NSMutableDictionary dictionary];
    out[@"machine"] = machineInfo();
    out[@"size"] = [NSString stringWithFormat:@"%ux%u", W, H];
    out[@"build"] = @VTCEIL_BUILD;

    CFArrayRef encList = nullptr;
    VTCopyVideoEncoderList(nullptr, &encList);
    NSMutableArray* encoders = [NSMutableArray array];
    std::set<CMVideoCodecType> wanted;
    for (auto* c : codecs) wanted.insert(c->type);
    for (NSDictionary* e in (__bridge_transfer NSArray*)encList) {
        CMVideoCodecType t = [e[(id)kVTVideoEncoderList_CodecType] unsignedIntValue];
        if (!wanted.count(t)) continue;
        [encoders addObject:jsonable(e)];
        printf("encoder %-12s %-60s hw=%d instances=%s perf=%s quality=%s\n", fourccStr(t).c_str(),
               [[e[(id)kVTVideoEncoderList_EncoderID] description] UTF8String], [e[(id)kVTVideoEncoderList_IsHardwareAccelerated] boolValue],
               [[e[(id)kVTVideoEncoderList_InstanceLimit] description] UTF8String] ?: "-",
               [[e[(id)kVTVideoEncoderList_PerformanceRating] description] UTF8String] ?: "-",
               [[e[(id)kVTVideoEncoderList_QualityRating] description] UTF8String] ?: "-");
    }
    out[@"encoders"] = encoders;

    NSMutableDictionary* per = [NSMutableDictionary dictionary];
    for (const Codec* c : codecs) {
        NSMutableDictionary* d = [NSMutableDictionary dictionary];
        for (const char* hw : {"require", "allow", "off"}) {
            SessionSpec s;
            s.codec = c;
            s.w = W;
            s.h = H;
            s.hw = hw;
            s.lenient = true;
            SessionInfo info;
            VTCompressionSessionRef ses = openSession(s, nullptr, nullptr, info);
            NSMutableDictionary* hd = [NSMutableDictionary dictionary];
            if (!ses) {
                hd[@"error"] = @(info.error.c_str());
                d[@(hw)] = hd;
                printf("%-15s hw=%-7s session: %s\n", c->name, hw, info.error.c_str());
                continue;
            }
            hd[@"hardware"] = @(info.hardware);
            hd[@"encoder_id"] = @(info.encoderId.c_str());
            hd[@"native_formats"] = info.nativeFormats;
            hd[@"tags_status"] = info.status;
            hd[@"parallelization_limit"] = info.parallelLimit ?: [NSNull null];
            hd[@"parallel_min_frames"] = info.parallelMinFrames ?: [NSNull null];
            hd[@"defaults"] = info.effective;
            printf("%-15s hw=%-7s hardware=%d id=%s native=%s parallel=%s\n", c->name, hw, info.hardware, info.encoderId.c_str(),
                   [[info.nativeFormats componentsJoinedByString:@","] UTF8String], [[info.parallelLimit description] UTF8String] ?: "-");
            if (std::string(hw) == "require" || !d[@"require"][@"hardware"]) {
                CFDictionaryRef sup = nullptr;
                if (VTSessionCopySupportedPropertyDictionary(ses, &sup) == noErr && sup) {
                    NSDictionary* sd = (__bridge_transfer NSDictionary*)sup;
                    NSMutableArray* keys = [NSMutableArray array];
                    for (id k in sd) [keys addObject:[k description]];
                    hd[@"supported_keys"] = [keys sortedArrayUsingSelector:@selector(compare:)];
                }
                CFTypeRef presets = nullptr;
                if (VTSessionCopyProperty(ses, kVTCompressionPropertyKey_SupportedPresetDictionaries, kCFAllocatorDefault, &presets) == noErr && presets)
                    hd[@"presets"] = jsonable((__bridge_transfer id)presets);
                // Each settable property on a fresh session of the same kind, with a representative value.
                NSMutableDictionary* accept = [NSMutableDictionary dictionary];
                for (const PropDef& p : kProps) {
                    std::string v = p.sample;
                    if (p.key == kVTCompressionPropertyKey_ProfileLevel)
                        v = c->type == kCMVideoCodecType_HEVC ? "main" : c->type == kCMVideoCodecType_H264 ? "high" : "none";
                    if (v == "none") continue;
                    SessionSpec t = s;
                    t.props = {{p.name, v}};
                    SessionInfo ti;
                    VTCompressionSessionRef ts = openSession(t, nullptr, nullptr, ti);
                    if (ts) {
                        accept[@(p.name)] = ti.status[@(p.name)] ?: @(-1);
                        closeSession(ts);
                    }
                }
                hd[@"set_status"] = accept;
                std::string acc, ref;
                for (id k in [[accept allKeys] sortedArrayUsingSelector:@selector(compare:)])
                    ([accept[k] intValue] == 0 ? acc : ref) += std::string([k UTF8String]) + ([accept[k] intValue] ? "(" + std::to_string([accept[k] intValue]) + ")" : "") + " ";
                printf("    accepts: %s\n    refuses: %s\n", acc.c_str(), ref.c_str());
                if (hd[@"presets"]) printf("    presets: %s\n", [[[(NSDictionary*)hd[@"presets"] allKeys] componentsJoinedByString:@","] UTF8String]);
            }
            closeSession(ses);
            d[@(hw)] = hd;
        }
        per[@(c->name)] = d;
    }
    out[@"codecs"] = per;
    std::string line = toJsonLine(out);
    if (a.has("--json")) appendLine(a.get("--json"), line);
    return 0;
}

// ------------------------------------------------------------------------------------------------ run: state

struct Sample {  // a coded frame kept for the .mov writer
    uint8_t* data = nullptr;  // malloc'd; handed to the block buffer
    size_t size = 0;
    CMTime pts, dts, dur;
    bool sync = false;
    CMFormatDescriptionRef fd = nullptr;
};

struct ChunkOut {
    uint32_t loop = 0, index = 0, first = 0, count = 0;
    std::atomic<uint32_t> emitted{0};
    bool collect = false;
    std::atomic<bool> handed{false};
    int64_t ptsBase = 0;  // the session timestamp of the chunk's first frame
    std::mutex m;
    bool seenFirst = false, firstNotKey = false;
    uint32_t keys = 0;
    std::vector<uint8_t> annexb;
    std::vector<Sample> samples;
    double doneMs = 0, writtenMs = 0;
    std::string path;
};

// The source: srcN frames mapped from the file; the clip is N pictures long, picture i showing source frame i % srcN
// (--clip: a 1-frame source looped is the same frame in every picture).
struct Source {
    uint32_t W = 0, H = 0, N = 0, srcN = 0;
    const uint8_t* base = nullptr;
    size_t frameBytes() const { return size_t(W) * H * 3 / 2; }
    const uint8_t* frame(uint32_t i) const { return base + frameBytes() * (i % srcN); }
    I420View view(uint32_t i) const {
        I420View v;
        v.w = W;
        v.h = H;
        v.y = frame(i);
        v.u = v.y + size_t(W) * H;
        v.v = v.u + size_t(W / 2) * (H / 2);
        return v;
    }
};

struct SlotStats {  // one per worker thread; timed loops only
    double firstSubmitMs = 1e300, lastEmitMs = 0;
    std::atomic<uint64_t> frames{0}, bytes{0};
    std::mutex m;
    double createMs = 0, createMaxMs = 0;
    uint32_t creates = 0;
    std::vector<uint64_t> order;  // pool mode: seqs in this thread's submission order
};

struct Run;
struct Enc {
    Run* run = nullptr;
    SlotStats* slot = nullptr;
    VTCompressionSessionRef s = nullptr;
    std::mutex m;
    std::condition_variable cv;
    uint64_t submitted = 0, emitted = 0;
    int64_t pts = 0;              // the session's own frame clock (contiguous, so rate control sees --fps)
    int64_t lastChunkKey = -1;    // for the closed-chunk check
    int64_t lastEmitSeq = -1;     // output order against submission order
    std::vector<CVPixelBufferRef> batch;  // --shuffle: surfaces taken from the pool ahead, in shuffled order
    uint64_t rng = 0x9E3779B97F4A7C15ull;
    static void callback(void* ref, void* frameRef, OSStatus st, VTEncodeInfoFlags flags, CMSampleBufferRef sb);
};

struct Run {
    // configuration
    const Codec* codec = nullptr;
    uint32_t W = 0, H = 0, N = 0, K = 0, chunks = 0, loopsTimed = 3, warmup = 1, depth = 16, sessions = 1;
    double fps = 60, stallMs = 250, durationS = 0, deadlineMs = 0;
    std::atomic<uint64_t> handedFrames{0};
    bool fresh = false, testSwap = false, annexb = true;
    std::string write = "none", outDir;
    SessionSpec spec;
    std::vector<CVPixelBufferRef> frames;  // the resident set, one per source frame
    const Source* src = nullptr;
    // --surfaces pool: each picture drawn from the session's pool and filled on the CPU as it is submitted (not a
    // timing mode), with every surface's release tracked.
    bool pool = false;
    uint32_t shuffle = 0;
    std::vector<double> submitMs, emitMs, releaseMs;  // [seq], pool mode; release = the IOSurface no longer in use
    std::vector<double> objReleaseMs;                 // [seq]: the CVPixelBuffer object let go of (sentinel)
    std::map<uint32_t, std::pair<uint64_t, IOSurfaceRef>> pending;  // surface id -> (seq, surface) submitted, in use
    std::atomic<bool> pollRun{false};
    std::atomic<uint64_t> submittedAll{0}, releasedAll{0}, maxInFlight{0}, emittedOutOfOrder{0}, releasedOnTake{0};
    std::atomic<uint64_t> maxOutstanding{0};  // submitted - emitted, any session
    uint32_t srcN = 0;
    std::mutex poolM;
    std::set<uint32_t> surfaceIds;
    size_t surfaceAlloc = 0;
    // time inside VTCompressionSessionEncodeFrame (it blocks when the encoder's queue is full)
    std::mutex blockM;
    double encodeCallMaxMs = 0, encodeCallSumMs = 0;
    // state
    std::vector<std::unique_ptr<ChunkOut>> out;  // [loop * chunks + chunk]
    std::atomic<uint32_t> next{0};
    std::atomic<bool> abort{false};
    std::atomic<uint64_t> errors{0}, dropped{0}, flushes{0}, chunkViolations{0}, encodeFailures{0};
    std::mutex errM;
    std::string firstError;
    // writer
    std::mutex wm;
    std::condition_variable wcv;
    std::deque<ChunkOut*> wq;
    bool wdone = false;
    std::atomic<uint64_t> writtenBytes{0};
    std::atomic<uint32_t> writeErrors{0};

    uint32_t loopsTotal() const { return warmup + loopsTimed; }
    ChunkOut& chunk(uint32_t loop, uint32_t c) { return *out[size_t(loop) * chunks + c]; }
    void fail(const std::string& e) {
        std::lock_guard l(errM);
        if (firstError.empty()) firstError = e;
        abort = true;
    }
};

void appendAnnexB(ChunkOut& c, CMSampleBufferRef sb, bool sync, bool hevc) {
    CMFormatDescriptionRef fd = CMSampleBufferGetFormatDescription(sb);
    static const uint8_t sc[4] = {0, 0, 0, 1};
    int nalLen = 4;
    if (sync) {
        size_t count = 0;
        OSStatus r = hevc ? CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, 0, nullptr, nullptr, &count, &nalLen)
                          : CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fd, 0, nullptr, nullptr, &count, &nalLen);
        for (size_t i = 0; r == noErr && i < count; ++i) {
            const uint8_t* ps = nullptr;
            size_t n = 0;
            if (hevc) CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, i, &ps, &n, nullptr, nullptr);
            else CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fd, i, &ps, &n, nullptr, nullptr);
            c.annexb.insert(c.annexb.end(), sc, sc + 4);
            c.annexb.insert(c.annexb.end(), ps, ps + n);
        }
    } else {
        size_t count = 0;
        if (hevc) CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, 0, nullptr, nullptr, &count, &nalLen);
        else CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fd, 0, nullptr, nullptr, &count, &nalLen);
    }
    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
    const size_t total = CMBlockBufferGetDataLength(bb);
    std::vector<uint8_t> tmp;
    char* p = nullptr;
    size_t atOffset = 0;
    if (CMBlockBufferGetDataPointer(bb, 0, &atOffset, nullptr, &p) != noErr || atOffset < total) {
        tmp.resize(total);
        CMBlockBufferCopyDataBytes(bb, 0, total, tmp.data());
        p = reinterpret_cast<char*>(tmp.data());
    }
    const uint8_t* d = reinterpret_cast<const uint8_t*>(p);
    size_t off = 0;
    while (off + size_t(nalLen) <= total) {
        uint32_t n = 0;
        for (int i = 0; i < nalLen; ++i) n = (n << 8) | d[off + i];
        off += size_t(nalLen);
        if (off + n > total) break;
        c.annexb.insert(c.annexb.end(), sc, sc + 4);
        c.annexb.insert(c.annexb.end(), d + off, d + off + n);
        off += n;
    }
}

void Enc::callback(void* ref, void* frameRef, OSStatus st, VTEncodeInfoFlags flags, CMSampleBufferRef sb) {
    Enc& e = *static_cast<Enc*>(ref);
    Run& r = *e.run;
    const double t = nowMs();
    const uint64_t seq = uint64_t(uintptr_t(frameRef));
    const uint32_t loop = uint32_t(seq / r.N), i = uint32_t(seq % r.N), ci = i / r.K;
    ChunkOut& c = r.chunk(loop, ci);
    const bool timed = loop >= r.warmup;
    if (st != noErr) {
        r.errors++;
        r.fail("encoder callback status " + std::to_string(st) + " at frame " + std::to_string(i));
    } else if (!sb || (flags & kVTEncodeInfo_FrameDropped)) {
        r.dropped++;
    } else {
        const size_t bytes = CMSampleBufferGetTotalSampleSize(sb);
        bool sync = true;
        CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, false);
        if (att && CFArrayGetCount(att) > 0) {
            CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(att, 0);
            CFBooleanRef ns = nullptr;
            if (CFDictionaryGetValueIfPresent(d, kCMSampleAttachmentKey_NotSync, (const void**)&ns) && ns && CFBooleanGetValue(ns)) sync = false;
        }
        {
            std::lock_guard l(c.m);
            if (!c.seenFirst) {
                c.seenFirst = true;
                if (!sync) c.firstNotKey = true;
            }
            if (sync) c.keys++;
            if (c.collect) {
                if (r.annexb) {
                    appendAnnexB(c, sb, sync, r.codec->type == kCMVideoCodecType_HEVC);
                } else {
                    Sample s;
                    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
                    s.size = CMBlockBufferGetDataLength(bb);
                    s.data = static_cast<uint8_t*>(malloc(s.size));
                    CMBlockBufferCopyDataBytes(bb, 0, s.size, s.data);
                    const CMTime base = CMTimeMake(c.ptsBase * 1000, int32_t(lround(r.fps * 1000)));
                    s.pts = CMTimeSubtract(CMSampleBufferGetPresentationTimeStamp(sb), base);
                    CMTime dts = CMSampleBufferGetDecodeTimeStamp(sb);
                    s.dts = CMTIME_IS_VALID(dts) ? CMTimeSubtract(dts, base) : kCMTimeInvalid;
                    s.dur = CMSampleBufferGetDuration(sb);
                    s.sync = sync;
                    s.fd = static_cast<CMFormatDescriptionRef>(CFRetain(CMSampleBufferGetFormatDescription(sb)));
                    c.samples.push_back(s);
                }
            }
        }
        const int64_t key = int64_t(loop) * r.chunks + ci;
        {
            std::lock_guard l(e.m);
            if (key < e.lastChunkKey) r.chunkViolations++;  // a frame of an earlier chunk after a later chunk's
            e.lastChunkKey = std::max(e.lastChunkKey, key);
            if (int64_t(seq) < e.lastEmitSeq) r.emittedOutOfOrder++;
            e.lastEmitSeq = std::max(e.lastEmitSeq, int64_t(seq));
        }
        if (r.pool) r.emitMs[seq] = t;
        if (timed) {
            e.slot->bytes += bytes;
            e.slot->frames++;
            std::lock_guard l(e.slot->m);
            e.slot->lastEmitMs = std::max(e.slot->lastEmitMs, t);
        }
    }
    {
        std::lock_guard l(e.m);
        e.emitted++;
    }
    e.cv.notify_all();
    if (c.emitted.fetch_add(1) + 1 == c.count) {
        c.doneMs = t;
        if (c.collect) {
            std::lock_guard l(r.wm);
            r.wq.push_back(&c);
            r.wcv.notify_one();
        }
    }
}

// ------------------------------------------------------------------------------------------------ run: writer

bool writeMov(Run& r, ChunkOut& c) {
    if (c.samples.empty()) return false;
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:@(c.path.c_str())];
        [[NSFileManager defaultManager] removeItemAtURL:url error:nil];
        NSError* err = nil;
        AVAssetWriter* w = [AVAssetWriter assetWriterWithURL:url fileType:AVFileTypeQuickTimeMovie error:&err];
        if (!w) {
            fprintf(stderr, "vtceil: AVAssetWriter: %s\n", err.localizedDescription.UTF8String);
            return false;
        }
        AVAssetWriterInput* in = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:nil sourceFormatHint:c.samples[0].fd];
        in.expectsMediaDataInRealTime = NO;
        [w addInput:in];
        if (![w startWriting]) {
            fprintf(stderr, "vtceil: startWriting: %s\n", w.error.localizedDescription.UTF8String);
            return false;
        }
        [w startSessionAtSourceTime:kCMTimeZero];
        bool ok = true;
        for (Sample& s : c.samples) {
            CMBlockBufferRef bb = nullptr;
            CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, s.data, s.size, kCFAllocatorMalloc, nullptr, 0, s.size, 0, &bb);
            s.data = nullptr;  // the block buffer frees it
            CMSampleTimingInfo ti{s.dur, s.pts, s.dts};
            CMSampleBufferRef sb = nullptr;
            CMSampleBufferCreateReady(kCFAllocatorDefault, bb, s.fd, 1, 1, &ti, 1, &s.size, &sb);
            CFRelease(bb);
            if (!s.sync) {
                CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, true);
                CFMutableDictionaryRef d = (CFMutableDictionaryRef)CFArrayGetValueAtIndex(att, 0);
                CFDictionarySetValue(d, kCMSampleAttachmentKey_NotSync, kCFBooleanTrue);
                CFDictionarySetValue(d, kCMSampleAttachmentKey_DependsOnOthers, kCFBooleanTrue);
            }
            while (!in.readyForMoreMediaData && w.status == AVAssetWriterStatusWriting) usleep(200);
            if (![in appendSampleBuffer:sb]) ok = false;
            CFRelease(sb);
            r.writtenBytes += s.size;
        }
        [in markAsFinished];
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [w finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(done); }];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        if (w.status != AVAssetWriterStatusCompleted) {
            fprintf(stderr, "vtceil: writing %s: %s\n", homeless(c.path).c_str(), w.error.localizedDescription.UTF8String);
            ok = false;
        }
        return ok;
    }
}

void writerLoop(Run& r) {
    for (;;) {
        ChunkOut* c = nullptr;
        {
            std::unique_lock l(r.wm);
            r.wcv.wait(l, [&] { return r.wdone || !r.wq.empty(); });
            if (r.wq.empty()) return;
            c = r.wq.front();
            r.wq.pop_front();
        }
        bool ok;
        if (r.annexb) {
            FILE* f = fopen(c->path.c_str(), "wb");
            ok = f && fwrite(c->annexb.data(), 1, c->annexb.size(), f) == c->annexb.size();
            if (f && fclose(f) != 0) ok = false;
            r.writtenBytes += c->annexb.size();
            std::vector<uint8_t>().swap(c->annexb);
        } else {
            ok = writeMov(r, *c);
            for (Sample& s : c->samples) {
                free(s.data);
                if (s.fd) CFRelease(s.fd);
            }
            std::vector<Sample>().swap(c->samples);
        }
        if (!ok) r.writeErrors++;
        c->writtenMs = nowMs();
    }
}

// ------------------------------------------------------------------------------------------------ run: workers

class Barrier {
public:
    explicit Barrier(int n) : n_(n) {}
    void wait() {
        std::unique_lock l(m_);
        const uint64_t gen = gen_;
        if (++count_ == n_) {
            count_ = 0;
            gen_++;
            cv_.notify_all();
        } else {
            cv_.wait(l, [&] { return gen_ != gen; });
        }
    }
private:
    std::mutex m_;
    std::condition_variable cv_;
    int n_, count_ = 0;
    uint64_t gen_ = 0;
};

CFDictionaryRef forceKeyFrame() {
    static CFDictionaryRef d = (CFDictionaryRef)CFBridgingRetain(@{(id)kVTEncodeFrameOptionKey_ForceKeyFrame : @YES});
    return d;
}

bool openEnc(Run& r, Enc& e, SlotStats& slot) {
    SessionInfo info;
    const double t0 = nowMs();
    e.s = openSession(r.spec, &Enc::callback, &e, info);
    const double dt = nowMs() - t0;
    {
        std::lock_guard l(slot.m);
        slot.createMs += dt;
        slot.createMaxMs = std::max(slot.createMaxMs, dt);
        slot.creates++;
    }
    if (!e.s || !info.error.empty()) {
        r.fail(info.error.empty() ? "session creation failed" : info.error);
        closeSession(e.s);
        e.s = nullptr;
        return false;
    }
    e.pts = 0;
    e.submitted = e.emitted = 0;
    e.lastChunkKey = e.lastEmitSeq = -1;
    return true;
}

void releaseBatch(Enc& e) {
    for (CVPixelBufferRef pb : e.batch) CVPixelBufferRelease(pb);
    e.batch.clear();
}

void drain(Run& r, Enc& e) {
    if (!e.s) return;
    OSStatus st = VTCompressionSessionCompleteFrames(e.s, kCMTimeInvalid);
    if (st != noErr) r.fail("CompleteFrames: " + std::to_string(st));
}

void atomicMax(std::atomic<uint64_t>& a, uint64_t v) {
    uint64_t cur = a.load();
    while (v > cur && !a.compare_exchange_weak(cur, v)) {
    }
}

void onBufferObjectReleased(void* ctx, uint64_t seq, bool) {
    static_cast<Run*>(ctx)->objReleaseMs[seq] = nowMs();
}

// A submitted surface is let go of when its IOSurface is no longer in use (the encoder service holds it in use while
// it reads it; the CVPixelBuffer object itself is dropped at once). Seen by polling, or at the latest when the pool
// hands the same surface out again (counted: released_on_take).
void markReleased(Run& r, std::map<uint32_t, std::pair<uint64_t, IOSurfaceRef>>::iterator it, double t, bool onTake) {
    r.releaseMs[it->second.first] = t;
    r.releasedAll++;
    if (onTake) r.releasedOnTake++;
    CFRelease(it->second.second);
    r.pending.erase(it);
}
void pollSurfaces(Run& r) {
    while (r.pollRun) {
        {
            std::lock_guard l(r.poolM);
            for (auto it = r.pending.begin(); it != r.pending.end();) {
                auto cur = it++;
                if (!IOSurfaceIsInUse(cur->second.second)) markReleased(r, cur, nowMs(), false);
            }
        }
        usleep(50);
    }
}

// --surfaces pool: a surface from the session's pool (or from a shuffled batch taken ahead), filled with picture
// `picture` and tagged; the caller owns the returned reference.
CVPixelBufferRef takeSurface(Run& r, Enc& e, uint64_t seq, uint32_t picture) {
    CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(e.s);
    if (!pool) {
        r.fail("the session has no pixel buffer pool");
        return nullptr;
    }
    auto acquire = [&]() -> CVPixelBufferRef {
        CVPixelBufferRef pb = nullptr;
        gTakingSurface = true;
        CVReturn cr = CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &pb);
        gTakingSurface = false;
        if (cr != kCVReturnSuccess || !pb) {
            r.fail("pool allocation failed: " + std::to_string(cr));
            return nullptr;
        }
        if (IOSurfaceRef s = CVPixelBufferGetIOSurface(pb)) {
            std::lock_guard l(r.poolM);
            r.surfaceIds.insert(IOSurfaceGetID(s));
            r.surfaceAlloc = IOSurfaceGetAllocSize(s);
            if (auto it = r.pending.find(IOSurfaceGetID(s)); it != r.pending.end()) markReleased(r, it, nowMs(), true);
        }
        return pb;
    };
    CVPixelBufferRef pb = nullptr;
    if (r.shuffle > 1) {
        if (e.batch.empty()) {
            for (uint32_t b = 0; b < r.shuffle; ++b)
                if (CVPixelBufferRef x = acquire()) e.batch.push_back(x);
                else break;
            for (size_t k = e.batch.size(); k > 1; --k) {  // Fisher-Yates with a fixed xorshift stream
                e.rng ^= e.rng << 13, e.rng ^= e.rng >> 7, e.rng ^= e.rng << 17;
                std::swap(e.batch[k - 1], e.batch[e.rng % k]);
            }
        }
        if (e.batch.empty()) return nullptr;
        pb = e.batch.back();
        e.batch.pop_back();
    } else {
        pb = acquire();
    }
    if (!pb) return nullptr;
    gTakingSurface = true;  // a sentinel left on a recycled buffer would die here, not when the encoder let go
    CVPixelBufferLockBaseAddress(pb, 0);
    const bool filled = fillPixelBuffer(pb, r.src->view(picture));
    CVPixelBufferUnlockBaseAddress(pb, 0);
    CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey, tagPrimaries(), kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey, tagTransfer(), kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, tagMatrix(), kCVAttachmentMode_ShouldPropagate);
    VTCeilSentinel* sentinel = [VTCeilSentinel new];
    sentinel->onRelease = &onBufferObjectReleased;
    sentinel->ctx = &r;
    sentinel->seq = seq;
    CVBufferSetAttachment(pb, CFSTR("VTCeilSentinel"), (__bridge CFTypeRef)sentinel, kCVAttachmentMode_ShouldNotPropagate);
    gTakingSurface = false;
    if (!filled) {
        r.fail("cannot fill the pool's format " + fourccStr(CVPixelBufferGetPixelFormatType(pb)));
        CVPixelBufferRelease(pb);
        return nullptr;
    }
    return pb;
}

// Encodes one chunk on `e`; returns false when the run is aborted.
bool encodeChunk(Run& r, Enc& e, SlotStats& slot, uint32_t loop, uint32_t ci) {
    ChunkOut& c = r.chunk(loop, ci);
    const bool timed = loop >= r.warmup;
    c.ptsBase = e.pts;
    for (uint32_t k = 0; k < c.count; ++k) {
        if (r.abort) return false;
        const uint32_t i = c.first + k;
        uint32_t src = i;  // the picture whose content this frame carries
        if (r.testSwap && loop == 0 && ci == 0 && c.count >= 3 && (k == 1 || k == 2)) src = c.first + (k == 1 ? 2 : 1);
        {
            std::unique_lock l(e.m);
            while (e.submitted - e.emitted >= r.depth && !r.abort) {
                const uint64_t before = e.emitted;
                if (!e.cv.wait_for(l, std::chrono::microseconds(int64_t(r.stallMs * 1000)), [&] { return e.submitted - e.emitted < r.depth; }) &&
                    e.emitted == before) {
                    // The encoder holds every frame it has and waits for more: tell it to finish them.
                    l.unlock();
                    VTCompressionSessionCompleteFrames(e.s, kCMTimeInvalid);
                    r.flushes++;
                    l.lock();
                }
            }
            e.submitted++;
            atomicMax(r.maxOutstanding, e.submitted - e.emitted);
        }
        const uint64_t seq = uint64_t(loop) * r.N + i;
        CVPixelBufferRef pb = r.pool ? takeSurface(r, e, seq, src) : r.frames[src % r.srcN];
        if (!pb) {
            std::lock_guard l(e.m);
            e.submitted--;
            return false;
        }
        const CMTime pts = CMTimeMake(e.pts * 1000, int32_t(lround(r.fps * 1000)));
        const CMTime dur = CMTimeMake(1000, int32_t(lround(r.fps * 1000)));
        e.pts++;
        if (timed) {
            const double t = nowMs();
            std::lock_guard l(slot.m);
            slot.firstSubmitMs = std::min(slot.firstSubmitMs, t);
        }
        VTEncodeInfoFlags flags = 0;
        const double c0 = nowMs();
        if (r.pool) {
            r.submitMs[seq] = c0;
            atomicMax(r.maxInFlight, ++r.submittedAll - r.releasedAll);
            slot.order.push_back(seq);
        }
        OSStatus st = VTCompressionSessionEncodeFrame(e.s, pb, pts, dur, k == 0 ? forceKeyFrame() : nullptr,
                                                      reinterpret_cast<void*>(uintptr_t(seq)), &flags);
        const double c1 = nowMs();
        {
            std::lock_guard l(r.blockM);
            r.encodeCallMaxMs = std::max(r.encodeCallMaxMs, c1 - c0);
            r.encodeCallSumMs += c1 - c0;
        }
        if (r.pool) {
            if (IOSurfaceRef sf = CVPixelBufferGetIOSurface(pb); sf && st == noErr) {
                std::lock_guard l(r.poolM);
                r.pending[IOSurfaceGetID(sf)] = {seq, (IOSurfaceRef)CFRetain(sf)};
            }
            CVPixelBufferRelease(pb);  // the encoder holds it now, as long as it needs it
        }
        if (st != noErr) {
            r.encodeFailures++;
            r.fail("EncodeFrame: " + std::to_string(st));
            std::lock_guard l(e.m);
            e.submitted--;
            return false;
        }
    }
    return true;
}

void worker(Run& r, int slotIndex, SlotStats& slot, Barrier& b, const std::vector<std::vector<std::pair<uint32_t, uint32_t>>>& phases,
            std::vector<std::atomic<uint32_t>>& cursors) {
    Enc e;
    e.run = &r;
    e.slot = &slot;
    if (!r.fresh) openEnc(r, e, slot);
    b.wait();  // A: sessions ready
    for (size_t ph = 0; ph < phases.size(); ++ph) {
        b.wait();  // phase start (the main thread has taken its snapshots)
        for (;;) {
            if (r.abort) break;
            // --duration: chunks are handed out until the deadline (never past the loops allocated for it).
            if (ph == 1 && r.durationS > 0 && nowMs() >= r.deadlineMs) break;
            const uint32_t j = cursors[ph].fetch_add(1);
            if (j >= phases[ph].size()) break;
            auto [loop, ci] = phases[ph][j];
            r.chunk(loop, ci).handed = true;
            if (ph == 1) r.handedFrames += r.chunk(loop, ci).count;
            if (r.fresh) {
                if (!openEnc(r, e, slot)) break;
                encodeChunk(r, e, slot, loop, ci);
                drain(r, e);
                releaseBatch(e);
                closeSession(e.s);
                e.s = nullptr;
            } else {
                encodeChunk(r, e, slot, loop, ci);
            }
        }
        if (!r.fresh) drain(r, e);
        b.wait();  // phase end
    }
    releaseBatch(e);
    closeSession(e.s);
    (void)slotIndex;
}

// ------------------------------------------------------------------------------------------------ run: verify

struct PlaneErr {
    double y = 0, u = 0, v = 0;
};
double mse(const uint8_t* a, const uint8_t* b, size_t n) {
    uint64_t s = 0;
    for (size_t i = 0; i < n; ++i) {
        const int d = int(a[i]) - int(b[i]);
        s += uint64_t(d * d);
    }
    return double(s) / double(n);
}
double psnr(double m) { return m <= 0 ? 99.0 : std::min(99.0, 10.0 * log10(255.0 * 255.0 / m)); }

std::string shq(const std::string& s) {
    std::string o = "'";
    for (char c : s) o += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return o + "'";
}

struct VerifyStats {
    uint32_t decoded = 0, misordered = 0, lowPsnr = 0;
    double minY = 99, minU = 99, minV = 99, sumY = 0, sumU = 0, sumV = 0;
    std::vector<std::string> problems;
};

// Decodes `file` with ffmpeg to yuv420p and compares decoded frame k with source frame first+k; `rows` gets one TSV
// line per frame. A frame is misordered when it is not closer to its own source than to a differing neighbour's.
void decodeCompare(const std::string& ffmpeg, const std::string& file, const char* demux, const Source& src, uint32_t first,
                   uint32_t expect, double minPsnr, const std::string& label, VerifyStats& vs, FILE* rows) {
    std::string cmd = shq(ffmpeg) + " -v error -nostdin " + (demux ? std::string("-f ") + demux + " " : "") + "-i " + shq(file) +
                      " -fps_mode passthrough -f rawvideo -pix_fmt yuv420p -";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        vs.problems.push_back(label + ": cannot run ffmpeg");
        return;
    }
    const size_t fb = src.frameBytes(), ys = size_t(src.W) * src.H, cs = ys / 4;
    std::vector<uint8_t> buf(fb);
    uint32_t k = 0;
    while (fread(buf.data(), 1, fb, p) == fb) {
        const uint32_t i = first + k;
        if (k >= expect || i >= src.N) {
            k++;
            continue;
        }
        const uint8_t* s = src.frame(i);
        const double my = mse(buf.data(), s, ys), mu = mse(buf.data() + ys, s + ys, cs), mv = mse(buf.data() + ys + cs, s + ys + cs, cs);
        const double py = psnr(my), pu = psnr(mu), pv = psnr(mv);
        bool misordered = false;
        for (int64_t nb : {int64_t(i) - 1, int64_t(i) + 1}) {
            if (nb < 0 || nb >= int64_t(src.N)) continue;
            const uint8_t* sn = src.frame(uint32_t(nb));
            if (mse(s, sn, ys) == 0) continue;  // identical neighbours say nothing about order
            if (mse(buf.data(), sn, ys) <= my) misordered = true;
        }
        if (misordered) {
            vs.misordered++;
            if (vs.problems.size() < 20) vs.problems.push_back(label + ": frame " + std::to_string(i) + " is not closest to its own source");
        }
        if (std::min({py, pu, pv}) < minPsnr) {
            vs.lowPsnr++;
            if (vs.problems.size() < 20) vs.problems.push_back(label + ": frame " + std::to_string(i) + " PSNR below " + std::to_string(minPsnr));
        }
        vs.minY = std::min(vs.minY, py);
        vs.minU = std::min(vs.minU, pu);
        vs.minV = std::min(vs.minV, pv);
        vs.sumY += py;
        vs.sumU += pu;
        vs.sumV += pv;
        vs.decoded++;
        if (rows) fprintf(rows, "%s\t%u\t%.3f\t%.3f\t%.3f\t%d\n", label.c_str(), i, py, pu, pv, int(misordered));
        k++;
    }
    const int rc = pclose(p);
    if (rc != 0) vs.problems.push_back(label + ": ffmpeg exited " + std::to_string(rc));
    if (k != expect) vs.problems.push_back(label + ": decoded " + std::to_string(k) + " frames, expected " + std::to_string(expect));
}

std::string exeDir() {
    char buf[4096];
    uint32_t n = sizeof buf;
    if (_NSGetExecutablePath(buf, &n) != 0) return ".";
    char real[PATH_MAX];
    if (!realpath(buf, real)) return ".";
    std::string s = real;
    return s.substr(0, s.rfind('/'));
}

// ------------------------------------------------------------------------------------------------ run

int cmdRun(const Args& a) {
    Run r;
    r.codec = codecByName(a.get("--codec", "hevc"));
    if (!r.codec) die("unknown --codec %s", a.get("--codec").c_str());
    if (sscanf(a.get("--size", "").c_str(), "%ux%u", &r.W, &r.H) != 2 || r.W % 2 || r.H % 2) die("--size WxH (even) is required");
    const std::string srcPath = a.get("--src");
    if (srcPath.empty()) die("--src FILE.yuv is required");
    r.sessions = uint32_t(a.num("--sessions", 1));
    r.loopsTimed = uint32_t(a.num("--loops", 3));
    r.warmup = uint32_t(a.num("--warmup", 1));
    r.depth = uint32_t(a.num("--depth", 16));
    r.fps = a.num("--fps", 60);
    r.stallMs = a.num("--stall-ms", 250);
    r.testSwap = a.has("--test-swap");
    r.durationS = a.num("--duration", 0);
    const std::string surfaces = a.get("--surfaces", "resident");
    if (surfaces != "resident" && surfaces != "pool") die("--surfaces resident|pool");
    r.pool = surfaces == "pool";
    r.shuffle = uint32_t(a.num("--shuffle", 0));
    if (r.shuffle && !r.pool) die("--shuffle needs --surfaces pool");
    const std::string mode = a.get("--chunk-mode", "reuse");
    if (mode != "reuse" && mode != "fresh") die("--chunk-mode reuse|fresh");
    r.fresh = mode == "fresh";
    if (r.sessions < 1 || r.depth < 1 || r.loopsTimed < 1) die("--sessions, --depth and --loops must be at least 1");
    if (r.warmup < 1 && (a.has("--verify") || a.has("--out"))) die("--warmup 0 leaves no first loop to write or verify");

    // Source: mapped, never read during timing.
    int fd = open(srcPath.c_str(), O_RDONLY);
    if (fd < 0) die("cannot open %s", srcPath.c_str());
    struct stat st {};
    fstat(fd, &st);
    Source src;
    src.W = r.W;
    src.H = r.H;
    const uint32_t inFile = uint32_t(uint64_t(st.st_size) / src.frameBytes());
    if (inFile == 0) die("%s holds no whole %ux%u I420 frame", srcPath.c_str(), r.W, r.H);
    if (uint64_t(st.st_size) % src.frameBytes()) fprintf(stderr, "vtceil: %s: size is not a whole number of frames; the rest is ignored\n", srcPath.c_str());
    src.srcN = a.has("--frames") ? std::min(inFile, uint32_t(a.num("--frames", inFile))) : inFile;
    src.N = a.has("--clip") ? uint32_t(a.num("--clip", 0)) : src.srcN;
    if (src.N < 1 || src.srcN < 1) die("--frames and --clip must be at least 1");
    src.base = static_cast<const uint8_t*>(mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0));
    if (src.base == MAP_FAILED) die("mmap %s failed", srcPath.c_str());
    r.N = src.N;
    r.srcN = src.srcN;
    r.src = &src;
    r.K = a.has("--chunk") && a.num("--chunk", 0) > 0 ? std::min(uint32_t(a.num("--chunk", 0)), r.N) : r.N;
    r.chunks = (r.N + r.K - 1) / r.K;
    // --duration: enough loops for 2,000 fps over the duration (a run that uses them all is flagged).
    if (r.durationS > 0) r.loopsTimed = uint32_t(ceil(r.durationS * 2000 / r.N)) + 1;

    // Encoder settings.
    SessionSpec& sp = r.spec;
    sp.codec = r.codec;
    sp.w = r.W;
    sp.h = r.H;
    sp.fps = r.fps;
    sp.hw = a.has("--software") ? "off" : a.get("--hw", "require");
    sp.encoderId = a.get("--encoder-id");
    sp.preset = a.get("--preset");
    sp.lenient = a.has("--lenient");
    const bool interframe = !r.codec->prores;
    std::map<std::string, std::string> props;  // later entries win
    std::vector<std::string> order;
    auto put = [&](const std::string& k, const std::string& v) {
        if (!props.count(k)) order.push_back(k);
        props[k] = v;
    };
    const std::string base = a.get("--base", "production");
    if (base != "production" && base != "none") die("--base production|none");
    const bool rateGiven = a.has("--bitrate") || a.has("--cbr") || a.has("--cqf") ||
                           std::any_of(a.props.begin(), a.props.end(), [](const std::string& s) {
                               return s.rfind("AverageBitRate=", 0) == 0 || s.rfind("ConstantBitRate=", 0) == 0 || s.rfind("VariableBitRate=", 0) == 0 ||
                                      s.rfind("ConstantQualityFactor=", 0) == 0;
                           });
    put("ExpectedFrameRate", a.get("--fps", "60"));
    if (base == "production" && interframe) {
        put("RealTime", "0");
        put("ProfileLevel", r.codec->type == kCMVideoCodecType_HEVC ? "main" : "high");
        put("AllowFrameReordering", "0");
        put("MaxKeyFrameInterval", "120");
        if (!rateGiven) put("Quality", "0.8");
    }
    if (interframe) {
        put("AllowOpenGOP", "0");  // closed chunks; refused by some encoders, recorded
        sp.soft.insert("AllowOpenGOP");
    }
    const std::pair<const char*, const char*> conv[] = {
        {"--quality", "Quality"}, {"--cqf", "ConstantQualityFactor"}, {"--speed", "PrioritizeEncodingSpeedOverQuality"},
        {"--realtime", "RealTime"}, {"--power", "MaximizePowerEfficiency"}, {"--reorder", "AllowFrameReordering"},
        {"--keyint", "MaxKeyFrameInterval"}, {"--profile", "ProfileLevel"}, {"--saqp", "SpatialAdaptiveQPLevel"},
        {"--lookahead", "SuggestedLookAheadFrameCount"}, {"--refs", "ReferenceBufferCount"}, {"--open-gop", "AllowOpenGOP"},
    };
    for (auto [flag, name] : conv)
        if (a.has(flag)) {
            put(name, a.get(flag));
            if (std::string(name) == "AllowOpenGOP") sp.soft.erase("AllowOpenGOP");
        }
    if (a.has("--bitrate")) put("AverageBitRate", std::to_string(llround(a.num("--bitrate", 0) * 1e6)));
    if (a.has("--cbr")) put("ConstantBitRate", std::to_string(llround(a.num("--cbr", 0) * 1e6)));
    for (const std::string& p : a.props) {
        size_t eq = p.find('=');
        if (eq == std::string::npos) die("--prop Name=Value");
        put(p.substr(0, eq), p.substr(eq + 1));
        if (p.substr(0, eq) == "AllowOpenGOP") sp.soft.erase("AllowOpenGOP");
    }
    for (auto& k : order) sp.props.push_back({k, props[k]});

    // Native input: a session without source attributes says what it wants.
    SessionInfo probeInfo;
    VTCompressionSessionRef ps = openSession(sp, nullptr, nullptr, probeInfo);
    if (!ps || !probeInfo.error.empty()) {
        closeSession(ps);
        NSDictionary* errLine = @{@"tool" : @"vtceil", @"tag" : @(a.get("--tag").c_str()), @"error" : @(probeInfo.error.c_str()),
                                  @"refused" : probeInfo.refused, @"codec" : @(r.codec->name), @"machine" : machineInfo()};
        std::string line = toJsonLine(errLine);
        if (a.has("--json")) appendLine(a.get("--json"), line);
        printf("%s\n", line.c_str());
        return 2;
    }
    closeSession(ps);
    OSType input = 0;
    const std::string want = a.get("--input", "auto");
    if (want != "auto") {
        input = fourccOf(want);
        if (!canConvert(input)) die("--input %s: this harness cannot fill that format", want.c_str());
    } else {
        const bool deep = props.count("ProfileLevel") && props["ProfileLevel"].find("10") != std::string::npos;
        for (int pass = 0; pass < 2 && !input; ++pass)
            for (NSString* f in probeInfo.nativeFormats) {
                OSType t = fourccOf(f.UTF8String);
                if (canConvert(t) && (pass == 1 || !deep || isTenBitOrMore(t))) {
                    input = t;
                    break;
                }
            }
        if (!input) die("none of the encoder's native formats (%s) can be filled here; pass --input", [[probeInfo.nativeFormats componentsJoinedByString:@","] UTF8String]);
    }
    sp.input = input;

    // The resident set.
    const double tLoad = nowMs();
    size_t resident = 0;
    r.frames.resize(r.pool ? 0 : r.srcN);
    NSDictionary* pbAttrs = @{(id)kCVPixelBufferIOSurfacePropertiesKey : @{}};
    for (uint32_t i = 0; i < r.frames.size(); ++i) {
        CVPixelBufferRef pb = nullptr;
        if (CVPixelBufferCreate(kCFAllocatorDefault, r.W, r.H, input, (__bridge CFDictionaryRef)pbAttrs, &pb) != kCVReturnSuccess) die("CVPixelBufferCreate %s failed at frame %u", fourccStr(input).c_str(), i);
        if (i == 0) {
            resident = CVPixelBufferGetDataSize(pb) * r.srcN;
            const double mem = double(sysctlInt("hw.memsize"));
            if (double(resident) > 0.5 * mem && !a.has("--force"))
                die("the resident set would take %.1f GB, over half of this machine's memory; use --frames or --force", resident / 1e9);
        }
        CVPixelBufferLockBaseAddress(pb, 0);
        if (!fillPixelBuffer(pb, src.view(i))) die("cannot fill %s", fourccStr(input).c_str());
        CVPixelBufferUnlockBaseAddress(pb, 0);
        CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey, tagPrimaries(), kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey, tagTransfer(), kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, tagMatrix(), kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferChromaLocationTopFieldKey, kCVImageBufferChromaLocation_Center, kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferChromaLocationBottomFieldKey, kCVImageBufferChromaLocation_Center, kCVAttachmentMode_ShouldPropagate);
        r.frames[i] = pb;
    }
    const double loadMs = nowMs() - tLoad;

    // Output.
    r.outDir = a.get("--out");
    r.write = a.has("--no-write") ? "none" : a.get("--write", r.outDir.empty() ? "none" : "first");
    if (r.write != "none" && r.write != "first" && r.write != "all") die("--write none|first|all");
    if (r.write != "none" && r.outDir.empty()) die("--write %s needs --out DIR", r.write.c_str());
    const std::string container = a.get("--container", "auto");
    // An Annex B stream carries no timestamps, and ffmpeg muxes a raw stream with B-frames with pts = dts (frames out
    // of order in the joined file): a stream that may reorder goes into .mov, which keeps each sample's pts and dts.
    const bool reorder = interframe && (!props.count("AllowFrameReordering") || props["AllowFrameReordering"] == "1" ||
                                        props["AllowFrameReordering"] == "true");
    r.annexb = container == "annexb" || (container == "auto" && !r.codec->prores && !reorder);
    if (r.annexb && r.codec->prores) die("ProRes has no Annex B form; use --container mov");
    if (r.annexb && reorder) die("frame reordering on: Annex B chunks cannot be joined with their timestamps; use --container mov");
    const std::string ext = r.annexb ? (r.codec->type == kCMVideoCodecType_HEVC ? "hevc" : "h264") : "mov";
    if (a.has("--verify") && r.write == "none") die("--verify needs --out DIR (and --write first|all)");
    const uint32_t wslots = std::max(1u, uint32_t(a.num("--writers", 1)));
    if (!r.outDir.empty()) {
        if (![[NSFileManager defaultManager] createDirectoryAtPath:@(r.outDir.c_str()) withIntermediateDirectories:YES attributes:nil error:nil])
            die("cannot create %s", homeless(r.outDir).c_str());
        if (r.write == "all")
            for (uint32_t l = 0; l < 2 * wslots; ++l) mkdir((r.outDir + "/loop" + std::to_string(l)).c_str(), 0755);
    }
    r.out.resize(size_t(r.loopsTotal()) * r.chunks);
    if (r.pool) {
        r.submitMs.assign(size_t(r.loopsTotal()) * r.N, 0);
        r.emitMs.assign(r.submitMs.size(), 0);
        r.releaseMs.assign(r.submitMs.size(), 0);
        r.objReleaseMs.assign(r.submitMs.size(), 0);
    }
    std::thread poller;
    if (r.pool) {
        r.pollRun = true;
        poller = std::thread([&] { pollSurfaces(r); });
    }
    for (uint32_t l = 0; l < r.loopsTotal(); ++l)
        for (uint32_t c = 0; c < r.chunks; ++c) {
            auto o = std::make_unique<ChunkOut>();
            o->loop = l;
            o->index = c;
            o->first = c * r.K;
            o->count = std::min(r.K, r.N - o->first);
            o->collect = r.write == "all" || (r.write == "first" && l == 0);
            char name[64];
            snprintf(name, sizeof name, "chunk_%04u.%s", c, ext.c_str());
            // --write all: the timed loops take turns over 2 x writers directories (bounded disk; one writer
            // finishes a file before a later loop's chunk of the same name reaches it).
            o->path = r.outDir + (l < r.warmup ? "" : "/loop" + std::to_string((l - r.warmup) % (2 * wslots))) + "/" + name;
            r.out[size_t(l) * r.chunks + c] = std::move(o);
        }
    std::vector<std::thread> writers;
    if (r.write != "none")
        for (int i = 0; i < int(a.num("--writers", 1)); ++i) writers.emplace_back([&] { writerLoop(r); });

    // Phases: the warm-up loops, then the timed loops; chunks handed out in order.
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> phases(2);
    for (uint32_t l = 0; l < r.loopsTotal(); ++l)
        for (uint32_t c = 0; c < r.chunks; ++c) phases[l < r.warmup ? 0 : 1].push_back({l, c});
    std::vector<std::atomic<uint32_t>> cursors(2);
    cursors[0] = 0;
    cursors[1] = 0;
    std::vector<std::unique_ptr<SlotStats>> slots;
    for (uint32_t i = 0; i < r.sessions; ++i) slots.push_back(std::make_unique<SlotStats>());
    Barrier b(int(r.sessions) + 1);
    NSArray* loadStart = loadAvg();
    std::vector<std::thread> threads;
    for (uint32_t i = 0; i < r.sessions; ++i) threads.emplace_back([&, i] { worker(r, int(i), *slots[i], b, phases, cursors); });
    b.wait();  // A: sessions open
    // Session creation in reuse mode happens before timing; keep its cost apart from fresh mode's.
    double reuseCreateMs = 0;
    if (!r.fresh)
        for (auto& s : slots) {
            reuseCreateMs = std::max(reuseCreateMs, s->createMaxMs);
            s->createMs = s->createMaxMs = 0;
            s->creates = 0;
        }
    const double tw0 = nowMs();
    b.wait();  // warm-up starts
    b.wait();  // warm-up done
    const double warmMs = nowMs() - tw0;
    // --start-at: concurrent processes (matrix.py's parallel rows) start their timed loops at one instant.
    double startLateMs = 0;
    if (a.has("--start-at")) {
        const double at = a.num("--start-at", 0) * 1e3;
        const double now = [[NSDate date] timeIntervalSince1970] * 1e3;
        if (at > now) std::this_thread::sleep_for(std::chrono::microseconds(int64_t((at - now) * 1e3)));
        else startLateMs = now - at;
    }
    if (r.fresh)  // count only the timed loops' session creations
        for (auto& s : slots) s->createMs = s->createMaxMs = 0, s->creates = 0;
    ProcSnapshot p0 = snapshotProcs();
    const double cpu0 = processCpuMs();
    r.deadlineMs = nowMs() + r.durationS * 1e3;
    b.wait();  // timed loops start
    b.wait();  // timed loops done
    const double cpu1 = processCpuMs();
    ProcSnapshot p1 = snapshotProcs();
    NSArray* loadEnd = loadAvg();
    for (auto& t : threads) t.join();
    {
        std::lock_guard l(r.wm);
        r.wdone = true;
        r.wcv.notify_all();
    }
    for (auto& t : writers) t.join();
    for (int w = 0; r.pool && w < 200 && r.releasedAll < r.submittedAll; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (r.pool) {
        r.pollRun = false;
        poller.join();
    }

    // Figures.
    double t0 = 1e300, t1 = 0, lastWritten = 0;
    uint64_t frames = 0, bytes = 0;
    NSMutableArray* perFps = [NSMutableArray array];
    NSMutableArray* perFrames = [NSMutableArray array];
    double createSum = 0, createMax = 0;
    uint32_t creates = 0;
    for (auto& s : slots) {
        t0 = std::min(t0, s->firstSubmitMs);
        t1 = std::max(t1, s->lastEmitMs);
        frames += s->frames;
        bytes += s->bytes;
        const double span = s->lastEmitMs - s->firstSubmitMs;
        [perFps addObject:@(r3(span > 0 ? s->frames * 1e3 / span : 0))];
        [perFrames addObject:@(s->frames.load())];
        createSum += s->createMs;
        createMax = std::max(createMax, s->createMaxMs);
        creates += s->creates;
    }
    uint32_t firstNotKey = 0, incomplete = 0;
    for (uint32_t l = 0; l < r.loopsTotal(); ++l)
        for (uint32_t c = 0; c < r.chunks; ++c) {
            ChunkOut& o = r.chunk(l, c);
            if (o.firstNotKey) firstNotKey++;
            if (o.handed && o.emitted != o.count) incomplete++;
            if (l >= r.warmup) {
                lastWritten = std::max(lastWritten, o.writtenMs);
            }
        }
    const double wallMs = t1 - t0;
    double svcMs = 0, svcOursMs = 0;
    std::set<pid_t> svcPids;
    std::vector<std::pair<double, std::string>> others;
    for (auto& [pid, s1] : p1) {
        auto it = p0.find(pid);
        const double d = s1.cpuMs - (it == p0.end() ? 0 : it->second.cpuMs);
        if (pid == getpid() || d <= 0) continue;
        if (isEncoderService(s1.name)) {
            svcMs += d;
            svcPids.insert(pid);
            if (s1.responsible == getpid()) svcOursMs += d;
        } else {
            others.push_back({d, s1.name});
        }
    }
    std::sort(others.rbegin(), others.rend());
    NSMutableArray* otherTop = [NSMutableArray array];
    for (size_t i = 0; i < others.size() && i < 3; ++i) [otherTop addObject:@{@"name" : @(others[i].second.c_str()), @"cpu_ms" : @(r3(others[i].first))}];

    // The session as configured (one more, outside timing, for the record).
    SessionInfo info;
    VTCompressionSessionRef rec = openSession(sp, nullptr, nullptr, info);
    closeSession(rec);

    NSMutableDictionary* j = [NSMutableDictionary dictionary];
    j[@"tool"] = @"vtceil";
    j[@"build"] = @VTCEIL_BUILD;
    j[@"tag"] = @(a.get("--tag").c_str());
    j[@"time_utc"] = [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]];
    j[@"machine"] = machineInfo();
    j[@"load_start"] = loadStart;
    j[@"load_end"] = loadEnd;
    NSMutableDictionary* cfg = [NSMutableDictionary dictionary];
    for (auto& [k, v] : a.kv) cfg[@(k.substr(2).c_str())] = @(homeless(v).c_str());
    for (auto& f : a.flags) cfg[@(f.substr(2).c_str())] = @YES;
    cfg[@"codec"] = @(r.codec->name);
    cfg[@"sessions"] = @(r.sessions);
    cfg[@"chunk"] = @(r.K);
    cfg[@"chunks"] = @(r.chunks);
    cfg[@"chunk_mode"] = @(mode.c_str());
    cfg[@"loops"] = @(r.loopsTimed);
    cfg[@"warmup"] = @(r.warmup);
    cfg[@"depth"] = @(r.depth);
    cfg[@"fps"] = @(r.fps);
    cfg[@"hw"] = @(sp.hw.c_str());
    cfg[@"write"] = @(r.write.c_str());
    cfg[@"container"] = r.write == "none" ? @"none" : @(r.annexb ? "annexb" : "mov");
    NSMutableDictionary* req = [NSMutableDictionary dictionary];
    for (auto& [k, v] : sp.props) req[@(k.c_str())] = @(v.c_str());
    cfg[@"props"] = req;
    if (!sp.preset.empty()) cfg[@"preset"] = @(sp.preset.c_str());
    if (a.props.size()) cfg[@"prop"] = @"(see props)";
    j[@"config"] = cfg;
    j[@"source"] = @{
        @"path" : @(homeless(srcPath).c_str()),
        @"size" : [NSString stringWithFormat:@"%ux%u", r.W, r.H],
        @"frames" : @(r.N),
        @"input_format" : @(fourccStr(input).c_str()),
        @"resident_mb" : @(r3(resident / 1e6)),
        @"load_ms" : @(r3(loadMs)),
    };
    j[@"encoder"] = @{
        @"id" : @(info.encoderId.c_str()),
        @"hardware" : @(info.hardware),
        @"native_formats" : info.nativeFormats,
        @"set_status" : info.status,
        @"refused" : info.refused,
        @"effective" : info.effective,
        @"parallelization_limit" : info.parallelLimit ?: [NSNull null],
        @"parallel_min_frames" : info.parallelMinFrames ?: [NSNull null],
    };
    const uint64_t expected = r.handedFrames.load();
    if (r.durationS > 0) {
        j[@"duration_s"] = @(r.durationS);
        j[@"duration_exhausted"] = @(expected == uint64_t(r.N) * r.loopsTimed);  // ran out of loops before the deadline
    }
    if (a.has("--start-at")) j[@"start_late_ms"] = @(r3(startLateMs));
    j[@"frames_timed"] = @(frames);
    j[@"frames_expected"] = @(expected);
    j[@"wall_s"] = @(r3(wallMs / 1e3));
    j[@"fps"] = @(r3(wallMs > 0 ? frames * 1e3 / wallMs : 0));
    j[@"per_session_fps"] = perFps;
    j[@"per_session_frames"] = perFrames;
    j[@"process_cpu_ms"] = @(r3(cpu1 - cpu0));
    j[@"cpu_ms_per_frame"] = @(r3(frames ? (cpu1 - cpu0) / frames : 0));
    j[@"svc"] = @{
        @"name" : @"VTEncoderXPCService",
        @"pids" : @(svcPids.size()),
        @"cpu_ms" : @(r3(svcMs)),
        @"cpu_ms_ours" : @(r3(svcOursMs)),
        @"cpu_ms_per_frame" : @(r3(frames ? svcMs / frames : 0)),
    };
    j[@"other_cpu_top"] = otherTop;
    j[@"bytes"] = @(bytes);
    j[@"bytes_per_frame"] = @(r3(frames ? double(bytes) / frames : 0));
    j[@"bitrate_mbps"] = @(r3(frames ? double(bytes) * 8 * r.fps / frames / 1e6 : 0));
    j[@"warmup_s"] = @(r3(warmMs / 1e3));
    j[@"session_create_ms"] = r.fresh ? @{@"count" : @(creates), @"mean" : @(r3(creates ? createSum / creates : 0)), @"max" : @(r3(createMax))}
                                      : @{@"count" : @(r.sessions), @"max" : @(r3(reuseCreateMs)), @"outside_timing" : @YES};
    j[@"flushes"] = @(r.flushes.load());
    j[@"errors"] = @(r.errors.load() + r.encodeFailures.load());
    j[@"dropped"] = @(r.dropped.load());
    j[@"chunk_order_violations"] = @(r.chunkViolations.load());
    j[@"chunks_not_starting_on_key"] = @(firstNotKey);
    j[@"chunks_incomplete"] = @(incomplete);
    bool poolProblem = false;
    j[@"max_outstanding"] = @(r.maxOutstanding.load());
    j[@"emitted_out_of_order"] = @(r.emittedOutOfOrder.load());  // output (decode) order against submission order
    j[@"encode_call_ms"] = @{@"max" : @(r3(r.encodeCallMaxMs)), @"total" : @(r3(r.encodeCallSumMs))};
    if (r.pool) {
        uint64_t notReleased = 0, outOfOrder = 0, beforeOutput = 0, n = 0, objBeforeOutput = 0;
        double maxAfter = 0, sumAfter = 0;
        for (auto& sl : slots) {
            double runMax = 0;
            for (uint64_t q : sl->order) {
                const double rel = r.releaseMs[q], em = r.emitMs[q];
                if (r.objReleaseMs[q] > 0 && em > 0 && r.objReleaseMs[q] < em) objBeforeOutput++;
                if (rel == 0) {
                    notReleased++;
                    continue;
                }
                if (rel < runMax) outOfOrder++;  // let go of before a surface submitted earlier on this thread
                runMax = std::max(runMax, rel);
                if (em > 0) {
                    if (rel < em) beforeOutput++;
                    maxAfter = std::max(maxAfter, rel - em);
                    sumAfter += rel - em;
                    n++;
                }
            }
        }
        const size_t surfacesUsed = r.surfaceIds.size();
        j[@"surfaces"] = @{
            @"mode" : @"pool",
            @"shuffle" : @(r.shuffle),
            @"pool_surfaces" : @(surfacesUsed),
            @"surface_alloc_bytes" : @(r.surfaceAlloc),
            @"pool_mb" : @(r3(double(surfacesUsed) * r.surfaceAlloc / 1e6)),
            @"max_in_flight" : @(r.maxInFlight.load()),  // submitted and not yet let go of
            @"submitted" : @(r.submittedAll.load()),
            @"released" : @(r.releasedAll.load()),
            @"not_released" : @(notReleased),
            @"released_out_of_order" : @(outOfOrder),
            @"released_before_output" : @(beforeOutput),
            @"released_on_take" : @(r.releasedOnTake.load()),  // release seen only when the pool handed the surface out again
            @"buffer_object_released_before_output" : @(objBeforeOutput),  // the CVPixelBuffer object, not its surface
            @"release_after_output_ms" : @{@"mean" : @(r3(n ? sumAfter / n : 0)), @"max" : @(r3(maxAfter))},
        };
        poolProblem = notReleased > 0;
    }
    if (r.write != "none") {
        j[@"written_bytes"] = @(r.writtenBytes.load());
        j[@"write_errors"] = @(r.writeErrors.load());
        if (r.write == "all" && lastWritten > 0) {
            const double wspan = std::max(lastWritten, t1) - t0;
            j[@"fps_written"] = @(r3(frames * 1e3 / wspan));
            j[@"write_lag_ms"] = @(r3(std::max(0.0, lastWritten - t1)));
        }
    }
    if (!r.firstError.empty()) j[@"error"] = @(r.firstError.c_str());
    bool ok = !poolProblem && r.firstError.empty() && frames == expected && incomplete == 0 && r.chunkViolations == 0 && firstNotKey == 0 && r.writeErrors == 0 &&
              r.dropped == 0;

    // Manifest of the first loop's chunks, for concat.sh.
    if (r.write != "none") {
        FILE* m = fopen((r.outDir + "/chunks.txt").c_str(), "w");
        if (!m) die("cannot write %s/chunks.txt", homeless(r.outDir).c_str());
        for (uint32_t c = 0; c < r.chunks; ++c) fprintf(m, "%s\n", r.chunk(0, c).path.substr(r.outDir.size() + 1).c_str());
        fclose(m);
        FILE* e = fopen((r.outDir + "/manifest.env").c_str(), "w");
        if (!e) die("cannot write %s/manifest.env", homeless(r.outDir).c_str());
        fprintf(e, "CODEC=%s\nCONTAINER=%s\nFPS=%g\nFRAMES=%u\nSIZE=%ux%u\n", r.codec->name, r.annexb ? "annexb" : "mov", r.fps, r.N, r.W, r.H);
        fclose(e);
    }

    // Verification of the first loop's output.
    if (a.has("--verify")) {
        VerifyStats vs;
        const std::string ffmpeg = a.get("--ffmpeg", "ffmpeg");
        const double minPsnr = a.num("--min-psnr", 30);
        FILE* rows = fopen((r.outDir + "/verify-frames.tsv").c_str(), "w");
        if (rows) fprintf(rows, "what\tframe\tpsnr_y\tpsnr_u\tpsnr_v\tmisordered\n");
        const char* demux = r.annexb ? (r.codec->type == kCMVideoCodecType_HEVC ? "hevc" : "h264") : nullptr;
        for (uint32_t c = 0; c < r.chunks; ++c) {
            ChunkOut& o = r.chunk(0, c);
            decodeCompare(ffmpeg, o.path, demux, src, o.first, o.count, minPsnr, "chunk" + std::to_string(c), vs, rows);
        }
        const uint32_t chunkFrames = vs.decoded;
        const std::string concat = a.get("--concat", exeDir() + "/../concat.sh");
        const std::string joined = r.outDir + "/joined." + (r.annexb ? "mp4" : "mov");
        const std::string cmd = shq(concat) + " " + shq(r.outDir) + " " + shq(joined) + " >&2";
        const int crc = system(cmd.c_str());
        if (crc != 0) vs.problems.push_back("concat.sh failed (" + std::to_string(crc) + ")");
        VerifyStats js;
        decodeCompare(ffmpeg, joined, nullptr, src, 0, r.N, minPsnr, "joined", js, rows);
        if (rows) fclose(rows);
        for (auto& p : js.problems) vs.problems.push_back(p);
        const bool pass = vs.problems.empty() && vs.decoded == r.N && js.decoded == r.N;
        j[@"verify"] = @{
            @"pass" : @(pass),
            @"chunk_frames_decoded" : @(chunkFrames),
            @"joined_frames_decoded" : @(js.decoded),
            @"misordered" : @(vs.misordered + js.misordered),
            @"low_psnr" : @(vs.lowPsnr + js.lowPsnr),
            @"psnr_min" : @{@"y" : @(r3(vs.minY)), @"u" : @(r3(vs.minU)), @"v" : @(r3(vs.minV))},
            @"psnr_mean" : @{@"y" : @(r3(vs.decoded ? vs.sumY / vs.decoded : 0)), @"u" : @(r3(vs.decoded ? vs.sumU / vs.decoded : 0)),
                             @"v" : @(r3(vs.decoded ? vs.sumV / vs.decoded : 0))},
            @"problems" : [&] {
                NSMutableArray* p = [NSMutableArray array];
                for (auto& s : vs.problems) [p addObject:@(homeless(s).c_str())];
                return p;
            }(),
            @"test_swap" : @(r.testSwap),
        };
        if (!pass) ok = false;
    }
    if (r.write == "all" && !a.has("--keep"))
        for (uint32_t l = 0; l < 2 * wslots; ++l) {
            for (uint32_t c = 0; c < r.chunks; ++c) unlink(r.chunk(std::min(r.warmup + l, r.loopsTotal() - 1), c).path.c_str());
            rmdir((r.outDir + "/loop" + std::to_string(l)).c_str());
        }
    j[@"ok"] = @(ok);

    std::string line = toJsonLine(j);
    if (a.has("--json")) appendLine(a.get("--json"), line);
    printf("%s\n", line.c_str());
    fprintf(stderr, "vtceil: %s %ux%u %s x%u chunk %u (%s): %.1f fps, %.2f ms CPU/frame, svc %.2f ms/frame, %.1f Mbit/s%s\n", r.codec->name, r.W, r.H,
            fourccStr(input).c_str(), r.sessions, r.K, mode.c_str(), wallMs > 0 ? frames * 1e3 / wallMs : 0, frames ? (cpu1 - cpu0) / frames : 0,
            frames ? svcMs / frames : 0, frames ? double(bytes) * 8 * r.fps / frames / 1e6 : 0, ok ? "" : "  [NOT OK]");
    for (CVPixelBufferRef pb : r.frames) CVPixelBufferRelease(pb);
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        setvbuf(stdout, nullptr, _IOLBF, 0);
        Args a = parseArgs(argc, argv);
        if (a.cmd == "probe") return cmdProbe(a);
        if (a.cmd == "run") return cmdRun(a);
        die("unknown command %s (probe|run)", a.cmd.c_str());
    }
}
