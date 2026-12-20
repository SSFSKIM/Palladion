// Private Linux FFV1 packet-only joiner. Inputs are complete, independently
// started units from this trial. No find_stream_info, decode or encode.
#include <fcntl.h>
#include <inttypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mathematics.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "shift:%d %s\n", __LINE__, #x); exit(1); } } while (0)
#define OK(x) do { int rc_=(x); if (rc_<0) { \
  fprintf(stderr, "shift:%d %s: %s\n", __LINE__, #x, av_err2str(rc_)); exit(1); } } while (0)

static const AVRational ms = {1, 1000}, rate = {30, 1};
static int64_t tick(int i) { return av_rescale_q(i, av_inv_q(rate), ms); }

int main(int argc, char **argv) {
    // mode output.mkv (count unit.mkv)+. Caller owns a new scratch directory.
    CHECK(argc >= 5 && argc <= 15 && (argc-3)%2 == 0);
    int local = !strcmp(argv[1], "local"), short_end = !strcmp(argv[1], "short");
    CHECK(local || short_end || !strcmp(argv[1], "absolute"));
    int fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600);
    CHECK(fd >= 0 && !close(fd));
    AVFormatContext *out = NULL;
    OK(avformat_alloc_output_context2(&out, NULL, "matroska", argv[2]));
    AVStream *dst = avformat_new_stream(out, NULL);
    AVPacket *pkt = av_packet_alloc();
    CHECK(dst && pkt);
    int n = 0;
    int64_t payload = 0;
    for (int a = 3; a < argc; a += 2) {
        const int count = atoi(argv[a]), base = n;
        CHECK(count == 1 || count == 3 || count == 12);
        AVFormatContext *in = NULL;
        OK(avformat_open_input(&in, argv[a+1], av_find_input_format("matroska"), NULL));
        CHECK(in->nb_streams == 1);
        const AVStream *src = in->streams[0];
        const AVCodecParameters *c = src->codecpar;
        CHECK(!av_cmp_q(src->time_base, ms) && !av_cmp_q(src->avg_frame_rate, rate));
        CHECK(c->codec_id == AV_CODEC_ID_FFV1 && c->width == 1920 && c->height == 1080 &&
              c->extradata_size > 0 && c->field_order == AV_FIELD_PROGRESSIVE &&
              c->color_primaries == AVCOL_PRI_BT709 && c->color_trc == AVCOL_TRC_IEC61966_2_1 &&
              c->color_space == AVCOL_SPC_RGB && c->color_range == AVCOL_RANGE_JPEG);
        if (!n) {
            OK(avcodec_parameters_copy(dst->codecpar, c));
            // FFV1's Matroska header need not report pix_fmt without
            // decoding. Only accept units of this producer, checked later.
            dst->codecpar->format = AV_PIX_FMT_BGRA;
            dst->time_base = ms;
            dst->avg_frame_rate = rate;
            dst->sample_aspect_ratio = src->sample_aspect_ratio;
            OK(avio_open(&out->pb, argv[2], AVIO_FLAG_WRITE));
            OK(avformat_write_header(out, NULL));
            CHECK(!av_cmp_q(dst->time_base, ms));
        }
        CHECK(dst->codecpar->extradata_size == c->extradata_size &&
              !memcmp(dst->codecpar->extradata, c->extradata, c->extradata_size));
        for (int k = 0; k < count; ++k, ++n) {
            OK(av_read_frame(in, pkt));
            CHECK(!pkt->stream_index && pkt->size > 0 && !pkt->side_data_elems &&
                  pkt->flags == (k ? 0 : AV_PKT_FLAG_KEY) && pkt->pts == tick(k) && pkt->dts == tick(k));
            payload += pkt->size;
            // Negative 1 carries local timestamps over a rounded offset.
            // Negative 2 has perfect starts and loses 1 ms only at EOF.
            pkt->pts = pkt->dts = local ? tick(base) + pkt->pts : tick(n);
            pkt->duration = (short_end && a+2 == argc && k+1 == count) ? 33 : tick(n+1) - pkt->pts;
            pkt->pos = -1;
            OK(av_write_frame(out, pkt));
            av_packet_unref(pkt);
        }
        CHECK(av_read_frame(in, pkt) == AVERROR_EOF && !in->pb->error);
        avformat_close_input(&in);
    }
    OK(av_write_trailer(out));
    avio_flush(out->pb);
    CHECK(!out->pb->error);
    OK(avio_closep(&out->pb));
    av_packet_free(&pkt);
    avformat_free_context(out);
    printf("copy mode=%s units=%d positions=%d payload_B=%" PRId64 "\n", argv[1], (argc-3)/2, n, payload);
}
