// Private packet-only study. No encoder, renderer, or decodable media.
// An empty hvcC array and opaque length-prefixed placeholders after the
// notional hardware+VUI-normalization boundary. Never publish these files.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/intreadwrite.h>

typedef struct {
    int64_t writes, calls, seeks, reopened, shift_reads, trailer_writes;
    int64_t size, moov, pad, mdat, checked, peak_packet;
    int extra_size, passthrough;
    uint8_t extra[256];
} Front;

static int open_read(AVFormatContext *s, AVIOContext **io, const char *url,
                     int flags, AVDictionary **opts) {
    if (flags != AVIO_FLAG_READ) return AVERROR(EINVAL);
    ++((Front*)s->opaque)->reopened;
    return avio_open2(io,url,flags,NULL,opts);
}

static int close_read(AVFormatContext *s, AVIOContext *io) {
    ((Front*)s->opaque)->shift_reads += io->bytes_read;
    return avio_close(io);
}

typedef struct { int fd; Front *front; } Output;

static int push(void *ctx, const uint8_t *src, int bytes) {
    Output *f = ctx;
    ssize_t wrote = write(f->fd,src,bytes);
    f->front->calls++;
    if (wrote < 0) return AVERROR(errno);
    f->front->writes += wrote;
    return wrote == bytes ? bytes : AVERROR(EIO);
}

static int64_t jump(void *ctx, int64_t offset, int whence) {
    Output *f = ctx;
    if (whence == AVSEEK_SIZE) return AVERROR(ENOSYS);
    f->front->seeks++;
    off_t where = lseek(f->fd,offset,whence & ~AVSEEK_FORCE);
    return where < 0 ? AVERROR(errno) : where;
}

// Empty decoder configuration carries four-byte sizes and Main-profile
// metadata only. Record any mux normalization; never invoke a decoder.
static const uint8_t config[] = {
    1,1,0x60,0,0,0,0x90,0,0,0,0,0,120,0xf0,0,0xfc,0xfd,0xf8,0xf8,0,0,15,0
};

#define TEST(x) do { if (!(x)) { rc = __LINE__; goto cleanup; } } while (0)

static void pattern(uint8_t *data,int size,int i) {
    AV_WB32(data,size-4);
    data[4] = 38 << 1; // filler payload type, not a VCL NAL
    data[5] = 1;
    memset(data+6,1+i%251,size-6);
    AV_WB32(data+size-4,i);
}

static int write_file(const char *path, int n, int rate, int den, int reserve,
                      const int *sizes, const int *keys, Front *f) {
    int rc = 0;
    AVFormatContext *s = NULL;
    AVPacket *p = av_packet_alloc();
    AVDictionary *opts = NULL;
    AVIOContext *io = NULL;
    Output file = {open(path,O_WRONLY|O_CREAT|O_EXCL,0600),f};
    TEST(file.fd >= 0 && p && !avformat_alloc_output_context2(&s,NULL,"mp4",path));
    uint8_t *buf = av_malloc(65536);
    TEST(buf);
    io = avio_alloc_context(buf,65536,1,&file,NULL,push,jump);
    if (!io) av_free(buf);
    TEST(io);
    s->pb = io;
    s->flags |= AVFMT_FLAG_CUSTOM_IO;
    s->opaque = f;
    s->io_open = open_read;
    s->io_close2 = close_read;
    AVStream *st = avformat_new_stream(s,NULL);
    TEST(st);
    st->time_base = (AVRational){1,rate};
    st->avg_frame_rate = (AVRational){rate,den};
    AVCodecParameters *c = st->codecpar;
    c->codec_type = AVMEDIA_TYPE_VIDEO;
    c->codec_id = AV_CODEC_ID_HEVC;
    c->codec_tag = MKTAG('h','v','c','1');
    c->format = AV_PIX_FMT_YUV420P;
    c->width = 1920;
    c->height = 1080;
    c->color_primaries = AVCOL_PRI_BT709;
    c->color_trc = AVCOL_TRC_IEC61966_2_1;
    c->color_space = AVCOL_SPC_BT709;
    c->color_range = AVCOL_RANGE_MPEG;
    c->extradata = av_mallocz(sizeof(config)+AV_INPUT_BUFFER_PADDING_SIZE);
    TEST(c->extradata);
    c->extradata_size = sizeof(config);
    memcpy(c->extradata,config,sizeof(config));
    av_dict_set_int(&opts,"video_track_timescale",rate,0);
    if (reserve) av_dict_set_int(&opts,"moov_size",reserve,0);
    else av_dict_set(&opts,"movflags","+faststart",0);
    TEST(!avformat_write_header(s,&opts) && !av_dict_count(opts));
    TEST(st->time_base.num == 1 && st->time_base.den == rate);
    for (int i = 0; i < n; ++i) {
        TEST(sizes[i] >= 12 && !av_new_packet(p,sizes[i]));
        if (p->size > f->peak_packet) f->peak_packet = p->size;
        pattern(p->data,p->size,i);
        p->pts = p->dts = (int64_t)i*den;
        p->duration = den;
        p->flags = keys[i] ? AV_PKT_FLAG_KEY : 0;
        TEST(!av_write_frame(s,p));
        av_packet_unref(p);
    }
    avio_flush(io);
    TEST(!io->error);
    f->trailer_writes = f->writes;
    int finish = av_write_trailer(s);
    avio_flush(io);
    f->trailer_writes = f->writes - f->trailer_writes;
    TEST(!io->error);
    f->size = lseek(file.fd,0,SEEK_END);
    if (finish < 0) rc = -1;
cleanup:
    av_packet_free(&p);
    av_dict_free(&opts);
    avformat_free_context(s);
    if (io) av_freep(&io->buffer);
    avio_context_free(&io);
    if (file.fd >= 0 && close(file.fd)) rc = __LINE__;
    return rc;
}

static int boxes(const char *path, Front *f) {
    int rc = 0, fd = open(path,O_RDONLY);
    int64_t pos = 0;
    TEST(fd >= 0);
    while (pos < f->size) {
        uint8_t b[8];
        TEST(lseek(fd,pos,SEEK_SET) == pos && read(fd,b,8) == 8);
        int64_t len = AV_RB32(b);
        TEST(len >= 8 && len <= f->size-pos);
        if (!memcmp(b+4,"moov",4)) {
            TEST(!f->moov && !f->mdat);
            f->moov = len;
        } else if (!memcmp(b+4,"free",4)) f->pad += len;
        else if (!memcmp(b+4,"mdat",4)) {
            TEST(f->moov && !f->mdat);
            f->mdat = len-8;
        }
        pos += len;
    }
    TEST(f->mdat && f->moov);
cleanup:
    if (fd >= 0) close(fd);
    return rc;
}

int front(const char *path,int n,int rate,int den,int reserve,
          const int *sizes,const int *keys,Front *f) {
    av_log_set_level(AV_LOG_ERROR);
    int rc = write_file(path,n,rate,den,reserve,sizes,keys,f);
    if (rc) return rc;
    rc = boxes(path,f);
    if (rc) return rc;
    AVFormatContext *s = avformat_alloc_context();
    AVPacket *p = av_packet_alloc();
    uint8_t *buf = av_malloc(f->peak_packet);
    TEST(s && p && buf);
    s->flags |= AVFMT_FLAG_NOPARSE | AVFMT_FLAG_NOFILLIN;
    TEST(!avformat_open_input(&s,path,NULL,NULL));
    TEST(s->nb_streams == 1);
    AVStream *st = s->streams[0];
    AVCodecParameters *c = st->codecpar;
    TEST(st->time_base.num == 1 && st->time_base.den == rate);
    TEST(c->width == 1920 && c->height == 1080 && c->codec_tag == MKTAG('h','v','c','1'));
    TEST(c->color_primaries == AVCOL_PRI_BT709 && c->color_trc == AVCOL_TRC_IEC61966_2_1);
    TEST(c->color_space == AVCOL_SPC_BT709 && c->color_range == AVCOL_RANGE_MPEG);
    TEST(c->extradata_size >= 0 && (size_t)c->extradata_size <= sizeof(f->extra));
    f->extra_size = c->extradata_size;
    if (f->extra_size) memcpy(f->extra,c->extradata,f->extra_size);
    f->passthrough = f->extra_size == sizeof(config) && !memcmp(f->extra,config,sizeof(config));
    for (int i = 0; i < n; ++i) {
        TEST(!av_read_frame(s,p));
        if (p->pts != (int64_t)i*den || p->dts != p->pts || p->duration != den)
            fprintf(stderr,"clock i=%d pts=%lld dts=%lld dur=%lld\n",i,(long long)p->pts,
                    (long long)p->dts,(long long)p->duration);
        TEST(p->pts == (int64_t)i*den && p->dts == p->pts && p->duration == den);
        TEST(!!(p->flags & AV_PKT_FLAG_KEY) == !!keys[i]);
        pattern(buf,sizes[i],i);
        TEST(p->size == sizes[i] && !memcmp(buf,p->data,sizes[i]));
        av_packet_unref(p);
    }
    TEST(av_read_frame(s,p) == AVERROR_EOF && !s->pb->error);
    f->checked = s->pb->bytes_read;
cleanup:
    avformat_close_input(&s);
    av_packet_free(&p);
    av_free(buf);
    return rc;
}
