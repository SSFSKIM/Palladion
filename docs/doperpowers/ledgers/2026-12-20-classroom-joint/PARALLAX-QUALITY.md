# Synchronized shutters with an actual translating eye

Private CPU comparison on the [same SDK clock and panel](TIME-QUALITY.md).
Run `parallax-quality CLOCK < room.txt`. Keep the credited NovaZeeke
Japanese Classroom via Benedikt Bitterli, CC BY 3.0, the conversion's
licence and the AgX notice. No renderer or preset change.

**Intervention.** Keep the chair, basis, focal length and principal
point fixed. Move the eye laterally so the calibrated facet point
follows exactly the earlier projected path. Only at its depth does
that screen displacement hold. Check all 256 anchor projections,
independent area and lane witnesses, a real background reveal and
refusal of the previous integer-shift reuse before comparing colour.

**What is held equal.** The [driver](parallax-quality.cpp) recomputes
visibility, transmitted centroids, All lighting and ordered runs at
each requested backdrop tick. 8mixed advances only the backdrop by
half a step versus 8left; 8mid advances Screen as well. The other
schedules are 16, 32 and 64 synchronized midpoints. No 128-left
backdrop render. The same 64mid support defines the rail, crossing
and boundary groups for every comparison. Clear requires a blank
Constant Screen across all 128 input instants. Jump masks use the
union, so a clear-rail jump requires both exposures clear. Only
full-panel scores have the same fixed population as the sensor trial.

**Coverage and contrast.** A rail observation requires normalized
transmitted share above 1e−9, not a centre or lane hit. The mean
and maximum exposure diagnostics multiply that share by the remaining
packed Screen transmission before reducing over ticks; they are not
post-film colour contributions. An absent peak slot is −1; slots
index the 128-tick backdrop grid. The extrema diagnostic counts
strict horizontal peaks and troughs per interior rounded channel.
Lost means absent or opposite polarity at the same site; an opposite
also counts as new. Same-sign halving is reported separately.

**Eye versus sampling.** `eyeTerm frozen-live` changes only the
view vector at the same moving centroids, using the eye at the
boundary between frames. The diagnostic recomputes the live response
and checks ordered light bits before substitution. `interaction` is
that bias minus its value at 64mid. Subtract this signed interaction
from `frozen-frozen64` to obtain the live schedule difference.
`viewTerm` separately isolates instantaneous versus grouped film
conversion. Neither subtraction applies to RMS. The 64mid
comparator is finite; two frames show one jump, not sustained shimmer.

## Result: carry the current eye through the whole solve

[Measured at `5236b7cb2`](parallax.counts). The target followed
its prescribed path to within 1.14e−12 pixels at all 256 ticks.
Moving the eye **1.907 mm** between openings shifted the calibrated
chair point six pixels, but a wall or object behind it moved only
2.942 pixels. That point was occluded at the first opening: the
nearer hit was 0.558 m in front. All twelve shifted lane IDs agreed
near the target while **all twelve depths changed** and the rail's
area across three pixels increased by 0.174 pixel. A cache keyed
only by that integer screen displacement and those labels would be
wrong. The rigid sensor rule accepted all 192 expected shifted cases
in its original domain and rejected every corresponding eye move.

Use a common clock for the overlay and the backdrop. On the 101
sites where a transmitted rail met an overlay boundary, advancing
only the backdrop reduced jump RMS from 7.321 to 7.230, while
centring both reduced it to **0.421**. On the 430 clear rail sites
the two midpoint-backdrop alternatives agreed. Jump differences
are against 64mid with the *moving* view in all rows.

| Clock | Full-panel RMS | Peak code | Pixels off by >1 | Missed rail observations / 625 | Lost / new horizontal extrema |
|---|---:|---:|---:|---:|---:|
| 8 left | 11.463 | 77.52 | 988 | 7 | 102 / 400 |
| 8 backdrop only centred | 8.042 | 30.64 | 858 | 20 | 89 / 248 |
| 8 centred | 1.045 | 6.03 | 242 | 5 | 14 / 184 |
| 16 centred | .300 | 2.65 | 18 | 2 | 7 / 1 |
| 32 centred | .171 | 1.84 | 7 | 1 | 1 / 2 |

The last two columns sum both endpoint diagnostics, not jumps.
Sixteen samples removed most spurious peaks but did not eliminate
misses. The remaining one observation missed at 32 does not set
a sampling bound.

**Freezing the shading eye is a different error from undersampling.**
Even at 64mid it changed the jump by 1.572 codes RMS with a peak of
8.16 and 232 pixel jumps off by more than one rounded code. This
held support, centroid positions, oriented normals, visibility and
film grouping fixed. Increasing the sample rate cannot stand in for
checking the view dependence of cached lighting.

Rebuild CLOCK and FRESH1 as in the [mixed clock
recipe](../2026-12-21-lift-rows.md#mixed-shutter-clock-compare-actual-instants).
Verify the exact CLOCK digest recorded in the receipt. Use the
[credited room staging](../2026-12-20-classroom-ink/README.md#coordinator-reproduction)
and the same strict clang++-20 flags for this driver. The producer
and independent packet check precede playback. No execution-time
comparison or native preset change.

## What can stay fixed while the eye moves?

Cache face normals and sun terms and the material response independent
of view, **not** the shaded pixel. Keep the raw side test, actual
centroid ray and ordered weight of every owner. Under this fixed World
and analytic rig, dark owners need only their material fill after the
side test. Lit owners still use the current view. The [candidate](parallax-exact-light.h)
feeds the ordinary grouped resolve only after all nine double fields,
including target and gain, match the independent All result bit for bit.

[New diagnostics](parallax-exact.counts), `69d94d71b`, same CLOCK and
recipe. All 306 score lines reproduced unchanged. Across six schedules
and two frames, 237,621 visible samples (22,599 boundary) yielded
287,091 ordered owners. All paid for rays, side tests and two table
lookups. With cold tables per frame and schedule, only 84 face builds,
12 material builds and 24 sun-side Smith square roots were needed.
256,996 dark owners used fill. All 30,095 lit owners paid for GGX.
At 64mid alone that split was 121,262 dark and 14,178 lit. This panel
contains neither sky nor the edited eraser; the eraser and table
collisions are exercised synthetically.

Keep the 12,152 B candidate separate from the 26,648 B opportunity
audit. The latter probed a 256-slot table keyed by exact face and
ray bits, indexed by pixel. **Zero hits** in 30,095 reads, with
27,719 evictions. Discard that table here. This is not an upper bound
on reuse for other access orders or scenes, or a wall-time result.

## Integrating a moving glint within a pixel

**A better spatial lighting sample does not buy a shorter shutter
schedule on this panel.** At 64mid, one shading point per owner
(All) missed 108 rounded frame-to-frame changes relative to Fine.
Integrating just lit metal with three nodes per triangle (litQ2)
matched every rounded endpoint and jump. At 8mid that also held
against Fine at **8mid**, but not against Fine at **64mid**.

[Conditional light trial](curvature.counts), `266df716c`, same room,
CLOCK and guard. Compile [parallax-curvature.cpp](parallax-curvature.cpp)
instead of parallax-quality.cpp; same arguments. Keep the original
owner weights, overlay transmission, current view, packed-state runs
and film transform. Retain polygons for every visible site, not just
overlay boundaries; compare the underlying cuts to stock. Vary only
the base radiance. [Fine](parallax-curvature-light.h) uses four
seven-node child rules per triangle. A separate 4×4 tensor rule
agreed to within 2.41e−7 continuous codes on endpoint and jump
values. They share the same reconstructed domains.

| Jump comparison, 1,440 sites | RMS codes | Peak | Different rounded jumps | Off by >1 |
|---|---:|---:|---:|---:|
| All8 − Fine8 | .07227 | .37401 | 108 | 0 |
| litQ2₈ − Fine8 | .000111 | .00105 | 0 | 0 |
| All64 − Fine64 | .07218 | .38181 | 108 | 0 |
| litQ2₆₄ − Fine64 | .000113 | .00118 | 0 | 0 |
| All8 − Fine64 | 1.04776 | 5.69265 | 893 | 253 |
| litQ2₈ − Fine64 | 1.04528 | 6.02511 | 891 | 244 |

At the lower rate, switching from All to litQ2 improved 35 rounded
jumps but worsened 21 against Fine64. Even Fine8 differed from
Fine64 on 891 jumps. Against the original All64, All8 reproduced
the earlier 4718.66019236311 jump SSE. This separates the larger
temporal error from the smaller spatial one.

At 64mid only 1,569 of 14,178 lit owners were on a Screen boundary.
A boundary-only rule would miss most of the work that matters.
litQ2 used 106,830 node shades (13,053 at 8mid) in addition to the
anchors. These are not the total cost: the diagnostic also retained
all polygons, checked the dark-side gate, subdivided transmitted
fragments, and ran independent light and geometry controls. No
production setting or exact reuse claim.

Raw owner sets matched across the two support calculations. Small
fragments still had large *relative* discrepancies: the conservative
perturbation test could not exclude a change to a pre-film double
in 6 steps at 8mid and 46 at 64mid (largest input radius 1.11e−11).
Those are not observed code changes. The rounded matches above are
observations on the chosen domains, not an absolute support proof.

## Discover candidates over the eye path

Use the entire eye box to rule out faces, **not** to predict depth
or final ownership. The [path trial](parallax-geometry.h) keeps 73
faces (4,424 B plan) and projects them at the actual pose. Test
rounded extrema on the original rectangle before omitting a constant
gate. Keep the original gate order for crossings and compute current
planes, depth order, winding and conditional moments. Unsupported
requests take the stock path.

[Receipt](parallax-path.counts), `59289c40b`, same six schedules,
including a cold build for each frame and schedule. Across 272 poses
no fallback was used. All 176,404 ordered span events, 14,898 cached
planes including losing rivals, 391,680 cells and 123,383 retained
vertices passed the stock differential. The original 306 score lines
and the exact-light counters were unchanged. Separate controls force
three fallbacks and check the 149,760 B cell output even when the
Screen is entirely opaque.

At 64mid across both frames, including both builds, projection dot
products fell from 835,308 to 103,464, cross products from 64,848
to 27,749 and row gates from 2,131,514 to 1,124,015. Count the extra
68,329 gate bounds, 184,320 grid checks and 9,344 face entries read.
The front end still feeds 659,677 local depth dots, 490,643 clipping
pairs and 242,886 splits. These are separate types of work, not a
combined speedup. Stock and additional discovery in the receipt
are audits, not work silently omitted on a fallback.

## Refine the moving scene without reshading the preview

**Retain linear light before grouping, not the displayed preview.**
At the same physical midpoint we can reuse that response exactly,
even when a different neighbouring Screen word splits the old run.
At a new time neither matching Screen nor matching surface ID is a
lighting proof. The [consumer](parallax-refine.cpp) computes eight
midpoints, publishes the pilot, then shades only the remaining
sixteen instants. It replays the centre responses and original
Screen states in timestamp order through a new unbroken 24-step
resolve. Illumination and the [swept plan](parallax-geometry.h) start
cold per exposure and survive the two passes.

[Two-frame receipt](parallax-refine.counts), `a5e65ccd4`. A separate
48-left SDK grid is necessary: most 24mid instants do not occur on
the 128-left clock. The eight centres are slots 6j+3 on the new
grid, the final all odd slots. All 46,080 shared site records
(including 23,040 pilot records) agreed on packed Screen, owners
and transmission fields. No synthesized or interpolated records.
Both streams were already bound and decoded before the preview;
this measures **backdrop** refinement, not progressive delivery of
the Screen packet or latency to first display.

| Across both frames | Visible site-poses | Weighted owners | Lit GGX calls | Film views per colour |
|---|---:|---:|---:|---:|
| Preview | 14,016 | 16,848 | 1,742 | 3,081 |
| Additional work for final | 28,015 | 33,884 | 3,488 | 5,614 |
| Independent final alone | 42,031 | 50,732 | 5,230 | 5,614 |

The final uses **all** its film views. No second centre discovery or
shading, but 1,009,152 B of centre writes and as many reads, plus
23,040 centre state rereads. Retained lights peaked at 574,024 B for
one exposure; the run array used another 529,920 B. The new packet
was 327,692 B, decoded to 7,437,240 B. Keep the 128-left reference
and stock geometry audits out of the candidate bill. All four outputs
matched independent chronological All solves on all 1,440 sites,
including both base and edit, linear and continuous display bits.

### Exact reuse versus a change of lighting rule

On this crop the frame-jump RMS against All64 fell from 1.0451 at
8mid to .1635 at 24mid, with 242 → 6 jumps off by more than a
rounded code. The two independent drivers reproduced all six All
scores (two endpoints and jump, two rates). The additional clock
also reproduced the previous 312 curvature scores for 8 and 64.

[Selective integration](parallax-curvature-light.h) instead implements
the **different** litQ2 policy. It checks the ordinary visibility
cuts, retains selected constant-region polygons and all necessary
boundary pieces, and partitions only selected supports. At 24mid it
matched full litQ2 on all nine response fields at 42,031 visible
site-poses. The positive partition used 13,042 rather than 111,963
triangles, 8,649 rather than 71,433 splits. Still pay for 50,732
anchor evaluations, 182,008 corner dots, and 39,126 quadrature
samples. This is a separate experiment: no combined efficiency
claim with the chronological pilot replay.

Against Fine24, All24 changed 106 rounded jumps; litQ2 changed none
(continuous peak .00118). Against Fine64, switching All24 to litQ2
improved 89 jumps and worsened 11; RMS .17863 → .16352. Both still
missed six jumps by more than one code. The support caveat remains:
15 step perturbations unresolved at 24mid, no raw ID mismatches.
This is a reason to test spatial and temporal integration together,
not a guarantee that 24 beats 32 or a reason to change presets.

### Reproduce the nested cut

Under the same Linux CPU guard and original credited room staging,
build `pq-beam-clock48` alongside `pq-beam-clock`, `pq-beam-revision`,
`palladiond` and `pld-ir`. Use separate fresh `PLD_CUT_EXPORT`
directories. In the second one prefix both `beam_clock.py` calls
with `--nested`, including `--nested --verify CLOCK FRESH1` with
the absolute ordered paths. Compare both FRESH1 files, check both
CLOCK hashes against the receipts, then run `parallax-refine` and
`parallax-curvature` built separately with the strict flags above.
Both receive the 128-left CLOCK path first and the 48-left CLOCK
path second, with the same room on stdin.

## Finish both previews before complementary realization

The [split trial](parallax-stream.counts) at `f2db44864` removes
the predecoded Screen requirement of the preceding experiment.
The [producer](../../../../cpp/media/tests/delivery/beam_clock.cpp)
obtains both SDK timestamp grids first. The
[consumer](parallax-refine.cpp) requests only the centres, resolves
both 8mid images in memory, **then** requests the sides. The call
is synchronous. At `splitReady` the SIDES file does not exist and
none of its 32 poses have been realized, expanded or rasterized.
This is a CPU publication point, not display timing.

| Two exposures | Poses | Snapshot B | Stock segments | Screen packet B | Decoded Screen B |
|---|---:|---:|---:|---:|---:|
| Centres | 16 | 4,210,808 | 2,241,237 | 86,447 | 1,239,360 |
| Sides | 32 | 8,420,920 | 4,482,497 | 136,378 | 2,479,048 |
| Fresh 48-left control | 96 | 25,262,760 | 13,447,439 | 327,692 | 7,437,240 |

The two preview light banks retain 1,009,664 B together. The
222,825 B split stream carries only the requested 24mid records,
not all 48 left edges. This is not a codec comparison on identical
input. In particular it **does not carry opening picks**. The
16 complementary slots per frame are not a 16mid exposure.

All four images compared bitwise to independent chronological
resolves on the split input. That alone would miss a shared
source error. After sealing both files, regenerate the dense SDK
input under the separate 16-versus-8 grouping test. The launcher
requires direct agreement on all 69,120 records and 10,005 signed
edges. Swapping the packets was refused. Independent 48-left and
128-left SHA-256s, all six scores and both nested work bills
matched the preceding run.

At this pin add `pq-beam-stream` to the previous build. Use
`beam_clock.py --nested --stream < room.txt` instead of the
48-left generation command, with the same separate fresh export.
The driver uses the checkout as the playback working directory
for the pinned AgX files. Check the ordinary 128-left job separately.
For the explicit swapped negative pass SIDES before CENTRES to
`pq-beam-stream check-split CLOCK CENTRES SIDES` in the nested export.

## An interactive panel from a cold request

**Send the viewer the resolved image and frame-start selections.**
Keep the heavier Screen records only where a consumer must compute
the mixed result. The [end-to-end trial](parallax-panel.counts)
at `99950ebb7` includes both receivers, synchronously in one CPU
process, for the 16×90 panel in frames 200 and 201. The first
publication includes real picks. No old picture is needed.

1. Take one separate SDK snapshot at each true frame opening.
   Cull conservatively over whole stock tiles, compute the labels
   and seal the [opening packet](../../../../perf/c11/pq_incremental/n1/beam_open_stream.h).
2. Realize only the eight colour centres per frame. The
   [cold gate](PREVIEW.md#cold-close-up-before-the-first-edit) keeps
   whole paths and touching draws. Raster and transmission use the
   same live segments. At the moving eye, compute tagged picks and
   resolve both previews. Decode and verify each viewer's image and
   picks **before requesting the other sixteen poses**.
3. Gather the remaining times using the same gate. Resolve again with
   the retained linear pilot responses. Send a modular RGB8 correction
   bound to the opening-tag receipt, itself bound to the pilot.

| Both exposures | Full display preparation | Panel preparation |
|---|---:|---:|
| Display draws submitted | 106,416 | 240 |
| Segments, centres | 2,241,237 | 13,026 |
| Segments, sides | 4,482,497 | 26,058 |
| Extra display draws flattened for transmission | 106,416 | 0 |

The [full preparation](parallax-stream.counts) did not compute
opening picks. Add two snapshots (526,960 B), two expanded opening
strokes and 599 opening segments to the panel arm. Display selection
still reads all 106,416 draw descriptions, performs 425,664 corner
tests and decodes 12,631,728 B of display snapshots. The two display
packets were byte-identical across preparations. The dense CLOCK48
audit matched all 69,120 records, 10,005 edges and 2,880 labels.
These are CPU work counts for a tiny crop, not a full-frame speedup.

### What the viewer received

| Both frames together | Into the mixed renderer | Into the RGB8 viewer |
|---|---:|---:|
| Opening selection | 281 B | 516 B |
| Preview colour inputs or result | 86,447 B | 4,536 B |
| Additional colour inputs or correction | 136,378 B | 1,861 B |

The columns serve different consumers. The first opening contains
Screen labels only. The second contains **tagged** Screen or 3D
selections. The [viewer](parallax-display.h) cannot relight, move
the camera or recover continuous RGB. It holds 23,248 B for both
frames. The sender retains 8,704 B of RGB donors and receipts.
All 5,760 RGB8 pixels across the two rates and both frames and all
opening picks round-tripped. Foreign previews and stale corrections
were refused. The 6,913 B viewer total excludes a network protocol,
audio and the intermediate Screen handoff.

### Opening is neither a centre nor a colour test

[Read Screen first](parallax-pick.h). On 1,423 sites its label
decided the pick. On the other 1,457, query the actual opening eye
at lane zero. The grouped traversal used 14,296 triangle tests and
102,152 sign dots, compared to 223,237 triangle tests for independent
nearest queries on those same rays. All tags and queried depths
matched the four-lane rebuild. Substituting the first midpoint for
Screen alone would change 47 picks, the eye alone 89 and both 136.
Another 1,368 queried rays kept the triangle but changed depth.
No midpoint colour or ownership shortcut was used.

Reproduce as in the preceding section at this pin. Verify with
`beam_clock.py --nested --stream --verify` on the same fresh export;
the manifest now binds CENTRES.open, CENTRES, SIDES and the stream
binary in addition to CLOCK and FRESH1. The deliberate negative
check supplies CENTRES again in place of SIDES. The signed edge
packet, selection and display tests remain private, with no preset,
device or production protocol change.

### Reject before materializing the draw list

The gate itself still built a full draw vector and a parallel tag
array, only to discard almost everything. Move the same reach test
into the [pinned bridge](../../../../perf/c11/pq_incremental/n1/motion.cmake)
before appending a descriptor. Keep validation, path lookup, full
tile coverage and admitted order. This is restricted to cold
requests; other motion trials still need the unfiltered ordinal.

[Integrated and legacy controls](parallax-admit.counts),
`da8871013`, same mixed stream job and a separate fresh
`beam_eight.py --panel` plus `--panel --verify`. Peak bytes of
draw-vector capacity per opening fell from 229,824 to 672, per
centre group from 1,835,456 to 3,808 and per side group from
3,670,464 to 7,392. New peaks include old and new buffers during
growth. The separate tag arrays (2,241 / 17,928 / 35,856 B)
are gone. These are not whole-process peaks: input snapshots,
paths, retained lighting and resolve state still exist.

All three mixed packet hashes and the viewer bills were unchanged.
Both older eight-step packets reproduced the original hashes as
well. The gate still visits every input draw and performs the same
corner and tight tests. Further reduction in snapshot work needs
selection before the existing snapshot boundary, not another
layout of the survivors.
