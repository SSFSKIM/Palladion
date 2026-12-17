#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Trusted private fixture only. Fixed 1920x1080 level-3 Rice with CRC,
// cut 6, grid 100/225/450. Owner checks the seed's profile & whole-file
// digest, packet clocks and key flags and verifies the closed mux output.
typedef struct PQBank PQBank;

typedef struct {
    int grid, capacity, contexts, resident_slices;
    int position, active, packets, relocated;
    int64_t copied, replaced, buffer_capacity;
} PQBankRow;

// Eager bank covers every count 0..capacity. A nonzero return anywhere
// is terminal: discard unpublished bytes, call pq_bank_drop (even on
// failed creation). status is the failing C source line.
int pq_bank_new(PQBank **out, int grid, int rgb, int capacity, int positions);

// Optional research arms. Lazy opens only groups used by this or an
// earlier part. PAD81 adds one lazy 9x9 packet for widths 70..79 on
// grid 225 (no extra caller input). A failed late open poisons the job.
enum { PQ_BANK_EAGER, PQ_BANK_LAZY, PQ_BANK_PAD81 };
int pq_bank_new_mode(PQBank **out, int grid, int rgb, int capacity, int positions, int mode);

// Bounded PAD81 (exact groups if limit<81). Limit counts resident
// slice states, not bytes. Grid 225 only, capacity 1..79.
// Every nonempty selection requires a successful offer at its opening.
// A zero status with a nonzero reason means the caller can skip the
// whole cut instead. No entropy history has advanced on that refusal.
enum { PQ_READY, PQ_LIMIT, PQ_OPEN_FAILED };
typedef struct {
    int reason, required, starts, dropped, rolled_back, resident;
} PQOffer;
int pq_bank_new_bounded(PQBank **out, int grid, int rgb, int capacity, int positions, int limit);
int pq_bank_admit(PQBank *bank, int first, int active, PQOffer *result);

// One call per position in order, including clean positions. ids[active]
// are ascending ordinals fixed through a part. source[source_count] is a
// permutation from slot-major, then row-major 64x4 cells to tile offsets
// in strip. All NV12 Y tiles then all UV tiles, or RGBA tiles. For clean
// input pass zero counts and bytes. Caller owns all inputs through return.
// Successful output is row.copied+row.replaced bytes, borrowed until the
// next call or drop. Even a clean packet is copied to the bank's buffer.
int pq_bank_packet(PQBank *bank, int position, const uint8_t *seed, int size,
                   int active, const uint32_t *ids, const uint32_t *source,
                   int source_count, const uint8_t *strip, int bytes,
                   const uint8_t **out, PQBankRow *row);

// Alternate destination: an empty, independent AVPacket descriptor.
// Caller releases the packet even on failure. Never point it at the seed.
struct AVPacket;
int pq_bank_owned(PQBank *bank, int position, const uint8_t *seed, int size,
                  int active, const uint32_t *ids, const uint32_t *source,
                  int source_count, const uint8_t *strip, int bytes,
                  struct AVPacket *out, PQBankRow *row);

// Must succeed before publication; drops no resources. The terminal
// short cut is not a source of reusable encoder contexts.
int pq_bank_finish(PQBank *bank);
void pq_bank_drop(PQBank *bank);

// Alternate cold path: skip an entire aligned part when a dense encoder
// or an unchanged compressed part supplies it instead. No codec advances.
int pq_bank_skip_part(PQBank *bank, int first);

#ifdef __cplusplus
}
#endif
