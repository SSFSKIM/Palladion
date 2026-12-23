// The frame loop's readback sinks (loop_sinks.h).
#include "palladion/media/loop_sinks.h"

#include "palladion/media/readback_args.h"

#include <mutex>
#include <utility>

namespace palladion::media {

uint64_t frameBytes(const VideoFormat& f, BytesLayout layout) {
    return layout == BytesLayout::Nv12 ? f.nv12Bytes(f.width) : uint64_t(f.width) * 4 * f.height;
}

namespace {

// What both sinks share: a bytes sink's contract (loop/sink.h) around one consumer of whole frames in position order.
class BytesSink : public render::loop::Sink {
public:
    BytesSink(const VideoFormat& format, BytesLayout layout) : frameBytes_(frameBytes(format, layout)), layout_(layout) {}

    std::uint32_t ring() const override { return 0; }
    bool readsBytes() const override { return true; }
    BytesLayout bytesLayout() const override { return layout_; }
    std::shared_ptr<gpu::Surface> surface(std::uint32_t) override { return nullptr; }
    void onRelease(std::function<void(std::uint32_t)>) override {}  // no surfaces: nothing is ever released

    void commit(const render::loop::Output& o) override {
        std::string why;
        {
            std::lock_guard l(m_);
            if (!failure_.empty() || finished_) return;  // a failed or finished stream takes nothing more
            if (o.position != next_)
                why = "position " + std::to_string(o.position) + " was committed where " + std::to_string(next_) +
                      " was next";
            else
                ++next_;  // committed from here, whether or not its I/O succeeds (loop/sink.h, 5 and 7)
        }
        const std::span<const std::byte> b = o.bytes ? o.bytes->bytes() : std::span<const std::byte>{};
        if (why.empty() && b.size() != frameBytes_)
            why = "position " + std::to_string(o.position) + ": its output holds " + std::to_string(b.size()) +
                  " bytes, and the sink's frames are " + std::to_string(frameBytes_);
        // The I/O, outside the sink's lock: failure() never waits behind a slow consumer.
        if (why.empty()) why = consume(o.position, {reinterpret_cast<const uint8_t*>(b.data()), b.size()});
        std::lock_guard l(m_);
        if (!why.empty()) failure_ = why;
    }

    bool drain() override { return false; }  // no surfaces, so nothing to release

    std::uint32_t finish() override {
        {
            std::lock_guard l(m_);
            if (finished_) return next_;
            finished_ = true;
        }
        const std::string why = close();
        std::lock_guard l(m_);
        if (failure_.empty() && !why.empty()) failure_ = why;
        return next_;
    }

    std::string failure() const override {
        std::lock_guard l(m_);
        return failure_;
    }

protected:
    // One frame's bytes to the consumer: empty, or why it failed.
    virtual std::string consume(uint32_t position, std::span<const uint8_t> bytes) = 0;
    // Ends the output: empty, or why it failed.
    virtual std::string close() = 0;

private:
    const uint64_t frameBytes_;
    const BytesLayout layout_;
    mutable std::mutex m_;
    uint32_t next_ = 0;  // positions committed, so the next one expected
    bool finished_ = false;
    std::string failure_;
};

class RawSink final : public BytesSink {
public:
    explicit RawSink(const LoopRawSinkOptions& o) : BytesSink(o.format, o.layout), deliver_(o.deliver) {}

private:
    std::string consume(uint32_t position, std::span<const uint8_t> bytes) override {
        if (deliver_(position, bytes)) return {};
        return "position " + std::to_string(position) + " could not be delivered";
    }
    std::string close() override { return {}; }
    std::function<bool(uint32_t, std::span<const uint8_t>)> deliver_;
};

class FfmpegSink final : public BytesSink {
public:
    FfmpegSink(const LoopReadbackSinkOptions& o, std::unique_ptr<ChildProcess> child)
        : BytesSink(o.format, o.layout), child_(std::move(child)) {}
    ~FfmpegSink() override { finish(); }  // a stream never finished still closes its pipe and waits for the child

private:
    std::string consume(uint32_t position, std::span<const uint8_t> bytes) override {
        // Until the child's pipe has taken the whole frame, so a frame the child never read is this position's failure
        // and not a later one's: the stream thread's back-pressure from a slow child, never a hook's.
        if (child_->writeThrough(bytes)) return {};
        return "position " + std::to_string(position) + ": ffmpeg stopped reading: " + child_->diagnostics();
    }
    std::string close() override {
        if (child_->close()) return {};
        return "ffmpeg did not end cleanly: " + child_->diagnostics();
    }
    std::unique_ptr<ChildProcess> child_;
};

}  // namespace

std::shared_ptr<render::loop::Sink> createLoopRawSink(const LoopRawSinkOptions& o, std::string* error) {
    // RGBA8 is any size's; what a video's rows need is NV12's and an encoder's.
    std::string why = o.layout == BytesLayout::Nv12 || o.format.bits != 8 ? validateEightBits(o.format) : std::string();
    if (why.empty() && (!o.format.width || !o.format.height)) why = "a frame has a width and a height";
    if (why.empty() && !o.deliver) why = "a raw sink needs a deliver callback";
    if (!why.empty()) {
        if (error) *error = why;
        return nullptr;
    }
    return std::make_shared<RawSink>(o);
}

std::shared_ptr<render::loop::Sink> createLoopReadbackSink(const LoopReadbackSinkOptions& o, std::string* error) {
    if (std::string why = validateEightBits(o.format); !why.empty()) {
        if (error) *error = why;
        return nullptr;
    }
    std::string why;
    auto child = ChildProcess::start(
        o.ffmpeg, readbackFfmpegArgs(o.format, o.layout == BytesLayout::Nv12, o.codecArgs, o.output), &why);
    if (!child) {
        if (error) *error = why;
        return nullptr;
    }
    return std::make_shared<FfmpegSink>(o, std::move(child));
}

}  // namespace palladion::media
