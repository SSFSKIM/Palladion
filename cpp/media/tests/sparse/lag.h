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

// Caller owns all input through return. One mode through each interval.
// FULL first or fallback: tight full RGBA or NV12, zero active/cells.
// SPARSE: packet_bank.h strip and mapping; nonempty, through the whole
// interval. CLEAN: no input. Partial tails are allowed only at job end.
int pq_lag_packet(PQLag *job, int position, int mode, int active,
                  const uint32_t *ids, const uint32_t *source, int cells,
                  const uint8_t *input, int bytes, PQLagRow *row);

// Drains both encoder paths and closes. Drop before independently checking
// the closed file to free codec memory. Verify before linking as usual.
int pq_lag_finish(PQLag *job, PQLagTotals *totals);
void pq_lag_drop(PQLag *job);

#ifdef __cplusplus
}
#endif
