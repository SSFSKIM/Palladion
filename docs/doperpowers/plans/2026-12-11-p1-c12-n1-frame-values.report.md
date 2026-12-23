# C12.N1 — Frame Values: the measurement record

The figures behind the [plan](2026-12-11-p1-c12-n1-frame-values.md)'s decisions: what a later row compares against, the protocols, and what is not verified. The full execution report (per milestone: what was built, each fixture and the mutation it fails under, the review rounds, every run) is this file in git history before the commit that cut it: `git show 8df703a88:docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.report.md`.

Hosts are aliases. "Untimed" marks a figure from a shared host: it shows a count or a ratio, not a time. "Production" is `SceneEvaluator::snapshot`, with `ir::frame_key` from `M4` on. "Later frames" are all after a worker's first. `s1` and `s8` are 1 and 8 shutter steps. Glyph tiling at 7,143 copies has 107,146 nodes and 100,002 draws; at 715 copies, 10,726 and 10,010.

## M1 and M2 — The description, the bridge, one thread

Their proofs run as tests (the plan, "The proofs that tests cite by milestone").

**The opening table** (untimed, `palladion-cpu`, 2026-12-11; `M4` has the timed one). It is why no incremental creation was asked of `cpp/eval/`: every example opens in under 5 ms, and an open passes 100 ms only between about 7,000 and 11,000 nodes, 60 to 80% of it in `SceneEvaluator::create`.

| Package | Nodes | `N1`'s whole open, ms | of which `create`, ms |
|---|---|---|---|
| glyph tiling 7,143, glyphs | 107,146 | 1,249 | 714.5 |
| glyph tiling 715, glyphs | 10,726 | 133 | 82.7 |
| `static_paths` 10⁴ | 10,101 | 90 | 47.7 |
| glyph tiling 7,143, whole | 7,144 | 94 | 60.4 |
| `W-math` | 2,385 | 67 | 17.6 |
| both `read_leaf` packages | 204 | 4 | 3.1 to 3.4 |
| `vertex_form` | 36 | 4 | 3.0 |
| the other four examples | 5 to 40 | 0 to 1 | 0.1 to 0.4 |

## M3 — Records kept, generators, threads, the list hash

**The list hash's form** (`D18`; untimed, one thread, medians of 6 rounds, every form with the direct-store encoder; Apple Silicon, then AVX-512). Four records to a leaf was ruled on this table: a hash per draw loses the full rewrite, and 512 records to one hash loses on NEON where change is scattered.

| Form | every one of 100,002 records remade, ns a record | `W-math`'s own frames, ms a step |
|---|---|---|
| a hash per draw, as `M3` built it | 192.9; 196.0 | 0.107; 0.0718 |
| a hash per draw, made in batches | 105.5; 32.0 | 0.0815; 0.0254 |
| 512 records to one hash | 57.2; 21.4 | 0.131; 0.0425 |
| two records to a leaf | 77.1; 24.3 | 0.0635; 0.0210 |
| **four records to a leaf** | 69.0; 20.6 | 0.0773; 0.0233 |
| eight records to a leaf | 60.6; 18.2 | 0.113; 0.0322 |

- The group size of 512 leaves: 128 doubles the hash of a full rewrite (1.797 against 0.831 ms), 2,048 gains nothing where one group is rehashed (untimed, `palladion-cpu`).
- One record's encoding costs about 6 ns by direct stores and 49 through the `Encoder`.

**Tried and dropped.** Copying a record and replacing only its transform when only its node's transform step ran made a pan slower (4.0 to 4.7 ms at 715 copies), because about 90% of a record was its leaf hash.

## M3b — The 2D camera carried once

### The tolerance row: the comparison after composing

The row is registered in the composite's section 13, row 1; the derivation and the exponent range it holds in are in `cpp/scene/src/compare.h`. For a draw `n` nodes below the view group, production's `a` and the composed `b` agree when

    |a − b| ≤ 2^-23 · max(|a|, |b|) + 2 γ_k T + 2^-149,   γ_k = k·2^-53 / (1 − k·2^-53)

- a transform component: `k = 4n`, and `T` is that component of `|W_g| |P|`, the header's world and the draw's placement in absolute values;
- a stroke width: `k = n + 1`, and `T = |s_g · w|`, the header's stroke scale and the width below the group.

There is no safety factor.

- **What is compared.** With a view group, every frame that `verify` or the self-check describes is compared with production's snapshot after `to_snapshot` composes it. Everything is byte for byte but each composed transform component and stroke width of a draw in view, which are under the bound. Steps are compared step for step with a collapsed side expanded. Without a view group everything is byte for byte.
- **The deepest chain below a view group:** 2 nodes, in the corpus's fixtures; the packages are 1 deep.
- **The largest ratio to the bound:** 0.0357, at the corpus's camera fixture with an inner group moving. Every composed value on the packages (972 million at `8776eb142`) equals production's bit for bit.
- **The key against production.** It is finer in one case, a camera move below a float32 step of every transform, counted as `split_view`: 0 on every package. The coarser direction does not exist, and a merge fails the run.

### `C3`'s cut plots and `create_plot_sampled` (C-C)

Timed, `palladion-cpu`, at `27927b259`, ms a frame. Under a pan the walk is the cut itself, remade for each new world, so `N1` equals production; a cut as a function of the view on the GPU would lift that (`N5`'s question). Under a still camera the cut's memo serves it.

| Package | production | `N1`, later frames | `N1`, first frame |
|---|---|---|---|
| `cost_plotscut_pan` s1 | 2.29 to 2.30 | 2.14 to 2.15 | 1.73 to 1.74 |
| `cost_plotscut_still` s1 | 2.01 to 2.02 | 0.0013 | 1.86 to 1.87 |
| `cost_plotsxcut_pan` s1 | 1.88 to 1.92 | 1.62 | 1.85 to 1.86 |
| `cost_plotsxcut_still` s1 | 2.56 to 2.57 | 0.0013 to 0.0014 | 2.55 |
| `create_plot_sampled` s1 | 0.027 to 0.028 | 0.025 to 0.026 | 0.036 to 0.042 |
| `create_plot_sampled` s8 | 0.172 to 0.174 | 0.178 to 0.183 | 0.11 to 0.125 |

`view-forms` on the four cut-plot packages: of 12,000 draws in view at 1 step and 96,000 at 8, up to 6,000 and 48,000 are past the switch, by the world and by the composed placement alike. No draw takes another form and no written value differs.

Work a frame on these rows: each `pan` makes 20 records and runs 1 header and 20 record range tests, each `still` does none of either, and `create_plot_sampled` makes 1 record at s1 and 8 at s8 with no range test.

### A changing paint order

A mover at the root crossing the whole list (the worst case of `D6`'s fix; timed): 2.16 to 2.25 ms on that frame at 100,004 draws on `palladion-cpu` and 5.81 to 5.93 on the `mini`, nearly all of it the hash; other frames 0.12 and 0.29 ms. At 10,012 draws, 0.19 and 0.59 to 0.69 ms. A frame visits 3 walk items where it visited 107,146.

### M3b on Apple Silicon

- **The leaf table on the `mini`** (NEON, BLAKE3 degree 4; ns a record at 100,002 records). `W-math`'s mixed list in the worst block-count order: a hash per draw 249.0, four to a leaf as built 66.0, eight 60.5. The 7,143 tiling: 203.9, 58.5, 49.6. On `palladion-cpu` (AVX-512, degree 16): 260.8 against 19.6, and 212.7 against 19.8.
- **Why `M3c` exists.** With every node under a moving group still evaluated, the SDK's zoom at 7,143 copies ran at only 1.5 to 1.7 times production on the `mini` (56.6 against 87 ms at s1), and a worker's first frame was slower than production's. A node cost two to three times what it cost on `palladion-cpu` (130 against 64 ns a step run, 139 against 51 to 56 ns a draw walked). The likely cause, the per-node state against the `mini`'s caches, is an inference.

### Worker state

An owned node costs 1,552 bytes for its evaluated node, held once a worker since `M3d`, and up to 186 a shutter step for its slot. A kept record is 248 bytes a step and a listed draw about 30. A worker's constant is about 0.1 MB, of which the leaf hasher's buffers are 57 KB, and a kept group's leaves are 16 KiB a step.

| Package | steps | before | after |
|---|---|---|---|
| sparse 7,143 (`M2`, `M3b`) | 8 | 1.26 GB | 0.23 MB |
| the view group's pan and zoom, 7,143 (`M3b`, `M3c`) | 1 / 8 | 216 MB / 1.71 GB | 72 KB / 106 KB |
| `W-math` (`M3c`, `M3d`) | 8 | 38.5 MB | 9.0 MB |

## M3c — A camera move leaves the nodes under the view group resident

**The timed retake** (`palladion-cpu`, 2026-12-14, host alone; `N1` at `348239258` against `M3b` as landed, `main` at `700b824ff`; medians of 3 rounds, ms a frame; the rows marked 2 rounds ran without `M3b`'s arm). `cross` is a zoom that crosses `K5.d`'s switch; `deep` has 99.6% of its draws past it.

| Row | production | first frame | first frame, `M3b` | later frames | later frames, `M3b` |
|---|---|---|---|---|---|
| pan 7,143 s1 / s8 | 140.3 / 982.8 | 79.1 / 94.3 | 119.6 / 820.3 | 0.02 / 0.16 | 14.7 / 116.1 |
| zoom 7,143 s1 / s8 | 141.4 / 1,026.7 | 78.9 / 94.8 | 121.0 / 870.2 | 0.02 / 0.16 | 19.7 / 155.5 |
| cross 7,143 s1 / s8 | 128.6 / 982.6 | 77.1 / 93.0 | 120.2 / 863.2 | 6.14 / 43.7 | 28.7 / 229.6 |
| deep 7,143 s1 / s8 | 98.9 / 628.7 | 71.4 / 308.7 | 107.7 / 966.4 | 32.9 / 262.1 | 59.1 / 500.9 |
| deep 715 s1 / s8 | 6.56 / 57.9 | 6.77 / 17.2 | 6.50 / 79.7 | 1.46 / 11.2 | 3.20 / 39.5 |
| `cost_plotscut_pan` s8 | 19.4 | 18.6 | 18.7 | 17.5 | 17.6 |
| `cost_plotscut_pan` s1 (2 rounds) | 2.40 | 1.70 | — | 2.21 | — |
| `cost_plotsxcut_pan` s1 / s8 (2 rounds) | 1.89 / 14.7 | 1.99 / 14.2 | — | 1.82 / 13.1 | — |
| `create_plot_sampled` s1 / s8 (2 rounds) | 0.02 / 0.09 | 0.05 / 0.09 | — | 0.02 / 0.12 | — |

Deep 715 at s1 is the one camera row whose first frame is over production's (3.1%), accepted as a named row.

**The `mini`** (2026-12-16, `2ace1abbe` against `main` at `b60c79f4b`; medians of 3 rounds, ms a frame, load 2.7 to 3.2):

| Row | production | first frame | first frame, `main` | later frames | later frames, `main` |
|---|---|---|---|---|---|
| pan 7,143 s1 / s8 | 88.9 / 761.2 | 63.4 / 109.5 | 99.3 / 809.6 | 0.018 / 0.132 | 48.85 / 406.8 |
| zoom 7,143 s1 / s8 | 89.2 / 759.2 | 60.1 / 107.9 | 99.8 / 818.4 | 0.018 / 0.132 | 56.24 / 472.5 |

- **The stretch bound** (`D19`, untimed, pan 7,143): 0.020 ms a later frame with it and 1.36 with every node tested alone, at s1.
- **Which packages it reaches** (untimed counts over 49): the decision is on for 17 and off for 32, each for having no view group. None animates `Opacity` or `Visible` at the group or above: that is the figure for a ruling on carrying the group's opacity in the header.

**A scene with no camera.** `W-math` at s8 first lost 17% to the levers: state for this decision had widened the struct every walk strides. Moving that state apart and writing the walk without inexact nodes separately left +2.5%, which `M3d` closed.

## M3d — One scene across a frame's shutter steps

Timed (`palladion-cpu`, 2026-12-16, host alone, 24 shuffled links a head, `f3f1f4a73` against `main` at `aba038f61`), `W-math` at s8: later frames 1.1425 against 1.1641 ms (−1.9%, 95% interval −2.7% to −0.9%), first frame 2.02 against 8.52 ms, production 3.399 and 3.413. The first frame makes 4,247 records and adopts 14,399 from the step before.

Unresolved: deep 7,143 at s8 against `M3c`, +2.4% with an interval of −12% to +18% over 6 links. The work counts are identical.

## M4 — The timed rows

### The protocol

- **`palladion-cpu`, the host alone.** Every head is 12 links of one source (`-ffunction-sections`, lld's `--shuffle-sections=.text*=<seed>`), interleaved by seed, and is judged on the median over seeds of per-seed ratios. Why: production over 12 links of one source ranged from 646.5 to 844.1 ms on the deep zoom (30.6%, a diagnostic on a loaded host), with byte-identical objects, and `N1`'s later frames by 23.4%. No function's offset or order sorts fast links from slow, and `N1`'s ranking of links does not recur between rows (median rank correlation −0.01), so a profile of one link explains nothing.
- **The `mini`** has no section shuffle. `orderfile.sh check` decides between seeded order-file links and the one release link; `mini_links` records the choice.
- **`pld-scene cost` never takes the repeat-frame shortcut,** and its random order never asks one frame twice running, since a repeat is free to a worker and not to production. The floor is `--every-step --no-memo` in random order.
- **Thread rows** make every worker before the clock and run 20 laps. One lap measures a worker's cold first frame and the release's skew: it read 2.30 times on `camera_grid` at 16 threads where laps read 5.44.
- **The allocator's state is recorded per row,** because production's snapshot of the 7,143 tiling maps and zeroes about 1.33 GB a frame. The "tunables" rows run production with `glibc.malloc.mmap_threshold=4294967296:glibc.malloc.trim_threshold=4294967296:glibc.malloc.top_pad=1073741824`, so their ratio does not credit `N1` with production's page zeroing. What was decided about the daemon's allocator is in the [allocator ledger](../ledgers/2026-12-16-c12-n1-allocator-arm.md).
- `cpp/scene/tools/m4/` has the scripts. `table.py` refuses a row that is incomplete, had a refused frame, or whose stamps moved.

### A description against production, `palladion-cpu`

2026-12-16, links built at `5f3e0524e`, before #506 and #524. `N1` ms is the mean over all frames, the first included; the floor is nothing resident and nothing remembered, at s1.

| package | steps | production ms | `N1` ms | production / `N1` (IQR) | `N1` later frames ms | `N1` first frame ms | across links, production / `N1` | random order | floor: production / `N1`; `N1` ms |
|---|---|---|---|---|---|---|---|---|---|
| `camera_grid` | 1 | 0.5212 | 0.0028 | 187.70x (185.11-193.65) | 0.0024 | 0.1537 | 2.5% / 3.6% | 187.07x (186.64-188.97) | 1.83x (1.81-1.85); 0.2828 |
| `camera_grid` | 8 | 2.5415 | 0.0081 | 312.58x (309.92-316.12) | 0.0077 | 0.1882 | 2.9% / 2.5% | 324.39x (321.31-327.54) | — |
| `foundation_seams` | 1 | 0.0437 | 0.0038 | 11.65x (11.43-11.80) | 0.0037 | 0.0311 | 3.2% / 2.6% | 7.62x (7.55-7.66) | 1.45x (1.44-1.45); 0.0304 |
| `foundation_seams` | 8 | 0.0776 | 0.0089 | 8.72x (8.62-8.76) | 0.0089 | 0.0256 | 3.1% / 2.2% | 6.17x (6.11-6.24) | — |
| `glyph_tiling_7143_glyph` | 1 | 121.1623 | 0.9401 | 129.96x (112.79-133.54) | 0.0012 | 22.5322 | 6.1% / 27.3% | 131.29x (113.45-135.10) | 1.48x (1.42-1.51); 82.5499 |
| `glyph_tiling_7143_glyph` | 8 | 122.6934 | 0.9389 | 129.45x (114.07-134.91) | 0.0013 | 22.5038 | 7.0% / 27.0% | 130.42x (111.97-133.32) | — |
| `glyph_tiling_7143_glyph` (tunables) | 1 | 92.3986 | 0.9734 | 95.23x (89.33-100.66) | 0.0012 | 23.3348 | 8.8% / 25.1% | — | — |
| `glyph_tiling_7143_glyph` (tunables) | 8 | 92.4761 | 0.9790 | 96.99x (88.70-101.17) | 0.0013 | 23.4671 | 9.1% / 25.3% | — | — |
| `morph_algebra` | 1 | 0.0687 | 0.0198 | 3.49x (3.43-3.50) | 0.0195 | 0.1101 | 4.8% / 4.1% | 2.74x (2.72-2.75) | 0.99x (0.98-0.99); 0.0736 |
| `morph_algebra` | 8 | 0.1559 | 0.1391 | 1.12x (1.11-1.12) | 0.1386 | 0.3746 | 1.7% / 2.9% | 1.21x (1.20-1.22) | — |
| `static_paths` | 1 | 12.7535 | 0.0207 | 609.72x (574.99-625.16) | 0.0012 | 3.9084 | 3.5% / 18.8% | 617.93x (565.64-625.58) | 1.80x (1.75-1.81); 7.0669 |
| `static_paths` | 8 | 12.6946 | 0.0205 | 616.49x (562.08-625.85) | 0.0013 | 3.8448 | 4.9% / 19.0% | 615.44x (567.30-620.56) | — |
| `vertex_form` | 1 | 0.0566 | 0.0210 | 2.66x (2.61-2.70) | 0.0209 | 0.0685 | 11.8% / 15.7% | 3.29x (3.27-3.32) | 1.26x (1.25-1.27); 0.0446 |
| `vertex_form` | 8 | 0.3050 | 0.1585 | 1.91x (1.90-1.92) | 0.1585 | 0.1117 | 20.4% / 18.7% | 2.53x (2.52-2.55) | — |
| `w_math` | 1 | 1.4388 | 0.1440 | 9.96x (9.82-10.14) | 0.1432 | 0.6201 | 4.0% / 6.5% | 9.17x (9.13-9.21) | 1.33x (1.32-1.35); 1.0806 |
| `w_math` | 8 | 5.9110 | 1.1280 | 5.26x (5.21-5.31) | 1.1266 | 2.0295 | 4.2% / 2.7% | 4.91x (4.84-4.95) | — |

### The `mini`

2026-12-21, `main` at `3cea7ff97`, gate run `20261221-213120-e4-n1-timed-3cea7ff-83795`, 285 rows, none failed. Three runs of one release link, so the spread is run noise and says nothing about layout. A description against production, in order:

| package | s1 | s8 |
|---|---|---|
| `static_paths` | 474x | 470x |
| `camera_grid` | 230x | 356x |
| glyph tiling 7,143 | 61x | 54x |
| `foundation_seams` | 16x | 14x |
| `w_math` | 8.6x | 5.5x |
| `morph_algebra` | 3.8x | 1.6x |
| `vertex_form` | 3.0x | 2.5x |

- Random order: no row below 1.67x. The floor at s1: 1.07x to 2.0x.
- Warm scaling from 1 to 10 threads at s1, `N1` / production: `w_math` 5.2 / 5.6, `morph_algebra` 4.6 / 5.2, `vertex_form` 3.4 / 4.9, `camera_grid` 2.8 / 6.0 (its describe is about 2 µs a frame).

### Opening and a cold twelve-frame sheet

Medians over the 12 links, ms, `palladion-cpu`. `N1` opens with production's three stages (read, verify, create) and three of its own (analysis, resident evaluation, records).

| package | production's three stages | `N1`: the same three + its own | cold sheet, production | cold sheet, `N1` |
|---|---|---|---|---|
| `camera_grid` | 3.71 | 2.80 + 0.42 | 8.9 | 4.0 |
| `camera_pixels` | 0.78 | 0.40 + 0.06 | 0.6 | 0.9 |
| `circle_area` | 0.46 | 0.18 + 0.03 | 0.3 | 0.5 |
| `expr_surface` | 0.57 | 0.30 + 0.03 | 0.3 | 0.6 |
| `foundation_seams` | 1.05 | 0.69 + 0.31 | 1.4 | 1.3 |
| glyph tiling 7,143 | 877.78 | 853.29 + 135.31 | 924.5 | 1,029.6 |
| glyph tiling 715 | 83.42 | 71.65 + 10.15 | 77.9 | 94.6 |
| `morph_algebra` | 5.44 | 4.62 + 0.25 | 5.1 | 5.9 |
| `static_paths` | 68.90 | 59.09 + 9.33 | 206.6 | 82.5 |
| `vertex_form` | 4.65 | 3.99 + 0.20 | 4.5 | 5.2 |
| `w_math` | 42.26 | 36.89 + 2.14 | 42.5 | 35.2 |

**A cold sheet is slower than production's on most packages.** On the `mini` it is slower on 18 of 24: the 7,143 tiling 950 against 818 ms, the small scenes by 0.1 to 2.2 ms. It is faster on six (`static_paths` 79 against 210 ms, `camera_grid` 4.2 against 10.8). `N1`'s own stages, 96 ms of the tiling's open there, are work production does not do. No row is open for it.

### Threads

Warm scaling from 1 thread, `N1` / production (2026-12-16, `e33c0eebd`, 3 links, 20 laps):

| package | steps | 2 | 4 | 8 | 16 | 32 | 64 |
|---|---|---|---|---|---|---|---|
| `camera_grid` | 1 | 1.63 / 1.70 | 2.38 / 3.37 | 3.96 / 6.63 | 5.44 / 12.24 | 7.09 / 19.60 | 7.29 / 16.98 |
| `camera_grid` | 8 | 1.62 / 1.71 | 2.67 / 3.06 | 3.99 / 4.54 | 6.70 / 8.59 | 8.43 / 13.30 | 10.01 / 13.23 |
| `morph_algebra` | 1 | 1.71 / 1.88 | 2.87 / 3.67 | 4.96 / 6.95 | 7.09 / 11.16 | 11.92 / 17.79 | 18.22 / 9.82 |
| `morph_algebra` | 8 | 1.54 / 1.69 | 2.38 / 3.11 | 3.51 / 6.00 | 4.00 / 8.38 | 7.31 / 12.27 | 11.97 / 10.22 |
| `vertex_form` | 1 | 1.80 / 1.89 | 2.96 / 3.70 | 5.24 / 7.34 | 9.74 / 12.62 | 14.29 / 22.03 | 22.08 / 13.28 |
| `vertex_form` | 8 | 1.88 / 1.95 | 3.05 / 3.73 | 5.31 / 7.38 | 10.79 / 13.86 | 18.59 / 24.81 | 27.27 / 21.93 |
| `w_math` | 1 | 1.83 / 1.78 | 3.40 / 3.56 | 7.13 / 6.40 | 14.00 / 9.71 | 24.50 / 13.67 | 27.27 / 12.10 |
| `w_math` | 8 | 1.85 / 1.90 | 3.67 / 3.76 | 7.26 / 6.83 | 13.93 / 11.97 | 22.30 / 19.73 | 23.17 / 21.14 |

The memo's price (`D7`): at s1 `morph_algebra`'s misses over all workers grow from 9,276 at 1 thread to 21,468 at 64, and `vertex_form`'s from 5,112 to 5,442.

**The shared pin** (#524, `a38af4df3` against `e33c0eebd`, interleaved). A lane's warm cost a frame against 1 thread, before and after a describe stopped writing to the opened scene's shared reference count:

| package | 16 threads | 32 | 64 |
|---|---|---|---|
| `camera_grid` s1 | 2.63x to 1.08x | 3.88x to 1.22x | 5.22x to 1.53x |
| `camera_grid` s8 | 2.01x to 1.41x | 2.72x to 1.49x | 4.28x to 1.66x |
| `vertex_form` s1 | 1.35x to 1.11x | 1.72x to 1.21x | 2.32x to 1.49x |
| `vertex_form` s8 | 1.16x to 1.11x | 1.26x to 1.15x | 1.72x to 1.54x |

`camera_grid` at s1 then scales 10.09x at 16 threads (production 12.0 to 12.4x) and 13.21x at 64. About 1.5x remains at 64 threads, as on the scenes that never felt the shared write.

### A read-driven plot

`foundation_seams` with its plot made to read a tracker tweened at the end runs its generator on 31 of 1,696 frames at s1 and 32 at s8: frame 0 and the tween's. With the plot constant it runs on none.

### Entry 16's cause, and `C3`'s #506

- The million-table verifier (entry 16) is fixed in `cpp/ir` (`kVerifierMaxTables`), so the 7,143 tiling at s8 is an ordinary row.
- #506 (a snapshot's steps reuse storage), production alone on the deep zoom at 7,143, 12 links a head: 0.706 of the time at s1 and 0.541 at s8 on glibc's defaults, 1.005 and 0.991 under the tunables. So the gain is the page zeroing, and it holds on the daemon's job thread: 38,000 to 41,000 minor faults a frame before, none after.

### `scene-values`' length

Rehearsed on `palladion-eng1`: 27 s for one root's supported scenes and 330 s for the workloads in full, about 1.6 minutes of checks for the `mac` share.

## The rows after M4

- **The `Encoder`** (#564, `ee3e5a278`). Timed, `palladion-cpu`, 12 links a head, `N1` against `main` at `f06983c5b`, s1 and s8: `camera_grid` 0.977 and 0.944, `morph_algebra` 0.984 and 0.987, `w_math` 0.991 and 0.996, the rest within production's floor. The other arm, parts handed straight to BLAKE3, lost 4% on `w_math` with no seed faster, and is not merged.
- **The evaluator's snapshot builder kept between frames** (#537): it refaulted only at 8 steps, which no built-in preset uses, so today's daemon jobs gain nothing from it.
- **A `WarpClip` that starts on a singular or near-singular frame** (#496, #581). The form and its threshold, τ = 2⁻²⁰ on σ2 / σ1, are stated in `cpp/eval/include/palladion/eval/path_ops.h`.
  - An identity warp is its start path in its own verbs, so a held polyline stays a polyline. That holds only for a map whose two outputs are the point's Params 1 and 2 themselves, with `smooth_handles` off: smoothing recomputes the handles from the anchors and can move them, and a map that is only equal to the identity is warped as before, its lines raised to cubics.
  - No rule is both exact and bounded: any bounded pseudo-inverse loses the displacement across the collapsed direction. So the ordinary inverse is kept bit for bit above the threshold.
  - Hardening for magnitudes past 2⁵⁰⁰ was reverted, since nothing there can be drawn; the code states its domain.
  - No package's bytes moved.

## Not verified

- **The `mini`'s timed rows carry no layout spread.** `orderfile.sh check` passed there only afterwards (2026-12-22, after #631), so a later row can take seeded order-file links.
- **`M4`'s rows on `palladion-cpu` were not retaken** after #506, #524, #537 and #564. Production's snapshot is faster since #506, so the ratios on large scenes read high against today's.
- The cause of the `mini`'s higher cost a node before `M3c` (above) is an inference.
- The private third clip of `G7` was not checked. The two committed ones, `expr_surface` and `vertex_form`, have no view group and compare byte for byte.
- ThreadSanitizer runs on demand (the `thread-sanitize` preset) and is no gate job. The last full run on record is `M3c`'s.

## Residue

Each ships as it is.

- **At the limits of the exponent range the key is finer than production's:** a draw can change between `InView` and `Own` while production's bytes hold (a stroke scale crossing 2^±48, a header crossing 2^±256, a record crossing its budgets). `verify` rejects it. Contrived scales only.
- **Rotations that cancel exactly** (±45°) in a chain under a large group scale can pass the comparison's bound: a reported difference, never a silent pass.
- **`to_snapshot`'s collapse keeps the first step's entity ids,** so two steps that differ only by translations below 2^-53 are reported as a difference. Loud, and contrived.
- **`K5.d`'s decision past the switch is not memoized:** a colour change under a still camera cuts again in every frame there.
- **`K5.d`'s form switched between two snapshots** leaves records kept under the old form. Only tests set the form.
- **No edit pair of the key cases holds a mesh,** so the mesh matching in `AnEditNamesNewGeometryOnlyForTheDrawsItChanged` is never exercised.
- **The scene cache copies the opener's diagnostics after the scene is cached.** If that copy throws, the caller and its waiters get the exception and the next call is a hit.
- **A package with inexact nodes never takes the whole-overlay fast path** (one shared list for every step). It matters only if the list's build shows in a measured split.
- **`PLOT_TRIM_UNDER_WARP` under an identity hold** is still refused, as before #496, though the identity now carries the plot's parameter (`C3`'s).
