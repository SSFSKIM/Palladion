# C3 V7: #344's timed row (path_reveal, trunk against the evaluated-source lift)

Taken in main's quiet window on palladion-cpu, 2026-12-14, under `tools/measure` (the measurement
lock), niced, with `PALLADION_SELF_CHECK=0`. The one-minute load was 0.09 at the start (06:08:36Z)
and 0.29 at the end (06:08:50Z); the host has 64 CPUs. Raw output, with host paths replaced:
`lift1-row.txt`.

- **Before:** 3ef2968b4, trunk 8fbaf27d2 with the `path_reveal` workload (#339).
- **After:** 7444e3931, #344: lift 1 for a constant evaluated path source, merged over 3ef2968b4.
- **Workload:** `perf/workloads/path_reveal/measure.py`, 7 runs per arm with the trees alternating,
  21 for prepare. Per frame = (median T(frames 0..F) − median T(frame 0)) / F of `pld-ir keys`
  (evaluation, snapshot and frame key, one thread). Prepare is `keys --frames 0:0`. No GPU time.

| arm | 1 step, ms/frame | 8 steps, ms/frame | prepare, ms |
|---|---|---|---|
| create_plot_sampled | 0.0481 → 0.0365 (−24.1%) | 0.2493 → 0.1945 (−22.0%) | 1.192 → 1.235 (+3.6%) |
| create_orbit | 0.0222 → 0.0212 (−4.5%) | 0.0934 → 0.0922 (−1.3%) | 1.031 → 1.067 (+3.5%) |
| create_plot_traced | 0.3530 → 0.3548 (+0.5%) | 2.7128 → 2.7188 (+0.2%) | 1.353 → 1.380 (+2.0%) |
| write_mathtex_p50 | 0.0254 → 0.0256 (+0.8%) | 0.1206 → 0.1198 (−0.7%) | 1.522 → 1.538 (+1.1%) |
| write_mathtex_p90 | 0.0510 → 0.0510 (0.0%) | 0.2961 → 0.2973 (+0.4%) | 2.514 → 2.543 (+1.2%) |
| write_text_p90 | 0.0722 → 0.0725 (+0.4%) | 0.4411 → 0.4411 (0.0%) | 3.234 → 3.299 (+2.0%) |
| create_dashed_circle | 0.0878 → 0.0874 (−0.5%) | 0.6213 → 0.6188 (−0.4%) | 1.705 → 1.740 (+2.1%) |
| create_dashed_rounded_rectangle | 0.0434 → 0.0435 (+0.2%) | 0.2856 → 0.2859 (+0.1%) | 1.503 → 1.483 (−1.3%) |

**Reading.**
- #344 lifts an evaluated path source, and only the sampled plot's `Create` has one. Its frame is
  22–24% cheaper at both step counts; its per-run spreads do not overlap (8 steps: 0.193–0.197
  against 0.248–0.252).
- Every other arm is flat within its spread.
- Prepare is 2–4% slower on most arms after (about 0.03 ms), with non-overlapping interquartile
  ranges on the orbit (1.012–1.048 against 1.060–1.080). It is paid once per package.
- **A different pair, not re-measured:** #339's description gave about −16% on the orbit at 8 steps
  (0.1107 → 0.0929 ms). That figure compared main 585696853 against the earlier lift, at loads 2–3,
  before #344; both of its heads are now on trunk, and it is not retaken here.
