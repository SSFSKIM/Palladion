# F — isolating the CPU cost

Keep the selectivity result separate from delivery. In this **one-off**
serial diagnostic, even on a coherent math window a nearly tenfold strip
preparation improvement translated to about fivefold when including
snapshot, key, path decoding and stroke expansion. One of the adverse
controls got slower. This is not a rate, a gate row or a hardware projection.

All [raw process ns and counters](diagnostic.tsv), including cold starts and
the negative cases. Pinned selection and executable source **db50d44f1**
(see that revision's [diagnostic.sh](diagnostic.sh)), 2026-12-16 UTC
16:44:33–16:44:53 in an exclusive tail after the architecture run. x86 Linux,
CPU-only release binary SHA256
fa80583ff3296af652b91cd286ec376f8faf268b2156812fa04e318744884921.
Same C11 inputs and setup as [the pilot](results.md); one-minute load at
observations 0.23–0.45. One worker, one lock, all cases zero exit, both
original and candidate in-process, candidate first. One command inside
tools/env with a dedicated PALLADION_RUNTIME_DIR containing input and streams:

```sh
PALLADION_MEASURE_WAIT=1 timeout -k 1s 124s nice -n 15 tools/measure bash perf/c11/pq_incremental/diagnostic.sh
```

No retakes. Diagnostic process CPU, not elapsed time. **Candidate** is
proof_ns + plan_ns (including producing the actual compact buffers).
**Control** is dense_ns with reusable stock output vectors. Add
eval_ns + expand_ns to both for the common front end. Holds pay evaluation
and key formation in both, no subsequent work. Verification-only builds,
counter extraction, final destructors, package setup, the device, cache
publication, consumption, encoding and I/O aren't in the comparison.
These are chosen development windows, not a weighted or independent sample.

* mvt 1024..1279: 89.23 vs 890.04 ms (9.98×), plus 96.64 ms each
  (5.31× including the common front end). Recap 720..975: 140.93 vs
  1,148.73 plus 91.68 (5.33× inclusive). Projectile 1200..1455: 163.13
  vs 695.73 plus 86.00. Full 4K vertex_form: 853.23 vs 2,140.24 plus 80.52.
* Flight 174..191: paired revision alone 27.88 vs 356.20 ms, but 84.49
  common. With the 18 independent cold seeds the whole CPU comparison
  is 808.68 vs 1,134.70 ms (1.40×). This is F with an expanded recipe,
  **not** SupportBook, per-slot witnesses or the actual file path.
* Full camera_pixels includes 30 locals; it is not pure pan. The
  illustration parallax-only window 150..185 rebased every change:
  1,172.61 vs 1,164.50 ms. Physics rings 690..881 (165 cooldown calls):
  2,210.26 vs 2,207.09. Do not interpret tiny differences as reliable.
* **Loss:** standing_wave 672..863, 855.95 vs 789.50 ms plus 200.68 each.
  All 172 locals selected all active inputs; both arms flattened exactly
  2,068,375 segments. Proof alone cost 74.84 ms. Only 301,076 /
  1,555,200 output cells remained. This would need demonstrably cheaper
  downstream work to justify the extra CPU. Don't enable all-selected
  compaction unconditionally to maximize the admission counter.
