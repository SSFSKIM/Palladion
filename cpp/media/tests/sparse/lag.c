// Private cold FFV1 experiment. Compile alongside packet_bank.c.
#include "lag.h"
#include "rate_check.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>

struct PQLag {
    int fd, rgb, positions, next, mode, blocked;
    AVRational rate;
    int explicit_rate, must_dense;
    int64_t dense;
    AVFormatContext *mux;
    AVIOContext *io;
    AVCodecContext *encoder;
    AVFrame *frame;
    int depth, back, origin[24];
    AVPacket *phase[24];
    AVPacket *joined;
    int64_t bank_bytes;
    PQLagLive live;
    PQBank *bank;
    PQLagTotals totals;
};

#define LAG_NEED(x) do { if (!(x)) return __LINE__; } while (0)

static int lag_write(void *ctx, const uint8_t *data, int size) {
    PQLag *j = ctx;
    ssize_t n = write(j->fd,data,size);
    if (n < 0) return AVERROR(errno);
    j->totals.written += n;
    return n == size ? size : AVERROR(EIO);
}

static int64_t lag_seek(void *ctx, int64_t offset, int whence) {
    PQLag *j = ctx;
    if (whence == AVSEEK_SIZE) return AVERROR(ENOSYS);
    j->totals.seeks++;
    off_t pos = lseek(j->fd, offset, whence & ~AVSEEK_FORCE);
    return pos < 0 ? AVERROR(errno) : pos;
}

void pq_lag_drop(PQLag *j) {
    if (!j) return;
    avformat_free_context(j->mux);
    if (j->io) av_freep(&j->io->buffer);
    avio_context_free(&j->io);
    if (j->fd >= 0) close(j->fd);
    pq_bank_drop(j->bank);
    avcodec_free_context(&j->encoder);
    av_frame_free(&j->frame);
    av_packet_free(&j->joined);
    for (int i = 0; i < j->depth*6; ++i) av_packet_free(&j->phase[i]);
    free(j);
}

int pq_lag_new(PQLag **out, const char *path, int grid, int rgb, int capacity, int positions) {
    return pq_lag_new_depth(out,path,grid,rgb,capacity,positions,1);
}

static int64_t lag_tick(int position, AVRational rate) {
    return av_rescale_q(position,av_inv_q(rate),(AVRational){1,1000});
}

static int lag_create(PQLag **out, const char *path, int grid, int rgb, int capacity,
                      int positions, int depth, int num, int den, int explicit_rate, int limit) {
    LAG_NEED(out);
    *out = NULL;
    LAG_NEED(pq_rate_valid(num,den));
    PQLag *j = *out = calloc(1,sizeof(*j));
    LAG_NEED(j);
    j->fd = -1;
    j->blocked = 1;
    LAG_NEED(depth >= 1 && depth <= 4);
    j->depth = depth;
    j->rate = (AVRational){num,den};
    j->explicit_rate = explicit_rate;
    LAG_NEED(path);
    if (limit) LAG_NEED(!pq_bank_new_bounded(&j->bank,grid,rgb,capacity,positions,limit));
    else LAG_NEED(!pq_bank_new(&j->bank,grid,rgb,capacity,positions));
    j->positions = positions;
    j->rgb = rgb;
    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    LAG_NEED(codec);
    AVCodecContext *c = j->encoder = avcodec_alloc_context3(codec);
    AVFrame *f = j->frame = av_frame_alloc();
    LAG_NEED(c && f);
    c->width = f->width = 1920;
    c->height = f->height = 1080;
    c->pix_fmt = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->format = c->pix_fmt;
    c->time_base = av_inv_q(j->rate);
    c->gop_size = 6;
    c->level = 3;
    c->slices = grid;
    c->thread_count = 1;
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    c->color_primaries = AVCOL_PRI_BT709;
    c->color_trc = AVCOL_TRC_IEC61966_2_1;
    if (!rgb) {
        c->color_range = AVCOL_RANGE_MPEG;
        c->colorspace = AVCOL_SPC_BT709;
        c->chroma_sample_location = AVCHROMA_LOC_CENTER;
    }
    LAG_NEED(!av_opt_set_int(c->priv_data,"coder",0,0));
    LAG_NEED(!av_opt_set_int(c->priv_data,"slicecrc",1,0));
    LAG_NEED(!avcodec_open2(c,codec,NULL));
    LAG_NEED(!av_frame_get_buffer(f,32));
    for (int i = 0; i < depth*6; ++i) {
        j->origin[i] = -1;
        LAG_NEED((j->phase[i] = av_packet_alloc()) != NULL);
    }
    j->fd = open(path,O_WRONLY|O_CREAT|O_EXCL,0600);
    LAG_NEED(j->fd >= 0);
    LAG_NEED(!avformat_alloc_output_context2(&j->mux,NULL,"matroska",NULL));
    uint8_t *buf = av_malloc(65536);
    LAG_NEED(buf);
    j->io = avio_alloc_context(buf,65536,1,j,NULL,lag_write,lag_seek);
    if (!j->io) av_free(buf);
    LAG_NEED(j->io);
    j->mux->pb = j->io;
    j->mux->flags |= AVFMT_FLAG_CUSTOM_IO;
    AVStream *s = avformat_new_stream(j->mux,NULL);
    LAG_NEED(s && !avcodec_parameters_from_context(s->codecpar,c));
    s->time_base = (AVRational){1,1000};
    s->avg_frame_rate = j->rate;
    if (explicit_rate) {
        char tag[48];
        snprintf(tag,sizeof(tag),"v1:%d/%d",num,den);
        LAG_NEED(!av_dict_set(&s->metadata,"PQ_RATE",tag,0));
    }
    AVDictionary *opts = NULL;
    av_dict_set(&opts,"cluster_time_limit","199",0);
    av_dict_set(&opts,"cluster_size_limit","1048576",0);
    int rc = avformat_write_header(j->mux,&opts);
    int unused = av_dict_count(opts);
    av_dict_free(&opts);
    LAG_NEED(!rc && !unused && !av_cmp_q(s->time_base,((AVRational){1,1000})));
    j->blocked = 0;
    return 0;
}

int pq_lag_new_depth(PQLag **out, const char *path, int grid, int rgb, int capacity,
                     int positions, int depth) {
    return lag_create(out,path,grid,rgb,capacity,positions,depth,30,1,0,0);
}

int pq_lag_new_rate(PQLag **out, const char *path, int grid, int rgb, int capacity,
                    int positions, int depth, int num, int den) {
    return lag_create(out,path,grid,rgb,capacity,positions,depth,num,den,1,0);
}

int pq_lag_new_bounded(PQLag **out, const char *path, int grid, int rgb, int capacity,
                       int positions, int depth, int num, int den, int limit) {
    LAG_NEED(out);
    *out = NULL;
    LAG_NEED(limit>0);
    return lag_create(out,path,grid,rgb,capacity,positions,depth,num,den,1,limit);
}

int pq_lag_admit(PQLag *j, int first, int active, PQOffer *result) {
    LAG_NEED(j && !j->blocked);
    j->blocked = 1;
    LAG_NEED(first==j->next && first>0 && first%6==0);
    LAG_NEED(!pq_bank_admit(j->bank,first,active,result));
    j->must_dense = result->reason!=PQ_READY;
    j->blocked = 0;
    return 0;
}

int pq_lag_direct(PQLag *j) {
    LAG_NEED(j && !j->blocked);
    j->blocked = 1;
    LAG_NEED(!j->next && !j->joined);
    j->joined = av_packet_alloc();
    LAG_NEED(j->joined);
    j->blocked = 0;
    return 0;
}

static void lag_peak(PQLag *j, int64_t extra) {
    int64_t total = j->live.unique+j->bank_bytes+extra;
    if (total > j->live.workspace_peak) j->live.workspace_peak = total;
}

static void lag_count(PQLag *j) {
    PQLagLive *s = &j->live;
    s->packets = s->buffers = 0;
    s->logical = s->unique = 0;
    for (int i = 0; i < 6*j->depth; ++i) {
        AVBufferRef *ref = j->phase[i]->buf;
        if (!ref) continue;
        ++s->packets;
        s->logical += j->phase[i]->size;
        int k = 0;
        while (k < i && (!j->phase[k]->buf || j->phase[k]->buf->buffer != ref->buffer)) ++k;
        if (k == i) {
            ++s->buffers;
            s->unique += ref->size;
        }
    }
    lag_peak(j,0);
}

int pq_lag_retire(PQLag *j, int first, uint32_t mask, PQLagLive *live) {
    LAG_NEED(j && !j->blocked);
    j->blocked = 1;
    LAG_NEED(live && first >= 0 && first%6 == 0 && first < j->next);
    LAG_NEED(j->next-first == 6 || (j->next == j->positions && j->next-first < 6));
    int prior = first/6 < j->depth ? first/6 : j->depth;
    LAG_NEED(!(mask >> prior));
    for (int i = 0; i < 6*j->depth; ++i) {
        // The oldest part may have been partially overwritten at EOF.
        // A modulo slot number alone would retire new generations too.
        int at = j->origin[i];
        if (at < 0 || at >= first) continue;
        int distance = first/6-at/6;
        LAG_NEED(distance <= j->depth);
        if (mask & (1u << (distance-1))) {
            av_packet_unref(j->phase[i]);
            j->origin[i] = -1;
        }
    }
    lag_count(j);
    *live = j->live;
    j->blocked = 0;
    return 0;
}

static int lag_dense(PQLag *j, AVPacket *p, const uint8_t *input) {
    AVFrame *f = j->frame;
    LAG_NEED(!av_frame_make_writable(f));
    for (int y = 0; y < 1080; ++y) {
        uint8_t *row = f->data[0]+y*f->linesize[0];
        if (j->rgb) {
            const uint8_t *src = input+7680*y;
            for (int x = 0; x < 7680; x += 4) {
                row[x] = src[x+2]; row[x+1] = src[x+1];
                row[x+2] = src[x]; row[x+3] = src[x+3];
            }
        } else memcpy(row,input+y*1920,1920);
    }
    if (!j->rgb) for (int y = 0; y < 540; ++y) {
        const uint8_t *uv = input+(1080+y)*1920;
        for (int x = 0; x < 960; ++x) {
            f->data[1][y*f->linesize[1]+x] = uv[2*x];
            f->data[2][y*f->linesize[2]+x] = uv[2*x+1];
        }
    }
    LAG_NEED(j->dense%6 == j->next%6);
    f->pts = j->dense;
    av_packet_unref(p);
    LAG_NEED(!avcodec_send_frame(j->encoder,f));
    LAG_NEED(!avcodec_receive_packet(j->encoder,p));
    LAG_NEED(p->pts == j->dense && p->size > 0);
    ++j->dense;
    return 0;
}

int pq_lag_packet(PQLag *j, int position, int mode, int active,
                  const uint32_t *ids, const uint32_t *source, int cells,
                  const uint8_t *input, int bytes, PQLagRow *row) {
    return pq_lag_packet_from(j,position,mode,mode == PQ_LAG_FULL ? 0 : 1,
                              active,ids,source,cells,input,bytes,row);
}

int pq_lag_packet_from(PQLag *j, int position, int mode, int back, int active,
                       const uint32_t *ids, const uint32_t *source, int cells,
                       const uint8_t *input, int bytes, PQLagRow *row) {
    LAG_NEED(j && !j->blocked);
    j->blocked = 1;
    LAG_NEED(row && position == j->next && position < j->positions);
    LAG_NEED(mode >= PQ_LAG_FULL && mode <= PQ_LAG_CLEAN);
    LAG_NEED(mode == PQ_LAG_FULL ? !back : back >= 1 && back <= j->depth && back <= position/6);
    if (position%6 == 0) {
        LAG_NEED(!j->must_dense || mode==PQ_LAG_FULL);
        j->must_dense = 0;
        j->mode = mode;
        j->back = back;
        if (mode != PQ_LAG_SPARSE) LAG_NEED(!pq_bank_skip_part(j->bank,position));
    }
    LAG_NEED(mode == j->mode && back == j->back);
    *row = (PQLagRow){.position=position,.mode=mode,.readback_bytes=bytes};
    int capacity = 6*j->depth, target = position%capacity;
    int from = position-6*back;
    AVPacket *p = j->phase[target], *old = j->phase[from%capacity];
    if (back) LAG_NEED(j->origin[from%capacity] == from && old->data);
    if (mode == PQ_LAG_FULL) {
        LAG_NEED(!active && !cells && input && bytes == (j->rgb ? 8294400 : 3110400));
        int rc = lag_dense(j,p,input);
        if (rc) return rc;
        row->dense_packets = 1;
        row->replaced = p->size;
    } else if (mode == PQ_LAG_SPARSE) {
        LAG_NEED(active > 0);
        const uint8_t *payload = NULL;
        int rc = j->joined
            ? pq_bank_owned(j->bank,position,old->data,old->size,active,ids,source,
                            cells,input,bytes,j->joined,&row->bank)
            : pq_bank_packet(j->bank,position,old->data,old->size,active,ids,source,
                             cells,input,bytes,&payload,&row->bank);
        if (rc) return rc;
        row->copied = row->bank.copied;
        row->replaced = row->bank.replaced;
        j->bank_bytes = row->bank.buffer_capacity;
        // old may be p. Complete the join before releasing its backing.
        if (j->joined) {
            LAG_NEED(j->joined->buf);
            lag_peak(j,j->joined->buf->size);
            av_packet_unref(p);
            av_packet_move_ref(p,j->joined);
        } else {
            lag_peak(j,0);
            av_packet_unref(p);
            LAG_NEED(!av_new_packet(p,(int)(row->copied+row->replaced)));
            memcpy(p->data,payload,p->size);
            j->live.copy_bytes += p->size;
        }
        p->flags = position%6 ? 0 : AV_PKT_FLAG_KEY;
    } else {
        LAG_NEED(!bytes && !cells && !active);
        // Share only compressed storage, not mutable timestamps. With
        // back==depth the slot already contains exactly this payload.
        if (old != p) {
            av_packet_unref(p);
            LAG_NEED(!av_packet_ref(p,old));
        }
        row->copied = p->size;
    }
    LAG_NEED(p->buf && !!(p->flags & AV_PKT_FLAG_KEY) == (position%6 == 0));
    p->pts = p->dts = lag_tick(position,j->rate);
    p->duration = j->explicit_rate ? lag_tick(position+1,j->rate)-p->pts : 33;
    LAG_NEED(!av_write_frame(j->mux,p));
    j->origin[target] = position;
    lag_count(j);
    row->ring_bytes = j->live.logical;
    row->ring_buffer_bytes = j->live.unique;
    if (row->ring_bytes > j->totals.ring_peak) j->totals.ring_peak = row->ring_bytes;
    if (row->ring_buffer_bytes > j->totals.ring_buffer_peak)
        j->totals.ring_buffer_peak = row->ring_buffer_bytes;
    ++j->next;
    j->blocked = 0;
    return 0;
}

int pq_lag_finish(PQLag *j, PQLagTotals *totals) {
    LAG_NEED(j && !j->blocked);
    j->blocked = 1;
    LAG_NEED(totals && j->next == j->positions);
    LAG_NEED(!pq_bank_finish(j->bank));
    LAG_NEED(!avcodec_send_frame(j->encoder,NULL));
    av_packet_unref(j->phase[0]);
    LAG_NEED(avcodec_receive_packet(j->encoder,j->phase[0]) == AVERROR_EOF);
    LAG_NEED(!av_write_trailer(j->mux));
    avio_flush(j->io);
    LAG_NEED(!j->io->error);
    int rc = close(j->fd);
    j->fd = -1;
    LAG_NEED(!rc);
    *totals = j->totals;
    return 0;
}
