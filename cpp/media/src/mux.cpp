#include "mux.h"

namespace palladion::media {

std::unique_ptr<ChildProcess> startMp4Muxer(const std::string& ffmpeg, const VideoFormat& f, const std::string& output,
                                            std::string* error) {
    const bool hevc = f.codec == Codec::Hevc;  // x264 writes the tags into its stream itself
    std::vector<std::string> args = {
        "-hide_banner", "-nostats", "-loglevel", "error", "-y",
        // An elementary stream carries no timestamps: the input's -r stamps frame n at n / rate (the raw demuxer's
        // own guess drifts once probing ends). With nothing reordered the presentation time is the decode time
        // (setts), and the track's timescale is the rate's numerator, so every duration is exact.
        "-f", name(f.codec), "-r", f.rate.str(), "-i", "pipe:0",
        "-c:v", "copy", "-bsf:v", "setts=pts=DTS" + (hevc ? "," + hevcMetadataFilter(videoTags(f)) : std::string()),
        "-video_track_timescale", std::to_string(f.rate.num), "-tag:v", hevc ? "hvc1" : "avc1"};
    for (const std::string& a : ffmpegTagArgs(videoTags(f))) args.push_back(a);
    for (const char* a : {"-movflags", "+faststart", "-f", "mp4"}) args.push_back(a);
    args.push_back(output);
    return ChildProcess::start(ffmpeg, args, error);
}

void appendNal(std::vector<uint8_t>& out, const uint8_t* nal, size_t size) {
    static constexpr uint8_t kStart[4] = {0, 0, 0, 1};
    out.insert(out.end(), kStart, kStart + 4);
    out.insert(out.end(), nal, nal + size);
}

bool appendAnnexB(std::vector<uint8_t>& out, const uint8_t* data, size_t size, int lengthSize) {
    size_t at = 0;
    while (at < size) {
        if (size - at < size_t(lengthSize)) return false;
        size_t n = 0;
        for (int i = 0; i < lengthSize; ++i) n = n << 8 | data[at + size_t(i)];
        at += size_t(lengthSize);
        if (n > size - at) return false;
        appendNal(out, data + at, n);
        at += n;
    }
    return true;
}

}  // namespace palladion::media
