# Performance record

Measured rows, newest first. A figure taken on the Mac alone is provisional until repeated on the L4
(phase 1 spec, Machines). Each row names its machine, load, method and what it compares; raw runs
stay off the repository.

| Date | Change | Machine, load | Method | Figure | Status |
|---|---|---|---|---|---|
| 2026-12-08 | C1 K2.g: `Device::wait` waits for Metal's commit feedback (a failed submission throws) | M1 Max (Metal 4), load average 18.5–20.3 | `pld-frame-measure --pipelined N k6-grey-card`, wall ms per frame, 8 alternating rounds of 400 frames against d3cea365 | 1 in flight: 1.101 → 1.236 ms median (+0.135 ms, +12%); paired round differences −0.13, +0.37, +0.51, +0.29, +0.02, −0.01, +0.28, +0.17 ms. 3 in flight: 0.366 → 0.353 ms (−3.7%, within noise) | provisional (Mac loaded) |
| 2026-12-08 | same | M1 Max, load average 13.8–19.9 | the same, `f12` (1080p), 6 rounds of 100 frames | 3 in flight 19.13 → 19.30 ms (+0.9%); 1 in flight 19.98 → 19.48 ms (−2.5%): within noise | provisional (Mac loaded) |
| 2026-12-08 | same | palladion-l4 (Vulkan), load average 14–30 (shared) | the same; `k6-grey-card` 3 in flight, 8 rounds of 400; `f12` 6 rounds of 100 | k6-grey-card 0.093–0.109 against 0.092–0.107 ms; f12 −0.5% (3 in flight), +0.0% (1): no change (Vulkan has no feedback to wait for) | measured |
