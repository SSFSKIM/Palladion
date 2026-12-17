// One test-only translation unit so no third-party types cross into the gtest.
// Both inputs are pinned in SCREEN.md. This is NOT a generic FFV1 reader.
#include "bound.h"
#include "../delivery/bridge.c"
#include "rate_check.inc"
#include "live.c"

struct PQJoin {
    Session *file;
    PQBank *bank;
    Slot *contexts[18];
    uint8_t digest[32];
    uint32_t group[18];
    int owners, next;
    int64_t copied, replaced;
};

int pq_drop(PQJoin *job) {
    if (!job) return 0;
    for (int i=0; i<18; ++i) drop_slot(job->contexts[i]);
    pq_bank_drop(job->bank);
    int rc = dispose(job->file);
    free(job);
    return rc;
}

int pq_check(const char *path, int rgb, const uint8_t *hashes, uint8_t *digest) {
    return pq_check_positions(path, rgb, hashes, digest, 18);
}

int pq_check_positions(const char *path, int rgb, const uint8_t *hashes, uint8_t *digest, int positions) {
    NEED(positions > 0);
    uint8_t profile[32], *data;
    int64_t pos, io[5];
    int size;
    Session *s = NULL;
    int rc = begin(&s, path, rgb, profile);
    for (int i=0; !rc && i<positions; ++i) {
        rc = take(s, i, &data, &size, &pos);
        if (!rc) rc = prove(s, hashes + i*32);
    }
    if (!rc) rc = finish(s, digest, io);
    int closed = dispose(s);
    return rc ? rc : closed;
}

int pq_begin(PQJoin **out, const char *seed, const char *dest, int rgb, const uint8_t *digest) {
    PQJoin *job = *out = calloc(1, sizeof(*job));
    NEED(job);
    memcpy(job->digest, digest, 32);
    uint8_t profile[32];
    NEED(!begin(&job->file, seed, rgb, profile));
    NEED(!writer(job->file, dest));
    return 0;
}

// Same two Rice profiles as rice.py. Carry position and key flag from
// the checked original at this exact frame, not the mini-encoder.
static int relocate(uint8_t *dst, const uint8_t *old, int index, int rgb,
                    const uint8_t *tiny, int len) {
    const char *lengths = rgb ?
        "2233333333333333333333333333443333333344333344444433334444443333444444333344444433444444443344444444" :
        "2233333333233333333333333333443333333344333344444433334444443333444444333344444433444444443344444444";
    int prefix = lengths[index]-'0';
    int n = prefix + len-10;
    memcpy(dst, old, prefix);
    memcpy(dst+prefix, tiny+2, len-10);
    dst[n] = n>>16; dst[n+1] = n>>8; dst[n+2] = n; dst[n+3] = 0;
    uint32_t crc = 0;
    for (int k=0; k<n+4; ++k) {
        crc ^= (uint32_t)dst[k]<<24;
        for (int b=0; b<8; ++b) crc = (crc<<1) ^ ((crc>>31) ? 0x04c11db7u : 0);
    }
    for (int b=0; b<4; ++b) dst[n+4+b] = crc>>(24-8*b);
    return n+8;
}

int pq_emit(PQJoin *job, int i, int n, const uint32_t *ids, const uint32_t *source,
            const uint8_t *strip, int bytes) {
    NEED(job && !job->bank && i == job->next && i<18 && n>0 && n<=18 && ids && source);
    for (int k=0; k<n; ++k) NEED(ids[k]<100 && (!k || ids[k]>ids[k-1]));
    if (i%CUT == 0) {
        memcpy(job->group, ids, n*sizeof(*ids));
        job->owners = n;
    } else NEED(n == job->owners && !memcmp(job->group, ids, n*sizeof(*ids)));
    uint8_t seen[18*81] = {0};
    for (int k=0; k<81*n; ++k) {
        NEED(source[k] < (uint32_t)(81*n) && !seen[source[k]]);
        seen[source[k]] = 1;
    }
    uint8_t *old;
    int size, start[101];
    int64_t pos;
    NEED(!take(job->file, i, &old, &size, &pos));
    start[100] = size;
    for (int j=99; j>=0; --j) {
        int end = start[j+1];
        NEED(end >= 8 && !old[end-5]);
        int count = (old[end-8]<<16) | (old[end-7]<<8) | old[end-6];
        NEED(count >= 4 && count <= end-8);
        start[j] = end-8-count;
    }
    NEED(!start[0]);
    int rgb = job->file->rgb;
    // Grow for actual packets, not a worst-case raw picture.
    uint8_t *output = NULL;
    size_t used = 0, cap = 0;
    int k = 0;
    for (int j=0; j<100; ++j) {
        int changed = k<n && ids[k]==(uint32_t)j;
        const uint8_t *piece = old+start[j];
        int len = start[j+1]-start[j];
        if (changed) {
            if (!job->contexts[k] && open_slot(&job->contexts[k], rgb)) goto fail;
            if (supply_tiles(job->contexts[k], strip, bytes, n, k, i%CUT, &piece, &len, source)) goto fail;
            if (len > 0xfffffd || memcmp(piece, old, 2)) goto fail;
        }
        if (used+len+2 > cap) {
            cap = 2*(used+len+2);
            uint8_t *more = realloc(output, cap);
            if (!more) goto fail;
            output = more;
        }
        if (changed) {
            len = relocate(output+used, old+start[j], j, rgb, piece, len);
            if (release_piece(job->contexts[k])) goto fail;
            ++k;
            job->replaced += len;
        } else {
            memcpy(output+used, piece, len);
            job->copied += len;
        }
        used += len;
    }
    if (k!=n || used>INT_MAX || emit(job->file, output, (int)used)) goto fail;
    ++job->next;
    free(output);
    return 0;
fail:
    free(output);
    return __LINE__;
}

int pq_group(PQJoin *job, int grid, int capacity) {
    NEED(job && !job->next && !job->bank);
    return pq_bank_new(&job->bank, grid, job->file->rgb, capacity, 18);
}

int pq_group_emit(PQJoin *job, int i, int n, const uint32_t *ids, const uint32_t *source,
                  int cells, const uint8_t *strip, int bytes, PQBankRow *row) {
    NEED(job && job->bank && i == job->next && i < 18);
    uint8_t *old;
    int size;
    int64_t pos;
    NEED(!take(job->file, i, &old, &size, &pos));
    const uint8_t *data;
    int rc = pq_bank_packet(job->bank, i, old, size, n, ids, source, cells, strip, bytes, &data, row);
    if (rc) return rc;
    NEED(!emit(job->file, data, (int)(row->copied+row->replaced)));
    job->copied += row->copied;
    job->replaced += row->replaced;
    ++job->next;
    return 0;
}

int pq_finish(PQJoin *job) {
    NEED(job && job->next == 18);
    if (job->bank) NEED(!pq_bank_finish(job->bank));
    for (int k=0; k<18; ++k)
        if (job->contexts[k]) NEED(!drain_slot(job->contexts[k]));
    uint8_t digest[32];
    int64_t io[5];
    NEED(!finish(job->file, digest, io));
    NEED(!memcmp(job->digest, digest, 32));
    printf("direct copied=%lld replaced=%lld read=%lld written=%lld\n",
           (long long)job->copied, (long long)job->replaced, (long long)io[0], (long long)io[2]);
    return 0;
}
