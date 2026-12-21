# Screen-only shutter work

Private CPU controls on the unedited SDK scenes. No mixed 3D and no
timing or native claim. The separate opening label does not enter
the colour runs. Use the snapshot's actual encoded float background,
not black by default. The driver must check an unchanged background
and no scene-light input across every batch of the exposure.

## Dense baseline

`3b1c43786` holdout_light.h on `78ed0847e` mirrors the signed sRGB
upload in cpp/render/regions/src/composite.cpp (double decode, float,
half, float). Precompute the ordered background additions for every
possible run length. Compare all eight binary16 words of packed
Tier-0 stock, including the four point alphas. Close a consecutive
run of m steps exactly as in motion_fold.h for eight, generalized
to share m/n. Preserve clear and opaque identities. Partial opacity
composites over encoded background before decoding. Only the final
display-linear sum is clamped, encoded and multiplied by 255, all
in float, then widened for the score. Round by adding .5f in float
before floor. The counter for differences from double rounding is
a diagnostic, not a different output mode.

A 32-byte Fold per pixel is 66,355,200 bytes for 1920×1080, plus
the frame-level backdrop table. A held interval must be proved
identical; repeat consumes its full logical duration and never
breaks a run at a batch boundary.

## Sparse 16mid

`d07bb5109` skip_light.h over `9cdf9538d`. A new Stream starts each
frame at transparent stock everywhere. The driver must resolve
every initially nonempty lane, then every unproved transition at
the original address, including erasure to zero. A changed program
can still give identical raw stock; that event advances the order
check but does not close the run. On a real split at j, the old
run receives duration j−start. The final run receives 16−start.
Thus skipped poses require neither a per-pixel visit nor a repeated
addition to an intermediate display colour.

Each 64-pixel block allocates 1,152 bytes on its first event and
768 bytes on its first split. The directory is two pointers per
block; fully populated payload plus directory on a 64-bit host is
62,726,400 bytes before the Stream object and allocator. One final
scan writes all pixels (49,766,400 bytes). Never-submitted lanes
share one blank result. Counters price logical field transfers;
not included are cache effects, directory pointer traffic, allocator
overhead, and upstream proof and strip data. Input bytes may be
register handoff, not memory writes. Physical overflow work is a
separate resolver quantity.

## Lower bound on what event skipping can save

`678a5c12e:docs/doperpowers/ledgers/2026-12-20-classroom-joint/holdout.counts`,
two frames per scene. In illustration 116 the dense 16mid stream
has 7,351,725 runs including 208 point-only splits. In linearity
522 it has 4,403,419 including 202 point-only splits. Even if
every hold is proved, nonclear closures for 16mid vs 8mid remain
5,212,889 vs 3,708,258 and 300,918 vs 211,000 respectively.
Of these, partial over operations are 793,158 vs 425,077 and
234,967 vs 147,356. This cut skips repeated resolution, not those
transfers. Compare logical exposures, actual submitted pixels,
proof cost, resident state and closed-run work separately.

## Five held-out pairs: share the scalar transfers first

Sparse receipt `c65a55524:docs/doperpowers/ledgers/2026-12-20-classroom-joint/skip.counts`;
dense receipt `96cb00bed`, same directory, `holdout-full.counts`.
All ten sparse frames matched all 6,220,800 continuous channel
values bitwise per frame, all P6 bytes and all opening labels.
The next prices are **estimates from the counters**, not a run.

For these Screen-only exposures, up to sixteen repeated copies
of a finite binary16 linear background sum exactly in binary32
(at most 11+4 significant bits). Dividing by the run length thus
returns the same component. Compute its encoded value once. Keep
the packed split test including all four point alphas; share only
the colour arithmetic **after** deciding run boundaries.

For an opaque run or a partial run over black, lookup by the raw
half colour word h alone. A multi-run pixel uses D[h] = float
sRGB decode of that half, followed by the original ordered share
and add. A single run covering all sixteen steps can instead use
C[h] = float encode(clamp(D[h])) × 255.f, **not** half × 255.
Clear uses the background. Two lazy float tables over 0…0x3c00
inclusive need 122,888 bytes, including a negative sentinel in
each unfilled slot. At most 15,361 fills per table per pair. Use
the same scalar functions, rounding and compilation settings.
Keep the direct path for out-of-domain words, nonblack partial
over and final encode after multiple runs. Do not narrow a final
linear sum to address the table.

Pair counts in order: illustration 116, linearity 522, standing
wave 158 and 640, illustration 11. Before the word-range guard:

* Eligible nonclear RGB runs: 4,419,731; 300,918; 97,685; 155,854;
  1,965,280. Three 4-byte lookups per run cost 53.04, 3.61, 1.17,
  1.87 and 23.58 MB of logical reads before fills. A terminal hit
  reads C instead of D; constructing a new C entry also reads D.
* Touched unsplit pixels = 4,147,200 − sum(neverSubmitted) −
  sum(finalSumRead_B)/12. Of these, at least 1,504,184; 267,163;
  131,223; 247,643; 2,600,190 can take C or blank. The two
  nonblack cases subtract **all** partial runs conservatively.

These figures cannot predict branch, locality or timing costs.
Neither the 99,532,800 output bytes per pair nor any proof or
strip construction is removed. No unique key count was recorded
for arbitrary composites; a larger dictionary needs new evidence.

The opt-in `5f637b9c3` arm over `90daf1fe1` shares one HalfLight
per pair. `skipHalf` charges the extra D reads on C misses and
keeps table allocation separate from each Stream. For the same
submitted stream, let O and P count opaque and partial closures,
U and M count touched unsplit and split pixels, and F count
physical frames. Before sharing, the scalar code calls 3(O+P)
decodes and 3(P+U+M+F) encodes (including the shared blank).
After sharing, scalarDecodes counts D fills plus fallback decodes;
scalarEncodes counts C fills, direct final channels and six per
physical frame for the background and blank. Count scalar function
invocations, not pow instructions: dark channels use a linear leg.
If whole frames are suppressed, compare against the same physical
frames before attributing any savings to the tables.

## Progressive eight to twenty-four

Independent arm `1f26817c8` refine_light.h over `aed398401`. At
24-midpoint indices 3j+1, the time fraction (6j+3)/48 equals
(2j+1)/16. Check the actual SDK ticks before reuse. Keep **packed
stock**, not just the eight-step average: either new neighbour
can split a run, including a change to a point alpha alone.

Each pixel has one byte of change bits relative to the preceding
pilot pose (initially transparent). Bit zero saves the first
nonblank tuple if present at opening pilot time. The seven higher
bits suffice to detect any difference from the first tuple. To
read pose j, find the last set bit through j, then count earlier
events in its 64-pixel word and add the word's initial rank. A
literal is sixteen bytes, **including resets to zero**. No prior
raw slab is needed. At full HD, the index is 5,216,400 bytes on
a 64-bit host plus 65,536 bytes per allocated literal page.

The selected subset has a 518,400-byte 4×4 rank map and one Fold
plus order cursor per selected pixel. Incoming ordinal 2j emits
the new sample 3j and the saved 3j+1. Ordinal 2j+1 emits 3j+2.
Use the stock float share m/24 and sequential closures. Copy
unselected output from the pilot and leave opening picks alone.
Peak accounting excludes external images, masks, SDK buffers
and allocator overhead. `rankRead_B` charges the bit word and
base index per materialized literal; it is not cache traffic.

If f of the pixels refine, then absent held-step sharing the
requested colour resolves per pixel are 8+16f, below dense
sixteen only for f<1/2. Logical fold inputs are **8+24f**, and
the number of nonlinear transfers depends on run closures. This
is a different policy, not a speed guarantee or a proof of dense
24mid equivalence. The controls include a flash between pilot
times in an unselected 4×4 block; missing it is intentional.
