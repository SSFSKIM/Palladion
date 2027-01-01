// LoopFile (loop_encoder.h): one file from the segments of several streams.
#include "mux.h"
#include "palladion/media/loop_encoder.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace palladion::media {

struct LoopFile::Impl {
    struct Segment {
        std::vector<uint8_t> held;  // written before its turn
        bool claimed = false, ended = false;
    };
    VideoFormat format;
    std::unique_ptr<ChildProcess> mux;
    std::mutex muxM;  // before m; held while the muxer takes bytes, which can wait for it
    mutable std::mutex m;
    std::vector<Segment> segments;
    size_t turn = 0;  // the first segment not ended: its pictures go straight to the muxer
    size_t ended = 0;
    uint64_t heldBytes = 0, mostHeld = 0;
    bool stopped = false, closed = false;  // the muxer reads no more; the file is closed, well or not
    std::string failure;

    // Under muxM.
    bool put(std::vector<uint8_t> bytes) {
        if (!bytes.empty() && !mux->write(std::move(bytes))) {
            std::lock_guard l(m);
            stopped = true;
            if (failure.empty()) failure = "the muxer stopped reading: " + mux->diagnostics();
        }
        std::lock_guard l(m);
        return !stopped;
    }
};

LoopFile::LoopFile(std::unique_ptr<Impl> i) : impl_(std::move(i)) {}
LoopFile::~LoopFile() = default;

std::shared_ptr<LoopFile> LoopFile::create(const std::string& ffmpeg, const VideoFormat& format, const std::string& output,
                                           uint32_t segments, std::string* error) {
    std::string why = validate(format);
    if (why.empty() && !segments) why = "a file has at least one segment";
    // ffmpeg copies a stream without the boxes that name a PQ video's display (mp4.h writes them).
    if (why.empty() && format.output == ir::OutputTransform::Pq) why = "a file in PQ is made of its chunks (assembly.h)";
    auto i = std::make_unique<Impl>();
    if (why.empty()) i->mux = startMp4Muxer(ffmpeg, format, output, &why);
    if (!i->mux) {
        if (error) *error = why;
        return nullptr;
    }
    i->format = format;
    i->segments.resize(segments);
    return std::shared_ptr<LoopFile>(new LoopFile(std::move(i)));
}

std::string LoopFile::claim(uint32_t segment, const VideoFormat& format) {
    std::lock_guard l(impl_->m);
    if (segment >= impl_->segments.size()) return "the file has no segment " + std::to_string(segment);
    const VideoFormat& f = impl_->format;
    if (format.width != f.width || format.height != f.height ||
        uint64_t(format.rate.num) * f.rate.den != uint64_t(f.rate.num) * format.rate.den)
        return "the file's pictures have another size or rate";
    if (format.codec != f.codec) return "the file's pictures are coded otherwise";
    if (format.output != f.output) return "the file's samples are of another output";
    if (format.bits != f.bits) return "the file's samples have another number of bits";
    Impl::Segment& s = impl_->segments[segment];
    if (std::exchange(s.claimed, true) || s.ended) return "segment " + std::to_string(segment) + " has had its writer";
    return {};
}

bool LoopFile::write(uint32_t segment, std::vector<uint8_t> bytes) {
    Impl& f = *impl_;
    {
        std::lock_guard l(f.m);
        if (!f.segments.at(segment).claimed || f.segments[segment].ended) return false;
        if (segment != f.turn) {
            f.mostHeld = std::max(f.mostHeld, f.heldBytes += bytes.size());
            auto& held = f.segments[segment].held;
            held.insert(held.end(), bytes.begin(), bytes.end());
            return !f.stopped;
        }
    }
    // Its turn, which only its own end() passes on. What it wrote before its turn went in as the turn came.
    std::lock_guard l(f.muxM);
    return f.put(std::move(bytes));
}

bool LoopFile::end(uint32_t segment, const std::string& failure) {
    Impl& f = *impl_;
    std::lock_guard mux(f.muxM);
    std::unique_lock l(f.m);
    if (!f.segments.at(segment).claimed || f.segments[segment].ended) return false;
    f.segments[segment].ended = true;
    ++f.ended;
    if (f.failure.empty() && !failure.empty()) f.failure = "segment " + std::to_string(segment) + ": " + failure;
    while (f.turn < f.segments.size() && f.segments[f.turn].ended) {
        if (++f.turn == f.segments.size()) break;
        std::vector<uint8_t> bytes = std::exchange(f.segments[f.turn].held, {});
        f.heldBytes -= bytes.size();
        l.unlock();  // the segment whose turn it is now waits for muxM, so its later pictures follow these
        f.put(std::move(bytes));
        l.lock();
    }
    if (f.ended == f.segments.size()) {
        l.unlock();
        const bool well = f.mux->close();
        l.lock();
        if (!well && f.failure.empty()) f.failure = "the muxer did not end cleanly: " + f.mux->diagnostics();
        f.closed = true;
    }
    return !f.stopped;
}

bool LoopFile::finished() const {
    std::lock_guard l(impl_->m);
    return impl_->closed && impl_->failure.empty();
}
std::string LoopFile::failure() const {
    std::lock_guard l(impl_->m);
    return impl_->failure;
}
uint64_t LoopFile::mostHeldBytes() const {
    std::lock_guard l(impl_->m);
    return impl_->mostHeld;
}

}  // namespace palladion::media
