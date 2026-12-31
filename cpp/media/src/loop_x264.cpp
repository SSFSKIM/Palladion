// The frame loop's x264 sink (loop_x264.h): the same IOSurfaces as VideoToolbox's, read by the processor where the GPU wrote
// them. The memory is one, so no frame is copied to get there.
//
// x264 copies a picture as it is given one, so a surface goes back as soon as that call returns, and no picture that x264
// holds keeps one. The stream is coded on a thread of the sink's and on x264's own; commit() only queues.
#include "loop_x264.h"

#include "loop_parts.h"
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/import.h"
#include "x264_stream.h"

#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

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

// How long drain() waits for a surface to come back: past it the stream has stopped.
constexpr auto kReleaseBound = std::chrono::seconds(10);

uint32_t keyInterval(const LoopEncoderOptions& o) {
    return o.keyframeInterval ? o.keyframeInterval : std::max(1u, 2 * o.format.rate.num / o.format.rate.den);
}

struct Slot {
    IOSurfaceRef memory = nullptr;
    std::shared_ptr<gpu::Surface> surface;
};

class X264LoopEncoder final : public LoopEncoder {
public:
    explicit X264LoopEncoder(const LoopEncoderOptions& o) : options(o), interval(keyInterval(o)) {}
    ~X264LoopEncoder() override {
        for (Slot& s : slots) {
            s.surface.reset();
            if (s.memory) CFRelease(s.memory);
        }
    }
    // Nothing opens beside it: x264 takes some milliseconds, at the start of each stream and on its thread.
    std::string opened() override { return {}; }
    bool ready() const override { return true; }
    std::string refused() const override { return {}; }
    LoopEncoderOpening opening() const override { return opening_; }
    const VideoFormat& format() const override { return options.format; }
    uint32_t ring() const override { return uint32_t(slots.size()); }

    std::string open(gpu::Device& d) {
        const auto start = Clock::now();
        slots.resize(std::max(options.ring, 1u));
        for (size_t i = 0; i < slots.size(); ++i)
            if (std::string why = openSlot(d, slots[i], i); !why.empty()) return why;
        opening_.surfacesNs = opening_.readyNs = since(start);
        return {};
    }
    // One sink at a time.
    bool begin() {
        std::lock_guard l(m_);
        return !std::exchange(busy_, true);
    }
    void end() {
        std::lock_guard l(m_);
        busy_ = false;
    }

    const LoopEncoderOptions options;
    const uint32_t interval;  // frames between key frames
    std::vector<Slot> slots;  // fixed from open()

private:
    std::string openSlot(gpu::Device& d, Slot& s, size_t i) {
        const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
        CFDictionaryRef none = CFDictionaryCreate(kCFAllocatorDefault, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                  &kCFTypeDictionaryValueCallBacks);
        const void* values[] = {none, kCFBooleanTrue};
        CFDictionaryRef asked = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                                                   &kCFTypeDictionaryValueCallBacks);
        CVPixelBufferRef buffer = nullptr;
        const CVReturn r = CVPixelBufferCreate(kCFAllocatorDefault, options.format.width, options.format.height,
                                               kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, asked, &buffer);
        CFRelease(asked), CFRelease(none);
        if (r != kCVReturnSuccess || !buffer) return "CVPixelBufferCreate failed: " + std::to_string(int(r));
        if (IOSurfaceRef io = CVPixelBufferGetIOSurface(buffer))
            s.memory = static_cast<IOSurfaceRef>(const_cast<void*>(CFRetain(io)));
        CVPixelBufferRelease(buffer);
        if (!s.memory) return "a pixel buffer has no IOSurface";
        gpu::ImportedSurface x = gpu::importSurface(d, s.memory, "x264 ring " + std::to_string(i));
        if (!x.surface)
            return "surface " + std::to_string(i) + " of the encoder's ring of " + std::to_string(slots.size()) +
                   " was refused" + (x.what.empty() ? " (the surface budget)" : ": " + x.what);
        s.surface = std::move(x.surface);
        return {};
    }

    LoopEncoderOpening opening_;
    std::mutex m_;
    bool busy_ = false;
};

class X264LoopSink final : public LoopEncoderSink {
public:
    X264LoopSink(std::shared_ptr<X264LoopEncoder> e, const LoopEncoderSinkOptions& o)
        : encoder_(std::move(e)), shared_(o.file != nullptr), segment_(o.segment), parts_(o.parts, o.growing), tap_(o.bytes),
          written_(o.written),
          stream_(encoder_->options.format, encoder_->options.qp,
                  {[this](std::span<const uint8_t> b, bool coded) { return putOut(b, coded); },
                   [this] {
                       if (written_) written_(writing_);
                       ++writing_;
                   }}) {}
    ~X264LoopSink() override { finish(); }

    // Takes the encoder and the file. Empty, or why it was refused: the sink then does nothing.
    std::string start(const LoopEncoderSinkOptions& o) {
        const bool none = !o.file && o.output.empty();
        if (none && !o.bytes) return "neither a file nor `bytes` takes the stream";
        for (const uint32_t n : o.parts)
            if (!n) return "a part has no frames";
        if (!encoder_->begin()) return "the encoder serves another sink";
        std::string why;
        file_ = o.file;
        if (!file_ && !none) file_ = LoopFile::create(o.ffmpeg, encoder_->format(), o.output, 1, &why);
        if (why.empty() && file_) why = file_->claim(o.segment, encoder_->format());
        if (!why.empty()) {
            encoder_->end();
            return why;
        }
        coder_ = std::thread([this] { code(); });
        finished_ = false;  // once there is a thread to wait for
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
        const bool ours = o.surface >= 0 && size_t(o.surface) < encoder_->slots.size();
        bool good = false;
        {
            std::lock_guard l(m_);
            if (!failure_.empty()) {
            } else if (o.position != next_) {
                failure_ = "position " + std::to_string(o.position) + " was committed where " + std::to_string(next_) + " was next";
            } else if (!ours) {
                failure_ = "position " + std::to_string(o.position) + " came with no surface of the encoder's ring";
            } else if (encoder_->slots[size_t(o.surface)].surface->state() != gpu::SurfaceState::ConsumerHeld) {
                failure_ = "position " + std::to_string(o.position) +
                           " came with a surface its frame did not write (does its graph have an engine.out.surface root?)";
            } else if (const auto all = parts_.frames(); all && o.count > *all - next_) {
                failure_ = "position " + std::to_string(o.position) + " runs past the last part's end, " + std::to_string(*all);
            }
            next_ += o.count;
            good = failure_.empty() && !finishing_;
        }
        if (!ours) return;
        const uint32_t index = uint32_t(o.surface);
        if (!good) return free(index);
        // One picture with its repeats; more only for a run over a cut, or where every frame is coded.
        const bool repeats = encoder_->options.repeats;
        const bool same = repeats && ((o.frameKey && o.frameKey == shownKey_) || (o.rows && shownRows_ && *o.rows == *shownRows_));
        bool needed = false;  // the surface's picture, by a job of the queue
        for (uint32_t at = 0, count = 0; at < o.count; at += count) {
            const uint32_t first = o.position + at;
            const auto [end, cut] = parts_.of(first);
            count = std::min({o.count - at, repeats ? UINT32_MAX : 1u, end - first});
            const bool key = first == 0 || cut || first - key_ >= encoder_->interval;
            Job j{index, count, false, first + count == end, key, !at && !key && same};
            if (key) key_ = first;
            j.last = !j.equal && at + count == o.count;
            needed |= !j.equal;
            std::lock_guard l(m_);
            stats_.equal += j.equal;
            queue_.push_back(j);
            stats_.mostQueued = std::max(stats_.mostQueued, uint32_t(queue_.size()));
            work_.notify_one();
        }
        shownKey_ = o.frameKey, shownRows_ = o.rows;
        if (!needed) free(index);
    }

    bool drain() override {
        std::unique_lock l(m_);
        const uint64_t before = released_;
        freed_.wait_for(l, kReleaseBound, [&] { return released_ != before || (queue_.empty() && !coding_); });
        return released_ != before;
    }

    std::uint32_t finish() override {
        {
            std::lock_guard l(m_);
            if (finished_) return uint32_t(stats_.frames);
            finishing_ = true;
            work_.notify_one();
        }
        coder_.join();
        if (file_) file_->end(segment_, failure());
        std::lock_guard l(m_);
        // A job stopped before its first picture leaves the muxer nothing to make a file of, which is no failure. A shared
        // file's failure is the caller's to ask for: this stream may be good.
        if (file_ && !shared_ && next_ && failure_.empty()) failure_ = file_->failure();
        finished_ = true;
        encoder_->end();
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
    struct Job {
        uint32_t index = 0, count = 1;  // the slot, and the frames its picture stands for
        bool last = false;              // the surface goes back once this was read
        bool ends = false;              // its part
        bool key = false;               // a stream can begin with it
        bool equal = false;             // `count` more of the picture before it: no surface is read
    };

    // The coding thread. After a failure it still takes what comes, so that every surface comes back, and codes nothing more.
    void code() {
        const auto say = [&](const std::string& why) {
            if (why.empty()) return true;
            std::lock_guard l(m_);
            if (failure_.empty()) failure_ = why;
            return false;
        };
        bool good = say(stream_.open());
        while (true) {
            Job j;
            {
                const auto t = Clock::now();
                std::unique_lock l(m_);
                coding_ = false;
                freed_.notify_all();
                work_.wait(l, [&] { return !queue_.empty() || finishing_; });
                stats_.waitNs += since(t);
                if (queue_.empty()) break;
                j = queue_.front();
                queue_.pop_front();
                coding_ = true;
                good &= failure_.empty();
            }
            const auto t = Clock::now();
            const uint64_t cpu = threadCpu();
            std::string why;
            if (good) why = j.equal ? stream_.more(j.count) : coded(j);
            if (j.last) free(j.index);
            if (good && why.empty() && j.ends) why = stream_.endPart();
            good &= say(why);
            std::lock_guard l(m_);
            stats_.submitNs += since(t);
            stats_.submitCpuNs += threadCpu() - cpu;
        }
        if (good && next_) say(stream_.finish());
        std::lock_guard l(m_);
        stats_.collectCpuNs = threadCpu();
    }

    std::string coded(const Job& j) {
        IOSurfaceRef io = encoder_->slots[j.index].memory;
        if (const IOReturn r = IOSurfaceLock(io, kIOSurfaceLockReadOnly, nullptr); r != kIOReturnSuccess)
            return "IOSurfaceLock failed: " + std::to_string(r);
        const auto plane = [&](size_t p) { return static_cast<const uint8_t*>(IOSurfaceGetBaseAddressOfPlane(io, p)); };
        std::string why = stream_.encode({plane(0), IOSurfaceGetBytesPerRowOfPlane(io, 0), plane(1), IOSurfaceGetBytesPerRowOfPlane(io, 1)},
                                         j.key, j.count);
        IOSurfaceUnlock(io, kIOSurfaceLockReadOnly, nullptr);
        std::lock_guard l(m_);
        stats_.cpuFrameBytes += encoder_->format().nv12Bytes(encoder_->format().width);
        return why;
    }

    // One frame's bytes, on the coding thread.
    bool putOut(std::span<const uint8_t> bytes, bool coded) {
        if (tap_) tap_(writing_, bytes);
        const bool ok = !file_ || file_->write(segment_, {bytes.begin(), bytes.end()});
        std::lock_guard l(m_);
        if (ok) ++stats_.frames, stats_.coded += coded, stats_.bitstreamBytes += bytes.size();
        else if (failure_.empty()) failure_ = file_->failure();
        return ok;
    }

    // The surface first, then the ring's wake: an attempt that takes it finds it free. One its frame never gave is not this
    // sink's to give back.
    void free(uint32_t index) {
        if (!encoder_->slots[index].surface->released()) return;
        std::function<void(std::uint32_t)> wake;
        {
            std::lock_guard l(m_);
            ++released_;
            wake = wake_;
        }
        freed_.notify_all();
        if (wake) wake(index);
    }

    const std::shared_ptr<X264LoopEncoder> encoder_;
    std::shared_ptr<LoopFile> file_;  // fixed from start(), as the options below; null: `bytes` alone
    const bool shared_;
    const uint32_t segment_;
    LoopParts parts_;
    const std::function<void(uint32_t, std::span<const uint8_t>)> tap_;
    const std::function<void(uint32_t)> written_;
    X264Stream stream_;     // the coding thread's
    uint32_t writing_ = 0;  // the same: the part it is in
    mutable std::mutex m_;
    std::condition_variable work_, freed_;
    std::function<void(std::uint32_t)> wake_;
    std::deque<Job> queue_;
    uint32_t next_ = 0;
    // The committer's own: the first frame of the last key picture, and the last picture as its commit gave it.
    uint32_t key_ = 0;
    uint64_t shownKey_ = 0;
    std::shared_ptr<const render::loop::RowHashes> shownRows_;
    uint64_t released_ = 0;
    bool coding_ = false, finishing_ = false, finished_ = true;
    std::string failure_;
    LoopEncoderStats stats_;
    std::thread coder_;  // last: it uses all of the above
};

}  // namespace

std::string x264StreamSettings(const LoopEncoderOptions& o) {
    return "loop/1 " + x264Settings(o.qp) + " key " + std::to_string(keyInterval(o)) + (o.repeats ? " repeats" : " every");
}

std::shared_ptr<LoopEncoder> createX264LoopEncoder(gpu::Device& d, const LoopEncoderOptions& o, std::string* error) {
    auto e = std::make_shared<X264LoopEncoder>(o);
    if (std::string why = e->open(d); why.empty()) return e;
    else if (error) *error = why;
    return nullptr;
}

std::shared_ptr<LoopEncoderSink> createX264LoopSink(std::shared_ptr<LoopEncoder> encoder, const LoopEncoderSinkOptions& o,
                                                    std::string* error) {
    auto sink = std::make_shared<X264LoopSink>(std::static_pointer_cast<X264LoopEncoder>(std::move(encoder)), o);
    std::string why = sink->start(o);
    if (why.empty()) return sink;
    if (error) *error = why;
    return nullptr;
}

}  // namespace palladion::media
