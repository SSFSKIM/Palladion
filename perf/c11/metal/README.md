# Does a cache choice travel from Vulkan to Metal?

Both vertex_form comparisons used the earlier Text face. The
[Noto Serif refresh](../screen30/noto/README.md) checks that example's
CPU inputs, not a new Metal delivery.

**Redraw won for an original plus one edit on both stacks. For the
edit alone the winner changed.** On the mini, the cache saved 39.54 ms
on the edit, too little to recover its first-file cost of 142.05 ms.
Do not extrapolate a break-even number of edits: there was exactly one.

The [forecast](forecast.json) transferred the write-cache/redraw ratio
from [the L4](../delivery.md). The project coordination log recorded
the three ratios and digest at 15:19 UTC on 2026-12-16, **after** the
aborted sitting below but before the 16:46 validation and 16:47 timing
jobs. That chronology is operator-reported here: the forecast and
results entered git together. The test verifies the contents, not the
date, against SHA-256
`ca8732e86236e426546bac99b2986648341f35b9b006a4009ae96c5b12fdad17`.
The [compact record](transfer.json) retains both sets of takes and
the original observation digests. Compare mirrored estimates through
file close, **within** each isolated sitting.

| Endpoint | Mini redraw s | Mini cache s | L4 prediction | Mini ratio | Absolute error vs prediction / vs 1 |
|---|---:|---:|---:|---:|---:|
| Both (primary) | 3.8182 | 3.9207 | 1.8470 | 1.0268 | 0.8201 / 0.0268 |
| Original | 2.0165 | 2.1586 | 1.8049 | 1.0704 | 0.7345 / 0.0704 |
| Edit | 1.8016 | 1.7621 | 1.8992 | 0.9781 | 0.9212 / 0.0219 |

The transferred decision lost no time on the primary endpoint. The
two mirrored differences put the cache penalty at 99.35–105.67 ms
and its edit saving at 38.59–40.49 ms. Neither is a confidence interval.
Even assuming no effect predicted the magnitude better on all three
endpoints. One additional uncached mini original took 2.020 s through
close and 6.974 s through verification.

Same development script and rider edit: 522 positions at 60 Hz, 131
changed, 391/391 shared keys hit, single-step 1080p hardware HEVC.
Each take starts a fresh daemon with empty frame cache. The input hashes
differ because the older harness hashed both script texts and the newer
one hashes input file digests plus the substitution. The scene and
configuration files are unchanged between pins. The binaries, OS,
drivers, encoders and harness differ. This is **not** an isolated GPU
comparison, an estimate for a new project or a cross-device parity claim.

Each mini version had **eight distinct file hashes but one decoded
picture-stream hash** across the eight takes. The L4 had one of each per
version. Do not require reproducible container bytes to compare decoded
delivery. These hashes do not locate the byte differences.

Earlier mini attempt `20261216-140754-main-c11-mini-7667db4-42558`
stopped at index 7 on the minute-load guard (4.61 vs limit 4). No
samples carried forward. The accepted run kept the initial load check,
measured current CPU occupancy over one second before each take instead
of testing the past minute again, and ran alone. Both the gate and the
within-sitting guards passed. This change is another reason not to pool
measurements.

## Separate camera check: luma alone misses changes

[Camera follow](camera.json), 180 positions at 30 Hz on the mini,
same preset and extent but **untimed**, shared host, API and shader
validation enabled. All ten K4 windows passed against the respective
pre-encode NV12. Of 29 identical adjacent source pairs in each version,
decoded Y changed on seven in each. Counting any plane gives **9** in
the original and **18** in the edit. The largest held V changes were
0.1020 and 0.1076 code values RMS respectively. Counts alone say nothing
about perceptibility or fidelity to an independent renderer.

The [position series](camera.frames.json.gz) retain plane and temporal
measurements, not video. Run `python3 -m pytest perf/c11/test_metal_transfer.py`
in the test environment to reproduce the ratios and check held drift.
