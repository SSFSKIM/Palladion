// Private Linux diagnostic, pinned FFmpeg 9.1. In new scratch:
// n1_linked grid.pages fresh.rgba cli.mkv   (cli.mkv from 7c072353f)
// Writes linked.mkv only on exact comparison. No control input until close.
// Or build as a producer-side receiver with -DN1_BORROW; see n1_borrow.h.
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#define NEED(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
#define OK(x) do { int rc_=(x); if (rc_<0) { \
    fprintf(stderr,"line %d: %s: %s\n",__LINE__,#x,av_err2str(rc_)); exit(1); } } while(0)

enum { W=1920, H=1080, N=15, Pitch=W*4, Picture=H*Pitch, Cols=W/64, Sites=Cols*(H/4), Page=128 };
enum { Block=512*Page };
static const AVRational hz={60,1}, tick={1,60}, ms={1,1000};
static const uint8_t black[4]={0,0,0,255};

static long peak_kib(void) {
    struct rusage r;
    NEED(!getrusage(RUSAGE_SELF,&r));
    return r.ru_maxrss;
}

#ifdef N1_BORROW
#include "n1_borrow.h"
#else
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

// CLI and linked FFmpeg write a bounded EBML header then a finite Segment.
// Reject even truncation after the last packet or an ignored trailing byte.
static int64_t size_field(FILE *f, const uint8_t id[4]) {
    uint8_t tag[4];
    NEED(fread(tag,1,4,f)==4 && !memcmp(tag,id,4));
    int head=fgetc(f);
    NEED(head>0);
    unsigned mark=128;
    while (!(head&mark)) mark>>=1;
    int64_t length=head&(mark-1), unknown=mark-1;
    for (;mark<128;mark<<=1) {
        int byte=fgetc(f);
        NEED(byte!=EOF);
        length=length*256+byte;
        unknown=unknown*256+255;
    }
    NEED(length!=unknown);
    return length;
}

static struct stat extent(const char *path) {
    struct stat st;
    NEED(!lstat(path,&st) && S_ISREG(st.st_mode));
    FILE *f=fopen(path,"rb");
    NEED(f);
    int64_t header=size_field(f,(uint8_t[]){0x1a,0x45,0xdf,0xa3});
    NEED(header<st.st_size && !fseeko(f,header,SEEK_CUR));
    int64_t segment=size_field(f,(uint8_t[]){0x18,0x53,0x80,0x67});
    off_t at=ftello(f);
    NEED(at>=0 && st.st_size-at==segment && !fclose(f));
    return st;
}

static Reader reader(const char *path) {
    Reader r={.p=av_packet_alloc(), .f=av_frame_alloc()};
    OK(avformat_open_input(&r.m,path,av_find_input_format("matroska"),NULL));
    NEED(r.p && r.f && r.m->nb_streams==1);
    AVStream *s=r.m->streams[0];
    AVCodecParameters *v=s->codecpar;
    printf("%s closed=%"PRId64" private=%d pri/trc/matrix/range/chroma=%d/%d/%d/%d/%d "
           "field=%d sar=%d/%d codec_sar=%d/%d "
           "tb=%d/%d avg=%d/%d end_us=%"PRId64"\n",path,avio_size(r.m->pb),v->extradata_size,
           v->color_primaries,v->color_trc,v->color_space,v->color_range,v->chroma_location,
           v->field_order,s->sample_aspect_ratio.num,s->sample_aspect_ratio.den,
           v->sample_aspect_ratio.num,v->sample_aspect_ratio.den,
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
    NEED(!r->f->decode_error_flags && !(r->f->flags&(AV_FRAME_FLAG_CORRUPT|AV_FRAME_FLAG_INTERLACED)));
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
    struct stat control=extent(cli), candidate=extent(linked);
    NEED(control.st_dev!=candidate.st_dev || control.st_ino!=candidate.st_ino);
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
    // CLI 7c072353f declares progressive and leaves stream SAR unspecified.
    // Identical FFV1 packets alone missed the unknown field order at 7bb837066.
    int progressive=x->field_order==AV_FIELD_PROGRESSIVE && y->field_order==AV_FIELD_PROGRESSIVE;
    int sar=sa->sample_aspect_ratio.num==0 && sa->sample_aspect_ratio.den==1 &&
            sb->sample_aspect_ratio.num==0 && sb->sample_aspect_ratio.den==1 &&
            x->sample_aspect_ratio.num==y->sample_aspect_ratio.num &&
            x->sample_aspect_ratio.den==y->sample_aspect_ratio.den;
    int clock=!av_cmp_q(sa->time_base,ms) && !av_cmp_q(sb->time_base,ms) &&
              !av_cmp_q(sa->avg_frame_rate,hz) && !av_cmp_q(sb->avg_frame_rate,hz) &&
              a.m->duration==250000 && b.m->duration==250000;
    printf("equal CodecPrivate=%d tags=%d progressive=%d sar=%d clock_header=%d\n",
           config,tags,progressive,sar,clock);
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
    NEED(config && tags && progressive && sar && clock && !flags_diff && !clock_diff && !payload_diff);
}

typedef struct N1Writer N1Writer;
#endif

// File driver: alternate maps and refill at most one bounded block.
// In-process: retain only the last full support, never a patch directory.
typedef struct {
#ifdef N1_BORROW
    uint8_t prev[Sites];
#else
    uint8_t map[2][Sites], block[Block];
#endif
    // At most 600 * 64,800 pages and 599 * 8,100 copied map bytes.
    // Only the 15-position file driver uses reads. Widen before pricing.
    int pages, restored, reads, map_copy;
} Wire;

struct N1Writer {
    AVFormatContext *m;
    AVCodecContext *c;
    AVPacket *p;
    AVFrame *f;
    Wire wire;
    size_t frame_peak, packet_peak;
    unsigned count, limit;
    int lane_groups; // subset of wire.pages that carry masks instead of full pages
    int64_t lane_bytes;
    int cow;
};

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

typedef struct {
    int fd;
    uint8_t *block; // file only
    const uint8_t *payload; // borrowed only
    size_t bytes;
    const uint8_t *support; // patch only, owned by receiver
} Input;

static int group_count(const uint8_t *now, const uint8_t *support) {
    int count=0;
    for (int t=0;t<Sites;t++) {
        if (support) NEED(!(now[t]&~support[t]));
        count+=__builtin_popcount((unsigned)now[t]);
    }
    return count;
}

static void scatter(Wire *w, AVFrame *f, const uint8_t *now, const uint8_t *prev,
                    Input in) {
    int groups=group_count(now,in.support);
    int left=groups*Page, pos=0, used=0;
    w->pages+=groups;
    if (!in.block) {
        NEED(in.bytes==(size_t)left && (!in.bytes || in.payload));
        used=left;
        left=0;
    }
    for (int t=0;t<Sites;t++) {
        unsigned mask=now[t], bits=mask|prev[t];
        for (;bits;bits&=bits-1) {
            int bit=__builtin_ctz(bits);
            const uint8_t *src=NULL;
            if (mask&(1u<<bit)) {
                if (pos==used) {
                    NEED(in.block && left>0);
                    used=left<Block ? left : Block;
                    take(in.fd,in.block,used,w);
                    in.payload=in.block;
                    left-=used;
                    pos=0;
                }
                src=in.payload+pos;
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

static N1Writer *begin(const char *tmp) {
    N1Writer *w=calloc(1,sizeof(*w));
    NEED(w);
    w->limit=N;
    const AVCodec *codec=avcodec_find_encoder(AV_CODEC_ID_FFV1);
    AVCodecContext *c=avcodec_alloc_context3(codec);
    AVFrame *f=av_frame_alloc();
    AVPacket *p=av_packet_alloc();
    AVFormatContext *m=NULL;
    NEED(codec && c && f && p);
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
    c->field_order=AV_FIELD_PROGRESSIVE;
    c->sample_aspect_ratio=f->sample_aspect_ratio=(AVRational){0,1};
    c->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
    c->color_primaries=f->color_primaries=AVCOL_PRI_BT709;
    c->color_trc=f->color_trc=AVCOL_TRC_IEC61966_2_1;
    // BGRA link is RGB/full. Detect rather than normalize away any
    // difference from the installed CLI's negotiated output tags.
    c->colorspace=f->colorspace=AVCOL_SPC_RGB;
    c->color_range=f->color_range=AVCOL_RANGE_JPEG;
    OK(avcodec_open2(c,codec,NULL)); // no GOP, slice, CRC or coder overrides
    OK(avcodec_parameters_from_context(s->codecpar,c));
    NEED(s->codecpar->field_order==AV_FIELD_PROGRESSIVE);
    s->sample_aspect_ratio=c->sample_aspect_ratio;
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
    w->f=f; w->p=p; w->c=c; w->m=m;
    w->frame_peak=f->buf[0]->size;
    printf("encoder level=%d gop=%d slices_field=%d\n",c->level,c->gop_size,c->slices);
    return w;
}

static AVFrame *writable_canvas(N1Writer *w) {
    AVFrame *f=w->f;
    NEED(w->count<w->limit);
    if (!av_frame_is_writable(f)) {
        ++w->cow;
        OK(av_frame_make_writable(f));
        if (w->frame_peak<f->buf[0]->size) w->frame_peak=f->buf[0]->size;
    }
    return f;
}

static void encode_canvas(N1Writer *w, int groups) {
    // We own the AVFrame header, not necessarily its pixel storage.
    // Holds advance PTS and FFV1 history without writing any pixels.
    NEED(w->count<w->limit);
    AVFrame *f=w->f;
    AVPacket *p=w->p;
    printf("position=%u pages=%d\n",w->count,groups);
    f->pts=w->count;
    f->duration=1;
    OK(avcodec_send_frame(w->c,f));
    OK(avcodec_receive_packet(w->c,p)); // one-thread FFV1, no delay
    NEED(p->buf && p->size>0 && p->pts==f->pts && p->dts==f->pts);
    if (w->packet_peak<p->buf->size) w->packet_peak=p->buf->size;
    p->duration=1;
    av_packet_rescale_ts(p,tick,w->m->streams[0]->time_base);
    OK(av_write_frame(w->m,p));
    av_packet_unref(p);
    ++w->count;
}

static void submit(N1Writer *w, const uint8_t *now, const uint8_t *prev,
                   Input in) {
    int before=w->wire.pages;
    scatter(&w->wire,writable_canvas(w),now,prev,in);
    encode_canvas(w,w->wire.pages-before);
}

static void release_writer(N1Writer *w) {
    avformat_free_context(w->m);
    av_packet_free(&w->p);
    av_frame_free(&w->f);
    avcodec_free_context(&w->c);
    free(w);
}

static void end(N1Writer *w) {
    NEED(w && w->count==w->limit);
    AVFormatContext *m=w->m;
    OK(avcodec_send_frame(w->c,NULL));
    NEED(avcodec_receive_packet(w->c,w->p)==AVERROR_EOF);
    OK(av_write_trailer(m));
    avio_flush(m->pb);
    NEED(!m->pb->error);
    Wire *in=&w->wire;
    const int64_t frames=w->count, descriptors=(int64_t)w->lane_groups*4;
    const int64_t swizzle=(int64_t)(in->pages-w->lane_groups)*Page+w->lane_bytes;
    const int64_t restore=(int64_t)in->restored*Page, copy=(int64_t)w->cow*Picture;
    if (w->lane_groups)
        printf("lane_groups=%d lane_mask_bytes=%"PRId64" lane_rgba_bytes=%"PRId64"\n",
               w->lane_groups,descriptors,w->lane_bytes);
    printf("pages=%d restored=%d wire=%"PRId64" reads=%d map_copy=%d swizzle=%"PRId64
           " restore=%"PRId64" init=%d cow=%d cow_bytes=%"PRId64
           " canvas_writes=%"PRId64" pipe=0 codec_in=%"PRId64"\n",
           in->pages,in->restored,frames*Sites+descriptors+swizzle,in->reads,in->map_copy,
           swizzle,restore,Picture,w->cow,copy,copy+Picture+swizzle+restore,frames*Picture);
    printf("wire_scratch=%zu max_frame_buf=%zu max_packet_buf=%zu avio_written=%"PRId64
           " process_peak_KiB=%ld\n",sizeof(*in),w->frame_peak,w->packet_peak,
           m->pb->bytes_written,peak_kib());
    OK(avio_closep(&m->pb));
    release_writer(w);
}

#ifdef N1_BORROW
N1Writer *n1_open(const char *unchecked) {
    NEED(unchecked && unchecked[0]=='/');
    int fd=open(unchecked,O_WRONLY|O_CREAT|O_EXCL,0600);
    NEED(fd>=0 && !close(fd));
    return begin(unchecked);
}

N1Writer *n1_open_window(const char *unchecked) {
    N1Writer *w=n1_open(unchecked);
    w->limit=600;
    return w;
}

void n1_push(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
             const void *rgba, size_t bytes) {
    NEED(w && position==w->count && mask && sites==Sites);
    submit(w,mask,w->wire.prev,(Input){.payload=rgba,.bytes=bytes});
    if (w->count<w->limit) {
        memcpy(w->wire.prev,mask,Sites);
        w->wire.map_copy+=Sites;
    }
}

void n1_patch(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
              const void *rgba, size_t bytes) {
    NEED(w && w->count && position==w->count && mask && sites==Sites);
    if (!bytes) {
        // Only a patch holds omissions. A zero-page full push may need
        // to clear every page of the previous support.
        NEED(!group_count(mask,w->wire.prev));
        encode_canvas(w,0);
        return;
    }
    // No disappearing bits in this scatter. A later full push must still
    // clear from the last full support, including pages held across patches.
    submit(w,mask,mask,(Input){.payload=rgba,.bytes=bytes,.support=w->wire.prev});
}

void n1_lanes(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
              const uint32_t *lanes, size_t groups, const void *rgba, size_t bytes) {
    NEED(w && w->count && position==w->count && w->count<w->limit && mask && sites==Sites);
    // Validate the directory before indexing descriptors, and validate all
    // descriptors before reading pixels or making the canvas writable.
    NEED(groups==(size_t)group_count(mask,w->wire.prev) && (!groups || lanes));
    size_t expected=0;
    for (size_t j=0;j<groups;j++) {
        NEED(lanes[j]);
        expected+=4*__builtin_popcount(lanes[j]);
    }
    NEED(bytes==expected && (!bytes || rgba));
    if (!groups) {
        encode_canvas(w,0);
        return;
    }

    AVFrame *f=writable_canvas(w);
    const uint8_t *src=rgba;
    size_t group=0, used=0;
    for (int t=0;t<Sites;t++) {
        for (unsigned bits=mask[t];bits;bits&=bits-1) {
            int x=64*(t%Cols)+8*__builtin_ctz(bits);
            int y=4*(t/Cols);
            for (uint32_t m=lanes[group++];m;m&=m-1) {
                int lane=__builtin_ctz(m);
                uint8_t *dst=f->data[0]+(y+lane/8)*f->linesize[0]+4*(x+lane%8);
                dst[0]=src[used+2]; dst[1]=src[used+1];
                dst[2]=src[used];   dst[3]=src[used+3];
                used+=4;
            }
        }
    }
    NEED(group==groups && used==bytes);
    // Neither the omitted lanes nor the retained full support change.
    w->wire.pages+=(int)groups;
    w->lane_groups+=(int)groups;
    w->lane_bytes+=(int64_t)bytes;
    encode_canvas(w,(int)groups);
}

void n1_close(N1Writer *w) { end(w); }

void n1_abandon(N1Writer *w) {
    avio_closep(&w->m->pb);
    release_writer(w);
}
#else
static void encode(const char *pages, const char *tmp) {
    int fd=open(pages,O_RDONLY);
    NEED(fd>=0);
    N1Writer *w=begin(tmp);
    for (int i=0;i<N;i++) {
        uint8_t *now=w->wire.map[i&1], *prev=w->wire.map[1-(i&1)];
        take(fd,now,Sites,&w->wire);
        submit(w,now,prev,(Input){.fd=fd,.block=w->wire.block});
    }
    uint8_t extra;
    NEED(read(fd,&extra,1)==0 && !close(fd));
    end(w);
}

static char pending[]="n1-linked.XXXXXX";
static void cleanup(void) { unlink(pending); }

int main(int argc, char **argv) {
    if (argc==5 && !strcmp(argv[1],"--check")) {
        compare(argv[4],argv[2],argv[3]);
        NEED(!link(argv[2],"borrowed.mkv"));
        puts("PASS borrowed.mkv vs CLI: closed BGRA, fresh RGBA, tags, clock, configuration and packets");
        return 0;
    }
    NEED(argc==4);
    int fd=mkstemp(pending);
    NEED(fd>=0 && !atexit(cleanup) && !close(fd));
    encode(argv[1],pending);
    compare(argv[3],pending,argv[2]);
    NEED(!link(pending,"linked.mkv"));
    puts("PASS linked.mkv vs CLI: closed BGRA, fresh RGBA, tags, clock, configuration and packets");
    return 0;
}
#endif
