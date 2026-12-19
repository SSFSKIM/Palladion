# Can final visibility replace forward production?

**Not as a general minimum-sample compiler. Promote reverse demand through
private, expensive local producers with known opaque resets. Keep late composition
for general mixed frames.** Geometry can prove the disappearance of whole
draws, even before a filter, without ever computing the filter or any alpha
image. But colour visibility is not the graph of computations observable by
the caller. Two source-derived examples put very different ceilings on this.

The original source calculation is followed by a [CPU check](#cpu-check)
on the layered shot. W-3d remains archival. No timing. Main source
references below are at `60a36a37b`; spike references name their own pins.

## The proposed alternative and its failure gate

Start at **all** readers, not each pass's convenient bounding box. Compile
backwards in paint order over bands of x intervals. A terminal opaque overwrite
subtracts its guaranteed interior from demand for earlier paint, independently
per step. A blur pulls the remaining demand through vertical, then horizontal
taps. A shadow also pulls the direct input and inverse-translates the shadow
branch. Intersect with each producer's possible support. An empty intersection
deletes a branch; no alpha prepass, hidden surface, filter or packet for it.
Compute retained operations forward, in their old order and precision. Union
at fan-out, including all consumers of a held view. A proof of **no influence**
is sufficient; the complement need not be minimal.

Keep separate demands for colour, point transmittance, pick winners, raw run
splits, representation decisions and errors. If any is unknown, retain it.
Do not drop an edge if it is published, captured, carried or read elsewhere.
The legacy FrameOutput even exposes the overlay normally (frame.h:21–45).
C12's streamed composition spec §§Contract/Acceptance requires a registered
eligible form, all readers and retry behaviour; this study changes none of it.
Secondary illumination, spatial derivatives or a read across bands invalidate
pure local-primary reasoning unless their full dependencies are pulled too.

## W-3d: a ceiling **before** doing a visibility pass

Use the actual moving-title spike, not the unmoved main title. At `95365e37e`
see perf/tools/w3d/{src/w3d.cpp:392,465–499,tools/motion.cpp:40–119},
include/palladion/perf/w3d.h:26–29 and
cpp/render/tier0/src/gpu_resolve.cpp:189–199,240–260,315. The archived
[measurement](../../docs/doperpowers/ledgers/2026-12-13-c12-motion-findings.md)
(lines 34–74 at main) reports 64 MiB 4K and 16 MiB 1080p sparse overlay
capacities. That includes allocator rounding. One slot; snapshots 34–41;
eight distinct overlay steps, either one or eight views. Any command in
any step reserves the entire 64×4 tile at **every** step.

At 3840×2160 there are 32,400 tiles. The logical byte count is
16 × (32,400 + 8 × 256 × U), U the size of the union. Thus U ≤ 2,032,
**at most 520,192 of 8,294,400 pixels (6.272%)**. At 1080p U ≤ 508 of
8,100, same fraction. No positive lower bound on opacity follows from
a rounded capacity. Even a *free*, perfect overlay occlusion oracle can
exclude at most this fraction of primary pixel-steps by that overlay.
This is not a bound on fragments or time: expensive stacks may cluster.

An actual positive certificate: the last progress rectangle has unit
opacity and nonzero ID. At frame 34 step 0 its right edge is
40 + 1840 × 34.0625/120 = 562.29166… at 1080p and grows thereafter.
The aligned [40,560) × [1040,1048) is completely overwritten every step:
4,160 pixels, or 16,640 at 4K (260 8×8 tiles), including all opening
picks there. Cost: inspect the eight final rects, their paint, transform,
IDs and order; take the intersection of inward integer bounds. No pixel
scan. All 532,480 4K sample-steps there have no final backdrop colour
demand in the moving case. This does **not** prove any triangle work
there, or license removing error checks. The big moving panel is 0.6,
not a blocker by itself. The title has no measured opaque count here.

For comparison the existing tile union already inspects 259,200 command
counts at 4K after strip construction. A second dense per-step alpha
pass would visit 66,355,200 sites; even confined to those tiles it may
visit 4,161,536. A one-bit 4K mask costs 1,036,800 B per step. Neither
the union nor an alpha scan discovers hidden geometry costs. Compare to
the archived static fold and moving direct accumulation outside overlay
tiles, not eight materialized views. Reusing a static view also means
that hiding it at seven steps can save **nothing** on that view. Do not
start a new visibility raster on the strength of this workload.

## W-illus: remove an actual filtered dependency cone

Different domain: original layered PDL, `5197ba019`, f51 at 1920×1080,
the [sparse R256 control](support.md) (float colours, double Gaussian
sums, float stores), root only, no auxiliary reader. **Not** today's
solid-paint overlay, not the adaptive or byte filter. The 53 surfaces
matched in [the archived run](support.txt); the following is a new
analytical bound on avoidable work, not a rerender.

The globe sits *after* stars, sun and atmosphere, inside a shadow.
Use integer pixel addresses relative to (420,340). Let D be the integer
disk of radius 260. Its whole cells are inside the globe clip and ocean.
Indeed the group centre is (420.617,340.916) to .001 and scale 1.0030254;
the cell displacement from the chosen origin adds less than 1.5 px.
The clip, backing and atmosphere four-cubic circles have radii 265,267,287
before scaling. The standard quarter cubic has radius between R and
1.001R (squared radius divided by R² is 1 + (34−24√2)t²(1−t)²(1−2t)²);
allow .01 px extra for float inputs and .001 chord tolerance. Thus the
atmosphere source is full throughout radius 284 and zero beyond 292.
See spikes/s1/workloads/src/{illus.rs:33–41,119–201,geom.rs:128–150},
reference/engine.hpp:36,139–181,278–290 and [the clip checks](boundaries.md).

Crucially the reset is exact **in this control**. The ocean radial has
interior focus, padded all-one stop alphas; interpolation uses x+(y−x)u.
If a finite binary32 source alpha a in [0,1] is over 1, then
RN(a + RN(1−a) × 1) = 1: the inner error is at most 2⁻²⁵ absolute,
and even the lower midpoint rounds to 1. So all 256 lanes stay at one;
their double mean, full clip, unit opacity and shadow underneath preserve
it. This uses ordinary nearest-even arithmetic and the actual nonnegative
paints, not rounded-alpha inference. See engine.hpp:97–102,459–499 and
[support.cpp](support.cpp) renderRow and layer. Different blend or sample
contracts need their own proof.

* Stars: the layer is one shared shadow with radius 9, offset zero.
  For the 254 stars in generator order, transform their centres to f51.
  Set u,v to ceilings of absolute x,y distance to (420,340),
  b = ceil(scale × local radius + .01) + 1 (cubic control box and
  possible containing cell). Keep the original layer grid. If
  (u+b+9)²+(v+b+9)² ≤ 260², even the complete influence of this draw is
  dead. A source calculation using geom.rs:185–200 SplitMix64 seed
  0x1110057, four variates per circle then three per sparkle, gives
  **29 whole draws** (zero-based within stars):
  1,5,8,14,15,18,26,27,46,90,93,112,116,123,125,141,175,185,201,203,
  209,216,220,221,227,235,239,243,250. Largest accepted squared bound
  66,170 vs 67,600. Real work: 254 box tests once positions are known;
  for arbitrary input validate transformed hulls, not generator labels.
  Ignoring the halo admits 40,71,77,242 too; **unproved**, not four
  observed errors. The shared filter still runs elsewhere.
* Atmosphere: the globe hides 212,357 vertical results. **Not** that
  many horizontal results or source pixels. An H result is dead only
  if every V consumer is in D. A source is dead only if every H
  consumer is dead. For half-width d(y)=floor(sqrt(260²−y²)) or −1
  outside, the dead intervals on row y have half-widths d(y),
  h(y)=d(|y|+78), h(y)−78 respectively (negative means empty).
  Totals: **212,357 V, 132,489 H, 76,957 source**. No partial kernels.
  An output query wholly in D could omit the complete earlier stack
  including both glow filters. That is a conditional query, not a
  crop API or a whole-layer saving on the full archived frame.

### Price against sparsity and constant skipping

Counting only guaranteed nonzero taps of the existing Span loops gives
20,655,007 H and 32,802,595 V **per lane** removed. That's 213,830,408
RGBA terms of the 1,094,794,832 archived across all filters. Too easy:
give the control zero skipping, blue=alpha sharing, and free replacement
of every uniform source footprint with the original ordered constant
result as in [the residual control](residual.md). Only count definitely
mixed footprints. **882,330 H + 15,196,458 V per lane**, or at least
**48,236,364** terms on three lanes. Not against a filter with a
different numerical contract or another kind of symbolic simplification.

Reproduction by integer interval sums (independently cross-checked by
columns). Let A(y),B(y) be d with radii 284,292. For each y from −260 to
260 and k from −78 to 78 inclusive:

* H: count x in [−h,h] with |x+k| ≤ A(y). Mixed lower bound: retain
  only |x|+78 > B(y).
* V: count |x| ≤ d(y) with A(y+k) ≥ 0 and |x| ≤ A(y+k)+78. Mixed
  lower bound: retain only |x|+78 > B(|y|+78).

A mixed footprint contains a full central source and a guaranteed zero
at an extreme. This control classifies the *source footprint*, not equality
of rounded intermediate sums. Mixed H sites still have a mixed V consumer
at the same address in the control. All counted sites and taps are on
canvas. The filter order and weights stay unchanged.

Construction: validate the scene, order, transforms, unit stops, clip,
isolations and readers first (the original has 10,159 nodes and 430,635
control points; do not charge this as one circle lookup on unknown art).
Given those checks, store 521 signed 16-bit half-widths (1,042 B),
generate by 261 square roots with integer correction or a monotone
walk, derive H and source by indexing. In a row sweep, up to
157 × (521+365) = 139,102 tap-row cuts for the two stages, each excluding
one interval, plus splitting affected spans and adjusting root/paint
work. Keep winding entering a surviving span. No need to discover the
actual masks in the hidden interior. Output still has 2,073,600 pixels;
no gain claimed on output storage, discovery of other layers or sink.
Recheck on edits to order, pose, opacity, isolation, footprint or readers;
no temporal dependency or history.

## Where a geometric minimum fails

* **Invisible draws choose visible arithmetic.** At main
  cpp/render/tier0/src/strips.cpp:269–314,384–388,525–557 counts touching
  draws before any paint reset. In a 4×4 interior tile with origin
  (0,0) in local pixel units, put a positive draw edge at x=2.5, then a
  full opaque black rectangle with all edges outside, then opaque white
  covering x < 1+7/1024, other edges well away. At x=1 the minimum
  standard sample x is 1/128 (pattern.cpp:17–23), so Hybrid64 with two
  edges covers zero white samples. Delete the buried first draw and
  the lone straight edge goes analytic: round(255×7/1024)=2. Black vs
  nonzero white in Y5 and nominal encoded code 0 vs 2. Keep the edge
  count even if no hidden colour command survives. This is a source
  witness on device-space lines, not a native measurement or the old
  G2 tile-cut model. A full opaque fill resets the six-slot partition;
  a union of opaque masks is not automatically that reset.
* **Opening ID is independent.** A full opaque overlay with entity 0
  leaves the opening view's sample-0 ID demanded even though no backdrop
  colour is. Change only the view ID. Conversely a translucent overlay
  with nonzero ID at point 0 can win that pick without hiding colour.
  Test the actual positive point alpha and draw order, not the rounded
  mean. See shaders/tier0/tier0_resolve_common.slang:82–93,227–235 and
  shaders/regions/compose.slang:148–160.
* **Shutter disproof.** At every pixel cover precisely the four labelled
  points with small opaque islands (four selected lanes of 64 in a
  complex tile), leaving the others open. All b are 1, mean a=1/16.
  The fallback is **four weights of ¼**, not zero. Vary the visible
  backdrop independently at each sample and step, giving one sample
  white instead of black: its run contribution changes. Alternate
  island colours across steps so raw records split every time. Use
  opening entity 0 as above. This forces every primary sample as a
  potential colour input plus opening picks, before charging any
  discovery pass. More generally even a zero-weight lane can decide
  equal-sample fast path vs weighted float arithmetic; keep that
  predicate or prove the two paths equal. For example b=(0,0,0,1),
  first three display-red halves x=1537/2048. If all four samples
  agree, O' is exactly 0.75048828125. Change red only on sample 3:
  three ordered binary32 additions of RN(RN(1/3) × x) from zero
  give 0.7504883408546448 without contraction. That is an input
  difference to closeRun, not a claim of a final byte change.
  Never merge unequal raw
  records. See compose.slang:75–107,165–191 and
  shaders/tier1/tier1_list.slang:74–97.
* **Failure is an output.** Hide the 4×4 stack of 4,097 draws in
  cpp/render/frame/tests/frame_gpu_test.cpp:1448–1465 behind a full
  opaque nonzero-ID overlay. No view colour or ID is needed, but the
  refusal must survive. Main also checks truncated lists in
  cpp/render/view3d/src/view.cpp:246–249. Retain validation, limits,
  count/retry obligations and any auxiliary outputs, or require a
  conservative admission proof. A prior successful frame is not one.

**Decision.** Keep a backward interval cut at a certified private
overwrite, especially before a large filter. No generic pre-raster
minimum, no visibility pass just for the W-3d overlay.

## CPU check

**All 2,073,600 root float4 pixels identical.** The benefit is concentrated:
33.0% fewer atmosphere tap-channel terms than the strong fresh control,
but **6.0% fewer across all filters** under the combined accounting
below. No elapsed time or GPU claim. [Probe](reverse.cpp) at
`461ac4a6f`, [stdout](reverse.txt), one serial untimed CPU run.

* Rebuild the original f51 with the archived Span algorithm and require
  the prior root digest 5693529382174023232. Separately inspect 254
  transformed star boxes (3,302 control points) before building paths.
  Exactly the 29 predicted draws were removed, saving 377 input
  points and 3,005 flattened segments. Rebuild all surviving siblings.
  Audit every predicted reset against actual post-shadow globe alpha:
  212,357 exact ones. This audit is **not** the source of the mask.
* Specialize both fresh and cut atmosphere to the actual single solid
  circle. Use the same R256 crossings and source colour, one exact
  double count × ink / 256 per mask run (256 binary32 copies also
  sum exactly in double), nonzero support, precomputed ordered dots
  on fully constant windows, blue = alpha, double sums and float
  intermediate stores. Verify the *whole* fresh specialized layer
  against the ordinary four-lane control. Use the disk cut only
  in the reverse arm; poison omitted inputs and H results. Resolve
  the entire root in the normal order and compare words directly,
  not by digest.
* Source/H/V sites: 261,492 / 351,348 / 457,721 → 184,535 / 218,859 /
  245,364. H channel terms 42,720,171 → 39,187,188; V 115,004,619 →
  66,517,173. Total 157,724,790 → 105,704,361, saving **52,020,429**,
  above the conservative 48,236,364. Both still inspect 2,738 mask
  runs and perform 809,069 transposition visits and 79,279 counted
  range checks: this trial removes dot work, not support discovery.
  It clips destination intervals before iterating their taps rather
  than cutting each tap row separately. Common dense scratch remains.
* Whole-filter accounting, derived from the counters, not another run:
  restore the two sets of full 157-tap plateau windows to fresh,
  remove the two precomputed dots, and restore the fourth channel:
  4 × (157,724,790 / 3 + 157 × (170,792 + 106,577 − 2)) =
  384,486,196 ordinary atmosphere terms. This also matches the
  independent [full-grid reach counts](blank.txt) 164,216,976 +
  220,269,220. Thus fresh with the specialized atmosphere costs
  1,094,794,832 − 384,486,196 + 157,724,790 = **868,033,426**;
  after pruning, **815,944,559** = 710,240,198 other + 105,704,361.
  Just 68,438 terms of the difference are from stars. The other
  49 filters use ordinary Span in both; do not extrapolate to an
  all-specialized implementation or adaptive kernels.
* Dropping atmosphere inputs in the whole hidden disk instead of
  pulling through the halo changes **153,228** root float pixels,
  109,767 after diagnostic RGBA8 rounding, peak error 0.23856.
  Halving the finished globe's opacity while reusing the invalid
  pruning proof vs restoring the two original layers changes
  **199,684** float pixels, 199,659 rounded, peak 0.385448.
  Diagnostic bytes here use lround(255 × clamp(channel,0,1))
  on the opaque root, not an engine encode.

Reproduction inputs: `5197ba019:spikes/s1/data/W-illus.pdl`
(SHA256 e08f08051f30209be7bedce2ab30d30f245d84eb816590252695fe739b0606c5),
common/{pdl.h,samples.h} and the same reference/engine.hpp line
extraction as the support arm of [probe.sh](probe.sh), in a separate
temporary include tree. Compile reverse.cpp alone, C++20 -O2
-ffp-contract=off -Wall -Wextra with that reference directory as
-iquote; assertions enabled, REF_THREADS=1, W-illus path as the
only argument. The compiler warned that Q in the pinned add_curve
may be uninitialized; the helper fills 0 through degree inclusive
before using them for degree 2 or 3. No helper was changed.
This exact fixture relies on the pinned shape, group, opacity,
clip, filter and ordering proof above; it is not a general recognizer.
