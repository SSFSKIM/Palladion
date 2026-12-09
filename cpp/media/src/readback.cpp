// The readback sink (frames to the CPU, then to the ffmpeg binary over a pipe) and the raw-frame sink (frames to a
// callback). Both read a rotation of readback buffers on the recording thread: a buffer is read when its turn comes
// round again, by which time the renderer's own frame slots have waited for it, and at finish().
#include "convert.h"
#include "palladion/media/process.h"
#include "palladion/media/sink.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace palladion::media {

using namespace palladion::rhi;

namespace {

std::atomic<uint64_t> gFrameBytesReadOnCpu{0};

class ReadbackSink final : public FrameSink {
public:
    using Consumer = std::function<bool(uint64_t frame, std::span<const uint8_t>)>;

    ReadbackSink(Device& dev, const VideoFormat& format, FrameLayout layout, uint32_t buffers, Consumer consume)
        : dev_(dev), format_(format), consume_(std::move(consume)) {
        if (std::string why = validate(format); !why.empty()) {
            error_ = why;
            return;
        }
        frameBytes_ = layout == FrameLayout::Nv12 ? format.nv12Bytes(format.width) : uint64_t(format.width) * 4 * format.height;
        // copyTextureToBuffer writes rows 256-byte aligned; the CPU packs them.
        rowPitch_ = layout == FrameLayout::Nv12 ? format.width : (format.width * 4 + 255) / 256 * 256;
        const uint64_t size = layout == FrameLayout::Nv12 ? frameBytes_ : uint64_t(rowPitch_) * format.height;
        if (layout == FrameLayout::Nv12) {
            convert_ = std::make_unique<Converter>(dev, format, format.width);
            if (!convert_->ok()) {
                error_ = convert_->error;
                return;
            }
        }
        slots_.resize(std::max(buffers, 1u));
        for (Slot& s : slots_) {
            // The conversion writes NV12 straight into the readback buffer.
            const uint32_t usage = kBufReadback | (layout == FrameLayout::Nv12 ? kBufStorage : kBufCopyDst);
            s.buffer = dev.createBuffer({size, usage, "media readback"});
            if (s.buffer && convert_) s.group = convert_->buffer(s.buffer);
            if (!s.buffer || (convert_ && !s.group)) {
                error_ = "the readback buffers could not be created";
                return;
            }
        }
        if (layout == FrameLayout::Rgba8 && rowPitch_ != format.width * 4) packed_.resize(frameBytes_);
    }

    ~ReadbackSink() override {
        for (Slot& s : slots_) {
            if (s.group) dev_.destroy(s.group);
            if (s.buffer) dev_.destroy(s.buffer);
        }
    }

    bool ok() const { return error_.empty(); }
    const VideoFormat& format() const override { return format_; }

    bool record(CommandEncoder& enc, Texture& src) override { return recordFrame(enc, src); }

    void submitted(SubmitSerial serial) override {
        if (!open_) return;
        open_->serial = serial;
        open_ = nullptr;
        if (convert_) convert_->submitted();
    }

    bool finish() override {
        if (finished_) return error_.empty();
        finished_ = true;
        // The oldest frame first: the rotation's next slot, then round.
        for (size_t i = 0; i < slots_.size(); ++i) drain(slots_[(next_ + i) % slots_.size()]);
        return error_.empty();
    }

    SinkStats stats() const override { return stats_; }
    std::string error() const override { return error_; }

private:
    struct Slot {
        Buffer* buffer = nullptr;
        BindGroup* group = nullptr;
        SubmitSerial serial = 0;  // the submission that last wrote it, not yet read (0: nothing to read)
        uint64_t frame = 0;
    };

    bool recordFrame(CommandEncoder& enc, Texture& src) {
        if (!error_.empty() || finished_) return false;
        if (std::string why = checkFinalTarget(src, format_, !convert_); !why.empty()) {
            error_ = why;
            return false;
        }
        Slot& s = slots_[next_ % slots_.size()];
        drain(s);
        if (!error_.empty()) return false;
        if (convert_) {
            if (!convert_->recordBuffer(enc, src, s.group)) {
                error_ = "the encoder refused the conversion pass";
                return false;
            }
        } else {
            enc.copyTextureToBuffer(&src, s.buffer, 0, rowPitch_);
        }
        s.frame = next_++;
        open_ = &s;
        return true;
    }

    // Reads a slot's frame, if it holds one, and passes it on.
    void drain(Slot& s) {
        if (!s.serial) return;
        const SubmitSerial serial = s.serial;
        s.serial = 0;
        try {
            dev_.wait(serial);  // done already in steady state: the renderer's frame slots waited for it
        } catch (const SubmissionFailed& e) {  // C1 K2.g: nothing of the frame is delivered, and the stream fails
            if (error_.empty()) error_ = "frame " + std::to_string(s.frame) + ": " + e.what();
            return;
        }
        const auto* p = static_cast<const uint8_t*>(dev_.mapRead(s.buffer));
        if (!p) {
            error_ = "a readback buffer could not be mapped";
            return;
        }
        gFrameBytesReadOnCpu += frameBytes_;
        std::span<const uint8_t> bytes(p, frameBytes_);
        if (!packed_.empty()) {
            const uint32_t row = format_.width * 4;
            for (uint32_t y = 0; y < format_.height; ++y) std::memcpy(packed_.data() + uint64_t(y) * row, p + uint64_t(y) * rowPitch_, row);
            bytes = packed_;
        }
        stats_.cpuFrameBytes += frameBytes_;
        if (!error_.empty()) return;
        if (!consume_(s.frame, bytes)) {
            if (error_.empty()) error_ = "frame " + std::to_string(s.frame) + " could not be delivered";
            return;
        }
        ++stats_.frames;
    }

    Device& dev_;
    VideoFormat format_;
    Consumer consume_;
    std::unique_ptr<Converter> convert_;
    std::vector<Slot> slots_;
    std::vector<uint8_t> packed_;
    uint64_t frameBytes_ = 0;
    uint32_t rowPitch_ = 0;
    uint64_t next_ = 0;
    Slot* open_ = nullptr;
    bool finished_ = false;
    SinkStats stats_;
    std::string error_;
};

// The readback sink: NV12 frames to the ffmpeg binary, which encodes and writes the file.
class FfmpegSink final : public FrameSink {
public:
    FfmpegSink(Device& dev, const ReadbackSinkOptions& o) : format_(o.format) {
        if (std::string why = validate(o.format); !why.empty()) {
            error_ = why;
            return;
        }
        const bool nv12 = o.layout == FrameLayout::Nv12;
        std::vector<std::string> args = {"-hide_banner", "-nostats", "-loglevel", "error", "-y",
                                          "-f", "rawvideo", "-pix_fmt", nv12 ? "nv12" : "rgba",
                                          "-s", std::to_string(o.format.width) + "x" + std::to_string(o.format.height),
                                          "-framerate", o.format.rate.str()};
        // The input is tagged as the output is: ffmpeg converts frames whose tags differ from the output's (an
        // untagged input's matrix and range included), and passes on only what the frames carry. RGB frames carry
        // the primaries and the transfer; a matrix and a range belong to Y'CbCr.
        std::vector<std::string> tags = ffmpegTagArgs();
        if (!nv12) tags.resize(4);
        args.insert(args.end(), tags.begin(), tags.end());
        for (const char* a : {"-i", "pipe:0"}) args.push_back(a);
        if (o.codecArgs.empty()) {
            // FFV1 version 3 holds 4:2:0 as planar; ffmpeg's NV12 to yuv420p is a repacking, so bit-exact.
            for (const char* a : {"-c:v", "ffv1", "-level", "3", "-pix_fmt", nv12 ? "yuv420p" : "bgra", "-f", "matroska"})
                args.push_back(a);
        } else {
            args.insert(args.end(), o.codecArgs.begin(), o.codecArgs.end());
        }
        args.insert(args.end(), tags.begin(), tags.end());
        args.push_back(o.output);
        child_ = ChildProcess::start(o.ffmpeg, args, &error_);
        if (!child_) return;
        sink_ = std::make_unique<ReadbackSink>(dev, o.format, o.layout, o.buffers,
                                               [this](uint64_t, std::span<const uint8_t> b) {
                                                   return child_->write(std::vector<uint8_t>(b.begin(), b.end()));
                                               });
        if (!sink_->ok()) error_ = sink_->error();
    }
    bool ok() const { return error_.empty(); }
    const VideoFormat& format() const override { return format_; }
    bool record(CommandEncoder& enc, Texture& src) override { return ok() && sink_->record(enc, src); }
    void submitted(SubmitSerial s) override { sink_->submitted(s); }
    bool finish() override {
        if (!sink_) return false;
        bool ok = sink_->finish();
        if (!ok) error_ = sink_->error();
        if (child_) {
            const bool exited = child_->close();
            if (!exited || !ok) error_ += (error_.empty() ? "" : "; ") + child_->diagnostics();
            ok = ok && exited;
        }
        return ok;
    }
    SinkStats stats() const override { return sink_ ? sink_->stats() : SinkStats{}; }
    std::string error() const override { return error_.empty() && sink_ ? sink_->error() : error_; }

private:
    VideoFormat format_;
    std::unique_ptr<ChildProcess> child_;
    std::unique_ptr<ReadbackSink> sink_;
    std::string error_;
};

}  // namespace

std::unique_ptr<FrameSink> createReadbackSink(Device& dev, const ReadbackSinkOptions& o, std::string* error) {
    auto s = std::make_unique<FfmpegSink>(dev, o);
    if (s->ok()) return s;
    if (error) *error = s->error();
    return nullptr;
}

std::unique_ptr<FrameSink> createRawSink(Device& dev, const RawSinkOptions& o, std::string* error) {
    if (!o.deliver) {
        if (error) *error = "a raw sink needs a deliver callback";
        return nullptr;
    }
    auto s = std::make_unique<ReadbackSink>(dev, o.format, o.layout, o.buffers,
                                            [deliver = o.deliver](uint64_t f, std::span<const uint8_t> b) {
                                                deliver(f, b);
                                                return true;
                                            });
    if (s->ok()) return s;
    if (error) *error = s->error();
    return nullptr;
}

uint64_t frameBytesReadOnCpu() { return gFrameBytesReadOnCpu.load(); }

}  // namespace palladion::media
