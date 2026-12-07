// Zero-copy encode spike (enc-mac): VideoToolbox HEVC session on the hardware encoder.
// Written against the macOS 27 SDK headers (VideoToolbox/VTCompressionSession.h, VTCompressionProperties.h,
// CoreVideo/CVPixelBuffer.h, CVPixelBufferPool.h).
#import <Foundation/Foundation.h>

#include "vt_encoder.h"

#include <chrono>
#include <cstdio>

namespace enc {

double nowMs() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

OSType pixelFormatOf(SurfaceKind k, bool compressed) {
    switch (k) {
        case SurfaceKind::BGRA8: return compressed ? kCVPixelFormatType_Lossless_32BGRA : kCVPixelFormatType_32BGRA;
        case SurfaceKind::YUV420_8: return compressed ? kCVPixelFormatType_Lossless_420YpCbCr8BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        case SurfaceKind::RGBA16F: return kCVPixelFormatType_64RGBAHalf;
        default: return compressed ? kCVPixelFormatType_Lossless_420YpCbCr10PackedBiPlanarVideoRange : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange;
    }
}
const char* surfaceName(SurfaceKind k, bool compressed) {
    if (compressed) return k == SurfaceKind::BGRA8 ? "&BGA" : k == SurfaceKind::YUV420_8 ? "&8v0" : "&xv0";
    return k == SurfaceKind::BGRA8 ? "BGRA" : k == SurfaceKind::YUV420_8 ? "420v" : k == SurfaceKind::RGBA16F ? "RGhA" : "x420";
}

static std::string describeCF(CFTypeRef v) {
    if (!v) return "(null)";
    NSString* s = [(__bridge id)v description];
    std::string out = s.UTF8String;
    for (char& c : out) if (c == '\n') c = ' ';
    std::string squeezed;
    for (char c : out) if (!(c == ' ' && !squeezed.empty() && squeezed.back() == ' ')) squeezed += c;
    return squeezed;
}

static NSDictionary* surfaceAttributes(const EncoderConfig& c) {
    return @{
        (id)kCVPixelBufferPixelFormatTypeKey: @(pixelFormatOf(c.input, c.compressed)),
        (id)kCVPixelBufferWidthKey: @(c.width),
        (id)kCVPixelBufferHeightKey: @(c.height),
        (id)kCVPixelBufferIOSurfacePropertiesKey: @{},
        (id)kCVPixelBufferMetalCompatibilityKey: @YES,
    };
}

Encoder::Encoder(const EncoderConfig& cfg) : cfg_(cfg) {
    NSDictionary* spec = @{(id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder: @YES};
    OSStatus st = VTCompressionSessionCreate(kCFAllocatorDefault, int32_t(cfg.width), int32_t(cfg.height), kCMVideoCodecType_HEVC, (__bridge CFDictionaryRef)spec,
                                             (__bridge CFDictionaryRef)surfaceAttributes(cfg), kCFAllocatorDefault, &Encoder::outputCallback, this, &session_);
    if (st != noErr || !session_) {
        fprintf(stderr, "[vt] VTCompressionSessionCreate failed: %d\n", int(st));
        session_ = nullptr;
        return;
    }
    auto set = [&](CFStringRef key, CFTypeRef value, const char* name) {
        OSStatus s = VTSessionSetProperty(session_, key, value);
        if (s != noErr) fprintf(stderr, "[vt] setting %s failed: %d\n", name, int(s));
        return s == noErr;
    };
    set(kVTCompressionPropertyKey_RealTime, kCFBooleanFalse, "RealTime");
    set(kVTCompressionPropertyKey_ProfileLevel, cfg.tenBit ? kVTProfileLevel_HEVC_Main10_AutoLevel : kVTProfileLevel_HEVC_Main_AutoLevel, "ProfileLevel");
    set(kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFTypeRef)@60, "ExpectedFrameRate");
    set(kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFTypeRef)@120, "MaxKeyFrameInterval");
    set(kVTCompressionPropertyKey_ColorPrimaries, kCVImageBufferColorPrimaries_ITU_R_709_2, "ColorPrimaries");
    set(kVTCompressionPropertyKey_TransferFunction, kCVImageBufferTransferFunction_ITU_R_709_2, "TransferFunction");
    set(kVTCompressionPropertyKey_YCbCrMatrix, kCVImageBufferYCbCrMatrix_ITU_R_709_2, "YCbCrMatrix");
    if (cfg.quality > 0) set(kVTCompressionPropertyKey_Quality, (__bridge CFTypeRef)@(cfg.quality), "Quality");
    if (cfg.bitrateMbps > 0) set(kVTCompressionPropertyKey_AverageBitRate, (__bridge CFTypeRef)@(int64_t(cfg.bitrateMbps * 1e6)), "AverageBitRate");
    VTCompressionSessionPrepareToEncodeFrames(session_);

    CFTypeRef v = nullptr;
    if (VTSessionCopyProperty(session_, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, kCFAllocatorDefault, &v) == noErr && v) {
        usingHardware = CFBooleanGetValue((CFBooleanRef)v);
        CFRelease(v);
    }
    auto copyStr = [&](CFStringRef key) {
        CFTypeRef x = nullptr;
        std::string s = "(unsupported)";
        if (VTSessionCopyProperty(session_, key, kCFAllocatorDefault, &x) == noErr && x) { s = describeCF(x); CFRelease(x); }
        return s;
    };
    encoderId = copyStr(kVTCompressionPropertyKey_EncoderID);
    encoderPixelAttrs = copyStr(kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes);
    allowReordering = copyStr(kVTCompressionPropertyKey_AllowFrameReordering);
    profile = copyStr(kVTCompressionPropertyKey_ProfileLevel);
    if (cfg.ownPool) {
        NSDictionary* poolAttrs = @{(id)kCVPixelBufferPoolMinimumBufferCountKey: @4};
        CVPixelBufferPoolCreate(kCFAllocatorDefault, (__bridge CFDictionaryRef)poolAttrs, (__bridge CFDictionaryRef)surfaceAttributes(cfg), &ownPool_);
    }
    CVPixelBufferPoolRef pool = ownPool_ ? ownPool_ : VTCompressionSessionGetPixelBufferPool(session_);
    this->poolAttrs = pool ? describeCF(CVPixelBufferPoolGetPixelBufferAttributes(pool)) : "(no pool)";
}

Encoder::~Encoder() {
    if (session_) {
        VTCompressionSessionInvalidate(session_);
        CFRelease(session_);
    }
    if (ownPool_) CVPixelBufferPoolRelease(ownPool_);
}

std::string Encoder::describe() const {
    char b[256];
    snprintf(b, sizeof b, "hevc %s %ux%u input=%s hardware=%d", cfg_.tenBit ? "main10" : "main", cfg_.width, cfg_.height, surfaceName(cfg_.input, cfg_.compressed), int(usingHardware));
    return b;
}

CVPixelBufferRef Encoder::acquire() {
    CVPixelBufferPoolRef pool = ownPool_ ? ownPool_ : VTCompressionSessionGetPixelBufferPool(session_);
    CVPixelBufferRef pb = nullptr;
    CVReturn r = CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, &pb);
    if (r != kCVReturnSuccess) {
        fprintf(stderr, "[vt] pool allocation failed: %d\n", int(r));
        return nullptr;
    }
    // The colour of what the GPU writes: BT.709 primaries and matrix (the transfer tag is C4's to decide).
    CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    return pb;
}

bool Encoder::encode(CVPixelBufferRef pb, uint32_t frame, double now) {
    if (frame < records.size()) records[frame].handoffMs = now - nowOrigin;
    VTEncodeInfoFlags flags = 0;
    OSStatus st = VTCompressionSessionEncodeFrame(session_, pb, CMTimeMake(frame, 60), CMTimeMake(1, 60), nullptr, (void*)(uintptr_t)frame, &flags);
    if (st != noErr) {
        fprintf(stderr, "[vt] EncodeFrame %u failed: %d\n", frame, int(st));
        errors++;
        return false;
    }
    return true;
}

void Encoder::finish() { VTCompressionSessionCompleteFrames(session_, kCMTimeInvalid); }

void Encoder::outputCallback(void* refcon, void* frameRefcon, OSStatus status, VTEncodeInfoFlags, CMSampleBufferRef sb) {
    static_cast<Encoder*>(refcon)->onOutput(uint32_t(uintptr_t(frameRefcon)), status, sb);
}

void Encoder::onOutput(uint32_t frame, OSStatus status, CMSampleBufferRef sb) {
    const double t = nowMs() - nowOrigin;
    if (status != noErr || !sb) {
        fprintf(stderr, "[vt] frame %u: encoder error %d\n", frame, int(status));
        errors++;
        return;
    }
    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
    size_t len = 0;
    char* data = nullptr;
    size_t total = CMBlockBufferGetDataLength(bb);
    if (frame < records.size()) {
        records[frame].outputMs = t;
        records[frame].bytes = uint32_t(total);
    }
    bytesOut += total;
    if (cfg_.keepStream) {
        std::lock_guard<std::mutex> lock(streamMutex_);
        static const uint8_t startCode[4] = {0, 0, 0, 1};
        // Key frames carry the parameter sets in the format description, not in the samples.
        CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, false);
        bool key = true;
        if (att && CFArrayGetCount(att) > 0) {
            CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(att, 0);
            key = !CFDictionaryContainsKey(d, kCMSampleAttachmentKey_NotSync);
        }
        if (key) {
            CMFormatDescriptionRef fd = CMSampleBufferGetFormatDescription(sb);
            size_t count = 0;
            CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, 0, nullptr, nullptr, &count, nullptr);
            for (size_t i = 0; i < count; ++i) {
                const uint8_t* ps = nullptr;
                size_t psLen = 0;
                CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, i, &ps, &psLen, nullptr, nullptr);
                stream.insert(stream.end(), startCode, startCode + 4);
                stream.insert(stream.end(), ps, ps + psLen);
            }
        }
        // Samples are 4-byte length-prefixed NAL units; Annex B wants start codes.
        std::vector<uint8_t> buf(total);
        CMBlockBufferCopyDataBytes(bb, 0, total, buf.data());
        size_t off = 0;
        while (off + 4 <= total) {
            uint32_t n = (uint32_t(buf[off]) << 24) | (uint32_t(buf[off + 1]) << 16) | (uint32_t(buf[off + 2]) << 8) | buf[off + 3];
            off += 4;
            if (off + n > total) break;
            stream.insert(stream.end(), startCode, startCode + 4);
            stream.insert(stream.end(), buf.begin() + long(off), buf.begin() + long(off + n));
            off += n;
        }
    }
    (void)len;
    (void)data;
    framesOut++;
}

} // namespace enc
