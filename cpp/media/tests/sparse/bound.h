#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct PQJoin PQJoin;
int pq_check(const char *path, int rgb, const uint8_t *hashes, uint8_t *digest);
int pq_begin(PQJoin **out, const char *seed, const char *dest, int rgb, const uint8_t *digest);
int pq_emit(PQJoin *job, int i, int n, const uint32_t *ids, const uint32_t *source,
            const uint8_t *strip, int bytes);
int pq_finish(PQJoin *job);
int pq_drop(PQJoin *job);
#ifdef __cplusplus
}
#endif
