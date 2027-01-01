// The frame loop's VideoToolbox sink (loop_encoder.h). The session's settings are vt_sink.mm's (the present path's).
//
// The ring's IOSurfaces come once from the pool of a session of these settings, which makes them as the encoder reads them
// with no copy of its own, and are then the encoder's for its life: a ring index is one IOSurface and one Surface
// throughout, and that pool, gone with its session, hands out none of them again. A picture is a CVPixelBuffer made around its IOSurface for the one
// call that queues it; VideoToolbox keeps what it needs. What says that it has let go is the IOSurface's use count
// (IOSurfaceIsInUse, "the only call that should be used for that purpose", IOSurfaceRef.h; what a CVPixelBufferPool
// recycles by): without reordering it falls in submission order, just before the picture's output comes
// (docs/doperpowers/ledgers/2026-12-10-archrev-encode-ceiling-findings.md, 7). So a surface goes back once its last
// picture is out and nobody uses it.
//
// VideoToolbox calls the output callback on a thread of its own, which only queues the sample. The collecting thread
// does the rest, as NVENC's does.
//
// The caller's thread opens one session, for its pool, and makes the ring. The first picture, which shows the parameter
// sets, is encoded on a thread of the encoder's, and each stream's session is opened on its collecting thread, both
// beside the job's first frames: at 4K on an M2 Pro a picture takes about 30 ms and a session 9.
#import <Foundation/Foundation.h>

#include "loop_parts.h"
#include "loop_x264.h"
#include "mux.h"
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/import.h"
#include "palladion/media/hevc_messages.h"
#include "palladion/media/hevc_repeats.h"
#include "palladion/media/loop_encoder.h"
#include "palladion/media/loop_encoder_testing.h"

#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <VideoToolbox/VideoToolbox.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <cstdio>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <sys/sysctl.h>
#include <time.h>

namespace palladion::media {

namespace {

using Clock = std::chrono::steady_clock;
uint64_t since(Clock::time_point t) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count());
}

uint64_t threadCpu() {
    timespec t{};
    ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
}

// How long the encoder may keep a surface whose picture is out, and how long drain() waits for one to come back: past
// it the session has stopped.
constexpr auto kReleaseBound = std::chrono::seconds(10);

// The most pictures from one the encoder keeps to the next it makes, just under what the writer can number (2^15).
constexpr uint32_t kReach = 32000;

// The most pictures of one surface queued at once where every frame of a run is encoded: more than the encoder holds
// before it gives one out: an M2 Pro's had 9 at most, and gave them out one by one with a single one queued. It is told no
// limit of its own to hold to: the hardware encoders refuse one (kVTCompressionPropertyKey_MaxFrameDelayCount,
// docs/doperpowers/ledgers/2026-12-05-p1-c1-k7-report.md). So one that holds more is given a moment and then flushed,
// which the M2 Pro's has never needed.
constexpr size_t kMostQueued = 16;
constexpr auto kGivesOneOut = std::chrono::milliseconds(250);
// How long the collecting thread may take no picture off a full queue once all of them are out: the muxer has stopped.
constexpr auto kCollectBound = std::chrono::seconds(60);

constexpr const char* kNoOpening = "a picture that begins a stream, a part or a key interval is no key picture with its "
                                    "parameter sets";

std::atomic<testing::LoopOpening> failing{testing::LoopOpening::None};  // testing::failNextLoopOpening
// Whether this opening is the one a test makes fail: late, so that the first commit waits for it.
bool madeToFail(testing::LoopOpening o) {
    if (!failing.compare_exchange_strong(o, testing::LoopOpening::None)) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return true;
}

// At one Quality a stream of 10 bits is about twice as large as one of 8, for 10 dB more. One tenth lower it is a little
// smaller than the 8-bit one and still nearer to its frames, in luma and in chroma, on each of the shots tried
// (docs/doperpowers/plans/2026-12-24-c12-n4-encoder-quality.md). PQ, with fewer codes for the same colours, keeps its Quality.
double qualityOf(const LoopEncoderOptions& o) {
    const bool finer = o.format.bits == 10 && o.format.output != ir::OutputTransform::Pq;
    return finer ? std::max(0.0, o.quality - 0.1) : o.quality;
}
uint32_t keyInterval(const LoopEncoderOptions& o) {
    return o.keyframeInterval ? o.keyframeInterval : std::max(1u, 2 * o.format.rate.num / o.format.rate.den);
}

std::string failed(const char* what, OSStatus s) { return std::string(what) + " failed: " + std::to_string(int(s)); }

// A Core Foundation reference this object owns.
template <class T>
class Cf {
public:
    Cf() = default;
    explicit Cf(T owned) : ref_(owned) {}
    Cf(Cf&& o) noexcept : ref_(std::exchange(o.ref_, nullptr)) {}
    Cf& operator=(Cf&& o) noexcept {
        std::swap(ref_, o.ref_);
        return *this;
    }
    ~Cf() {
        if (ref_) CFRelease(ref_);
    }
    T get() const { return ref_; }
    T* out() { return &ref_; }  // for a call that gives a reference; only while empty

private:
    T ref_ = nullptr;
};

// A note VideoToolbox puts before each key picture (SEI, unregistered user data under this UUID): among others a number
// the system counts up with each session. Nothing decodes by it, and without it the same pictures give the same bytes.
bool sessionsNote(const uint8_t* nal, size_t bytes) {
    static constexpr uint8_t kUuid[16] = {0x47, 0x56, 0x4a, 0xdc, 0x5c, 0x4c, 0x43, 0x3f,
                                          0x94, 0xef, 0xc5, 0x11, 0x3c, 0xd1, 0x43, 0xa8};
    constexpr int kPrefixSei = 39, kUserDataUnregistered = 5;
    if (bytes < 4 + sizeof kUuid || (nal[0] >> 1 & 0x3f) != kPrefixSei || nal[2] != kUserDataUnregistered) return false;
    // The one message of its NAL unit, or the unit stays: its size, two bytes of header, the trailing bits, and the bytes
    // that keep a start code out of it.
    size_t payload = 2, zeros = 0;
    for (size_t i = 2; i < bytes; ++i) {
        const bool prevents = zeros >= 2 && nal[i] == 3;
        payload += !prevents;
        zeros = nal[i] || prevents ? 0 : zeros + 1;
    }
    return payload == size_t(nal[3]) + 5 && std::equal(std::begin(kUuid), std::end(kUuid), nal + 4);
}

// `data`, NAL units with their lengths before them, less the sessions' notes. As it is where it is no such list.
void dropNotes(std::vector<uint8_t>& data, int lengthSize) {
    size_t at = 0, kept = 0;
    std::vector<uint8_t> out;
    out.reserve(data.size());
    while (at < data.size()) {
        size_t n = 0;
        if (data.size() - at < size_t(lengthSize)) return;
        for (int i = 0; i < lengthSize; ++i) n = n << 8 | data[at + size_t(i)];
        const size_t unit = at + size_t(lengthSize);
        if (n > data.size() - unit) return;
        if (!sessionsNote(data.data() + unit, n)) out.insert(out.end(), data.begin() + long(at), data.begin() + long(unit + n)), ++kept;
        at = unit + n;
    }
    if (kept) data = std::move(out);
}

// An encoded picture in Annex B, the parameter sets before a key frame. Empty, or why there is none. `opens`: a stream
// can begin with it, a key picture with the video, sequence and picture parameter sets before it.
std::string annexB(CMSampleBufferRef sample, std::vector<uint8_t>& out, bool& opens) {
    out.clear();
    opens = false;
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sample, false);
    bool key = true;
    if (attachments && CFArrayGetCount(attachments) > 0)
        key = CFDictionaryGetValue(static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(attachments, 0)),
                                   kCMSampleAttachmentKey_NotSync) != kCFBooleanTrue;
    CMFormatDescriptionRef format = CMSampleBufferGetFormatDescription(sample);
    int lengthSize = 4;
    size_t sets = 0;
    if (!format || CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(format, 0, nullptr, nullptr, &sets, &lengthSize) != noErr)
        return "the encoder's output has no HEVC parameter sets";
    bool have[3] = {};  // NAL unit types 32 to 34
    for (size_t i = 0; key && i < sets; ++i) {
        const uint8_t* p = nullptr;
        size_t n = 0;
        if (OSStatus s = CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(format, i, &p, &n, nullptr, nullptr); s != noErr)
            return failed("CMVideoFormatDescriptionGetHEVCParameterSetAtIndex", s);
        if (const int type = n ? p[0] >> 1 & 0x3f : 0; type >= 32 && type <= 34) have[type - 32] = true;
        appendNal(out, p, n);
    }
    opens = key && have[0] && have[1] && have[2];
    CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);
    if (!block) return "the encoder's output has no data";
    std::vector<uint8_t> data(CMBlockBufferGetDataLength(block));
    if (OSStatus s = CMBlockBufferCopyDataBytes(block, 0, data.size(), data.data()); s != noErr)
        return failed("CMBlockBufferCopyDataBytes", s);
    dropNotes(data, lengthSize);
    if (!appendAnnexB(out, data.data(), data.size(), lengthSize))
        return "the encoder's sample data is not length-prefixed NAL units";
    return {};
}

// How a buffer's memory is laid out, for people and to compare.
std::string layoutOf(CVPixelBufferRef b) {
    const OSType f = CVPixelBufferGetPixelFormatType(b);
    std::string s = std::to_string(f) + " " + std::to_string(CVPixelBufferGetWidth(b)) + "x" +
                    std::to_string(CVPixelBufferGetHeight(b));
    IOSurfaceRef io = CVPixelBufferGetIOSurface(b);
    for (size_t p = 0; p < CVPixelBufferGetPlaneCount(b); ++p) {
        s += ", " + std::to_string(CVPixelBufferGetWidthOfPlane(b, p)) + "x" +
             std::to_string(CVPixelBufferGetHeightOfPlane(b, p)) + " rows of " +
             std::to_string(CVPixelBufferGetBytesPerRowOfPlane(b, p));
        if (io)
            s += " at " + std::to_string(static_cast<const char*>(IOSurfaceGetBaseAddressOfPlane(io, p)) -
                                         static_cast<const char*>(IOSurfaceGetBaseAddress(io)));
    }
    return s;
}

struct Slot {
    Cf<IOSurfaceRef> memory;
    std::shared_ptr<gpu::Surface> surface;
    // Waits until nobody uses the memory, VideoToolbox's service included: nearly always at once. False past the bound.
    bool unused(Clock::duration bound = kReleaseBound) const {
        for (const auto t = Clock::now(); IOSurfaceIsInUse(memory.get());) {
            if (Clock::now() - t >= bound) return false;
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
        return true;
    }
};

// One picture's output, as VideoToolbox gave it.
struct Coded {
    uint64_t picture = 0;  // its place in the stream's order of submission
    OSStatus status = noErr;
    VTEncodeInfoFlags flags = 0;
    Cf<CMSampleBufferRef> sample;
};
using Deliver = std::function<void(Coded)>;  // on VideoToolbox's thread: short

// One stream's compression session. Its end drops what it still holds: no callback comes after it.
class Session {
public:
    ~Session() { close(); }
    void close() {
        if (session_) VTCompressionSessionInvalidate(session_), CFRelease(session_);
        session_ = nullptr;
    }
    // Drops what the session still holds: no output comes after it, and every other call of it fails.
    void invalidate() { VTCompressionSessionInvalidate(session_); }

    std::string open(const LoopEncoderOptions& o, uint32_t interval, Deliver deliver) {
        deliver_ = std::move(deliver);
        format_ = o.format;
        const VideoFormat& f = format_;
        const bool ten = f.bits == 10;
        NSDictionary* spec = @{(id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder : @YES};
        NSDictionary* surfaces = @{
            (id)kCVPixelBufferPixelFormatTypeKey : @(ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange
                                                               : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
            (id)kCVPixelBufferWidthKey : @(f.width),
            (id)kCVPixelBufferHeightKey : @(f.height),
            (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
            (id)kCVPixelBufferMetalCompatibilityKey : @YES,
        };
        OSStatus s = VTCompressionSessionCreate(kCFAllocatorDefault, int32_t(f.width), int32_t(f.height),
                                                kCMVideoCodecType_HEVC, (__bridge CFDictionaryRef)spec,
                                                (__bridge CFDictionaryRef)surfaces, kCFAllocatorDefault, &Session::output,
                                                this, &session_);
        if (s != noErr || !session_) {
            session_ = nullptr;
            return failed("VTCompressionSessionCreate (HEVC, hardware)", s);
        }
        const ColourTags tags = videoTags(f);
        primaries_ = CVColorPrimariesGetStringForIntegerCodePoint(tags.primaries);
        transfer_ = CVTransferFunctionGetStringForIntegerCodePoint(tags.transfer);
        matrix_ = CVYCbCrMatrixGetStringForIntegerCodePoint(tags.matrix);
        if (!primaries_ || !transfer_ || !matrix_) return "CoreVideo names no tag for one of the video's code points";
        // vt_sink.mm's, with its reasons and measurements (B18): speed priority on, real-time off, no reordering.
        const std::pair<CFStringRef, CFTypeRef> properties[] = {
            {kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality, kCFBooleanTrue},
            {kVTCompressionPropertyKey_RealTime, kCFBooleanFalse},
            {kVTCompressionPropertyKey_ProfileLevel, ten ? kVTProfileLevel_HEVC_Main10_AutoLevel : kVTProfileLevel_HEVC_Main_AutoLevel},
            {kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse},
            {kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFTypeRef) @(double(f.rate.num) / f.rate.den)},
            {kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFTypeRef) @(interval)},
            {kVTCompressionPropertyKey_Quality, (__bridge CFTypeRef) @(qualityOf(o))},
            {kVTCompressionPropertyKey_ColorPrimaries, primaries_},
            {kVTCompressionPropertyKey_TransferFunction, transfer_},
            {kVTCompressionPropertyKey_YCbCrMatrix, matrix_},
        };
        for (const auto& [key, value] : properties)
            if (OSStatus e = VTSessionSetProperty(session_, key, value); e != noErr)
                return failed([(__bridge NSString*)key UTF8String], e);
        // The stream's own messages are hevc_messages.h's, so the encoder adds none.
        if (f.output == ir::OutputTransform::Pq)
            if (OSStatus e = VTSessionSetProperty(session_, kVTCompressionPropertyKey_HDRMetadataInsertionMode,
                                                  kVTHDRMetadataInsertionMode_None);
                e != noErr)
                return failed("kVTCompressionPropertyKey_HDRMetadataInsertionMode", e);
        if (OSStatus e = VTCompressionSessionPrepareToEncodeFrames(session_); e != noErr)
            return failed("VTCompressionSessionPrepareToEncodeFrames", e);
        // Read back, so that a session that silently drops either never encodes a master.
        for (CFStringRef key : {kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality,
                                kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder}) {
            Cf<CFTypeRef> v;
            const OSStatus e = VTSessionCopyProperty(session_, key, kCFAllocatorDefault, v.out());
            if (e != noErr || !v.get() || !CFEqual(v.get(), kCFBooleanTrue))
                return std::string([(__bridge NSString*)key UTF8String]) + " did not read back as true (" +
                       std::to_string(int(e)) + ")";
        }
        // A session whose encoder reads other buffers than its own pool makes copies each picture into them first.
        Cf<CFTypeRef> shared;
        if (OSStatus e = VTSessionCopyProperty(session_, kVTCompressionPropertyKey_PixelBufferPoolIsShared,
                                               kCFAllocatorDefault, shared.out());
            e != noErr)
            return failed("kVTCompressionPropertyKey_PixelBufferPoolIsShared", e);
        if (shared.get() != kCFBooleanTrue)
            return "the encoder reads other buffers than this session's pool makes, so it would copy every picture "
                   "(kVTCompressionPropertyKey_PixelBufferPoolIsShared)";
        Cf<CFTypeRef> wants;
        if (OSStatus e = VTSessionCopyProperty(session_, kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes,
                                               kCFAllocatorDefault, wants.out());
            e != noErr || !wants.get() || CFGetTypeID(wants.get()) != CFDictionaryGetTypeID())
            return failed("kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes", e);
        wants_ = std::move(wants);
        return buffer(own_);
    }

    // Empty where the encoder reads this memory, as encode() hands it over, with no copy of its own: it is laid out as
    // the session's own buffers are, and has what the encoder asks of a buffer. Else why not.
    std::string reads(IOSurfaceRef memory) const {
        Cf<CVPixelBufferRef> b;
        if (CVReturn r = CVPixelBufferCreateWithIOSurface(kCFAllocatorDefault, memory, nullptr, b.out());
            r != kCVReturnSuccess)
            return failed("CVPixelBufferCreateWithIOSurface", r);
        const std::string has = layoutOf(b.get()), wants = layoutOf(own_.get());
        if (has != wants) return "a surface of the ring is laid out as " + has + ", and this session's own as " + wants;
        if (!CVPixelBufferIsCompatibleWithAttributes(b.get(), static_cast<CFDictionaryRef>(wants_.get())))
            return "a surface of the ring is not what this session's encoder asks for "
                   "(kVTCompressionPropertyKey_VideoEncoderPixelBufferAttributes)";
        return {};
    }

    // A buffer of the session's own pool. Its IOSurface is in use while it lives.
    std::string buffer(Cf<CVPixelBufferRef>& out) const {
        CVPixelBufferPoolRef pool = VTCompressionSessionGetPixelBufferPool(session_);
        if (!pool) return "the encoder's session has no pixel-buffer pool";
        const CVReturn r = CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool, out.out());
        return r == kCVReturnSuccess ? std::string() : failed("CVPixelBufferPoolCreatePixelBuffer", r);
    }

    // Queues the memory's contents as picture `picture`, shown from frame `first`. Empty, or why it was refused: then no
    // output of it comes. It can block while the encoder holds all it takes.
    std::string encode(IOSurfaceRef memory, uint64_t picture, uint64_t first, bool key) {
        Cf<CVPixelBufferRef> buffer;
        if (CVReturn r = CVPixelBufferCreateWithIOSurface(kCFAllocatorDefault, memory, nullptr, buffer.out());
            r != kCVReturnSuccess)
            return failed("CVPixelBufferCreateWithIOSurface", r);
        const uint8_t place = videoTags(format_).chromaLocation;
        const CFStringRef sits = place == 0   ? kCVImageBufferChromaLocation_Left
                                 : place == 2 ? kCVImageBufferChromaLocation_TopLeft
                                              : kCVImageBufferChromaLocation_Center;
        const std::pair<CFStringRef, CFTypeRef> tags[] = {
            {kCVImageBufferColorPrimariesKey, primaries_},
            {kCVImageBufferTransferFunctionKey, transfer_},
            {kCVImageBufferYCbCrMatrixKey, matrix_},
            {kCVImageBufferChromaLocationTopFieldKey, sits},
            {kCVImageBufferChromaLocationBottomFieldKey, sits},
        };
        for (const auto& [name, value] : tags)
            CVBufferSetAttachment(buffer.get(), name, value, kCVAttachmentMode_ShouldPropagate);
        NSDictionary* force = key ? @{(id)kVTEncodeFrameOptionKey_ForceKeyFrame : @YES} : nil;
        const OSStatus s = VTCompressionSessionEncodeFrame(
            session_, buffer.get(), CMTimeMake(int64_t(first * format_.rate.den), int32_t(format_.rate.num)),
            CMTimeMake(format_.rate.den, int32_t(format_.rate.num)), (__bridge CFDictionaryRef)force,
            reinterpret_cast<void*>(uintptr_t(picture)), nullptr);
        return s == noErr ? std::string() : failed("VTCompressionSessionEncodeFrame", s);
    }
    // Every picture queued before the call has had its output once it returns.
    std::string complete() {
        const OSStatus s = VTCompressionSessionCompleteFrames(session_, kCMTimeInvalid);
        return s == noErr ? std::string() : failed("VTCompressionSessionCompleteFrames", s);
    }

private:
    static void output(void* self, void* picture, OSStatus status, VTEncodeInfoFlags flags, CMSampleBufferRef sample) {
        Coded c;
        c.picture = uint64_t(reinterpret_cast<uintptr_t>(picture)), c.status = status, c.flags = flags;
        if (sample) c.sample = Cf<CMSampleBufferRef>(static_cast<CMSampleBufferRef>(const_cast<void*>(CFRetain(sample))));
        static_cast<Session*>(self)->deliver_(std::move(c));
    }

    VTCompressionSessionRef session_ = nullptr;
    Deliver deliver_;
    VideoFormat format_;
    CFStringRef primaries_ = nullptr, transfer_ = nullptr, matrix_ = nullptr;  // constants of CoreVideo's
    Cf<CFTypeRef> wants_;        // the encoder's attributes for a buffer
    Cf<CVPixelBufferRef> own_;   // one of the session's pool, never encoded: its layout
};

// VideoToolbox asks for nothing of the host before a session, but a process's first session takes about 100 ms where a later
// one takes 5: the host opens it.
class VtHost final : public LoopEncoderHost {
public:
    VtHost()
        : opener_([this] {
              std::string why;
              @autoreleasepool {
                  LoopEncoderOptions o;
                  o.format.width = 1920, o.format.height = 1080, o.format.rate = {60, 1};
                  Session s;
                  why = s.open(o, keyInterval(o), [](Coded) {});
              }
              {
                  std::lock_guard l(m_);
                  failure_ = std::move(why);
                  open_ = true;
              }
              opened_.notify_all();
          }) {}
    ~VtHost() override { opener_.join(); }
    std::string opened() override {
        std::unique_lock l(m_);
        opened_.wait(l, [&] { return open_; });
        return failure_;
    }
    // Two or three sessions side by side were as fast as one on an M2 Pro (1080p 353 fps, 4K 99), whose media engine has
    // one encoder. A chip with more has not been measured.
    uint32_t sessions(const VideoFormat&) override { return 1; }

private:
    std::mutex m_;
    std::condition_variable opened_;
    bool open_ = false;
    std::string failure_;
    std::thread opener_;  // last: it uses all of the above
};

class VtLoopEncoder final : public LoopEncoder {
public:
    explicit VtLoopEncoder(const LoopEncoderOptions& o) : interval(keyInterval(o)), o_(o) {}
    ~VtLoopEncoder() override {
        if (opener_.joinable()) opener_.join();
    }

    const VideoFormat& format() const override { return o_.format; }
    uint32_t ring() const override { return uint32_t(slots.size()); }
    bool repeats() const { return o_.repeats && noRepeats.empty(); }  // after opened()
    bool cells() const { return o_.cells; }  // asked for; this encoder has none
    std::string opened() override {
        std::unique_lock l(m_);
        opened_.wait(l, [&] { return open_; });
        return failure_;
    }
    bool ready() const override {
        std::lock_guard l(m_);
        return open_;
    }
    std::string refused() const override {
        std::lock_guard l(m_);
        return failure_;
    }
    LoopEncoderOpening opening() const override {
        std::lock_guard l(m_);
        return open_ ? opening_ : LoopEncoderOpening{};
    }

    // The ring, on the caller's thread, and the start of the rest.
    std::string open(gpu::Device& d) {
        const auto start = Clock::now();
        if (!(d.facts().encoderInterop & gpu::kInteropVideoToolbox))
            return "this device hands no surface to VideoToolbox (DeviceFacts::encoderInterop)";
        std::string why = probe_.open(o_, interval, [this](Coded c) {
            probed_ = c.status != noErr ? failed("the encoder", c.status)
                      : !c.sample.get() ? "the encoder dropped a picture"
                                        : annexB(c.sample.get(), sets_, opens_);
        });
        if (!why.empty()) return why;
        opening_.sessionNs = since(start);
        slots.resize(std::max(o_.ring, 1u));
        {
            const auto t = Clock::now();
            std::vector<Cf<CVPixelBufferRef>> buffers(slots.size());  // all at once, so that each is another IOSurface
            for (size_t i = 0; i < slots.size(); ++i) {
                if (why = probe_.buffer(buffers[i]); !why.empty()) return why;
                if (why = openSlot(d, slots[i], i, buffers[i].get()); !why.empty()) return why;
            }
            opening_.surfacesNs = since(t);
        }
        opener_ = std::thread([this, start] {
            std::string failure;
            @autoreleasepool {
                failure = firstPicture();
                probe_.close();
            }
            {
                std::lock_guard l(m_);
                failure_ = std::move(failure);
                opening_.readyNs = since(start);
                open_ = true;
            }
            opened_.notify_all();
        });
        return {};
    }

    // One sink at a time.
    std::string begin() {
        std::lock_guard l(m_);
        if (busy_) return "the encoder serves another sink";
        if (lost_) return "an earlier stream of this encoder never got a surface back";
        if (open_ && !failure_.empty()) return "the encoder did not open: " + failure_;
        busy_ = true;
        return {};
    }
    // The sink's session, one of its own: a stream then refers to nothing before it and its bytes depend on nothing
    // before it. It waits for the first picture.
    std::string stream(Deliver deliver) {
        if (std::string why = opened(); !why.empty()) return why;
        if (madeToFail(testing::LoopOpening::Stream)) return "a test made its session fail";
        auto s = std::make_unique<Session>();
        if (std::string why = s->open(o_, interval, std::move(deliver)); !why.empty()) return why;
        for (const Slot& slot : slots)
            if (std::string why = s->reads(slot.memory.get()); !why.empty()) return why;
        session = std::move(s);
        return {};
    }
    // `lost`: a surface of the ring is still in use. Whatever else a stream did wrong ends with its session.
    void end(bool lost) {
        std::lock_guard l(m_);
        session.reset();
        busy_ = false;
        lost_ |= lost;
    }

    std::vector<Slot> slots;           // fixed from open()
    std::unique_ptr<Session> session;  // the sink's, from stream() to end()
    const uint32_t interval;           // frames between key frames
    std::string noRepeats;             // after opened(): why the writer refuses the parameter sets; empty: it takes them

private:
    // The probe session's one picture shows the parameter sets every stream of these settings has: VideoToolbox states them
    // with a picture only. It is of the ring's first surface, which a frame may write meanwhile: what it shows is
    // nobody's, and no stream reads the ring before this is over.
    std::string firstPicture() {
        if (madeToFail(testing::LoopOpening::FirstPicture)) return "a test made its first picture fail";
        if (std::string why = probe_.encode(slots[0].memory.get(), 0, 0, false); !why.empty()) return why;
        if (std::string why = probe_.complete(); !why.empty()) return why;
        if (!probed_.empty()) return probed_;
        if (sets_.empty()) return "the encoder gave no picture";
        if (!opens_) return kNoOpening;
        // The release every stream waits for, once here: our textures over the memory do not count as its use.
        if (!slots[0].unused()) return "a surface stays in use after the encoder's picture of it is out";
        HevcRepeats::check(sets_, {}, &noRepeats);
        return {};
    }
    std::string openSlot(gpu::Device& d, Slot& s, size_t i, CVPixelBufferRef buffer) {
        IOSurfaceRef io = CVPixelBufferGetIOSurface(buffer);
        if (!io) return "a pixel buffer of the encoder's pool has no IOSurface";
        s.memory = Cf<IOSurfaceRef>(static_cast<IOSurfaceRef>(const_cast<void*>(CFRetain(io))));
        gpu::ImportedSurface x = gpu::importSurface(d, io, "videotoolbox ring " + std::to_string(i));
        if (!x.surface)
            return "surface " + std::to_string(i) + " of the encoder's ring of " + std::to_string(slots.size()) +
                   " was refused" + (x.what.empty() ? " (the surface budget)" : ": " + x.what);
        s.surface = std::move(x.surface);
        return {};
    }

    const LoopEncoderOptions o_;
    // The first session, its pool the ring's, and what its picture told; the opening thread's from open().
    Session probe_;
    std::vector<uint8_t> sets_;
    std::string probed_;
    bool opens_ = false;
    LoopEncoderOpening opening_;
    mutable std::mutex m_;
    std::condition_variable opened_;
    bool open_ = false, busy_ = false, lost_ = false;
    std::string failure_;  // of opening
    std::thread opener_;   // last: it uses all of the above
};

class VtLoopSink final : public LoopEncoderSink {
public:
    VtLoopSink(std::shared_ptr<VtLoopEncoder> e, const LoopEncoderSinkOptions& o)
        : encoder_(std::move(e)), shared_(o.file != nullptr), segment_(o.segment), parts_(o.parts, o.growing), tap_(o.bytes),
          written_(o.written),
          repeats_([this](const HevcAccessUnit& u) { return putOut(u); }) {}
    ~VtLoopSink() override { finish(); }

    // Takes the encoder and the file. Empty, or why it was refused: the sink then does nothing.
    std::string start(const LoopEncoderSinkOptions& o) {
        finished_ = true;
        const bool none = !o.file && o.output.empty();
        if (none && !o.bytes) return "neither a file nor `bytes` takes the stream";
        for (const uint32_t n : o.parts)
            if (!n) return "a part has no frames";
        std::string why = encoder_->begin();
        if (!why.empty()) return why;
        file_ = o.file;
        if (!file_ && !none) file_ = LoopFile::create(o.ffmpeg, encoder_->format(), o.output, 1, &why);
        if (why.empty() && file_) why = file_->claim(o.segment, encoder_->format());
        if (!why.empty()) {
            encoder_->end(false);
            return why;
        }
        finished_ = false;
        collector_ = std::thread([this] { openStream(), collect(); });
        return {};
    }

    std::uint32_t ring() const override { return encoder_->ring(); }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t i) override { return encoder_->slots.at(i).surface; }
    std::array<std::uint32_t, 2> pictureSize() const override {
        return {encoder_->format().width, encoder_->format().height};
    }
    void onRelease(std::function<void(std::uint32_t)> wake) override {
        std::lock_guard l(m_);
        wake_ = std::move(wake);
    }

    void commit(const render::loop::Output& o) override {
        std::string why;
        {
            const auto t = Clock::now();
            std::unique_lock l(m_);
            opened_.wait(l, [&] { return open_; });
            if (!next_) stats_.openWaitNs = since(t);
            if (o.position != next_ && failure_.empty())
                failure_ = "position " + std::to_string(o.position) + " was committed where " + std::to_string(next_) +
                           " was next";
            else if (o.surface < 0 || size_t(o.surface) >= encoder_->slots.size())
                failure_ = "position " + std::to_string(o.position) + " came with no surface of the encoder's ring";
            // The engine gave the surface as its frame was released, if the frame wrote it. Until then the encoder may not
            // read it (import.h).
            else if (encoder_->slots[size_t(o.surface)].surface->state() != gpu::SurfaceState::ConsumerHeld)
                failure_ = "position " + std::to_string(o.position) +
                           " came with a surface its frame did not write (does its graph have an engine.out.surface root?)";
            else if (const auto all = parts_.frames(); all && o.count > *all - next_)
                failure_ = "position " + std::to_string(o.position) + " runs past the last part's end, " + std::to_string(*all);
            next_ += o.count;
            if (finishing_ || !failure_.empty()) why = "refused";
        }
        if (o.surface < 0 || size_t(o.surface) >= encoder_->slots.size()) return;
        const uint32_t index = uint32_t(o.surface);
        // One picture with its repeats; more only for a run over a cut or past the writer's reach, or where it takes none.
        const uint32_t most = encoder_->repeats() ? kReach : 1;
        uint32_t taken = 0;  // of the run, the pictures the encoder took
        for (uint32_t at = 0, count = 0; why.empty() && at < o.count; at += count) {
            const uint32_t first = o.position + at;
            const auto [end, cut] = parts_.of(first);
            count = std::min({o.count - at, most, end - first});
            if (at && !roomToQueue()) break;
            const bool key = !submitted_ || cut || first - key_ >= encoder_->interval || first + count - last_ > kReach;
            // Every one after the first is asked for. The session counts to its interval from its own last key frame, and
            // it may place one early (VTCompressionProperties.h, MaxKeyFrameInterval), at a scene's cut say.
            const bool force = key && submitted_;
            const Queued q{index, count, at + count == o.count, first + count == end, key};
            // The source draws every position of a time in which something may change, also where nothing does.
            if (!at && !key && encoder_->repeats() && shows(o)) {
                hold(q);
                if (q.last) return;
                continue;
            }
            {
                std::lock_guard l(m_);  // before its output can come
                queue_.push_back(q);
                stats_.mostQueued = std::max(stats_.mostQueued, ++encoding_);
            }
            shownKey_ = o.frameKey;
            shownRows_ = o.rows;
            const auto t = Clock::now();
            const uint64_t cpu = threadCpu();
            @autoreleasepool {
                why = encoder_->session->encode(encoder_->slots[index].memory.get(), submitted_, first, force);
            }
            if (key) key_ = first;
            submitted_ += why.empty(), taken += why.empty();
            last_ = first;
            std::lock_guard l(m_);
            stats_.submitNs += since(t);
            stats_.submitCpuNs += threadCpu() - cpu;
            if (why.empty()) {
                if (q.last) return;
            } else {
                queue_.pop_back(), --encoding_;  // no output of it comes, and this thread alone adds to the queue
                if (failure_.empty()) failure_ = "position " + std::to_string(first) + ": " + why;
            }
        }
        // The run is not whole. The surface goes back with the last picture the encoder took of it, the queue's last while
        // it is not out; else here, where the encoder took none or all of them are out.
        bool queued = false;
        {
            std::lock_guard l(m_);
            if (taken && !queue_.empty()) queued = queue_.back().last = true;
        }
        if (!queued) return free(index);
        @autoreleasepool {
            why = encoder_->session->complete();
        }
        std::lock_guard l(m_);
        if (!why.empty() && failure_.empty()) failure_ = why;  // and finish() drops what the session kept
    }

    bool drain() override {
        uint64_t before = 0;
        {
            std::lock_guard l(m_);
            if (queue_.empty()) return false;
            before = released_;
        }
        std::string why;
        @autoreleasepool {
            why = encoder_->session->complete();
        }
        std::unique_lock l(m_);
        if (!why.empty()) {
            if (failure_.empty()) failure_ = why;
            return false;
        }
        return freed_.wait_for(l, kReleaseBound, [&] { return released_ != before || queue_.empty(); }) &&
               released_ != before;
    }

    std::uint32_t finish() override {
        {
            std::unique_lock l(m_);
            if (finished_) return uint32_t(stats_.frames);
            finishing_ = true;
            opened_.wait(l, [&] { return open_; });
        }
        std::string why;
        @autoreleasepool {
            if (encoder_->session) why = encoder_->session->complete();
        }
        {
            std::lock_guard l(m_);
            if (!why.empty() && failure_.empty()) failure_ = why;
            allOut_ = true;  // every output there will be is queued
            work_.notify_one();
        }
        collector_.join();
        if (file_) file_->end(segment_, failure());
        std::lock_guard l(m_);
        // A job stopped before its first picture leaves the muxer nothing to make a file of, which is no failure. A shared
        // file's failure is the caller's to ask for: this stream may be good.
        if (file_ && !shared_ && next_ && failure_.empty()) failure_ = file_->failure();
        finished_ = true;
        encoder_->end(lost_);
        return uint32_t(stats_.frames);
    }

    std::string failure() const override {
        std::lock_guard l(m_);
        return failure_;
    }
    LoopEncoderStats stats() const override {
        std::lock_guard l(m_);
        return stats_;
    }
    void addPart(uint32_t frames) override { parts_.add(frames); }

private:
    struct Queued {
        uint32_t index = 0, count = 1;  // the slot, and the frames its picture stands for
        bool last = true;               // the surface goes back once this picture is out
        bool ends = false;              // its part
        bool key = false;               // a stream can begin with it
        bool equal = false;             // no picture for the encoder, and no surface: `count` more of the one before
    };

    // Whether a commit shows what the last picture does.
    bool shows(const render::loop::Output& o) const {
        return (o.frameKey && o.frameKey == shownKey_) || (o.rows && shownRows_ && *o.rows == *shownRows_);
    }
    // The last picture stands for these frames too, and their own surface is free at once. The committer's own.
    void hold(Queued q) {
        if (q.last) free(q.index);  // else a later part of the same run is a key frame made from it
        q.equal = true;
        std::lock_guard l(m_);
        ++stats_.equal;
        queue_.push_back(q);
        work_.notify_one();
    }

    // Waits until another picture of the run may be queued. False once the stream has failed. No other thread flushes
    // the encoder meanwhile (this one is the stream's), so where it gives none out by itself, it is made to here.
    bool roomToQueue() {
        const auto room = [&] { return queue_.size() < kMostQueued || !failure_.empty(); };
        std::unique_lock l(m_);
        if (freed_.wait_for(l, kGivesOneOut, room)) return failure_.empty();
        l.unlock();
        std::string why;
        @autoreleasepool {
            why = encoder_->session->complete();
        }
        l.lock();
        if (why.empty() && !freed_.wait_for(l, kCollectBound, room)) why = "no picture was collected once all were out";
        if (!why.empty() && failure_.empty()) failure_ = why;
        return failure_.empty();
    }

    // The collecting thread, first: the stream's session, or the stream's failure.
    void openStream() {
        std::string why;
        @autoreleasepool {
            why = encoder_->stream([this](Coded c) {
                std::lock_guard l(m_);
                coded_.push_back(std::move(c));
                work_.notify_one();
            });
        }
        {
            std::lock_guard l(m_);
            if (encoder_->cells()) stats_.cellsRefused = "VideoToolbox: whole pictures only";
            if (why.empty()) stats_.repeatsRefused = encoder_->noRepeats;
            else if (failure_.empty()) failure_ = "the encoder did not open: " + why;
            open_ = true;
        }
        opened_.notify_all();
    }

    // The collecting thread: where the queue's next are frames equal to the picture before them, writes their repeats.
    bool heldNext(bool& open) {
        Queued q;
        bool good = false;
        {
            std::lock_guard l(m_);
            if (queue_.empty() || !queue_.front().equal) return false;
            q = queue_.front();
            queue_.pop_front();
            good = failure_.empty();
        }
        freed_.notify_all();
        if (!good) return true;
        bool ok = repeats_.more(q.count);
        if (ok && q.ends) ok = repeats_.endPart(), open = false;
        if (ok && q.ends) partWritten();
        std::lock_guard l(m_);
        if (!ok) fail();
        return true;
    }
    void partWritten() {
        if (written_) written_(writing_);
        ++writing_;
    }

    // The collecting thread: one picture after another, in the order they were queued. After a failure it still takes
    // what comes, so that every surface comes back, and writes nothing more.
    void collect() {
        std::vector<uint8_t> bytes, told;
        bool open = false;  // the writer's part
        for (uint64_t picture = 0;;) {  // taken so far
            if (heldNext(open)) continue;
            Queued q;
            Coded c;
            const auto t = Clock::now();
            {
                std::unique_lock l(m_);
                const auto held = [&] { return !queue_.empty() && queue_.front().equal; };
                work_.wait(l, [&] { return held() || !coded_.empty() || allOut_; });
                if (held()) continue;
                if (coded_.empty()) break;
                c = std::move(coded_.front());
                coded_.pop_front(), ++picture;
                stats_.waitNs += since(t);
                if (queue_.empty()) {  // of a picture encode() refused
                    if (failure_.empty()) failure_ = "the encoder gave out a picture it was not given";
                    continue;
                }
                q = queue_.front();
            }
            std::string why;
            bool opens = false;
            @autoreleasepool {
                if (c.status != noErr) why = failed("the encoder", c.status);
                else if (!c.sample.get()) why = "the encoder dropped a picture";
                else if (c.picture != picture - 1) why = "the encoder's pictures came out of order";
                else why = annexB(c.sample.get(), bytes, opens);
                if (why.empty() && q.key && !opens) why = kNoOpening;
                c.sample = {};
            }
            bool last = false, write = false;
            {
                std::lock_guard l(m_);
                if (!why.empty() && failure_.empty()) failure_ = why;  // known before the loop hears of the surface
                last = queue_.front().last;  // a commit that broke off may have made it the surface's last since
                if (!last) queue_.pop_front(), --encoding_;
            }
            if (last) free(q.index);  // before the write: a slow muxer holds no surface
            {
                std::lock_guard l(m_);
                if (last) queue_.pop_front(), --encoding_;
                write = failure_.empty();
                stats_.coded += write;
            }
            freed_.notify_all();
            if (!write) continue;
            const auto w = Clock::now();
            // Without repeats the encoder's own bytes, which the writer might refuse.
            if (withDisplayMessages(encoder_->format().output, bytes, told)) bytes.swap(told);
            const std::span<const uint8_t> whole = bytes;
            bool ok = true;
            if (encoder_->repeats()) {
                if (!std::exchange(open, true)) ok = repeats_.beginPart();
                ok = ok && repeats_.frame(bytes, q.count - 1);
                if (ok && q.ends) ok = repeats_.endPart(), open = false;
            } else {
                ok = putOut({{&whole, 1}, bytes.size()});
            }
            if (ok && q.ends) partWritten();
            std::lock_guard l(m_);
            stats_.writeNs += since(w);
            if (!ok) fail();
        }
        // Every output there will be has come. A picture without one is the session's, which is dropped with it.
        std::vector<uint32_t> left;
        bool runs = false, kept = false;
        {
            std::lock_guard l(m_);
            if (!queue_.empty() && failure_.empty())
                failure_ = "the encoder kept " + std::to_string(queue_.size()) + " pictures to itself";
            kept = !queue_.empty();
            for (const Queued& q : queue_)
                if (q.last) left.push_back(q.index);
            queue_.clear();
            runs = failure_.empty() && stats_.coded;
        }
        if (kept) encoder_->session->invalidate();
        for (uint32_t i : left) free(i);
        const bool ok = !runs || !open || repeats_.endPart();  // the last run's repeats
        std::lock_guard l(m_);
        if (!ok) fail();
        stats_.collectCpuNs = threadCpu();
    }

    // The writer's output: the encoder's picture, or a repeat. On the collecting thread, m_ not held.
    bool putOut(const HevcAccessUnit& unit) {
        std::vector<uint8_t> bytes;
        bytes.reserve(unit.bytes);
        unit.appendTo(bytes);
        if (tap_) tap_(writing_, bytes);
        const bool ok = !file_ || file_->write(segment_, std::move(bytes));
        std::lock_guard l(m_);
        if (ok) ++stats_.frames, stats_.bitstreamBytes += unit.bytes;
        else if (failure_.empty()) failure_ = file_->failure();
        return ok;
    }
    // Under m_: the writer refused something, unless the muxer did.
    void fail() {
        if (failure_.empty()) failure_ = "the repeat pictures' writer: " + repeats_.error();
    }

    // Gives the surface back once nobody uses its memory. One still in use past the bound stays the consumer's, and the
    // stream fails; none after it is waited for as long.
    void free(uint32_t index) {
        const Slot& s = encoder_->slots[index];
        bool lost = false;
        {
            std::lock_guard l(m_);
            lost = lost_;
        }
        if (!s.unused(lost ? Clock::duration::zero() : Clock::duration(kReleaseBound))) {
            std::lock_guard l(m_);
            lost_ = true;
            if (failure_.empty()) failure_ = "the encoder did not let go of surface " + std::to_string(index);
            return;
        }
        // The surface first, then the ring's wake: an attempt that takes it finds it free. One its frame never gave is
        // not this sink's to give back.
        if (!s.surface->released()) return;
        std::function<void(std::uint32_t)> wake;
        {
            std::lock_guard l(m_);
            ++released_;
            wake = wake_;
        }
        freed_.notify_all();
        if (wake) wake(index);
    }

    const std::shared_ptr<VtLoopEncoder> encoder_;
    std::shared_ptr<LoopFile> file_;  // fixed from start(), as the options below; null: `bytes` alone
    const bool shared_;
    const uint32_t segment_;
    LoopParts parts_;
    const std::function<void(uint32_t, std::span<const uint8_t>)> tap_;
    const std::function<void(uint32_t)> written_;
    mutable std::mutex m_;
    std::condition_variable work_, freed_, opened_;
    std::function<void(std::uint32_t)> wake_;
    std::deque<Queued> queue_;  // pictures with the encoder and frames equal to one of them, oldest first
    uint32_t encoding_ = 0;     // of them, pictures
    std::deque<Coded> coded_;   // their outputs, not yet taken by the collecting thread
    uint32_t next_ = 0;
    // The committer's own: the pictures queued, and the first frames of the last key picture and of the last picture.
    uint64_t submitted_ = 0;
    uint32_t key_ = 0, last_ = 0;
    uint64_t shownKey_ = 0;  // the last picture's, as its commit gave them; the committer's own, as the next
    std::shared_ptr<const render::loop::RowHashes> shownRows_;
    uint32_t writing_ = 0;         // the collecting thread's own: the part it is in
    HevcRepeats repeats_;  // the collecting thread's
    uint64_t released_ = 0;
    bool open_ = false, finishing_ = false, finished_ = false, allOut_ = false, lost_ = false;
    std::string failure_;
    LoopEncoderStats stats_;
    std::thread collector_;  // last: it uses all of the above
};

}  // namespace

void testing::failNextLoopOpening(LoopOpening o) { failing = o; }

std::string streamSettings(const LoopEncoderOptions& o) {
    if (o.format.codec == Codec::H264) return x264StreamSettings(o);
    // The encoder is the system's, and a new system may bring another.
    char build[64] = "?";
    size_t size = sizeof build;
    if (sysctlbyname("kern.osversion", build, &size, nullptr, 0)) std::snprintf(build, sizeof build, "?");
    char quality[32];
    std::snprintf(quality, sizeof quality, "%.17g", qualityOf(o));
    return std::string("loop/2 videotoolbox ") + build + " hevc speed quality " + quality + " key " +
           std::to_string(keyInterval(o)) + (o.format.bits == 10 ? " main10 left" : "") + outputSettings(o.format) + (o.repeats ? " repeats" : " every");
}

std::shared_ptr<LoopEncoderHost> createLoopEncoderHost(gpu::Device& d, std::string* error) {
    if (d.facts().encoderInterop & gpu::kInteropVideoToolbox) return std::make_shared<VtHost>();
    if (error) *error = "this device hands no surface to VideoToolbox (DeviceFacts::encoderInterop)";
    return nullptr;
}

std::shared_ptr<LoopEncoder> createLoopEncoder(gpu::Device& d, const LoopEncoderOptions& o, std::string* error) {
    @autoreleasepool {
        std::string why = validate(o.format);  // first: the encoder divides by the rate
        if (why.empty() && o.format.codec == Codec::H264) return createX264LoopEncoder(d, o, error);
        if (why.empty()) {
            auto e = std::make_shared<VtLoopEncoder>(o);
            why = e->open(d);
            if (why.empty()) return e;
        }
        if (error) *error = why;
        return nullptr;
    }
}

std::shared_ptr<LoopEncoderSink> createLoopEncoderSink(std::shared_ptr<LoopEncoder> encoder,
                                                       const LoopEncoderSinkOptions& o, std::string* error) {
    @autoreleasepool {
        if (encoder && encoder->format().codec == Codec::H264) return createX264LoopSink(std::move(encoder), o, error);
        auto e = std::static_pointer_cast<VtLoopEncoder>(std::move(encoder));
        std::string why = "no encoder";
        if (e) {
            auto sink = std::make_shared<VtLoopSink>(std::move(e), o);
            why = sink->start(o);
            if (why.empty()) return sink;
        }
        if (error) *error = why;
        return nullptr;
    }
}

}  // namespace palladion::media
