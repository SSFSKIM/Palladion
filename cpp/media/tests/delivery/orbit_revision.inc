// Private full-shot differential control, included by orbit_inverse.c only.
// One fixed #51 colour patch. No producer certificate is inferred from a file.
// With no raw inputs use generated stress colours. Otherwise inputs are
// trusted, immutable, tight RGBA8 dumps of the same 120-position parent.
enum { Shot=120, Cut=48, Change=51, PatchX=1296, PatchY=632, PatchW=176, PatchH=296,
       PatchBytes=4*PatchW*PatchH };
static const uint32_t label_ids[16] = {
    260,261,262,290, 291,292,320,321, 322,350,351,352, 380,381,382,383
};

typedef struct {
    uint8_t truth[Shot*32], cuts[Shot/6*32];
    PQRateSeal seal;
} Movie;

static void shot_control(const char *file, const char *raw, int edit, Movie *out);
static void shot_patch(const char *raw, uint8_t *after);
static void shot_replace(const char *file, const Movie *old, int small, int corrupt,
                         const uint8_t *after, uint8_t *before);
static int shot_check(const char *file, const Movie *old, const OrbitWitness *w, Movie *out);

static void match_reference(const Movie *m, const Movie *fresh) {
    MUST(!memcmp(m->truth,fresh->truth,sizeof(m->truth)));
    MUST(!memcmp(m->cuts,fresh->cuts,sizeof(m->cuts)));
    MUST(!memcmp(m->seal.packets,fresh->seal.packets,32));
    MUST(m->seal.end_ms==2000 && m->seal.read_bytes>0);
}

static int revision(char **raw) {
    Movie seed, fresh, full, small, refused;
    uint8_t *before=av_malloc(PatchBytes), *after=av_malloc(PatchBytes);
    MUST(before && after);
    OrbitWitness w={PatchX,PatchY,PatchW,PatchH,before,after,PatchBytes,PatchBytes};
    shot_control("original.mkv",raw ? raw[0] : NULL,0,&seed);
    shot_patch(raw ? raw[2] : NULL,after);

    // Judge the simpler path first. Failure to configure or relocate the
    // miniature must not hide the full supplier's result.
    shot_replace("full.mkv",&seed,0,0,after,before);
    PASS(shot_check("full.mkv",&seed,&w,&full));
    shot_control("reference.mkv",raw ? raw[1] : NULL,1,&fresh);
    MUST(!memcmp(seed.seal.domain,fresh.seal.domain,32));
    for (int i=0;i<Shot;i++)
        MUST((memcmp(seed.truth+32*i,fresh.truth+32*i,32)!=0)==(i==Change));
    match_reference(&full,&fresh);

    // Reject for the specific proof failure, not just a bad clock or codec.
    after[PatchBytes-1]^=1;
    MUST(shot_check("full.mkv",&seed,&w,&refused)==ORBIT_PATCH);
    after[PatchBytes-1]^=1;
    before[0]^=1;
    MUST(shot_check("full.mkv",&seed,&w,&refused)==ORBIT_RESTORE);
    before[0]^=1;
    shot_replace("exterior.mkv",&seed,0,1,after,before);
    MUST(shot_check("exterior.mkv",&seed,&w,&refused)==ORBIT_RESTORE);
    puts("PASS full supplier vs dense + patch, undo and exterior refusals");
    MUST(!fflush(stdout));

    // No revised oracle inputs: local parameters come from encoder open.
    shot_replace("small.mkv",&seed,1,0,after,before);
    PASS(shot_check("small.mkv",&seed,&w,&small));
    match_reference(&small,&fresh);
    printf("PASS %s 120x60Hz: full and inverse vs dense, three exact refusals; "
           "original=%lld full=%lld inverse=%lld reference=%lld bytes\n",
           raw ? "supplied" : "synthetic",(long long)seed.seal.read_bytes,
           (long long)full.seal.read_bytes,(long long)small.seal.read_bytes,
           (long long)fresh.seal.read_bytes);
    av_free(before);
    av_free(after);
    return 0;
}

static void shot_end(FILE *f) {
    MUST(fgetc(f)==EOF && feof(f) && !ferror(f));
    MUST(fclose(f)==0);
}

static void shot_patch(const char *raw, uint8_t *after) {
    if (raw) {
        FILE *f=fopen(raw,"rb");
        MUST(f && fread(after,1,PatchBytes,f)==PatchBytes);
        shot_end(f);
        return;
    }
    // Same absolute pattern as the synthetic control, generated independently
    // at the patch extent. The decoder is never used to construct this input.
    AVFrame *f=av_frame_alloc();
    MUST(f);
    f->format=AV_PIX_FMT_BGRA;
    f->width=PatchW;
    f->height=PatchH;
    PASS(av_frame_get_buffer(f,32));
    pattern(f,Change,10,1,450,PatchX,PatchY);
    for (int y=0;y<PatchH;y++) for (int x=0;x<4*PatchW;x++)
        after[4*PatchW*y+x]=f->data[0][y*f->linesize[0]+(x%2 ? x : (x^2))]^1;
    av_frame_free(&f);
}

static void shot_control(const char *file, const char *raw, int edit, Movie *out) {
    FILE *input=raw ? fopen(raw,"rb") : NULL;
    MUST(!raw || input);
    AVCodecParameters *par=avcodec_parameters_alloc();
    AVCodecContext *c=orbit_encoder(0,par);
    AVFormatContext *dst=mux(file,par);
    AVFrame *f=av_frame_alloc();
    AVPacket *p=av_packet_alloc();
    struct AVSHA *h=av_sha_alloc();
    MUST(f && p && h);
    f->width=c->width;
    f->height=c->height;
    f->format=c->pix_fmt;
    PASS(av_frame_get_buffer(f,32));
    for (int i=0;i<Shot;i++) {
        PASS(av_frame_make_writable(f));
        if (input) {
            // Hash supplied rows before any channel conversion.
            PASS(av_sha_init(h,256));
            for (int y=0;y<1080;y++) {
                uint8_t row[7680], *q=f->data[0]+y*f->linesize[0];
                MUST(fread(row,1,sizeof(row),input)==sizeof(row));
                av_sha_update(h,row,sizeof(row));
                for (int x=0;x<7680;x+=4) {
                    q[x]=row[x+2]; q[x+1]=row[x+1]; q[x+2]=row[x]; q[x+3]=row[x+3];
                }
            }
            av_sha_final(h,out->truth+32*i);
        } else {
            if (i>=Cut && i<Cut+Phases) pattern(f,i,10,1,450,0,0);
            else paint(f,i,0,1);
            if (edit && i==Change)
                for (int y=PatchY;y<PatchY+PatchH;y++)
                    for (int x=4*PatchX;x<4*(PatchX+PatchW);x++)
                        f->data[0][y*f->linesize[0]+x]^=1;
            PASS(input_sha(f,1,h,out->truth+32*i));
        }
        f->pts=i;
        PASS(avcodec_send_frame(c,f));
        PASS(avcodec_receive_packet(c,p));
        MUST(p->pts==i && !!(p->flags&AV_PKT_FLAG_KEY)==(i%Phases==0));
        emit_phase(dst,p,i);
    }
    if (input) shot_end(input);
    PASS(avcodec_send_frame(c,NULL));
    MUST(avcodec_receive_packet(c,p)==AVERROR_EOF);
    int64_t written=close_file(dst);
    avcodec_parameters_free(&par);
    avcodec_free_context(&c);
    av_frame_free(&f);
    av_packet_free(&p);
    av_free(h);
    PASS(pq_rate_check(file,1,Shot,60,1,out->truth,sizeof(out->truth),
                       out->cuts,sizeof(out->cuts),&out->seal));
    MUST(written>=out->seal.read_bytes && out->seal.end_ms==2000);
    printf("%s written=%lld checked=%lld\n",file,(long long)written,(long long)out->seal.read_bytes);
}

// Gather the same absolute cells from two layouts; never use a card-blind
// contiguous crop. Slots advance in global ordinal order, not screen rows.
static void shot_strip(const AVFrame *f, int small, int i, const uint8_t *after,
                       uint8_t *before, uint8_t *strip) {
    int covered=0;
    for (int k=0;k<16;k++) {
        int left=(label_ids[k]%30)*64, top=(label_ids[k]/30)*72;
        int sx=small ? k%4*64 : left, sy=small ? k/4*72 : top;
        for (int y=0;y<72;y++) for (int x=0;x<64;x++) {
            const uint8_t *src=f->data[0]+(sy+y)*f->linesize[0]+4*(sx+x);
            uint8_t *q=strip+4*((k*72+y)*64+x);
            q[0]=src[2]; q[1]=src[1]; q[2]=src[0]; q[3]=src[3];
            int u=left+x-PatchX, v=top+y-PatchY;
            if (i==Change && u>=0 && u<PatchW && v>=0 && v<PatchH) {
                int offset=4*(v*PatchW+u);
                memcpy(before+offset,q,4);
                memcpy(q,after+offset,4);
                covered+=4;
            }
        }
    }
    MUST(covered==(i==Change ? PatchBytes : 0));
}

static void shot_replace(const char *file, const Movie *old, int small, int corrupt,
                         const uint8_t *after, uint8_t *before) {
    Session *s=calloc(1,sizeof(*s));
    RateTap tap={0};
    PQRateSeal scan={0};
    MUST(s);
    PASS(rate_open(s,"original.mkv",1,Shot,60,1,&scan,&tap));
    MUST(!memcmp(scan.domain,old->seal.domain,32));
    AVFormatContext *dst=mux(file,s->in.fmt->streams[0]->codecpar);
    PQBank *bank=NULL;
    AVPacket *joined=av_packet_alloc();
    uint8_t *strip=av_malloc(Raw);
    uint32_t order[Cells];
    for (int i=0;i<Cells;i++) order[i]=i;
    MUST(joined && strip);
    int decoded=0;
    int64_t local_bytes=0;
    for (int i=0;i<Shot;i++) {
        AVPacket *p=s->pkt;
        PASS(av_read_frame(s->in.fmt,p));
        MUST(!p->stream_index && !p->side_data_elems && p->size>0 &&
             p->flags==(i%Phases ? 0 : AV_PKT_FLAG_KEY) &&
             p->pts==rate_ms(i,60,1) && p->dts==p->pts);
        if (i<Cut || i>=Cut+Phases) {
            emit_phase(dst,p,i);
            continue;
        }
        if (i==Cut) {
            PASS(pq_bank_new_mode(&bank,450,1,16,Phases,PQ_BANK_LAZY));
            if (small) {
                // Derive the local configuration without a miniature oracle file.
                AVCodecParameters *par=avcodec_parameters_alloc();
                AVCodecContext *config=orbit_encoder(1,par);
                avcodec_free_context(&config);
                s->whole=reader(par);
                avcodec_parameters_free(&par);
            }
        }
        AVFrame *f=s->image;
        if (small) {
            AVPacket *local=inverse(bank,p,label_ids,0);
            local_bytes+=local->size;
            PASS(avcodec_send_packet(s->whole,local));
            av_packet_free(&local);
            PASS(avcodec_receive_frame(s->whole,f));
            MUST(f->width==Width && f->height==Height && f->format==AV_PIX_FMT_BGRA &&
                 !f->decode_error_flags && !(f->flags&AV_FRAME_FLAG_CORRUPT) &&
                 f->pts==p->pts && !!(f->flags&AV_FRAME_FLAG_KEY)==(i==Cut));
        } else PASS(receive_image(s,&s->whole,f));
        ++decoded;
        shot_strip(f,small,i,after,before,strip);
        PASS(release_image(s->whole,f));
        if (corrupt && i==Change) strip[3]^=1; // alpha at (1280,576), outside P
        PQBankRow row;
        PASS(pq_bank_owned(bank,i-Cut,p->data,p->size,16,label_ids,order,Cells,strip,Raw,joined,&row));
        MUST(row.packets==1 && row.relocated==16 && row.active==16);
        if (i<Change) MUST(p->size==joined->size && !memcmp(p->data,joined->data,p->size));
        Fragment a[450], b[450];
        PASS(bank_split(p->data,p->size,450,a));
        PASS(bank_split(joined->data,joined->size,450,b));
        MUST(a[383].bytes==b[383].bytes && !memcmp(a[383].data,b[383].data,a[383].bytes));
        emit_phase(dst,joined,i);
        av_packet_unref(p);
        if (i==Cut+Phases-1) {
            PASS(flush(s,&s->whole));
            PASS(pq_bank_finish(bank));
            pq_bank_drop(bank);
            bank=NULL;
        }
    }
    av_packet_free(&joined);
    av_free(strip);
    uint8_t identity[32];
    PASS(drain(s,identity));
    MUST(decoded==Phases && !bank && !memcmp(identity,old->seal.file,32) &&
         s->in.bytes==old->seal.read_bytes);
    PASS(dispose(s));
    int64_t written=close_file(dst);
    printf("%s old_read=%lld old_decoded=%d local_payload=%lld written=%lld\n",
           file,(long long)old->seal.read_bytes,decoded*(small ? Raw : 1920*1080*4),
           (long long)local_bytes,(long long)written);
}

// Successor evidence is provisional until EOF, flush, close and profile match.
static int shot_check(const char *file, const Movie *old, const OrbitWitness *w, Movie *out) {
    Movie next={0};
    memcpy(next.truth,old->truth,sizeof(next.truth));
    RateCorrection edit={Change,w,orbit_prove_edit,next.truth+32*Change};
    int rc=rate_check_impl(file,1,Shot,60,1,old->truth,sizeof(old->truth),
                           next.cuts,sizeof(next.cuts),&next.seal,&edit);
    if (rc) return rc;
    CHECK(!memcmp(next.seal.domain,old->seal.domain,32));
    for (int k=0;k<Shot/Phases;k++)
        if (k!=Cut/Phases) CHECK(!memcmp(next.cuts+32*k,old->cuts+32*k,32));
    *out=next;
    return 0;
}
