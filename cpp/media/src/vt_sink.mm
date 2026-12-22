// The hardware sink on Metal: VideoToolbox's HEVC encoder fed zero-copy from the session's own pixel-buffer pool (C1
// FD12; S3 F5a). The hand-off contract is in palladion/media/sink.h.
#import <Foundation/Foundation.h>

#include "convert.h"
#include "mux.h"
#include "output.h"
#include "palladion/media/sink.h"
#include "palladion/media/testing.h"

#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <VideoToolbox/VideoToolbox.h>

#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <unordered_map>

namespace palladion::media {

using namespace palladion::rhi;

namespace {

std::string status(const char* what, OSStatus s) { return std::string(what) + " failed (" + std::to_string(int(s)) + ")"; }

class VtSink final : public FrameSink {
public:
    VtSink(Device& dev, const HardwareSinkOptions& o) : dev_(dev), o_(o), convert_(dev, o.format, o.format.width) {
        if (!convert_.ok()) {
            fail(convert_.error);
            return;
        }
        if (!dev.caps().externalImages) {
            fail("this device imports no IOSurface (Caps::externalImages)");
            return;
        }
        const VideoFormat& f = o.format;
        NSDictionary* spec = @{(id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder : @YES};
        // The session's pool hands out '420v' surfaces Metal can import; the GPU writes their two planes.
        NSDictionary* surfaces = @{
            (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
            (id)kCVPixelBufferWidthKey : @(f.width),
            (id)kCVPixelBufferHeightKey : @(f.height),
            (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
            (id)kCVPixelBufferMetalCompatibilityKey : @YES,
        };
        OSStatus s = VTCompressionSessionCreate(kCFAllocatorDefault, int32_t(f.width), int32_t(f.height),
                                                kCMVideoCodecType_HEVC, (__bridge CFDictionaryRef)spec,
                                                (__bridge CFDictionaryRef)surfaces, kCFAllocatorDefault,
                                                &VtSink::output, this, &session_);
        if (s != noErr || !session_) {
            session_ = nullptr;
            fail(status("VTCompressionSessionCreate (HEVC, hardware)", s));
            return;
        }
        const uint32_t keyframes = o.keyframeInterval ? o.keyframeInterval : std::max(1u, 2 * f.rate.num / f.rate.den);
        primaries_ = CVColorPrimariesGetStringForIntegerCodePoint(kVideoTags.primaries);
        transfer_ = CVTransferFunctionGetStringForIntegerCodePoint(kVideoTags.transfer);
        matrix_ = CVYCbCrMatrixGetStringForIntegerCodePoint(kVideoTags.matrix);
        if (!primaries_ || !transfer_ || !matrix_) {
            fail("CoreVideo names no tag for one of kVideoTags' code points");
            return;
        }
        const struct {
            CFStringRef key;
            CFTypeRef value;
        } props[] = {
            // A master encode prioritises encoding speed, at the Quality HardwareSinkOptions sets (the owner's ruling
            // of 2026-12-11, "Fast mode + higher quality": speed priority on, Quality 0.9, real-time off). Measured on
            // the mini's M2 Pro against the earlier setting (no speed priority, Quality 0.8), in the K7.b entry of
            // docs/doperpowers/ledgers/2026-12-05-p1-c1-k7-report.md: the sink's rate on the synthetic hand-off
            // sequence is about 1.9 times at 4K and 1.84 times at 1080p, with Quality 0.8 or 0.9 alike. Speed priority
            // at 0.8 lost 5.5 to 6.4 dB of mean luma PSNR on two scenes at 1080p; at 0.9 luma is 0.4 to 0.85 dB above
            // the earlier setting's, for about 1.9 times its bytes on those scenes and 4.2 to 4.4 times on the
            // synthetic sequence. In those 1080p rows, at Quality 0.8, real-time mode changed neither the bytes nor any
            // frame's decoded PSNR (its rate was not measured); it stays off.
            {kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality, kCFBooleanTrue},
            {kVTCompressionPropertyKey_RealTime, kCFBooleanFalse},
            {kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_HEVC_Main_AutoLevel},
            // Frames leave in presentation order, so the muxer needs no reordering timestamps.
            {kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse},
            {kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFTypeRef) @(double(f.rate.num) / f.rate.den)},
            {kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFTypeRef) @(keyframes)},
            {kVTCompressionPropertyKey_Quality, (__bridge CFTypeRef) @(o.quality)},
            {kVTCompressionPropertyKey_ColorPrimaries, primaries_},
            {kVTCompressionPropertyKey_TransferFunction, transfer_},
            {kVTCompressionPropertyKey_YCbCrMatrix, matrix_},
        };
        for (const auto& p : props) {
            if (OSStatus e = VTSessionSetProperty(session_, p.key, p.value); e != noErr) {
                fail(status([(__bridge NSString*)p.key UTF8String], e));
                return;
            }
            keys_.push_back(p.key);
        }
        VTCompressionSessionPrepareToEncodeFrames(session_);
        // Read back, so a session that silently drops the property never encodes a master. (That it is stored does not
        // show the encoder acts on it; the rate does.)
        CFTypeRef speed = nullptr;
        const OSStatus e = VTSessionCopyProperty(session_, kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality,
                                                 kCFAllocatorDefault, &speed);
        const bool kept = e == noErr && speed && CFEqual(speed, kCFBooleanTrue);
        if (speed) CFRelease(speed);
        if (!kept) {
            fail(std::string([(__bridge NSString*)kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality UTF8String]) +
                 (e != noErr ? " could not be read back (" + std::to_string(int(e)) + ")" : " did not read back as true"));
            return;
        }
        CFBooleanRef hw = nullptr;
        if (VTSessionCopyProperty(session_, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder,
                                  kCFAllocatorDefault, &hw) != noErr ||
            !hw || !CFBooleanGetValue(hw)) {
            if (hw) CFRelease(hw);
            fail("VideoToolbox is not using the hardware encoder");
            return;
        }
        CFRelease(hw);
        pool_ = VTCompressionSessionGetPixelBufferPool(session_);
        if (!pool_) {
            fail("the encoder session has no pixel-buffer pool");
            return;
        }
        out_ = BitstreamOutput::open(o, &error_);
    }

    ~VtSink() override {
        if (!finished_) finish();
        if (session_) CFRelease(session_);  // invalidated by finish()
    }

    bool ok() const {
        std::lock_guard lock(m_);
        return error_.empty();
    }
    const VideoFormat& format() const override { return o_.format; }

    bool record(CommandEncoder& enc, Texture& src) override {
        if (!ok() || finished_) return false;
        if (std::string why = checkFinalTarget(src, o_.format); !why.empty()) return fail(why);
        {
            // Back-pressure: the encoder's queue stays bounded. The frames still on the GPU reach the encoder without
            // us; if it then holds them all and waits for more (the hardware encoders refuse a frame-delay limit),
            // it is told to finish them.
            // (A frame the ReuseBeforeRelease control withholds reaches the encoder only after the next is recorded.)
            const uint64_t withheld = deferred_.pb ? 1 : 0;
            std::unique_lock lock(m_);
            while (submitted_ - withheld - stats_.frames >= std::max(o_.depth, 1u) && error_.empty()) {
                if (delivered_ + withheld == submitted_) {
                    lock.unlock();
                    const OSStatus s = VTCompressionSessionCompleteFrames(session_, kCMTimeInvalid);
                    lock.lock();
                    if (s != noErr) {
                        if (error_.empty()) error_ = status("VTCompressionSessionCompleteFrames", s);
                        break;
                    }
                    ++stats_.encoderFlushes;
                } else {
                    cv_.wait(lock);
                }
            }
            if (!error_.empty()) return false;
        }
        evict(enc);
        CVPixelBufferRef pb = nullptr;
        const bool reuse = o_.fault == SinkFault::ReuseBeforeRelease && !o_.controlKept;  // the twin takes the pool's
        if (reuse && held_) {
            pb = CVPixelBufferRetain(held_);
        } else if (CVReturn r = CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, pool_, &pb); r != kCVReturnSuccess) {
            return fail("the encoder's pool handed out no surface (" + std::to_string(int(r)) + ")");
        }
        if (reuse && !held_) held_ = CVPixelBufferRetain(pb);
        CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey, primaries_, kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey, transfer_, kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey, matrix_, kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferChromaLocationTopFieldKey, kCVImageBufferChromaLocation_Center,
                              kCVAttachmentMode_ShouldPropagate);
        CVBufferSetAttachment(pb, kCVImageBufferChromaLocationBottomFieldKey, kCVImageBufferChromaLocation_Center,
                              kCVAttachmentMode_ShouldPropagate);
        Surface* s = surface(pb);
        if (!s) {
            CVPixelBufferRelease(pb);
            return false;
        }
        if (o_.surfaceHistory) o_.surfaceHistory->push_back(s->written ? int64_t(s->lastUsed) : -1);
        s->lastUsed = recorded_, s->written = true;
        // The pool handed this surface out again, so the encoder has let go of it: it returns to the renderer.
        if (s->handedOff) {
            dev_.settle(s->handedOff);  // only an early hand-off gets here unfinished
            enc.takeBack(s->luma);
            enc.takeBack(s->chroma);
            s->handedOff = 0;
        }
        if (!convert_.recordPlanes(enc, src, s->group)) {
            CVPixelBufferRelease(pb);
            return fail("the encoder refused the conversion pass");
        }
        enc.handOff(s->luma);
        enc.handOff(s->chroma);
        open_ = {pb, s, recorded_++};
        if (o_.fault == SinkFault::HandOffBeforeCompletion && !o_.controlKept) {
            {
                std::lock_guard lock(m_);
                ++submitted_;  // given to the encoder now, whether or not the caller goes on to submit
            }
            deliver(pb, open_.frame);  // the encoder reads the surface before this frame's writes are submitted
            open_.pb = nullptr, open_.delivered = true;
            // A failure is latched, not returned: the hand-off is recorded, so submitted() must still learn its serial.
            if (OSStatus e = VTCompressionSessionCompleteFrames(session_, pts(open_.frame)); e != noErr)
                fail(status("VTCompressionSessionCompleteFrames", e));
        }
        return true;
    }

    void submitted(SubmitSerial serial) override {
        if (!open_.pb && !open_.delivered) return;
        convert_.submitted();
        Open f = open_;
        f.serial = serial;
        open_ = {};
        if (!f.delivered) {
            std::lock_guard lock(m_);
            ++submitted_;
        }
        for (auto& [id, s] : evicted_) destroy(s);  // their take-back is in the submission just made
        evicted_.clear();
        f.surface->handedOff = serial;
        if (o_.fault == SinkFault::HandOffBeforeCompletion && o_.controlKept) {
            // The control's structure with the rule kept: delivered and read at once, but once written.
            if (!written(serial, f.pb, f.frame)) return;
            deliver(f.pb, f.frame);
            if (OSStatus e = VTCompressionSessionCompleteFrames(session_, pts(f.frame)); e != noErr)
                fail(status("VTCompressionSessionCompleteFrames", e));
            return;
        }
        switch (o_.fault) {
            case SinkFault::HandOffBeforeCompletion:
                break;  // delivered at record()
            case SinkFault::ReuseBeforeRelease:  // its twin too: only where the next frame is written differs
                if (deferred_.pb) {
                    // The encoder's read of the previous frame comes after this frame's writes.
                    dev_.settle(serial);
                    if (written(deferred_.serial, deferred_.pb, deferred_.frame))
                        deliver(deferred_.pb, deferred_.frame);
                    // and before the next frame's: it shows exactly this frame.
                    if (OSStatus e = VTCompressionSessionCompleteFrames(session_, pts(deferred_.frame)); e != noErr)
                        fail(status("VTCompressionSessionCompleteFrames", e));
                }
                deferred_ = f;
                break;
            default:
                // VideoToolbox takes no GPU fence: the surface goes to it once the CPU has seen the writes complete.
                // Once the stream has failed no later frame is encoded either: the output is the frames before it.
                dev_.notifyCompleted(serial, [this, pb = f.pb, frame = f.frame](SubmitOutcome o) {
                    if (o == SubmitOutcome::Completed && ok()) deliver(pb, frame);
                    else drop(pb, frame, o == SubmitOutcome::Failed);
                });
        }
    }

    bool finish() override {
        if (finished_) return ok();
        finished_ = true;
        if (open_.pb) CVPixelBufferRelease(open_.pb);  // recorded and never submitted: not delivered
        open_ = {};
        if (deferred_.pb) {  // the control's last frame, which nothing overwrites: delivered once written
            if (written(deferred_.serial, deferred_.pb, deferred_.frame))
                deliver(deferred_.pb, deferred_.frame);
            deferred_ = {};
        }
        {
            std::unique_lock lock(m_);
            cv_.wait(lock, [&] { return delivered_ == submitted_; });
        }
        if (session_) {
            if (OSStatus s = VTCompressionSessionCompleteFrames(session_, kCMTimeInvalid); s != noErr)
                fail(status("VTCompressionSessionCompleteFrames", s));
            // No callback runs and no surface is read after this, drained or not: then the output closes and the
            // surfaces go back.
            VTCompressionSessionInvalidate(session_);
        }
        if (out_ && !out_->close()) fail(out_->diagnostics());
        {
            std::lock_guard lock(m_);
            if (error_.empty() && stats_.frames != submitted_)
                error_ = "the encoder returned " + std::to_string(stats_.frames) + " of " + std::to_string(submitted_) + " frames";
        }
        release();
        return ok();
    }

    SinkStats stats() const override {
        std::lock_guard lock(m_);
        return stats_;
    }

    // testing::encoderSessionProperties.
    std::map<std::string, std::string> readBack() const {
        std::map<std::string, std::string> m;
        if (!session_ || finished_) return m;
        for (CFStringRef key : keys_) {
            std::string name = [(__bridge NSString*)key UTF8String];
            if (const std::string prefix = "kVTCompressionPropertyKey_"; name.rfind(prefix, 0) == 0) name.erase(0, prefix.size());
            CFTypeRef v = nullptr;
            if (OSStatus e = VTSessionCopyProperty(session_, key, kCFAllocatorDefault, &v); e != noErr || !v) {
                m[name] = "unreadable (" + std::to_string(int(e)) + ")";
                continue;
            }
            m[name] = describe(v);
            CFRelease(v);
        }
        return m;
    }
    std::string error() const override {
        std::lock_guard lock(m_);
        return error_;
    }

private:
    struct Surface {
        IOSurfaceRef io = nullptr;  // retained: a texture over a surface does not hold it
        Texture *luma = nullptr, *chroma = nullptr;
        BindGroup* group = nullptr;
        SubmitSerial handedOff = 0;  // the submission that handed it off, until taken back
        uint64_t lastUsed = 0;       // the frame that last wrote it
        bool written = false;        // by this sink
    };
    struct Open {
        CVPixelBufferRef pb = nullptr;
        Surface* surface = nullptr;
        uint64_t frame = 0;
        bool delivered = false;  // HandOffBeforeCompletion: delivered at record(), so pb is the encoder's
        SubmitSerial serial = 0;  // the submission that wrote it, once submitted
    };

    static std::string describe(CFTypeRef v) {
        if (CFGetTypeID(v) == CFBooleanGetTypeID()) return CFBooleanGetValue((CFBooleanRef)v) ? "true" : "false";
        if (CFGetTypeID(v) == CFStringGetTypeID()) return [(__bridge NSString*)v UTF8String];
        if (CFGetTypeID(v) == CFNumberGetTypeID()) return [[(__bridge NSNumber*)v stringValue] UTF8String];
        return [[(__bridge id)v description] UTF8String];
    }

    bool fail(const std::string& why) {
        std::lock_guard lock(m_);
        if (error_.empty()) error_ = why;
        return false;
    }

    CMTime pts(uint64_t frame) const { return CMTimeMake(int64_t(frame * o_.format.rate.den), int32_t(o_.format.rate.num)); }

    // The textures over a pool surface: imported the first time the pool hands it out, kept for the sink's life
    // (FD12, K2.c: one import per plane, keyed by the surface's id).
    Surface* surface(CVPixelBufferRef pb) {
        IOSurfaceRef io = CVPixelBufferGetIOSurface(pb);
        if (!io) {
            fail("a pool surface has no IOSurface");
            return nullptr;
        }
        const IOSurfaceID id = IOSurfaceGetID(io);
        if (auto ev = evicted_.find(id); ev != evicted_.end()) {
            // Handed out again before its textures are destroyed: they still hold the one import, and are taken back
            // in this very encoder, so they are kept.
            Surface& s = surfaces_[id] = ev->second;
            evicted_.erase(ev);
            s.handedOff = 0;
            std::lock_guard lock(m_);
            --stats_.surfacesReleased;
            return &s;
        }
        auto [it, added] = surfaces_.try_emplace(id);
        Surface& s = it->second;
        if (!added) return &s;
        const uint32_t w = o_.format.width, h = o_.format.height;
        s.io = (IOSurfaceRef)CFRetain(io);
        s.luma = dev_.importTexture({Format::R8Unorm, w, h, 1, kTexStorage, "vt luma"}, {io, 0});
        s.chroma = dev_.importTexture({Format::RG8Unorm, w / 2, h / 2, 1, kTexStorage, "vt chroma"}, {io, 1});
        if (s.luma && s.chroma) s.group = convert_.planes(s.luma, s.chroma);
        if (!s.group) {
            fail("a pool surface's planes could not be imported");
            return nullptr;
        }
        std::lock_guard lock(m_);
        ++stats_.surfaces;
        return &s;
    }

    // The pool frees surfaces it has not handed out for a while (a second, by default) and allocates new ones, so the
    // cache follows it: a surface the pool has not handed out for 4 x depth frames, and whose last frame the encoder
    // has returned, is taken back in this encoder and its textures destroyed once that is submitted. Should the pool
    // hand it out again before then, the entry is revived (surface()); after, it is imported again (K2.c allows that
    // after the destroy).
    void evict(CommandEncoder& enc) {
        const uint64_t idle = 4 * uint64_t(std::max(o_.depth, 1u));
        uint64_t returned;
        {
            std::lock_guard lock(m_);
            returned = stats_.frames;
        }
        for (auto it = surfaces_.begin(); it != surfaces_.end();) {
            Surface& s = it->second;
            if (recorded_ - s.lastUsed <= idle || s.lastUsed >= returned) {
                ++it;
                continue;
            }
            if (s.handedOff) {
                dev_.settle(s.handedOff);  // a take-back orders only
                enc.takeBack(s.luma);
                enc.takeBack(s.chroma);
            }
            evicted_.emplace(it->first, s);
            it = surfaces_.erase(it);
            std::lock_guard lock(m_);
            ++stats_.surfacesReleased;
        }
    }
    void destroy(Surface& s) {
        if (s.group) dev_.destroy(s.group);
        if (s.luma) dev_.destroy(s.luma);
        if (s.chroma) dev_.destroy(s.chroma);
        if (s.io) CFRelease(s.io);
    }

    // Hands a written surface to the encoder (on the device's notification thread, or the recording thread for the
    // controls). Never calls into the Device.
    // A frame whose submission failed (C1 K2.g): the surface never reaches the encoder, and the stream fails.
    // (`failed`: this frame's own submission failed; else the stream had failed already.)
    void drop(CVPixelBufferRef pb, uint64_t frame, bool failed = true) {
        CVPixelBufferRelease(pb);
        if (failed) fail("frame " + std::to_string(frame) + ": its submission failed on the GPU, so it was not encoded");
        std::lock_guard lock(m_);
        ++delivered_;
        cv_.notify_all();
    }
    // Waits for the submission that wrote a frame's surface; false, the frame dropped, when it failed.
    bool written(SubmitSerial serial, CVPixelBufferRef pb, uint64_t frame) {
        try {
            dev_.wait(serial);
            return true;
        } catch (const SubmissionFailed&) {
            drop(pb, frame);
            return false;
        }
    }

    void deliver(CVPixelBufferRef pb, uint64_t frame) {
        NSDictionary* key = out_->startsPart(frame) ? @{(id)kVTEncodeFrameOptionKey_ForceKeyFrame : @YES} : nil;
        const OSStatus s = VTCompressionSessionEncodeFrame(session_, pb, pts(frame),
                                                           CMTimeMake(o_.format.rate.den, int32_t(o_.format.rate.num)),
                                                           (__bridge CFDictionaryRef)key, reinterpret_cast<void*>(uintptr_t(frame)), nullptr);
        CVPixelBufferRelease(pb);  // the encoder holds it while it reads it; then the pool has it back
        if (s != noErr) fail(status("VTCompressionSessionEncodeFrame", s));
        std::lock_guard lock(m_);
        ++delivered_;
        cv_.notify_all();
    }

    static void output(void* self, void* frame, OSStatus s, VTEncodeInfoFlags, CMSampleBufferRef sb) {
        static_cast<VtSink*>(self)->onOutput(uint64_t(reinterpret_cast<uintptr_t>(frame)), s, sb);
    }
    void onOutput(uint64_t frame, OSStatus s, CMSampleBufferRef sb) {
        if (s != noErr || !sb) {  // no sample: failed, or dropped by the encoder
            fail(status("the encoder", s) + " at frame " + std::to_string(frame));
            return;
        }
        uint64_t next;
        {
            std::lock_guard lock(m_);
            // Once the stream has failed nothing more is written or counted: the output is the frames before it, and a
            // frame that came in place of a lost one never completes a part.
            if (!error_.empty()) return;
            next = stats_.frames;
        }
        if (frame != next) {
            fail("the encoder returned frame " + std::to_string(frame) + " where " + std::to_string(next) + " was due");
            return;
        }
        std::vector<uint8_t> annexB;
        CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, false);
        bool key = true;
        if (att && CFArrayGetCount(att) > 0)
            key = !CFDictionaryContainsKey((CFDictionaryRef)CFArrayGetValueAtIndex(att, 0), kCMSampleAttachmentKey_NotSync);
        CMFormatDescriptionRef fd = CMSampleBufferGetFormatDescription(sb);
        int lengthSize = 4;
        size_t sets = 0;
        if (CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, 0, nullptr, nullptr, &sets, &lengthSize) != noErr) {
            fail("the encoder's output has no HEVC parameter sets");
            return;
        }
        if (key)  // parameter sets travel in the format description; Annex B carries them before each key frame
            for (size_t i = 0; i < sets; ++i) {
                const uint8_t* p = nullptr;
                size_t n = 0;
                CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fd, i, &p, &n, nullptr, nullptr);
                appendNal(annexB, p, n);
            }
        CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
        std::vector<uint8_t> data(CMBlockBufferGetDataLength(bb));
        CMBlockBufferCopyDataBytes(bb, 0, data.size(), data.data());
        if (!appendAnnexB(annexB, data.data(), data.size(), lengthSize)) {
            fail("the encoder's sample data is not length-prefixed NAL units");
            return;
        }
        const size_t bytes = annexB.size();
        if (out_ && !out_->write(std::move(annexB), key)) {
            fail("the output failed: " + out_->diagnostics());
            return;
        }
        std::lock_guard lock(m_);
        ++stats_.frames;
        stats_.bitstreamBytes += bytes;
        cv_.notify_all();
    }

    // Takes back what is handed off and lets the textures and surfaces go (after the encoder has finished with all).
    void release() {
        CommandEncoder* enc = nullptr;
        for (auto& [id, s] : surfaces_)
            if (s.handedOff && s.luma && s.chroma) {
                dev_.settle(s.handedOff);  // a take-back orders only
                if (!enc) enc = dev_.beginCommands();
                enc->takeBack(s.luma);
                enc->takeBack(s.chroma);
                s.handedOff = 0;
            }
        if (enc) dev_.settle(dev_.submit(enc));  // destruction waits for the take-back's submission (K2.c)
        for (auto& [id, s] : surfaces_) destroy(s);
        surfaces_.clear();
        for (auto& [id, s] : evicted_) destroy(s);
        evicted_.clear();
        if (held_) CVPixelBufferRelease(held_);
        held_ = nullptr;
    }

    Device& dev_;
    HardwareSinkOptions o_;
    Converter convert_;
    VTCompressionSessionRef session_ = nullptr;
    CVPixelBufferPoolRef pool_ = nullptr;  // the session's
    CFStringRef primaries_ = nullptr, transfer_ = nullptr, matrix_ = nullptr;
    std::vector<CFStringRef> keys_;  // the compression properties set on the session, in order
    std::unique_ptr<BitstreamOutput> out_;
    std::unordered_map<uint32_t, Surface> surfaces_;  // by IOSurfaceID; recording thread only
    std::unordered_map<uint32_t, Surface> evicted_;   // taken back in the open encoder, destroyed once it is submitted
    Open open_, deferred_;
    CVPixelBufferRef held_ = nullptr;  // ReuseBeforeRelease's one surface
    uint64_t recorded_ = 0, submitted_ = 0;
    bool finished_ = false;
    mutable std::mutex m_;
    std::condition_variable cv_;
    uint64_t delivered_ = 0;
    SinkStats stats_;
    std::string error_;
};

}  // namespace

namespace testing {

std::map<std::string, std::string> encoderSessionProperties(const FrameSink& sink) {
    const auto* vt = dynamic_cast<const VtSink*>(&sink);
    return vt ? vt->readBack() : std::map<std::string, std::string>{};
}

}  // namespace testing

std::unique_ptr<FrameSink> createVtSink(Device& dev, const HardwareSinkOptions& o, std::string* error) {
    auto s = std::make_unique<VtSink>(dev, o);
    if (s->ok()) return s;
    if (error) *error = s->error();
    return nullptr;
}

}  // namespace palladion::media
