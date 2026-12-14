# C3 V7 A2: the pan rows (the weld's cost under a moving view)

Run `a2-pan-timed-6b15681-r7b` on palladion-cpu, under the measurement lock, 7 runs, 1 shutter step.

- **Trees:** before 20f4379516b6ef854dfbd2800126ca7b1b776c78 (main), after 6b156815e5e24a160625e1c862498437504f01d2 (A2's head).
- **Run:** 2026-12-14T13:47:52Z to 13:49:21Z (89 s). One-minute load 1.63 at the start; at the end 1.14, 2.80, 8.64 (1, 5 and 15 minutes).
- **Method** (time_keys.py): per frame = (median T(all) − median T(frame 0)) / F, F being the log's `frames`: 119, and 599 for `cost_plotscut_pan`. `ir-` is `pld-ir keys`, `scene-` is `pld-scene keys`, each tree's own release binary.

Per frame, ms: median [range over the 7 runs].

| Package | ir-before | ir-after | scene-before | scene-after |
|---|---|---|---|---|
| `x2_sampled_reveal` | 0.0393 [0.0355, 0.0437] | 0.0369 [0.0348, 0.0395] | 0.0517 [0.0482, 0.0554] | 0.0529 [0.0502, 0.056] |
| `loop_sampled_reveal` | 0.0119 [0.0107, 0.0127] | 0.0124 [0.0118, 0.0158] | 0.0206 [0.0181, 0.0232] | 0.0226 [0.0214, 0.0253] |
| `x2_traced_reveal` | 0.3432 [0.3414, 0.3706] | 0.3446 [0.3419, 0.3749] | 0.3508 [0.3484, 0.358] | 0.3514 [0.3488, 0.3544] |
| `loop_traced_held` | 0.0353 [0.0336, 0.036] | 0.0696 [0.0683, 0.0702] | 0.0622 [0.0601, 0.0628] | 0.1281 [0.1273, 0.1375] |
| `cost_plotscut_pan` | 3.9306 [3.9033, 4.0272] | 3.8738 [3.8102, 4.1419] | 6.3051 [6.2782, 6.4303] | 6.389 [6.3262, 6.4718] |

Notes:
1. The weld's cost shows on `loop_traced_held`, with disjoint ranges on both paths: about 0.035 ms a frame in `pld-ir keys` (0.0353 → 0.0696) and about 0.066 ms in `pld-scene keys` (0.0622 → 0.1281). Nothing else resolves, B′ included.
2. The run before it, r7, is void: time_keys.py's default frame count called `pld-ir keys --frames 0:100000`, which does not clip to the scene, so r7 spent its 300 s counting frames. r7b passes F explicitly.

Source: the run's launch log (`pan-timed-r7b.launch.log`; on the host, `a2-pan-timed-6b15681-r7b.jsonl`).
