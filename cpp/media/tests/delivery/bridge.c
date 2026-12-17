// Private Linux experiment. One reader, optional direct writer or two independent
// decode paths. No avformat_find_stream_info probe or seekable input.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/sha.h>

typedef struct {
    int fd, prefix_only;
    uint8_t prefix[4096];
    AVIOContext *io;
    AVFormatContext *fmt;
    struct AVSHA *digest;
    int64_t bytes, calls, seeks;
} Pipe;

typedef struct {
    Pipe in, out;
    AVPacket *pkt;
    AVCodecContext *whole, *part;
    AVCodecParameters *canonical;
    AVFrame *image;
    struct AVSHA *tight;
    int rgb;
} Session;

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
#define OK(expr) do { int err_ = (expr); if (err_ < 0) { \
    fprintf(stderr, "libav: %s\n", av_err2str(err_)); return __LINE__; } } while (0)

static int pull(void *ctx, uint8_t *buf, int n) {
    Pipe *p = ctx;
    p->calls++;
    if (p->prefix_only) {
        if (p->bytes >= 4096) return AVERROR_EOF;
        if (n > 4096-p->bytes) n = (int)(4096-p->bytes);
    }
    ssize_t got = read(p->fd, buf, n);
    if (got < 0) return AVERROR(errno);
    if (!got) return AVERROR_EOF;
    if (p->bytes < 4096) {
        size_t keep = got < 4096-p->bytes ? got : 4096-p->bytes;
        memcpy(p->prefix+p->bytes, buf, keep);
    }
    p->bytes += got;
    av_sha_update(p->digest, buf, got);
    return (int)got;
}

static int put(void *ctx, const uint8_t *buf, int n) {
    Pipe *p = ctx;
    p->calls++;
    ssize_t wrote = write(p->fd, buf, n);
    if (wrote < 0) return AVERROR(errno);
    p->bytes += wrote;
    return wrote == n ? n : AVERROR(EIO);
}

static int64_t seek(void *ctx, int64_t off, int whence) {
    Pipe *p = ctx;
    if (whence == AVSEEK_SIZE) return AVERROR(ENOSYS);
    p->seeks++;
    off_t pos = lseek(p->fd, off, whence & ~AVSEEK_FORCE);
    return pos < 0 ? AVERROR(errno) : pos;
}

static int attach(Pipe *p, int output) {
    CHECK(p->fd >= 0 && p->fmt);
    uint8_t *buf = av_malloc(65536);
    CHECK(buf);
    p->io = avio_alloc_context(buf, 65536, output, p, output ? NULL : pull,
                               output ? put : NULL, output ? seek : NULL);
    if (!p->io) av_free(buf);
    CHECK(p->io);
    p->fmt->pb = p->io;
    p->fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
    return 0;
}

static int release(Pipe *p, int output) {
    if (output) avformat_free_context(p->fmt);
    else avformat_close_input(&p->fmt);
    if (p->io) av_freep(&p->io->buffer);
    avio_context_free(&p->io);
    av_freep(&p->digest);
    return p->fd >= 0 ? close(p->fd) : 0;
}

int dispose(Session *s) {
    if (!s) return 0;
    int a = release(&s->in, 0);
    int b = release(&s->out, 1);
    av_packet_free(&s->pkt);
    av_frame_free(&s->image);
    avcodec_free_context(&s->whole);
    avcodec_free_context(&s->part);
    avcodec_parameters_free(&s->canonical);
    av_freep(&s->tight);
    free(s);
    CHECK(!a && !b);
    return 0;
}

int begin(Session **handle, const char *path, int rgb, uint8_t *profile, int prefix_only) {
    Session *s = *handle = calloc(1, sizeof(*s));
    CHECK(s);
    Pipe *p = &s->in;
    s->out.fd = -1;
    s->rgb = rgb;
    p->fd = open(path, O_RDONLY);
    p->prefix_only = prefix_only;
    s->pkt = av_packet_alloc();
    s->image = av_frame_alloc();
    s->tight = av_sha_alloc();
    p->digest = av_sha_alloc();
    CHECK(s->pkt && s->image && s->tight && p->digest);
    OK(av_sha_init(p->digest, 256));
    p->fmt = avformat_alloc_context();
    int rc = attach(p, 0);
    if (rc) return rc;
    OK(avformat_open_input(&p->fmt, NULL, av_find_input_format("matroska"), NULL));
    CHECK(p->fmt->nb_streams == 1);
    AVStream *st = p->fmt->streams[0];
    AVCodecParameters *c = st->codecpar;
    CHECK(c->codec_id == AV_CODEC_ID_FFV1 && c->width == 1920 && c->height == 1080);
    CHECK(!av_cmp_q(st->time_base, (AVRational){1,1000}));
    CHECK(st->avg_frame_rate.den && !av_cmp_q(st->avg_frame_rate, (AVRational){30,1}));
    CHECK(c->extradata_size > 0);
    CHECK(c->color_primaries == AVCOL_PRI_BT709 && c->color_trc == AVCOL_TRC_IEC61966_2_1);
    CHECK(rgb || (c->color_range == AVCOL_RANGE_MPEG && c->color_space == AVCOL_SPC_BT709
                  && c->chroma_location == AVCHROMA_LOC_CENTER));
    uint8_t tags[] = {rgb, c->color_range, c->color_space, c->color_primaries, c->color_trc,
                      c->chroma_location};
    OK(av_sha_init(s->tight, 256));
    av_sha_update(s->tight, tags, sizeof(tags));
    av_sha_update(s->tight, c->extradata, c->extradata_size);
    av_sha_final(s->tight, profile);
    return 0;
}

int prefix(Session *s, uint8_t *out) {
    CHECK(s->in.bytes >= 4096);
    memcpy(out, s->in.prefix, 4096);
    return 0;
}

int writer(Session *s, const char *path) {
    Pipe *p = &s->out;
    p->fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    OK(avformat_alloc_output_context2(&p->fmt, NULL, "matroska", NULL));
    int rc = attach(p, 1);
    if (rc) return rc;
    AVStream *src = s->in.fmt->streams[0], *dst = avformat_new_stream(p->fmt, NULL);
    CHECK(dst);
    OK(avcodec_parameters_copy(dst->codecpar, src->codecpar));
    dst->codecpar->format = s->rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    dst->time_base = src->time_base;
    dst->avg_frame_rate = src->avg_frame_rate;
    AVDictionary *opts = NULL;
    av_dict_set(&opts, "cluster_time_limit", "199", 0);
    av_dict_set(&opts, "cluster_size_limit", "1048576", 0);
    rc = avformat_write_header(p->fmt, &opts);
    int unused = av_dict_count(opts);
    av_dict_free(&opts);
    OK(rc);
    CHECK(!unused && !av_cmp_q(dst->time_base, src->time_base));
    return 0;
}

int take_key(Session *s, int i, int key, uint8_t **data, int *size, int64_t *pos) {
    AVPacket *pkt = s->pkt;
    av_packet_unref(pkt);
    OK(av_read_frame(s->in.fmt, pkt));
    CHECK(!pkt->stream_index && pkt->size > 0 && !(pkt->flags & AV_PKT_FLAG_CORRUPT));
    CHECK(pkt->pts == (1000LL*i+15)/30 && !!(pkt->flags & AV_PKT_FLAG_KEY) == key);
    *data = pkt->data;
    *size = pkt->size;
    *pos = pkt->pos;
    return 0;
}

int take(Session *s, int i, uint8_t **data, int *size, int64_t *pos) {
    return take_key(s,i,i%6 == 0,data,size,pos);
}

int emit_key(Session *s, const uint8_t *data, int n, int i, int key) {
    // av_write_frame does not take ownership. Never mutate a referenced seed.
    AVPacket *p = av_packet_alloc();
    CHECK(p);
    int rc = av_new_packet(p, n);
    if (rc >= 0) {
        memcpy(p->data, data, n);
        p->flags = key ? AV_PKT_FLAG_KEY : 0;
        p->pts = p->dts = (1000LL*i+15)/30;
        p->duration = 33;
        rc = av_write_frame(s->out.fmt, p);
    }
    av_packet_free(&p);
    OK(rc);
    return 0;
}

int emit(Session *s, const uint8_t *data, int n, int i) {
    return emit_key(s,data,n,i,i%6 == 0);
}

// Offset reads share the same open file description as the forward scan.
// Use pread, not lseek: AVIO may hold unread data from a previous pull.
int source_fd(Session *s) { return s->in.fd; }

static int receive_image(Session *s, AVCodecContext **slot, AVFrame *f) {
    if (!*slot) {
        const AVCodec *decoder = avcodec_find_decoder(AV_CODEC_ID_FFV1);
        CHECK(decoder);
        *slot = avcodec_alloc_context3(decoder);
        CHECK(*slot);
        OK(avcodec_parameters_to_context(*slot, s->canonical ? s->canonical : s->in.fmt->streams[0]->codecpar));
        (*slot)->thread_count = 1;
        (*slot)->err_recognition = AV_EF_EXPLODE | AV_EF_CRCCHECK;
        OK(avcodec_open2(*slot, decoder, NULL));
    }
    OK(avcodec_send_packet(*slot, s->pkt));
    OK(avcodec_receive_frame(*slot, f));
    CHECK(f->width == 1920 && f->height == 1080 && !f->decode_error_flags);
    CHECK(f->format == (s->rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P));
    CHECK(f->pts == s->pkt->pts && !!(f->flags & AV_FRAME_FLAG_KEY) == !!(s->pkt->flags & AV_PKT_FLAG_KEY));
    CHECK(!(f->flags & AV_FRAME_FLAG_CORRUPT));
    return 0;
}

static int image_hash(Session *s, AVFrame *f, uint8_t *hash) {
    OK(av_sha_init(s->tight, 256));
    uint8_t row[1920*4];
    for (int y = 0; y < 1080; ++y) {
        uint8_t *v = f->data[0] + y*f->linesize[0];
        if (s->rgb) {
            for (int x = 0; x < 1920*4; x += 4) {
                row[x] = v[x+2]; row[x+1] = v[x+1]; row[x+2] = v[x]; row[x+3] = v[x+3];
            }
            av_sha_update(s->tight, row, sizeof(row));
        } else av_sha_update(s->tight, v, 1920);
    }
    if (!s->rgb) for (int y = 0; y < 540; ++y) {
        for (int x = 0; x < 960; ++x) {
            row[2*x] = f->data[1][y*f->linesize[1]+x];
            row[2*x+1] = f->data[2][y*f->linesize[2]+x];
        }
        av_sha_update(s->tight, row, 1920);
    }
    av_sha_final(s->tight, hash);
    return 0;
}

static int release_image(AVCodecContext *decoder, AVFrame *f) {
    av_frame_unref(f);
    CHECK(avcodec_receive_frame(decoder, f) == AVERROR(EAGAIN));
    return 0;
}

static int decode(Session *s, AVCodecContext **slot, uint8_t *hash) {
    int rc = receive_image(s, slot, s->image);
    if (rc) return rc;
    rc = image_hash(s, s->image, hash);
    return rc ? rc : release_image(*slot, s->image);
}

static int flush(Session *s, AVCodecContext **slot) {
    if (*slot) {
        OK(avcodec_send_packet(*slot, NULL));
        CHECK(avcodec_receive_frame(*slot, s->image) == AVERROR_EOF);
        avcodec_free_context(slot);
    }
    return 0;
}

int prove(Session *s, const uint8_t *expected) {
    uint8_t hash[32];
    if (s->pkt->flags & AV_PKT_FLAG_KEY) {
        int rc = flush(s, &s->part);
        if (rc) return rc;
    }
    int rc = decode(s, &s->whole, hash);
    if (rc) return rc;
    CHECK(!memcmp(hash, expected, 32));
    rc = decode(s, &s->part, hash);
    if (rc) return rc;
    CHECK(!memcmp(hash, expected, 32));
    return 0;
}

static int drain(Session *s, uint8_t *identity) {
    av_packet_unref(s->pkt);
    CHECK(av_read_frame(s->in.fmt, s->pkt) == AVERROR_EOF && !s->in.io->error);
    int rc = flush(s, &s->whole);
    if (rc) return rc;
    rc = flush(s, &s->part);
    if (rc) return rc;
    // A demuxer can stop at Segment end. Cover any unread suffix in the identity.
    uint8_t buf[65536];
    while ((rc = pull(&s->in, buf, sizeof(buf))) > 0) {}
    CHECK(rc == AVERROR_EOF);
    av_sha_final(s->in.digest, identity);
    return 0;
}

int finish(Session *s, uint8_t *identity, int64_t *io) {
    if (!s->in.prefix_only) {
        int rc = drain(s, identity);
        if (rc) return rc;
    }
    if (s->out.fmt) {
        OK(av_write_trailer(s->out.fmt));
        avio_flush(s->out.io);
        CHECK(!s->out.io->error);
    }
    io[0] = s->in.bytes; io[1] = s->in.calls;
    io[2] = s->out.bytes; io[3] = s->out.calls; io[4] = s->out.seeks;
    return 0;
}
