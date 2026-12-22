// Where a hardware sink's bitstream goes: one MP4 through the muxer (mux.h), or a file for each of its parts
// (HardwareSinkOptions::parts).
#pragma once

#include "palladion/media/process.h"
#include "palladion/media/sink.h"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace palladion::media {

class BitstreamOutput {
public:
    // Null, with the reason in *error, when the muxer cannot be started.
    static std::unique_ptr<BitstreamOutput> open(const HardwareSinkOptions&, std::string* error);
    ~BitstreamOutput();
    BitstreamOutput(const BitstreamOutput&) = delete;
    BitstreamOutput& operator=(const BitstreamOutput&) = delete;

    // Whether `frame` (from 0) opens a part, so must be a key frame that refers to nothing before it. Any thread.
    bool startsPart(uint64_t frame) const;
    // One frame's bytes in Annex B form, in frame order. False once the output has failed.
    bool write(std::vector<uint8_t> frame);
    // False if the output failed or ends inside a part.
    bool close();
    std::string diagnostics() const;

private:
    BitstreamOutput() = default;
    std::unique_ptr<ChildProcess> mux_;
    std::vector<StreamPart> parts_;
    std::vector<uint64_t> starts_;
    std::function<void(size_t)> written_;
    size_t part_ = 0;       // the one being written
    uint64_t inPart_ = 0;   // its frames written
    std::FILE* file_ = nullptr;
    std::string error_;
};

}  // namespace palladion::media
