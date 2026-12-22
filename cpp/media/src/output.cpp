#include "output.h"

#include "mux.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace palladion::media {

std::unique_ptr<BitstreamOutput> BitstreamOutput::open(const HardwareSinkOptions& o, std::string* error) {
    std::unique_ptr<BitstreamOutput> out(new BitstreamOutput);
    if (o.parts.empty()) {
        out->mux_ = startMp4Muxer(o.ffmpeg, o.format, o.output, error);
        return out->mux_ ? std::move(out) : nullptr;
    }
    uint64_t at = 0;
    for (const StreamPart& p : o.parts) {
        if (p.frames == 0) {
            if (error) *error = "a part has no frames: " + p.output;
            return nullptr;
        }
        out->starts_.push_back(at);
        at += p.frames;
    }
    out->parts_ = o.parts;
    out->written_ = o.written;
    return out;
}

BitstreamOutput::~BitstreamOutput() {
    if (file_) std::fclose(file_);
}

bool BitstreamOutput::startsPart(uint64_t frame) const {
    return std::binary_search(starts_.begin(), starts_.end(), frame);
}

bool BitstreamOutput::write(std::vector<uint8_t> frame, bool key) {
    if (mux_) return mux_->write(std::move(frame));
    if (!error_.empty()) return false;
    if (part_ == parts_.size()) {
        error_ = "more frames than the parts hold";
        return false;
    }
    const StreamPart& p = parts_[part_];
    if (inPart_ == 0 && !key) {
        error_ = "the encoder gave no key frame to open " + p.output;
        return false;
    }
    if (!file_) file_ = std::fopen(p.output.c_str(), "wbe");
    bool ok = file_ && std::fwrite(frame.data(), 1, frame.size(), file_) == frame.size();
    const bool last = ok && ++inPart_ == p.frames;
    if (last) {
        ok = std::fclose(file_) == 0;
        file_ = nullptr;
    }
    if (!ok) {
        error_ = "writing " + p.output + " failed: " + std::strerror(errno);
        return false;
    }
    if (last) {
        inPart_ = 0;
        const size_t done = part_++;
        if (written_) written_(done);
    }
    return true;
}

bool BitstreamOutput::close() {
    if (mux_) return mux_->close();
    if (error_.empty() && inPart_ != 0)
        error_ = "the output ends at frame " + std::to_string(inPart_) + " of " + std::to_string(parts_[part_].frames) +
                 " of " + parts_[part_].output;
    return error_.empty();
}

std::string BitstreamOutput::diagnostics() const { return mux_ ? mux_->diagnostics() : error_; }

}  // namespace palladion::media
