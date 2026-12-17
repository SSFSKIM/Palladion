#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Fixed test domain. Reject unreduced ratios instead of giving one clock
// multiple commitment domains. All rates leave distinct 1 ms timestamps.
static inline int pq_rate_valid(int num, int den) {
    return (den == 1 && (num == 24 || num == 30 || num == 60)) ||
           (den == 1001 && (num == 24000 || num == 30000 || num == 60000));
}

typedef struct {
    uint8_t file[32], profile[32], domain[32], packets[32], publication[32];
    int64_t read_bytes, end_ms, duration_min, duration_max, not_adjacent;
    int64_t default_ns;
    int avg_num, avg_den; // Diagnostic only, not the requested rate.
} PQRateSeal;

// Include rate_check.inc once after the private delivery bridge.c.
// One ordered tight SHA-256 per position. Supply space for a 32-byte
// commitment per cut (including any short final cut). Use neither the
// receipt nor cuts on ANY failure. Link only after all independent
// caller checks (including source profile and packet oracle) pass.
int pq_rate_check(const char *path, int rgb, int positions, int num, int den,
                  const uint8_t *truth, size_t truth_bytes, uint8_t *cuts,
                  size_t cut_bytes, PQRateSeal *seal);

#ifdef __cplusplus
}
#endif
