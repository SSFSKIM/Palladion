// Private Linux single-TU differential. Run in a new empty scratch directory.
// Inputs: a213d1239 history lines only, grid.rgba, fresh.rgba, optional CLI MKV.
// Or: --pages grid.pages fresh.rgba [stock.mkv]. Fixed archived W-math trial.
// Each frame: 8100 bytes (one per row-major 64x4 site), then 8x4 tight
// RGBA8 pages in site, low-bit-first order. No header, padding or trailer.
// The dense fresh reference and CLI file are opened ONLY after candidate close.
#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include "grid.c"
#include "../sparse/packet_bank.c"
#include "../sparse/rate_check.inc"

#define NEED(x) do { if (!(x)) { fprintf(stderr,"blank:%d %s\n",__LINE__,#x); exit(1); } } while(0)
#define PASS(x) do { int err_=(x); if (err_) { fprintf(stderr,"rc=%d ",err_); NEED(!err_); } } while(0)

enum { Frames=15, Grid=450, Cols=30, Tile=64*72*4, Picture=Grid*Tile, Gop=6 };
enum { Sites=270*Cols, Page=8*4*4, Wire=3898908 };
static const uint8_t rgba[4]={3,99,137,255};
static const uint8_t bgra[4]={137,99,3,255};

typedef struct {
    uint8_t hot[Frames][Grid];
    int fd, occupied, pages;
    int64_t reads, bytes;
} Source;

typedef struct {
    PQRateSeal seal;
    uint8_t cuts[3*32];
} Checked;

static Source open_grid(const char *history, const char *raw);
static Source open_pages(const char *path);
static void sparse(Source *src);
static void canvas(Source *src);
static void oracle(const char *raw, uint8_t *truth);
static void cli_observe(const char *path, const uint8_t *truth, const Checked *dense);

static Checked checked(const char *path, const uint8_t *truth) {
    Checked out={0};
    PASS(pq_rate_check(path,1,Frames,60,1,truth,Frames*32,
                       out.cuts,sizeof(out.cuts),&out.seal));
    NEED(out.seal.end_ms==250);
    printf("%s closed=%lld\n",path,(long long)out.seal.read_bytes);
    return out;
}

static void match(const Checked *a, const Checked *b) {
    NEED(!memcmp(a->seal.domain,b->seal.domain,32));
    NEED(!memcmp(a->seal.packets,b->seal.packets,32));
    NEED(!memcmp(a->cuts,b->cuts,sizeof(a->cuts)));
}

int main(int argc, char **argv) {
    NEED(argc==4 || argc==5);
    Source src=!strcmp(argv[1],"--pages") ? open_pages(argv[2]) : open_grid(argv[1],argv[2]);
    sparse(&src);
    NEED(src.occupied>0 && src.occupied<Grid*Frames);
    NEED(src.bytes==(src.pages ? Wire : src.occupied*Tile));
    printf("sparse hot=%d bytes=%lld reads=%lld\n",src.occupied,(long long)src.bytes,(long long)src.reads);
    int occupied=src.occupied;
    src.reads=src.bytes=0;
    if (src.pages) {
        src.occupied=0;
        memset(src.hot,0,sizeof(src.hot)); // no lookahead from the bank on the canvas arm
    }
    canvas(&src);
    NEED(src.occupied==occupied && src.bytes==(src.pages ? Wire : src.occupied*Tile));
    printf("canvas hot=%d bytes=%lld reads=%lld\n",src.occupied,(long long)src.bytes,(long long)src.reads);
    NEED(close(src.fd)==0);

    uint8_t truth[Frames*32], empty[Frames*32];
    oracle(argv[3],truth);
    Checked ref=checked("dense.mkv",truth);
    Checked resident=checked("canvas.mkv",truth);
    Checked joined=checked("sparse.mkv",truth);
    match(&resident,&ref);
    match(&joined,&ref);

    // Falsifier: a blanket "held means blank" plan can produce a perfectly
    // valid 15-picture file. Check every template even under occupied slots.
    struct AVSHA *sha=av_sha_alloc();
    NEED(sha);
    PASS(av_sha_init(sha,256));
    uint8_t row[7680];
    for (int x=0;x<7680;x+=4) memcpy(row+x,rgba,4);
    for (int y=0;y<1080;y++) av_sha_update(sha,row,sizeof(row));
    av_sha_final(sha,empty);
    av_free(sha);
    for (int i=1;i<Frames;i++) memcpy(empty+32*i,empty,32);
    Checked blank=checked("blank.mkv",empty);
    NEED(!memcmp(blank.seal.domain,ref.seal.domain,32));
    NEED(memcmp(empty,truth,sizeof(empty)) && memcmp(blank.seal.packets,ref.seal.packets,32));
    PQRateSeal refused={0};
    uint8_t discarded[3*32];
    NEED(pq_rate_check("blank.mkv",1,Frames,60,1,truth,sizeof(truth),
                       discarded,sizeof(discarded),&refused)!=0 && !refused.read_bytes);
    puts("PASS private 450/G6 canvas and first-export template vs fresh, all-blank refusal");
    if (src.pages) puts("PASS pages 29511 x 8x4 RGBA + 121500 directory bytes per arm");
    NEED(!fflush(stdout));
    if (argc==5) cli_observe(argv[4],truth,&ref);
    else puts("CLI NOT SUPPLIED");
    return 0;
}

static int raw_fd(const char *name) {
    int fd=open(name,O_RDONLY);
    struct stat st;
    NEED(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==Frames*Picture);
    return fd;
}

static Source open_grid(const char *history, const char *raw) {
    FILE *f=fopen(history,"r");
    NEED(f);
    Source s={0};
    for (int i=0;i<Frames;i++) {
        char line[512], prefix[32];
        int n=snprintf(prefix,sizeof(prefix),"history=%d hot=",i);
        NEED(n>0 && n<(int)sizeof(prefix) && fgets(line,sizeof(line),f));
        NEED(!strncmp(line,prefix,n) && strlen(line)==(size_t)n+Grid+1 && line[n+Grid]=='\n');
        // std::bitset prints bit 449 first.
        for (int j=0;j<Grid;j++) {
            char b=line[n+Grid-1-j];
            NEED(b=='0' || b=='1');
            s.hot[i][j]=(uint8_t)(b-'0');
            s.occupied+=s.hot[i][j];
        }
    }
    NEED(fgetc(f)==EOF && !ferror(f) && fclose(f)==0);
    s.fd=raw_fd(raw);
    return s;
}

static void pull_exact(int fd, uint8_t *dst, int n, off_t at, Source *counts) {
    while (n) {
        ssize_t nr=pread(fd,dst,n,at);
        NEED(nr>0 && nr<=n);
        if (counts) { ++counts->reads; counts->bytes+=nr; }
        dst+=nr;
        n-=(int)nr;
        at+=nr;
    }
}

static void tile_read(Source *s, int i, int id, uint8_t *dst) {
    NEED(s->hot[i][id]);
    off_t at=(off_t)i*Picture + id/Cols*72*7680 + id%Cols*256;
    for (int y=0;y<72;y++) pull_exact(s->fd,dst+256*y,256,at+7680*y,s);
}

static void solid(uint8_t *p, int bytes, const uint8_t *colour) {
    for (int x=0;x<bytes;x+=4) memcpy(p+x,colour,4);
}

static void swizzle(uint8_t *q, const uint8_t *p, int bytes) {
    for (int x=0;x<bytes;x+=4) {
        q[x]=p[x+2]; q[x+1]=p[x+1]; q[x+2]=p[x]; q[x+3]=p[x+3];
    }
}

// 3d7c72355 compact-grid.counts: (1920*1080 - blank)/32 in source order.
// Check the archived population, but discover all addresses from this wire.
static const int pages_per_frame[Frames]={
    1971,1932,1898,1933,1885,1874,1812,1809,1855,1914,2003,2069,2143,2169,2244
};

static Source open_pages(const char *path) {
    Source s={.fd=open(path,O_RDONLY),.pages=1};
    struct stat st;
    NEED(s.fd>=0 && !fstat(s.fd,&st) && S_ISREG(st.st_mode) && st.st_size==Wire);
    return s;
}

static uint8_t *read_pages(Source *s, int i) {
    int size=Sites+Page*pages_per_frame[i];
    NEED(s->bytes+size<=Wire);
    uint8_t *p=av_malloc(size);
    NEED(p);
    pull_exact(s->fd,p,size,s->bytes,s);
    int n=0;
    for (int t=0;t<Sites;t++) if (p[t]) {
        n+=__builtin_popcount((unsigned)p[t]);
        int id=t/(Cols*18)*Cols+t%Cols;
        if (!s->hot[i][id]) { s->hot[i][id]=1; ++s->occupied; }
    }
    NEED(n==pages_per_frame[i]);
    return p;
}

// One sequential payload walk. The bank needs every byte of every live
// history, even before its first appearance. The canvas already contains
// the background outside the previous map. Never use a raw grid fallback.
static int scatter(const uint8_t *p, int i, uint8_t **slots, AVFrame *frame, uint8_t *prev) {
    const uint8_t *src=p+Sites;
    int fills=0;
    for (int t=0;t<Sites;t++) {
        int row=t/Cols, col=t%Cols;
        unsigned mask=p[t], work=255;
        uint8_t *dst;
        int stride;
        if (frame) {
            work=mask|prev[t];
            prev[t]=(uint8_t)mask;
            if (!work) continue;
            stride=frame->linesize[0];
            dst=frame->data[0]+4*row*stride+256*col;
        } else {
            uint8_t *base=slots[row/18*Cols+col];
            if (!base) { NEED(!mask); continue; }
            stride=256;
            dst=base+(row%18)*1024;
        }
        for (unsigned bit=1;bit<256;bit<<=1,dst+=32) {
            if (!(work&bit)) continue;
            if (mask&bit) {
                for (int y=0;y<4;y++) {
                    if (frame) swizzle(dst+y*stride,src,32);
                    else memcpy(dst+y*stride,src,32);
                    src+=32;
                }
            } else {
                for (int y=0;y<4;y++) solid(dst+y*stride,32,frame ? bgra : rgba);
                ++fills;
            }
        }
    }
    NEED(src==p+Sites+pages_per_frame[i]*Page);
    return fills;
}

typedef struct {
    AVCodecContext *c;
    AVFrame *f;
    AVPacket *p;
} Encoder;

static Encoder encoder(int single) {
    const AVCodec *codec=avcodec_find_encoder(AV_CODEC_ID_FFV1);
    NEED(codec);
    AVCodecContext *c=avcodec_alloc_context3(codec);
    AVFrame *f=av_frame_alloc();
    AVPacket *p=av_packet_alloc();
    NEED(c && f && p);
    c->width=f->width=single ? 64 : 1920;
    c->height=f->height=single ? 72 : 1080;
    c->time_base=(AVRational){1,60};
    c->pix_fmt=AV_PIX_FMT_BGRA;
    f->format=c->pix_fmt;
    c->slices=single ? 1 : Grid;
    c->thread_count=1;
    c->level=3;
    c->gop_size=Gop;
    c->color_primaries=AVCOL_PRI_BT709;
    c->color_trc=AVCOL_TRC_IEC61966_2_1;
    if (!single) c->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
    PASS(av_opt_set_int(c->priv_data,"coder",0,0));
    PASS(av_opt_set_int(c->priv_data,"slicecrc",1,0));
    PASS(avcodec_open2(c,codec,NULL));
    PASS(av_frame_get_buffer(f,32));
    return (Encoder){c,f,p};
}

static void clear_frame(AVFrame *f) {
    for (int y=0;y<f->height;y++) solid(f->data[0]+y*f->linesize[0],4*f->width,bgra);
}

static void encode_one(Encoder e, int i) {
    e.f->pts=i;
    PASS(avcodec_send_frame(e.c,e.f));
    PASS(avcodec_receive_packet(e.c,e.p));
    NEED(e.p->pts==i && !!(e.p->flags&AV_PKT_FLAG_KEY)==(i%Gop==0));
    NEED(count_slices(e.p)==(e.f->width==64 ? 1 : Grid));
}

static void end_encoder(Encoder *e) {
    av_packet_unref(e->p);
    PASS(avcodec_send_frame(e->c,NULL));
    NEED(avcodec_receive_packet(e->c,e->p)==AVERROR_EOF);
    av_packet_free(&e->p);
    av_frame_free(&e->f);
    avcodec_free_context(&e->c);
}

static AVFormatContext *open_movie(const char *name, const Encoder *e) {
    AVFormatContext *m=NULL;
    PASS(avformat_alloc_output_context2(&m,NULL,"matroska",name));
    AVStream *s=avformat_new_stream(m,NULL);
    NEED(s && e->c->width==1920 && e->c->extradata_size>0);
    PASS(avcodec_parameters_from_context(s->codecpar,e->c));
    s->time_base=(AVRational){1,1000};
    s->avg_frame_rate=(AVRational){60,1};
    PASS(av_dict_set(&s->metadata,"PQ_RATE","v1:60/1",0));
    NEED(access(name,F_OK)==-1 && errno==ENOENT);
    PASS(avio_open(&m->pb,name,AVIO_FLAG_WRITE));
    PASS(avformat_write_header(m,NULL));
    NEED(!av_cmp_q(s->time_base,((AVRational){1,1000})));
    return m;
}

static void emit_one(AVFormatContext *m, AVPacket *p, int i) {
    NEED(count_slices(p)==Grid);
    p->flags=i%Gop ? 0 : AV_PKT_FLAG_KEY;
    p->pts=p->dts=av_rescale_q(i,(AVRational){1,60},m->streams[0]->time_base);
    p->duration=av_rescale_q(i+1,(AVRational){1,60},m->streams[0]->time_base)-p->pts;
    PASS(av_write_frame(m,p));
    av_packet_unref(p);
}

static void end_movie(AVFormatContext *m) {
    PASS(av_write_trailer(m));
    avio_flush(m->pb);
    NEED(!m->pb->error);
    printf("%s AVIO_written=%lld\n",m->url,(long long)m->pb->bytes_written);
    PASS(avio_closep(&m->pb));
    avformat_free_context(m);
}

static void oracle(const char *raw, uint8_t *truth) {
    int fd=raw_fd(raw);
    Encoder e=encoder(0);
    AVFormatContext *m=open_movie("dense.mkv",&e);
    struct AVSHA *sha=av_sha_alloc();
    NEED(sha);
    uint8_t row[7680];
    for (int i=0;i<Frames;i++) {
        PASS(av_frame_make_writable(e.f));
        PASS(av_sha_init(sha,256));
        for (int y=0;y<1080;y++) {
            pull_exact(fd,row,7680,(off_t)i*Picture+7680*y,NULL);
            av_sha_update(sha,row,7680);
            swizzle(e.f->data[0]+y*e.f->linesize[0],row,7680);
        }
        av_sha_final(sha,truth+i*32);
        encode_one(e,i);
        emit_one(m,e.p,i);
    }
    NEED(!close(fd));
    av_free(sha);
    end_encoder(&e);
    end_movie(m);
}

static void canvas(Source *s) {
    Encoder e=encoder(0);
    AVFormatContext *m=open_movie("canvas.mkv",&e);
    clear_frame(e.f);
    int clear=0, cow=0;
    uint8_t tile[Tile];
    uint8_t prev[Sites]={0};
    for (int i=0;i<Frames;i++) {
        if (!av_frame_is_writable(e.f)) {
            ++cow;
            PASS(av_frame_make_writable(e.f)); // keep prior contents, charge the copy
        }
        if (s->pages) {
            uint8_t *pages=read_pages(s,i);
            clear+=scatter(pages,i,NULL,e.f,prev);
            av_free(pages);
        } else for (int id=0;id<Grid;id++) {
            if (s->hot[i][id]) tile_read(s,i,id,tile);
            else if (i && s->hot[i-1][id]) { solid(tile,Tile,rgba); ++clear; }
            else continue;
            for (int y=0;y<72;y++)
                swizzle(e.f->data[0]+(id/Cols*72+y)*e.f->linesize[0]+id%Cols*256,tile+y*256,256);
        }
        encode_one(e,i);
        emit_one(m,e.p,i);
    }
    end_encoder(&e);
    end_movie(m);
    int payload=s->pages ? Wire-Frames*Sites : s->occupied*Tile;
    int restored=clear*(s->pages ? Page : Tile);
    printf("canvas restored=%d unit=%d cow=%d frame_writes=%d codec_in=%d\n",
           clear,s->pages ? Page : Tile,cow,(1+cow)*Picture+payload+restored,Frames*Picture);
}

// The old-study digest authenticates prefix BYTES, not the variable
// residual, the encoder configuration, or any new membership decision.
static void make_templates(PQBank *b, Encoder *cal, AVPacket **out) {
    AVPacket *ref[2];
    Fragment parts[2][Grid];
    struct AVSHA *sha=av_sha_alloc();
    NEED(sha);
    PASS(av_sha_init(sha,256));
    clear_frame(cal->f);
    for (int i=0;i<2;i++) {
        encode_one(*cal,i);
        ref[i]=av_packet_clone(cal->p);
        NEED(ref[i]);
        av_packet_unref(cal->p);
        PASS(bank_split(ref[i]->data,ref[i]->size,Grid,parts[i]));
        for (int j=0;j<Grid;j++) {
            Fragment f=parts[i][j];
            int n=b->lengths[j]-'0';
            NEED(n>=2 && n<=4 && f.bytes>n+8 && !av_crc(b->crc,0,f.data,f.bytes));
            av_sha_update(sha,f.data,n);
        }
    }
    end_encoder(cal);
    uint8_t digest[32];
    char hex[65];
    av_sha_final(sha,digest);
    av_free(sha);
    for (int k=0;k<32;k++) snprintf(hex+2*k,3,"%02x",(unsigned)digest[k]);
    NEED(!strcmp(hex,"6e9b509f79a745fd03ecac0b3c488750ae2594cec73f9cbd00c9fc3fc9cd8f30"));

    Encoder mini=encoder(1);
    clear_frame(mini.f);
    int retained=0;
    for (int i=0;i<Gop;i++) {
        encode_one(mini,i);
        Fragment *row=parts[i!=0], one;
        PASS(bank_split(mini.p->data,mini.p->size,1,&one));
        NEED(one.bytes>10 && !memcmp(row[0].data,one.data,2) &&
             !av_crc(b->crc,0,one.data,one.bytes));
        int payload=one.bytes-10;
        NEED(payload<=((1<<24)-5));
        int64_t bytes=0;
        for (int j=0;j<Grid;j++) bytes+=payload+(b->lengths[j]-'0')+8;
        AVPacket *p=out[i]=av_packet_alloc();
        NEED(p && bytes<=INT_MAX-retained);
        PASS(av_new_packet(p,(int)bytes));
        uint8_t *q=p->data;
        for (int j=0;j<Grid;j++) {
            int h=b->lengths[j]-'0', n=h+payload;
            memcpy(q,row[j].data,h);
            memcpy(q+h,one.data+2,payload);
            AV_WB24(q+n,n);
            q[n+3]=0;
            uint32_t crc=av_crc(b->crc,0,q,n+4);
            AV_WL32(q+n+4,crc);
            NEED(!av_crc(b->crc,0,q,n+8));
            q+=n+8;
        }
        NEED(q==p->data+p->size && count_slices(p)==Grid);
        if (i<2) NEED(p->size==ref[i]->size && !memcmp(p->data,ref[i]->data,p->size));
        retained+=p->size;
        av_packet_unref(mini.p);
    }
    end_encoder(&mini);
    for (int i=0;i<2;i++) av_packet_free(&ref[i]);
    printf("template retained_payload=%d cold_codec_in=%d\n",retained,2*Picture+Gop*Tile);
}

static void sparse(Source *s) {
    // One independent dense context, used only for track parameters
    // and the two constant calibration packets. No prior output exists.
    Encoder cal=encoder(0);
    AVFormatContext *m=open_movie("sparse.mkv",&cal);
    AVFormatContext *negative=open_movie("blank.mkv",&cal);
    PQBank *bank=NULL;
    PASS(pq_bank_new_mode(&bank,Grid,1,Grid,Frames,PQ_BANK_LAZY));
    AVPacket *templates[Gop], *joined=av_packet_alloc();
    NEED(joined);
    make_templates(bank,&cal,templates);
    uint32_t ids[Grid], order[Grid*18];
    for (int k=0;k<Grid*18;k++) order[k]=k;
    int live=0, calls=0, peak=0, buffered=0, fills=0;
    int64_t copied=0, replaced=0;
    for (int first=0;first<Frames;first+=Gop) {
        int stop=first+Gop<Frames ? first+Gop : Frames;
        uint8_t *pages[Gop]={0};
        if (s->pages) {
            int64_t at=s->bytes;
            for (int i=first;i<stop;i++) pages[i-first]=read_pages(s,i);
            if (s->bytes-at>buffered) buffered=(int)(s->bytes-at);
        }
        int active=0;
        for (int id=0;id<Grid;id++)
            for (int i=first;i<stop;i++)
                if (s->hot[i][id]) { ids[active++]=id; break; }
        int size=active*Tile;
        uint8_t *strip=size ? av_malloc(size) : NULL;
        NEED(!size || strip);
        uint8_t *slots[Grid]={0};
        if (s->pages)
            for (int k=0;k<active;k++) slots[ids[k]]=strip+k*Tile;
        if (size>peak) peak=size;
        int prior=calls;
        for (int i=first;i<stop;i++) {
            if (s->pages) {
                int count=scatter(pages[i-first],i,slots,NULL,NULL);
                NEED((count+pages_per_frame[i])*Page==size);
                fills+=count;
                av_free(pages[i-first]);
            } else for (int k=0;k<active;k++) {
                uint8_t *dst=strip+k*Tile;
                if (s->hot[i][ids[k]]) tile_read(s,i,ids[k],dst);
                else solid(dst,Tile,rgba); // blank before a blink, or after ink disappears
            }
            const AVPacket *bg=templates[i%Gop];
            PQBankRow row;
            PASS(pq_bank_owned(bank,i,bg->data,bg->size,active,ids,order,
                               active*18,strip,size,joined,&row));
            NEED(row.relocated==active && row.copied+row.replaced==joined->size);
            live+=row.relocated;
            calls+=row.packets;
            copied+=row.copied;
            replaced+=row.replaced;
            emit_one(m,joined,i);
        }
        NEED(calls-prior==(stop-first)*(active/16+(active%16)/4+active%4));
        printf("cut=%d length=%d union=%d group_packets=%d contexts=%d resident_slots=%d\n",
               first,stop-first,active,calls-prior,bank->count,bank->resident);
        av_free(strip);
    }
    PASS(pq_bank_finish(bank));
    pq_bank_drop(bank);
    NEED(live>=s->occupied && live<Grid*Frames);
    if (s->pages) printf("pages cut_buffer_peak=%d local_background=%d\n",buffered,fills*Page);
    end_movie(m);
    // Separate all-blank output exercises every cached fragment, including
    // all bytes the legitimate joins replaced. Not part of the candidate.
    for (int i=0;i<Frames;i++) {
        PASS(av_packet_ref(joined,templates[i%Gop]));
        emit_one(negative,joined,i);
    }
    end_movie(negative);
    av_packet_free(&joined);
    for (int i=0;i<Gop;i++) av_packet_free(&templates[i]);
    printf("sparse live=%d calls=%d strip_peak=%d retained=%lld replaced=%lld codec_in=%d\n",
           live,calls,peak,(long long)copied,(long long)replaced,2*Picture+(Gop+live)*Tile);
}

// Observe the supplied stock CLI file. It need not carry PQ_RATE. A
// successful 8-byte trailer walk is only diagnostic, not grid discovery.
static void cli_observe(const char *path, const uint8_t *truth, const Checked *dense) {
    Session *s=calloc(1,sizeof(*s));
    NEED(s);
    s->in.fd=s->out.fd=-1;
    s->rgb=1;
    s->pkt=av_packet_alloc();
    s->image=av_frame_alloc();
    s->tight=av_sha_alloc();
    struct AVSHA *packets=av_sha_alloc();
    NEED(s->pkt && s->image && s->tight && packets);
    PASS(avformat_open_input(&s->in.fmt,path,av_find_input_format("matroska"),NULL));
    AVFormatContext *m=s->in.fmt;
    NEED(m->nb_streams==1);
    AVStream *st=m->streams[0];
    AVCodecParameters *v=st->codecpar;
    NEED(v->codec_id==AV_CODEC_ID_FFV1 && v->codec_type==AVMEDIA_TYPE_VIDEO &&
         v->width==1920 && v->height==1080 && v->extradata_size>0 &&
         !av_cmp_q(st->time_base,((AVRational){1,1000})));
    uint8_t tags[]={1,v->color_range,v->color_space,v->color_primaries,v->color_trc,v->chroma_location};
    uint8_t profile[32], ordered[32];
    PASS(av_sha_init(s->tight,256));
    av_sha_update(s->tight,tags,sizeof(tags));
    av_sha_update(s->tight,v->extradata,v->extradata_size);
    av_sha_final(s->tight,profile);
    PASS(av_sha_init(packets,256));
    for (int i=0;i<Frames;i++) {
        AVPacket *p=s->pkt;
        PASS(av_read_frame(m,p));
        NEED(!p->stream_index && !p->side_data_elems && p->size>0 &&
             p->pts==rate_ms(i,60,1) && p->dts==p->pts &&
             (p->flags==AV_PKT_FLAG_KEY || (i && !p->flags)));
        uint8_t digest[32];
        PASS(av_sha_init(s->tight,256));
        av_sha_update(s->tight,p->data,p->size);
        av_sha_final(s->tight,digest);
        av_sha_update(packets,digest,32);
        PASS(prove(s,truth+32*i));
        printf("CLI i=%d key=%d trailer_walk=%d bytes=%d\n",i,!!p->flags,count_slices(p),p->size);
        av_packet_unref(p);
    }
    NEED(av_read_frame(m,s->pkt)==AVERROR_EOF && !m->pb->error);
    PASS(flush(s,&s->whole));
    PASS(flush(s,&s->part));
    av_sha_final(packets,ordered);
    av_free(packets);
    printf("CLI profile_equal=%d packets_equal=%d duration_us=%lld avg=%d/%d file=%lld\n",
           !memcmp(profile,dense->seal.profile,32),!memcmp(ordered,dense->seal.packets,32),
           (long long)m->duration,st->avg_frame_rate.num,st->avg_frame_rate.den,
           (long long)avio_size(m->pb));
    NEED(m->duration==250000);
    PASS(dispose(s));
    puts("PASS supplied CLI pictures and millisecond timeline only");
}
