# Before strips: which shutter rows have one immutable overlay?

**Compare ordered draw values after filtering by possible strip row.**
Don't compare an unordered bag; don't require one common subsequence
for the entire screen. For insertions and value edits, trim equal
ends and mark only the unmatched intervals first. For reorders, an
endpoint sweep can prove much more without visiting each overlap.
This is a producer-side source proof, not a measured renderer change.

Boundary: `92bf9b86a:cpp/render/frame/tests/frame_test.cpp:302–355`
marks the hull of all tails after a common prefix, refusing headers,
strokes and non-line tails. Its `regions/composite.h:16–18` wants the
**complete packed colour/opacity record** equal at each pixel across
all poses outside one interval. No constancy of the backdrop, other
pixels, IDs or strip storage is implied. Tier0 and scene references
below are to **60a36a37b**. The probe is not in that main tree.

## Local order, not an opaque suffix rule

Use a valid immutable frame description pinned through use, a single
extent, frame size, mode, pattern, tolerance, wide width, arithmetic
and backend path for the shutter. Compare every later element to
the opening one, union exceptions, including disappearances and
returns. Equal validated step hashes need no further comparison.
An absent overlay is an empty sequence; never turn errors, unknown
producers or unverified input into absence. Keep all ordinary validity,
resource, capacity and refusal checks. This proof concerns successful
resolves, not a shortcut around those checks.

1. For a differing step compare full **effective** Draw2 encodings,
   in order and with multiplicity. Use `cpp/scene/src/compose.cpp:
   composed_draw` for InView under its own header; omit only the
   suppressed strokes, not a tiny positive paint. Direct and Own
   ignore the header. Respect effective transform, scene-unit map,
   width, style, fill rule, geometry kind and content, straight
   colour and opacity. `leaf4.cpp:66–99` encodes these without entity;
   compare length and bytes, trusting the same verified geometry
   hashes as N1. A dictionary hash isn't a match. No cheap public
   per-draw digest is assumed. A shared list under a different header
   isn't a match either. The earlier [header result](shadow.md) concerns
   whole-section replay, not equality of individual rows.
2. Give each value an interval of possible **four-pixel strip rows**,
   using the same interval at every occurrence. A valid unbounded
   token (e.g. a stroke with no outline bound) gets the entire raster.
   This doesn't force failure when it remains in the same order.
3. Delete from each list only the tokens outside their interval at
   that row. If the remaining ordered sequences are equal, certify
   the **whole row**. Otherwise mark it. A coarse interval can only
   lose opportunities: equal tokens have the same true row program,
   so the same further deletions would give the true lists. An equal
   suffix or any monotone common subsequence is consequently safe to
   leave unbounded while marking **all** other supports on both sides.
   Matching occurrences may change absolute source and paint ordinal.

Why this works for Hybrid64: `cpp/render/tier0/src/strips.cpp:162–211,
517–560` builds each draw independently, then classifies the row from
**all** its participants before emission. Equal filtered lists imply
the same per-draw geometry, segment order, row pieces and touched
4×4 counts (including saturation). This fixes both the per-tile
class and the analytic-vs-mask choice (lines 281–315,384–387).
The entire horizontal row is retained: no lost offscreen winding,
gap fill, horizontal edge or non-emitting contact. Packed offsets
and paint indices may move but still fetch the same ordered ops,
coverage and non-ID paints. Thus the pixel loop has the same
arithmetic, fragment overflow choices and sample order
(`resolve.cpp:143–220`; `shaders/tier0/tier0_resolve_common.slang:
268–335`). No integer translation equivalence or blend reassociation.
Always compute opening IDs from the current opening labels. Changing
only those labels requires no general colour history.

**Not safe:** dropping changed earlier tokens on the grounds that
the identical suffix starts with a full opaque cover. The archived
[hidden-edge witness](hidden.md) has a covered edge at x=102 that
switches the later fractional edge in the same 4×4 cell. Removing
it changed 6,912 RGB8 pixels over 96 comparisons despite identical
point alpha and IDs ([counts](hidden.tsv)). This is not a new Y5
census. Classification precedes the opaque reset. Also, a common
suffix isn't a license to compare rounded prefix means.

One direct Y5 counterexample follows from that fixture at k=0,
pixel (100,60). In [Film::front](hidden.cpp) the cover has red
1/8, the foreground red 7/8 starts at x=100+11/32. Alone this
edge takes analytic coverage: round(255 × 21/32) = 167. The hidden
rectangle's x=102 edge forces a mask: 42 of 64 S1 x positions
are above 44/128, none tied (`tier0/src/pattern.cpp:kS1X`).
The red results are approximately 0.61617647 vs exactly 0.6171875,
over two half spacings apart here. The latter's covered/uncovered
fixed colours and mean are exact. An identical opaque suffix and
identical pick are therefore insufficient even for **stored halves**.

## Bound generated fills, including curves, without flattening

For a generated non-stroked Path32, transform **all** points,
including Bézier controls, with the exact Tier0 float matrix
`view_px * affine(effective.transform)` and its apply operation
(`tier0/src/overlay.cpp:92–94,137–163`). Use the existing Bounds
accumulation; no reassociation or contraction. Empty valid path:
empty interval. Nonfinite or uncertain placement: full height or
decline. With R = ceil(height/4), HA = 4R, define q(y) as
floor_clamped(y,−1,HA) >> 2 per strips.cpp:54–59. Take
[max(0,q(minY)), min(R,q(maxY)+1)), empty when reversed. The high
end **includes** the bucket at an exact seam. Clip the last strip's
pixels to height, not its proof to a prematurely rounded-down height.

The key fact is implementation-specific. `cpp/curve/src/flatten.cpp:
128–185` grows bb from transformed Move, Line, Quad and Cubic input
points, **not** the flattened samples. Close uses the stored start.
`bucket_all` bounds the very insertion into row_items by this bb,
even if an evaluated curve sample could round past a control bound.
No ideal convex-hull or numerical error claim is needed. This proof
must be rechecked if the bucketer changes. Don't sum independent
subpath boxes in place of that whole draw bound. For resource fills
without trustworthy points and all strokes use full height initially:
the centreline is not the stroke ([miter counterexample](reach.md)).
A stable resource or stroke needn't be decoded just to prove a match.

## Cheap cases and the endpoint sweep

Use pairwise comparison with step zero. Handle a broadcast once.
First remove exact common prefix and **non-overlapping** common
suffix. Identical ends filter identically and concatenate back on
both sides, even with duplicates. For equal-length remainders a
single zip can retain every equal slot and OR both intervals of
each mismatch. This is safe even if the apparent replacements
were a permutation. With d mismatches, at most 2d bounds and
interval marks; no bounds for the other records. A one-sided
remainder costs just its inserted/deleted intervals. An adjacent
exchange of two exact tokens costs only the **intersection** of
their intervals: either token alone projects in unchanged order.
For a separated swap also account for everything crossed.

When the cheap union is broad, **replace**, don't accumulate, that
pair's estimate with a finer proof before OR into the shutter mask.
Never remove a row marked by a different step. For the general pair:

* Group by full encoded value, retaining source and destination
  indices in increasing order within each group. Pair the j-th
  occurrence on each side. An excess occurrence remains unmatched.
  Intern the interval **once per value** over both lists. If a
  budget, resource lookup or other uncertainty gives different
  precision, use the hull for *all* copies (full wins), or abandon
  the refinement. Don't mix stale narrow events with widened ones.
  The cheap zip can use the same conservative rule independently.
* Bucket starts and exclusive ends by strip row. An unmatched token
  contributes to a live unmatched count. A matched pair contributes
  one active item keyed by source ordinal with destination ordinal
  as value. Keep these in a balanced ordered set. Track the number
  of adjacent decreasing destination pairs. On insertion between
  neighbors remove their old comparison and add the two new ones;
  on deletion do the reverse. Missing neighbors contribute nothing.
  A pair with empty support contributes no events. Process every
  removal and insertion at a row **before** testing that row.
* Dirty iff unmatched count or descent count is nonzero. A row with
  neither has an increasing bijection and thus equal projected values.
  Conversely, all occurrences of the same value enter and leave
  together. If projected values agree, multiplicities agree there
  and the j-th active occurrence is the original j-th occurrence of
  that value. Rank pairing must therefore be increasing. This is
  exact for the conservative token projection, not necessary for
  equal Y5. For example A,B,A → A,A,B with both A copies active:
  destination ranks in source order are 0,2,1 when B is present,
  0,1 otherwise. A,B,A → A,B has a remaining unmatched A everywhere
  A can occur. A last-index dictionary loses that distinction.

For m,n residual lengths, p matched pairs and u=m+n−2p excess
occurrences, at most 2(p+u) events, 6p adjacency comparisons and
O(p) live nodes. Deterministic sorting by bounded encoding and
ordinal, then ordered updates: O((m+n) log(2+m+n) + R + V), V the
number of transformed controls inspected, plus the initial linear
encoding/composition work. Linear scratch plus R buckets. No list
rebuilt 540 times, no inversion enumeration, no sequence hash.
If desired, matched items greater in destination rank than every
predecessor and smaller than every successor (prefix max/suffix
min over matches) can never be in a descent after filtering.
Leave such a value full-height without looking up geometry when
all its copies qualify. A work limit
can always return the cheap mask or full general, never a partial
sweep. This saves no actual strip build unless another consumer
uses the proof to skip it.

## Decisive source fixtures

Device-space coordinates; use frame_size = (3840,2160), Direct
identity placement and the inverse unit-scale view mapping for input
points. A and B are generated rectangles x=64..512 with red and blue
straight primaries respectively, alpha 1/2, opacity 1. S is a common
unchanged narrow stroke away from these rectangles, e.g. from
(1000,1800) to (1100,1800), width 2. Keep
its support unknown. Use eight steps alternating the two orders,
or one interior swap with return. These are **derived** cases, not
a run of the frame test.

* A y=0..1087, B y=1080..2159. [A,B,S] → [B,A,S] gives intervals
  [0,272), [270,540) in strips. Only [270,272) can invert: **eight
  rows [1080,1088)**, even after 8-row rounding. Mandatory witness
  (128,1081): both cover it fully, so premultiplied RGB changes
  (.25,0,.5) → (.5,0,.25) and mean and four point opacities are
  .75. All are exact halves. The prefix test refuses S. Trimming
  S alone still gives full height. Even a longest global common
  subsequence marking unpaired supports leaves at least 1,080 rows.
  At the private consumer's `composite.cpp:236–243,267–275` one
  interval means 32 × 3840 × (2160 + 8) = **266,403,840 B**, versus
  ≥398,131,200 B for that subsequence or 530,841,600 B general.
  Not a reservation or timing. No change to frame submission.
* Move B's top to 1088: no simultaneous active row, so **zero**
  exceptions. The consumer at that pin rejects an empty interval;
  don't infer single_run from a multi-step list. A deliberately
  enlarged valid interval such as [0,8) is conservative if a consumer
  needs one. Move A's bottom to exactly 1088 too: include strip 272,
  even if a horizontal edge has zero visible coverage there.
* [S,A] → [A,S] with S full-height unknown: only A's interval
  can invert. [A,S] → [A′,S] moving just the rectangle: mark the
  union of both placements. The common stroke is harmless **outside**
  that union, even when translucent. Header-only movement of an
  InView A is the same test after composing; identical list bytes
  alone are insufficient. A disappearing stroke without a certified
  interval makes the whole proof general.

**Decision:** promote equal ends, sparse zip and the adjacent-swap
intersection first. The endpoint sweep is the bounded alternative
for broader interleavings, not a reason to scan all geometry on a
tiny change. The first oracle should try the interior swap, duplicates,
header-driven disappearance and the hidden-edge negative against
fresh packed records at every unmarked pixel. The earlier
[ordered edit study](order.md) needed an old image and one global
monotone map; neither is required to certify these shutter rows.
