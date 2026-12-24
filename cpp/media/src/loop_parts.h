// A stream's parts (LoopEncoderSinkOptions::parts), as both encoders' sinks count through them. All of them may be there
// from the start, or come while the first are being made.
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <vector>

namespace palladion::media {

class LoopParts {
public:
    LoopParts(const std::vector<uint32_t>& frames, bool growing) : growing_(growing), any_(growing || !frames.empty()) {
        for (const uint32_t n : frames) put(n);
    }

    // From any thread, before the job has a position of it.
    void add(uint32_t frames) {
        if (!growing_ || !frames) throw std::logic_error("a part of no frames, or of a stream whose parts are all there");
        std::lock_guard l(m_);
        put(frames);
    }

    // The frames of the parts so far. Nothing where the stream is one part of any length.
    std::optional<uint32_t> frames() const {
        std::lock_guard l(m_);
        return any_ ? std::optional(ends_.empty() ? 0 : ends_.back()) : std::nullopt;
    }
    struct Part {
        uint32_t end = UINT32_MAX;  // the first frame after it
        bool cut = false;           // a frame is its first: it starts here
    };
    // The part of `frame`, for frames in order; the committer's own.
    Part of(uint32_t frame) {
        if (!any_) return {};
        std::lock_guard l(m_);
        const bool cut = frame == (at_ ? ends_[at_ - 1] : 0);
        if (cut) ++at_;
        return {ends_[at_ - 1], cut};
    }

private:
    void put(uint32_t frames) { ends_.push_back((ends_.empty() ? 0 : ends_.back()) + frames); }

    const bool growing_, any_;
    mutable std::mutex m_;
    std::vector<uint32_t> ends_;  // the frame after each part's last
    size_t at_ = 0;               // parts begun
};

}  // namespace palladion::media
