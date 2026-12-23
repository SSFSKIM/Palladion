// Final assembly (C7; root I5, Media): encoded chunks joined by stream copy, the sound mixed once, one file. No device,
// no daemon and no package: the caller says which files, where on the timeline, and at which rate.
#pragma once

#include "palladion/media/captions.h"
#include "palladion/media/process.h"
#include "palladion/media/video.h"

#include <cstdint>
#include <string>
#include <vector>

namespace palladion::media {

// A piece of recorded sound: any file the pinned ffmpeg decodes. Its first sample plays at `start` (`from` 0), rounded to the
// mix's 48 kHz sample; every whole frame at 24, 25, 30, 50 and 60 fps is one exactly.
struct Stem {
    std::string file;
    int64_t start = 0;                // Flicks from the video's first frame, >= 0
    int64_t from = 0;                 // Flicks of the file passed over: its sample there is the one that plays at `start`
    int64_t duration = 0;             // Flicks of it to play; 0: all that is left
    double gainDb = 0;                // on top of what the whole mix gets
    int64_t fadeIn = 0, fadeOut = 0;  // Flicks, linear
    std::string name;                 // for messages; `file` when empty
};

// The whole mix takes one gain to `loudness`, then a true-peak limiter: nothing in it moves against the rest. A mix
// with no measurable loudness takes none, and none takes more than `mostGainDb`, so a near-silent track is not raised into noise.
struct MixOptions {
    double loudness = -14;     // LUFS, integrated
    double truePeakDb = -1;    // dBTP, before the audio codec
    double mostGainDb = 30;
};

struct Mix {
    std::vector<float> samples;  // interleaved, 48 kHz
    uint32_t channels = 1;       // 2 when a stem has more than one
    double loudnessIn = -1e9, loudness = -1e9;  // LUFS before and after; -1e9 for silence
    double gainDb = 0;           // the one gain
    double limitedDb = 0;        // the most the limiter took, <= 0
    std::vector<double> played;  // seconds each stem's file had for its place
    uint64_t frames() const { return samples.size() / channels; }
};

// The mix of `stems` over `length` Flicks: exactly round(length x 48000) samples, whatever the stems hold; what a stem
// plays past the end is cut. False, with the reason, when a stem cannot be read.
bool mix(const std::vector<Stem>& stems, int64_t length, const MixOptions&, Mix* out, std::string* error,
         const std::string& ffmpeg = pinnedTool("ffmpeg"));

// Encodes a mix as the sound track assemble() copies: `output` ends in .m4a (AAC, for an .mp4) or .mka (FLAC, for an
// .mkv). Always two channels.
bool encodeSound(const Mix&, const std::string& output, std::string* error,
                 const std::string& ffmpeg = pinnedTool("ffmpeg"));

struct AssemblyRequest {
    // The encoded chunks in order, each closed (its first frame a key frame, nothing in it referring outside it, its
    // frames in presentation order) and of one codec, size and set of codec parameters: MP4, Matroska, or an HEVC
    // elementary stream (.hevc), which gets kVideoTags.
    std::vector<std::string> chunks;
    uint64_t frames = 0;          // of all of them together
    Rate rate;
    std::string sound;            // encodeSound's; empty: no audio track
    uint64_t soundSamples = 0;    // its length at 48 kHz (Mix::frames)
    std::string output;           // .mp4 or .mkv; written beside it and renamed over it at the end
    std::string ffmpeg = pinnedTool("ffmpeg"), ffprobe = pinnedTool("ffprobe");
};

// Joins the chunks and the sound into `output`. Frame n is stamped n / rate, whatever the chunks' own clocks say (in
// Matroska to its 1 ms). The file is read back before it takes its name: the frame count, every timestamp and the
// audio's length must be what was asked. False, with the reason and `output` as it was, otherwise.
bool assemble(const AssemblyRequest&, std::string* error);

}  // namespace palladion::media
