// CPU surrogate for readback ownership. Include the private probe so the test
// sees the same Slot, frame/packet settings and atlas supply control.
#include "../sparse/live.c"

enum { SLOTS = 18, FRAMES = 21, PAGE = 4096, PAD = 64 };

typedef struct {
    uint8_t *allocation;
    int leases, producer;
} Hold;

typedef struct {
    Hold h[FRAMES];
    int releases, users[SLOTS], max_live, max_refs, after_send, after_receive;
} Trace;

typedef struct {
    Trace *trace;
    int pos, slot;
} Owner;

static void freed(void *ctx, uint8_t *ptr) {
    Owner *o = ctx;
    (void)ptr;
    o->trace->h[o->pos].leases--;
    o->trace->users[o->slot]--;
    ++o->trace->releases;
}

// A frame can be recycled only once the producer and every slot let go.
static void observe(Trace *tr) {
    int live = 0, refs = 0;
    for (int i = 0; i < FRAMES; ++i) {
        Hold *h = tr->h+i;
        refs += h->leases;
        if (h->producer || h->leases) ++live;
        else if (h->allocation) {
            free(h->allocation);
            h->allocation = NULL;
        }
    }
    if (live > tr->max_live) tr->max_live = live;
    if (refs > tr->max_refs) tr->max_refs = refs;
}

typedef struct {
    int stride[3], off[3], size;
} Layout;

static Layout layout(int rgb, int padded) {
    Layout l = {{rgb ? W*4 : W, W/2, W/2}, {0}, 0};
    for (int p = 0; p < (rgb ? 1 : 3); ++p) {
        if (padded) l.stride[p] = (l.stride[p]+255)&~255;
        l.off[p] = l.size;
        l.size += l.stride[p]*(p ? H/2 : H);
    }
    return l;
}

// Write matching values via independent addressing into conventional
// atlas and candidate slice-major memory. Only padding differs.
static int fill(uint8_t *atlas, int slots, int j, int t, int rgb, Layout l, uint8_t *data) {
    int crossings = 0;
    for (int p = 0; p < (rgb ? 1 : 3); ++p) {
        int width = rgb ? 4*W : (p ? W/2 : W);
        for (int y = 0; y < (p ? H/2 : H); ++y) {
            uint8_t *line = data+l.off[p]+y*l.stride[p];
            crossings += ((uintptr_t)line % PAGE)+width > PAGE;
            for (int x = 0; x < width; ++x) {
                uint8_t v = (uint8_t)(t*71+j*47+y*17+p*41+x*(1+t%7));
                line[x] = v;
                if (rgb)
                    atlas[(j*H+y)*W*4+(x%2 == 0 ? x^2 : x)] = v;
                else if (!p)
                    atlas[(j*H+y)*W+x] = v;
                else
                    atlas[slots*W*H+(j*H/2+y)*W+x*2+p-1] = v;
            }
        }
    }
    return crossings;
}

static int borrowed(Slot *s, AVFrame *f, uint8_t *data, Layout l, Owner *owner,
                    const uint8_t *control, int bytes) {
    Trace *tr = owner->trace;
    f->format = s->ctx->pix_fmt;
    f->width = W;
    f->height = H;
    f->pts = s->count;
    f->buf[0] = av_buffer_create(data, l.size, freed, owner, AV_BUFFER_FLAG_READONLY);
    NEED(f->buf[0]);
    ++tr->h[owner->pos].leases;
    ++tr->users[owner->slot];
    observe(tr);
    for (int p = 0; p < (f->format == AV_PIX_FMT_BGRA ? 1 : 3); ++p) {
        f->data[p] = data+l.off[p];
        f->linesize[p] = l.stride[p];
    }
    NEED(avcodec_send_frame(s->ctx, f) == 0);
    av_frame_unref(f);  // drop our own reference before asking for a packet
    tr->after_send += tr->users[owner->slot] != 0;
    NEED(avcodec_receive_packet(s->ctx, s->packet) == 0);
    tr->after_receive += tr->users[owner->slot] != 0;
    NEED(s->packet->pts == s->count && s->packet->size == bytes);
    NEED(!memcmp(s->packet->data, control, bytes));
    ++s->count;
    return release_piece(s);
}

#define TRY(expr) do { if ((rc = (expr))) goto done; } while (0)

int leases(int rgb, int padded, int *stats) {
    // 18 → 17 → 0 → 18 (short final). No dummy sends into parked slots.
    const int widths[] = {18,17,0,18};
    Trace tr = {0};
    Owner owners[FRAMES][SLOTS];
    Layout l = layout(rgb, padded);
    Slot *slots[SLOTS] = {0}, *ref[SLOTS] = {0};
    AVFrame *frame = av_frame_alloc();
    uint8_t *atlas = malloc(SLOTS*W*H*4);
    int rc = 0, crossings = 0, parked = 0, sent = 0;
    if (!frame || !atlas) { rc = __LINE__; goto done; }
    // Reference and candidate histories advance in lockstep, not slot-major.
    for (int j = 0; j < SLOTS; ++j) {
        TRY(open_slot(&slots[j], rgb));
        TRY(open_slot(&ref[j], rgb));
        av_frame_free(&slots[j]->frame); // borrowed path has no private raw frame
    }
    for (int t = 0; t < FRAMES; ++t) {
        int n = widths[t/CUT];
        if (!n) continue;
        Hold *h = tr.h+t;
        h->producer = 1;
        int size = n*l.size;
        h->allocation = malloc(size+2*PAGE+PAD);
        if (!h->allocation) { rc = __LINE__; goto done; }
        // Alternate aligned and just-before-page starts. Only the end of
        // the entire readback has an extra tail, not every plane or slot.
        uintptr_t aligned = ((uintptr_t)h->allocation+PAGE-1)&~(uintptr_t)(PAGE-1);
        uint8_t *base = (uint8_t *)aligned + (t%2 ? PAGE-(padded ? 32 : 64) : 0);
        memset(base, t&1 ? 0x35 : 0xc1, size+PAD);
        for (int j = 0; j < n; ++j) {
            crossings += fill(atlas,n,j,t,rgb,l,base+j*l.size);
            const uint8_t *packet = NULL;
            int bytes = 0;
            TRY(supply(ref[j],atlas,n*W*H*(rgb ? 8 : 3)/2,n,j,t%CUT,&packet,&bytes));
            owners[t][j] = (Owner){&tr,t,j};
            TRY(borrowed(slots[j],frame,base+j*l.size,l,&owners[t][j],packet,bytes));
            TRY(release_piece(ref[j]));
            sent++;
        }
        h->producer = 0;
        observe(&tr);
        if (t == CUT) parked = tr.users[SLOTS-1];
    }
    for (int j = 0; j < SLOTS; ++j) {
        TRY(drain_slot(slots[j]));
        TRY(drain_slot(ref[j]));
    }
done:
    av_frame_free(&frame);
    for (int j = 0; j < SLOTS; ++j) {
        drop_slot(slots[j]);
        drop_slot(ref[j]);
    }
    for (int t = 0; t < FRAMES; ++t) free(tr.h[t].allocation);
    free(atlas);
    if (rc) return rc;
    NEED(sent == 264 && sent == tr.releases && crossings > 0);
    int report[] = {l.size, crossings, sent, tr.after_send, tr.after_receive,
                    tr.max_live, tr.max_refs, parked};
    memcpy(stats, report, sizeof(report));
    return 0;
}
