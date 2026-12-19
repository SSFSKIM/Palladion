// Include once after delivery/bridge.c. Use its forward pull, strict
// dual decode, drain and disposal without changing the legacy begin ABI.
#include "rate_check.h"
#include <libavutil/intreadwrite.h>
#include <sys/stat.h>

static int64_t rate_ms(int i, int num, int den) {
    // The whitelist bounds the largest numerator below 2^51 at INT_MAX.
    return (1000LL*i*den+num/2)/num;
}

// Collect the header on the same forward read even on the original bridge.
typedef struct {
    Pipe *pipe;
    uint8_t head[4096];
    size_t length;
} RateTap;

static int rate_pull(void *opaque, uint8_t *buf, int count) {
    RateTap *tap = opaque;
    int n = pull(tap->pipe,buf,count);
    if (n>0 && tap->length<sizeof(tap->head)) {
        size_t k = sizeof(tap->head)-tap->length;
        if (k>(size_t)n) k = n;
        memcpy(tap->head+tap->length,buf,k);
        tap->length += k;
    }
    return n;
}

static int rate_vint(const uint8_t **at, const uint8_t *end, int id, uint64_t *value) {
    if (*at>=end || !**at) return 0;
    unsigned mark = 128;
    while (!(**at & mark)) mark >>= 1;
    *value = id ? **at : **at & (mark-1);
    ++*at;
    for (; mark<128; mark <<= 1) {
        if (*at>=end) return 0;
        *value = (*value<<8) | *(*at)++;
    }
    return 1;
}

// Bounded EBML tree walk, never search for ID bytes inside SeekHead.
static int64_t rate_default(const RateTap *tap) {
    const uint64_t path[] = {0x18538067,0x1654ae6b,0xae,0x23e383};
    const uint8_t *p = tap->head, *end = p+tap->length;
    for (int depth=0; depth<4; ++depth) {
        for (;;) {
            uint64_t id,len;
            if (!rate_vint(&p,end,1,&id) || !rate_vint(&p,end,0,&len)) return -1;
            if (id==path[depth]) {
                if (len <= (uint64_t)(end-p)) end = p+len;
                else if (depth) return -1; // Only Segment may extend beyond tap.
                break;
            }
            if (len > (uint64_t)(end-p)) return -1;
            p += len;
        }
    }
    if (end==p || end-p>8) return -1;
    uint64_t ns = 0;
    while (p<end) ns = (ns<<8) | *p++;
    return ns<=INT64_MAX ? (int64_t)ns : -1;
}

static int rate_open(Session *s, const char *path, int rgb, int n, int num, int den,
                     PQRateSeal *receipt, RateTap *tap) {
    Pipe *p = &s->in;
    s->out.fd = -1;
    s->rgb = rgb;
    p->fd = open(path,O_RDONLY);
    s->pkt = av_packet_alloc();
    s->image = av_frame_alloc();
    s->tight = av_sha_alloc();
    p->digest = av_sha_alloc();
    CHECK(s->pkt && s->image && s->tight && p->digest);
    OK(av_sha_init(p->digest,256));
    p->fmt = avformat_alloc_context();
    int rc = attach(p,0);
    if (rc) return rc;
    tap->pipe = p;
    p->io->opaque = tap;
    p->io->read_packet = rate_pull;
    OK(avformat_open_input(&p->fmt,NULL,av_find_input_format("matroska"),NULL));
    CHECK(p->fmt->nb_streams == 1);
    AVStream *st = p->fmt->streams[0];
    AVCodecParameters *v = st->codecpar;
    CHECK(v->codec_type == AVMEDIA_TYPE_VIDEO && v->codec_id == AV_CODEC_ID_FFV1);
    CHECK(v->width == 1920 && v->height == 1080 && v->extradata_size > 0);
    CHECK(v->color_primaries == AVCOL_PRI_BT709 && v->color_trc == AVCOL_TRC_IEC61966_2_1);
    CHECK(rgb || (v->color_range == AVCOL_RANGE_MPEG && v->color_space == AVCOL_SPC_BT709
                  && v->chroma_location == AVCHROMA_LOC_CENTER));
    CHECK(!av_cmp_q(st->time_base,((AVRational){1,1000})));
    const AVDictionaryEntry *tag = av_dict_get(st->metadata,"PQ_RATE",NULL,0);
    char expected[48];
    snprintf(expected,sizeof(expected),"v1:%d/%d",num,den);
    int64_t end = rate_ms(n,num,den);
    int64_t ns = rate_default(tap);
    int64_t ideal = 1000000000LL*den;
    int valid_ns = ns>=ideal/num && ns<=(ideal+num-1)/num;
    AVRational reduced = {0,1};
    if (valid_ns) av_reduce(&reduced.num,&reduced.den,1000000000,ns,30000);
    int matches = !av_cmp_q(st->avg_frame_rate,reduced);
    if (!tag || strcmp(tag->value,expected) || !valid_ns || !matches || p->fmt->duration != end*1000)
        fprintf(stderr,"clock %s tag=%s ns=%lld reduced=%d/%d avg=%d/%d r=%d/%d us=%lld want=%lld\n",expected,
                tag?tag->value:"-",(long long)ns,reduced.num,reduced.den,
                st->avg_frame_rate.num,st->avg_frame_rate.den,
                st->r_frame_rate.num,st->r_frame_rate.den,(long long)p->fmt->duration,(long long)end*1000);
    CHECK(tag && !strcmp(tag->value,expected));
    CHECK(valid_ns);
    CHECK(matches);
    CHECK(p->fmt->duration == end*1000);
    receipt->default_ns = ns;
    receipt->avg_num = st->avg_frame_rate.num;
    receipt->avg_den = st->avg_frame_rate.den;
    receipt->end_ms = end;
    // Preserve the old digest as a component, never as a clock credential.
    uint8_t tags[] = {rgb,v->color_range,v->color_space,v->color_primaries,v->color_trc,
                      v->chroma_location};
    OK(av_sha_init(s->tight,256));
    av_sha_update(s->tight,tags,sizeof(tags));
    av_sha_update(s->tight,v->extradata,v->extradata_size);
    av_sha_final(s->tight,receipt->profile);
    static const uint8_t label[] = "PQ/FFV1/G6/clock-v1";
    uint8_t fields[16];
    AV_WB32(fields,num); AV_WB32(fields+4,den); AV_WB32(fields+8,1); AV_WB32(fields+12,1000);
    OK(av_sha_init(s->tight,256));
    av_sha_update(s->tight,label,sizeof(label)-1);
    av_sha_update(s->tight,receipt->profile,32);
    av_sha_update(s->tight,fields,sizeof(fields));
    av_sha_final(s->tight,receipt->domain);
    return 0;
}

// Private differential fixture only. At one non-key packet prove the
// replacement against prior truth and return its actual tight digest.
// The normal pq_rate_check always uses the supplied truth at every index.
typedef struct {
    int position;
    const void *witness;
    int (*prove_edit)(Session *, int, const void *, const uint8_t *, uint8_t *);
    uint8_t *successor;  // 32 bytes of scratch; invalid on any failure
} RateCorrection;

static int rate_packets(Session *s, int n, int num, int den, const uint8_t *truth,
                        uint8_t *cuts, PQRateSeal *receipt, struct AVSHA *part,
                        struct AVSHA *packets, const RateCorrection *edit) {
    OK(av_sha_init(packets,256));
    for (int i=0; i<n; ++i) {
        AVPacket *p = s->pkt;
        av_packet_unref(p);
        OK(av_read_frame(s->in.fmt,p));
        CHECK(!p->stream_index && p->size>0 && !p->side_data_elems);
        CHECK(p->flags == (i%6 ? 0 : AV_PKT_FLAG_KEY));
        int64_t lo = rate_ms(i,num,den), hi = rate_ms(i+1,num,den);
        CHECK(p->pts == lo && p->dts == lo);
        // Matroska's nominal duration may be used on every packet.
        // Actual boundaries are PTS through final Segment Duration.
        CHECK(p->duration >= 1000LL*den/num && p->duration <= (1000LL*den+num-1)/num);
        if (!i || p->duration < receipt->duration_min) receipt->duration_min = p->duration;
        if (!i || p->duration > receipt->duration_max) receipt->duration_max = p->duration;
        receipt->not_adjacent += p->duration != hi-lo;
        uint8_t fields[16], digest[32];
        if (!(i%6)) {
            OK(av_sha_init(part,256));
            av_sha_update(part,receipt->domain,32);
            AV_WB32(fields,i); AV_WB32(fields+4,n-i < 6 ? n-i : 6);
            av_sha_update(part,fields,8);
        }
        OK(av_sha_init(s->tight,256));
        av_sha_update(s->tight,p->data,p->size);
        av_sha_final(s->tight,digest);
        av_sha_update(packets,digest,32);
        AV_WB64(fields,lo); AV_WB64(fields+8,hi);
        av_sha_update(part,fields,16);
        av_sha_update(part,digest,32);
        const uint8_t *frame = truth+(size_t)i*32;
        int rc;
        if (edit && i == edit->position) {
            rc = edit->prove_edit(s,i,edit->witness,frame,edit->successor);
            frame = edit->successor;
        } else rc = prove(s,frame);
        if (rc) return rc;
        av_sha_update(part,frame,32);
        if (i%6 == 5 || i+1 == n) av_sha_final(part,cuts+(size_t)(i/6)*32);
    }
    av_sha_final(packets,receipt->packets);
    int64_t io[5];
    int rc = finish(s,receipt->file,io);
    if (rc) return rc;
    struct stat info;
    CHECK(!fstat(s->in.fd,&info) && io[0] == info.st_size);
    receipt->read_bytes = io[0];
    return 0;
}

static int rate_check_impl(const char *path, int rgb, int n, int num, int den,
                           const uint8_t *truth, size_t truth_bytes, uint8_t *cuts,
                           size_t cut_bytes, PQRateSeal *seal, const RateCorrection *edit) {
    CHECK(seal);
    *seal = (PQRateSeal){0};
    CHECK(path && n>0 && (rgb==0 || rgb==1) && pq_rate_valid(num,den));
    CHECK(truth && truth_bytes==32ULL*n && cuts && cut_bytes==32ULL*(1+(n-1)/6));
    CHECK(!edit || (edit->position>0 && edit->position<n && edit->position%6 &&
                    edit->witness && edit->successor && edit->prove_edit));
    PQRateSeal result = {0};
    Session *s = calloc(1,sizeof(*s));
    CHECK(s);
    RateTap tap = {0};
    int rc = rate_open(s,path,rgb,n,num,den,&result,&tap);
    struct AVSHA *part = av_sha_alloc(), *packets = av_sha_alloc();
    if (!part || !packets) rc = __LINE__;
    if (!rc) rc = rate_packets(s,n,num,den,truth,cuts,&result,part,packets,edit);
    int closed = dispose(s);
    av_free(packets);
    if (!rc && !closed) {
        uint8_t count[4];
        AV_WB32(count,n);
        av_sha_init(part,256);
        av_sha_update(part,result.domain,32);
        av_sha_update(part,count,4);
        av_sha_update(part,cuts,cut_bytes);
        av_sha_update(part,result.file,32);
        av_sha_final(part,result.publication);
        *seal = result;
    }
    av_free(part);
    return rc ? rc : closed;
}

int pq_rate_check(const char *path, int rgb, int n, int num, int den, const uint8_t *truth,
                  size_t truth_bytes, uint8_t *cuts, size_t cut_bytes, PQRateSeal *seal) {
    return rate_check_impl(path,rgb,n,num,den,truth,truth_bytes,cuts,cut_bytes,seal,NULL);
}
