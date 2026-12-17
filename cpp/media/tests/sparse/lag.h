#pragma once
#include "packet_bank.h"

#ifdef __cplusplus
extern "C" {
#endif

// Cold 1080p/30 FFV1 Rice, one video track, closed 6-frame intervals.
// Caller certifies all omitted histories against the preceding interval
// (not the preceding picture). This transport does not infer the mask.
typedef struct PQLag PQLag;
enum { PQ_LAG_FULL, PQ_LAG_SPARSE, PQ_LAG_CLEAN };

typedef struct {
    PQBankRow bank;          // Group counters only. Empty on FULL/CLEAN.
    int position, mode, dense_packets;
    int64_t copied, replaced, ring_bytes, readback_bytes, ring_buffer_bytes;
} PQLagRow;

typedef struct {
    int64_t written, seeks, ring_peak, ring_buffer_peak;
} PQLagTotals;

// Creates the staging file exclusively. Never publishes. A nonzero
// status invalidates the candidate: drop the handle even on failed
// creation. Remove only your own staging file inside a private root.
int pq_lag_new(PQLag **out, const char *path, int grid, int rgb, int capacity, int positions);

// Explicit history variant. depth is a maximum number of prior six-frame
// parts (1..4), not frames. It does not require warming all parts before
// using one that exists. pq_lag_new is the depth=1 wrapper.
int pq_lag_new_depth(PQLag **out, const char *path, int grid, int rgb, int capacity,
                     int positions, int depth);

// Explicit private clock profile, verified with rate_check.h. Unlike
// legacy 30 Hz, the end is rounded from the next absolute boundary.
int pq_lag_new_rate(PQLag **out, const char *path, int grid, int rgb, int capacity,
                    int positions, int depth, int num, int den);

// Explicit clock + bounded PAD81 bank. Before rendering a SPARSE cut,
// pass the proved width to admit. Zero status + nonzero reason requires
// a FULL cut (back=0) and a dense successor book. No retry mid-cut.
int pq_lag_new_bounded(PQLag **out, const char *path, int grid, int rgb, int capacity,
                       int positions, int depth, int num, int den, int limit);
int pq_lag_admit(PQLag *job, int first, int active, PQOffer *result);

// Optional before the first packet: join directly into independent
// packet storage. No separate bank-to-ring payload copy.
int pq_lag_direct(PQLag *job);

typedef struct {
    int packets, buffers;
    int64_t logical, unique; // ring after retirement
    int64_t workspace_peak;  // unique ring + join buffer, including overlap
    int64_t copy_bytes;      // bank-to-ring payload copies only
} PQLagLive;

// Optional after a completed cut starting at first, including a short
// tail. Bit d-1 retires the prior part d cuts before THIS cut. A set
// bit for an expired or previously dropped part has no effect. Caller
// owns the future-use proof. Later access to a dropped origin fails.
int pq_lag_retire(PQLag *job, int first, uint32_t mask, PQLagLive *live);

// Caller owns all input through return. One mode through each interval.
// FULL first or fallback: tight full RGBA or NV12, zero active/cells.
// SPARSE: packet_bank.h strip and mapping; nonempty, through the whole
// interval. CLEAN: no input. Partial tails are allowed only at job end.
int pq_lag_packet(PQLag *job, int position, int mode, int active,
                  const uint32_t *ids, const uint32_t *source, int cells,
                  const uint8_t *input, int bytes, PQLagRow *row);

// back=0 iff FULL. Otherwise back=1..depth is a declared, proved source:
// the complete interval starting at 6*(position/6-back). It must already
// exist and remain fixed through the current cut. The old wrapper selects
// one part back for non-FULL. ring_bytes counts logical payloads;
// ring_buffer_bytes counts each shared backing AVBuffer just once.
int pq_lag_packet_from(PQLag *job, int position, int mode, int back, int active,
                       const uint32_t *ids, const uint32_t *source, int cells,
                       const uint8_t *input, int bytes, PQLagRow *row);

// Drains both encoder paths and closes. Drop before independently checking
// the closed file to free codec memory. Verify before linking as usual.
int pq_lag_finish(PQLag *job, PQLagTotals *totals);
void pq_lag_drop(PQLag *job);

#ifdef __cplusplus
}
#endif
