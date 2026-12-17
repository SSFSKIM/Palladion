// One serial grouped FFV1 stream per active shape. No renderer dependencies.
#include "packet_bank.h"
#include <libavcodec/avcodec.h>
#include <libavutil/crc.h>
#include <libavutil/opt.h>
#include <stdlib.h>
#include <string.h>

enum { BANK_MAX = 450, BANK_CONTEXTS = BANK_MAX/16+6 };
#define REQUIRE_BANK(x) do { if (!(x)) return __LINE__; } while (0)

// Generated evidence: 031a4e7c0 --profiles; pinned in
// docs/doperpowers/ledgers/2026-12-17-ffv1-profiles.txt.
static const char *const bank_lengths[] = {
    // 100 YUV420P
    "223333333323333333333333333344333333334433334444443333444444333344444433334"
    "4444433444444443344444444",
    // 100 BGRA
    "223333333333333333333333333344333333334433334444443333444444333344444433334"
    "4444433444444443344444444",
    // 225 YUV420P
    "223333333333333233333333333333333333334444444333333334444444333344444444444"
    "333344444444444333344444444444333344444444444334444444444444334444444444444"
    "334444444444444334444444444444334444444444444334444444444444334444444444444",
    // 225 BGRA
    "223333333333333333333333333333333333334444444333333334444444333344444444444"
    "333344444444444333344444444444333344444444444334444444444444334444444444444"
    "334444444444444334444444444444334444444444444334444444444444334444444444444",
    // 450 YUV420P
    "223333333333333333333333333333233333333333333344444444444444333333334444444"
    "444444444444444333333334444444444444444444444333344444444444444444444444444"
    "333344444444444444444444444444333344444444444444444444444444333344444444444"
    "444444444444444334444444444444444444444444444334444444444444444444444444444"
    "334444444444444444444444444444334444444444444444444444444444334444444444444"
    "444444444444444334444444444444444444444444444334444444444444444444444444444",
    // 450 BGRA
    "223333333333333343434343434343333333333333333344444444444444333333334444444"
    "444444444444444333333334444444444444444444444333344444444444444444444444444"
    "333344444444444444444444444444333344444444444444444444444444333344444444444"
    "444444444444444334444444444444444444444444444334444444444444444444444444444"
    "334444444444444444444444444444334444444444444444444444444444334444444444444"
    "444444444444444334444444444444444444444444444334444444444444444444444444444",
};

typedef struct {
    AVCodecContext *codec;
    AVFrame *frame;
    AVPacket *pkt;
    int side;
    int64_t next;
} Group;

struct PQBank {
    Group groups[BANK_CONTEXTS];
    int grid, cols, tw, th, rgb, cap, positions, count, resident;
    int next, active, blocked, planned;
    uint32_t ids[BANK_MAX];
    const char *lengths;
    const AVCRC *crc;
    uint8_t *joined;
    int capacity;
};

void pq_bank_drop(PQBank *b) {
    if (!b) return;
    for (int i = 0; i < b->planned; ++i) {
        Group *g = &b->groups[i];
        av_packet_free(&g->pkt);
        av_frame_free(&g->frame);
        avcodec_free_context(&g->codec);
    }
    free(b->joined);
    free(b);
}

static int bank_group(PQBank *b, Group *g) {
    int side = g->side;
    const AVCodec *enc = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    REQUIRE_BANK(enc);
    AVCodecContext *c = g->codec = avcodec_alloc_context3(enc);
    AVFrame *f = g->frame = av_frame_alloc();
    g->pkt = av_packet_alloc();
    REQUIRE_BANK(c && f && g->pkt);
    c->width = f->width = side*b->tw*64;
    c->height = f->height = side*b->th*4;
    c->time_base = (AVRational){1,30};
    c->pix_fmt = b->rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->format = c->pix_fmt;
    c->level = 3;
    c->gop_size = 6;
    c->thread_count = 1;
    c->slices = side*side;
    REQUIRE_BANK(!av_opt_set_int(c->priv_data,"coder",0,0));
    REQUIRE_BANK(!av_opt_set_int(c->priv_data,"slicecrc",1,0));
    REQUIRE_BANK(!avcodec_open2(c,enc,NULL));
    REQUIRE_BANK(!av_frame_get_buffer(f,32));
    ++b->count;
    b->resident += side*side;
    return 0;
}

int pq_bank_new(PQBank **out, int grid, int rgb, int capacity, int positions) {
    return pq_bank_new_mode(out,grid,rgb,capacity,positions,PQ_BANK_EAGER);
}

int pq_bank_new_mode(PQBank **out, int grid, int rgb, int capacity, int positions, int mode) {
    REQUIRE_BANK(out);
    *out = NULL;
    REQUIRE_BANK(grid == 100 || grid == 225 || grid == 450);
    REQUIRE_BANK(mode >= PQ_BANK_EAGER && mode <= PQ_BANK_PAD81);
    REQUIRE_BANK(mode != PQ_BANK_PAD81 || (grid==225 && capacity<=79));
    REQUIRE_BANK((rgb == 0 || rgb == 1) && capacity > 0 && capacity <= grid && positions > 0);
    PQBank *b = *out = calloc(1,sizeof(*b));
    REQUIRE_BANK(b);
    b->blocked = 1;
    b->grid = grid;
    b->rgb = rgb;
    b->cap = capacity;
    b->positions = positions;
    b->cols = grid == 100 ? 10 : grid == 225 ? 15 : 30;
    b->tw = 30/b->cols;
    b->th = 270/(grid/b->cols);
    b->lengths = bank_lengths[(grid == 100 ? 0 : grid == 225 ? 2 : 4)+rgb];
    b->crc = av_crc_get_table(AV_CRC_32_IEEE);
    REQUIRE_BANK(b->crc && (int)strlen(b->lengths) == grid);
    if (mode==PQ_BANK_PAD81 && capacity>=70) b->groups[b->planned++].side = 9;
    for (int side = 4; side >= 1; side /= 2) {
        int n = capacity/(side*side);
        if (side < 4 && n > 3) n = 3;
        for (int k = 0; k < n; ++k) {
            REQUIRE_BANK(b->planned < BANK_CONTEXTS);
            Group *g = &b->groups[b->planned++];
            g->side = side;
            if (mode==PQ_BANK_EAGER) {
                int rc = bank_group(b,g);
                if (rc) return rc;
            }
        }
    }
    b->blocked = 0;
    return 0;
}

static void bank_tile(const PQBank *b, AVFrame *f, int x, int y, int tile,
                      const uint8_t *data, int tiles) {
    if (b->rgb) {
        for (int r = 0; r < 4; ++r) {
            const uint8_t *p = data+1024*tile+256*r;
            uint8_t *q = f->data[0]+(y+r)*f->linesize[0]+4*x;
            for (int i = 0; i < 256; i += 4) {
                q[i] = p[i+2]; q[i+1] = p[i+1]; q[i+2] = p[i]; q[i+3] = p[i+3];
            }
        }
    } else {
        for (int r = 0; r < 4; ++r)
            memcpy(f->data[0]+(y+r)*f->linesize[0]+x,data+tile*256+r*64,64);
        for (int r = 0; r < 2; ++r) {
            const uint8_t *p = data+tiles*256+tile*128+r*64;
            uint8_t *u = f->data[1]+(y/2+r)*f->linesize[1]+x/2;
            uint8_t *v = f->data[2]+(y/2+r)*f->linesize[2]+x/2;
            for (int i = 0; i < 32; ++i) { u[i] = p[2*i]; v[i] = p[2*i+1]; }
        }
    }
}

typedef struct { const uint8_t *data; int bytes; } Fragment;

// Only unused right/bottom slots on the 225-grid 9x9 arm. Local
// scratch, black with alpha zero or limited-range black and neutral UV.
static void bank_fill(const PQBank *b, AVFrame *f, int k) {
    for (int p=0; p<(b->rgb ? 1 : 3); ++p) {
        int bytes = b->rgb ? 512 : 128 >> !!p;
        int rows = 72 >> !!p;
        for (int y=0; y<rows; ++y)
            memset(f->data[p]+(k/9*rows+y)*f->linesize[p]+(k%9)*bytes,
                   b->rgb ? 0 : p ? 128 : 16,bytes);
    }
}

static int bank_split(const uint8_t *p, int end, int n, Fragment *parts) {
    while (n) {
        REQUIRE_BANK(end > 8 && !p[end-5]);
        int bytes = (p[end-8]<<16)+(p[end-7]<<8)+p[end-6];
        REQUIRE_BANK(bytes > 0 && bytes <= end-8);
        end -= bytes+8;
        parts[--n] = (Fragment){p+end,bytes+8};
    }
    REQUIRE_BANK(!end);
    return 0;
}

static int bank_join(PQBank *b, int position, const uint8_t *seed, int size,
                   int active, const uint32_t *ids, const uint32_t *source,
                   int source_count, const uint8_t *strip, int bytes,
                   const uint8_t **out, AVPacket *packet, PQBankRow *row) {
    REQUIRE_BANK(b && !b->blocked);
    b->blocked = 1;
    REQUIRE_BANK((out || packet) && row && seed);
    if (out) *out = NULL;
    if (packet) REQUIRE_BANK(!packet->data && !packet->buf && !packet->side_data_elems);
    *row = (PQBankRow){b->grid,b->cap,b->count,b->resident,position,active,0,0,0,0,0};
    REQUIRE_BANK(position == b->next && position < b->positions);
    REQUIRE_BANK(active >= 0 && active <= b->cap);
    int cells = b->tw*b->th, total = active*cells;
    REQUIRE_BANK(source_count == total && bytes == total*(b->rgb ? 1024 : 384));
    REQUIRE_BANK(!active || (strip && ids && source));
    uint8_t seen[8100] = {0};
    for (int i = 0; i < total; ++i) {
        REQUIRE_BANK(source[i] < (uint32_t)total && !seen[source[i]]);
        seen[source[i]] = 1;
    }
    for (int i = 0; i < active; ++i)
        REQUIRE_BANK(ids[i] < (uint32_t)b->grid && (!i || ids[i-1] < ids[i]));
    if (position%6 == 0) {
        b->active = active;
        if (active) memcpy(b->ids,ids,active*sizeof(*ids));
    } else REQUIRE_BANK(active == b->active && (!active || !memcmp(b->ids,ids,active*sizeof(*ids))));

    Fragment old[BANK_MAX], parts[81], residual[BANK_MAX] = {{0}};
    REQUIRE_BANK(!bank_split(seed,size,b->grid,old));
    for (int i = 0; i < b->grid; ++i)
        REQUIRE_BANK(old[i].bytes > 8+b->lengths[i]-'0');
    // The group packets stay alive only until this position is assembled.
    int assigned = 0;
    for (int i = 0; i < b->planned; ++i) {
        Group *g = &b->groups[i];
        int side = g->side, n = side*side;
        if (side==9 ? active<70 : assigned+n>active) continue;
        int used = side==9 ? active : n;
        if (!g->codec) {
            REQUIRE_BANK(position%6 == 0);
            int rc = bank_group(b,g);
            if (rc) return rc;
        }
        REQUIRE_BANK(g->next%6 == position%6);
        AVFrame *f = g->frame;
        REQUIRE_BANK(!av_frame_make_writable(f));
        for (int k = used; k < n; ++k) bank_fill(b,f,k);
        for (int k = 0; k < used; ++k)
            for (int t = 0; t < cells; ++t) {
                int x = ((k%side)*b->tw+t%b->tw)*64;
                int y = ((k/side)*b->th+t/b->tw)*4;
                bank_tile(b,f,x,y,source[(assigned+k)*cells+t],strip,total);
            }
        f->pts = g->next;
        REQUIRE_BANK(!avcodec_send_frame(g->codec,f));
        ++row->packets;
        AVPacket *p = g->pkt;
        REQUIRE_BANK(!avcodec_receive_packet(g->codec,p));
        REQUIRE_BANK(p->pts == g->next && !!(p->flags & AV_PKT_FLAG_KEY) == (position%6 == 0));
        ++g->next;
        REQUIRE_BANK(!bank_split(p->data,p->size,n,parts));
        for (int k = 0; k < n; ++k) {
            // A group's (x,y) prefix must match that same coordinate
            // in the checked seed. The destination can be anywhere.
            int at = k/side*b->cols+k%side;
            int prefix = b->lengths[at]-'0';
            REQUIRE_BANK(parts[k].bytes > prefix+8);
            REQUIRE_BANK(!memcmp(old[at].data,parts[k].data,prefix));
            REQUIRE_BANK(!av_crc(b->crc,0,parts[k].data,parts[k].bytes));
            if (k<used)
                residual[ids[assigned+k]] = (Fragment){parts[k].data+prefix,parts[k].bytes-prefix-8};
        }
        assigned += used;
    }
    row->contexts = b->count;
    row->resident_slices = b->resident;
    REQUIRE_BANK(assigned == active);
    for (int i = 0; i < b->grid; ++i) {
        if (!residual[i].data) row->copied += old[i].bytes;
        else {
            int length = b->lengths[i]-'0'+residual[i].bytes;
            REQUIRE_BANK(length < (1<<24));
            row->replaced += length+8;
            ++row->relocated;
        }
    }
    int64_t need = row->copied+row->replaced;
    REQUIRE_BANK(row->relocated == active && need <= INT_MAX);
    if (packet) {
        REQUIRE_BANK(!av_new_packet(packet,(int)need));
    } else if (need > b->capacity) {
        uint8_t *larger = realloc(b->joined,need);
        REQUIRE_BANK(larger);
        b->joined = larger;
        b->capacity = (int)need;
    }
    row->buffer_capacity = b->capacity;
    uint8_t *start = packet ? packet->data : b->joined;
    uint8_t *dst = start;
    for (int i = 0; i < b->grid; ++i) {
        if (!residual[i].data) {
            memcpy(dst,old[i].data,old[i].bytes);
            dst += old[i].bytes;
            continue;
        }
        int prefix = b->lengths[i]-'0';
        int len = prefix+residual[i].bytes;
        memcpy(dst,old[i].data,prefix);
        memcpy(dst+prefix,residual[i].data,residual[i].bytes);
        dst[len] = len>>16; dst[len+1] = len>>8; dst[len+2] = len; dst[len+3] = 0;
        uint32_t crc = av_crc(b->crc,0,dst,len+4);
        for (int j = 0; j < 4; ++j) dst[len+4+j] = crc>>(8*j);
        dst += len+8;
    }
    REQUIRE_BANK(dst-start == need);
    for (int i = 0; i < b->planned; ++i) {
        Group *g = &b->groups[i];
        if (!g->pkt || !g->pkt->data) continue;
        av_packet_unref(g->pkt);
        REQUIRE_BANK(avcodec_receive_packet(g->codec,g->pkt) == AVERROR(EAGAIN));
    }
    b->blocked = 0;
    ++b->next;
    if (out) *out = b->joined;
    return 0;
}

int pq_bank_packet(PQBank *b, int position, const uint8_t *seed, int size,
                   int active, const uint32_t *ids, const uint32_t *source,
                   int source_count, const uint8_t *strip, int bytes,
                   const uint8_t **out, PQBankRow *row) {
    return bank_join(b,position,seed,size,active,ids,source,source_count,strip,bytes,out,NULL,row);
}

int pq_bank_owned(PQBank *b, int position, const uint8_t *seed, int size,
                  int active, const uint32_t *ids, const uint32_t *source,
                  int source_count, const uint8_t *strip, int bytes,
                  AVPacket *out, PQBankRow *row) {
    return bank_join(b,position,seed,size,active,ids,source,source_count,strip,bytes,NULL,out,row);
}

int pq_bank_skip_part(PQBank *b, int first) {
    REQUIRE_BANK(b && !b->blocked);
    b->blocked = 1;
    REQUIRE_BANK(first == b->next && first%6 == 0 && first < b->positions);
    int left = b->positions-first;
    b->next += left < 6 ? left : 6;
    b->blocked = 0;
    return 0;
}

int pq_bank_finish(PQBank *b) {
    REQUIRE_BANK(b && !b->blocked && b->next == b->positions);
    b->blocked = 1;
    for (int i = 0; i < b->planned; ++i) {
        Group *g = &b->groups[i];
        if (!g->codec) continue;
        REQUIRE_BANK(!avcodec_send_frame(g->codec,NULL));
        REQUIRE_BANK(avcodec_receive_packet(g->codec,g->pkt) == AVERROR_EOF);
    }
    return 0;
}
