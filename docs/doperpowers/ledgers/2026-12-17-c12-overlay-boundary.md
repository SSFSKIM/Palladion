# One red bit can change green: the shutter boundary, not colour leakage

**Do not substitute an early mean, a colour tolerance, or per-step tone
mapping for the current resolve.** The first two can move a run boundary.
The last removes the discontinuity, but changes the response to motion
even on a bare scene. This is a private C12 N4 diagnostic of the rule in
[I4](../specs/2026-12-05-palladion-design.md#L119), not an implementation
failure, a proposed tolerance or a new default. The root already notes a
shift on transitions. “About 17 at worst” is not a bound.

## Reproducer and magnitude

Release CPU, [ShutterSeam](../../../cpp/render/frame/tests/frame_test.cpp#L210).
The rejected hypothesis at `297d577d4` failed on the actual Hybrid64
builder, mirror and Y5 pack rule: `c.halves` began with 10240,
`d.halves` with 10241, every other half equal. No overflow. Pass at
`53fa0e555`; extended curve at `4f517604e`. Run
`pld_render_frame_test --gtest_filter=ShutterSeam.EqualPrefixesCanSplitAfterAUniformVeil`.

At (3,1) two abutting fills split the 64 samples equally. Both alpha
1/8, straight encoded red 1/2 + 2⁻¹²; on step two subtract 2⁻²¹ on
one side and add it on the other. With no foreground, the two complex
pixel means are equal even **before** binary16 packing; point alphas and
entity agree. Add a uniform half-opaque black draw to both steps.

In the fixed-point units of [the mirror](../../../cpp/render/tier0/src/resolve.cpp#L195)
let T = 2¹⁹ + 256. Step one has reds 2T and 2T; step two 2T−1 and 2T+1.
Halving each with ties up gives (T,T) vs (T,T+1); their half-up means
are T and T+1. T × 2⁻²⁴ is a binary16 midpoint, so the packed reds are
0x2800 and 0x2801. Alpha and all four point alphas are 9/16. This is
not an sRGB nonlinearity: rounding makes the uniform foreground fail to
commute with averaging **inside** the encoded overlay. Even identical
prefix records are insufficient inputs to a later blend. This does not
test a group implementation.

Now take two equal-duration steps, four identical opaque scene samples
per step, grey radiance 0 then L, EV100=0. Apply the existing
[FD10 reference](../../../tests/reference/closedform/src/closedform.cpp#L143)
and round the final sRGB green to the nearest code. Joined uses the
first veiled overlay twice; split uses the real second overlay. No green
or weight changed. With g(x) = decode((7/16) encode(TM(x).green)),
the two linear greens are g(L/2) and (g(0)+g(L))/2. One differs from
the other **only** because [the entire overlay record selects the run](../../../shaders/regions/compose.slang#L176).
The split's size depends on the lighting, not the magnitude of the red
edit. Equal light at both steps gave identical green at every point.

| L | AgX joined / split | ACES 2.1 | test Reinhard W4 |
|---:|---:|---:|---:|
| 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| .03 | 10 / 11 | 2 / 3 | 13 / 11 |
| .12 | 31 / 29 | 15 / 16 | 27 / 24 |
| .3 | 48 / 43 | 31 / 31 | 41 / 37 |
| 1 | 73 / 60 | 59 / 53 | 65 / 57 |
| 3 | 91 / 71 | 83 / 68 | 89 / 73 |
| 6 | 100 / 75 | 95 / 73 | 103 / 80 |
| 12 | 105 / 78 | 102 / 77 | 112 / 80 |
| 24 | 109 / 79 | 107 / 78 | 112 / 80 |
| 96 | 110 / 79 | 111 / 80 | 112 / 80 |

This also occurs without switching a lamp or a silhouette. The light
transport study (`ffeb847ac`, ledger `2026-12-17-overlay-glint/README.md`)
integrated a rotating GGX plane at the workload's angular speed, with a
continuous red ramp crossing the same half tie. At roughness .06, base
.02, peak at 1/8 of the exposure, AgX green 110 vs 82 with dense
integration, 110 vs 84 at eight left samples. At .35, the sharpest stock
mesh in that workload, its swept phases differed by at most .224 code
in the continuous calculation. Constructed example, not shot prevalence.

## Stock W-3d: how often does equality break?

`932980641`, release CPU, `pld_render_frame_test --gtest_also_run_disabled_tests
--gtest_filter=ShutterSeam.DISABLED_StockOverlayCensus`. Unmodified
[workload](../../../perf/tools/w3d/src/w3d.cpp#L463), default 120 frames,
eight steps. Count each pixel's seven adjacent pairs **within** the
shutter. The CPU mirror's eight halves compare exactly. A tiny change
means one field moved to an adjacent half, all others identical; small
means the largest absolute field change is ≤1/255 (includes tiny).
The counts below are not readbacks or rendered file measurements.

| Size | Frames | Pairs | Changes | Distinct pixel-frames changed | Tiny | Small |
|---|---|---:|---:|---:|---:|---:|
| 320×180 | all 120 | 48,384,000 | 2,298 | 814 | 0 | 32 |
| 3840×2160 | 17, 51, 83 | 174,182,400 | 1,632 | 1,344 | 0 | 0 |

Every change is confined to the progress bar rows. At 320 the three
selected frames had 18, 18 and 20 changes at 6, 6 and 8 pixels, **none**
of the 32 small cases. Locating those separately (`9af172a26`, same
filter, `PLD_SHUTTER_PREVIEW_ONLY=1`): at both rows 173 and 174,
f=7+9i, x=25+23i for i=0…12, steps 4→5, alpha .662598→.666504;
f=22+36i, x=64+92i for i=0…2, steps 2→3, alpha 0→.00392151.
Neither is the red-only edit. A change in the overlay alone says
nothing about a visible shift without the light underneath.

## 4K, eight steps: work and state, not milliseconds

R counts current nonopaque runs with summed W′ positive, A nonopaque
steps with positive W′. W′ includes the current point weights and their
all-covered fallback. Both skip a fully opaque screen overlay. Ignoring
only the W′ test gives the measured CPU overlay ceilings:

| Frame | R ceiling | A ceiling | Adjacent changes with neither step opaque |
|---|---:|---:|---:|
| 17 | 8,279,350 | 66,232,208 | 112 |
| 51 | 8,262,678 | 66,098,768 | 112 |
| 83 | 8,246,966 | 65,973,136 | 112 |

Per-step tone mapping is **not** an exact optimization of the rule.
Without any overlay, the current target is TM(mean L); the alternative
averages TM(L). Even under a constant overlay, the two differ when
light varies. Reuse of a per-step transform is exact only with the
same transform and identical input S′/W′ (or proof its output is the
same); equal overlay does not prove this. Apply the current O′, W′,
overlay and ordered accumulation even on a hit.

With H adjacent active input hits, the shortcut costs A−H transforms.
Writing D for adjacent active pairs, active streaks number A−D. Splits
within those streaks are bounded by the last column C, so R ≤ A−D+C.
More than 112 adjacent active misses at any one of these frames means
the shortcut already loses on calls alone. Perfect reuse can beat
stock by at most 112 calls. This is a ceiling, not a predicted hit
rate. See the GPU study at `24d3cec6e`, ledger `2026-12-17-view-reuse.md`.

Full 3840×2160 intermediates, eight sequential dispatches, aligned
float4 layouts. One write and one read at each of seven boundaries.
Excludes source, last picture, allocator rounding, cache effects and
any device-specific fusion. Current strides from
[CompositeFrame](../../../cpp/render/regions/src/composite.cpp#L231);
the varying progress bar precludes the global single-run choice.

| Form | B/pixel | Live B | Logical state traffic B | View calls |
|---|---:|---:|---:|---:|
| Current, general | 64 | 530,841,600 | 7,431,782,400 | R |
| Current, globally held overlay, full motion | 32 | 265,420,800 | 3,715,891,200 | R |
| Per-step, running float4 only | 16 | 132,710,400 | 1,857,945,600 | A |
| Per-step + previous float3 input and float3 result, valid bit in padding | 48 | 398,131,200 | 5,573,836,800 | A−H |

The last two are models, not shaders. The shortcut also checks up to
58,060,800 triples; one divergent miss can still issue view code for a
wave. A one-dispatch fold instead keeps state in registers but needs
the inputs live together. Neither its occupancy nor that lifetime is
priced by this table. [Previous native timings](2026-12-13-c12-motion-findings.md#L184)
compare general and held implementations of the **same** rule, not
these alternatives. A continuous replacement needs its own treatment
of no-overlay light, constant text, the phase of moving colour against
a highlight and actual device time. No rule or preset changed here.

## What a native capture changes

Unmodified W-3d, 320×180, 4× MSAA, eight steps. Software Vulkan
refused the RHI device at `4f517604e` (`lacks samples.4x (no)`); no
frames ran there. Same count kept. At `7310e1dd0`, jobs build and
n4-shutter-stock, run `20261217-045806-c12-s3-opaque-7310e1d-1448`,
**passed** under validation on NVIDIA L4 615.71.10, Vulkan 1.4.351.
RHI counted its declared race-free reports (45 Tier 0, 640 Tier 1),
zero errors. Untimed. [Capture and analysis](../../../cpp/render/frame/tests/shutter_stock.h).

Compare real RGB8 to the FD10 CPU replay of the captured overlay and
backdrop with AgX. Out of 172,800 channels per frame, 1, 2, 2 differed,
all by one. The following **alternatives are CPU replays**, not renders
on the L4. Changes count green bytes out of 57,600 pixels. Peak is in
codes. The edit is one adjacent half in red at steps 4–7 of a held
partial overlay, not something the stock input did.

| f | Real adjacent changes | Moving pixels | Per-step instead of runs: changed / >1 / peak | Red edit: changed / >1 / peak |
|---|---:|---:|---:|---:|
| 17 | 18 | 6 | 395 / 110 / 14 | 0 / 0 / 0 |
| 51 | 18 | 6 | 360 / 108 / 9 | 5 / 2 / 7 |
| 83 | 20 | 8 | 208 / 11 / 6 | 0 / 0 / 0 |

No natural tiny or small transition in these three frames. Green stayed
equal between the run and per-step calculations at all moving-overlay
pixels. But f51 (111,173) under the held part of the bar reads 183 in
stock replay, 176 under the red edit, 174 with per-step mapping.
At f17 (154,117) **without overlay**, per-step mapping changes 192 to
178. Forcing a midpoint boundary with no change at all to the inputs
on no-overlay pixels moved green by up to 13, 7 and 5 respectively.

The separate mesh-only check of the **other** 32 small sites
(`40efb7214`, ledger `2026-12-17-stock-backdrop/README.md`) found
only the opaque floor at all 1,024 rays. Max centre-shaded backdrop
variation across the indicated pairs was .001875 code, no rounded
change. No cards, native precision or overlay in that check. Together
these results show sensitivity, not an observed stock seam.

| f | R | A | D | H | A−H |
|---|---:|---:|---:|---:|---:|
| 17 | 35,303 | 281,680 | 246,388 | 123,475 | 158,205 |
| 51 | 34,706 | 276,816 | 242,114 | 121,678 | 155,138 |
| 83 | 33,959 | 270,908 | 236,965 | 112,619 | 158,289 |

These are input counts modeled in ordered host float32 from captured
records, not shader counters. Even after hits, roughly 4.5–4.7 times
as many view evaluations remain as stock. Do not project that ratio
to device time or other shots.

## Retain the current picture with less run state

`355f466a8` failed the 256 MiB history goal: 530,841,600 B. At
`f3d194fb8` three CPU tests passed, including the full overlay census.
[Row proof](../../../cpp/render/frame/tests/frame_test.cpp#L299):
before strip work, find the common ordered prefix by N1 encoding,
then bound the tails of **every** pose. Direct generated polygon
fills only; take dense for unknowns. Include the row of the maximum
endpoint, align outward to 8 rows, retain the entire horizontal width
and any gap. This covers the builder's 4-row complexity decisions
even where a changing edge is hidden. Do not narrow the proof using
pixel agreement in a previous frame.

No observed change escaped. The three named frames need 8 candidate
rows each at preview, 24 each at 4K. Reserve 32 B/pixel plus 32 B
only within [2080,2104) at 4K: **268,369,920 B**, or 3,757,178,880 B
logical state traffic. A 64 KiB margin below 256 MiB for that slot,
not the frame. Other scratch can erase the allocation saving and
the separate worst-case Y10 input guard still requires 530,841,600 B.
See `8e1760acd`, ledger `2026-12-17-composite-slots.md`.

## Mixed layout implemented privately, not enabled

`c91604284` packs the exception rows first (64 B per pixel), then
all other rows in screen order (32 B). The producer can supply one
conservative half-open interval. Packed endpoints use the otherwise
dummy four-byte tile stream in this nonlocal form. No new address or
larger push block. The full-extent pass still reads the same input at
each step. Only the accumulator changes outside the interval; a fixed
overlay does **not** imply a fixed view. Opening picks stay full.
An unproved interval is never required: the ordinary varying-overlay
route remains dense. No production caller supplies the evidence today.

- `7e40a8bec` failed both the eight-row and final-one-row sizing
  checks at 137,280 B. `c91604284`: release Composite.* 5/5 and the
  4K f17 CPU sizing check passed. The latter checks the real
  CompositeFrame size against the independent interval calculation.
- **One** validated compute-only `pld-motion-check` test,
  [RegionsGpu.MixedOverlayRows](../../../cpp/render/regions/tests/composite_gpu_test.cpp#L352),
  passed at `c91604284`: llvmpipe Mesa 25.3.6, LLVM 20.1.8, Vulkan
  1.4.328. Not the legacy RHI or a four-sample raster. Synthetic
  65×33, eight steps, AgX, varying overlay confined to rows [8,16).
  137,280 → 85,280 B. Unbanded and one- and seven-row bands matched
  every RGBA32F word and every opening ID against the general path.
  A wrong but in-bounds certificate changed the picture as required.
  The independent stale-binary harness failed without that witness
  at `22644027a`, passed at `511290a92`; those are shell tests with
  fake executors, not more device runs.
- The extra pipeline is warmed at registration in this experiment.
  Measure that cost, the prefix scan and real shader execution on
  both devices before considering adoption. The proof is test-side,
  not a new general promise on filters or nonlocal overlay producers.

### Does the smaller slot survive graph placement?

[TraceCharge](../../../cpp/render/frame/tests/shutter_trace.h) at
`22911f804`, release CPU, `pld_render_frame_test --gtest_also_run_disabled_tests
--gtest_filter=ShutterSeam.DISABLED_TraceCharge`. Cold W-3d f17, 4K,
eight steps, AgX, picking root, Keep, no output writer. The actual
view and composite implementations on both trace classes, with a
**sizing fixture** for the eight overlay producers: width-64 strip
words and paints from the real builder, two Stream slots, dense Y5 and
opening IDs. Not a complete 2D node or a file. Count the unit's placed
works, not superseded drafts. Before forwarding the proof through the
frame context (`799883ed5`) every pair had equal scratch. With the
proof, each pair saves 262,471,680 B scratch and changes no other part.
One unit in each case. Values below in bytes.

| Trace | Views | Reservation, dense → mixed | frameCharge, dense → mixed | Charge saved |
|---|---|---:|---:|---:|
| Vulkan | stored | 4,684,865,024 → 4,422,393,344 | 5,140,119,552 → 4,737,466,368 | 384 MiB |
| Vulkan | recycled | 3,059,162,624 → 2,796,690,944 | 3,126,853,632 → 2,858,418,176 | 256 MiB |
| Apple | stored | 4,551,537,920 → 4,289,066,240 | 4,871,684,096 → 4,469,030,912 | 384 MiB |
| Apple | recycled | 2,925,835,520 → 2,663,363,840 | 2,992,635,904 → 2,724,200,448 | 256 MiB |

Even if an 8 GiB budget were wholly available, three recycled Vulkan
charges leave only 14 MiB. This test never admits a frame; producer
growth on replay, resident resources, other units and the real sink
can change fit. Retain both schedules. There is no throughput result.

## Further checks on the visual decision

- **The 31-code plateau is specific to the two-step case.** At
  `22644027a`, ShutterSeam.AShortPulseDoesNotShareTheTwoStepSaturationLevel
  passed: same overlay, seven dark steps then one L=96 with the red
  edit. Reinhard W4 saturates at both the mean and the pulse.
  The joined green is round(255 × 7/16) = 112. Split is
  round(255 × encode(decode(7/16)/8)) = 39.
- At `355f466a8` the two-step AgX L=12 output pair was RGB
  (113,105,105) → (84,78,78). The delivery study (`172aa2d1d`,
  ledger `2026-12-17-shutter-delivery.md`) placed it synthetically,
  including at one pixel for one frame. All 12 FFV1 files × 56
  positions decoded to the native inputs. The 4:2:0 luma change was
  24 codes; both tested chroma reconstructions retained 27 green
  codes there. This is not a naturally occurring delivered seam.
- Recolouring a filtered alpha is not free either. In an isolated
  atmosphere from the historical layered illustration (`5a5b67b80`,
  `perf/pq_shot/atmosphere.md`), a double dot with float stores
  changed 262 half records in 4,285,440 pose-sites, erasing 79 and
  adding 81 adjacent boundaries. A **constructed** background under
  two such poses moved blue 222 → 206 on a red-only difference.
- A local continuous partition (`fd1307ae6`,
  `cpp/render/view3d/tests/placement/exposure_flow/README.md`) keeps
  pooling for static ink and suppresses the red witness, but changes
  a soft fade by up to 10.2 codes and reaches 304 B/pixel of streamed
  state in its worst eight-step case. No change to I4 warranted by
  these diagnostics; revisit only with a real affected shot.
