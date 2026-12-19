// Private comparison fragment, after bridge.c. One changed phase (51,
// or 3 in the six-picture control), BGRA 1080p, 60 Hz. Used only in
// the source-only --revision fixture, not the previous measured run.
// Both patches are immutable tight RGBA in absolute screen row order.
// The old one is untrusted; the new one must come from the producer.
typedef struct {
    int x, y, width, height;
    const uint8_t *before, *after;
    size_t before_bytes, after_bytes;
} OrbitWitness;

// Instead of prove() on the single edited packet, after all the same
// demux checks. old_truth belongs to the verified seed, NOT the supplier.
// As for prove(), an error poisons this session: dispose, never resume.
enum { ORBIT_PATCH = -101, ORBIT_RESTORE = -102 };
static int orbit_prove_edit(Session *s, int i, const void *witness,
                            const uint8_t *old_truth, uint8_t *successor) {
    const OrbitWitness *w = witness;
    CHECK(s && s->rgb == 1 && s->pkt && s->whole && s->part && s->image && s->tight);
    CHECK((i == 51 || i == 3) && !s->pkt->flags && s->pkt->pts == (i == 51 ? 850 : 50));
    CHECK(w && w->before && w->after && old_truth && successor);
    CHECK(w->x == 1296 && ((w->y == 704 && w->width == 208 && w->height == 224) ||
                           (w->y == 632 && w->width == 176 && w->height == 296)));
    size_t stride = 4u * w->width;
    CHECK(w->before_bytes == stride * w->height && w->after_bytes == w->before_bytes);

    AVFrame *f = s->image;
    int rc = receive_image(s, &s->whole, f);
    if (rc) return rc;
    CHECK(f->data[0] && f->linesize[0] >= 1920*4);
    uint8_t actual[32], restored[32], reset[32], row[1920*4];
    rc = image_hash(s, f, actual);
    if (rc) return rc;

    // Reconstruct the old picture for hashing, not for display. Never
    // change a decoder-owned pixel, even after hashing the actual image.
    OK(av_sha_init(s->tight, 256));
    for (int y = 0; y < 1080; ++y) {
        const uint8_t *src = f->data[0] + (size_t)y * f->linesize[0];
        for (size_t x = 0; x < sizeof(row); x += 4) {
            row[x] = src[x+2]; row[x+1] = src[x+1];
            row[x+2] = src[x]; row[x+3] = src[x+3];
        }
        if (y >= w->y && y < w->y + w->height) {
            size_t offset = (size_t)(y - w->y) * stride;
            if (memcmp(row + 4*w->x, w->after + offset, stride)) return ORBIT_PATCH;
            memcpy(row + 4*w->x, w->before + offset, stride);
        }
        av_sha_update(s->tight, row, sizeof(row));
    }
    av_sha_final(s->tight, restored);
    if (memcmp(restored, old_truth, 32)) return ORBIT_RESTORE;
    rc = release_image(s->whole, f);
    if (rc) return rc;
    rc = decode(s, &s->part, reset);
    if (rc) return rc;
    CHECK(!memcmp(reset, actual, 32));
    memcpy(successor, actual, 32);
    return 0;
}
