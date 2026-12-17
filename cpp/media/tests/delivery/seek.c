// Private random-access controls after a full independent publication check.
#include "rates.c"

typedef struct {
    int64_t opens, bytes, calls, seeks, positions, early, max_prefix;
    int64_t entries, exact_index, index_payload;
} SeekStats;

static int seek_read(void *opaque, uint8_t *buf, int n) {
    Pipe *p = opaque;
    ++p->calls;
    ssize_t got = read(p->fd,buf,n);
    if (got<0) return AVERROR(errno);
    if (!got) return AVERROR_EOF;
    p->bytes += got;
    return (int)got;
}

static int64_t seek_jump(void *opaque, int64_t pos, int whence) {
    Pipe *p = opaque;
    if ((whence & ~AVSEEK_FORCE) == AVSEEK_SIZE) {
        struct stat st;
        return fstat(p->fd,&st) ? AVERROR(errno) : st.st_size;
    }
    return seek(opaque,pos,whence);
}

static int seek_open(Session **out, const char *path, int rgb, SeekStats *stats) {
    Session *s = *out = calloc(1,sizeof(*s));
    CHECK(s);
    s->out.fd = -1;
    s->rgb = rgb;
    Pipe *p = &s->in;
    ++stats->opens;
    p->fd = open(path,O_RDONLY);
    p->fmt = avformat_alloc_context();
    s->image = av_frame_alloc();
    s->pkt = av_packet_alloc();
    s->tight = av_sha_alloc();
    CHECK(p->fd>=0 && p->fmt && s->image && s->pkt && s->tight);
    uint8_t *buf = av_malloc(65536);
    CHECK(buf);
    p->io = avio_alloc_context(buf,65536,0,p,seek_read,NULL,seek_jump);
    if (!p->io) av_free(buf);
    CHECK(p->io && p->io->seekable);
    p->fmt->pb = p->io;
    p->fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
    OK(avformat_open_input(&p->fmt,NULL,av_find_input_format("matroska"),NULL));
    CHECK(p->fmt->nb_streams==1 && !av_cmp_q(p->fmt->streams[0]->time_base,((AVRational){1,1000})));
    return 0;
}

static int seek_part(Session *s, int base, int n, int num, int den,
                     const uint8_t *truth, int floor, SeekStats *stats) {
    AVFormatContext *ctx = s->in.fmt;
    AVStream *v = ctx->streams[0];
    int64_t at = rate_ms(base,num,den);
    int64_t target = floor ? 1000LL*base*den/num : at;
    OK(av_seek_frame(ctx,0,target,AVSEEK_FLAG_BACKWARD));
    int count = avformat_index_get_entries_count(v);
    if (count>stats->entries) {
        stats->entries = count;
        stats->index_payload = (int64_t)count*sizeof(AVIndexEntry);
    }
    for (int k=0;k<count;++k) {
        const AVIndexEntry *entry = avformat_index_get_entry(v,k);
        CHECK(entry);
        if (entry->timestamp==at && (entry->flags & AVINDEX_KEYFRAME)) {
            ++stats->exact_index;
            break;
        }
    }
    int i = -1;
    do {
        AVPacket *p = s->pkt;
        av_packet_unref(p);
        OK(av_read_frame(ctx,p));
        CHECK(!p->stream_index && p->pts>=0 && p->pts==p->dts);
        if (i<0) {
            // Map back to a unique ordinal. An earlier landing is allowed
            // only if we can decode the complete pre-roll to our target.
            int64_t first = av_rescale_q(p->pts,v->time_base,(AVRational){den,num});
            CHECK(first>=0 && first<=base && first%6==0);
            i = (int)first;
            stats->early += i<base;
            if (base-i>stats->max_prefix) stats->max_prefix = base-i;
        }
        CHECK(p->pts==rate_ms(i,num,den) && p->flags==(i%6 ? 0 : AV_PKT_FLAG_KEY));
        uint8_t digest[32];
        int rc = decode(s,&s->whole,digest);
        if (rc) return rc;
        CHECK(!memcmp(digest,truth+(size_t)i*32,32));
        ++stats->positions;
        ++i;
    } while (i<n && i<base+6);
    CHECK(!s->in.io->error);
    return flush(s,&s->whole);
}

int seek_check(const char *path, int rgb, int n, int num, int den, const uint8_t *truth,
               int retain, int floor, SeekStats *stats) {
    CHECK(n>0 && n<=MAX_FRAMES && pq_rate_valid(num,den));
    Session *s = NULL;
    *stats = (SeekStats){0};
    for (int base=(n-1)/6*6; base>=0; base-=6) {
        int rc = s ? 0 : seek_open(&s,path,rgb,stats);
        if (!rc) rc = seek_part(s,base,n,num,den,truth,floor,stats);
        if (rc || !retain || !base) {
            if (s) {
                stats->calls += s->in.calls;
                stats->bytes += s->in.bytes;
                stats->seeks += s->in.seeks;
            }
            int closed = dispose(s);
            s = NULL;
            if (rc || closed) return rc ? rc : closed;
        }
    }
    return 0;
}
