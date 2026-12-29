// Reading a locked clip's frames (C7 D10), by the pinned ffmpeg in a process of its own: a file that crashes a decoder
// ends that process and nothing else. No device: whoever draws the clip uploads the planes and converts them (conform.h
// says to what).
#pragma once

#include "palladion/media/conform.h"
#include "palladion/media/process.h"
#include "palladion/media/video.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace palladion::media {

// What a clip's file holds. Its frames are the ones that are shown, in the order they are.
struct ClipFile {
    std::string file;
    uint32_t width = 0, height = 0;
    int bits = 8;  // of the planes read() gives: 8, or 10 for a deeper file
    bool halfAcross = true, halfDown = true;  // its colour has half of the samples (ClipPlanes)
    bool rgb = false;    // it holds red, green and blue: read() gives green, blue and red
    bool alpha = false;  // it has one, which read() gives; whoever sets it to false has the picture without
    std::string codec;   // as ffprobe calls it
    int64_t frames = 0;
    Rate rate;
    std::vector<double> times;  // each frame's, in the file's own clock, seconds
    bool even = true;           // frame n is at n / rate after the first, near enough to name it so
    uint8_t turned = 0;         // quarter turns clockwise after which the picture is upright; read() gives it as it lies in the file
    // Bytes of one frame, its rows without padding.
    uint64_t frameBytes() const;
};
// Reads the file's index, decoding nothing. Nothing, with the reason, for a file without video, or to be shown turned by less
// than a quarter. The alpha of an HEVC file is known to its decoder alone, and is not said here.
std::optional<ClipFile> openClip(const std::string& file, std::string* error,
                                 const std::string& ffprobe = pinnedTool("ffprobe"));

struct ClipFrame {
    ClipPlanes planes;  // into `bytes`
    std::shared_ptr<const uint8_t[]> bytes;
    uint64_t size = 0;  // of `bytes`
};

// One reader's place in a clip. Any number may read one file at once, each with a decoder of its own; one cursor is one
// thread's at a time. It keeps no frame it has given: what is held, and for how long, is the caller's.
class ClipCursor {
public:
    enum class Decoder { Processor, Device };  // Device: this machine's own for video, where it has one that reads the file
    explicit ClipCursor(ClipFile clip, std::string ffmpeg = pinnedTool("ffmpeg"));
    ClipCursor(ClipFile clip, std::string ffmpeg, Decoder);

    // Where a file is read when nobody says: a picture larger than 1920x1080 of a codec whose decoders all give the same bytes, by the
    // device, which spares most of the processor's work; a smaller one is there sooner without. A device that
    // has failed once is left aside by whoever doesn't ask for it.
    static Decoder decoderOf(const ClipFile&);

    // The clip's frame `n`. The next one is read as fast as it is decoded; a short way on reads past those between; any
    // other place starts a decoder there (tens of milliseconds). Blocks on the decoder's process and on nothing of ours.
    bool read(int64_t n, ClipFrame* out, std::string* error);

private:
    bool readOn(int64_t n, ClipFrame* out, std::string* error);
    bool seek(int64_t n, std::string* error);
    bool failed(int64_t n, std::string* error);
    ClipFile clip_;
    std::string ffmpeg_;
    std::unique_ptr<ChildReader> child_;
    int64_t next_ = 0;  // the frame the child gives next
    Decoder decoder_;   // the processor from the first time that the device's fails
    bool gave_ = false;  // the device's has given a frame
    std::vector<uint8_t> scratch_;
    std::shared_ptr<class Spare> spare_;  // the memory of frames that nobody holds any more
};

}  // namespace palladion::media
