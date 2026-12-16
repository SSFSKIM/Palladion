// One translation unit, serial controlled slot allocation.
#include "grid.c"
#include <malloc.h>

typedef struct {
    AVCodecContext *codec;
    AVFrame *input;
    AVPacket *packet;
    int rgb, slices, cols, t;
} Mini;

size_t live_bytes(void) {
    struct mallinfo2 m = mallinfo2();
    return m.uordblks + m.hblkhd;
}

void drop_mini(Mini *slot) {
    if (!slot) return;
    avcodec_free_context(&slot->codec);
    av_frame_free(&slot->input);
    av_packet_free(&slot->packet);
    free(slot);
}

int start_mini(Mini **result, int rgb, int n) {
    const AVCodec *enc = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    Mini *s = *result = calloc(1,sizeof(*s));
    CHECK(s && enc && (n == 100 || n == 225 || n == 450));
    s->rgb = rgb;
    s->slices = n;
    s->cols = n == 100 ? 10 : n == 225 ? 15 : 30;
    AVCodecContext *c = s->codec = avcodec_alloc_context3(enc);
    AVFrame *f = s->input = av_frame_alloc();
    s->packet = av_packet_alloc();
    CHECK(c && f && s->packet);
    c->width = f->width = 1920/s->cols;
    c->height = f->height = 1080/(n/s->cols);
    c->pix_fmt = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->format = c->pix_fmt;
    c->time_base = (AVRational){1,30};
    c->slices = c->thread_count = 1;
    c->level = 3;
    c->gop_size = 6;
    OK(av_opt_set_int(c->priv_data,"coder",0,0));
    OK(av_opt_set_int(c->priv_data,"slicecrc",1,0));
    OK(avcodec_open2(c,enc,NULL));
    OK(av_frame_get_buffer(f,32));
    return 0;
}

int piece(Mini *s, int j, int offset, int version, uint8_t **data, int *size) {
    CHECK(s && j >= 0 && j < s->slices && offset == s->t%6);
    AVFrame *f = s->input;
    OK(av_frame_make_writable(f));
    pattern(f,offset,version,s->rgb,s->slices,j%s->cols*f->width,j/s->cols*f->height);
    f->pts = s->t;
    OK(avcodec_send_frame(s->codec,f));
    AVPacket *p = s->packet;
    av_packet_unref(p);
    OK(avcodec_receive_packet(s->codec,p));
    CHECK(p->pts == s->t && !!(p->flags & AV_PKT_FLAG_KEY) == (offset == 0));
    CHECK(count_slices(p) == 1);
    ++s->t;
    *data = p->data;
    *size = p->size;
    return 0;
}

int release_mini(Mini *s) {
    av_packet_unref(s->packet);
    CHECK(avcodec_receive_packet(s->codec,s->packet) == AVERROR(EAGAIN));
    return 0;
}

int end_mini(Mini *s) {
    OK(avcodec_send_frame(s->codec,NULL));
    CHECK(avcodec_receive_packet(s->codec,s->packet) == AVERROR_EOF);
    return 0;
}
