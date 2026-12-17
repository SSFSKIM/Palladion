// Single-threaded CPU controls; never linked into the renderer.
#include "bridge.c"
#include <libavutil/opt.h>

// Full-grid and per-slot controls address this pattern at absolute sites.
// Versions 8/9 calibrate on constants, 10 animates everything, 11 edits
// only an ordinal mask. All three grids have even chroma boundaries.
static void pattern(AVFrame *f, int i, int version, int rgb, int n, int ox, int oy) {
    int cols = n == 100 ? 10 : n == 225 ? 15 : 30;
    int peak = n == 100 ? 28 : n == 225 ? 46 : 79;
    for (int p = 0; p < (rgb ? 1 : 3); ++p) {
        for (int y = 0; y < (f->height >> !!p); ++y) {
            uint8_t *row = f->data[p]+y*f->linesize[p];
            for (int x = 0; x < (f->width >> !!p); ++x) {
                int u = ox+(x << !!p), v = oy+(y << !!p);
                int j = v/(1080/(n/cols))*cols + u/(1920/cols);
                int t = i;
                int changed = version == 10 || (version == 11 && (j*13+7)%n < peak);
                if (version == 18) {
                    const int back[] = {0,1,1,0,4,4,4,4,4,4};
                    const int widths[] = {0,0,46,225,22,24,26,28,28,5};
                    int part = i/6;
                    while (part && (j*13+7+part*17)%225 >= widths[part])
                        part -= back[part];
                    changed = part>0;
                    t = part*6+i%6;
                }
                if (version == 17) {
                    // Dense picture truth without a packet ring. Each slot
                    // reflects the most recent update at its own phase.
                    const int widths[] = {225,64,15,70,6,69,70,69,70,5};
                    changed = 1;
                    for (int part=i/6; part>=0; --part) {
                        if ((j*13+7+part*17)%225 < widths[part]) {
                            t = 6*part+i%6;
                            break;
                        }
                    }
                }
                if (version == 16) {
                    const int widths[] = {4,1,3,19,19,74,6,79,0,70};
                    changed = (j*13+7+i/6*17)%225 < widths[i/6];
                }
                if (version == 15) {
                    const int part = i/6, phase = i%6;
                    changed = 1;
                    t = phase;
                    if ((part == 2 || part == 3) && (13*j+41)%225 < 25) t = 12+phase;
                    if (part == 3 && (13*j+58)%225 < 17) t = 18+phase;
                    if (part == 4 && (13*j+75)%225 < 46) t = 24+phase;
                }
                if (version == 14) {
                    // Independent dense oracle. A..D at cuts 0..3. Then
                    // update A,B,C; alias A'; overwrite A' in the oldest
                    // slot; update that retained alias, not the overwrite.
                    int part = i/6, phase = i%6;
                    int rank = j*13 % 225;
                    int initial = (rank+75)%225 < 25 ? 4 : 0;
                    changed = 1;
                    if (part == 4 || part == 7) t = initial*6+phase;
                    if (part == 5 && (rank+92)%225 >= 24) t = 6+phase;
                    if (part == 6 && (rank+109)%225 >= 25) t = 12+phase;
                    if (part == 8 && (rank+143)%225 >= 46) t = initial*6+phase;
                    if (part == 9 && (rank+160)%225 >= 5) t = initial*6+phase;
                    if (part == 11 && (rank+194)%225 >= 6) t = 60+phase;
                }
                if (version == 13) {
                    // Last change for this ordinal at this phase: dense
                    // → two updates → clean → dense → sparse short tail.
                    changed = 1;
                    if (i < 24) {
                        int a = n == 100 ? 17 : n == 225 ? 32 : 52;
                        int b = n == 100 ? 18 : n == 225 ? 30 : 46;
                        t = i%6;
                        if (i >= 6 && (j*13+24)%n < a) t = i%6+6;
                        if (i >= 12 && (j*13+41)%n < b) t = i%6+12;
                    } else if (i >= 30 && (j*13+92)%n >= peak) t = i-6;
                }
                if (version == 12) {
                    const int widths[] = {n == 100 ? 17 : n == 225 ? 32 : 52,
                                          n == 100 ? 18 : n == 225 ? 30 : 46,
                                          n == 100 ? 17 : n == 225 ? 32 : 52, 0, peak};
                    changed = (j*13+7+i/6*17)%n < widths[i/6];
                }
                for (int c = 0; c < (rgb ? 4 : 1); ++c) {
                    int q = u*(1+t) + 3*v + j*(t+7) + (p+c+1)*(v^u) + (u/27)*113;
                    *row++ = changed ? q : (version == 9 ? 128 : 0);
                }
            }
        }
    }
}

// Fixed 2-frame holds, moving edges and a textured band over flat fields.
// Revisions: A original. B changes only the first part. C keeps the
// entire B first part, makes a new local edit, then a dense one-frame tail.
static void paint(AVFrame *f, int i, int version, int rgb) {
    int scale = f->width/1920;
    int t = i/2;
    for (int p = 0; p < (rgb ? 1 : 3); ++p) {
        int w = f->width >> !!p, h = f->height >> !!p;
        for (int y = 0; y < h; ++y) {
            uint8_t *row = f->data[p]+y*f->linesize[p];
            int v = (y << !!p)/scale;
            for (int x = 0; x < w; ++x) {
                int u = (x << !!p)/scale;
                int q = 17 + 13*(u/240) + 7*(v/120);
                if (v < 112 || (u+v+11*t)%247 < 8) q += (x*19+y*37+t*11+p*23) % 127;
                if ((u-900-20*t)*(u-900-20*t)+(v-510)*(v-510) < 245*245) q = 203;
                if (version && i >= 2 && i < 6 && u >= 226+48*t && u < 406+48*t &&
                    v >= 166 && v < 266) q ^= 95;
                if (version == 2 && ((i >= 8 && i < 10 && u >= 1300 && u < 1520 &&
                                      v >= 650 && v < 766) || i == 12)) q ^= 63;
                // Two uniform references, then a checker with one square
                // per proposed slice. Chroma is tested at its native sites.
                if (version >= 4) {
                    int bit = version < 6 ? version-4 : ((u/(version == 6 ? 128 : 64)) ^ (v/72)) & 1;
                    q = bit ? 220 : 12;
                }
                if (rgb) {
                    row[4*x] = q; row[4*x+1] = 255-q; row[4*x+2] = 3*q;
                    row[4*x+3] = q > 180 ? 175 : 255;
                } else row[x] = (uint8_t)(q*(1+p*2)+p*43);
            }
        }
    }
}

static int input_sha(AVFrame *f, int rgb, struct AVSHA *h, uint8_t *out) {
    // Independent tight oracle for the 1080p publication chain only.
    CHECK(f->width == 1920);
    OK(av_sha_init(h, 256));
    uint8_t row[7680];
    for (int y = 0; y < 1080; ++y) {
        const uint8_t *base = f->data[0]+y*f->linesize[0];
        if (rgb)
            for (int x = 0; x < 7680; ++x) row[x] = base[x%2 == 0 ? x^2 : x];
        av_sha_update(h, rgb ? row : base, rgb ? 7680 : 1920);
    }
    if (!rgb) for (int y = 0; y < 540; ++y) {
        for (int x = 0; x < 1920; ++x)
            row[x] = f->data[1+x%2][y*f->linesize[1+x%2]+x/2];
        av_sha_update(h, row, 1920);
    }
    av_sha_final(h, out);
    return 0;
}

static int count_slices(const AVPacket *p) {
    int end = p->size, n = 0;
    while (end >= 9) {
        const uint8_t *b = p->data+end-8;
        int m = b[0]*65536+b[1]*256+b[2];
        if (m < 1 || m > end-8 || b[3]) return -1;
        end -= m+8;
        ++n;
    }
    return end == 0 ? n : -1;
}

enum { MAX_FRAMES = 71 };

// h[0:n] = SHA-256 of tight inputs for the chain, or zero for other rows.
// info = observed gop, slice count, first mismatch plane/y, packet sizes.
int grid_at(const char *path, int scale, int rgb, int slices, int gop, int version,
            int n, uint8_t *h, int *info, int start) {
    const AVCodec *enc = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    const AVCodec *dec = avcodec_find_decoder(AV_CODEC_ID_FFV1);
    AVCodecContext *c = avcodec_alloc_context3(enc), *d = avcodec_alloc_context3(dec);
    AVFrame *in = av_frame_alloc(), *out = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    AVFormatContext *file = NULL;
    struct AVSHA *digest = av_sha_alloc();
    int rc = 0;
#define ROW(x) do { if (!(x)) { rc = __LINE__; goto end; } } while (0)
    ROW(n <= MAX_FRAMES && enc && dec && in && out && c && d && packet && digest);
    ROW(version < 16 || (n<=60 && slices==225));
    c->width = in->width = 1920*scale;
    c->height = in->height = 1080*scale;
    c->time_base = (AVRational){1,30};
    c->pix_fmt = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    in->format = c->pix_fmt;
    c->thread_count = d->thread_count = 1;
    d->err_recognition = AV_EF_EXPLODE | AV_EF_CRCCHECK;
    c->level = 3;
    c->color_primaries = AVCOL_PRI_BT709;
    c->color_trc = AVCOL_TRC_IEC61966_2_1;
    if (!rgb) {
        c->color_range = AVCOL_RANGE_MPEG;
        c->colorspace = AVCOL_SPC_BT709;
        c->chroma_sample_location = AVCHROMA_LOC_CENTER;
    }
    if (slices) {
        c->slices = slices;
        ROW(av_opt_set_int(c->priv_data, "slicecrc", 1, 0) == 0);
    }
    if (gop) c->gop_size = gop;
    c->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    int opened = avcodec_open2(c, enc, NULL);
    if (opened < 0) { info[2] = opened; rc = -1; goto end; }
    ROW(c->gop_size > 0);
    info[0] = c->gop_size;
    ROW(av_frame_get_buffer(in, 32) == 0);
    ROW(avformat_alloc_output_context2(&file, NULL, "matroska", path) == 0);
    AVStream *st = avformat_new_stream(file, NULL);
    ROW(st && avcodec_parameters_from_context(st->codecpar, c) == 0);
    st->time_base = (AVRational){1,1000};
    st->avg_frame_rate = (AVRational){30,1};
    // Large grids: release encoder state before decoding the closed file.
    int later = scale == 1 && slices >= 225;
    if (!later) {
        ROW(avcodec_parameters_to_context(d, st->codecpar) == 0);
        ROW(avcodec_open2(d, dec, NULL) == 0);
    }
    ROW(avio_open(&file->pb, path, AVIO_FLAG_WRITE) == 0);
    ROW(avformat_write_header(file, NULL) == 0);
    ROW(!av_cmp_q(st->time_base, ((AVRational){1,1000})));
    for (int i = 0; i < n; ++i) {
        ROW(av_frame_make_writable(in) == 0);
        if (version >= 8) pattern(in, i, version, rgb, slices, 0, 0);
        else paint(in, start+i, version, rgb);
        if (h) ROW(input_sha(in, rgb, digest, h+i*32) == 0);
        in->pts = i;
        int sent = avcodec_send_frame(c, in);
        if (sent < 0) { info[2] = sent; rc = -3; goto end; }
        ROW(avcodec_receive_packet(c, packet) == 0);
        ROW(packet->pts == i && !!(packet->flags & AV_PKT_FLAG_KEY) == (i%c->gop_size == 0));
        int pieces = count_slices(packet);
        if (!i) info[1] = pieces;
        ROW(info[1] == pieces && (!slices || pieces == slices));
        info[4+i] = packet->size;
        if (!later) {
            ROW(avcodec_send_packet(d, packet) == 0);
            ROW(avcodec_receive_frame(d, out) == 0);
            ROW(out->format == in->format && out->width == in->width && out->height == in->height);
            for (int p = 0; p < (rgb ? 1 : 3); ++p) {
                int bytes = rgb ? in->width*4 : in->width >> !!p;
                for (int y = 0; y < (in->height >> !!p); ++y)
                    if (memcmp(in->data[p]+in->linesize[p]*y,out->data[p]+out->linesize[p]*y,bytes)) {
                        info[2] = p; info[3] = y; rc = -2; goto end;
                    }
            }
            av_frame_unref(out);
        }
        packet->dts = packet->pts = (1000*i+15)/30;
        packet->duration = 33;
        ROW(av_write_frame(file, packet) == 0);
        av_packet_unref(packet);
    }
    ROW(avcodec_send_frame(c,NULL) == 0 && avcodec_receive_packet(c,packet) == AVERROR_EOF);
    if (!later) ROW(avcodec_send_packet(d,NULL) == 0 && avcodec_receive_frame(d,out) == AVERROR_EOF);
    ROW(av_write_trailer(file) == 0);
end:
    if (file && file->pb && avio_closep(&file->pb) < 0) rc = __LINE__;
    avformat_free_context(file);
    avcodec_free_context(&c);
    avcodec_free_context(&d);
    av_frame_free(&in);
    av_frame_free(&out);
    av_packet_free(&packet);
    av_free(digest);
    return rc;
}

int grid(const char *path, int scale, int rgb, int slices, int gop, int version,
         int n, uint8_t *h, int *info) {
    return grid_at(path,scale,rgb,slices,gop,version,n,h,info,0);
}

int prove_single(Session *s, const uint8_t *expected) {
    uint8_t actual[32];
    int rc = decode(s, &s->whole, actual);
    if (rc) return rc;
    CHECK(!memcmp(expected, actual, 32));
    return 0;
}
