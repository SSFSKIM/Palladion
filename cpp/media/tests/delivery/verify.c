// The cold comparison still uses prove() from the delivery control.
// This is a same-process private experiment, not persistent cache admission.
#include "grid.c"

// Make every input seen by the test decoder deterministic from the fixed
// fixture domain, layout, profile and packet stream. Keep actual demux
// validation before normalization. An unexpected stream fails closed.
int canonical(Session *s, int i) {
    AVPacket *p = s->pkt;
    AVCodecParameters *c = s->in.fmt->streams[0]->codecpar;
    CHECK(!p->side_data_elems && !c->nb_coded_side_data);
    CHECK(p->flags == (i%6 == 0 ? AV_PKT_FLAG_KEY : 0));
    CHECK(p->dts == p->pts && p->pts == (i*1000LL+15)/30);
    CHECK(p->duration == 33 || p->duration == 34);
    p->duration = 33;
    p->pos = -1;
    p->time_base = (AVRational){1,1000};

    // Normalize optional codec parameters once. Only the profile's validated
    // format metadata and exact private data reach avcodec_parameters_to_context.
    if (!i) {
        AVCodecParameters *v = s->canonical = avcodec_parameters_alloc();
        CHECK(v);
        v->codec_id = AV_CODEC_ID_FFV1;
        v->codec_type = AVMEDIA_TYPE_VIDEO;
        v->width = 1920;
        v->height = 1080;
        v->format = s->rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
        v->color_range = c->color_range;
        v->color_space = c->color_space;
        v->color_primaries = c->color_primaries;
        v->color_trc = c->color_trc;
        v->chroma_location = c->chroma_location;
        v->extradata = av_mallocz((size_t)c->extradata_size + AV_INPUT_BUFFER_PADDING_SIZE);
        CHECK(v->extradata);
        memcpy(v->extradata,c->extradata,c->extradata_size);
        v->extradata_size = c->extradata_size;
    }
    return 0;
}

static int same_visible(const AVFrame *a, const AVFrame *b, int rgb) {
    for (int p = 0; p < (rgb ? 1 : 3); ++p) {
        int width = rgb ? 7680 : 1920 >> !!p;
        for (int y = 0; y < (1080 >> !!p); ++y)
            CHECK(!memcmp(a->data[p]+y*a->linesize[p], b->data[p]+y*b->linesize[p], width));
    }
    return 0;
}

// Hit applies to an entire independent part. The continuous context
// still consumes every position if anything anywhere in the film changed.
int paired(Session *s, const uint8_t *expected, int hit, int fault) {
    if (s->pkt->flags & AV_PKT_FLAG_KEY) {
        int rc = flush(s,&s->part);
        if (rc) return rc;
    }
    uint8_t digest[32];
    AVFrame *a = s->image;
    int rc = receive_image(s,&s->whole,a);
    if (rc) return rc;
    rc = image_hash(s,a,digest);
    if (rc) return rc;
    CHECK(!memcmp(digest,expected,32));
    if (!hit) {
        AVFrame *b = av_frame_alloc();
        CHECK(b);
        rc = receive_image(s,&s->part,b);
        if (!rc && fault) {
            rc = av_frame_make_writable(b);
            if (!rc) {
                int p = s->rgb ? 0 : 2;
                int k = s->rgb ? 1079*b->linesize[p]+7679 : 539*b->linesize[p]+959;
                b->data[p][k] ^= 1;
            }
        }
        if (!rc) rc = same_visible(a,b,s->rgb);
        if (!rc) rc = release_image(s->part,b);
        av_frame_free(&b);
        if (rc) return rc;
    }
    return release_image(s->whole,a);
}

// Decode the same packet handed to av_write_frame. The old packet stays
// owned by the reader. Neither the mux nor this path is a closed-file
// certificate until the final demux has matched every commitment.
int check_emit(Session *s, const uint8_t *data, int n, int i, const uint8_t *expected, int hit) {
    CHECK(s->canonical && n > 0);
    AVPacket *p = av_packet_alloc();
    CHECK(p);
    int rc = av_new_packet(p,n);
    if (rc >= 0) {
        memcpy(p->data,data,n);
        p->flags = i%6 ? 0 : AV_PKT_FLAG_KEY;
        p->pts = p->dts = (1000LL*i+15)/30;
        p->duration = 33;
        p->time_base = (AVRational){1,1000};
        p->pos = -1;
        AVPacket *prior = s->pkt;
        s->pkt = p;
        rc = paired(s,expected,hit,0);
        s->pkt = prior;
        if (!rc) rc = av_write_frame(s->out.fmt,p);
    }
    av_packet_free(&p);
    return rc;
}
