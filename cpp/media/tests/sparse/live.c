// Private single-thread FFV1 probe. Each context sees complete groups
// of six in one slot, except possibly the final group of the stream.
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <stdlib.h>
#include <string.h>

enum { W = 192, H = 108, CUT = 6 };
typedef struct {
    AVCodecContext *ctx;
    AVFrame *frame;
    AVPacket *packet;
    int64_t count;
} Slot;

#define NEED(x) do { if (!(x)) return __LINE__; } while (0)

void drop_slot(Slot *s) {
    if (!s) return;
    av_packet_free(&s->packet);
    av_frame_free(&s->frame);
    avcodec_free_context(&s->ctx);
    free(s);
}

int open_slot(Slot **out, int rgb) {
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    NEED(codec);
    Slot *s = *out = calloc(1, sizeof(*s));
    NEED(s);
    AVCodecContext *c = s->ctx = avcodec_alloc_context3(codec);
    AVFrame *f = s->frame = av_frame_alloc();
    s->packet = av_packet_alloc();
    NEED(c && f && s->packet);
    c->width = f->width = W;
    c->height = f->height = H;
    c->pix_fmt = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->format = c->pix_fmt;
    c->time_base = (AVRational){1, 30};
    c->thread_count = c->slices = 1;
    c->gop_size = CUT;
    c->level = 3;
    NEED(av_opt_set_int(c->priv_data, "coder", 0, 0) == 0);
    NEED(av_opt_set_int(c->priv_data, "slicecrc", 1, 0) == 0);
    NEED(avcodec_open2(c, codec, NULL) == 0);
    NEED(av_frame_get_buffer(f, 32) == 0);
    return 0;
}

int supply(Slot *s, const uint8_t *atlas, int bytes, int slots, int index,
           int offset, const uint8_t **packet, int *size) {
    AVFrame *f = s->frame;
    int rgb = f->format == AV_PIX_FMT_BGRA;
    int stride = W * (rgb ? 4 : 1);
    NEED(s->count % CUT == offset);
    NEED(slots > 0 && slots <= 100 && index >= 0 && index < slots);
    NEED(bytes == slots * (H*stride + (rgb ? 0 : H*W/2)));
    NEED(av_frame_make_writable(f) == 0);
    for (int y = 0; y < H; ++y) {
        const uint8_t *src = atlas + (index*H+y)*stride;
        uint8_t *dst = f->data[0] + y*f->linesize[0];
        if (rgb) {
            for (int x = 0; x < stride; x += 4) {
                dst[x] = src[x+2];
                dst[x+1] = src[x+1];
                dst[x+2] = src[x];
                dst[x+3] = src[x+3];
            }
        } else memcpy(dst, src, W);
    }
    if (!rgb) {
        const uint8_t *chroma = atlas + W*H*slots + index*W*H/2;
        for (int y = 0; y < H/2; ++y)
            for (int x = 0; x < W/2; ++x) {
                f->data[1][y*f->linesize[1]+x] = chroma[y*W+2*x];
                f->data[2][y*f->linesize[2]+x] = chroma[y*W+2*x+1];
            }
    }
    f->pts = s->count;
    NEED(avcodec_send_frame(s->ctx, f) == 0);
    AVPacket *p = s->packet;
    NEED(avcodec_receive_packet(s->ctx, p) == 0);
    NEED(p->pts == s->count && !!(p->flags & AV_PKT_FLAG_KEY) == (offset == 0));
    NEED(p->size > 10);
    ++s->count;
    *packet = p->data;
    *size = p->size;
    return 0;
}

int release_piece(Slot *s) {
    av_packet_unref(s->packet);
    NEED(avcodec_receive_packet(s->ctx, s->packet) == AVERROR(EAGAIN));
    return 0;
}

int drain_slot(Slot *s) {
    NEED(avcodec_send_frame(s->ctx, NULL) == 0);
    NEED(avcodec_receive_packet(s->ctx, s->packet) == AVERROR_EOF);
    return 0;
}
