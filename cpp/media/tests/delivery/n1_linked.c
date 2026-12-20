// Private Linux diagnostic, pinned FFmpeg 9.1. In new scratch:
// n1_linked grid.pages fresh.rgba cli.mkv   (cli.mkv from 7c072353f)
// Writes linked.mkv only on exact comparison. No control input until close.
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#define NEED(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
#define OK(x) do { int rc_=(x); if (rc_<0) { \
    fprintf(stderr,"line %d: %s: %s\n",__LINE__,#x,av_err2str(rc_)); exit(1); } } while(0)

enum { W=1920, H=1080, N=15, Pitch=W*4, Picture=H*Pitch, Cols=W/64, Sites=Cols*(H/4), Page=128 };
static const AVRational hz={60,1}, tick={1,60}, ms={1,1000};
static const uint8_t black[4]={0,0,0,255};

static long peak_kib(void) {
    struct rusage r;
    NEED(!getrusage(RUSAGE_SELF,&r));
    return r.ru_maxrss;
}

// Independent differential: two closed demuxers, each packet decoded by
// a fresh (per movie) context. Compare payloads too, not Matroska UIDs,
// encoder strings, byte offsets or total container length.
typedef struct {
    AVFormatContext *m;
    AVCodecContext *d;
    AVPacket *p;
    AVFrame *f;
    int64_t payload;
    unsigned keys;
} Reader;

static Reader reader(const char *path) {
    Reader r={.p=av_packet_alloc(), .f=av_frame_alloc()};
    OK(avformat_open_input(&r.m,path,av_find_input_format("matroska"),NULL));
    NEED(r.p && r.f && r.m->nb_streams==1);
    AVStream *s=r.m->streams[0];
    AVCodecParameters *v=s->codecpar;
    printf("%s closed=%"PRId64" private=%d pri/trc/matrix/range/chroma=%d/%d/%d/%d/%d "
           "field=%d sar=%d/%d "
           "tb=%d/%d avg=%d/%d end_us=%"PRId64"\n",path,avio_size(r.m->pb),v->extradata_size,
           v->color_primaries,v->color_trc,v->color_space,v->color_range,v->chroma_location,
           v->field_order,s->sample_aspect_ratio.num,s->sample_aspect_ratio.den,
           s->time_base.num,s->time_base.den,s->avg_frame_rate.num,s->avg_frame_rate.den,r.m->duration);
    NEED(v->codec_type==AVMEDIA_TYPE_VIDEO && v->codec_id==AV_CODEC_ID_FFV1 && v->extradata_size>0);
    NEED(v->width==W && v->height==H);
    const AVCodec *codec=avcodec_find_decoder(v->codec_id);
    NEED(codec && (r.d=avcodec_alloc_context3(codec)));
    OK(avcodec_parameters_to_context(r.d,v));
    r.d->thread_count=1;
    r.d->err_recognition=AV_EF_CRCCHECK|AV_EF_EXPLODE;
    OK(avcodec_open2(r.d,codec,NULL));
    return r;
}

static void next(Reader *r, int i) {
    AVPacket *p=r->p;
    OK(av_read_frame(r->m,p));
    NEED(!p->stream_index && p->size>0 && !p->side_data_elems && !(p->flags&AV_PKT_FLAG_CORRUPT));
    r->keys|=(unsigned)!!(p->flags&AV_PKT_FLAG_KEY)<<i;
    r->payload+=p->size;
    OK(avcodec_send_packet(r->d,p));
    OK(avcodec_receive_frame(r->d,r->f));
    NEED(r->f->format==AV_PIX_FMT_BGRA && r->f->width==W && r->f->height==H);
    NEED(!r->f->decode_error_flags && !(r->f->flags&AV_FRAME_FLAG_CORRUPT));
    NEED(r->f->pts==p->pts);
}

static void finish(Reader *r) {
    NEED(av_read_frame(r->m,r->p)==AVERROR_EOF && !r->m->pb->error);
    OK(avcodec_send_packet(r->d,NULL));
    NEED(avcodec_receive_frame(r->d,r->f)==AVERROR_EOF);
    printf("payload=%"PRId64" keys=%#x demux_read=%"PRId64"\n",
           r->payload,r->keys,r->m->pb->bytes_read);
    av_frame_free(&r->f);
    av_packet_free(&r->p);
    avcodec_free_context(&r->d);
    avformat_close_input(&r->m);
}

static void compare(const char *cli, const char *linked, const char *fresh) {
    Reader a=reader(cli);
    Reader b=reader(linked);
    AVStream *sa=a.m->streams[0], *sb=b.m->streams[0];
    AVCodecParameters *x=sa->codecpar, *y=sb->codecpar;
    int config=x->extradata_size==y->extradata_size &&
               !memcmp(x->extradata,y->extradata,x->extradata_size);
    int tags=x->color_primaries==AVCOL_PRI_BT709 && y->color_primaries==AVCOL_PRI_BT709 &&
             x->color_trc==AVCOL_TRC_IEC61966_2_1 && y->color_trc==AVCOL_TRC_IEC61966_2_1 &&
             x->color_range==y->color_range && x->color_space==y->color_space &&
             x->chroma_location==y->chroma_location;
    int clock=!av_cmp_q(sa->time_base,ms) && !av_cmp_q(sb->time_base,ms) &&
              !av_cmp_q(sa->avg_frame_rate,hz) && !av_cmp_q(sb->avg_frame_rate,hz) &&
              a.m->duration==250000 && b.m->duration==250000;
    printf("equal CodecPrivate=%d tags=%d clock_header=%d\n",config,tags,clock);
    FILE *raw=fopen(fresh,"rb");
    NEED(raw);
    unsigned payload_diff=0, flags_diff=0, clock_diff=0;
    for (int i=0;i<N;i++) {
        next(&a,i);
        next(&b,i);
        AVPacket *p=a.p, *q=b.p;
        if (p->size!=q->size || memcmp(p->data,q->data,p->size)) payload_diff|=1u<<i;
        if (p->flags!=q->flags) flags_diff|=1u<<i;
        int pts=(1000*i+30)/60;
        if (p->pts!=pts || q->pts!=pts || p->dts!=pts || q->dts!=pts ||
            p->duration!=q->duration || p->duration<16 || p->duration>17) {
            clock_diff|=1u<<i;
            printf("frame %d pts/dts/dur CLI=%"PRId64"/%"PRId64"/%"PRId64
                   " linked=%"PRId64"/%"PRId64"/%"PRId64"\n",
                   i,p->pts,p->dts,p->duration,q->pts,q->dts,q->duration);
        }
        for (int row=0;row<H;row++) {
            uint8_t rgba[Pitch];
            NEED(fread(rgba,1,Pitch,raw)==Pitch);
            const uint8_t *u=a.f->data[0]+row*a.f->linesize[0];
            const uint8_t *v=b.f->data[0]+row*b.f->linesize[0];
            for (int j=0;j<Pitch;j++) {
                int k=(j&1) ? j : (j^2);
                if (rgba[j]!=u[k] || rgba[j]!=v[k]) {
                    fprintf(stderr,"frame=%d (%d,%d) %c fresh=%u CLI=%u linked=%u\n",
                            i,j/4,row,"RGBA"[j%4],rgba[j],u[k],v[k]);
                    exit(1);
                }
            }
        }
        av_frame_unref(a.f); av_frame_unref(b.f);
        av_packet_unref(a.p); av_packet_unref(b.p);
    }
    NEED(fgetc(raw)==EOF && !ferror(raw) && !fclose(raw));
    finish(&a);
    finish(&b);
    printf("fresh=%d decoded=%d exact; diff_masks flags=%#x clock=%#x payload=%#x peak_all_KiB=%ld\n",
           N*Picture,2*N*Picture,flags_diff,clock_diff,payload_diff,peak_kib());
    NEED(config && tags && clock && !flags_diff && !clock_diff && !payload_diff);
}

// One staging block, no per-page syscall, no full payload allocation.
// Directory and bytes are consumed in order. Never read into the next frame.
typedef struct {
    uint8_t map[2][Sites], block[512*Page];
    int pages, restored, reads;
} Wire;

static void take(int fd, uint8_t *p, int n, Wire *w) {
    while (n) {
        ssize_t got=read(fd,p,n);
        if (got<0 && errno==EINTR) continue;
        NEED(got>0);
        ++w->reads;
        p+=got;
        n-=(int)got;
    }
}

static void scatter(int fd, Wire *w, AVFrame *f, int i) {
    uint8_t *now=w->map[i&1], *prev=w->map[1-(i&1)];
    take(fd,now,Sites,w);
    int left=0, pos=0, used=0;
    for (int t=0;t<Sites;t++) left+=__builtin_popcount((unsigned)now[t])*Page;
    printf(" %d",left/Page);
    w->pages+=left/Page;
    for (int t=0;t<Sites;t++) {
        unsigned mask=now[t], bits=mask|prev[t];
        for (;bits;bits&=bits-1) {
            int bit=__builtin_ctz(bits);
            const uint8_t *src=NULL;
            if (mask&(1u<<bit)) {
                if (pos==used) {
                    NEED(left>0);
                    used=left<(int)sizeof(w->block) ? left : (int)sizeof(w->block);
                    take(fd,w->block,used,w);
                    left-=used;
                    pos=0;
                }
                src=w->block+pos;
                pos+=Page;
            } else ++w->restored;
            for (int y=0;y<4;y++) {
                uint8_t *dst=f->data[0]+(4*(t/Cols)+y)*f->linesize[0]+256*(t%Cols)+32*bit;
                for (int x=0;x<32;x+=4) {
                    const uint8_t *s=src ? src+32*y+x : black;
                    dst[x]=s[2]; dst[x+1]=s[1]; dst[x+2]=s[0]; dst[x+3]=s[3];
                }
            }
        }
    }
    NEED(!left && pos==used);
}

static void encode(const char *pages, const char *tmp) {
    int fd=open(pages,O_RDONLY);
    const AVCodec *codec=avcodec_find_encoder(AV_CODEC_ID_FFV1);
    AVCodecContext *c=avcodec_alloc_context3(codec);
    AVFrame *f=av_frame_alloc();
    AVPacket *p=av_packet_alloc();
    AVFormatContext *m=NULL;
    NEED(fd>=0 && codec && c && f && p);
    OK(avformat_alloc_output_context2(&m,NULL,"matroska",tmp));
    AVStream *s=avformat_new_stream(m,NULL);
    NEED(s);
    c->width=f->width=W;
    c->height=f->height=H;
    c->pix_fmt=AV_PIX_FMT_BGRA;
    f->format=c->pix_fmt;
    c->time_base=tick;
    c->framerate=hz;
    c->thread_count=1;
    c->level=3;
    c->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
    c->color_primaries=f->color_primaries=AVCOL_PRI_BT709;
    c->color_trc=f->color_trc=AVCOL_TRC_IEC61966_2_1;
    // BGRA link is RGB/full. Detect rather than normalize away any
    // difference from the installed CLI's negotiated output tags.
    c->colorspace=f->colorspace=AVCOL_SPC_RGB;
    c->color_range=f->color_range=AVCOL_RANGE_JPEG;
    OK(avcodec_open2(c,codec,NULL)); // no GOP, slice, CRC or coder overrides
    OK(avcodec_parameters_from_context(s->codecpar,c));
    s->time_base=tick;
    s->avg_frame_rate=hz;
    OK(avio_open(&m->pb,tmp,AVIO_FLAG_WRITE));
    OK(avformat_write_header(m,NULL));
    NEED(!av_cmp_q(s->time_base,ms));
    OK(av_frame_get_buffer(f,0));
    for (int y=0;y<H;y++) {
        uint8_t *row=f->data[0]+y*f->linesize[0];
        for (int x=0;x<Pitch;x+=4) memcpy(row+x,black,4);
    }
    Wire w={0};
    int cow=0;
    size_t frame_peak=f->buf[0]->size, packet_peak=0;
    printf("encoder level=%d gop=%d slices_field=%d pages:",c->level,c->gop_size,c->slices);
    for (int i=0;i<N;i++) {
        if (!av_frame_is_writable(f)) {
            ++cow;
            OK(av_frame_make_writable(f));
            if (frame_peak<f->buf[0]->size) frame_peak=f->buf[0]->size;
        }
        scatter(fd,&w,f,i);
        f->pts=i;
        f->duration=1;
        OK(avcodec_send_frame(c,f));
        OK(avcodec_receive_packet(c,p)); // one-thread FFV1, no delay
        NEED(p->buf && p->size>0 && p->pts==i && p->dts==i);
        if (packet_peak<p->buf->size) packet_peak=p->buf->size;
        p->duration=1;
        av_packet_rescale_ts(p,tick,s->time_base);
        OK(av_write_frame(m,p));
        av_packet_unref(p);
    }
    puts("");
    uint8_t extra;
    NEED(read(fd,&extra,1)==0 && !close(fd));
    OK(avcodec_send_frame(c,NULL));
    NEED(avcodec_receive_packet(c,p)==AVERROR_EOF);
    OK(av_write_trailer(m));
    avio_flush(m->pb);
    NEED(!m->pb->error);
    printf("pages=%d restored=%d wire=%d reads=%d map_copy=0 swizzle=%d restore=%d init=%d "
           "cow=%d cow_bytes=%d canvas_writes=%d pipe=0 codec_in=%d\n",
           w.pages,w.restored,N*Sites+w.pages*Page,w.reads,w.pages*Page,w.restored*Page,
           Picture,cow,cow*Picture,(1+cow)*Picture+(w.pages+w.restored)*Page,N*Picture);
    printf("wire_scratch=%zu max_frame_buf=%zu max_packet_buf=%zu avio_written=%"PRId64
           " peak_encode_KiB=%ld\n",sizeof(w),frame_peak,packet_peak,m->pb->bytes_written,peak_kib());
    OK(avio_closep(&m->pb));
    avformat_free_context(m);
    av_packet_free(&p);
    av_frame_free(&f);
    avcodec_free_context(&c);
}

static char pending[]="n1-linked.XXXXXX";
static void cleanup(void) { unlink(pending); }

int main(int argc, char **argv) {
    NEED(argc==4);
    int fd=mkstemp(pending);
    NEED(fd>=0 && !atexit(cleanup) && !close(fd));
    encode(argv[1],pending);
    compare(argv[3],pending,argv[2]);
    NEED(!link(pending,"linked.mkv"));
    puts("PASS linked.mkv vs CLI: closed BGRA, fresh RGBA, tags, clock, configuration and packets");
    return 0;
}
