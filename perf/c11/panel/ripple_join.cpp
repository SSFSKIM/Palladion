// Offline C11 probe, Linux, trusted FFmpeg-generated inputs only. No stream
// discovery (which can decode), image processing, or encoder on this path.
// ripple_join reference.mp4 output.mkv < units.tsv  (count TAB absolute path LF)
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/mathematics.h>
}

namespace {
constexpr AVRational ms{1, 1000}, rate{30, 1};

void require(bool ok, const char* what) {
    if (!ok)
        throw std::runtime_error(what);
}

void check(int rc, const char* what) {
    if (rc < 0) {
        char error[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(rc, error, sizeof error);
        throw std::runtime_error(std::string(what) + ": " + error);
    }
}

using Packet = std::unique_ptr<AVPacket, decltype([](AVPacket* p) { av_packet_free(&p); })>;
using Input = std::unique_ptr<AVFormatContext, decltype([](AVFormatContext* f) { avformat_close_input(&f); })>;

Input open_input(const std::string& path, const char* format) {
    AVFormatContext* f = nullptr;
    const auto* demux = av_find_input_format(format);
    require(demux, "missing demuxer");
    check(avformat_open_input(&f, path.c_str(), demux, nullptr), "open input");
    return Input(f);
}

Packet read_packet(AVFormatContext* f) {
    Packet pkt(av_packet_alloc());
    require(pkt != nullptr, "allocating packet");
    int rc = av_read_frame(f, pkt.get());
    check(f->pb->error, "read input");
    if (rc == AVERROR_EOF)
        return {};
    check(rc, "read packet");
    require(pkt->size > 0 && pkt->pts != AV_NOPTS_VALUE && !(pkt->flags & AV_PKT_FLAG_CORRUPT),
            "missing data, timestamp or corrupt packet");
    return pkt;
}

// Keep just the chapter clock and compressed narration, never the H.264 data.
struct Chapter {
    std::vector<int64_t> boundaries;
    std::vector<Packet> audio;
};

Chapter read_chapter(AVFormatContext* f, AVStream* narration) {
    require(f->nb_streams == 2, "expected a two-track reference");
    auto* video = f->streams[0];
    auto* audio = f->streams[1];
    if (video->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
        std::swap(video, audio);
    const auto* v = video->codecpar;
    const auto* a = audio->codecpar;
    // MPEG-4 Part 2 lets the CPU-only synthetic fixture exercise B-frame order.
    require(((v->codec_id == AV_CODEC_ID_H264 && v->width == 1920 && v->height == 1080) ||
                v->codec_id == AV_CODEC_ID_MPEG4) && a->codec_id == AV_CODEC_ID_AAC &&
                a->sample_rate == 44100 && a->ch_layout.nb_channels == 2 && a->extradata_size > 0,
            "unexpected MP4 tracks");
    check(avcodec_parameters_copy(narration->codecpar, a), "copy AAC parameters");
    narration->codecpar->codec_tag = 0;
    narration->time_base = ms;

    Chapter chapter;
    auto& times = chapter.boundaries;
    int64_t last_pts = -1, last_duration = 0, last_audio = -1;
    while (auto p = read_packet(f)) {
        require(p->pts >= 0, "negative reference PTS");
        if (p->stream_index == video->index) {
            times.push_back(p->pts);
            if (p->pts > last_pts) {
                last_pts = p->pts;
                last_duration = p->duration;
            }
        } else {
            // Two distinct source samples can land on the same millisecond.
            // Validate order before rescaling; Matroska accepts the tie.
            require(p->stream_index == audio->index && p->pts == p->dts && p->pts > last_audio &&
                        p->duration > 0 && p->pts <= INT64_MAX - p->duration, "invalid AAC packet");
            last_audio = p->pts;
            auto end = av_rescale_q(p->pts + p->duration, audio->time_base, ms);
            p->pts = p->dts = av_rescale_q(p->pts, audio->time_base, ms);
            p->duration = end - p->pts;
            p->stream_index = narration->index;
            p->pos = -1;
            chapter.audio.push_back(std::move(p));
        }
    }
    require(!times.empty() && !chapter.audio.empty() &&
                std::ssize(times) == video->nb_frames && std::ssize(chapter.audio) == audio->nb_frames,
            "incomplete MP4 tracks");
    require(last_duration > 0 && last_pts <= INT64_MAX - last_duration, "missing final video end");
    std::sort(times.begin(), times.end());
    times.push_back(last_pts + last_duration);
    // Round absolute positions once. Neither per-unit offsets nor a nominal
    // frame duration can reconstruct the source's uneven presentation clock.
    int64_t previous = -1;
    for (auto& t : times) {
        t = av_rescale_q(t, video->time_base, ms);
        require(t > previous, "overlapping video timestamps");
        previous = t;
    }
    return chapter;
}

// A demuxer can return clean EOF even if the tail after the last packet
// was cut off. Seekable FFmpeg units declare the full Matroska Segment size.
int64_t ebml_size(AVIOContext* io) {
    int first = avio_r8(io);
    require(first != 0, "bad EBML size");
    int marker = 128;
    while (!(first & marker))
        marker >>= 1;
    int64_t size = first ^ marker;
    for (; marker < 128; marker <<= 1)
        size = (size << 8) | avio_r8(io);
    return size;
}

void check_complete(AVIOContext* io) {
    auto pos = avio_tell(io);
    require(avio_seek(io, 0, SEEK_SET) == 0 && avio_rb32(io) == 0x1A45DFA3, "missing EBML header");
    require(avio_skip(io, ebml_size(io)) >= 0 && avio_rb32(io) == 0x18538067, "missing Segment");
    auto size = ebml_size(io);
    require(avio_size(io) == avio_tell(io) + size, "incomplete Matroska unit");
    require(avio_seek(io, pos, SEEK_SET) == pos, "restore unit position");
}

void check_unit(const AVStream* s, AVStream* dst) {
    const auto* c = s->codecpar;
    require(!av_cmp_q(s->time_base, ms) && !av_cmp_q(s->avg_frame_rate, rate) &&
                c->codec_id == AV_CODEC_ID_FFV1 && c->width == 1920 && c->height == 1080 &&
                c->extradata_size > 0 && c->field_order == AV_FIELD_PROGRESSIVE &&
                c->color_range == AVCOL_RANGE_MPEG && c->color_space == AVCOL_SPC_UNSPECIFIED &&
                c->color_primaries == AVCOL_PRI_UNSPECIFIED && c->color_trc == AVCOL_TRC_UNSPECIFIED &&
                c->chroma_location == AVCHROMA_LOC_UNSPECIFIED && !s->sample_aspect_ratio.num,
            "unexpected FFV1 unit parameters or tags");
    auto* d = dst->codecpar;
    if (!d->extradata_size) {
        check(avcodec_parameters_copy(d, c), "copy FFV1 parameters");
        // Matroska does not expose pix_fmt without decoding. The producer
        // supplies yuv420p, and all units must share its configuration record.
        d->format = AV_PIX_FMT_YUV420P;
        dst->time_base = ms;
        dst->avg_frame_rate = rate;
        dst->sample_aspect_ratio = s->sample_aspect_ratio;
    }
    require(d->extradata_size == c->extradata_size &&
                !std::memcmp(d->extradata, c->extradata, c->extradata_size),
            "different FFV1 configuration");
}

int parse_count(const std::string& line) {
    auto tab = line.find('\t');
    require(!std::cin.eof() && tab >= 1 && tab <= 2 && line.size() > tab + 1 && line[tab + 1] == '/' &&
                std::all_of(line.begin() + tab + 1, line.end(), [](char c) { return c >= 32 && c <= 126; }),
            "expected count TAB absolute path LF");
    int count = 0;
    auto end = line.data() + tab;
    auto parsed = std::from_chars(line.data(), end, count);
    require(parsed.ptr == end && count >= 1 && count <= 12, "expected unit count 1..12");
    return count;
}

void join(AVFormatContext* out, const std::string& reference, int fd) {
    auto* video = avformat_new_stream(out, nullptr);
    auto* audio = avformat_new_stream(out, nullptr);
    require(video && audio, "creating output tracks");
    auto chapter = read_chapter(open_input(reference, "mov").get(), audio);
    const auto& t = chapter.boundaries;
    auto a = chapter.audio.begin();
    auto write_audio = [&](int64_t until) {
        while (a != chapter.audio.end() && (*a)->pts <= until) {
            check(av_write_frame(out, a->get()), "write AAC");
            ++a;
        }
    };
    size_t n = 0;
    std::string line;
    while (std::getline(std::cin, line)) {
        int count = parse_count(line);
        require(n + count < t.size(), "too many video positions");
        auto unit = open_input(line.substr(line.find('\t') + 1), "matroska");
        // Inspect the actual block flags; a parser can synthesize a key
        // flag even when the container does not mark a random-access point.
        unit->flags |= AVFMT_FLAG_NOPARSE | AVFMT_FLAG_NOFILLIN;
        require(unit->nb_streams == 1, "expected single-track unit");
        check_complete(unit->pb);
        check_unit(unit->streams[0], video);
        if (!n) {
            auto path = "/proc/self/fd/" + std::to_string(fd);
            check(avio_open(&out->pb, path.c_str(), AVIO_FLAG_WRITE), "open output");
            check(avformat_write_header(out, nullptr), "write header");
            require(!av_cmp_q(video->time_base, ms) && !av_cmp_q(audio->time_base, ms),
                    "unexpected Matroska clock");
        }
        for (int k = 0; k < count; ++k, ++n) {
            auto p = read_packet(unit.get());
            require(p && !p->stream_index && !p->side_data_elems &&
                        p->flags == (k ? 0 : AV_PKT_FLAG_KEY) &&
                        (p->dts == AV_NOPTS_VALUE || p->pts == p->dts) &&
                        p->pts == av_rescale_q(k, av_inv_q(rate), ms),
                    "short unit, wrong key boundary or unexpected packet timing");
            write_audio(t[n]);
            p->pts = p->dts = t[n];
            p->duration = t[n + 1] - t[n];
            p->pos = -1;
            check(av_write_frame(out, p.get()), "write FFV1");
        }
        require(!read_packet(unit.get()), "extra packets in unit");
    }
    require(std::cin.eof() && !std::cin.bad() && n + 1 == t.size(), "incomplete unit list");
    write_audio(INT64_MAX);
    check(av_write_trailer(out), "write trailer");
    avio_flush(out->pb);
    check(out->pb->error, "flush output");
    check(avio_closep(&out->pb), "close output");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: ripple_join reference.mp4 output.mkv < units.tsv\n");
        return 1;
    }
    int fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        std::perror(argv[2]);
        return 1;
    }
    AVFormatContext* out = nullptr;
    try {
        check(avformat_alloc_output_context2(&out, nullptr, "matroska", nullptr), "create muxer");
        join(out, std::filesystem::absolute(argv[1]), fd);
        avformat_free_context(out);
        close(fd);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ripple_join: %s\n", e.what());
        if (out)
            avio_closep(&out->pb);
        avformat_free_context(out);
        close(fd);
        unlink(argv[2]);
        return 1;
    }
}
