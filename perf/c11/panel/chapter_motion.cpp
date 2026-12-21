// Native adjacent transitions on the pinned H.264 masters. Software decode only.
// Also accepts tight YUV420P on stdin (--raw) for comparison with other readers.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {
constexpr int W = 1920, H = 1080, T = 32;
using Frame = std::unique_ptr<AVFrame, decltype([](AVFrame* p) { av_frame_free(&p); })>;
using Packet = std::unique_ptr<AVPacket, decltype([](AVPacket* p) { av_packet_free(&p); })>;
using Input = std::unique_ptr<AVFormatContext, decltype([](AVFormatContext* p) { avformat_close_input(&p); })>;
using Codec = std::unique_ptr<AVCodecContext, decltype([](AVCodecContext* p) { avcodec_free_context(&p); })>;

void check(int rc) {
    if (rc < 0) {
        char msg[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(rc, msg, sizeof msg);
        throw std::runtime_error(msg);
    }
}

const uint8_t* line(const AVFrame& f, int plane, int y) {
    return f.data[plane] + y*f.linesize[plane];
}

int changed(int a, int b) { return std::abs(a-b) >= 16; }

void compare(const AVFrame& a, const AVFrame& b) {
    int y_sum = 0, all_sum = 0, y_tiles = 0, all_tiles = 0;
    for (int top = 0; top < H; top += T) {
        int luma[W/T]{}, any[W/T]{};
        for (int y = top; y < std::min(top+T, H); y += 2) {
            const auto *a0 = line(a,0,y), *a1 = line(a,0,y+1), *au = line(a,1,y/2), *av = line(a,2,y/2);
            const auto *b0 = line(b,0,y), *b1 = line(b,0,y+1), *bu = line(b,1,y/2), *bv = line(b,2,y/2);
            for (int t = 0; t < W/T; ++t) {
                int y_count = 0, all_count = 0;
                for (int x = t*T/2; x < (t+1)*T/2; ++x) {
                    int j = 2*x;
                    int n = changed(a0[j], b0[j]) + changed(a0[j+1], b0[j+1])
                          + changed(a1[j], b1[j]) + changed(a1[j+1], b1[j+1]);
                    int c = changed(au[x], bu[x]) | changed(av[x], bv[x]);
                    y_count += n;
                    all_count += c ? 4 : n;
                }
                luma[t] += y_count;
                any[t] += all_count;
            }
        }
        for (int t = 0; t < W/T; ++t) {
            y_sum += luma[t];
            all_sum += any[t];
            y_tiles += luma[t] != 0;
            all_tiles += any[t] != 0;
        }
    }
    std::printf("%d %d %d %d\n", y_sum, all_sum, y_tiles, all_tiles);
}

void raw() {
    std::vector<uint8_t> a(W*H*3/2), b(a.size());
    auto view = [](std::vector<uint8_t>& bytes) {
        AVFrame f{};
        f.data[0] = bytes.data();
        f.data[1] = f.data[0]+W*H;
        f.data[2] = f.data[1]+W*H/4;
        f.linesize[0] = W;
        f.linesize[1] = f.linesize[2] = W/2;
        return f;
    };
    if (std::fread(a.data(), 1, a.size(), stdin) != a.size())
        throw std::runtime_error("missing first picture");
    while (auto n = std::fread(b.data(), 1, b.size(), stdin)) {
        if (n != b.size()) throw std::runtime_error("short raw picture");
        compare(view(a), view(b));
        a.swap(b);
    }
    if (std::ferror(stdin)) throw std::runtime_error("read error");
}

void movie(const char* path) {
    auto* mov = av_find_input_format("mov");
    auto* h264 = avcodec_find_decoder_by_name("h264");
    if (!mov || !h264) throw std::runtime_error("missing MOV/H264 support");
    AVFormatContext* fmt = nullptr;
    check(avformat_open_input(&fmt, path, mov, nullptr));
    Input in(fmt);
    int stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    check(stream);
    auto* par = fmt->streams[stream]->codecpar;
    if (par->codec_id != AV_CODEC_ID_H264) throw std::runtime_error("not a master");
    Codec codec(avcodec_alloc_context3(h264));
    Packet packet(av_packet_alloc());
    Frame prev(av_frame_alloc()), next(av_frame_alloc());
    if (!codec || !packet || !prev || !next) throw std::bad_alloc();
    check(avcodec_parameters_to_context(codec.get(), par));
    codec->thread_count = 2;
    codec->err_recognition = AV_EF_EXPLODE;
    check(avcodec_open2(codec.get(), h264, nullptr));
    auto feed = [&](AVPacket* p) {
        check(avcodec_send_packet(codec.get(), p));
        for (;;) {
            int rc = avcodec_receive_frame(codec.get(), next.get());
            if (rc == (p ? AVERROR(EAGAIN) : AVERROR_EOF)) return;
            check(rc);
            if (next->width != W || next->height != H || next->format != AV_PIX_FMT_YUV420P ||
                next->pts == AV_NOPTS_VALUE || next->decode_error_flags || (next->flags & AV_FRAME_FLAG_CORRUPT))
                throw std::runtime_error("unexpected or damaged picture");
            if (prev->data[0]) {
                if (prev->pts >= next->pts) throw std::runtime_error("non-increasing PTS");
                compare(*prev, *next);
            }
            prev.swap(next);
        }
    };
    int rc;
    while ((rc = av_read_frame(fmt, packet.get())) >= 0) {
        if (packet->stream_index == stream) feed(packet.get());
        av_packet_unref(packet.get());
    }
    if (rc != AVERROR_EOF) check(rc);
    if (fmt->pb) check(fmt->pb->error);
    feed(nullptr);
    if (!prev->data[0]) throw std::runtime_error("empty video");
}
}

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("expected a master or --raw");
    if (std::string(argv[1]) == "--raw") raw();
    else movie(argv[1]);
    return std::fflush(stdout) || std::ferror(stdout);
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
