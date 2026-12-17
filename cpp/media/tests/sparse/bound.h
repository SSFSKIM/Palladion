#pragma once
#include <stdint.h>
#include "packet_bank.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct PQJoin PQJoin;
int pq_check_positions(const char *path, int rgb, const uint8_t *hashes, uint8_t *digest, int positions);
int pq_check(const char *path, int rgb, const uint8_t *hashes, uint8_t *digest);
int pq_begin(PQJoin **out, const char *seed, const char *dest, int rgb, const uint8_t *digest);
int pq_emit(PQJoin *job, int i, int n, const uint32_t *ids, const uint32_t *source,
            const uint8_t *strip, int bytes);
// Optional bank path instead of pq_emit, one borrowed row per position.
int pq_group(PQJoin *job, int grid, int capacity);
int pq_group_emit(PQJoin *job, int i, int n, const uint32_t *ids, const uint32_t *source,
                  int cells, const uint8_t *strip, int bytes, PQBankRow *row);
int pq_finish(PQJoin *job);
int pq_drop(PQJoin *job);
#ifdef __cplusplus
}
#endif
