# G4 — Measured cost of producing frames in Palladion (evidence for the below-`ScenePackage` redesign)

Collected 2026-12-10 from the repository at `main` 22eb45f9 (read-only). Every figure below is
quoted from a source with its `path:line`; nothing is averaged or reconciled. Disagreements are
listed, not resolved.

**How this document is laid out.** Part A is a cross-source synthesis written for the designer: the
headline figure per workload and machine, what each source says bounds it, the disagreements that
cross sources, and the gaps. Parts 1–6 are the full evidence in the six requested sections; each
section holds one sub-block per source group, and each sub-block keeps that group's own citation
abbreviations (the key is in "Source groups and citation keys" just below).

**Machines** (as the sources name them): **L4** = `palladion-l4`, NVIDIA L4, Vulkan, 28 CPUs
(driver 580.196.07 for S1/S3; 615.71.10 from K5.b/K7 on). **mini** = Mac mini M2 Pro, Metal 4,
16 GB, "the quiet Mac". **M1 Max** = the owner's MacBook, heavily shared (its CPU and pipelined
figures are treated as upper bounds or noise). **RTX PRO 6000** = S3's one-off ceiling run ("judges
nothing"). **`palladion-cpu`** = Linux CPU build machine. **L40S** = probed for correctness only.

**Provisional rules that colour everything** (spec `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`):
- `:87` (`P1-D5`): "A measurement taken on the Mac alone is **provisional** until repeated on the L4."
- `:439` and K6 report `:90`: Metal GPU timestamps through the RHI did not bracket work until K2's fix;
  "Every Metal GPU-time figure in this child's records is kept but marked not trustworthy";
  wall-clock figures stand. K5's mini GPU column (commit 128bf9b) predates the fix but K5 does not flag it.
- `:439` (from S1): the L4 drops an idle GPU "from 2040 to about 600 MHz while it waits on CPU work",
  so sequential GPU times are inflated; trusted GPU times are sustained-clock or pipelined.
- S1, S3, S5 figures are spike prototypes (`spikes/s*/`), not the production engine.

## Source groups and citation keys

| Group | Files | Citation form |
|---|---|---|
| G-S1S5K1K2 | ledgers `2026-12-05-p1-s1-findings.md` (S1), `…-p1-s5-findings.md` (S5), `…-p1-c1-k1-report.md` (K1), `…-p1-c1-k1f-report.md` (K1F), `…-p1-c1-k2-report.md` (K2) | `S1:225`, `K1F:80` |
| G-S3 | ledger `2026-12-05-p1-s3-findings.md` incl. follow-ups F0–F10 | `S3:725` |
| G-K5K8 | ledgers `…-p1-c1-k5-report.md`, `…-k6-report.md`, `…-k7-report.md`, `…-k8-report.md` | `k6:L503` |
| G-K9K0K3K4 | ledgers `…-p1-c1-k9-report.md`, `…-k0-report.md`, `…-k3-report.md`, `…-k4-report.md`; plan `2026-12-05-p1-c1-k3-typeset-daemon.md` | `k9:138`, `plan k3:100` |
| G-SPEC | specs `2026-12-05-palladion-design.md` (R), `2026-12-05-phase1-studio-visual-core.md` (P1); plan `2026-12-05-p1-c1-foundation.md` (FP, incl. `FD16` at FP:309–326); `perf/` READMEs | `P1:439`, `FP:317`, `perf/workloads/static_paths/README.md:35` |
| G-C3 | ledgers `…-p1-c3-coverage.md`, `…-p1-c3-v2-report.md`, `2026-12-08-p1-c3-parity-registration.md`, `p1-c3-coverage/`; sweep of `s2`, `s4`, `c6` ledgers and all other plans | `P/` = `docs/doperpowers/plans/`, `L/` = `docs/doperpowers/ledgers/` |

All ledger paths are under `docs/doperpowers/ledgers/`. Null results (checked, no frame-cost figure):
the C3 coverage ledger (only Manim default run times), the C3 parity-registration ledger, the
`p1-c3-coverage/` data, plans k1, k2, k9, c3-v2, c3-v3, c3-v10. `perf/` holds tools and README tables
only; `git ls-files perf` shows no recorded performance-record file, and the C11 plan file named in
P1's tracking map (`docs/doperpowers/plans/2026-12-05-p1-c11-performance.md`) does not exist.

---

# Part A — Cross-source synthesis

## A1. Headline figures per workload and machine (do not add rows together: commits, harnesses and machines differ)

### `W-math` (real Manim CE scene, 2,337 paths, 172 k verbs, no layers; S1:69-77)

| Stage | L4 | mini (M2 Pro) | Source, commit, status |
|---|---|---|---|
| CPU frame production (evaluation + snapshot + key + check, `pld-ir keys`), 1 step | 1.86 ms (after K1.f; 2.92 before) | — | K1F:82, FP:175; f9a25c5 / 622d6bc; quiet L4; final |
| same, 8 steps | 22.9 ms (40.3 before K1.f); 13.11–13.74 ms after K1.e static path | — | K1F:83; `perf/workloads/static_paths/README.md:36,40,44` |
| Evaluation only, `W-math`-sized synthetic scene | "about 2.8 ms per frame single-threaded … (L4, 1 shutter step; 10.2 ms at 2 steps)" | — | K1:27; different scene and commit from K1.f |
| Tier 0 CPU strip build (production, PDL replay, hybrid64) | 0.79 ms 1080p (w64), 1.16 ms 4K (w64) | 0.51 ms 1080p (w64), 1.29 ms 4K (w8) | k5:L104–L111, FP:317; 128bf9b; not provisional |
| Tier 0 GPU (sustained) | 0.133 ms 1080p, 0.541 ms 4K | 0.436 ms 1080p, 1.747 ms 4K (pre-timestamp-fix Metal) | same |
| Tier 0 pipelined rate | 1097 fps 1080p, 742 fps 4K | 1753 fps 1080p, 545 fps 4K (w8) / 516 (w64) | same |
| Bound (source's words) | "The L4 is bound by the CPU strip builder" | "the mini by the GPU's store at 4K" | FP:317; k5:L117 "The resolve is bound by storing `Y5`: about twice `S1`'s GPU time" |
| Encode / end to end | none for `W-math` on production | none | gap (FP:317 notes) |
| S1 prototype e2e (render → NV12 → HEVC file) | 133.9 fps 1080p, 50.0 fps 4K (fee1f2d) | 168.0 fps 1080p, 49.6 fps 4K (9fb7892, load ~46) | S1:254,258,225,229; "W-math 4K e2e equals the encoder rate on every machine" (S1:433) |

### `W-illus` (10,057 paths, 199 k verbs, 4,890 gradient draws, 52 layers: 41 drop shadows, 9 blurs, 2 clips; S1:69-77) — never run through production code (FP:315: needs `C2`'s layers and filters)

| Stage | L4 | mini (M2 Pro) | Source |
|---|---|---|---|
| S1 4K hybrid64 strip / GPU / pipelined | 19.1 ms / 11.51 ms (unsustained) / 35.2 fps (fee1f2d, w64); 25.2 ms / 9.35 ms sustained / 25 fps (2f895c6, w8, 28 threads) | 33.0 ms / 48.99 ms / 20.8 fps | S1:266, S1:306, S1:237 |
| K5.b rerun of S1's binaries, 4K hybrid64 | w64: 17.0 / 9.80 / 29.7 fps; w8: 23.8 / 9.20 / 21.6 | w64: 25.1 / 78.3 / 13.1; w8: 30.9 / 49.3 / 20.7 | k5:L119–L128, FP:316 (driver 615) |
| S1 GPU passes, mini 4K | root resolve 8.7 ms; offscreen layers 24.5 ms; filters 16.7 ms | | S1:344-349 |
| Upload | "19 + 7 ms" strips + PCIe upload on the main thread (w64); 7 → 12.7 ms at w8 | | S1:41-42, 51 |
| Bound | "CPU strip build + PCIe upload, both on the pipeline's main thread" | GPU: "resolve 49 ms (layers 24.5, filters 16.7, root 8.7) ahead of CPU strips 30-33 ms" | S1:41-44, 409-433 |
| e2e at 4K | "bounded by the hardware encoder on every machine (NVENC 52–59 fps, VideoToolbox 44–81 fps)" | | S1:45 |
| CPU stand-in (10⁴ static closed paths, no layers), `pld-ir keys` per frame | 17.4 ms (1 step), 169.5 ms (8 steps) after K1.f; 16.43–18.55 ms at 8 steps after K1.e | — | K1F:80-81; `perf/workloads/static_paths/README.md:34,38,42` |

### `W-3d` (pre-baked display list: 22 draws, 993,546 triangles, translucent sheet, 9 Slug labels, 8 shutter steps, up to 17 fragments a sample; S3:61-73) — no evaluator, snapshot or key stage exists in any W-3d measurement

| Configuration | L4 | mini (M2 Pro) | Source |
|---|---|---|---|
| S3 spike best, frame GPU 1080p 1 step / 8 steps / 4K 1 step | `abufpix+cs+nc` 4.18 / 26.73 / 15.24 ms | `tilec` 8.30 / 62.58 / 23.35 ms (provisional) | S3:725, S3:764 |
| S3 composed pipelined (derived barriers, 3 in flight, copy queue, staging pool) | 240.6 / 31.9 / 67.1 fps; "the stack is GPU-bound" (4.15 ms interval vs 4.22 ms GPU) | tile techniques never pipelined | S3:1144-1148, S3:1172 |
| S3 composed + zero-copy NVENC end to end | 223.2 fps 1080p HEVC, 66.6 fps 4K HEVC; "GPU is the bound (98–100% utilised; NVENC 13–18%); CPU 0.5 ms per frame with the pool" | — | S3:1152-1159 |
| Production, latest whole frame (K6.g), GPU ms 1 step / 8 steps, 1080p | `abuf_px_cs` 3.050 / 27.866 | `tile` 7.995 / 68.351; `abuf_px_cs` 14.037 / 115.771 | k6:L734–L739 |
| Production per-pass, L4 1080p 8 steps (K6.d, before K6.f fixes) | Tier 0 1.008, opaque 1.329, build 9.762, resolve 15.185, composite 8.281, frame 35.68 ms | (mini: Tier 0 3.43, build 81.25, resolve 85.22, composite 13.64, frame 186.85) | k6:L503–L514, k6:L196–L206 |
| Production per-pass after fixes (K6.f a2), 1080p 8 steps | opaque 1.24 / build 9.19 / resolve 10.42 / composite 6.41 / frame 28.46 (S3 same block 24.58) | abuf frame 117.83 (S3 110.75); tile frame 70.35 (S3 64.79) | k6:L653–L665, k6:L598–L617 |
| Production 4K 8 steps (K6.f a2) | 99.87 ms (composite 27.80) | — | k6:L653–L665 |
| CPU submit | — | "0.45 ms at 1 step and 3.05 at 8, hidden by the frames in flight" | k6:L212 |
| Bound | "GPU time equals wall time within 1.2%"; composite "23%" (1080p) and "28%" (4K) of the frame at 8 steps, "about 1.0 and 4.4 ms per shutter step" | "GPU time equals wall time throughout: the frame is GPU-bound" | k6:L516–L522, k6:L220 |

### Real 2D scenes through the production daemon (`foundation_seams`, `vertex_form`), 1080p, 240 frames

| Row | mini | L4 | Source |
|---|---|---|---|
| "gpu only" | 0.73–0.74 ms | 1.18–1.32 ms | k9:138–147 (85432cc8) |
| "no cache" (whole render-job cost per frame) | 2.17–2.21 ms | 2.75–3.66 ms | same |
| same at the defaults | gpu only 0.549 / 0.625; no cache 1.918 / 1.833 | gpu only 0.961 / 1.011; no cache 2.012 / 2.02 | k9:202–207 (b17d75fe section) |
| in-process tool, no daemon | no cache 2.07–2.08 | no cache 2.04–2.06 | k9:149–158 |
| Untimed | "About 1.4 ms per frame on the recording thread is outside every part the tool times; … a guess (the fresh 8.3 MB `CpuFrame` per frame) marked as a guess" | | k9:164 |

No encode, readback, frame-rate or package-to-MP4 figure is recorded for these scenes, although K9 built the `encode` job (k9:108–111).

### Encode and hand-off (synthetic or pre-rendered sources; not fed by the real renderer)

| Path | L4 | mini | Source |
|---|---|---|---|
| Zero-copy hardware HEVC, encoder rate (frames) / end to end | 984 / 822 fps 1080p; 482 / 363 fps 4K; CPU 0.52 / 1.48 ms a frame; PCIe 0.06 / 0.14 MB a frame | 199 / 194 fps 1080p; 55.3 / 51.6 fps 4K; CPU 0.86 / 1.13 ms | k7:L137–L172 (L4 driver 615; mini load 16–21) |
| Readback → ffmpeg child → hardware HEVC | 242 fps 1080p, 56 fps 4K; CPU 2.29 + child 3.23 ms (1080p), 9.56 + 13.84 ms (4K); PCIe 7.37 / 29.3 MB | 186 / 50 fps | same |
| Lossless FFV1 | "bound by ffmpeg's FFV1 encode in the child process (15 ms a frame at 1080p on the mini, 22 ms on the L4)" | | k7:L175–L182 |
| S3 pre-rendered, one session, zero-copy NVENC | 900.7 fps 1080p HEVC, 441.0 fps 4K; CPU 0.18 / 0.25 ms | M2 Pro "tops out at about 51 fps for 4K HEVC" | S3:908-913, S3:878-879 |
| Multi-session NVENC aggregate (N=1/2/4), 1080p HEVC | 896.5 / 1,659.1 / 1,620.9 fps (2 engines; "at 4K one session already uses both") | — | S3:933-942 |
| Bound | zero-copy "about 3.5× the readback path's HEVC rate at 1080p and 6.5× at 4K" | "the hardware encoder is the ceiling. It caps at about 55 fps at 4K, whichever path feeds it" | k7:L175–L182 |

## A2. What the sources say bounds each workload

- **2D, L4:** CPU. W-math: "bound by the CPU strip builder" (FP:317). W-illus (prototype): "CPU strip build + PCIe upload, both on the pipeline's main thread" (S1:41-42). Strip build is "75–80% … the per-row sweep; flattening is 1.6 ms and assembly 5 ms" (S1:418-420).
- **2D, Apple:** GPU. W-math 4K: "the GPU's store" (`Y5`, 16 bytes a pixel a step, about 133 MB a step at 4K; FP:219). W-illus: GPU layers and filters (S1:43-44, 424-426).
- **2D real scenes, production daemon, 1080p:** no stated bound; GPU is about a third (mini) to a half (L4) of the no-cache frame and about 1.4 ms of the recording thread is untimed (k9:164).
- **3D (W-3d), every machine:** GPU (S3:1147-1148; k6:L220; k6:L516–L518). Per-step list passes dominate ("85–90% of the excess is in the per-step list passes", k6:L223–L228); on the L4 the composite is next (k6:L521–L522).
- **Encode:** Apple: VideoToolbox (~51–55 fps at 4K). L4: not the encoder on the zero-copy path at preset P1 (363–482 fps 4K). The ffmpeg-fed paths run at 52–59 fps at 4K: S1 at `-preset p4 -tune hq`, and K7's readback path. See A3 item 1.
- **Edit loop:** Python interpreter start and `import palladion`, "41–65% of the mini's loop and 23–48% of the L4's"; "The daemon's build stages total a few milliseconds" (k9:193–197).

## A3. Disagreements that cross sources (quoted, not reconciled)

1. **"Encoder-bound at 4K on every machine"** (S1:45; restated P1:439 and plan `P/2026-12-05-p1-c1-k5-tier0.md:81`, "at 4K the encoder bounds the frame first") vs the L4 zero-copy path at 363 fps end to end at 4K (k7:L137–L155) and 441.0 fps pre-rendered (S3:912). The settings differ:
   - S1 fed ffmpeg's `hevc_nvenc -preset p4 -tune hq` with "the prototype's NV12 frames" (S1:216, 249) and got 52–59 fps at 4K.
   - S3 used the fastest preset (P1): "NVENC presets slower than P1" are listed as not measured (S3:977, 1075).
   - K7's readback path through an ffmpeg child gives 56 fps at 4K (k7:L137–L155).

   So S1's 4K "encoder bound" on the L4 belongs to a slower preset and an ffmpeg-fed path, not to NVENC on the zero-copy path. On Apple, VideoToolbox's ~51–55 fps at 4K agrees across S1, S3 and K7.
2. **W-3d L4 frames in flight:** S3 +52% at 1080p 1 step (S3:642) vs K6.b 24.8 → 27.3 fps at 8 steps ("about 10%", P1:439; k6:L70–L75). The mini shows 5.22 → 5.24 fps (k6:L254).
3. **W-3d L4 production vs S3:** k6:L523 says S3's figures "are not comparable" ("on an earlier boot and driver"). In the same block, S3's 4K 1 step is 28.73 ms (k6:L653–L665) vs 15.24 ms in S3's own findings (S3:725). Production 8 steps: 34.5 ms (K6.b, k6:L66), 35.68 (K6.d), 28.46 (K6.f a2), 27.866 (K6.g), "median 28.365 ms" (FP:71).
4. **W-illus L4 4K pipelined:** 35.2 fps (S1, fee1f2d, driver 580, P1:180) vs 29.7 fps (K5.b rerun, driver 615, FP:316) vs 25 fps (S1 at 8-px tiles, S1:306). In S1 itself, the mask-width table gives the M2 Pro strip time as 29.7 ms (S1:188-196) against the measured table's 33.0 ms (S1:237). S1's verdict attributes "9.35 vs 9.91 ms" to `fee1f2d`, but those are `2f895c6`'s values (S1:29 vs S1:306,308).
5. **Typesetting an unseen equation, L4 p50:** 0.18 ms (S2 spike, conversion and compilation only, `L/…-s2-findings.md:229`, marked provisional) vs 0.52 ms (K3 production C call, `plan k3:11`) vs "0.58 ms on the L4 … compilation is 0.29 ms" (P1:439). On the Mac: S2 0.12 ms (M1 Max), K3 0.14 ms (mini).
6. **Production 2D no-cache frame:** 2.17–3.66 ms (k9:138–147, daemon, 85432cc8) vs 2.04–2.08 ms (k9:149–158, in process) vs 1.833–2.02 ms (k9:202–207).
7. **CPU frame production for 10⁴ static paths at 8 steps:** 169.5 ms after K1.f (K1F:81, FP:175) vs 143.87–148.87 ms as K1.e's "before" (c8a0e13; `static_paths/README.md:34,38,42`). The README does not say whether c8a0e13 contains K1.f.
8. **W-math evaluation:** K1's "about 2.8 ms per frame single-threaded" (K1:27) vs P1:439's "about 3.1 ms a frame" (evaluation + snapshot + keys, pre-K1.f) vs K1.f's 2.92 ms before (whole `pld-ir keys`). The scenes and commits differ.
9. **Dynamic plot t·sin t:** 6.2 ms a frame (K1:27; `P/…-c3-authoring-math-charts.md:58,582`; `P/…-c3-v7-plots.md:62`) vs "5.9 ms a frame … against 4.45 ms uncertified" (`P/phase1-interface-ledger.md:41`).
10. **ExprIR tape (interpreter), production vs S5:** L4 edit 1.63 ms (k8:L192–L201) vs S5's 0.07 ms (S5:99-105); mini frame of 2²⁰ samples 1.196 ms vs S5's 0.739 (k8:L224 attributes this to the fixed kernel carrying "this child's whole operation table").
11. **Tier 0 12-byte record gain:** "estimated L4 about 0.41 ms, mini about 1.3 ms at 4K" (k5:L117) vs "about 25% off the resolve at 4K" (P1:439). These are consistent in size and are listed only because they are stated differently.
12. **Glyph tiling evaluator, 715 glyph nodes:** L4 110.5–129.3 ms (`perf/workloads/glyph_tiling/README.md:58`) vs 95.8 ms (`:132`, load 0.10) vs mini 70.10 ms (`:75`). The glyph tiling at 966 nodes, 1 step: "2.0 and 2.1 to 2.4 ms" (`P/…-c3-v6-math-text.md:46`) vs "the 2.0 to 2.7 ms rows" (`:53`).
13. **K6.h card coverage cost:** P1:273 "+17.9% on the tile variant, +9.0% on the list and +2.4% on Vulkan" vs FP:440 "+17.8% … +8.9%".

## A4. Gaps — what has never been measured

- **No end-to-end profile of a 2D scene from package to encoded file on one commit and one machine.** Every source says so independently. The pieces come from different commits and harnesses:
  - the CPU side on the L4 (K1.f 622d6bc, K1.e c8a0e13/19a331d);
  - Tier 0 from a replayed PDL capture (K5.b 128bf9b/71d4207);
  - encode from K7's synthetic one-pass source (01897e4);
  - the daemon's 1080p per-frame cost for real scenes (K9 85432cc8), which has no stage split, no encode and no frame rate.

  FD16's row "Encode and end-to-end throughput, and CPU time per frame on the hardware and readback paths" (FP:455) and its composed-stack row assigned to K9 (FP:322) have no recorded figure.
- **The CPU side between the snapshot and the GPU is unsplit on production:** display-list build, strip build, upload and command recording for a real scene. About 1.4 ms a frame on the recording thread is untimed (k9:164).
- **W-illus has never run on production code.** Only S1 prototype figures and a CPU-only 10⁴-path stand-in exist.
- **Strip-builder thread scaling** exists only as two points: 8 vs 28 threads on the L4 in S1 (S1:296-308). Production tests identity across 1/8/28 threads but times nothing (k5:L24).
- **No W-3d CPU-side figure on the L4.** The only CPU submit figure is the mini's (k6:L212). No W-3d evaluator, snapshot or key figure exists anywhere, because the workload is a baked capture.
- **Multi-session encode** has been measured only on S3's spike (L4 and PRO 6000). Production has a pass/fail run of three copies only (k7:L84). Apple has never run two sessions at once (S3:977-978).
- **Encoder fed by the real renderer** (render → convert → encode on one GPU timeline) is unmeasured in production. S3's composed W-3d stack is the only renderer + zero-copy encode figure.
- **Pipelined per-pass GPU timing** does not exist: S3's timestamps were broken under frames in flight (S3:1173-1175). The Apple tile pass has never run pipelined or under derived barriers (S3:1119-1124, 1172).
- **No L4 timing on driver 615 for S3**, and the S3-vs-production comparison on the L4 is "not comparable" across boots (k6:L523).
- **Edit-loop gaps:**
  - daemon cold start (spawn → device open → pipelines → first job) is unmeasured; the only pieces are the 50–53 ms build-id hash, the 90 ms client import, the Vulkan first-device +13 ms (K2:268) and a W-3d timed run's ~1.1 s warm-up (k6:L646);
  - the standard passes' pipeline creation is unmeasured, and the Metal tile pipelines are not in `MTL4Archive` ("every process compiles them cold", k6:L685);
  - incremental rebuild time and the Manim CE speed-up baseline (P1:29-32, S1:488-504) have no figures.
- **GPU memory** has been measured for S1's prototype (peak MB per mode), S3's techniques, and production Tier 1 on the mini only (`tile` 231/925 MiB vs `abuf_px_cs` 454/1303 MiB at 1080p/4K, k6:L134). There is no production Tier 0 memory figure beyond the `Y5` size rule, nothing on the L4 for production Tier 1, and no frame-cache peak memory.
- **No production figure on the RTX PRO 6000 or L40S.** C11 is "not-dispatched (blocked-by C1)" (P1:441).
- **The real-scene record items A2 requires have no figures:** 4K60 master and 1080p preview throughput, incremental rebuild, frame-cache peak disk and memory (P1:29-32).

---

# Provenance per source group

## G-S1S5K1K2

Sources (all under `docs/doperpowers/ledgers/`), abbreviated below:
- **S1** = `2026-12-05-p1-s1-findings.md` (Tier-0 2D rasterizer spike; prototype code `spikes/s1/`, NOT production; parent-pin dd4854d)
- **S5** = `2026-12-05-p1-s5-findings.md` (ExprIR evaluators in the edit loop; prototype `spikes/s5/`, NOT production; protocol registered `1334d5a`, 2026-12-06)
- **K1** = `2026-12-05-p1-c1-k1-report.md` (production IR/eval/keys)
- **K1F** = `2026-12-05-p1-c1-k1f-report.md` (production frame-key encoder + snapshot validation; also K1.g/K1.h follow-ups)
- **K2** = `2026-12-05-p1-c1-k2-report.md` (production RHI substrate)

Machines as named in sources: L4 = NVIDIA L4 (Vulkan; S1: 28 threads, driver 580.196.07, clocks not locked); M2 Pro = "the mini" (quiet Mac); M1 Max = the MacBook (heavily shared; sources treat its CPU/pipelined numbers as upper bounds).

Provisional status: S1 states its L4 margins come from build `fee1f2d` (64-px tiles) and that M1 Max numbers are upper bounds (S1:47-60). S5 states the verdict is NOT provisional under P1-D5 (measured on L4 and both Macs), but M1 Max figures were under load 70-390 and core-WebGPU was only via wgpu-on-Metal (S5:15). K2's Metal fail-path cost is marked "provisional: the Mac was loaded" (K2:161). FD16 (foundation plan) treats spike figures as provisional to be retaken with production code (outside my sources; noted only).

All S1 and S5 figures are from spike prototypes, not the production renderer.

## G-S3

Source: `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` (abbreviated `S3:<line>` below; all paths relative to the repo).
Spike code on branch `spike/s3` (`spikes/s3/`), not production code (S3:6). Nothing here was measured on the production engine.

Provenance:
- First round (sections 0–10): parent-pin `dd4854d8` (S3:4). Machines: Apple M1 Max (macOS 27.2, Metal 4), NVIDIA L4 driver 580.196.07 / Vulkan 1.4.312 (S3:49-50). "Everything measured on the Mac alone is marked provisional ... Nothing else is provisional" (S3:22).
- Follow-up "native first", 2026-12-06 (S3:556), parent-pin `54c54687` (S3:560). Machines: L4 (deciding, driver 580), M1 Max (Apple7, "shared and loaded"), M2 Pro `mini` (Apple8, macOS 27.0, "the quieter Mac"), RTX PRO 6000 Blackwell (driver 595.91.07) "once, as a ceiling that judges nothing" (S3:565-567). Protocol: "under each machine's measurement lock, validation off, first repeat discarded, mean [min–max]"; "Every Apple timing is provisional (P1-D5)" (S3:567-568). M1 Max "one-step numbers swing by 30–60%" (S3:1063).
- F6 ceiling run 2026-12-07 01:41–01:56 UTC (S3:1005). F9 composed stack: L4 only, driver 580 (S3:1109-1113). F10: L4 moved to driver 615.71.10 on 2026-12-07; frame hashes changed (S3:1179-1194).

Workload `W-3d` (spike-chosen size; P1-D5 states none, S3:76-78): `w3d.bin`, 32,747,632 bytes, 120 frames at 60 fps, 8 shutter steps/frame, 22 draws, 993,546 triangles, 501,101 vertices, translucent sheet 524,288 tris, 9 Slug labels, 31 glyph records, `Screen` overlay 21 items/step; depth complexity up to 17 fragments/sample, "12.2 peel layers per step on average at 1080p" (S3:61-73). Presets: 1920×1080 ×1 step; 1920×1080 and 3840×2160 ×8 steps (S3:74). `f12` = 12 full-screen translucent quads fixture (S3:91). It is a replayable display list: no scene logic, no evaluator, no Tier-0 strip build in the timed loop (S3:61-63).

## G-K5K8

Sources (all under `docs/doperpowers/ledgers/`):
- `k5` = `2026-12-05-p1-c1-k5-report.md` (Tier 0, 2D strips + GPU resolve)
- `k6` = `2026-12-05-p1-c1-k6-report.md` (Tier 1 3D + frame pipeline/composite)
- `k7` = `2026-12-05-p1-c1-k7-report.md` (media: conversion, sinks, encode)
- `k8` = `2026-12-05-p1-c1-k8-report.md` (expression kernels / pre-pass)

Citations are `k6:L198` = that file, line 198. Machines: "L4" = NVIDIA L4, Vulkan (driver 615.71.10 where stated); "mini" = Apple M2 Pro, Metal; "M1 Max" = the MacBook; "palladion-cpu" = CPU box; "L40S" = NVIDIA L40S. Figures quoted exactly; nothing averaged or reconciled. "Provisional" is noted only where the source says so (or marks rows void/untrustworthy).

Cross-cutting caveat (k6:L90): before `c1/k2-metal-time`, "Metal's RHI timestamps do not bracket work ... Every Metal GPU-time figure in this child's records is kept but marked not trustworthy for this reason. Wall-clock figures (frame rate, CPU time) and the L4's rows stand." This applies to K6.a/K6.b-era Metal GPU ms; K6.d onward used fixed timestamps (k6:L185, L220: "On the mini a pair costs what `K2` measured (1.8–5.6 µs)... GPU time equals wall time throughout").

## G-K9K0K3K4

Sources read: `docs/doperpowers/ledgers/2026-12-05-p1-c1-k9-report.md` (whole),
`…-k0-report.md`, `…-k3-report.md`, `…-k4-report.md` (figure lines and their context), plus
`docs/doperpowers/plans/2026-12-05-p1-c1-k3-typeset-daemon.md` (which the K3 report names as holding
its figures; lines 11, 81, 100). Paths below are short: `k9` = `docs/doperpowers/ledgers/2026-12-05-p1-c1-k9-report.md`, etc.
Machines: "mini" = Mac mini M2 Pro, Metal (k9:138); "L4" = NVIDIA L4, Vulkan; "this Mac" = M1 Max MacBook.
None of these four reports labels a figure "provisional"; none of their figures is an FD16 row restated
as provisional. All K9 figures are production code on trunk.

## G-SPEC

Read at HEAD 22eb45f9 (2026-12-10). Sources: R = `docs/doperpowers/specs/2026-12-05-palladion-design.md`,
P1 = `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`,
FP = `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`, plus `perf/`.
Figures are quoted, not reconciled. "Cites" names the ledger or child the figure comes from (the
full measurement lives there; the other forks cover those ledgers). Machines: L4 = `palladion-l4`
(Vulkan, driver 580 at S1/S3, 615 from K5.b on); mini = M2 Pro 16 GB (Metal 4); M1 Max = the
owner's MacBook (shared, so provisional by P1-D5, P1:87).

Standing provisional rules that colour everything below:
- P1:87 (`P1-D5`): "A measurement taken on the Mac alone is **provisional** until repeated on the L4."
- P1:439 (C11, from K6.b): Metal GPU times taken through the RHI were unreliable ("a composite pass
  reads 0.010–0.032 ms at 1080p and 4K alike, a frame other runs time at 3.6 ms sometimes reads
  0.03 ms") until K2 fixed timestamps; "Mac figures are taken as wall clock meanwhile", and FD16's
  Metal-GPU-time rows are to be retaken or restated as wall clock. FP:205 says Metal timestamps
  "bracket work again" (eighth landing). So any Mac GPU figure from before that fix is suspect.
- P1:439 (from S1): NVIDIA "drops an idle GPU from 2040 to about 600 MHz while it waits on CPU work,
  which inflates sequential GPU times"; GPU times are taken "at a sustained clock (repeated
  submission) or from the GPU-bound pipelined rate".
- P1:87: the RTX PRO 6000 speed-ceiling machine: "`C11` takes its own baseline on the Nebius VM"
  and S3's Jarvislabs numbers "are not compared". No production figure on it exists in these sources.

## G-C3

Scope: `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`, `…-p1-c3-v2-report.md`, `2026-12-08-p1-c3-parity-registration.md`, `p1-c3-coverage/` data; grep sweep of ledgers `s2`, `s4`, `c6-ledger`; every plan under `docs/doperpowers/plans/` except `2026-12-05-p1-c1-foundation.md`. Paths below are relative to the repo root; `P/` = `docs/doperpowers/plans/`, `L/` = `docs/doperpowers/ledgers/`. Repo head when read: a9fb7299 (2026-12-10).

Null results (checked, no frame-cost figures): `L/2026-12-05-p1-c3-coverage.md` (only Manim default run times), `L/2026-12-08-p1-c3-parity-registration.md` (only the parity harness's run bounds: 600 s processor / 900 s clock per scene, `:62`, `:142`), `L/p1-c3-coverage/*` (census/classification data, no timing fields), `P/…-k1-ir-eval.md`, `P/…-k2-gpu-substrate.md`, `P/…-k9-integration.md`, `P/…-c3-v2-engine-paths.md`, `P/…-c3-v3-sdk-kernel.md`, `P/…-c3-v10-parity.md`. The C6 plan/report/ledger hold provider costs and latencies only (outside the frame loop; summarised in §1e).

Machine names as the sources use them: "L4" (= `palladion-l4`, NVIDIA L4, Vulkan), "mini" (Mac mini, Metal), "M1 Max"/"this Mac" (the MacBook, Metal; heavily shared), "build machine"/"CPU build machine" (= `palladion-cpu`).

---

# 1. Stage breakdown per workload and machine

## 1 · G-S1S5K1K2

##### 1a. S1 Tier-0 prototype (hybrid64 sparse strips + GPU resolve)

Definitions (S1:209-217): "CPU strip" = strip build of one frame, all cores; "GPU" = GPU time of all dispatches (resolve + filters + compositor); render fps = pipelined (strips of f+1 overlap GPU of f); encode = encoder alone on prototype's NV12; e2e = render → NV12 → encoder → file. Workloads (S1:69-77): `W-math` = real Manim CE 0.20.1 scene, 2 337 paths, 172 k verbs, 0 layers, 120 frames @60fps; `W-math-synthetic` = 1 403 paths, 2 blurred layers; `W-illus` = 10 057 paths, 199 k verbs, 4 890 gradient draws, 52 layers (41 drop shadows, 9 blurs, 2 clips). 1080p preset s=1, 4K s=2.

No evaluation, snapshot, key or IR stage exists in S1: input is a pre-built PDL display list (S1:64-67).

**M2 Pro, build `9fb7892`, load ~46 from other sessions, mask256 with 4 fragment slots** (S1:219-239). Columns: CPU strip ms med | GPU ms med/max | peak GPU MB | render fps pipelined | e2e fps +HEVC:
- W-math 1080p hybrid64: 0.6 | 0.29 / 0.64 | 18 | 1684.2 | 168.0 (S1:225)
- W-math 1080p analytic: 0.7 | 0.33 / 0.45 | 18 | 1720.8 | 161.7 (S1:224)
- W-math 4K hybrid64: 0.9 | 0.79 / 2.40 | 70 | 919.4 | 49.6 (S1:229)
- W-math 4K mask256: 1.2 | 0.83 / 2.49 | 74 | 657.4 | 47.8 (S1:231)
- W-illus 1080p analytic: 15.6 | 15.96 / 17.34 | 185 | 60.7 | 57.6 (S1:232)
- W-illus 1080p hybrid64: 17.5 | 20.40 / 20.71 | 213 | 46.8 | 52.2 (S1:233)
- W-illus 1080p mask256: 27.3 | 26.50 / 26.85 | 354 | 27.0 | 29.7 (S1:235)
- W-illus 4K analytic: 27.4 | 41.52 / 42.09 | 645 | 23.2 | 22.8 (S1:236)
- W-illus 4K hybrid64: 33.0 | 48.99 / 49.59 | 700 | 20.8 | 20.5 (S1:237)
- W-illus 4K mask64: 33.6 | 48.79 / 49.71 | 713 | 19.9 | 18.9 (S1:238)
- W-illus 4K mask256: 48.3 | 60.33 / 60.87 | 990 | 14.7 | 13.3 (S1:239)
- (mask64 W-math rows S1:226,230; full table S1:222-239.)
- Encode-only hevc_videotoolbox: W-illus 1080p 121.5, 4K 43.9; W-math 1080p 152.4, 4K 47.9 fps (S1:241-246).
- GPU pass breakdown, M2 Pro, W-illus 4K hybrid/mask64 (`--profile`) (S1:344-349): root resolve 8.7 ms; offscreen layers 24.5 ms (simple 13.1 + complex 11.5); filters 16.7 ms (blur 6.4, decimate 3.7, finish 6.6). Without filters 32.5 ms; with exact PDL Gaussian instead of decimated: 260 ms.
- Bound (S1:43-44, 424-426): Apple is GPU-bound — resolve 49 ms (layers 24.5, filters 16.7, root 8.7) ahead of CPU strips 30-33 ms. "On the M2 Pro, the GPU time agrees with the GPU-bound pipelined rate (49 ms vs 1/20.8 fps)" (S1:56-58).

**L4, Vulkan `s1vk`, 28 threads, build `fee1f2d` (64-px wide tiles, earlier sample patterns), NVENC `hevc_nvenc -preset p4 -tune hq`, driver 580.196.07, clocks not locked** (S1:248-276). Same columns:
- W-math 1080p hybrid64: 0.7 | 0.04 / 0.05 | 16 | 1223.0 | 133.9 (S1:254)
- W-math 4K hybrid64: 1.0 | 0.28 / 0.28 | 65 | 845.8 | 50.0 (S1:258)
- W-math 4K mask256: 2.0 | 0.28 / 0.28 | 69 | 307.7 | 49.9 (S1:260)
- W-illus 1080p analytic: 12.1 | 4.45 / 4.52 | 174 | 67.8 | 62.2 (S1:261)
- W-illus 1080p hybrid64: 13.1 | 5.41 / 7.93 | 202 | 54.4 | 51.7 (S1:262)
- W-illus 4K analytic: 17.9 | 8.02 / 10.49 | 591 | 42.7 | 40.0 (S1:265)
- W-illus 4K hybrid64: 19.1 | 11.51 / 14.42 | 647 | 35.2 | 31.9 (S1:266)
- W-illus 4K mask64: 18.8 | 9.79 / 14.69 | 659 | 33.5 | 29.6 (S1:267)
- W-illus 4K mask256: 26.3 | 27.91 / 32.07 | 937 | 15.9 | 14.7 (S1:268)
- W-math-synthetic 1080p hybrid64: 2.7 | 0.26 / 0.26 | 24 | 284.1 | 183.4 (S1:270); 4K hybrid64: 4.5 | 0.63 / 0.64 | 81 | 179.8 | 44.9 (S1:274)
- (full table S1:251-276)
- Encode-only NVENC fps (S1:278-291): W-illus 1080p av1 136.6 / hevc 182.1; 4K av1 77.8 / hevc 55.5. W-math-synthetic 1080p 136.0 / 148.0; 4K 62.6 / 58.6. W-math 1080p 159.2 / 184.1; 4K 84.6 / 52.3.
- Upload: at 64-px tiles W-illus 4K, "19 + 7 ms" strips + PCIe upload on the pipeline's main thread; GPU 9-10 ms at sustained clock (S1:41-42, 411-412). Upload of mask256 vs mask64-class data: "36 vs 13 ms of upload per frame" (S1:29-30).
- Bound (S1:41-42, 411-413): L4 is CPU strip build + PCIe upload bound, both on the pipeline's main thread.

**L4, build `2f895c6` (8-px wide tiles); GPU = sustained clock via `--gpu-repeat 10`; strip and render at 28 / 8 threads** (S1:293-308). Columns: strip ms 28t/8t | upload ms | GPU ms sustained | peak MB | render fps 28t/8t | e2e HEVC fps:
- W-math 1080p hybrid64: 0.8 / 0.9 | 0.06 | 0.05 | 18 | 992 / 1128 | 135 (S1:298)
- W-math 4K hybrid64: 1.4 / 1.4 | 0.22 | 0.30 | 70 | 554 / 510 | 45 (S1:299)
- W-math 4K mask256: 2.4 / 2.7 | 0.44 | 0.32 | 74 | 289 / 278 | 45 (S1:300)
- W-illus 1080p analytic: 14.8 / 31.0 | 2.5 | 3.77 | 185 | 55 / 28 | 52 (S1:301)
- W-illus 1080p hybrid64: 15.7 / 33.8 | 4.8 | 4.68 | 213 | 46 / 25 | 44 (S1:302)
- W-illus 4K analytic: 25.2 / 53.0 | 7.9 | 8.15 | 645 | 28 / 15 | 26 (S1:305)
- W-illus 4K hybrid64: 25.2 / 53.1 | 12.7 | 9.35 | 700 | 25 / 14 | 22 (S1:306)
- W-illus 4K mask256: 31.9 / 71.8 | 36.4 | 9.91 | 990 | 13 / 9 | 12 (S1:308)
- Encode-only at `2f895c6` (NV12 from memory) fps: W-math 1080p HEVC 230 / AV1 191, 4K 59 / 56; W-illus 1080p 187 / 192, 4K 52 / 53 (S1:310-311).

**M1 Max, build `0ea20c3`, load 110-220 — CPU strip and pipelined fps are upper bounds; GPU steadier** (S1:314-334):
- W-math 1080p hybrid64: 0.8 | 0.40 / 0.41 | 18 | 1211.7 | 241.8 (S1:320)
- W-math 4K hybrid64: 1.2 | 1.39 / 1.46 | 70 | 660.1 | 83.4 (S1:324)
- W-illus 1080p hybrid64: 17.3 | 14.16 / 14.43 | 213 | 40.8 | 39.5 (S1:328)
- W-illus 4K hybrid64: 31.4 | 29.53 / 30.10 | 700 | 12.5 | 10.7 (S1:332)
- W-illus 4K mask64: 37.4 | 29.46 / 36.53 | 713 | 16.9 | 18.9 (S1:333)
- Encode-only hevc_videotoolbox: W-illus 1080p 116.3, 4K 64.3; W-math 1080p 182.3, 4K 80.6 (S1:336-341).
- Note: M1 Max e2e for W-math 4K mask64 (69.8) and W-illus 4K mask64 e2e (18.9) exceed its render fps (16.9) in one row — load noise; not reconciled by source (S1:333).

**Summary statements in S1:**
- Throughput reached: "4K60 master: W-math hybrid64 renders at 660–920 fps on every machine, and its e2e is bounded by the encoder. W-illus at 4K renders at 35 fps on the L4 and 20 fps on the M2 Pro. 1080p preview: W-illus at 50–54 fps on the L4 and 44–47 fps on the M2 Pro." (S1:355-357)
- "e2e at 4K: bounded by the hardware encoder on every machine (NVENC 52–59 fps, VideoToolbox 44–81 fps)." (S1:45); "W-math 4K e2e equals the encoder rate on every machine." (S1:433)
- Winner W-illus 4K on L4: "28 ms per frame pipelined (31 ms with NVENC)" (S1:33-34).
- Encoder alone: "HEVC VideoToolbox encodes 44–48 fps alone on the M2 Pro and 64–81 fps on the M1 Max"; "NVENC encodes 52–59 fps (HEVC) and 53–85 fps (AV1) on the L4, depending on build and workload." (S1:429-431)

##### 1b. Production IR/evaluation/keys (K1, K1.f) — CPU-side, before draw
- Evaluation cost: "about 2.8 ms per frame single-threaded on a `W-math`-sized scene (L4, 1 shutter step; 10.2 ms at 2 steps)" (K1:27). Commit: K1.d landing (no hash given for this figure).
- Plots resampled every frame: 6.2 ms for t·sin t on [0, 100], 0.49 ms for tan on [−3, 3] ("mac release", machine not named further) (K1:27).
- Frame key + validation, `pld-ir keys` per frame, release, L4 28 CPUs, under measurement lock, median of 5 runs; frames 0..120 (0..40 for 10⁴ paths at 8 steps) (K1F:58).
  - **Quiet rows "These are the record"** (K1F:73-83). Before = `b876903` (schema v7 without K1.f), After = landing head `f9a25c5`. Load 1.6→4.3. Columns: before ms/frame | after ms/frame | key share before→after | check share before→after:
    - 10⁴ static paths, 1 step: 31.0 | 17.4 | 41.9% (13.0 ms) → 24.1% (4.2 ms) | 16.5% (5.1 ms) → 1.2% (0.21 ms) (K1F:80)
    - 10⁴ static paths, 8 steps: 245.2 | 169.5 | 49.7% (121.8 ms) → 34.2% (58.0 ms) | 2.2% → 0.3% (K1F:81)
    - W-math (2,337 paths), 1 step: 2.92 | 1.86 | 36.2% → 22.7% | 16.2% → 1.3% (K1F:82)
    - W-math (2,337 paths), 8 steps: 40.3 | 22.9 | 51.3% → 26.4% | 9.8% → 1.3% (K1F:83)
  - Loaded rows (load 9.1→3.3; before = `3847863`): 10⁴ paths 1 step 47.5 → 18.7; 8 steps 296.7 → 209.5; W-math 1 step 3.17 → 1.61; 8 steps 41.4 → 20.0 ms/frame (K1F:64-69).
  - These ms/frame figures are the whole `pld-ir keys` per frame (evaluation + snapshot + key + check), with the key and check shares inclusive sampler time (K1F:71).
  - V1's earlier profile (10⁴ static paths, L4): frame key ~40% (BLAKE3 6.8%), validate_snapshot 16% (K1F:7-9); "before" 31.0 ms matches V1's 31.3 ms (K1F:85).
  - What remains at 8 steps is `Realizer::overlay`: "materializes eight canonical encodings of about 3 MB each and holds them at once, and about a third of the remaining encoder time is allocating that memory and taking its page faults" (K1F:87).
  - Producer check after the fix: "about 0.2 ms a frame on 10⁴ paths" (K1F:85).
- Note the K1 evaluation figure (2.8 ms/frame W-math-sized at 1 step, K1:27) and K1.f's whole-`pld-ir keys` W-math figure (2.92 ms before / 1.86 ms after at 1 step, K1F:82) are on different commits and differently synthesized scenes; not reconciled in sources. At 2 steps K1 gives 10.2 ms; K1.f gives 40.3 → 22.9 at 8 steps.

##### 1c. Production RHI frame fixtures (K2)
- `pld-frame-measure --pipelined N`, wall ms per frame, alternated against `d3cea365` (K2:161-167), provisional ("the Mac was loaded"):
  - M1 Max, load 18.5–20.3, `k6-grey-card`, 8 rounds of 400: 1 in flight 1.101 → 1.236 ms median (+0.135 ms, +12%); 3 in flight 0.366 → 0.353 ms (K2:165).
  - M1 Max, load 13.8–19.9, `f12` (1080p), 6 rounds of 100: 3 in flight 19.13 → 19.30 ms; 1 in flight 19.98 → 19.48 ms (K2:166).
  - palladion-l4, load 14–30: k6-grey-card (3 in flight) 0.093–0.109 vs 0.092–0.107 ms; f12 −0.5% (3), +0.0% (1) (K2:167).
- f12 frame GPU time, L4 quiet, 5 alternating runs (old `gpu_submit` interval, pre-cc5b72b1) (K2:320-329): 5038.1 µs (per-image coverage), 5017.6 µs (A), 5041.2 µs (B, one full barrier per layout change); 11 barriers; 23–26 memory deps; 3 layout barriers per shutter step. "B costs about 1.5–2.5 µs per layout barrier"; "grey card +6.1 µs on 40 µs" (K2:329).
- Caveat: `gpu_submit_*` changed interval at cc5b72b1 — the 5038/5017/5041 µs rows are on the old interval and "no `gpu_submit_*` row is compared across the change" (K2:340).
- Content of `f12` and `k6-grey-card` is not described in K2 (K6's fixtures).

## 1 · G-S3

No figure in S3 covers evaluation, snapshot build, frame key, or CPU strip build: the spike replays a baked display list (S3:61-63). S3 covers GPU passes, readback/hand-off, encode and end-to-end of the replay.

##### 1a. W-3d, L4 (driver 580), per-pass GPU time — first round
Correlated resolve and composite, per shutter step (S3:113-118; final):

| L4 | 1080p | 4K |
|---|---|---|
| 3D resolve + unresolved store, per step | 0.21 ms | 1.7–2.0 ms |
| `Screen` composite + accumulation, per step | 0.53 ms | 2.44 ms |
| Final resolve, per frame | 0.32 ms | 1.25 ms |
| Unresolved pixels max | 100,252 (4.8%) | 149,088 (1.8%) |

Transparency phase / whole frame GPU ms, L4, mean [min–max] (S3:400-408; final):

| Preset | Plain peeling | Key pre-pass | A-buf per-sample | A-buf per-pixel | Dual |
|---|---|---|---|---|---|
| 1080p 1 step (36 fr) | 8.39 [6.88–10.53] / 10.76 | 10.84 / 13.22 | 3.29 / 5.64 | 2.44 [2.25–2.62] / 4.78 | 6.40 / 8.77 |
| 1080p 8 steps (12) | 70.98 / 83.28 | 92.36 / 104.86 | 24.84 / 36.63 | 19.23 / 31.08 | 51.79 / 63.61 |
| 4K 1 step (12) | 26.72 / 36.38 | 28.23 / 37.85 | 13.80 / 23.74 | 8.04 / 17.78 | 19.35 / 29.07 |
| 4K 8 steps (3) | 242.59 / 293.83 | 267.00 / 319.61 | 103.60 / 153.18 | 66.03 / 115.08 | 170.26 / 220.21 |
| f12 1080p | 9.60 | 9.34 | 6.20 (8 bands) | 2.66 (2 bands) | 7.58 |
| 1080p 1 step, pool capped 128 MiB | | | 3.18 / 5.52, 2 bands | 2.45 / 4.79, 1 band | |
| 4K 1 step, pool capped 128 MiB | | | 13.34 / 23.10, 32 bands | 9.13 / 18.84, 16 bands | |

End-to-end fps L4 (wall incl. readback, one frame in flight, GPU timing on) (S3:415-416): 1080p 1 step 66.6 peeling / 115.5 per-pixel A-buffer; 1080p 8 steps 9.8 / 21.0; 4K 8 steps 3.0 / 6.1.

Tier-0 2D resolve (S1's kernels, through the RHI) on L4: `W-math` f60 / `F-mask` f2 at 1080p: 0.072 ms and 0.081 ms (S3:158); hybrid-64 captures 0.071 ms [0.070–0.073], 0.080 ms [0.079–0.082] (39 runs, under lock) (S3:602). As `Screen` overlay over W-3d: "the 2D resolve adds 0.22 ms per frame, including the clear of its 25 MB output" (S3:169-170).

F1 (follow-up), L4, W-3d 8 steps 1080p, per-pixel A-buffer, 12 frames (S3:624-626): S1 resolve 0.22 ms/frame; composite reading S1's buffer 5.10 ms/frame = 0.64 ms/step (0.53 with stand-in overlay); 3D resolve 1.84 ms/frame.

##### 1b. W-3d, L4, follow-up transparency candidates (frame GPU ms) (S3:714-729; final for L4)
Key rows (full table S3:716-729), L4 1080p 1 step / 8 steps / 4K 1 step / f12:
- plain peeling 10.97 [9.39–13.20] / 85.30 / 37.15 / 13.74
- `abuf` per-sample 5.65 / 37.01 / 23.67 / 10.19
- `abufpix` 4.82 [4.59–5.04] / 31.66 / 17.82 / 6.65
- `+cs` 4.54 / 29.73 / 16.07 / 6.58
- **`abufpix+cs+nc` (winner) 4.18 [4.00–4.29] / 26.73 [25.52–27.65] / 15.24 [14.86–15.64] / 6.22**
- interlock `+ps+il` 6.71 / 48.05 / 21.50 / 9.48; `+ps+ilu` 6.53 / 46.51 / 21.25 / 9.50
- subgroup sort `+cs+nc+sg` 4.91 / 32.53 / 17.34 / 7.42
Resolve internals: "memory-bound (L2 throughput 72%, 16% of shader-issue slots active), not sort-bound: the sort is 0.26 ms of the 1.40 ms resolve" (S3:741-742). Interlock build 2.67–2.86 ms vs 1.44 with atomics (S3:743). A-buffer atomics "0.5 ms for 3.87 M nodes" (S3:749).

##### 1c. W-3d, L4, pipelined / composed stack (F2, F9)
F2 (each capability alone; L4 final, S3:642-643): steady-state fps 1080p 1 step: per-pixel A-buffer 117.0 → 178.4 with 3 frames in flight (+52%); per-sample 107.4 → 156.9 (+46%); peeling 61.1 → 69.9 (+14%); 8 steps +28–29%; 2 in flight 176.1. Copy-queue readback 178.4 → 189.1 (+6%), +2–4.5% at 8 steps. Derived barriers −1.7 to −2.6% GPU/frame (S3:641). Async compute 0% (S3:644).
F9 composed (L4, median of 3 rounds; pipelined = derived barriers, 3 in flight, copy queue) (S3:1138-1146):

| | 1080p 1 step | 1080p 8 steps | 4K 1 step |
|---|---|---|---|
| First round (`abufpix`, 1 frame, full barriers) | 116.7 | 19.8 | 29.5 |
| `abufpix` pipelined | 192.9 | 26.1 | 54.0 |
| `abufpix+cs+nc`, 1 frame | 127.3 | 22.1 | 32.1 |
| `abufpix+cs+nc` pipelined | 201.0 | 30.4 | 59.9 |
| + staging pool | 240.6 [239.3–243.3] | 31.9 | 67.1 |
Rerun on merged tree (1080p): 119.5, 191.5, 130.2, 205.8, 243.8 (S3:1146). **Bound:** "At 240 fps the frame interval (4.15 ms) equals the frame's GPU time (4.22 ms measured one frame at a time): the stack is GPU-bound" (S3:1147-1148).
CPU bounds found on the way (S3:1161-1168): per-`writeBuffer` staging alloc/free = "30% of process time in a kernel spinlock", capped both techniques at 186 fps; harness 33 MB per-frame output alloc at 4K ≈ "45 ms of page faults", made pipelined 4K read 21 fps. Recording is "0.3–1.5% of a frame" (S3:645).

##### 1d. W-3d, L4, encode and end-to-end (F5b, F9)
Pre-rendered frames, one session, fps (S3:908-913; final):

| | 1080p HEVC | 1080p AV1 | 4K HEVC | 4K AV1 | CPU ms/frame 1080p / 4K |
|---|---|---|---|---|---|
| RGBA readback → NVENC | 789.2 | 845.8 | 161.1 | 161.5 | 0.86 / 4.85 |
| NV12 pass, readback → NVENC | 834.0 | 888.9 | 383.7 | 403.6 | 0.46 / 1.38 |
| NV12 zero-copy → NVENC | 900.7 | 971.0 | 441.0 | 464.5 | 0.18 / 0.25 |
| NV12 → Vulkan Video | 201.5 | 844.7 | 50.6 | 221.2 | 0.29 / 0.79 |
PCIe: zero-copy "0.02–0.05 MB ... per frame instead of 4–41 MB" (S3:916). Vulkan HEVC encoder "4.8 ms per 1080p frame per engine" (S3:928).
End to end, renderer + encode, `abufpix`, 1 step, 1 in flight (S3:918-921): 139.4 / 140.1 fps (HEVC/AV1) 1080p zero-copy vs 93.9 / 90.4 first-round readback+NVENC vs 103.4 renderer alone with its readback; 4K 46.9 / 48.1 vs 29.0 / 25.8 ("the renderer bounds it"). "Render wall 9.7–10.0 ms → 6.9–7.4 ms per frame at 1080p" from removing the final readback.
F9 composed end to end with zero-copy NVENC (S3:1152-1159): F5b config rerun 141.3 / 139.7 / 51.3 (1080p HEVC / AV1 / 4K HEVC); `abufpix+cs+nc` derived 3 in flight 202.1 / 203.0 / 64.8; + pool **223.2 / 224.9 / 66.6**; rerun 142.0, 204.7, 227.0. "The GPU is the bound (98–100% utilised; NVENC 13–18%); CPU 0.5 ms per frame with the pool."

##### 1e. W-3d, Apple (all provisional)
First round, M1 Max Metal 4, transparency / frame GPU ms (S3:420-428): 1080p 1 step: peeling 49.1 / 52.2, key pre-pass 37.1 / 39.9, per-sample A-buf 12.8 / 15.7, per-pixel 38.2 / 41.0, dual 31.4 / 34.1; 1080p 8 steps: 399.3 / 420.6, 320.6, 101.2 / 120.8, 320.0, 246.8; 4K 1 step: 117.7, 79.0, 49.8 / 59.3, 158.5, 99.5; 4K 8 steps: 1,112 / 1,176, 803, 395 / 446, 1,380, 645; f12: peeling 35.8, A-buf 50.9 (per-sample), 191.9 (per-pixel). M1 Max resolve 0.37 ms, composite 0.37 ms per step at 1080p (S3:126). S1 2D resolve 0.2–0.9 ms "noisy" (S3:156); hybrid-64 0.57, 0.71 ms "debug layer on" (S3:600).
Follow-up Metal candidates, frame GPU ms, M2 Pro (n=36 / 12) and M1 Max (S3:754-764):

| | M2 Pro 1080p 1 step | 8 steps | 4K | f12 | M1 Max 1080p 8 steps / f12 |
|---|---|---|---|---|---|
| plain peeling | 86.55 [69.75–112.39] | 648.58 | 221.24 | 66.00 | 390.14 / 37.98 |
| `abuf` per-sample | 15.36 | 120.07 | 53.58 | 38.62 | 123.25 / 52.33 |
| `abufpix` ungated | 42.40 | 330.26 | 190.37 | 292.19 | 390.11 / 190.86 |
| `abufpix+g` | 16.69 | 130.83 | 44.50 | 18.52 | 102.38 / 18.50 |
| `abufpix+cs+nc+g` (portable best) | 14.93 | 116.81 | 43.23 | 15.93 | 90.82 / 15.64 |
| `tile` | 13.63 | 104.94 | 36.02 | 17.94 | 64.16 / 14.85 |
| `tiler` | 9.10 | 67.92 | 25.62 | 13.18 | 43.14 / 12.62 |
| **`tilec`** | **8.30 [7.81–9.54]** | **62.58** | **23.35** | **12.59** | **38.50 / 12.22** |
F4, M2 Pro (S3:810-816): `tile` 4K 8 steps 279.68; without count pass 11.53 / 88.44 / 32.08 / 248.01; `tiler` 4K 8 steps 190.81; `tilec` 4K 8 steps 172.17; first-round per-sample A-buffer 4K 8 steps 407.83. "resolve in the tile is 21% faster at 1080p and 20% at 4K; the composite in the tile adds another 9%" (S3:818-819). Writing stored representation too: 8.34 vs 8.30 ms (S3:826).
Apple encode (F5a), fps, mean of 3, 3 frames in flight (S3:861-870; provisional):

| | M1 Max 1080p | M1 Max 4K | M2 Pro 1080p | M2 Pro 4K |
|---|---|---|---|---|
| Cheap source, readback → encoder | 299.2 | 92.0 | 186.8 | 51.3 |
| zero-copy BGRA | 297.5 | 92.7 | 185.0 | 50.9 |
| zero-copy GPU→`420v` | 299.7 | 93.3 | 189.9 | 51.4 |
| zero-copy 10-bit `x420` | 283.0 | 92.1 | 190.8 | 52.2 |
| W-3d (per-sample A-buf, 1 step) readback | 59.3 | 18.2 | 59.0 | 18.0 |
| W-3d zero-copy BGRA / `420v` | 61.9 / 60.4 | 18.1 / 18.0 | 59.6 / 59.4 | 17.8 / 18.3 |
| Producer alone, readback / BGRA / `420v` | 3,144 / 6,059 / 3,925 | 860 / 3,119 / 1,553 | 3,602 / 6,898 / 4,498 | 861 / 1,982 / 1,362 |
Bound: "the media engine bounds a cheap source and the renderer bounds `W-3d`" (S3:872-873). Readback costs "0.2–1.9 ms more process CPU per frame at 1080p and 1.2–3.4 ms more at 4K"; GPU 420 conversion "0.11 ms of GPU per 1080p frame and 0.29–0.40 ms at 4K", saves "0.3–1.1 ms of CPU", latency −12–20 ms 1080p, −37–71 ms 4K (S3:874-878). "One encode session on the M2 Pro tops out at about 51 fps for 4K HEVC" (S3:878-879).

##### 1f. Ceiling machine RTX PRO 6000 (one run, judges nothing)
Frame GPU ms, `abufpix+cs+nc` 1.23 [1.18–1.26] (1080p) / 7.50 (8 steps) / 4.52 (4K) / 2.21 (f12); peeling 3.28 / 22.31 / 9.40 / 4.59 (S3:716, 725). Pipelined fps 1080p 1 step / 8 steps (S3:989-993): first-round mode 348.2 / 73.6; derived + 3 in flight 689.9 / 111.8; + copy queue 813.6 / 114.0; async compute 683.4 / 112.6; peeling 208.7 → 338.2. End to end (S3:957-960): renderer alone with readback 315.0 (1080p) / 100.2 (4K); first-round readback+NVENC 261.8 / 78.7; NV12 readback+NVENC 445.1 / 167.6; zero-copy+NVENC 505.1 [489.3–520.8] / 206.4. Pre-rendered one session 1,008.1 (1080p HEVC) / 520.1 (4K) zero-copy; CPU "0.10 against 0.51 ms per frame" (S3:963). "with a 1.45 ms frame, what is left is CPU recording and the readback" (S3:998).

## 1 · G-K5K8

##### 1a. W-math (2D, Tier 0 only), replayed through production Tier 0

**k5:L104–L111** — `W-math` replay, 120 frames, hybrid64, flattening 0.05 px, no entity buffer, validation off, copy queue off; commit 128bf9b; under measurement lock, L4 load 1.0–2.5, mini 2.5–3.7. Format: CPU strip ms (median) / GPU ms (sustained) / pipelined fps. Not marked provisional.

| host | res | wide 8 | wide 16 | wide 32 | wide 64 |
|---|---|---|---|---|---|
| L4 | 1080p | 0.97 / 0.128 / 885 | 0.85 / 0.129 / 938 | 0.85 / 0.131 / 1022 | 0.79 / 0.133 / 1097 |
| L4 | 4K | 1.49 / 0.546 / 450 | 1.30 / 0.539 / 607 | 1.24 / 0.541 / 681 | 1.16 / 0.541 / 742 |
| mini | 1080p | 0.66 / 0.412 / 1250 | 0.57 / 0.425 / 1527 | 0.54 / 0.423 / 1678 | 0.51 / 0.436 / 1753 |
| mini | 4K | 1.29 / 1.747 / 545 | 0.95 / 1.710 / 500 | 0.81 / 1.723 / 528 | 0.75 / 1.763 / 516 |

- k5:L113 "the earlier run at 05199f3 agrees within noise." All three modes, both tolerances and entity cost "are in the gate run's figures and the task report" (not reproduced in this file).
- Bound, k5:L117: "The resolve is bound by storing `Y5`: about twice `S1`'s GPU time (4K: L4 0.54 ms against 0.28–0.30; mini 1.73 ms against `s1metal`'s 1.02 rerun today)." (Note: mini 4K Metal GPU ms were taken before the K2 timestamp fix — see the cross-cutting caveat; k5 does not itself flag them.)
- Reading of the table: on the L4 the CPU strip time (0.79–1.49 ms) exceeds GPU (0.13–0.55 ms) at every point → CPU-bound; on the mini at 4K GPU (≈1.7 ms) exceeds strip (0.75–1.29) → GPU-bound. Source says width "is per backend (64 for the CPU-bound L4, 8 for the GPU-bound Apple GPU)" (k5:L128, stated for W-illus).
- No evaluation, snapshot, frame key, upload, readback or encode stage appears in this replay: PDL is imported directly to display lists (k5:L26, L92). The replay is of a captured display list, not a ScenePackage.

Fixture strip build, **k5:L61–L62**: "CPU strip build, L4, 28 threads, wide tiles 64, under the measurement lock (load 0.6–2.6): 1.1–2.9 ms per 1080p frame and 1.7–3.5 ms per 4K frame of these fixtures in every mode." (fixtures F-abut-white, F-abut-color, F-axis, F-coverage.)

Overlay build (CPU, stroke expansion) on a stroke-heavy synthetic scene, **k5:L180**: 600 stroked shapes, 1920×1080, `palladion-cpu` at one-minute load about 32, release build 99dcb064, "Untimed" (no measurement lock), bench uncommitted:
- frame 30 (600 stroke draws, 2,370 verbs): strokes 854 (850–857) µs before / 865 (860–869) µs after; coincidence decision alone 28.2 µs ("about 47 ns a stroke draw"); "the overlay build 1.19 ms".
- frame 75 (hold, 3,600 verbs): strokes 2,260 µs before / 2,277 µs after; decision 13 to 20 µs; "the build 3.0 ms".
- "No timed run on the mini was made: the `C1` design session ruled the interleaved figures sufficient".
- Note k5:L180: "the stroker has no standing workload, since the PDL replay carries strokes already expanded" — so W-math replay figures above exclude stroke expansion.

##### 1b. W-illus (2D, 4K), `S1`'s own spike binaries (FD16 repeat)

**k5:L119–L128** — L4: `s1vk` rebuilt from 5197ba0 outside the repo; mini: `s1metal`; under lock, L4 load 1.5–2.6, mini 4.4–6.9. strip ms / GPU ms / pipelined fps, 4K:

| host | wide | hybrid64 | mask64 | analytic |
|---|---|---|---|---|
| L4 | 64 | 17.0 / 9.80 / 29.7 | 23.8 / 9.88 / 31.4 | 16.0 / 8.09 / 43.5 |
| L4 | 8 | 23.8 / 9.20 / 21.6 | 26.4 / 9.12 / 20.6 | 22.2 / 7.95 / 27.8 |
| mini | 64 | 25.1 / 78.3 / 13.1 | 24.8 / 78.2 / 13.1 | 23.0 / 51.1 / 19.4 |
| mini | 8 | 30.9 / 49.3 / 20.7 | 30.6 / 49.2 / 20.8 | 28.4 / 41.6 / 23.0 |

- These are spike binaries, not production Tier 0. Production W-illus has not been measured in these four reports.
- k5:L128: "hybrid64 costs what mask64 does; width is per backend (64 for the CPU-bound L4, 8 for the GPU-bound Apple GPU). The mini's hybrid64 at 8 px (49.3 ms, 20.7 fps) matches `S1`'s 48.99 ms and 20.8 fps taken at load 46, so `S1`'s mini figures were not load-inflated."
- Observation (not in source): the pipelined rates sit well below max(strip, GPU): e.g. L4 hybrid64 w64 is 29.7 fps (33.7 ms/frame) against 17.0 ms strip and 9.80 ms GPU; the source does not say what fills the rest (upload, serial stages, or a non-overlapped strip build).

##### 1c. W-3d (3D Tier 1 + Tier 0 overlay + composite)

###### K6.b (L4, older barrier rule), **k6:L66–L77**
"Rows taken under the old barrier rule; a rerun after `K2.d` fell inside their spread."

| Workload | Frames in flight | GPU time per frame | Frame rate |
|---|---|---|---|
| W-3d 1080p, 8 steps | 1 | 34.5 ms | 24.8 fps |
| W-3d 1080p, 8 steps | 3 | 36.5 ms | 27.3 fps |
| W-3d 4K, 8 steps | 1 | 126 ms | 7.0 fps |
| W-3d 4K, 8 steps | 3 | 131 ms | 7.7 fps |
| f12 | 1 | 4.98 ms | 184 fps |
| f12 | 3 | 5.20 ms | 189 fps |

- k6:L77 "`S3`'s composed stack reached 21.0 and 6.1 fps on the same `W-3d` configurations." k6:L78 "Derived synchronisation and oracle mode take the same GPU time."
- k6:L87 mini rows owed (load 2.0–45).

###### K6.c tile vs abuf_px_cs on the mini, wall-clock fps, **k6:L112–L122**
Mini, 2026-12-08 04:38Z, slots 3, 3 rounds within 0.5%, load 1.33–2.61, "no row provisional", commit d5151141.

| Workload | abuf_px_cs | tile (K6.c) | tile (K6.b) | ratio |
|---|---|---|---|---|
| W-3d 1080p, 1 step | 42.20 | 74.51 | 40.46 | 1.77× |
| W-3d 1080p, 8 steps | 5.21 | 9.02 | 4.92 | 1.73× |
| W-3d 4K, 1 step | 14.83 | 24.80 | 15.90 | 1.67× |
| W-3d 4K, 8 steps | 1.79 | 2.90 | 1.92 | 1.62× |
| f12 | 39.98 | 48.52 | 38.75 | 1.21× |

- k6:L122 "The Mac rows taken after those changes are void: this Mac's load was 260–280".
- Confirmation at c814bf10, 2026-12-08 08:13–08:15Z, k6:L124–L134: ratios 1.80× (77.9 vs 43.3 fps), 1.76×, 1.70×, 1.64×, 1.26×; "The absolute rates carry that load" (load fell 22→5). "`K6.b`'s replay `tile` rows there are provisional (load 2.9–5.5)".
- Cause and fix (k6:L104): `[noinline]` shading exports made Apple run tile fragment shading per sample instead of per pixel; "An inline 256-iteration probe ran at 17.5–27.9 fps; the same loop behind a non-inlined call ran at 13.8–15.0."

###### K6.d per-pass split, mini, **k6:L196–L212** (block 2026-12-09T15:56–16:14Z, load 1.1–3.0)
W-3d 1080p, 3 frames in flight, entity on, AgX, validation off; GPU ms/frame, median of 3 interleaved rounds, spread ≤1.3%. S3 at 516e22b; "The two sides ran different frames" (k6:L196).

| | frame GPU (wall) | Tier 0 | 3D step | inside the 3D step | composite |
|---|---|---|---|---|---|
| abuf_px_cs, 1 step | 23.14 (23.12) | 0.455 | 21.71 | opaque 0.370, build 10.30, resolve 10.98 | 0.956 |
| S3 abufpix+cs+nc+g, 1 step | 14.81 (16.77) | overlay 0.210 | – | opaque 0.303, build 6.82, resolve 5.77, resolve3d 0.107 | screen 1.040, final 0.376 |
| abuf_px_cs, 8 steps | 186.85 (187.28) | 3.43 | 169.97 | opaque 2.86, build 81.25, resolve 85.22 | 13.64 |
| S3 abufpix+cs+nc+g, 8 steps | 114.60 (119.97) | overlay 1.80 | – | opaque 2.43, build 54.34, resolve 46.06, resolve3d 0.83 | screen 8.30, final 0.40 |
| tile, 1 step | 12.85 (12.83) | 0.455 | 11.39 | tile 11.24, tile_depth 0.157 | 0.972 |
| S3 tiler, 1 step | 8.70 (10.89) | overlay 0.180 | – | tile 6.98 | screen 1.070, final 0.325 |
| tile, 8 steps | 106.17 (106.40) | 3.43 | 88.99 | tile 87.77, tile_depth 1.25 | 13.80 |
| S3 tiler, 8 steps | 67.18 (70.91) | overlay 1.43 | – | tile 56.60 | screen 8.58, final 0.43 |

- View transform AgX over `test:reinhard-w4`: 0.16 ms/frame at 1 step, 0.14 at 8 (k6:L209).
- Entity ids: 0.09 ms in composite, ~0.1 ms wall (k6:L210).
- Pre-pass: 0 (W-3d has no KernelGeometry) (k6:L211).
- **CPU submit: 0.45 ms at 1 step and 3.05 at 8, hidden by the frames in flight** (k6:L212).
- Bound: "GPU time equals wall time throughout: the frame is GPU-bound. One frame in flight takes the same GPU time as three (187.6 against 190.5 ms; `tile` 108.2 against 108.4), so pipelining and clocks are not the excess." (k6:L220)
- Excess reading (k6:L223–L228): abuf 8 steps +72.3 ms (build +26.9, resolve +39.2, composite +4.9, Tier 0 +1.6, opaque +0.4); tile +39.0 ms; "85–90% is in the per-step list passes"; workload "993k triangles"; composite at >1 step "1.70 ms a step against S3's 1.07, from reading and writing the run buffers"; "Tier 0 costs 0.43 ms per overlay step against 0.18–0.22 for S3's stand-in overlay. W-3d's overlay moves, so Y5 has 8 steps."

###### FD16 rows on the mini (same block), **k6:L250–L264** — replay.sh, 60 frames, wall fps, GPU ms median

| Workload | abuf_px_cs | tile |
|---|---|---|
| W-3d 1080p, 8 steps, 1 in flight | 5.22 fps, 187.6 ms | 8.90 fps, 108.2 ms |
| W-3d 1080p, 8 steps, 3 in flight | 5.24 fps, 190.5 ms | 9.20 fps, 108.4 ms |
| W-3d 1080p, 8 steps, oracle mode | 5.12 fps, 190.6 ms | 8.85 fps, 108.4 ms |
| W-3d 4K, 8 steps, 1 in flight | 1.77 fps, 561.8 ms | 2.88 fps, 341.0 ms |
| W-3d 4K, 8 steps, 3 in flight | 1.78 fps, 565.6 ms | 2.93 fps, 340.7 ms |
| W-3d 4K, 8 steps, oracle mode | 1.76 fps, 565.5 ms | 2.87 fps, 341.0 ms |
| W-3d 1080p, 1 step, 3 in flight | 43.25 fps, 23.1 ms | 77.57 fps, 12.9 ms |
| f12, 1 in flight | 39.17 fps, 25.0 ms | 48.97 fps, 19.9 ms |
| f12, 3 in flight | 39.92 fps, 25.0 ms | 50.23 fps, 19.8 ms |

###### K6.d split on the L4, **k6:L503–L524** (code head 8a42959d; 2026-12-10T01:19–01:24Z; load ≤0.8; 1080p 3 rounds, 4K 2 rounds; spreads ≤2.6% / ≤1.0%; `abuf_px_cs`, the only Vulkan variant)

| | frame GPU (wall) | Tier 0 | 3D step | opaque | build | resolve | composite |
|---|---|---|---|---|---|---|---|
| 1080p, 1 step | 3.92 (3.93) | 0.093 | 3.52 | 0.181 | 1.285 | 2.011 | 0.304 |
| 1080p, 8 steps | 35.68 (36.07) | 1.008 | 26.39 | 1.329 | 9.762 | 15.185 | 8.281 |
| 4K, 1 step | 13.53 (13.67) | 0.586 | 11.79 | 0.623 | 3.863 | 7.259 | 1.171 |
| 4K, 8 steps | 127.94 (128.55) | 4.293 | 88.49 | 4.873 | 30.196 | 53.010 | 35.653 |

- View transform share 0.00 ms at 1080p, below spread at 4K; entity 0.06–0.10 ms (1080p), 0.30–0.41 (4K); "GPU time equals wall time within 1.2%" (k6:L516–L518).
- Readings: list passes 70% of the frame at 1080p 8 steps; "Unlike on the mini, the composite is the next item. At 8 steps it is 8.28 ms of 35.68 at 1080p (23%) and 35.65 of 127.94 at 4K (28%), about 1.0 and 4.4 ms per shutter step." (k6:L521–L522)
- **Disagreement:** S3's L4 figures "are not comparable": S3 findings give `abufpix+cs+nc` as 4.18, 26.73 and 15.24 ms (1080p 1 and 8 steps, 4K 1 step) "on an earlier boot and driver" (k6:L523). And K6.f's same-block S3 run (below) gives 4.08 / 24.58 / 28.73 / 90.00 — the 4K 1-step S3 figure is 28.73 in K6.f vs 15.24 in S3's own findings.

###### K6.f after the fixes (landed in #193 = s6, #194 = a2), mini, **k6:L598–L617** (2026-12-10 02:13–02:27Z, `tools/gate hold mac --timed`; base 44d90018)

8 steps, abuf_px_cs: opaque 2.86 → 2.60 → 2.33 (S3 2.41); build 81.13 → 72.26 → 61.47 (S3 52.87); resolve 85.23 → 44.70 → 39.09 (S3 43.65 + 0.87); composite 13.69 → 10.97 → — (S3 8.26 + 0.36); **frame 187.46 → 134.70 → 117.83 (S3 110.75)**.
8 steps, tile: tile 87.76 → 62.97 → 55.05 (S3 54.16); tile depth 1.25 → 0.61 → 0.60; composite 13.84 → 11.20 → —; **frame 106.38 → 78.31 → 70.35 (S3 64.79)**.
1 step: abuf 23.17 → 16.62 → 14.43 (S3 14.59); tile 12.89 → 9.43 → 8.39 (S3 8.60) (k6:L617).

###### K6.f on the L4, **k6:L653–L665** (timed block 2026-12-10 02:24–02:30Z; 3 rounds 1080p, 2 at 4K). opaque / build / resolve / composite / frame, GPU ms:

| | base | s6 (#193) | a2 (#194) | S3 |
|---|---|---|---|---|
| 1080p, 1 step | 0.18 / 1.28 / 1.99 / 0.31 / 3.89 | 0.18 / 1.28 / 1.46 / 0.30 / 3.36 | 0.18 / 1.21 / 1.37 / 0.30 / 3.21 | 0.23 / 0.99 / 1.30 / 0.82 / 4.08 |
| 1080p, 8 steps | 1.32 / 9.67 / 15.06 / 8.28 / 35.53 | 1.25 / 9.82 / 11.10 / 6.40 / 29.80 | 1.24 / 9.19 / 10.42 / 6.41 / 28.46 | 1.52 / 7.24 / 9.90 / 4.63 / 24.58 |
| 4K, 1 step | 0.63 / 3.94 / 7.30 / 1.17 / 13.68 | 0.62 / 4.03 / 5.08 / 1.15 / 11.60 | 0.62 / 3.86 / 4.70 / 1.16 / 11.10 | 1.66 / 5.15 / 13.66 / 3.96 / 28.73 |
| 4K, 8 steps | 4.86 / 29.50 / 52.99 / 35.71 / 127.91 | 4.84 / 29.58 / 36.75 / 27.76 / 103.64 | 4.82 / 28.42 / 34.00 / 27.80 / 99.87 | 4.73 / 25.96 / 32.99 / 21.26 / 90.00 |

k6:L665: "At 1 step the production frame is under `S3` at both sizes. At 8 steps, with a2, it is +3.9 ms (1080p) and +9.9 ms (4K) over `S3`. Most of that is the composite: +1.8 and +6.5 ms."

###### Latest whole-frame W-3d figures (K6.g cost block, 2026-12-10 10:14–10:20Z), **k6:L728–L739**
GPU ms/frame, median [min..max], 3 interleaved rounds; L4 under lock load 0.08–0.27; mini under hold + measure, load 2.1–4.2. "base" = 9884c7e3-line, "fix" = 5d579e77.
- L4 abuf_px_cs 1 step 3.050 → 3.043; 8 steps 27.866 → 27.918.
- mini abuf_px_cs 1 step 14.037 → 14.047; 8 steps 115.771 → 115.808.
- mini tile 1 step 7.995 → 8.033; 8 steps 68.351 → 68.671.
Per-pass 8 steps (k6:L745–L747): L4 abuf frame/build/resolve 28.219/9.057/10.323 → 28.191/9.043/10.270; mini abuf 116.471/61.394/39.284 → 116.350/61.399/39.270; mini tile frame/tile 68.558/55.116 → 68.791/55.372.
K6.h block 1 (2026-12-10 18:05–18:28Z), k6:L796–L809: L4 W-3d 1 step 3.132 (base) → 3.107 (arm); 8 steps 28.555 → 28.583; mini tile 1 step 7.987 → 8.100; 8 steps 68.221 → 69.341; mini list 1 step 14.056 → 14.079; 8 steps 115.935 → 115.184.

Note: no W-3d stage figures for evaluation, snapshot, frame key, CPU upload, readback or encode appear in K6; the replay (`pld-w3d`) drives the frame entry point from a W-3d capture. CPU submit figure only at k6:L212.

##### 1d. Synthetic Tier-1 scenes (`--flat`)
- `layers:N` (N full-frame translucent quads, 1080p, 1 step), k6:L321–L327 and L394–L399:
  - resolve kReg 8: N=4 16.33, 8 21.81, 12 78.78, 16 123.52 ms; tile pass TILE_LOCAL 8: 17.35 / 36.81 / 96.89 / 159.88.
  - with C arm: resolve 14.91 / 20.88 / 63.75 / 95.77; tile 14.16 / 31.88 / 56.54 / 87.98.
- `cards:8` and `layers:8` frame/pass (k6:L748–L753): L4 abuf cards:8 19.915 frame / 5.050 build / 9.880 resolve; mini abuf 59.659 / 18.652 / 32.956; mini tile 53.150 / 45.083 tile; layers:8 L4 12.462, mini abuf 35.083, mini tile 36.477. Cards cost ~16.8 ms of the tile pass on cards:8 (tile pass with mesh layers instead: 28.33 ms) (k6:L755).
- K6.h exact-area card coverage cost (k6:L800–L808): L4 cards:8 20.106 → 20.581 (+2.4%); mini tile cards:8 52.896 → 62.312 (+17.8%); mini list cards:8 59.598 → 64.910 (+8.9%).
- `overlay:200` (Tier 0 pass alone, integer encode → cast), k6:L667–L675: mini 1080p 0.804 → 0.580 (1 step), 6.265 → 4.497 (8 steps); L4 1080p 0.171 → 0.162, 1.601 → 1.534; L4 4K 0.703 → 0.687, 5.121 → 5.060. "On the mini the cast takes 28% off the pass, and 1.7 ms of a 15.7 ms frame at 8 steps."

##### 1e. Encode / hand-off (K7), sink is the work, **k7:L119–L182**
`pld-media-bench`, validation off, under each machine's lock, one warm-up + 3 timed reps (medians). Source is the synthetic hand-off sequence (one compute pass a frame) at 1920×1080 (600 frames) and 3840×2160 (240 frames), 60 fps. Paths: hardware (zero-copy HEVC/MP4), readback-hevc (NV12 readback piped to ffmpeg hw HEVC), readback-ffv1 (lossless), readback (read back and drop).

L4 (driver 615.71.10; depth 16; "shared during the readback runs (load 14–27 on 28 cores), and was quiet during the hardware runs (load 3.5)") k7:L137–L155:

| path | size | in flight | fps e2e | fps frames | CPU ms | child CPU ms | PCIe MB |
|---|---|---|---|---|---|---|---|
| hardware | 1080p | 1 | 822 | 984 | 0.52 | 0.09 | 0.06 |
| hardware | 1080p | 3 | 819 | 984 | 0.57 | 0.09 | 0.06 |
| hardware | 4K | 1 | 363 | 482 | 1.48 | 0.20 | 0.14 |
| hardware | 4K | 3 | 362 | 481 | 1.40 | 0.20 | 0.14 |
| readback-hevc | 1080p | 1 | 242 | 266 | 2.29 | 3.23 | 7.37 |
| readback-hevc | 1080p | 3 | 205 | 219 | 2.41 | 3.32 | 7.47 |
| readback-hevc | 4K | 1 | 56 | 61 | 9.56 | 13.84 | 29.3 |
| readback-hevc | 4K | 3 | 55 | 59 | 9.35 | 13.25 | 30.2 |
| readback-ffv1 | 1080p | 1 | 178 | 184 | 2.46 | 21.7 | 3.72 |
| readback-ffv1 | 1080p | 3 | 225 | 234 | 2.32 | 24.3 | 3.79 |
| readback-ffv1 | 4K | 1 | 49 | 52 | 9.29 | 75.7 | 15.8 |
| readback-ffv1 | 4K | 3 | 64 | 69 | 9.01 | 79.1 | 15.8 |
| readback | 1080p | 1 / 3 | 4402 / 5763 | — | 0.04 | — | 4.0 |
| readback | 4K | 1 / 3 | 1365 / 1519 | — | 0.12–0.14 | — | 14 |

mini (M2 Pro), k7:L157–L172. "The hardware rows are at depth 16 on the final code (load about 16–21 from other work). The other rows are from the run before the review (load 4–10)."

| path | size | in flight | fps e2e | fps frames | CPU ms | child CPU ms | VT service ms |
|---|---|---|---|---|---|---|---|
| hardware | 1080p | 1 | 194 | 199 | 0.86 | 0.19 | 0.54 |
| hardware | 1080p | 3 | 194 | 199 | 0.92 | 0.18 | 0.53 |
| hardware | 4K | 1 | 51.6 | 55.3 | 1.13 | 0.38 | 0.85 |
| hardware | 4K | 3 | 51.5 | 55.3 | 1.33 | 0.44 | 1.00 |
| hardware, depth 8 | 1080p / 4K | 1 | 145 / 46 | 146 / 48 | 0.84 / 1.04 | 0.30 / 0.71 | 0.53 / 0.85 |
| readback-hevc | 1080p | 1 / 3 | 186 / 186 | 198 / 198 | 1.73 / 1.84 | 2.07 / 2.06 | 0.57 |
| readback-hevc | 4K | 1 / 3 | 50 / 50 | 59 / 59 | 3.96 / 3.87 | 5.41 / 5.38 | 1.04 |
| readback-ffv1 | 1080p | 1 / 3 | 428 / 424 | 443 / 439 | 0.65 / 0.68 | 15.1 / 14.9 | — |
| readback-ffv1 | 4K | 1 / 3 | 121 / 126 | 129 / 133 | 2.85 / 3.08 | 53.1 / 53.3 | — |
| readback | 1080p | 1 / 3 | 1610 / 3277 | — | 0.08–0.09 | — | — |
| readback | 4K | 1 / 3 | 492 / 647 | — | 0.10–0.12 | — | — |

Bounds stated (k7:L175–L182):
- L4: "the zero-copy path is the fast one. It runs about 3.5× the readback path's HEVC rate at 1080p and 6.5× at 4K. It costs 0.5 ms (1080p) and 1.4 ms (4K) of CPU a frame, against 5.5 ms and 23 ms for the readback path with ffmpeg. PCIe traffic stays at the machine's background level (0.06–0.14 MB a frame), against the 7–30 MB a frame of moving NV12 both ways."
- mini: "the hardware encoder is the ceiling. It caps at about 55 fps at 4K, whichever path feeds it." zero-copy "1.1 ms a frame against 9.4 ms" CPU; 1080p 194 vs 186 fps.
- Lossless: "bound by ffmpeg's FFV1 encode in the child process (15 ms a frame at 1080p on the mini, 22 ms on the L4). The readback itself reaches 1,600–5,800 fps."
- Note (observation): mini readback-ffv1 (428 fps 1080p) far exceeds L4's (178–225); the L4 readback rows were taken under load 14–27 (k7:L138).

##### 1f. Expression pre-pass (K8) — see §2/§3.

## 1 · G-K9K0K3K4

No `W-math`, `W-illus` or `W-3d` figures appear in these four reports. The only per-frame figures are for
real scenes (`foundation_seams`, the K9 fixture; `vertex_form`, an original 2D scene; `expr_surface` 3D only in the edit-loop table)
through the daemon's render path, at 1080p, and they cover GPU time and the frame cache only.
**No encode time, no readback/hand-off time, no evaluation/snapshot/frame-key split, and no end-to-end
package→MP4 throughput is recorded anywhere in K9**, although K9.c built the `encode` job (k9:108–111).

##### 1a. Cost per frame with and without the frame cache — k9:138–147
Commit 85432cc8; "master-1080p over 240 frames, in ms"; each cell mini (Metal, M2 Pro) · L4 (Vulkan, boot fcbfd1b0). Date not stated (K9.c, twelfth landing at b6f793b6).

| row | gpu only | no cache | cold, writing | warm hit | hit: decode | hit: BLAKE3 | entry encode |
|---|---|---|---|---|---|---|---|
| foundation_seams, zstd 1 | 0.74 · 1.25 | 2.18 · 3.03 | 3.60 · 7.51 | 1.29 · 1.18 | 1.20 · 1.28 | 4.15 · 1.36 | 5.63 · 4.65 |
| foundation_seams, zstd 3 | 0.73 · 1.32 | 2.21 · 3.11 | 3.56 · 6.18 | 1.00 · 1.10 | 0.98 · 1.09 | 4.19 · 1.29 | 6.10 · 4.27 |
| vertex_form, zstd 1 | 0.73 · 1.26 | 2.17 · 3.66 | 3.58 · 7.29 | 1.29 · 1.61 | 1.22 · 1.17 | 4.18 · 1.29 | 5.69 · 3.40 |
| vertex_form, zstd 3 | 0.73 · 1.18 | 2.17 · 2.75 | 3.60 · 6.44 | 1.28 · 1.39 | 1.21 · 1.33 | 4.17 · 1.32 | 6.12 · 5.01 |

"An entry is about 30 KB against 8.3 MB raw." Ruling: no BLAKE3 on a hit, zstd level 3 (k9:147).
Reading: "no cache" (≈2.2 ms mini, 2.75–3.66 ms L4) is the whole render-job cost per frame of a 2D scene
at 1080p minus cache; "gpu only" is 0.73–0.74 ms mini, 1.18–1.32 ms L4. The source does not say what the
gap between them is (CPU snapshot/strip/upload/recording-thread work are not separated).

##### 1b. Writer sweep, `pld-cache-cost` in process, no daemon — k9:149–164
Levels 3, 1, -1, -5; 1, 2, 4, 6, 8 writers; 1080p, 240 frames, ms/frame.
Mini at e78e9808 (hold 20261210-112721-…, under `tools/measure`); L4 at 90e2433d (boot token a987aec8, hold 20261210T080748-a0e3ff).

| host, scene | no cache | warm hit | cold, 1 writer | cold, 2–8 writers |
|---|---|---|---|---|
| mini, foundation_seams | 2.08 | 1.01 | 5.69–6.32 | 3.43–3.71 |
| mini, vertex_form | 2.07 | 1.31 | 5.83–6.52 | 3.55–3.74 |
| L4, foundation_seams | 2.04 | 1.09 | 2.97–5.60 | 2.30–5.64 |
| L4, vertex_form | 2.06 | 1.26 | 4.64–5.79 | 2.92–5.06 |

- Mini: cold write "about +70% per frame beside an encode with two or more writers … about three times the frame with one"; "two writers already bring the push wait to about 0" (k9:160).
- L4: "rows are noisy (push wait is 0 throughout), and no configuration comes reliably within 15% of no-cache" (k9:162).
- **Untimed cost:** "About 1.4 ms per frame on the recording thread is outside every part the tool times; issue #2 records it, with a guess (the fresh 8.3 MB `CpuFrame` per frame) marked as a guess." (k9:164). On a ~2.07 ms frame this is most of the non-GPU time; unexplained.

##### 1c. Cache cost at the defaults — k9:202–207
Level 3, 4 writers, master-1080p, 240 frames, ms/frame, mini · L4. In the "G4 re-measured" section (2026-12-10; that section's commit is b17d75fe — the table itself does not restate it).

| scene | gpu only | no cache | cold, writing | warm hit |
|---|---|---|---|---|
| foundation_seams | 0.549 · 0.961 | 1.918 · 2.012 | 2.588 · 5.072 | 1.003 · 1.093 |
| vertex_form | 0.625 · 1.011 | 1.833 · 2.02 | 2.628 · 4.296 | 1.281 · 1.30 |

**Disagreements among 1a/1b/1c (do not reconcile):** "gpu only" mini 0.73–0.74 (1a, 85432cc8) vs 0.549/0.625 (1c); L4 1.18–1.32 vs 0.961/1.011. "no cache" mini 2.17–2.21 (1a) vs 2.07–2.08 (1b) vs 1.833/1.918 (1c); L4 2.75–3.66 (1a, daemon) vs 2.04–2.06 (1b, in process) vs 2.012/2.02 (1c). Different commits and (1b) in-process vs daemon.

##### 1d. Bound
No K9/K0/K3/K4 text states a bound (CPU/GPU/PCIe/encoder) for any workload. Implicit from 1a–1c: on a 2D 1080p
scene GPU time is roughly a third (mini) to a half (L4) of no-cache per-frame cost, and ~1.4 ms/frame on the recording thread is unaccounted (k9:164).

##### 1e. Reference renderer (CPU, not production) — k4:142
"Speed: a 4K frame of these fixtures renders in 0.04–0.15 s." (`pld-exact`, the exact-area CPU reference port of S1; machine not stated; K4.a fixtures F-abut-*, F-axis, F-coverage.)

## 1 · G-SPEC

##### 1a. `W-math` (2D maths; "W-math (2,337 paths)", perf README; "about 2,400 nodes", P1:439)

CPU side, before the renderer (evaluation, snapshot, frame key) — all L4, release:

| Stage / figure | Value | Source | Commit / date | Provisional? |
|---|---|---|---|---|
| Evaluation + snapshot + keys per frame, W-math-sized (~2,400 nodes), 1 step | "about 3.1 ms a frame" | P1:439 (C11, cites C3 `V1`/`V2`) | before K1.f | advisory |
| Same, K1.f key encoder + validation once, before → after | "W-math 2.92 → 1.86 ms" (1 step) "and 40.3 → 22.9 ms" (8 steps) | FP:175; also P1:273 ("2.92 to 1.86 ms") | K1.f, PR #48, 622d6bc; "Measured quiet on the L4" | no |
| `pld-ir keys` per frame, K1.e static path, before c8a0e13 → after 19a331d, 1 step | run 3: 1.83 → 1.83; run 4: 1.84 → 1.81; run 5: 1.83 → 1.84 ms | `perf/workloads/static_paths/README.md:35,39,43` | loads 6.2→3.3, 6.3→4.9, 1.2→2.1 on 28 CPUs | no |
| Same, 8 steps | run 3: 23.03 → 13.31; run 4: 23.37 → 13.74; run 5: 22.69 → 13.11 ms | `perf/workloads/static_paths/README.md:36,40,44` | same | no |
| Split of W-math 8 steps, run 5 (ms of the frame loop): evaluation / inheritance / overlay step comparison / realize / Pack / keys / check / other | before: 7.2 / — / 5.2 / 2.9 / 2.5 / 3.2 / 0.2 / 1.6; after: 1.0 / 1.9 / 0 / 4.5 / 2.4 / 3.2 / 0.1 / 0 | `perf/workloads/static_paths/README.md:62-63` | run 5 | no |
| Load share of process (package load + evaluator creation) | W-math "3.4% and 1.9%" (after, before) | `perf/workloads/static_paths/README.md:67-70` | run 5 | no |
| Load-time enum/union check | "about 1.8 ms per load of a W-math-sized package" | FP:175 | 0b7d42e, PR #53 | no |

Note: README W-math rows (1.83 ms at 1 step) sit after K1.f (FP:175 "after" 1.86 ms) — consistent;
P1:439's 3.1 ms is the pre-K1.f figure.

Renderer (production Tier 0, hybrid-64, `W-math` capture replayed, job `tier0-replay`, 120 frames,
measurement lock; "CPU strip median, sustained GPU, pipelined rate") — FP:317 (FD16 row, K5.b at
71d4207), repeated verbatim in P1:439:

| Machine | Res | CPU strip build (median) | GPU (sustained) | Pipelined rate | Tile width |
|---|---|---|---|---|---|
| L4 | 1080p | 0.79 ms | 0.133 ms | 1097 fps | 64 px (hybrid-64) |
| L4 | 4K | 1.16 ms | 0.541 ms | 742 fps | 64 px |
| mini | 1080p | 0.51 ms | 0.436 ms | 1753 fps | — |
| mini | 4K | 1.29 ms | 1.747 ms | 545 fps | 8 px |

- Bound (FP:317): "The L4 is bound by the CPU strip builder and the mini by the GPU's store at 4K."
  FP:219: "The resolve's speed is bounded by writing `Y5` out".
- Entity buffer: "adds about 0.15 ms on the L4 at 4K and nothing measurable on the mini" (FP:317).
- Tighter flattening (0.05 px): "raises segments by 23 to 27% and costs at most about 0.1 ms a frame,
  inside run-to-run noise in the pipelined rate" (FP:217, K5.a 3974a20; also P1:439).
- Self-overlap masking rule "masks about 280 tiles a frame at 1080p and 310 at 4K, at no measurable
  CPU cost" (FP:217).
- Not stated: whether the mini's Tier-0 GPU figure was taken before or after the Metal timestamp fix
  (FP:317 says "sustained GPU"; mode not given).
- Encode, end to end for W-math: no figure in these sources. Speedup over Manim CE: baseline is to come
  "from its render logs" (P1:439); not measured.

##### 1b. `W-illus` (heavy illustration, ~10⁴ paths, 50 filtered layers; P1:87)

- S1 (P1:180, status, 2026-12-06): "on the L4 at 4K, `W-illus` renders at 35.2 fps, 2.2× the
  256-sample masks and 18% below the conflating preview." Bound: "The L4 is bound by CPU strip build
  and upload, the Macs by the GPU; end to end at 4K is bound by the hardware encoder. Mac margins are
  provisional (shared machine)." Cites S1 findings.
- P1:439 (C11 inheritance from S1): "at 4K the hardware encoder bounds end-to-end throughput on every
  machine; the L4 is bound by CPU strip build and upload, both on the pipeline's main thread, the Macs
  by GPU layers and filters".
- FD16 S1 rerun (FP:316, at K5.b, driver 615, S1's own binaries): "Hybrid-64 costs about what the
  all-mask mode does, and the best wide-tile width depends on the backend: 64 px on the L4 (29.7
  frames a second pipelined), 8 px on the mini (20.7, against `S1`'s 20.8 at load 46, so `S1`'s mini
  figures were not inflated by load)". FP:315: the mini's S1 figures "were taken at load 46".
  **Disagreement / not reconciled:** S1's L4 4K `W-illus` 35.2 fps (driver 580, P1:180) vs the K5.b
  rerun's 29.7 fps pipelined on the L4 (driver 615, FP:316). FD16 does not say whether the two are
  the same metric; the row only says "`S1`'s margins hold".
- Production code has not rendered W-illus: "`W-illus` needs layers and filters, which are `C2`'s, so
  production code cannot repeat it in this child" (FP:315).
- Stand-in: `perf/workloads/static_paths/static_paths.py`, "10^4 static closed paths of 8 cubics in 100
  groups, one 10 s beat, nothing animated (a stand-in for W-illus)" (`perf/workloads/static_paths/README.md:3-5`).
  CPU side on the L4 (before the renderer):

| Figure | Value | Source |
|---|---|---|
| V1 profile, 10⁴ static paths, 1 step (pre-K1.f) | "31.3 ms a frame": "frame key 40% (canonical encoding by reflection, and BLAKE3), building the snapshot through the FlatBuffers object API 23%, evaluation 19%, snapshot validation 16%" | P1:439 (cites C3 V1) |
| K1.f before → after | "10⁴ static paths 31.0 → 17.4 ms a frame at one shutter step and 245.2 → 169.5 ms at eight" | FP:175; P1:273 |
| V1: "8 steps cost 7.3 times one where evaluation alone would give about 2.3: at 8 steps the key's encoding is 45% and building the snapshot 28%" | — | P1:439 |
| K1.e before → after, 1 step | run 3: 16.57 → 17.07; run 4: 16.43 → 17.61; run 5: 17.03 → 16.98 ms | `perf/workloads/static_paths/README.md:33,37,41` |
| K1.e before → after, 8 steps | run 3: 144.11 → 17.54; run 4: 148.87 → 18.55; run 5: 143.87 → 16.43 ms | `.../README.md:34,38,42` |
| Split, 10⁴ paths, 8 steps, run 5 (eval / inherit / overlay cmp / realize / Pack / keys / check / other) | before 35.3 / — / 64.8 / 30.9 / 2.4 / 3.2 / 0.1 / 7.3; after 4.7 / 0 / 0 / 4.7 / 2.9 / 3.9 / 0.3 / 0 | `.../README.md:60-61` |
| Split, 1 step | before 4.9 / — / 0 / 4.8 / 3.0 / 3.8 / 0.2 / 0.3; after 4.9 / — / 0 / 5.2 / 2.8 / 3.9 / 0.2 / 0 | `.../README.md:64-65` |
| Load share | "12.4% on 10⁴ paths at 8 steps after … 1.3% before" | `.../README.md:67-70` |

  **Disagreement (different commits):** K1.f's "after" at 8 steps is 169.5 ms (FP:175) while the
  README's K1.e "before" (c8a0e13) at 8 steps is 143.87–148.87 ms; the README does not say whether
  c8a0e13 contains K1.f. At 1 step K1.f "after" 17.4 ms matches the README's ~16.4–17.6 ms.
- No strips/GPU/encode figure for the 10⁴-path stand-in in these sources. Tier 0's strip format
  "indexes paints with 16 bits, so a frame holds at most 65,536 visible draws" (P1:293, cites C3 V2).

##### 1c. `W-3d` (Tier 1: translucent parametric surfaces, in-world labels, ~1 M triangles; P1:87, P1:216)

S3 spike (prototype, Jarvislabs L4 and Macs):
- P1:216: "the Vulkan winner under derived barriers, three frames in flight, the copy queue and
  zero-copy NVENC renders `W-3d` at 2.06× the first round's frame rate at 1080p and 2.27× at 4K,
  GPU-bound, frames bit-identical to the one-frame path"; "frames in flight, +52% frame rate on the
  L4"; "Apple's resolve and composite move into tile memory (−28% time, −54% memory at 1080p on the
  M2 Pro)"; "zero-copy encode gives 1.48× end to end on the L4 and saves CPU time and latency on
  Apple. Apple timings are provisional." Bound: "GPU-bound" (composed stack, L4).
- R:105: Vulkan fused compute-resolve A-buffer: "on `W-3d` at 1080p on the L4, 13% less frame GPU time
  than the same lists resolved in the fragment stage and 2.6× less than plain depth peeling"; Metal
  tile fragment lists "about 1.85× faster than the A-buffer and 10× faster than peeling on the M2 Pro
  (provisional until repeated on a quiet Mac)".
- FP:319 (FD16, S3 F2): "derived barriers (−6 to −9% GPU on the M1 Max) and frames in flight (+5 to
  +19%) on Apple" — Mac only, provisional; repeat owed on the mini ("oracle mode against derived, 1
  against 3 in flight"); no repeat figure in FD16.
- P1:143 / R:138: 8× MSAA: "`S3` measured +47–55% 3D GPU time over 4×" (so no 8× preset).

Production Tier 1 (`pld-w3d` replay; L4):
- P1:439 (from K6.b, b3f7a8d, after K2.d): "on `W-3d` rule B makes 6 layout barriers a shutter step,
  5 of them avoidable, about 0.1 ms of a 34 ms frame; on the L4 after `K2.d`, `W-3d` at 8 shutter
  steps renders at 24.8 frames a second at 1080p and 7.0 at 4K against `S3`'s composed stack at 21.0
  and 6.1, and three frames in flight add about 10%."
- FP:71 (#212, 2026-12-10): on the L4's list variant "`W-3d` at 8 steps (median 28.365 ms against the
  fix's largest 28.311)". **Different commit from K6.b's 24.8 fps (≈ the "34 ms frame"); not reconciled.**

Production Tier 1 on the mini (wall clock / per-pass timestamps, 1080p):
- FP:212 (K6.c executor, before last fix wave): tile is "1.62 to 1.77 times `abuf_px_cs` on W-3d
  (1080p and 4K, one and eight shutter steps) and 1.21 times on f12, against 1.64 to 1.72 and 1.21
  for `S3`'s own binaries in the same session". K6.b head: tile "0.96 to 1.07 times `abuf_px_cs`".
- FP:212: "the production frame at eight shutter steps costing 1.5 to 1.6 times `S3`'s in both
  variants (tile 111 ms against 71, `abuf_px_cs` 192 against 117, W-3d at 1080p)".
- FP:212 (K6.d, PR #145, per-pass split, mini, 1080p): "The A-buffer variant takes 23.14 ms a frame at
  one step against `S3`'s 14.81, and 186.85 against 114.60 at eight; the tile variant 12.85 against
  8.70, and 106.17 against 67.18. Between 85 and 90% of the excess is in the list passes that run once
  per step (the build at 1.5 times `S3`'s, the resolve at 1.9, the tile pass at 1.6); the composite
  costs 1.70 ms a step against 1.07 beyond one step, Tier 0 0.43 ms against 0.18 to 0.22, and the
  timestamps themselves at most 0.5%." Same frames: "the gaps at eight steps are 28.8 ms in the build,
  41.6 in the resolve and 33.7 in the tile pass." Attributed: slangc version ("take 6.1 ms off the
  resolve and 10.8 off the tile pass"), the local sort (16 vs 8 fragments), entity and depth outputs
  ("about 9% and 10% of the resolve's gap"). Ruled out: node count, gate order, cut detection,
  register sort at capacity 16. Decision pending "a third block on the mini … and the rows on the L4".
- FP:230 (K6.d): integer half forms on `W-3d` 1080p 8 steps, mini: "about 37 ms of the resolve for the
  read and about 11 ms of the build for the encode"; K6.f replaced them with the device cast (#194).
  No after-figure in these sources.
- Older, loaded M1 Max (P1:439, from K6.b): "16.3 against 14.7 ms at 1080p and one step on a loaded M1
  Max" (tile vs A-buffer) — superseded by K6.c.
- Pass-level costs, L4 (P1:439, K6.b): view transform over Reinhard "+0.044 ms at 1080p and +0.172 ms
  at 4K for AgX, +0.124 and +0.541 ms for ACES 2.1".
- Card features on W-3d: see 2 (cards). K6.g: "Metal's tile variant +0.47% of a `W-3d` frame" (P1:273).
  K6.h with arm: "+1.5 to +1.7% on `W-3d` on Metal's tile variant" (P1:273).
- End to end (frames → encoded file) for W-3d on production: FD16 row FP:322 says "The composed stack
  is `K9`'s" (L4: fixture and `W-3d` end to end, 1 and 3 in flight); no figure in these sources.

##### 1d. Encode / hand-off (K7, `pld-media-bench`, validation off, measurement lock, medians of 3)

| Machine | Res | Path | Rate | CPU per frame | Source |
|---|---|---|---|---|---|
| L4 (driver 615, load 3.5) | 1080p | zero-copy NVENC, frames | 984 fps | 0.5 ms | FP:322 |
| L4 | 4K | zero-copy NVENC, frames | 481 fps | 1.4 ms | FP:322 |
| L4 | 1080p / 4K | end to end | 822 / 363 fps | — | FP:322; P1:378 |
| L4 | — | PCIe | "0.06 MB a frame against 7.4 MB through readback" | — | FP:322 |
| mini (load 16–21) | 4K | either path | "about 55 frames a second whichever path feeds it" (hardware encoder is the ceiling) | zero-copy 1.1–1.3 ms; readback 3.9 ms, "9.4 ms at 4K with the child process counted" | FP:321 |
| mini | 1080p | zero-copy vs readback, end to end | 194 vs 186 | zero-copy 0.9 ms; readback 1.7–1.8 ms | FP:321 |

- P1:378 restates: "zero-copy still costs 1.1 ms of CPU a frame against 9.4 ms through readback. The
  mini's rows were taken at load 16–21 and are provisional". Writes "8-bit 4:2:0 HEVC Main with no
  reordering".
- R:127 / P1:216 (S3): "1.48× end-to-end frame rate against readback on the L4; on Apple it saves CPU
  time and latency, not frame rate".
- Bound: on the mini at 4K the hardware encoder ("4K speed on Apple has to come from VideoToolbox's
  speed settings, not yet tried", P1:378); S1/C11: "at 4K the hardware encoder bounds end-to-end
  throughput on every machine" (P1:439). **Tension, not reconciled:** the L4's K7 zero-copy 4K end to
  end is 363 fps, far above any renderer rate measured at 4K, so "encoder-bound on every machine" holds
  only for the configurations S1 measured.

##### 1e. Real scenes

- `foundation_seams` edit loop (G4): see 3. `foundation_seams`' construction "0.29 to 0.10 s on the
  MacBook" after #222 (P1:314, C3 status).
- Card scenes (L4, K6.h): "eight flat layers with no card rendered 0.9% slower with any of the gate's
  trees (12.47 to 12.58 ms a frame, all of it in the mesh build pass, 4.15 to 4.26 ms)" (FP:440).
  Mini tile variant eight cards, "trunk 52.88 ms" (FP:440). Both at 1080p, 8 steps (per
  `perf/tools/cardtie/timed.sh` header).
- `glyph_tiling` (equation tiled to ~1e4 / ~1e5 glyphs; L4, 1080p, Hybrid64): see 2.
- No real scene (`vertex_form`, `circle_area`, `expr_surface`, `foundation_seams`) has a
  render/encode throughput figure in these sources.

## 1 · G-C3

##### 1a. W-math (Tier 0 2D replay)

| Figure | Machine | Res | Stage | Source | Status / notes |
|---|---|---|---|---|---|
| "the L4 renders 1080p at about 1,100 and 4K at about 750 pipelined frames a second (CPU-bound, strip build 0.8 and 1.2 ms)" | L4 | 1080p / 4K | pipelined Tier 0 replay; CPU strip build | `P/2026-12-05-p1-c1-k5-tier0.md:81` | K5 Outcomes, M2 landed 2026-12-07 (merge 71d4207). Bound stated: **CPU-bound** |
| "the mini about 1,750 and 520 (GPU-bound at 4K)" | mini | 1080p / 4K | pipelined | same `:81` | Bound stated: **GPU-bound at 4K** |
| "The GPU resolve takes about twice `S1`'s time because `Y5` stores 16 bytes a pixel; at 4K the encoder bounds the frame first" | both | 4K | GPU resolve vs S1 spike; end-to-end bound | same `:81` | Bound stated: **encoder at 4K** (for the whole path) |
| "the finer tolerance [0.05 px vs 0.1 px] costs `W-math` 0–5% of strip time" | (not stated) | – | CPU strip build | same `:84` | |
| "Hybrid-64 masks also where one draw's own edges make analytic area wrong … 17–30% of `W-math`'s mask pixels, no measurable CPU cost" | – | – | strip build | same `:85` | |
| empty tiles "at least 97.6% of `W-math`'s tiles" | – | – | – | same `:81` | |
| `W-math` evaluation+snapshot+key per frame "from 2.92 to 1.86 ms at one step and from 40.3 to 22.9 ms at eight" | L4, "under the lock (load 1.6 to 4.3)" | n/a (CPU side) | frame production on CPU before render (snapshot, its check, frame key) — from #40's head to #48's | `P/phase1-interface-ledger.md:116` | trunk 622d6bc (PR #48). Note: 8 steps is ~13.8× (before) / ~12.3× (after) the 1-step figure, i.e. per-step cost is not amortised |
| `W-math` file is 3.8 MB (`~/s1/data/W-math.pdl`) | L4 | – | input size | `P/…-k5-tier0.md:58` | |

Measured on different commits/paths: the 1.86 ms/frame CPU-side figure (#48, 622d6bc) and the K5 pipelined rates (K5.b replay, PDL importer; the replay drives Tier 0 from a PDL capture, not from a package through the evaluator) are **separate measurements and must not be added**.

##### 1b. W-3d (Tier 1 replay; from the K6 plan)

| Figure | Machine | Res / steps | Source | Status |
|---|---|---|---|---|
| "`tile` 1.64–1.80× `abuf_px_cs` on `W-3d` on the mini, 1.26× on `f12`, `S3`'s ratio" | mini | not stated in line | `P/2026-12-05-p1-c1-k6-tier1-frame.md:13` | M3 landed 2026-12-09, merge b651ef48 |
| "At 8 steps the production frame costs 1.5–1.6× `S3`'s in both variants (`K6.c`'s measurement)" | mini | 8 steps | same `:61` | |
| "85–90% of the excess is in the per-step list passes (build 1.5×, resolve 1.9×, tile 1.6× `S3`'s; the same on the same frames)"; compiler slangc 2026.17 "−15% of the resolve's gap, −32% of the tile pass's"; sort capacity "8 against S3's 16; small on W-3d"; "Refusal counting, cut detection, entity and depth together bound 25–52% of each list pass's gap"; "Most of the build's gap is open. The L4's split waits for its window." | mini | – | same `:14` | M4 not closed (2026-12-09); **L4 split not measured** |
| "Its pixel-identical stack took `W-3d` at 1080p and 8 steps on the mini from 187.3 to 138.9 ms (`abuf_px_cs`) and from 106.3 to 83.0 ms (`tile`)" | mini | 1080p, 8 steps | same `:69` | Local arms, "landing none" (2026-12-10); K6.f in progress |
| "a timestamp pair around each short pass slows submission by 30–50% on Metal; whole-frame wall-clock stays the reference" | Metal | – | same `:63` | measurement-method caveat |
| "One allocation counter was `S3`'s largest hidden cost on Apple (2.2× to 3.1× on `f12`): 64 counters keyed by screen tile removed it at about 1.2× pool headroom" | Apple | `f12` fixture | same `:85` | inherited from S3 |

##### 1c. 10⁴ static paths (stand-in workload, `perf/workloads/static_paths/`)

| Figure | Machine | Source | Status |
|---|---|---|---|
| "10⁴ static paths go from 31.0 to 17.4 ms a frame at one shutter step (the key 13.0 to 4.2 ms, the check 5.1 to 0.21 ms) and from 245.2 to 169.5 ms at eight (the key 121.8 to 58.0 ms)" | L4 under the lock, load 1.6 to 4.3 | `P/phase1-interface-ledger.md:116` | trunk 622d6bc (PR #48). Stage split: frame key 4.2 ms, snapshot self-check 0.21 ms, remainder (evaluation + snapshot) ≈ the rest — the source gives only these two parts |
| "an undeclared enum value or union tag is refused at load … in one walk of about 1.7 ms per package load" | (not stated) | same `:116` | trunk 0b7d42e (PR #53) |

##### 1d. Glyph-heavy scenes (C3 V2/V6 tilings, `perf/workloads/glyph_tiling/`)

| Figure | Machine | Source | Status |
|---|---|---|---|
| "about 2.4 µs per node per snapshot and 33 µs per node in `to_wire`; at 10⁵ glyph nodes the snapshot takes 363 ms a frame and Tier 0 refuses the frame (65,536 visible draws)" | L4, release, composed scene | `P/2026-12-05-p1-c3-authoring-math-charts.md:453` | recorded in Phase 1 spec at 0a6cf39 |
| "At 10⁴ glyphs on screen `V2` measured the snapshot at 25.6 ms a frame against 1.3 ms for the whole-node form, the package at 4.2 MB against 0.38 MB and `to_wire` at 240 ms against 30 ms" | (L4 by the row above) | same `:245` | |
| hidden candidate costs what a drawn one does: "966 glyph nodes with one in seven drawing: 2.1 to 2.4 ms a frame at one shutter step, against 2.0 with all drawing; L4 under load, indicative" | L4 under load | same `:234` | **indicative** |
| "on `V2`'s tiling at 966 glyph nodes (L4 under load 8 to 10), 2.0 ms a frame with all drawing and 2.1 to 2.4 ms with one in seven drawing; 8.9 and 6.0 to 6.5 ms at eight shutter steps" | L4, load 8–10 | `P/2026-12-05-p1-c3-v6-math-text.md:46` | Note the 8-step figures: all-drawing 8.9 ms vs one-in-seven 6.0–6.5 ms (hidden cheaper at 8 steps, unlike at 1 step) |
| "against the 2.0 to 2.7 ms rows of the form it replaces" | – | same `:53` | **Disagreement**: `:46` and C3 plan `:234` say 2.0 and 2.1–2.4 ms; `:53` says 2.0–2.7 ms. The rows themselves are in `perf/workloads/glyph_tiling/README.md` (other fork) |
| "`perf/workloads/glyph_tiling/README.md` gains its indicative rows (load 8–10)" | – | `L/2026-12-05-p1-c3-v2-report.md:259` | indicative |
| Size: "the equation above has 14 items. 715 equations give about 1e4 glyphs and 7143 give about 1e5" ; "Tier 0's limit: it refuses a frame with more than 65,536 visible draws, so 1e5 glyphs cannot be on screen at once. `C2` inherits this." | – | `L/…-c3-v2-report.md:229-231` | |
| following-numbers workload (`perf/workloads/following_numbers/`) | – | `P/…-c3-v6-math-text.md:53` | **Not present in `perf/workloads/` at a9fb7299** (only `glyph_tiling`, `read_leaf`, `static_paths`) — the benefit measurement is owed |

##### 1e. Other per-frame evaluator costs (C3 plans)

| Figure | Machine | Source | Status |
|---|---|---|---|
| "A time-varying plotted curve is realized again every frame under its certificate (6.2 ms for `t·sin t` on [0, 100])" | – | `P/…-c3-authoring-math-charts.md:58`; repeated `:582` ("Dynamic plots are slow in long scenes (6.2 ms a frame) — reported to `C11`") | |
| "A plot resampled every frame cost 6.2 ms for `t·sin t` on [0, 100] and 0.49 ms for `tan` on [−3, 3]" | – | `P/…-c3-v7-plots.md:62` (citing K1's report) | |
| "(5.9 ms a frame on t·sin t against 4.45 ms uncertified; a `C11` candidate)" | – | `P/phase1-interface-ledger.md:41` | **Disagreement** with 6.2 ms above (likely different commit/host; neither line states it) |
| "a plot revealed through its parameter range cost 0.5 to 6 ms on every later frame of the scene" (fixed by reuse-by-value of a varying curve's sampling, V1 builds it) | – | `P/…-c3-authoring-math-charts.md:175` | agreed 2026-12-09 |
| "a moving area of 64 vertices costs nothing measurable beside its graph's own re-sampling, and about 0.65 ms a frame at 1,400" | – | `P/…-c3-v7-plots.md:106` | local branch, not landed |
| captured-clip chains: "first frame of a shard that starts at the end of a chain of 50, 200 and 800 captured clips on one node costs 0.30, 1.49 and 11.2 ms, about N^1.4 … lagged group … 0.3, 1.0 and 7.2 ms at 100, 400 and 1,600 members scaling about one shared box, 0.4, 1.5 and 8.5 ms each about its own … `Sequential` of capturing clips … 2.1, 32 and 546 ms (indicative, the host under load; reported to `C11`)" | L4, release | `P/…-c3-authoring-math-charts.md:452` | 546 ms case **indicative** |
| "`V1` measured the first frame of a shard late in a chain of captured clips at 1.5 ms for 200 clips on a node" | – | `P/…-c3-v5-animations.md:120` | consistent with 1.49 ms above |

##### 1f. Encoder / hand-off (interface ledger, citing K7)

| Figure | Machine | Source | Status |
|---|---|---|---|
| "on the hardware path no frame byte reaches the CPU, on the M1 Max, the mini and the L4; the L4's hardware path takes frames at 984 fps at 1080p and 481 fps at 4K, 822 and 363 end to end. The hardware path writes 8-bit 4:2:0 HEVC Main with no reordering" | L4 | `P/phase1-interface-ledger.md:37` | trunk 01897e4 (K7, PR #25/#27). Encoder-only rate vs end-to-end rate. Mac figures not in this line (see K7 report, other fork) |
| "`Y5TooLarge`, about 133 MB a step at 4K" (Tier 0 record buffer per step) | – | same `:38` | memory, see §4 |

##### 1g. Generative cuts and narration (outside the frame loop; materializer)

| Figure | Source | Notes |
|---|---|---|
| Wan 3.0 latency submit→completed "78–151 s for 2–10 s clips at any resolution; 326 s for 30 s. Prime 288–306 s"; submit itself 3–7 s | `L/2026-12-05-p1-s4-findings.md:75` | per job table `:30-54` |
| Images: "19.5 s (flare) and 32.6 s (sunburst) single; 51–128 s under 12 concurrent requests" | same `:99`, `:57` | |
| Speech: "~60 s of speech in 5.5–6.5 s (multilingual_v2), 2.2 s (flash), 13.7 s (v3)" | same `:116` | |
| Production path: Wan 480p 2 s "Wall time submit → delivered 111 s and 112 s" | `L/2026-12-05-p1-c6-ledger.md:105` | 2026-12-07 |
| RIFE v4.6 2× on 150 frames incl. PNG I/O: L4 720p "10.9 / 9.8 / 9.9 s", 1080p "18.6 / 18.7 / 18.7 s"; M1 Max (MoltenVK) 720p "15.2 / 14.4 / 23.8 s", 1080p "57.3 / 55.1 / 65.2 s"; "2–4 s of compute per second of 1080p clip on the L4, run once per asset at conform time and cached" | `L/…-s4-findings.md:241-248` | stated **not provisional** (`:289`, measured on both machines) |
| Blob closure check "costs 4–5 s per GB of blobs a build names (`curve::sha256` at about 188 MB/s on the M1 Max and 242 MB/s on the L4)" | `P/phase1-interface-ledger.md:74` | build-side; candidate in §5 |

---

# 2. Scaling figures

## 2 · G-S1S5K1K2

**Mask width / coverage mode** (M2 Pro W-illus 4K; CPU strip ms / GPU ms / data MB per frame / peak GPU MB; L4 render fps) (S1:188-196): analytic 27.6 / 41.5 / 16 MB / 645 / 42.7; hybrid64 29.7 / 49.0 / 56 MB / 700 / 35.2; mask64 30.2 / 48.8 / 64 MB / 713 / 33.5; hybrid256 45.6 / — / 215 MB; mask256 48.1 / 60.3 / 259 MB / 990 / 15.9.
- Disagreement: this table gives M2 Pro W-illus 4K hybrid64 CPU strip 29.7 ms, GPU 49.0; the measured table gives 33.0 / 48.99 (S1:237); analytic 27.6 vs 27.4; mask256 48.1/60.3 vs 48.3/60.33. Sources not reconciled.
- "On W-math, 64 → 256 costs little, because edge pixels are few." (S1:199-200)
- Correctness costs "18% of 4K W-illus render throughput on the L4 (42.7 → 35.2 fps) and 10% on the M2 Pro" (S1:37-38).
- mask256 vs hybrid64: "2.2× the render throughput (35.2 vs 15.9 fps; 1.4× on the M2 Pro), 31% less peak GPU memory (647 vs 937 MB)"; GPU 9.35 vs 9.91 ms on L4 sustained; cost is CPU strips plus "4× the mask data (36 vs 13 ms of upload per frame)" (S1:27-30).

**Wide-tile width 8 vs 64 px** (S1:48-53, 353-354, 414-417):
- L4 W-illus 4K hybrid64: 24.9 vs 35.2 fps; "8-px tiles add 6 ms of CPU strip time and 7.5× the command data (50 vs 6.7 MB), so the upload grows 7 → 12.7 ms on the main thread"; saves 1.1 ms GPU (9.35 vs 10.44 ms). Ranking at 8 px: analytic 28.3 > hybrid64 24.9 > mask64 23.2 > mask256 13.4 fps.
- Note: S1:51-52 implies 10.44 ms is the 64-px sustained GPU and 9.35 the 8-px one (9.35 matches the `2f895c6` table, S1:306), while the `fee1f2d` table gives W-illus 4K hybrid64 GPU 11.51 / 14.42 (unsustained clock, S1:266). Also the Verdict's "Margins" are said to come from `fee1f2d` (S1:24, 48) yet quote "9.35 vs 9.91 ms" (S1:29), which are the `2f895c6` 8-px sustained values (S1:306, 308). Not reconciled by the source.
- M2 Pro CPU strip W-illus 4K mask64: 30.2 (8 px) vs 24.3 ms (64 px) (S1:353).
- M1 Max W-illus 1080p resolve 17.6 → 12.8 ms with 8-px tiles (S1:354, 414).

**Thread count (strip builder)** (S1:296-308): L4 28t vs 8t strip ms: W-illus 4K hybrid64 25.2 vs 53.1; W-illus 1080p hybrid64 15.7 vs 33.8; W-illus 4K mask256 31.9 vs 71.8; W-math 4K hybrid64 1.4 vs 1.4. Render fps 28t/8t: W-illus 4K hybrid64 25/14. "The 8-thread column is the like-for-like comparison with the M1 Max's 8 performance cores." (S1:311-312). No scaling curve beyond 8 and 28.

**Strip build composition** (S1:418-420): "75–80% of it is the per-row sweep; flattening is 1.6 ms and assembly 5 ms." Analytic mode "barely cheaper (27.6 vs 30.2 ms on the M2 Pro), so the cost is in the strip pipeline, not in the masks."

**Layers:** "W-illus's 52 layers resolve over target rects totalling about 5× the frame area at 4K: layer resolve takes 24.5 ms of 49 ms on the M2 Pro." (S1:424-425)

**Filters:** exact large-σ Gaussian 260 ms at 4K on M2 Pro GPU; 94 ms on 28 L4 CPU cores in the baselines; decimated Gaussian 16.7 ms (S1:427-428).

**CPU baselines (vello_cpu 0.4.0, Blend2D 0.21.3), L4 28 threads, ms/frame median, total (raster)** (S1:381-390): W-illus 1080p k=1 Blend2D 49.3 (14.5), vello 47.0 (14.0) vs hybrid64 GPU path 18.4; k=4 578 (84) / 598 (104). W-illus 4K k=1 123.7 (24.2) / 122.7 (25.5) vs 28.4; k=4 2984 (415) / 3060 (455). W-math 4K k=1 4.8 (1.6) / 6.3 (3.1) vs 1.2; k=4 25.1 (14.6) / 25.3 (14.9). Baselines include float downsample ~3 ms at 4K (S1:405); filter cost at k>1 grows ~k³ (S1:397-398).
- "the prototype's CPU strip stage is slower than these libraries' whole analytic CPU raster: W-illus 4K, 19 ms of strips vs 24–26 ms of raster plus compositing on the L4, and 30 vs 15–19 ms on the M2 Pro." (S1:392-393) [note: on L4 19 < 24-26, so "slower" holds only for M2 Pro as written; source wording kept]

**Shutter steps (production CPU side):** K1 eval 2.8 ms at 1 step → 10.2 ms at 2 steps (K1:27). K1.f: 10⁴ paths 17.4 (1 step) → 169.5 ms (8 steps); W-math 1.86 → 22.9 ms (K1F:80-83).

**Cost per path (production CPU side, derivable from K1F rows, not computed by source):** 10⁴ static paths 17.4 ms/frame vs W-math 2,337 paths 1.86 ms at 1 step (K1F:80,82). Encoded bytes: "about 310 bytes per 2D draw, most of them names" (K1F:92).

**ExprIR evaluation per 2^20 samples** (S5:113-126, steady-state GPU, median over 20 expressions, 32 MiB vertex buffer): direct 0.130 (L4) / 0.140 (M2 Pro safe) / 0.132 (M2 Pro fast) / 0.255 ms (M1 Max); hoist 0.114 / 0.145 / — / 0.241; slang 0.134 / 0.207 / — / 0.255; interp 0.198 (max 1.65) / 0.739 (max 7.4) / 0.725 / 1.24 (max 4.3) ms.
- "Compiled kernels on the L4 are bound by memory bandwidth at about 0.13 ms for every expression." Interpreter grows with tape length: 0.13 ms sin x, 0.70 ms 10-term Fourier, 1.47–1.65 ms epicycle (S5:124).
- Metal fast math: Fourier 0.77 → 0.14 ms, epicycle 0.62 → 0.15 ms on M2 Pro (S5:125).
- Contact sheet: 12 cells × 20 expressions × 4,096 samples ≈ 1M samples ≈ 0.2 ms (L4) to 0.7 ms (M2 Pro) GPU (S5:126).
- Expression size (epicycle, N terms ≈ 12N nodes), GPU per 2^20 samples (S5:132-138; appendix S5:262-268, 348-354, 434-440): L4 direct 0.13 / 0.11 / 0.26 / 0.66 / 2.2 ms at 10/50/200/500/1000 terms; L4 interp 1.6 / 7.0 / 27 / 70 / 140 ms. M2 Pro direct safe/fast 0.61/0.44, 9.3/0.92, 91/15, 369/65, 868/198 ms; interp safe/fast 6.8/5.5, 32/26, 129/103, 325/257, 636/515 ms. "on the M2 Pro with precise math the interpreter overtakes the compiled kernel at about 500 terms" (S5:141). Cause: trace-time unrolling (S5:142).

**Parallel pipeline creation (20 never-seen direct pipelines)** (S5:111, 251-258, 337-344, 423-430): L4 1/2/4/8 threads 191.2 / 93.9 / 52.6 / 29.3 ms (9.6 / 4.7 / 2.6 / 1.5 per pipeline); M2 Pro 396.0 / 213.3 / 122.4 / 83.6 ms; M1 Max 725.1 / 341.2 / 785.1 / 609.6 ms (dominated by other sessions' Metal compiler use).

**Frames in flight (production RHI, K2):** M1 Max k6-grey-card 1 in flight ~1.1–1.24 ms vs 3 in flight ~0.35–0.37 ms; f12 1080p 1 in flight 19.48–19.98 vs 3 in flight 19.13–19.30 ms (K2:165-166). L4 k6-grey-card 3 in flight 0.092–0.109 ms (K2:167).

**Copy queue:** "measured gain (f12 with readback, three frames in flight: −3.3 % at 1080p, −3.2 % at 4K on the L4) is the measurement harness's own copy traffic. W-3d is not measured." No production path submits on `Queue::Copy` today (K2:382).

**Timestamps:** with no timestamps, frame time within noise (L4 f12 +0.8%/−0.1%; M1 Max k6-grey-card ±2.7–5.5%) (K2:256-266). Whole-frame cost with timestamps vs control: L4 f12 +0.1%/+0.1%; mini f12 +0.2%, tm-mean +0.7% (K2:274-281). Per pass, pair around short passes 0.08–0.24 ms: mini 1.8–5.6 µs GPU per timestamp (+3.2 to +8.3%); M1 Max 14–21 µs (+17 to +40%) (K2:285-287). Pass label copy ~7.5 ns/pass on M1 Max (K2:256). Pre-fix Metal: "a 1.7 ms render read 14.6 us" (K2:246).

**Multi-session encoder scaling:** none in these sources.

## 2 · G-S3

**Shutter steps:** L4 per-pixel A-buffer frame 4.78 (1 step) → 31.08 ms (8 steps); peeling 10.76 → 83.28 (S3:402-403). `abufpix+cs+nc` 4.18 → 26.73 (S3:725). Pipelined fps 240.6 → 31.9 (S3:1144). Composite+accum 0.53 ms/step, 3D resolve 0.21 ms/step at 1080p (S3:115-116).
- **Resolution 1080p→4K:** `abufpix+cs+nc` 4.18 → 15.24 ms (S3:725); peeling 10.97 → 37.15; composite 0.53 → 2.44 ms/step; final resolve 0.32 → 1.25 (S3:115-117). M2 Pro `tilec` 8.30 → 23.35 (S3:764).
- **Layers / depth complexity:** f12 (12 layers) vs W-3d in tables above. A-buffer lists longer than 16 fall back to "repeated selection, quadratic in the list length"; walk bounded at 4,096 fragments/sample (S3:462-464). Node counts: f12 26,905,600 nodes on Apple vs 6,735,280 on L4; W-3d f60 7.48 M vs 3.87 M (S3:431-432; Apple ×4 explained at S3:784-790).
- **Banding (128 MiB node pool):** "Banding costs little": 4K capped per-pixel 9.13 ms with 16 bands vs 8.04 uncapped (S3:404, 408, 411-412). M1 Max 4K capped per-sample 71.4 ms with 32 bands vs 49.8 (S3:424, 427).
- **Draw count:** push constants −0.4 ms GPU/frame "only at 100,000 draws on the L4"; array bindings "39–45% less CPU recording per textured draw ... GPU −5% (L4), −20% (M2 Pro) at 100,000 draws" (S3:645-646).
- **Sample count 8× vs 4×:** L4 per-pixel A-buffer +47% GPU (4.78 → 7.01), peeling 2.0× (10.79 → 21.43); texture memory 380 → 680 MiB at 1080p (S3:651, 994-995). PRO 6000 +49% / +55%, 2.0× / 2.1× (S3:994-995).
- **Frames in flight:** see 1c (+52% L4 per-pixel A-buffer; 2 in flight 176.1 ≈ all of it; M1 Max +13–19%, M2 Pro +5–13% provisional, S3:642). PRO 6000 2.0× with frames in flight, 2.3× with copy queue vs L4 1.5×, 1.6× (S3:997-998).
- **Derived barriers:** L4 −1.7 to −2.6%; M1 Max −6 to −9%; M2 Pro −0.8 to −5.7% (S3:641).
- **Half precision:** L4 +0.5–0.7% slower, M2 Pro −1%, M1 Max +1%; 2,122 NaN pixels on L4 (S3:649).
- **Apple overflow counter:** single atomic allocation counter costs f12 2.2× on M2 Pro (16 cores), 3.1× on M1 Max (32 cores); 64 counters keyed by screen tile remove it at "about 1.2× pool headroom" (S3:780-783). Tile K=1 fastest: 8.30 vs 10.30 ms at K=2; f12 12.59 vs 17.55 (S3:775).
- **Multi-session encoder scaling** (zero-copy NVENC, aggregate fps N=1/2/4) (S3:933-939): L4 (2 engines) HEVC 1080p 896.5 / 1,659.1 / 1,620.9; AV1 1080p 965.0 / 1,829.0 / 1,822.0; 4K HEVC/AV1 437.1/462.9, 443.8/476.8, 445.6/474.9 ("at 4K one session already uses both", S3:941-942). PRO 6000 (4 engines) HEVC 1080p 1,003.4 / 1,969.0 / 3,711.2 (N=3 2,911.4; N=8 3,859.8); AV1 1,044.1 / 2,057.2 / 3,934.8; 4K 516.7/522.2, 1,010.5/1,028.4, 1,032.3/1,054.4. Vulkan Video HEVC 1080p one queue/session L4 201.4 / 401.0 / 401.9; PRO 6000 205.3 / 410.0 / 410.2 ("reached two engines' worth ... not investigated", S3:946-947). NVENC vs Vulkan Video HEVC 4.1× (1080p), 4.4× (4K); AV1 1.12–1.15× (S3:927-929).
- Thread-count scaling of a CPU strip builder, per-node/per-path/per-glyph costs: none in S3.

## 2 · G-K5K8

Per shutter step / per 3D step:
- Mini W-3d 1080p abuf: 23.14 ms (1 step) → 186.85 (8 steps); tile 12.85 → 106.17 (k6:L200–L206). Post-fix a2: abuf 14.43 → 117.83; tile 8.39 → 70.35 (k6:L608, L615, L617). Latest (K6.g): mini tile 7.995 / 68.351; mini abuf 14.037 / 115.771; L4 abuf 3.050 / 27.866 (k6:L734–L739).
- L4 4K abuf: 13.53 (1 step) → 127.94 (8 steps) (k6:L513–L514).
- Composite per shutter step: mini "1.70 ms a step against S3's 1.07" (k6:L227); L4 "about 1.0 and 4.4 ms per shutter step" at 1080p/4K (k6:L522).
- Tier 0 per overlay step: "0.43 ms per overlay step against 0.18–0.22 for S3's stand-in overlay" (mini, k6:L228). L4: 0.093 (1 step) / 1.008 (8 steps) at 1080p; 0.586 / 4.293 at 4K (k6:L511–L514).
- k6:L226 the excess "is present at 1 step, so it is a cost per 3D step, not per shutter step."

Per layer / depth complexity:
- `layers:N` tables in §1d (k6:L321–L327, L394–L399): resolve super-linear past 8 layers (kReg 8: 21.81 at 8 → 78.78 at 12).
- W-3d list stats (k6:L331–L338): nodes 3,498,638–3,840,459 (production) per frame at 1080p 1 step; mean covering nodes 2.91–3.05; samples over 8 layers 0.08%–2.96%; max at a sample 9–12. "85–88% of nodes on both sides cover only part of their pixel." W-3d = "993k triangles" (k6:L225).
- Node pool overflow scale (k6:L156): "Metal's buffer limit (20 GB on the M1 Max) let the abuf pool grow past 2^29 nodes ... about 52 layers on one band at 4K."

Per resolution (megapixel): 1080p→4K ratios are in the tables (e.g. W-math L4 GPU 0.128→0.546 ms; mini 0.412→1.747; W-3d L4 1-step 3.92→13.53; mini 8-step abuf 187.6→561.8 ms, tile 108.2→341.0 (k6:L254–L258)). No per-MP figure stated as such.

Per segment / path (Tier 0):
- k5:L114 flattening 0.05 vs 0.1 px: "segments per frame 5118 against 4148 (1080p), 6486 against 5118 (4K); strip time +0–5% (one L4 point at 4K / 64 px +17% in one run, +7% in another); pipelined rate within noise."
- Masks (k5:L115): "282 4×4 tiles a frame at 1080p (against 333 where two draws meet; 29.8% of mask pixels), 310 at 4K (against 751; 17.3%)."
- Off-screen curves (k5:L147): "A curve crossing the frame from far away still emits up to about 8,000 mostly off-screen segments (0.15–2 ms), independent of distance".
- Stroke decision "about 47 ns a stroke draw" (k5:L180).
- Paint index limit 65,536 visible draws/frame (k5:L41).

Per sample (expression pre-pass), k8:L192–L201 — see §3 table; per 2²⁰ samples: L4 kernel 0.085 ms, tape 0.211; mini kernel 0.241, tape 1.196. Output bytes: "28 bytes a sample, or 52 with B, plus 24 bytes a cell" (k8:L56). 200-term epicycle: tape 59.8 ms (L4) / 356 ms (mini); kernel 0.55 / 5.97 ms.

Per glyph / card: cards:8 figures in §1d. K6.h arm-A component costs on mini tile cards:8 (k6:L821): "varyings +1.46 ms, rows +0.30 ms, division and derivatives +1.49 ms; on list `cards:8` the division is +3.12 ms." Glyph map stored "per glyph and step" (k6:L774).

Thread scaling of the strip builder: only "28 threads" (L4) figures (k5:L61); identity across 1, 8, 28 threads is tested (k5:L24) but no timing vs thread count appears in these reports.

Frames in flight:
- W-3d L4 K6.b: 1 → 3 in flight: 24.8 → 27.3 fps (1080p 8 steps), 7.0 → 7.7 (4K), f12 184 → 189 (k6:L70–L75).
- Mini K6.d: 5.22 → 5.24 fps (abuf 1080p 8), 8.90 → 9.20 (tile); 4K 1.77 → 1.78, 2.88 → 2.93; f12 39.17 → 39.92, 48.97 → 50.23 (k6:L254–L262). "pipelining and clocks are not the excess" (k6:L220).
- Encode: L4 hardware 822 vs 819 fps (1080p), readback-ffv1 178 → 225 (1080p), 49 → 64 (4K); readback raw 4402 → 5763 (1080p) (k7:L142–L155). Mini readback raw 1610 → 3277 (1080p), 492 → 647 (4K) (k7:L171–L172).

VideoToolbox depth: depth 8 vs 16 on mini: 1080p 145 vs 194 fps, 4K 46 vs 51.6 (k7:L162–L166, L110–L111): "at 8 it was flushed about every ten frames".

Multi-session encoder scaling: only "Three copies at once, a spinner on every core: pass ×3" on M1 Max and L4 (k7:L84) — correctness, no throughput figure.

Wide-tile width: k5 tables (§1a, §1b) — W-math L4 1080p pipelined 885 (w8) → 1097 (w64); mini 4K 545 (w8) → 516 (w64).

Instrumentation cost: Metal timestamp pair "14–21 µs on Metal, +17–40% on short passes" (M1 Max under load, k6:L187); on the mini "1.8–5.6 µs" and all passes bracketed +0.3% to +0.5% (k6:L215–L220). Entity buffer on L4 Tier 0: "adds 22–30% of the resolve on the L4 (4K 0.54 → 0.70 ms), nothing measurable on the mini" (k5:L116).

## 2 · G-K9K0K3K4

Frame-cache writer count (1b above): 1 writer → 2+ writers is the only thread-scaling figure here; level barely matters (k9:160).
- Cache entry size: ~30 KB per 1080p 2D frame vs 8.3 MB raw (k9:147). Raw 1080p RGBA8 "about 8 MiB" (k9:57).
- K9.a frames in flight: delegate GPU test replayed 16 frames bit-identically "at 1, 2 and 3 frames in flight" (k9:346) — correctness only, no timing.
- Typesetting: per unseen equation p50/p99 (§3). Layout: "Thirty nested auto-width wrapping rows lay out in about 0.37 ms against trunk's 0.14 ms" (k3:608; build time; open item).
- Blob verification at build: "about 4 to 5 s per GB" (k9:78).
- No per-node / per-path / per-glyph / per-shutter-step / per-layer / per-megapixel / strip-thread / multi-session encoder figures in these four reports.

## 2 · G-SPEC

Per node / glyph (CPU evaluation and snapshot; L4 unless noted):
- P1:439 (cites C3 V2): "the evaluator costs about 2.4 µs per node per shutter step at 10⁴ nodes (25.6
  ms a frame against 1.3 ms for the same equations as 716 whole nodes) and 3.4 µs at 10⁵, whether or
  not a node moves". FP:174 repeats ("25.6 ms a frame for 10⁴ nodes on the L4").
- Python emitter: "`to_wire` costs about 33 µs a node (240 ms at 10⁴ nodes, 3.35 s at 10⁵), the
  largest build-side cost" (P1:439).
- `perf/workloads/glyph_tiling/README.md:35-44` (L4, release; "Frame" = snapshot / display list /
  strips / resolve at 1080p Hybrid64, median of 5; Python = `Scene` + `to_wire`). NB: this test calls
  `render::tier0::resolve(sb, pool, o)` (`cpp/eval/tests/glyph_nodes_test.cpp:819`), the CPU mirror, so
  "resolve" here is CPU, not GPU.

| Row (date, commit, load) | Scene | Package | Build | Evaluator | Frame | Python |
|---|---|---|---|---|---|---|
| 2026-12-07, pre-index, 3.3 | 715 whole | 0.38 MB | 19 | 10 | 1.3 / 0.1 / 8.8 / 49 | 2.5 + 30 |
| | 715 glyph | 4.2 MB | 141 | 95 | 25.6 / 1.4 / 8.1 / 47 | 32 + 240 |
| | 7143 whole | 3.7 MB | 161 | 136 | 8.0 / 0.5 / 34 / 42 | 30 + 385 |
| | 7143 glyph | 42 MB | 1797 | 2197 | 363 / 17 / refused | 987 + 3352 |
| 2026-12-07, 878dc05, 8.6 | 715 whole | | 15 | 8.5 | 1.2 / 0.1 / 8.1 / 41 | |
| | 715 glyph | | 135 | 75 | 21.7 / 0.9 / 7.1 / 37 | |
| | 7143 whole | | 161 | 83 | 8.9 / 0.5 / 35 / 42 | |
| | 7143 glyph | | 1627 | 881 | 271 / 16 / refused | |

- K1.e `pld-ir keys` per frame (`glyph_tiling/README.md:116-121`; P1:273): 715 glyph 1 step 11.05 →
  10.58, 8 steps 97.36 → 10.45 ms; 7143 glyph 232.2 → 223.8 and 1827.2 → 213.0; 715 whole 0.54 → 0.54
  and 4.83 → 0.54; 7143 whole 6.85 → 6.50 and 71.66 → 6.85 (load 3.0 → 10.3).
- Glyph choice rows (2026-12-10, L4, `glyph_tiling/README.md:58-61`), e.g. 7143 glyph build 2029.3 →
  1866.0, evaluator 1522.8 → 1366.7, snapshot 237.1 → 220.6 ms; mini ABBA (load 6–7.5, absolute not
  quiet) 715 glyph build 112.75, evaluator 70.10, snapshot 5.50 ms median (`:73-77`).
  **Disagreement:** L4 715-glyph evaluator 110.5–129.3 ms (`:58`) vs 95.8 ms (`:132`, 2026-12-09, load
  0.10) vs mini 70.10 ms (`:75`) — different days, loads, commits.
- Trim rows (2026-12-09, L4, load ≤0.99, `glyph_tiling/README.md:131-138`): 7143 glyph 1 step evaluator
  1204.8 ms, snapshot 170.7 ms; reveal frames at 8 steps 715 glyph "During" 205.7 ms vs 21.1 after
  (`:149`): a moving trim "is evaluated at every step".
- Hidden glyphs (indicative only, load 8–10, `:104-108`): 966 draws constant 2.0 ms (1 step) / 8.9–9.0
  (8 steps); expressions 2.7–2.8 / 11.0–11.4; one in seven (138 draws) 2.1–2.4 / 6.0–6.5. "Emitting no
  draw saves … roughly half the per-node cost at 8 steps".
- Draw ceiling: "Tier 0 refuses a frame with more than 65,536 visible draws" (`glyph_tiling/README.md:46`; P1:293).

Per path: 10⁴ static paths ≈ 17 ms/frame at 1 step after K1.f (see 1b); K1.e makes 8 steps ≈ 1 step
for static content.

Per curve sample (curve reuse, `perf/workloads/static_paths/README.md:105-110`, L4, 2026-12-09, tree
53e4f0da, load 0.98): slot off → on, ms/frame: `sin(6t)` 234 pts 1 step 0.1913 → 0.0043; `sin(60t)`
918 pts 0.7663 → 0.0096; 8 steps 1.5182 → 0.0237 and 6.1372 → 0.0650.

Per chain clip (`static_paths/README.md:80-87`): 20,000-clip chain, 8 steps, 0.078–0.098 ms/frame;
1 step 0.009 ms.

Per shutter step:
- CPU: 10⁴ static paths "8 steps cost 7.3 times one" before K1.e (P1:439); K1.f 31.0/245.2 and
  2.92/40.3 ms (FP:175); after K1.e static content costs the same at 8 as at 1 step (README rows).
  "Limit: a package with a morph gets no static path" at >1 step (`static_paths/README.md:19-23`).
- GPU (W-3d, mini, K6.d, FP:212): composite "1.70 ms a step against 1.07 beyond one step, Tier 0 0.43
  ms against 0.18 to 0.22"; "85 and 90% of the excess is in the list passes that run once per step".
  FP:212: "The composite pass, Tier 0 and the 3D pass each run once per step, and the composite reads
  and writes its three run buffers over the whole frame each time." View transform runs once per run of
  steps sharing an overlay state.
- Layout barriers: "3 per step on `f12`, 2 on the two-step fixtures"; W-3d rule B "6 layout barriers a
  shutter step, 5 of them avoidable" (P1:439).
- Y5 buffer: "16 bytes a pixel a step is about 133 MB a step at 4K" (FP:219).

Per megapixel (1080p → 4K, ~4×): Tier 0 W-math L4 GPU 0.133 → 0.541 ms, CPU strips 0.79 → 1.16 ms;
mini GPU 0.436 → 1.747 ms, strips 0.51 → 1.29 ms (FP:317). W-3d L4 8 steps 24.8 → 7.0 fps (P1:439).
NVENC zero-copy 984 → 481 fps (FP:322). AgX +0.044 → +0.172 ms, ACES +0.124 → +0.541 ms (P1:439).
S3 composed 2.06× → 2.27× (P1:216).

Per layer / card (1080p, 8 steps; FP:440 and P1:273):
- K6.g card plane depth: "a frame without a card costs nothing, and Metal's tile variant +0.47% of a
  `W-3d` frame and +1.08% of a card-heavy one" (P1:273); FP:567: eight cards "-0.56% on the L4 … +1.08%
  (0.575 ms) on its tile variant". #212: tile "-0.61 to +0.09%"; list vertex form "about 0.3%" slower.
- K6.h (FP:440), head then head+arm vs trunk: mini tile W-3d +1.0/+1.3% then +1.4/+1.6%, eight cards
  +11.8% then +17.8%; mini list W-3d −0.3/−0.9% then +0.2/−0.6%, eight cards +2.7% then +8.9%; L4 W-3d
  within spread, eight cards +0.7% then +2.4%. Breakdown on mini tile eight cards (trunk 52.88 ms):
  probe +1.13; exact area +3.64; compensated sum + anchored map +0.98; curve-through-vertex + precise
  +0.48; arm +3.25 (varyings +1.46, exact rows +0.30, division and derivatives +1.49); "+9.48 ms
  (17.9%) in all". List variant arm division "+3.12 of +5.34 ms".
  **Disagreement:** P1:273 gives "+1.5 to +1.7% on `W-3d`", "+17.9% on the tile variant, +9.0% on the
  list and +2.4% on Vulkan"; FP:440 gives +1.4/+1.6%, +17.8% (and +17.9% from the step sum), +8.9%.
- K6.h "no card" pipeline-existence cost on L4: +0.9% (12.47–12.58 ms, mesh build 4.15–4.26 ms),
  cause in the driver unknown; fixed by making card pipelines lazily (FP:440).

Strip-builder thread scaling: **no figure in these sources.** Only P1:439: "CPU reference paths are
checked for determinism across thread counts (an uninitialised accumulator in `S1`'s CPU resolve was
clean at 10 threads and wrong at 28)". The L4 has 28 CPUs (`static_paths/README.md:29`).

Frames in flight: S3 L4 "+52% frame rate" (P1:216); S3 F2 Apple "+5 to +19%" (FP:319, provisional);
K6.b L4 W-3d "three frames in flight add about 10%" (P1:439). Metal timestamp cost "+0.2% and +0.7%
on the mini's two fixtures at three frames in flight" (FP:205). Staging: "one staging buffer per write
erased the transparency gain under frames in flight" (P1:271, S3 F9) → pooled.

Multi-session encoder scaling: only qualitative — "NVENC with concurrent sessions across engines"
(P1:378, cites S3 F5); RTX PRO 6000 has "four NVENC engines" (P1:87). No figure here.

Barriers: K2.d full barrier per layout change "about 1.5–2.5 µs per layout barrier on light frames …
(+3 to +6 µs on `K6.a`'s small fixtures, +10 µs on the tone-mapping mean), and nothing measurable on …
`f12` (+0.47%, inside the spread)"; "`f12`'s frame times fall into two modes, about 4.2 and 5.0 ms,
under every barrier rule, unexplained" (P1:439). Metal timestamps per pass "1.8 to 5.6 µs of GPU time on
the mini" (FP:205).

Large Gaussian: "the exact large-σ Gaussian costs about 260 ms per 4K frame" (R:102).

## 2 · G-C3

| Quantity | Figure | Machine | Source |
|---|---|---|---|
| per node per shutter step (evaluation/snapshot) | "about 2.4 µs per node per shutter step whether or not a node moves" | L4 release | `P/…-c3-authoring-math-charts.md:480`, `:453`; `P/…-c3-v1-engine-values.md:41`; `P/…-c3-v6-math-text.md:43`; `P/…-c3-v7-plots.md:53` |
| per node, `to_wire` (build serialisation) | "33 µs per node in `to_wire`" | L4 release | `P/…-c3-authoring-math-charts.md:453` |
| glyph node vs whole-equation node at 10⁴ glyphs | snapshot 25.6 vs 1.3 ms/frame; package 4.2 vs 0.38 MB; `to_wire` 240 vs 30 ms | L4 | same `:245` |
| 10⁵ glyph nodes | snapshot 363 ms/frame; Tier 0 refuses (>65,536 visible draws) | L4 | same `:453` |
| per shutter step (1 → 8 steps) | static paths 17.4 → 169.5 ms; key 4.2 → 58.0 ms; `W-math` 1.86 → 22.9 ms (after #48) | L4 | `P/phase1-interface-ledger.md:116` |
| per shutter step, glyph tiling 966 nodes | 2.0 → 8.9 ms (all drawing); 2.1–2.4 → 6.0–6.5 ms (one in seven) | L4 load 8–10 | `P/…-c3-v6-math-text.md:46` |
| per shutter step, W-3d | production frame 1.5–1.6× `S3`'s at 8 steps | mini | `P/…-k6-tier1-frame.md:61` |
| per captured clip | 50/200/800 clips → 0.30/1.49/11.2 ms (~N^1.4); Sequential 2.1/32/546 ms (quadratic) | L4 | `P/…-c3-authoring-math-charts.md:452` |
| per label in layout rewrite | "0.18 / 0.64 / 6.5 ms for 25 / 100 / 400 labels (time growing as about N^1.3), against 0.39 / 4.0 to 7.0 / 81 to 102 ms for one call per text … (about N^2); measured on a loaded build machine, where the whole build is noisy at 7 / 29 / 87 ms against 6 / 19 / 49 ms for the same labels with no re-set" | build machine, loaded | `P/2026-12-05-p1-c3-v8-layout.md:77` |
| avoidance placement | "the 50-label, 200-obstacle build went from 113.5 to 28.9 ms" | – | `P/…-c3-v8-layout.md:19` (PR #158) |
| per placement call | "every placement call costs 50 to 125 µs, by `V7`'s profile" | – | `P/…-c3-authoring-math-charts.md:33` |
| per curve segments (morph alignment, build) | "Two contours of 100,000 segments align in 0.16 s on the L4, from 9.3 s"; "0.14 to 0.19 s, against 9.3 s" (release, one run each) | L4 | `L/2026-12-05-p1-c3-v2-report.md:124`, `:139` (M3, 2026-12-07) |
| morph bake ancestor cache | "costs build memory of instants × depth" | – | `L/…-c3-v2-report.md:430` |
| per layout barrier (RHI) | "about 1.5–2.5 µs per layout barrier on light frames and nothing beyond the run spread on `K6.a`'s heaviest frame" | L4 | `P/phase1-interface-ledger.md:35` |
| frames in flight / copy queue | "on the L4 with three frames in flight about 3% of frame time (1080p 5,633 → 5,446 µs, 4K 24,684 → 23,901 µs, wall clock, runs not overlapping), nothing measurable with one frame in flight, and Metal has no copy queue" | L4 | `P/phase1-interface-ledger.md:35` (the gain is "the harness's own copy traffic, since no production path submits on it yet") |
| Metal objects off main thread | "55,282 missing-pool reports in a 2,500-frame test before, none after; about 9 ns a call" | Mac | `P/phase1-interface-ledger.md:35` |
| strip builder thread count | determinism across 1, 8 and 28 threads tested; no timing scaling given in these files | – | `P/…-k5-tier0.md:19`, `:69` |
| multi-session encoder scaling | none in these files | – | – |
| plot sampling with view clip | "cut a pole plot at 1,000× zoom from 16,832–48,803 points to 2,710–4,452 and from 10–31 ms to 1.7–5.6 ms, and plain `sin` at that zoom from 21,273 points to 6,146" | (controller's probe) | `P/…-c3-v7-plots.md:84` |
| SVG import per node count | Commons "544 / 12,665" nodes median/max → "4.3 / 54 / 180 ms" median/p90/max; overall "0.05 ms median, 0.33 ms p90 over all 880 files, worst 180 ms for a 12,665-node illustration (one Mac run)" | Mac | `L/2026-12-05-p1-s2-findings.md:274`, `:290` |

---

# 3. Edit-loop latency

## 3 · G-S1S5K1K2

**ExprIR edit → drawable pipeline → first result read back** (S5:95-111; median over 20 expressions, warm = 5 never-seen edits each, cold = 3 fresh processes; GPU device already open):
| path | L4 cold | L4 warm | M2 Pro cold | M2 Pro warm | M1 Max cold | M1 Max warm |
|---|---|---|---|---|---|---|
| slang | 258 ms | 34.2 | 156 | 32.7 | 213 | 44.5 |
| direct | 13.1 | 9.9 | 59.0 | 19.0 | 105 | 27.2 |
| interp | 0.6 | 0.07 | 2.3 | 0.23 | 19.5 (min 4.0) | 0.56 |
| hoist (structural) | — | 10.0 | — | 19.2 | — | 27.0 |
| hoist-constedit | — | 0.15 | — | 0.46 | — | 0.37 |
(S5:99-105)
- Breakdown, Vulkan warm: emission 0.01 ms; `vkCreateShaderModule` 0.01 ms; "`vkCreateComputePipelines` is 9-10 ms whatever the source"; first dispatch ~0.2 ms; Slang front end adds 23 ms (S5:108; appendix S5:189-195: slang front end 23.4, pipeline 10.2; direct pipeline 9.1, first dispatch 0.22; interp first dispatch 0.07).
- Metal warm: library compile 7–12 ms, pipeline creation 10–15 ms; Slang adds 11–14 ms; MTL4Compiler ≈ legacy (19.0 vs 19.9 ms M2 Pro) (S5:109; appendix S5:274-281).
- Cold: Slang global session 198 ms L4 (198.3 [189.6–216.6]), 73 ms M2 Pro (73.1), 97.0 ms M1 Max; Metal's first compile in process: direct 19 → 59 ms (S5:110, 197, 283, 369).
- NVIDIA disk shader cache disabled for measurement; with it on, repeated pipeline 0.4 ms instead of ~30 ms (S5:41).
- Large expressions (epicycle): L4 slang/direct/interp edit at 1,000 terms 2.0 s / 1.0 s / 6.5 ms; M2 Pro 11.1 s / 12.2 s / 8.2 ms (S5:138). "stays below 20 ms even for a 1,000-term expression that takes direct emission 1.0 s (L4) to 12 s (M2 Pro) to compile" (S5:9).
- WGSL on wgpu-over-Metal (M1 Max): pipeline creation median 26 ms per expression for compiled paths, 1 ms interpreter; interpreter's one pipeline built once in 53 ms (S5:150).

**Build-side (Python emitter) costs** (K1:29-31): synthetic W-math-sized scene (2,337 glyph-like paths of 73 verbs, 47 groups, ExprIR opacity on every 10th path; wire 8.8 MB), L4 under lock, load 1.84, median of 9: scene construction 62 ms, `to_wire()` 128 ms, `pld-ir build` 76 ms. "a C accelerator is not needed for `K1`".

**Package load:** enum/union validation walk ~1.8 ms per load of W-math-sized package (9.7 MB) on L4; previously 1.7 ms + 1.1 ms as two passes (K1F:131).

**Daemon / device cold start (pieces only):** Vulkan driver pin — "First-device cost +13 ms on the L4" (K2:268). Metal watchdog/feedback bounds (10 s, 20 s) are failure-path, not latency (K2:147-148). No daemon cold-start or typesetting figure in these sources.

## 3 · G-S3

None measured in S3. Only adjacent facts: MSL compiled at run time through `MTL4Compiler` (offline `metal` tool absent) (S3:228); "pipeline caching and asynchronous creation; precompiled Metal libraries" listed as C1 work, not exercised (S3:263-264); first frame after a band overflow "pays the retries" (S3:413). F10: "frame keys taken on 580 do not carry over" across a driver change (S3:1194).

## 3 · G-K5K8

Expression pre-pass, **k8:L180–L201** (`pld-expr-bench` under `~/locks/measure`, validation off, copy queue off, after K2.c, kernels created on workers; medians over E01–E20). Edit latency = "wall time from a graph never seen to its first dispatch read back", fresh nonce, warm pre-pass reused, 64×64 grid.

| | L4 (Vulkan, driver 615.71) | mini (M2 Pro, Metal) |
|---|---|---|
| tape frame, frame path / with derivatives | 0.211 / 0.236 ms | 1.196 / 1.217 ms |
| kernel frame, frame path / with derivatives | 0.085 / 0.217 ms | 0.241 / 0.377 ms |
| fix-up + flags on surfaces (index stream included) | 0.10–0.12 ms | 0.17 ms |
| tape edit | 1.63 ms | 0.22 ms |
| kernel edit (creation on the workers) | 10.4 ms | 18.0 ms |
| 200-term epicycle: tape / kernel frame | 59.8 / 0.55 ms | 356 / 5.97 ms |
| 200-term epicycle: tape / kernel edit | 2.5 / 16.0 ms | 3.5 / 17.8 ms |
| load average at start (1, 5, 15 min) | 7.1, 2.8, 3.2 | 7.2, 10.9, 11.9 |

- S5 comparison (k8:L206–L213): interpreter frame L4 0.198 / M2 Pro 0.739 ms; direct kernel 0.114–0.130 / 0.140–0.145 ms; interpreter edit 0.07 / 0.23 ms; direct edit 9.9 / 19.0 ms.
- k8:L221 "Tape edit on the L4 (1.63 ms) is almost all the creation of the new surface's five buffers and its group (`record_ms` 1.53)."
- **Disagreement:** tape edit L4 1.63 ms (production) vs S5's 0.07 ms; tape frame mini 1.196 ms vs S5 0.739 (k8:L224: fixed kernel "carries this child's whole operation table, loops and C-exact special cases").
- Interpreter history on L4: "3.7 ms when it zeroed its registers; 0.23 ms after that was removed; 0.21 ms now" (k8:L228–L231); "19× slower than S5's" (k8:L282).
- k8:L57–L60: a constant-only edit "compiles nothing"; a split/merge of a hash-consed subtree with operations "is still structural".

Pipeline creation / shader compile in the frame path:
- Light-count forms lazy creation: "the warm-up of a timed run did not grow from s4 to s5 (minimum 1.16 → 1.09 s, `abuf_px_cs`)" (k6:L646) — i.e. warm-up of a timed W-3d run is ~1.1 s on the mini.
- k6:L685: "The tile pass's pipelines are not looked up in the `MTL4Archive` (`compilerTaskOptions` is nil), so every process compiles them cold, now one per light form used."
- k6:L825: card pipelines now created at the first card frame ("a scene whose cards come after its first 3D frame now compiles in two frames, not one"); no ms figure. Card build pipeline's mere existence costs +0.10 ms (+2.5%) in the L4 list build pass (bisection: 12.470/4.148 vs 12.577/4.256 frame/build ms).
- k6:L49: view transforms are OpenColorIO GPU code compiled in at build: "replacing the config takes a rebuild."
- HalfEncode exhaustive check: 1.5 s (Tier 1) and 1.25 s (Tier 0) on the mini (k6:L681) — a test, not an edit-loop cost.

No daemon cold-start, typesetting or Python-emitter figures in these four reports.

## 3 · G-K9K0K3K4

##### 3a. Edit loop, warm, 1920x1080, medians of 7, seconds, mini · L4 — k9:166–175 (commit 85432cc8 per k9:198)
| scene | builder | lint | sheet (12 cells) | cells rendered | total |
|---|---|---|---|---|---|
| foundation_seams | 0.075 · 0.052 | 0.015 · 0.019 | 0.055 · 0.085 | 0 · 0 | 0.50 · 0.40 |
| vertex_form | 0.052 · 0.060 | 0.020 · 0.029 | 0.065 · 0.096 | 0 · 0 | 0.57 · 0.51 |
| expr_surface | 0.073 · 0.047 | 0.002 · 0.002 | 0.072 · 0.123 | 0 · 0 | 0.44 · 0.37 |
| expr_surface, ExprIR edit | 0.073 · 0.048 | 0.002 · 0.002 | 0.137 · 0.321 | 12 · 12 | 0.50 · 0.57 |

"Protocol is about 1 ms and the build stages total under 9 ms. The rest of each total is process start and Python import." (k9:175)

##### 3b. G4's edit loop re-measured, 2026-12-10, at b17d75fe — k9:177–200
1920x1080, medians of 7, s, mini · L4. Mini under `tools/gate hold mac --timed`/`tools/measure`, load 2.26–3.33; L4 load 0.00 → 2.70.
| scene, edit | cells rendered | import | lint | sheet | total |
|---|---|---|---|---|---|
| foundation_seams, the plotted curve's expression | 7 · 7 | 0.315 · 0.166 | 0.014 · 0.020 | 0.082 · 0.108 | 0.797 · 0.716 |
| vertex_form, the parabola's corners | 12 · 12 | 0.319 · 0.167 | 0.020 · 0.029 | 0.089 · 0.136 | 0.652 · 0.524 |
| expr_surface, the surface's ExprIR | 12 · 12 | 0.314 · 0.167 | 0.002 · 0.002 | 0.103 · 0.140 | 0.521 · 0.373 |
| foundation_seams, no-pixel rerun | 0 · 0 | 0.315 · 0.167 | 0.014 · 0.020 | 0.054 · 0.085 | 0.774 · 0.684 |
| vertex_form, no-pixel rerun | 0 · 0 | 0.314 · 0.166 | 0.019 · 0.029 | 0.066 · 0.094 | 0.625 · 0.480 |
| expr_surface, no-pixel rerun | 0 · 0 | 0.315 · 0.167 | 0.002 · 0.002 | 0.072 · 0.120 | 0.488 · 0.349 |

- G4 figure: "0.52–0.80 s on the mini and 0.37–0.72 s on the L4" (k9:192).
- "Interpreter start and `import palladion` … is 41–65% of the mini's loop and 23–48% of the L4's"; "The daemon's build stages total a few milliseconds"; "Lint and the sheet add 0.06–0.17 s"; "The rest is the scene script's own construction" (k9:193–197).
- foundation_seams rose "about 0.27 s on both hosts" vs 3a, mostly "about 9,000 placement reads through `Axes.coords_to_point` in its two `axes.plot` calls" (#153; #222 takes most back) (k9:199). Other scenes ±0.05 s (k9:200).
- Disagreement: 3a says build stages "under 9 ms"; 3b says "a few milliseconds" — consistent, not contradictory.

##### 3c. Daemon / client / typesetting
- `measure` job median round trip on a warm L4 daemon: "0.215 ms for a cached item and 0.867 ms for an unseen equation" (k9:39; K9.b).
- Typesetting library, per unseen equation, warm, one-request batches through the C call: "L4 p50 0.52 ms, p99 1.4 ms; mini p50 0.14 ms, p99 0.5 ms (load average 8–10 from other sessions)" (plan k3-typeset-daemon:11, 2026-12-06, at 14b615f; also k3:36, plan:81).
- Engine build id hashed at every client start: "about 50 ms" (Python `build_id_of`, k3:56); "53 ms per client start on the L4, from hashing an 81 MB binary each time" (k3:237; plan k3:100). C11 candidate (§5).
- "Importing `palladion.client` takes about 90 ms, 62 ms of it numpy, pulled in by the flatbuffers runtime" (k3:238).
- No daemon cold-start (spawn → ready → first GPU job, device open, pipeline creation) figure in these reports. Device is "opened on the first job that needs it and kept, with one renderer per resolved preset" (k9:333) — unmeasured.
- No shader-compile / pipeline-creation figure in these reports.
- Typeset public-corpus check (12,093 strings) "by hand on `palladion-cpu` it takes about 17–35 s" (k3:629) — test cost, not frame cost.

##### 3d. Engine build (developer iteration, not frame cost) — K0
- Typesetting crate store: "78 s for a miss, under 1 s for a hit" on the mini (k0:593); this Mac `-j4`, load 21–43: "100 s for the miss, 5 s for the hit" (k0:604); mini gate checkouts Cargo step 99–117 s (k0:605); palladion-cpu 16 cores: 26.6 s trunk, 2.5 s hit (k0:606); raw `cargo build --timings` ~150 s, gap "unexplained" (k0:608).
- Cold builds: `build@mac` 138 s, `build-sanitize@mac` 101 s, `build@linux` 121 s, `build-sanitize@linux` 100 s at 474d428 (k0:267); 75 s for a new worktree's first `build@mac` (k0:243); palladion-cpu `linux` build 1503 s run time (k0:687).
- Slowest GPU test `pld_render_frame_gpu_test` 50 s L4 / 48 s mini (k0:795).
- L4 resume from pause: 62–67 s first caller (k0:442); "about 66 s" (k9:67).

## 3 · G-SPEC

| Figure | Value | Machine | Source | Notes |
|---|---|---|---|---|
| G4 edit → re-rendered sheet cells (warm daemon, `editloop.py`) | "0.52 to 0.80 s on the mini and 0.37 to 0.72 s on the L4" | mini, L4 | FP:72; P1:273 | from b17d75fe; "interpreter start and `import palladion` are 40 to 65% and 23 to 48%"; "the daemon's stages a few milliseconds" (P1:273); `foundation_seams` "rose about 0.27 s" at #153's plots, mostly taken back by #222 |
| Design intent | "About one second" — "design intent …, not a gate" | — | P1:112 (`P1-D8`, heading at P1:110); R:9 | sub-100 ms live reload is backlog (R:263) |
| ExprIR edit → first dispatch, warm | tape 1.63 ms (L4), 0.22 ms (mini); kernel 10.4 ms (L4), 18.0 ms (mini) | L4, mini | FP:323; P1:439 | K8 b0a701b; mini "without the measurement lock", to be retaken |
| Same, with dropped-surface buffer reuse (not built) | tape edit on L4 "1.63 to 0.35 ms" | L4 | FP:244; P1:439 | needs RHI encoder identity |
| Unseen equation typeset | S2: "0.18 ms median unseen on the L4" (P1:199); K3: "0.58 ms on the L4 … compilation is 0.29 ms, … about 0.064 ms to clear the layout cache and 0.06 ms to hand off to the thread pool (outline extraction is under 0.004 ms)" | L4 | P1:199, P1:439 | **disagree**: S2 timed conversion and compilation only |
| Python emitter `to_wire` | ~33 µs/node; 240 ms at 10⁴, 3.35 s at 10⁵ | (not stated; V2's rows are L4) | P1:439 | glyph README Python column: 715 glyph "32 + 240", 7143 glyph "987 + 3352" ms |
| Build (ir stages) | 715 whole 15–20 ms, 715 glyph 112–190 ms, 7143 glyph 1627–2029 ms | L4, mini | `glyph_tiling/README.md` | see 2 |
| Scene construction | `foundation_seams` "0.29 to 0.10 s on the MacBook" (#222); plot suite CPU "about 35% lower" | M1 Max | P1:314 | |
| Builder time for W-math-sized scene (2,337 paths) | required by K1 acceptance ("is measured and reported") | — | FP:369 | no figure in these sources |
| Daemon start | "The build id is hashed on every start (about 50 ms; a faster start is a `C11` candidate)" | — | FP:274 | |
| Package load check | ~1.8 ms per W-math-sized package | L4 | FP:175 | |
| Pipeline creation / shader compile | no figure here except K8 kernel 10.4/18.0 ms first dispatch; card pipeline created in the first card frame, "not measured apart"; #240 moves pass creation before the first frame | — | FP:440 | S5's own figures are in the S5 ledger (other fork) |
| Engine rebuild (Rust crate) | "on the build machine at 16 cores a fresh directory's crate build was about 27 s with the shared compiler cache warm against 2.5 s from the store; at four jobs on the M1 Max one fresh build spent 175 s of 238 s there, and on the mini a miss costs 78 s and a hit under one" | cpu, M1 Max, mini | FP:111 | developer loop, not agent loop |

## 3 · G-C3

| Stage | Figure | Machine | Source | Status |
|---|---|---|---|---|
| Typesetting, unseen equation (S2 spike, library) | warm p50/p90/p99/max: L4 "0.18 ms / 0.29 ms / 0.59–0.65 ms / 4.5 ms", cold p50 "7.2 ms"; M1 Max (load 70–100) "0.12 ms / 0.23 ms / 0.49 ms / 2.9 ms", cold "5.9 ms" | L4, M1 Max | `L/2026-12-05-p1-s2-findings.md:229-230` | S2 says latency is **provisional** (`:16`), measured on both |
| Typesetting via separate process | persistent pipe round trip L4 "0.10 ms", M1 Max "0.065 ms"; spawned per equation "22 ms" / "20 ms" | | same `:229-230`, `:13` | |
| Typesetter worker start-up | "(fonts plus the `mitex` scope probe) is ~20 ms and happens once per daemon" | | same `:232` | |
| Typesetting, production C call (K3) | "L4 p50 0.52 ms, p99 1.4 ms; mini p50 0.14 ms, p99 0.5 ms (load average 8–10 from other sessions)"; "0.52 ms p50 per unseen equation on the L4 and 0.14 ms on the mini" | L4, mini | `P/2026-12-05-p1-c1-k3-typeset-daemon.md:11`, `:81` | **Disagreement**: L4 p50 0.52 ms (K3 production, one-request batches through the C call) vs 0.18 ms (S2 spike, `t_convert + t_compile` inside the library). Mac side agrees roughly (0.14 mini vs 0.12 M1 Max) |
| Layout (taffy) | "0.3–2.5 ms per layout after the first (38 ms cold, prelude and fonts included)" | (S2) | `L/…-s2-findings.md:260` | |
| Fonts loaded once (SVG import) | "1,050 faces, loaded once in 80–370 ms" | | same `:265` | |
| Daemon client start: build id | "The build id is the hash of the executable, computed at each client start: 53 ms on the L4, a `C11` candidate" | L4 | `P/…-k3-typeset-daemon.md:100` | |
| Package load enum walk | "about 1.7 ms per package load" | | `P/phase1-interface-ledger.md:116` | |
| Builder (Python) cost of paint animation | "measured in the builder on a 300-glyph text for one opacity change: 2 clips and 1.4 ms undeclared, 602 clips and 62 ms declared" | | `P/…-c3-authoring-math-charts.md:246` | |
| Builder serialisation | `to_wire` 33 µs/node; 240 ms at 10⁴ glyph nodes vs 30 ms whole-node | L4 | same `:453`, `:245` | |
| Build stages | layout rewrite and whole-build figures (7/29/87 ms etc.) and avoidance 28.9 ms — §2 | | `P/…-c3-v8-layout.md:77`, `:19` | |
| Blob closure check | 4–5 s per GB named | M1 Max / L4 | `P/phase1-interface-ledger.md:74` | |
| Shader compile, pipeline creation, first dispatch after an edit, daemon cold start (whole) | **no figure in these files** | | | gap |

---

# 4. Memory

## 4 · G-S1S5K1K2

S1 peak GPU MB per mode (tables above). "Peak GPU memory is dominated by the offscreen layer pools: about 650–700 MB at 4K W-illus, and 65–70 MB for W-math, which has no layers." (S1:351-352). 1080p W-illus 174–354 MB by mode; W-math 1080p 16–19 MB.
- Strip data per frame M2 Pro W-illus 4K: analytic 16 MB, hybrid64 56 MB, mask64 64 MB, hybrid256 215 MB, mask256 259 MB (S1:190-196). Command data at 8-px vs 64-px tiles: 50 vs 6.7 MB (S1:51).
- S5: 2^20 samples position+normal = 32 MiB vertex buffer (S5:115).
- K1.f: 8-step overlay holds eight ~3 MB canonical encodings at once (K1F:87). Package W-math-sized 9.7 MB (K1F:131); wire 8.8 MB (K1:31).
- K2: Vulkan has a dedicated allocation per resource (no VMA); "A sub-allocator will be needed if allocation counts matter" (K2:375). Metal counter heaps 4 × 1024 entries/device, cap 32 per process (K2:252); timestamp caps 256 per encoder / 768 outstanding on Metal (K2:194). Metal debug-layer queue timed out at ~4026 live MTL4CommandBuffers (K2:192).

## 4 · G-S3

L4 1080p first round: resolved targets 58 MB; accumulators 66 MB; unresolved store 6.4 MB used at max (prototype allocates 133 MB for every pixel); 4K every-pixel store would be 531 MB; "The 4× forward targets cost 152 bytes per pixel (315 MB at 1080p, 1.26 GB at 4K)" (S3:120-124).
- L4 peak, 1080p / 4K (S3:437-441): peeling 633 / 2,531 MiB textures. A-buffer 380 / 1,519 MiB textures + heads (per-sample 32 / 127 MiB, per-pixel 8 / 32 MiB) + nodes used: per-sample 7.75 M = 148 MiB (1080p), 30.3 M = 577 MiB (4K); per-pixel 3.97 M = 121 MiB, 12.1 M = 370 MiB. Node sizes 20 B per-sample, 32 B per-pixel (S3:374-375).
- 8× MSAA: 380 → 680 MiB at 1080p (S3:651, 1001).
- Apple device memory (`currentAllocatedSize`, identical on both Macs; S3:812-816): `tile` 883 / 3,413 MiB (1080p / 4K); `tiler` 576 / 2,191; `tilec` 410 / 1,525; first-round per-sample A-buffer 2,706 / 4,575. Stored 4× targets removed: 301 MiB (1080p), 1,202 MiB (4K) (S3:821-822). Stored representation kept: 166 MiB at 1080p (S3:826). Tile memory 128 B/sample at 4× in 16×16 tiles; 32 B/sample max in 32×16 (S3:837-839).
- S1 2D resolve output 25 MB cleared per frame (S3:169-170). Core-WebGPU 128 MiB binding: 6.7 M per-sample or 4.2 M per-pixel nodes (S3:304).

## 4 · G-K5K8

Tier-1 memory (mini), k6:L134: "`tile` takes 231 MiB against `abuf_px_cs`'s 454 MiB at 1080p, and 925 against 1303 at 4K."
- Pool without growth (invalid E4), k6:L352: "261 MiB against 454 for `abuf_px_cs`, 111 against 231 for `tile`". R arm on tile "grew the pool to 391 MiB: without the decrement, the issued count overshoots" (k6:L412).
- Pool caps, k6:L156, L165: abuf capped at 2^29 nodes (2^32 words); tile one stripe's share "at most 13,421,772 nodes". k6:L173: "A tile frame large enough for a margin above 2^20 needs about 1 GB more pool" (test-only, not built).
- Resident GPU invocations "quoted from memory and not queried": ~218k L40S, ~89k L4 (k6:L171).
- Y5 record size: 16 bytes per pixel per step (k5:L98); candidate 12-byte (k5:L117).
- DrawRecord 240 bytes (k6:L703).
- Expression output: 28 B/sample (52 with derivative stream) + 24 B/cell; L4's "48 MB L2 absorbing the 28 B/sample output and not the 52 B one" (k8:L56, L216–L217).
- VideoToolbox pool grew to 34 surfaces in 60 frames without a bound (k7:L106); default depth 16 (k7:L110).
- K6.h: "`tier1_mib` is identical in every column; arm A adds no resource and no tile memory" (k6:L812).
- Rust store entry sizes and other host-disk memory not in scope here.

## 4 · G-K9K0K3K4

Raw 1080p RGBA8 frame "about 8 MiB" (k9:57) / "8.3 MB raw" (k9:147); cache entry ~30 KB (k9:147).
- `replay`'s raw frames on the L4: "954 MiB of raw frames could not be copied back within the 1800 s transfer limit" (k0:337).
- Wire: MESSAGE body ≤ 64 MiB, RESOURCE ≤ 4 GiB − 1 (k3:63–64) — limits, not measurements.
- Daemon idle limit default 3600 s; "A daemon left after a run also held the L4's GPU for up to an hour" (k0:685); L4 sets 300 s.
- **No GPU memory figure by technique or resolution in these reports.** Typesetting crate store entry 373 MB macOS / 461 MB Linux (k0:602) is disk.

## 4 · G-SPEC

Static-view reuse payload at 4K: "127 MiB resolved, up to 506 MiB more if every pixel keeps four
  samples, and 63 MiB of depth and entity ids" (R:106; "`P1.S3` reports the representation and the
  measured peak").
- Tier-0 → GPU record (`Y5`): "16 bytes a pixel a step is about 133 MB a step at 4K"; a frame exceeding
  one storage binding is refused (FP:219).
- S3 Apple tile-memory resolve: "−54% memory at 1080p on the M2 Pro" (P1:216; provisional).
- Tier-1 pools: "at most 2^29 nodes for the A-buffer and a fifth of 2^32 words for a tile pool" (FP:59,
  `FD8`). The L40S "keeps more resident" allocations in flight (FP:59).
- Packages: glyph_tiling 0.38 / 4.2 / 3.7 / 42 MB (`glyph_tiling/README.md:37-40`; exact bytes `:25`).
  FlatBuffers built from Python "stops at 2 GiB" (FP:149).
- Raw frames: `replay` "left 120 raw frames, 954 MiB per host" (FP:130).
- Frame cache: peak disk and memory "recorded on the 8-minute video" is an A2 requirement (P1:32); no
  figure here. FD14: "`encode` writes an entry only on request until rows on both machines show cold
  writing within about 15% of no cache" — rows withdrawn, pending (FP:64).
- Install / store sizes (not frame memory): install 1.19 GB Mac, 2.47 GB L4 (FP:359); Rust store entry
  ~370 MB macOS, 460–520 MB Linux (FP:111).
- Metal resource limits (not memory): timestamps "256 … in a submission and 768 in flight on Metal
  (4096 for both on Vulkan)"; validation time-out at "about 4026 command-buffer objects" (FP:56).
- Mini has 16 GB unified memory and is "the low-memory Mac in the performance record" (P1:87).
- **No measured GPU-memory figure by technique and resolution for production passes in these sources.**

## 4 · G-C3

| Figure | Source |
|---|---|
| Tier 0 output records "`Y5TooLarge`, about 133 MB a step at 4K, never truncated" (refused if over one storage binding) | `P/phase1-interface-ledger.md:38` |
| `Y5` "stores 16 bytes a pixel" (cause of 2× S1's resolve time) | `P/…-k5-tier0.md:81` |
| K6: node pool and unresolved-sample store "sized from a fraction of the frame, not for every pixel (a store for every pixel at 4K exceeds one binding)"; "64 counters keyed by screen tile … at about 1.2× pool headroom"; pool "capped at 2^32 words" | `P/…-k6-tier1-frame.md:85-86`, `:13` |
| Kernel geometry streams: "per shutter step a draw stream (position and normal, 24 bytes a sample), a derivative stream (24 bytes …), a flag word and an index stream (24 bytes a cell)" | `P/phase1-interface-ledger.md:41` |
| Package size: 4.2 MB (10⁴ glyph nodes) vs 0.38 MB (whole-node form) | `P/…-c3-authoring-math-charts.md:245` |
| No GPU-memory-by-resolution table in these files | – |

---

# 5. Optimisation candidates named and not built

## 5 · G-S1S5K1K2

**S1:** "A command format that keeps 64-px tiles on the wire and lets the GPU split them would serve both [assumed]" (S1:416-417). Decider: not named.
- **S1:** "A tile-major SIMD sweep, or moving strip generation to the GPU, is the next lever [assumed: not measured]" — vello_cpu works per tile with SIMD across 4 rows, prototype per pixel-row piece (S1:421-423).
- **S1:** layer resolve: "Tighter layer bounds and resolving unfiltered, unclipped, opaque-group layers directly into the parent would cut this" (24.5 of 49 ms on M2 Pro) (S1:425-426). No gain estimate beyond that.
- **S1:** strip build and upload are both on the pipeline's main thread (S1:41-42) — implied lever, not stated as a candidate.
- **S5:** lower bounded loops as real loops in emitters and as a tape instruction (unrolling makes large expressions slow to compile and, on Metal, slow to run) (S5:142, 162). Metal fast math for compiled master kernels, up to 5× on transcendental-heavy kernels (S5:163). Guarded lowering of sin(x)/x (S5:90, 171). Recommended to C1; built status not in S5.
- **S5:** compiled master kernels on a worker pool of 8 threads (20 pipelines in 29-84 ms) (S5:155).
- **K1.f → C11 (each changes keys):** "Writing canonical bytes straight from the producer … would save at most the encoding walk: about 2.5 ms of 18.7 ms a frame at 1 step for 10⁴ paths on the loaded run, and about 2.3 ms of 17.4 ms on the quiet one. The key's other ~1.9 ms is BLAKE3" (K1F:91). Type-name tags by index "would roughly halve what BLAKE3 hashes" (K1F:92). Decider: C11.
- **K1.f → V1:** comparing per-step `canonical_hash` values (streamed) or never building the steps of a static node would remove the 8-step overlay allocation cost (~1/3 of remaining encoder time); per-thread scratch buffer bought only 2.5% and was dropped (K1F:87, 143). Owner: V1.
- **K1.g:** `fma`-based exact Mod kernel form not built (no consumer) (K1F:169) — correctness, not speed.
- **K2 → C11:** remove Metal per-encoder barriers (SecondReader 0 of 1000 runs on M1 Max/M2 Pro) — needs mutation run at scale first (K2:379). Gain not estimated.
- **K2 → C11:** `VK_KHR_unified_image_layouts` (L4 driver 615.71.10 exposes it): "Most layout changes would disappear, and with them `K2.d`'s full barriers and their few microseconds on light frames" (K2:380). (~1.5–2.5 µs per layout barrier, K2:329.)
- **K2:** Vulkan sub-allocator (K2:375); Metal pipeline archive merging across devices (K2:377); Metal cache-hit counting cost unmeasured (K2:378).
- **K2:** copy queue on by default but no production path uses it; W-3d not measured (K2:382).
- **K2:** Metal fail-path cost +12% on k6-grey-card at 1 in flight — "`C1` accepted the Metal cost, with no fast path" (K2:165, 169).

## 5 · G-S3

Size the unresolved store "from a fraction and grow on overflow" (overflow detected, not handled) — memory, no time estimate; for C5 (S3:121-123, 547).
- "`C5` can shrink the store by comparing keys instead of colours" (unresolved pixels 92,798 Metal / 92,102 L4 driven by ulp differences) (S3:498-502). No gain estimate.
- A-buffer band planning that avoids resubmitting all geometry per band — C5 (S3:547). Banding currently "costs little" on W-3d.
- Occlusion queries "could replace the layer-count readback" (S3:267) — later superseded by the no-count-pass winners (`+nc`).
- Finer Vulkan barriers (C11); narrower Metal barrier stage masks (S3:266) — built in F2 as derived barriers (−1.7 to −2.6% L4).
- 64-bit-atomic insertion: "would save the 0.26 ms sort and cost up to K atomics per fragment where the A-buffer pays two (0.5 ms for 3.87 M nodes); argued ... not measured" (S3:748-749); absent on Apple7 (S3:650). Not built (S3:1069).
- Mesh shaders, exclusive queue-family ownership transfers, fences across queues on Metal, `shaderFloatControls2`: not built (S3:1069-1070).
- S1 overlay inside `tilec`; automatic K; "a chunked stripe allocator (designed, not built)" (S3:1071-1072).
- First-round Apple A-buffer still allocates from one counter ("not changed here") — 2.2×/3.1× f12 cost of the single counter in tile path (S3:780-783).
- Tile pass under derived barriers / frames in flight: needs native-pass use declarations; "that form is unbuilt" (S3:1119-1124). Tile pass with zero-copy hand-off not tried (S3:1121).
- Early fragment tests "would pay on scenes with heavy occlusion of translucent surfaces; not measured" (S3:745-746).
- Apple per-backend choice between A-buffer and peeling per step (first round, S3:453-454) — withdrawn by F3.
- Linux-only 8× MSAA preset: "whether a Linux-only 8× preset exists is the owner's call" (S3:1044-1045).
- `libavcodec` hardware-frame path for the zero-copy hand-off: untested; "For `C7` to verify" (S3:1052-1055).
- Production Vulkan backends "should always pool" staging buffers (S3:1165) — measured 201.0 → 240.6 fps (S3:1143-1144).
- Not measured encode settings: 10-bit Linux, NVENC presets slower than P1 ("where the hand-off's share shrinks"), B frames, split-frame quality, H.264, ProRes, two Apple sessions at once (S3:977-978, 1075-1076).
- Decider: S3's parent-impact items go "for the composite's writer to rule on" (S3:527-528); 8× preset the owner (S3:1045); C5/C7/C9/C11 named as owners of the respective items (S3:545-550).

## 5 · G-K5K8

| Candidate | Estimated gain | Status / decider | Source |
|---|---|---|---|
| Y5 12-byte records with `b_s` as unorm8 by exact integer rule | "estimated L4 about 0.41 ms, mini about 1.3 ms at 4K" (vs 0.54 / 1.73) | "Candidates for `C11`" | k5:L117, L145 |
| Y5: not storing empty tiles, occupancy map | "at least 97.6% (1080p) and 98.2% (4K) of `W-math`'s 4×4 tiles are untouched" | C11 | k5:L117, L145 |
| Finer analytic-exactness test returning text pixels to analytic coverage | not quantified (mask share figures k5:L115) | residue; "matters if text accuracy or the mask share does" | k5:L81–L82 |
| Clip curves to a guard band before flattening | removes "up to about 8,000 mostly off-screen segments (0.15–2 ms)" | residue | k5:L147 |
| Re-measure flattening tolerance on curve-heavy illustration | — | "to be measured again on curve-heavy illustration (`C2`, `C11`)" | k5:L114 |
| Read Y10 as storage images (avoid 5 of 6 image layout changes per step, Vulkan) | "saving about 0.1 ms a frame" | "`C11` candidate" | k6:L97 |
| Perspective-only view vector (camera-kind pipeline axis) | build −1.6 ms (2.2%), tile −0.4 (mini 8 steps) | not taken: doubles pipelines | k6:L637–L640 |
| Scalar Fresnel for metalness 0 | build −2.0, tile −0.25 | not taken: changes stored values | k6:L638–L640 |
| F1 depth-only test in build (no opaque draw id read) | build −2.25 ms (8 steps, mini) | "a design question for the schema owner" (changes ties) | k6:L385, L409, L584 |
| 16-entry sort that leaves ≤8 path untouched (second dispatch over overflowed samples) | H as built: +1.2 ms W-3d, −17 to −21% deep lists; target 9–16-layer lists | not built | k6:L413–L415, L563 |
| Composite at >1 step: FD10's separate backdrop parts/runs vs S3's per-step fold | gap L4 +1.8 (1080p) / +6.5 ms (4K), mini +2.1 to +2.4 | "Provisional attribution ... Not measured as an arm" | k6:L650, L688 |
| Build pass remaining gap to S3 (lighting); next arm S3's `shadeFragment` in production build | mini +8.6 ms at 1080p 8 steps | unattributed | k6:L649, L687 |
| Card plane in tile kernel's per-card data / in the card's own record | K6.g tile cost +0.47% W-3d, +1.08% cards:8 | "Two arms follow this landing" | k6:L755 |
| Per-glyph grid of path-space cells classified on CPU (inside/outside/near) to skip band walk | probe→t1 step cost +3.64 ms (+6.89 points) on mini tile cards:8; "share not measured; a cell-sized trial is the measurement" | candidate | k6:L821–L823 |
| Tier1Pass warm-up moving card-pipeline compile out of any frame | — | residue | k6:L825 |
| Tile pass pipelines in `MTL4Archive` | cold compile per process avoided (no figure) | residue | k6:L685 |
| `shaders/media/convert.slang` RWTexture2D fences (three per MSL) under Slang 2026.23.1 | not measured (same pattern cost resolve ~3.1 ms in s3) | "K7's path" | k6:L684, L631 |
| Specialising build on material per draw | — | "would multiply pipelines" | k6:L462 |
| Expression buffer-set reuse across surfaces | tape edit L4 ~1.7 ms → 0.35 ms | not built; needs encoder/submission identity from K2; "edits that prepare a surface are human-rate" | k8:L92–L102, L221–L223, L291 |
| VT/encode B-frames / in-process libavformat | — | "That is `C7`'s" | k7:L93–L95 |
| Card coverage: compensated vs plain sum | +0.2% to +1.2% | taken (cost recorded) | k6:L778, L811 |

Fixes measured and landed (for the record of what the gap was): K6.f s1–s6 + a2 (k6:L621–L628): device half read resolve −37.4, tile −9.2; TILE_LOCAL 16 tile −0.6; WTexture2D stores resolve −3.1; tile stage inlined tile −12.4; light-count forms build −9.1, tile −2.6; composite only where a run closes −2.4. Device cast (a2) in Tier 0: mini 28% off the Tier 0 pass (k6:L675). Slang lock kept at 2026.23.1 ("the newest Slang release (checked 2026-12-10)", k6:L634).

## 5 · G-K9K0K3K4

| candidate | source | estimated gain | decider |
|---|---|---|---|
| Content-addressed daemon binary name so the build id is not re-hashed per client start | k3:237, k3:56, plan k3:100 | "would make it free" (saves ~50–53 ms/client start) | C11 |
| Warm interpreter or lazy imports for the edit loop | k9:197 (issue #2, comment 7593868992) | import is 41–65% (mini) / 23–48% (L4) of the loop | not named (issue #2) |
| `palladion.client` import pulls numpy via flatbuffers | k3:238 | ~62 ms of ~90 ms | not named (residue) |
| Readback sink's double copy | k9:214 (issue #2) | none stated | issue #2 |
| Recording thread's untimed ~1.4 ms/frame (guess: fresh 8.3 MB `CpuFrame` per frame) | k9:164, k9:215 | none stated; ~1.4 ms of ~2.07 ms/frame | issue #2 |
| Cache write tuning on L4 ("no configuration comes reliably within 15% of no-cache") | k9:162 | — ; defaults kept, `cache_write` off for encode | C1 ruled |
| Nested wrapping rows miss taffy's node cache (0.37 vs 0.14 ms) | k3:608 | build-time only | open head (C1) |
| `Axes.coords_to_point` placement reads (~9,000 in foundation_seams) | k9:199 | ~0.27 s of edit loop; #222 "takes back most of it" | addressed by #222 |

## 5 · G-SPEC

| Candidate | Estimated gain | Decider / owner | Source |
|---|---|---|---|
| Tier-0 output at 12 bytes a record (`b_s` as 8-bit under an exact integer rule) | "about 25% off the resolve at 4K, which is bound by writing its output" | `C11` | P1:439; FP:219 |
| Not storing untouched tiles | tiles untouched: "at least 97.6% of `W-math`'s 4×4 tiles at 1080p, 98.2% at 4K" (gain not stated) | `C11` | P1:439; FP:219 |
| Guard-band clipping before flattening | "a curve crossing the frame from far away emits up to about 8,000 mostly off-screen segments (0.15 to 2 ms)" | `C11` | P1:439 |
| Re-measure 0.05 px flattening on curve-heavy illustration | ≤0.1 ms on W-math | `C2` with `C11` | P1:439 |
| Widen Tier-0 16-bit paint index | lifts 65,536-draw ceiling; cost in strip bytes | `C2` with `C11` | P1:293 |
| Reuse a dropped surface's buffers (tape) | edit latency L4 1.63 → ~0.35 ms | `C11`; needs RHI encoder identity | P1:439; FP:244 |
| Tape interpreter on M2 Pro slower than S5 prototype | "1.2 ms against 0.74" | `C11` (named "candidate") | P1:439 |
| `VK_KHR_unified_image_layouts`, or a minimal transition rule proved by the checker | removes most layout barriers (~1.5–2.5 µs each; on W-3d "about 0.1 ms of a 34 ms frame") | `C11` (advisory from K2.d) | P1:439 |
| Remove Metal per-encoder consumer barriers | not estimated; "only after that mutation runs at scale on Apple GPUs" | `C11` | P1:439 |
| Frame key hashes the snapshot as built (producer writes canonical bytes) | "removing most of the encoding and building cost together" (keys 40% + snapshot build 23% at 1 step in V1's profile) | `C11` ("outside both gates because it changes how the frame key is composed") | P1:439 |
| Reuse across time between clips, incremental snapshot, frame-key composition | not estimated | left to `C11` | FP:174 |
| Static path for packages with a morph (only the morph's node varying) | morph packages pay "before" cost at >1 step (e.g. 10⁴ paths 143.87 vs 16.43 ms) | follow-up (`static_plan.off`) | `perf/workloads/static_paths/README.md:19-23` |
| Faster daemon start | build-id hash "about 50 ms" | `C11` | FP:274 |
| VideoToolbox speed settings | 4K on mini capped ~55 fps by encoder; "not yet tried" | `C7` | P1:378 |
| K6.d remaining gap (mini, Tier 1 1.5–1.6× S3) | slangc 2026.17 "6.1 ms off the resolve and 10.8 off the tile pass"; sort capacity 8 vs 16; entity/depth ~9%/10% of resolve gap | FP writer decides after third block + L4 rows | FP:212 |
| K6.h card coverage speed tickets: #234 precise map only near curves | "up to 1.8 ms of the tile variant's eight cards, 3.3 ms of the list variant's" | speed tickets (owner: "Full fix, cut cost later") | FP:440; P1:273 |
| #235 map read from the glyph's record instead of 26 flat varyings | "up to 1.5 ms" | same | FP:440 |
| #238 compensated sum | "1.2 points, with no candidate" | same | FP:440 |
| #239 per-glyph cell grid for exact-area step | "its share of the 3.64 ms is not measured" | same | FP:440 |
| #240 create Tier1Pass / card pipelines before first frame | not estimated | same | FP:440; P1:273 |
| Half precision, 64-bit atomics, async compute | "stay out until a pass shows a gain" | `C1`/`C11` | P1:271 |
| Frame cache write on `encode` by default | pending cold-write rows within ~15% of no cache | `C1` (FD14) | FP:64 |
| Zero-copy encode into Phase 1 if transfer limits throughput | (since built in K7) | `C11` | P1:439 |
| 8× MSAA preset | rejected: "+47–55% 3D GPU time over 4×" | owner, 2026-12-07 | P1:143 |
| Exact quadrilateral card footprint | quality, "about 60 to 100 operations a card fragment" | — | FP:440 |

## 5 · G-C3

| Candidate | Estimated gain / evidence | Who decides | Source |
|---|---|---|---|
| Cheaper Tier 0 output layouts: "12-byte records; not storing empty tiles, which are at least 97.6% of `W-math`'s tiles" | GPU resolve currently ~2× S1 because of 16 B/px; no number for the gain | recorded for `C11` | `P/…-k5-tier0.md:81` |
| K6 list-pass fixes (device half conversion, `TILE_LOCAL` 16, light-count-specialised shading, metalness-0 / perspective build candidates, device cast on store) | local arms: W-3d 1080p 8 steps mini 187.3→138.9 ms (`abuf_px_cs`), 106.3→83.0 ms (`tile`) | `C1` session; K6.f in progress (2026-12-10) | `P/…-k6-tier1-frame.md:69-76` |
| Arm F1 (exact depth ties) and the AgX config swap | not stated | "not this gate's" | same `:76` |
| Build-id hash at each client start | 53 ms on the L4 | `C11` candidate | `P/…-k3-typeset-daemon.md:100` |
| Certified plot realisation | 5.9 ms vs 4.45 ms uncertified per frame (t·sin t) | `C11` candidate | `P/phase1-interface-ledger.md:41` |
| Dynamic plots re-realised every frame | 6.2 ms a frame | reported to `C11` | `P/…-c3-authoring-math-charts.md:582` |
| Sampler skipping outside the view box | pole plot 10–31 ms → 1.7–5.6 ms at 1,000× zoom | "for `C11`, not built" (ties sampling to the matrix, ruled out by C1's condition) | `P/…-c3-v7-plots.md:84` |
| Static path remainder: "reuse across time for a node that moves at some time, an incremental snapshot, and any change to the frame key; the remainder goes to `C11` with the profile" | answers 2.4 µs/node/step | `C11` (after V1's K1.e) | `P/…-c3-authoring-math-charts.md:480`; `P/…-c3-v1-engine-values.md:42-43` |
| Building the snapshot through the object API | – | "decided on the numbers after `K1.f`, by default in `C1`'s lane" | `P/phase1-interface-ledger.md:116` |
| Quadratic `Sequential` of capturing clips | 2.1/32/546 ms | reported to `C11` | `P/…-c3-authoring-math-charts.md:452` |
| Faster placement core | each call 50–125 µs | parked until heads land (C3) | same `:33` |
| Copy queue in production paths | ~3% of frame time on L4 at 3 frames in flight (harness traffic only) | – | `P/phase1-interface-ledger.md:35` |
| Blob closure: "a streaming digest over bounded reads, or a verified-once record keyed by inode, modification time and size, would remove that cost" | 4–5 s/GB | `C6`'s call (a verified-once record landed at e3bc502b per the same line) | `P/phase1-interface-ledger.md:74` |
| Second layout pass for wrapping-column text | multiplies counted calls | not built | `P/…-c3-v8-layout.md:76` |
| Typeset worker in a separate process | ~0.1 ms/equation over a pipe on the L4 ("about 55% of the typesetting time itself") or ~20–22 ms if spawned per equation | owner's ruling kept it in the daemon | `L/…-s2-findings.md:13`, `:252` |

---

# 6. Gaps (as each source group states them)

## 6 · G-S1S5K1K2

S1 measured a prototype from pre-built PDL display lists: no evaluation, snapshot, key, typesetting or IR stage; no production renderer (S1:64-67, 82-84).
- S1's L4 GPU times on `fee1f2d` are at unlocked clocks; "the driver drops the clock from 2040 to ~600 MHz while the GPU waits on CPU strips" (S1:55-56); sustained-clock GPU only on `2f895c6` (8-px tiles). No L4 sustained-clock figure for the 64-px build except the 10.44 ms quoted in prose (S1:52).
- M1 Max (the MacBook) figures in S1 and S5 are under heavy load; clean Mac figures are the M2 Pro's (S1:54-58; S5:15).
- Manim CE render-time baseline for W-math never extracted (S1:488-490, 502-504).
- Isolated layer boundary conflation not measured (S1:483-484) — correctness.
- S5: vertex-shader placement of expression evaluation not measured (S5:164); Tint/Dawn/browsers not tested (S5:151).
- K1 evaluation cost is single-threaded; no multi-thread evaluator scaling figure here. K1.f notes #43 promises frames from several threads on one evaluator (K1F:36) but gives no timing.
- K1/K1.f measure CPU-side only on the L4 (plus "mac release" plot figures); no Mac figures for keys/eval.
- K2: no stage breakdown of a real workload; only fixtures `f12` and `k6-grey-card`; copy-queue gain is harness traffic only; W-3d not measured (K2:382). Metal cache-hit lookup cost unmeasured (K2:378). Metal fail-path cost provisional (load).
- No source here profiles package → evaluation → snapshot → key → strips → upload → GPU → readback → encode on one commit on one machine. S1's e2e (render → NV12 → encoder → file) is the closest, and it starts from a PDL, not a ScenePackage.
- No multi-session encoder scaling, no daemon cold start, no typesetting latency, no readback/hand-off timing figures in these five sources.

## 6 · G-S3

No evaluation, snapshot, frame-key, strip-build, typesetting or Python cost anywhere in S3: W-3d is a pre-baked display list (S3:61-63).
- Tier-0 (2D) measured only as S1's resolve over captured strip buffers (S3:148-170, 587-626); never with CPU strip build in the same loop, never pipelined, never end-to-end to an encoded file for a 2D scene.
- Composed stack (F9) is L4 only, driver 580, "no ceiling run" (S3:1113); tile techniques never pipelined or under derived barriers (S3:1172); Apple composed stack not measured.
- F9 / F3 L4 numbers predate driver 615 (F10 re-ran gate/correctness, not timings: S3:1188-1197). No L4 timing on 615 in S3.
- Apple: M2 Pro and M1 Max only; Apple9+ not measured (S3:1065-1066); "anything on the M2 Pro" was unverified in the first round (S3:551), measured in the follow-up.
- GPU timing broken in pipelined path (timestamps read before written; pipelined runs use `--no-gpu-timing`) (S3:1173-1175) — so pipelined per-pass breakdown does not exist.
- Async compute "0%" only for moving the composite (S3:644); A-buffer overflow with frames at encoder fails the run (S3:1172-1173).
- Edit-loop latency (shader compile, pipeline creation, first dispatch): none.

###### Disagreements and drift within the file (quoted, not reconciled)
- L4 `abufpix` W-3d 1080p 1 step frame GPU: 4.78 ms (S3:402) vs 4.82 ms (S3:718, follow-up); peeling 10.76 (S3:402) vs 10.97 (S3:716) vs 10.79 (S3:995); 8 steps 31.08 (S3:403) vs 31.66 (S3:718); 4K 17.78 (S3:404) vs 17.82 (S3:718).
- `abufpix+cs+nc` frame GPU 4.18 ms (S3:725) vs "4.22 ms measured one frame at a time" (S3:1148).
- L4 `abufpix` one-frame fps 1080p: 115.5 (S3:416) vs 117.0 (S3:642, 989) vs 116.7 (S3:1140) vs rerun 119.5 (S3:1146) vs "renderer alone with its readback" 103.4 (S3:920). 8 steps: 21.0 (S3:416) vs 19.5 (S3:989) vs 19.8 (S3:1140). 4K 1 step 29.5 (S3:1140); F5b "29.0 / 25.8" are readback+NVENC (S3:920).
- Pipelined L4 `abufpix` 1080p: 178.4 (3 in flight) / 189.1 (+copy queue) in F2 (S3:642-643) vs "192.9" as "F2's best" in F9 (S3:1141).
- End-to-end zero-copy 1080p HEVC `abufpix` 1 in flight: 139.4 (S3:918) vs F9 rerun 141.3 / 142.0 (S3:1154, 1158).
- Composite per step 0.53 ms (stand-in overlay, S3:116) vs 0.64 ms (S1 overlay, S3:625). 3D resolve 0.21 ms/step (S3:115) vs 1.84 ms/frame at 8 steps (S3:626).
- M1 Max S1 resolve 0.2–0.9 ms (S3:156) vs 0.57 / 0.71 ms with debug layer (S3:600).
- M1 Max first-round per-sample A-buffer 1080p 8 steps frame 120.8 ms (S3:423) vs follow-up 123.25 (S3:757); peeling 420.6 (S3:423) vs 390.14 (S3:756); f12 peeling 35.8 (S3:428) vs 37.98 (S3:756); f12 per-sample 50.9 (S3:428) vs 52.33 (S3:757). F0 quotes M1 Max 8 steps "38.5 vs 123.3 / 390.1" (S3:579).
- Cross-NVIDIA bit difference: F3/F6 attribute to GPU generation (S3:734-735, 1002-1004); F10 withdraws it — "the driver" (S3:1192-1193).

## 6 · G-K5K8

**No end-to-end path in these reports.** No figure times ScenePackage → evaluation → snapshot → frame key → strip build → GPU → hand-off → encode on one commit on one machine. W-math replay starts from a PDL capture (k5:L92); W-3d replay starts from a W-3d capture via `pld-w3d` (k6:L45, L276); media bench uses a synthetic compute-pass source "so the sink is the work" (k7:L122). Evaluation, snapshot building and frame-key costs do not appear at all in K5–K8.
- **CPU-side W-3d costs:** only "CPU submit 0.45 ms at 1 step and 3.05 at 8" on the mini (k6:L212); none on the L4.
- **Production W-illus** not measured (only S1 spike binaries, k5:L119).
- **Stroke expansion has no standing workload** (k5:L180); the only figure is an untimed `palladion-cpu` run at load ~32.
- **Strip-builder thread scaling**: no timing vs thread count (only identity, k5:L24).
- **Tier 0 at FD16 on W-math with all modes / entity**: "in the gate run's figures and the task report", not in the ledger (k5:L113).
- **K6.d half-conversion arms on the L4** "measured on the mini only" (k6:L524) — later partly covered by K6.f's L4 table.
- **A1's share of the composite** unmeasured (k6:L568). Composite FD10-vs-fold cost "no arm has measured it" (k6:L688). Build gap +8.6 ms unattributed (k6:L687).
- **S3 L4 comparisons** across boots/drivers not comparable (k6:L523); "A same-boot comparison is planned".
- **Metal GPU-time figures before K2's timestamp fix** are untrustworthy (k6:L90) — this includes K5's mini GPU ms column (taken at 128bf9b, before K6) by the same mechanism, though K5 does not mark them so.
- **No timed mini Tier-1 rows for K6.b** (load 2.0–45, k6:L87); K6.b `tile` replay rows provisional (k6:L134).
- **Encode multi-session throughput**: only pass/fail under 3 concurrent copies (k7:L84).
- **Mini K7 non-hardware rows** from pre-review code at load 4–10; hardware rows at load 16–21 (k7:L157–L158). L4 readback rows under load 14–27 (k7:L138).
- **Encoder fed by the real renderer** (render → convert → encode on one GPU timeline) is not measured; K7's source is a one-pass synthetic sequence.
- **Pipeline compile / cold start figures** for the frame path: only "warm-up ... 1.16 → 1.09 s" (k6:L646); no daemon cold-start, typesetting or Python-build figures in K5–K8.
- **L40S**: only a correctness threshold (wrap test) on driver 570.211.01 (k6:L168); no timing.
- Exhaustive A2 device-encode check: run on the mini (0 of 4,278,190,082 differ, k6:L681); L4 identity checked by hashes only (k6:L596).

## 6 · G-K9K0K3K4

**No end-to-end package → encoded file profile** of any scene on one commit/machine: K9 built `encode` (hardware/readback/nv12 sinks, k9:108) but records no encode throughput, no readback cost, no fps; FD16's "Encode and end-to-end throughput, and CPU time per frame on the hardware and readback paths" (foundation plan:455) is not answered here.
- No split of the ~1.2–1.5 ms (mini) between "gpu only" and "no cache" into evaluation / snapshot / frame key / strip build / upload / recording; ~1.4 ms is explicitly untimed (k9:164).
- No GPU time by pass; no pipelined frame rate; no frames-in-flight timing.
- No daemon cold start, device open, shader compile or pipeline-creation latency; no first-dispatch-after-edit split beyond the sheet column (0.054–0.140 s for 0–12 cells).
- No 4K or other-resolution figures for the production path; only 1080p.
- No GPU memory figures.
- No figures on this Mac (M1 Max) for the production render path; no l40s render figures (l40s only probed for gate, k0:668–672).
- `W-math`/`W-illus`/`W-3d` not measured in these reports (see K5/K6 reports).

## 6 · G-SPEC

**No single-commit, single-machine profile of package → encoded file for any 2D scene.** W-math's CPU
  side (eval/snapshot/keys) is on the L4 at K1.f/K1.e commits; its Tier-0 strips+GPU are a replayed
  capture at K5.b (71d4207) on L4 and mini; encode is K7's synthetic bench. None share a commit, and
  W-math's encode/end-to-end is unmeasured. FD16's "composed stack" (L4 fixture and W-3d end to end, 1
  and 3 in flight) is assigned to `K9` (FP:322) with no figure here (check the K9 report).
- W-illus has never run through production code (needs `C2`'s layers/filters, FP:315); only S1
  prototype figures and a CPU-only 10⁴-path stand-in.
- No snapshot → GPU upload / CPU strip-build figure for a real scene; no display-list or upload stage
  split on production except the glyph_tiling CPU rows.
- No strip-builder thread-count scaling figure; no multi-session NVENC scaling figure; no per-pass GPU
  memory figure for production passes.
- No production figure on the RTX PRO 6000 (Nebius); C11 "not-dispatched (blocked-by C1)" (P1:441) and
  its plan file `docs/doperpowers/plans/2026-12-05-p1-c11-performance.md` (named at P1 tracking map)
  does not exist.
- A2's record items with no figure: render throughput at 4K60 master and 1080p preview on real scenes,
  incremental rebuild time, frame-cache peak disk/memory, speedup over Manim CE (P1:29-32).
- Per-merge perf tracking: not built; `perf/` holds tools and README tables only, no recorded
  performance record file (`git ls-files perf` shows no result files).
- Mac rows still provisional: mini K7 rows at load 16–21; mini K8 rows without the lock; S3 Apple rows;
  K6.b Metal GPU rows (timestamps unreliable then). W-3d production on the L4 after K6.c–K6.h has only
  the single 28.365 ms list-variant median (FP:71); the K6.d L4 rows are still owed (FP:212).
- Pipeline creation / shader compile cost for the standard passes (not expression kernels) and daemon
  cold start beyond the 50 ms build-id hash: not measured here.

## 6 · G-C3

No end-to-end profile, package → evaluator → snapshot → key → strips → GPU → readback/hand-off → encoded file, on one commit and one machine, for any 2D scene. The pieces in these files come from different commits: CPU-side frame production for `W-math` (622d6bc, L4), Tier 0 pipelined rate (K5.b PDL replay, L4/mini), encoder rate (01897e4, L4).
- K6.d per-pass split: L4 not measured ("The L4's split waits for its window", `P/…-k6-tier1-frame.md:14`); most of the build pass's gap over S3 unattributed.
- Following-numbers benefit measurement owed; `perf/workloads/following_numbers/` absent at a9fb7299.
- Static-path (K1.e) before/after on `W-math`, `W-illus` and V2's tilings with the remainder split into inheritance, snapshot serialisation and keys: required by `P/…-c3-v1-engine-values.md:42`; no rows in these files.
- No measurement in these files of: shader compile/pipeline creation, first dispatch after an edit, whole daemon cold start, strip-builder thread-count scaling, multi-session encoder scaling, GPU memory by resolution, W-illus stage costs.
- Several C3 figures were taken on loaded hosts and flagged indicative (L4 load 8–10; build machine "loaded").
