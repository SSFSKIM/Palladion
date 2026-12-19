// One private CPU TU. Trusted fixture inputs only. Run inside an empty scratch directory.
// Does reversing a grouped FFV1 relocation recover exactly the missing old exterior?
#include "grid.c"
#include "../sparse/packet_bank.c"
#include "../sparse/rate_check.inc"
#include "orbit_witness.inc"
#include <sys/resource.h>

#define MUST(x) do { if (!(x)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); exit(1); } } while(0)
#define PASS(x) do { int result_ = (x); if (result_) { fprintf(stderr,"rc=%d ",result_); MUST(!result_); } } while(0)

enum { Width=256, Height=288, Cells=288, Raw=Width*Height*4, Phases=6 };
typedef uint8_t Truth[Phases*32];
static const uint32_t ids[16] = {
    290,291,292,293, 320,321,322,323, 350,351,352,353, 380,381,382,383
};

static PQRateSeal verify(const char *name, const uint8_t *truth) {
    PQRateSeal seal;
    uint8_t cut[32];
    PASS(pq_rate_check(name,1,Phases,60,1,truth,sizeof(Truth),cut,sizeof(cut),&seal));
    MUST(seal.end_ms==100);
    return seal;
}

static AVFormatContext *mux(const char *name, const AVCodecParameters *params) {
    AVFormatContext *file=NULL;
    PASS(avformat_alloc_output_context2(&file,NULL,"matroska",name));
    AVStream *st=avformat_new_stream(file,NULL);
    MUST(st && params->extradata_size>0);
    PASS(avcodec_parameters_copy(st->codecpar,params));
    st->codecpar->format=AV_PIX_FMT_BGRA;
    st->time_base=(AVRational){1,1000};
    st->avg_frame_rate=(AVRational){60,1};
    PASS(av_dict_set(&st->metadata,"PQ_RATE","v1:60/1",0));
    MUST(access(name,F_OK)==-1 && errno==ENOENT);
    PASS(avio_open(&file->pb,name,AVIO_FLAG_WRITE));
    PASS(avformat_write_header(file,NULL));
    MUST(!av_cmp_q(st->time_base,((AVRational){1,1000})));
    return file;
}

static void emit_phase(AVFormatContext *file, AVPacket *p, int i) {
    MUST(count_slices(p)==(file->streams[0]->codecpar->width==Width ? 16 : 450));
    p->flags=i%Phases ? 0 : AV_PKT_FLAG_KEY;
    p->pts=p->dts=(1000*i+30)/60;
    p->duration=(1000*(i+1)+30)/60-p->pts;
    PASS(av_write_frame(file,p));
    av_packet_unref(p);
}

static int64_t close_file(AVFormatContext *file) {
    PASS(av_write_trailer(file));
    avio_flush(file->pb);
    MUST(!file->pb->error);
    int64_t written=file->pb->bytes_written;
    PASS(avio_closep(&file->pb));
    avformat_free_context(file);
    return written;
}

static AVCodecContext *orbit_encoder(int small, AVCodecParameters *par) {
    const AVCodec *codec=avcodec_find_encoder(AV_CODEC_ID_FFV1);
    MUST(codec && par);
    AVCodecContext *c=avcodec_alloc_context3(codec);
    MUST(c);
    c->width=small ? Width : 1920;
    c->height=small ? Height : 1080;
    c->pix_fmt=AV_PIX_FMT_BGRA;
    c->time_base=(AVRational){1,60};
    c->color_primaries=AVCOL_PRI_BT709;
    c->color_trc=AVCOL_TRC_IEC61966_2_1;
    c->level=3;
    c->gop_size=6;
    c->thread_count=1;
    c->slices=small ? 16 : 450;
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    PASS(av_opt_set_int(c->priv_data,"coder",0,0));
    PASS(av_opt_set_int(c->priv_data,"slicecrc",1,0));
    PASS(avcodec_open2(c,codec,NULL));
    PASS(avcodec_parameters_from_context(par,c));
    MUST(par->extradata_size>0);
    return c;
}

// Independent controls: old full file, fresh full edit, directly encoded small crop.
// Release each big encoder before starting any decoder.
static void control(const char *name, int small, int edit, uint8_t *truth) {
    AVCodecParameters *par=avcodec_parameters_alloc();
    AVCodecContext *c=orbit_encoder(small,par);
    AVFrame *f=av_frame_alloc();
    AVPacket *p=av_packet_alloc();
    struct AVSHA *h=av_sha_alloc();
    MUST(f && p && h);
    f->width=c->width;
    f->height=c->height;
    f->format=c->pix_fmt;
    AVFormatContext *file=mux(name,par);
    PASS(av_frame_get_buffer(f,32));
    for (int i=0;i<Phases;i++) {
        PASS(av_frame_make_writable(f));
        pattern(f,i,10,1,450,small ? 1280 : 0,small ? 648 : 0);
        if (edit && i==3) {
            for (int y=704;y<928;y++)
                for (int x=1296*4;x<1504*4;x++) f->data[0][y*f->linesize[0]+x]^=1;
        }
        if (truth) PASS(input_sha(f,1,h,truth+i*32));
        f->pts=i;
        PASS(avcodec_send_frame(c,f));
        PASS(avcodec_receive_packet(c,p));
        MUST(p->pts==i && !!(p->flags&AV_PKT_FLAG_KEY)==!i);
        emit_phase(file,p,i);
    }
    PASS(avcodec_send_frame(c,NULL));
    MUST(avcodec_receive_packet(c,p)==AVERROR_EOF);
    close_file(file);
    avcodec_parameters_free(&par);
    avcodec_free_context(&c);
    av_packet_free(&p);
    av_frame_free(&f);
    av_free(h);
}

static AVCodecContext *reader(const AVCodecParameters *par) {
    MUST(par->width==Width && par->height==Height && par->extradata_size>0);
    const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_FFV1);
    AVCodecContext *d=avcodec_alloc_context3(codec);
    MUST(codec && d);
    PASS(avcodec_parameters_to_context(d,par));
    d->thread_count=1;
    d->err_recognition=AV_EF_EXPLODE|AV_EF_CRCCHECK;
    PASS(avcodec_open2(d,codec,NULL));
    return d;
}

// Use only the dense packet, never the miniature oracle, to reconstruct small payloads.
// A wrong permutation gets its own valid CRCs and continuous entropy histories.
static AVPacket *inverse(PQBank *b, AVPacket *old, const uint32_t *map, int swap) {
    Fragment parts[450];
    PASS(bank_split(old->data,old->size,450,parts));
    int bytes=0;
    for (int k=0;k<16;k++) {
        int src=map[(swap && k<2) ? 1-k : k], dst=k/4*30+k%4;
        MUST(parts[src].bytes>8+b->lengths[src]-'0' && parts[dst].bytes>8+b->lengths[dst]-'0');
        MUST(!av_crc(b->crc,0,parts[src].data,parts[src].bytes));
        MUST(!av_crc(b->crc,0,parts[dst].data,parts[dst].bytes));
        bytes+=parts[src].bytes-b->lengths[src]+b->lengths[dst];
    }
    AVPacket *p=av_packet_alloc();
    MUST(p);
    PASS(av_new_packet(p,bytes));
    p->pts=p->dts=old->pts;
    p->flags=old->flags;
    uint8_t *q=p->data;
    for (int k=0;k<16;k++) {
        int src=map[(swap && k<2) ? 1-k : k], dst=k/4*30+k%4;
        int a=b->lengths[src]-'0', z=b->lengths[dst]-'0';
        int payload=parts[src].bytes-a-8, n=z+payload;
        MUST(payload>0 && n<(1<<24) && parts[dst].bytes>z+8);
        memcpy(q,parts[dst].data,z);
        memcpy(q+z,parts[src].data+a,payload);
        AV_WB24(q+n,n);
        q[n+3]=0;
        uint32_t crc=av_crc(b->crc,0,q,n+4);
        AV_WL32(q+n+4,crc);
        MUST(!av_crc(b->crc,0,q,n+8));
        q+=n+8;
    }
    MUST(q==p->data+bytes && count_slices(p)==16);
    return p;
}

static int check_crop(AVCodecContext *d, AVPacket *p, AVFrame *f, AVFrame *ref) {
    PASS(avcodec_send_packet(d,p));
    PASS(avcodec_receive_frame(d,f));
    MUST(f->width==Width && f->height==Height && f->format==AV_PIX_FMT_BGRA &&
         !f->decode_error_flags && !(f->flags&AV_FRAME_FLAG_CORRUPT) && f->pts==p->pts);
    int wrong=0;
    for (int y=0;y<Height;y++)
        for (int x=0;x<4*Width;x++)
            wrong+=f->data[0][y*f->linesize[0]+x]!=ref->data[0][y*ref->linesize[0]+x];
    return wrong;
}

// Convert old BGRA to the exact bank input permutation. At phase 3 overwrite
// the 208x224 subrectangle from an independent fresh RGBA patch, not a dense source.
static void restitch(AVFrame *f, int i, uint8_t *strip, uint32_t *order) {
    AVFrame *patch=av_frame_alloc();
    MUST(patch);
    if (i==3) {
        patch->width=208;
        patch->height=224;
        patch->format=AV_PIX_FMT_BGRA;
        PASS(av_frame_get_buffer(patch,32));
        pattern(patch,i,10,1,450,1296,704);
    }
    for (int y=0;y<Height;y++) for (int x=0;x<Width;x++) {
        int tile=(y/72*4+x/64)*18+(y%72)/4;
        order[tile]=tile;
        uint8_t *dst=strip+tile*1024+(y%4)*256+(x%64)*4;
        int replace=i==3 && x>=16 && x<224 && y>=56 && y<280;
        const uint8_t *src=replace ? patch->data[0]+(y-56)*patch->linesize[0]+4*(x-16)
                                   : f->data[0]+y*f->linesize[0]+4*x;
        for (int c=0;c<4;c++) dst[c]=src[c%2 ? c : 2-c]^replace;
    }
    av_frame_free(&patch);
}

#include "orbit_revision.inc"

int main(int argc, char **argv) {
    if (argc>1) {
        MUST(!strcmp(argv[1],"--revision") && (argc==2 || argc==5));
        return revision(argc==5 ? argv+2 : NULL);
    }
    Truth original, revised;
    control("seed.mkv",0,0,original);
    control("fresh.mkv",0,1,revised);
    control("small.mkv",1,0,NULL);
    for (int i=0;i<Phases;i++) MUST((memcmp(original+32*i,revised+32*i,32)!=0)==(i==3));
    PQRateSeal before=verify("seed.mkv",original), fresh=verify("fresh.mkv",revised);
    MUST(!memcmp(before.domain,fresh.domain,32));
    Session *s=calloc(1,sizeof(*s));
    RateTap tap={0};
    PQRateSeal scan={0};
    MUST(s);
    PASS(rate_open(s,"seed.mkv",1,6,60,1,&scan,&tap));
    MUST(!memcmp(scan.domain,before.domain,32));
    AVFormatContext *mini=NULL;
    PASS(avformat_open_input(&mini,"small.mkv",av_find_input_format("matroska"),NULL));
    MUST(mini->nb_streams==1);
    AVCodecContext *good=reader(mini->streams[0]->codecpar), *bad=reader(mini->streams[0]->codecpar);
    AVFormatContext *file=mux("edit.mkv",s->in.fmt->streams[0]->codecpar);
    PQBank *bank=NULL;
    PASS(pq_bank_new_mode(&bank,450,1,16,6,PQ_BANK_LAZY));
    AVFrame *pic=av_frame_alloc(), *wrong=av_frame_alloc(), *ref=av_frame_alloc();
    AVPacket *direct=av_packet_alloc(), *joined=av_packet_alloc();
    uint8_t *strip=av_malloc(Raw);
    uint32_t order[Cells];
    MUST(pic && wrong && ref && direct && joined && strip);
    ref->width=Width;
    ref->height=Height;
    ref->format=AV_PIX_FMT_BGRA;
    PASS(av_frame_get_buffer(ref,32));
    long long copied=0, replaced=0, mini_bytes=0;
    for (int i=0;i<Phases;i++) {
        AVPacket *old=s->pkt;
        PASS(av_read_frame(s->in.fmt,old));
        PASS(av_read_frame(mini,direct));
        MUST(old->pts==rate_ms(i,60,1) && old->pts==direct->pts &&
             old->flags==(i ? 0 : AV_PKT_FLAG_KEY) && old->flags==direct->flags);
        pattern(ref,i,10,1,450,1280,648);
        AVPacket *p=inverse(bank,old,ids,0), *swapped=inverse(bank,old,ids,1);
        MUST(p->size==direct->size && !memcmp(p->data,direct->data,p->size));
        mini_bytes+=p->size;
        int diff=check_crop(bad,swapped,wrong,ref);
        MUST(diff>0 && !check_crop(good,p,pic,ref));
        restitch(pic,i,strip,order);
        PQBankRow row;
        PASS(pq_bank_owned(bank,i,old->data,old->size,16,ids,order,Cells,strip,Raw,joined,&row));
        MUST(row.packets==1 && row.relocated==16 && row.active==16);
        copied+=row.copied;
        replaced+=row.replaced;
        int equal=joined->size==old->size && !memcmp(joined->data,old->data,old->size);
        MUST(i>=3 || equal);
        printf("phase=%d pts=%lld mini=%d swapped_wrong_bytes=%d joined_equals_old=%d\n",
               i,(long long)p->pts,p->size,diff,equal);
        emit_phase(file,joined,i);
        av_packet_free(&p);
        av_packet_free(&swapped);
        av_packet_unref(old);
        av_packet_unref(direct);
        av_frame_unref(pic);
        av_frame_unref(wrong);
    }
    PASS(pq_bank_finish(bank));
    pq_bank_drop(bank);
    PASS(avcodec_send_packet(good,NULL));
    MUST(avcodec_receive_frame(good,pic)==AVERROR_EOF);
    PASS(avcodec_send_packet(bad,NULL));
    MUST(avcodec_receive_frame(bad,wrong)==AVERROR_EOF);
    MUST(av_read_frame(mini,direct)==AVERROR_EOF);
    avformat_close_input(&mini);
    avcodec_free_context(&good);
    avcodec_free_context(&bad);
    av_frame_free(&pic);
    av_frame_free(&wrong);
    av_frame_free(&ref);
    av_packet_free(&direct);
    av_packet_free(&joined);
    av_free(strip);
    uint8_t identity[32];
    PASS(drain(s,identity));
    MUST(!memcmp(identity,before.file,32) && s->in.bytes==before.read_bytes);
    PASS(dispose(s));
    close_file(file);
    PQRateSeal edit=verify("edit.mkv",revised);
    MUST(!memcmp(fresh.domain,edit.domain,32) && !memcmp(fresh.packets,edit.packets,32));
    struct rusage usage;
    PASS(getrusage(RUSAGE_SELF,&usage));
    printf("seed=%lld fresh=%lld edit=%lld mini_payload=%lld copied=%lld replaced=%lld "
           "end_ms=%lld default_ns=%lld rss_KiB=%ld\n",
           (long long)before.read_bytes,(long long)fresh.read_bytes,(long long)edit.read_bytes,
           mini_bytes,copied,replaced,(long long)edit.end_ms,(long long)edit.default_ns,usage.ru_maxrss);
    puts("PASS BGRA 450/16x6 inverse, negative, forward, closed dual decode + ordered packets");
    return 0;
}
