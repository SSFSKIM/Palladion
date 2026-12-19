# Producer follow-through: splice whole prepared strip rows

**Reuse the opening program's isolated rows, not its pixels.** In
the [same captured math groups](cubic.md) a fixed part of the
ordered prefix never even shares a Tier0 bucket with another draw.
Reuse can start before path conversion and preserve the ordinary
strip layout, current picks and complete dense writes. A proof of
unchanged Y5 alone would not justify this. The private
[producer](packets.h) and [fresh comparison](packets.cpp) now
implement this case. **Source only, not built or run.** The numbers
below are still archive-derived expectations, not test results.

## What actually skips work in the prototype

A serial Replay owns the builder's row scratch for one group. It
discovers the bottom contiguous run of nonempty row buckets after
a successful cold preparation, **not** by knowing which archive,
position or rows to expect. The buckets are populated for every
row between a draw's first and last, so no participating draw can
straddle the empty row immediately above this run. Retain every
participant, its paint and rank, the total segment count and the
exact non-ID scene encoding through the last participant. In this
fixture that is 32 × 81 = 2,592 encoded bytes and 23 × 48 = 1,104
paint bytes, plus ranks, containers and existing builder scratch.

Only live Direct generated fills in the fixed lift are eligible.
On an exact prefix match omit those participants **before** the
snapshot bridge. Prepare and flatten the remaining list only.
Restore the full current palette by reverse scatter, rebind the
saved paints' current entity values, and restore the command ranks
of the other items. Check their actual row buckets before consuming
anything from the donor. Even a non-emitting contact forces a full
stock rebuild and cache reset. A key miss makes a new cold seed;
unsupported inputs go to stock without populating a seed. Errors
propagate. Calls must be serial; reset between jobs.

Unlike the slice alternative below, the implementation leaves the
reused RowOut objects in place and calls process_row only outside
the band. The SHA-pinned **stock assembly** runs on all rows and
recomputes every absolute offset and list. Saved segments count
towards output stats, not actual new flatten work. The private row
scratch is not the production shared pool. No graph, output form,
shader or external picking change.

The comparison uses a separate full description bridge and linked
stock builder on every position, checking same_content, paint bytes
and all non-time stats. It includes forward and reverse relocation,
zero-ID overwrite, an empty remainder, collision, eviction, changed
prefix, inactive paint and empty-list controls. Only the label
control also resolves pixels. The archive-derived workload counts
are assertions, not a substitute for the full strip comparison.

When CPU execution is available, use the [private CMake include](README.md#replay),
build target `pq-packets` serially and run
`build/release/bin/pq-packets "$capture"` with the pinned
[W-math input](cubic.md#replay-all-15-groups). Require exit zero
before interpreting any rows. Columns: position, hit, skipped draws,
converted draws, converted points, newly flattened segments, executed
draw-row visits, reused rows, reused logical row bytes (entries,
command and coverage arrays; not capacity). The full-capture driver
rejects any stock fallback. Its private sweep counter does not see
inside the stock fallback used by the separate negative controls.

## A boundary already present in the capture

For the live Direct lift of 5197ba019 W-math at 1920×1080:

* All 105 opening/later comparisons in the 15 groups have exactly
  32 equal leading draws. Original nodes 9 through 31 are 23 of these,
  with 424 verbs and 1,142 points. Their control y extrema are 924.75
  and 955.5938110351562. Every other node in the file ends by 904.5.
  No need to prove horizontal closure, even for curves: actual
  `row_items` membership is clamped by this **whole draw** control
  range. These 23 draws occupy only four-row strips [231,239),
  i.e. pixels [924,956); all others are outside. The previously
  derived 8-row union also misses the entire band.
* All 2,337 paths have a first segment with different endpoints.
  Under this identity placement none is empty after flattening.
  Thus `floor(maxY/4) − floor(minY/4) + 1` per active draw counts
  the actual `process_row` draw visits here, **not** nonempty
  commands or crossings. Sum over each live group opacity bit in
  the file at every position. For the 23 nodes the counts in
  order are 1,8,2,8,2,8,8,8,8,8,8,1,8,2,8,2,8,8,8,8,8,8,8
  (146 total). Keep duplicated values and zero-command participants.
* Group-local lifetime. Assume all eight distinct sections are
  demanded and a successful first preparation is available before
  the other seven. No credit across groups. 15 cold sections,
  105 opportunities, eight rows per opportunity, 30 wide headers
  per row. The host still constructs **all** 972,000 headers.
  The following columns count actual input sizes times the stated
  opportunities, not CPU measurements of the alternative.

| Work | Fresh 120 | Isolated packet | Removed |
|---|---:|---:|---:|
| Live draws sent to path conversion and flattening | 8,814 | 6,399 | 2,415 |
| Control points supplied to those stages | 602,268 | 482,358 | 119,910 |
| Draw-row sweeps | 83,919 | 68,589 | 15,330 |

So 27.4% fewer draw preparations, 19.9% fewer input points, 18.3%
fewer sweeps. Not 27.4% fewer segments, no stroke-expansion credit
(the archive has fills), and no fewer scene descriptions. In
particular no need for another device slot or an older rendered
frame. If only q sections in a group actually need fresh strips,
the most the packet can save is max(0,q−1) × (23,1142,146).
An already served colour hit is not a new demand. Never build a
donor just to make the figures work; if another worker is still
producing it, decline rather than adding a wait or dependency.

## How to keep the existing output

At d4507e353 `cpp/render/tier0/src/strips.cpp:96–112,162–211,
517–597,625–672`, each RowOut has its own command and coverage
vectors and nonempty entries. Only assembly adds the row's bases.
The narrow opportunity is **between** preparation and that assembly:

1. At the first demanded build retain the control row intervals,
   active paint ranks and segment counts of eligible generated prefix
   fills. Require the same validated rendering context, resources,
   geometry and exact ordered non-ID values. Keep the same active
   ranks; a count of equal strokes or equal command bounds is not
   enough. A matching length doesn't imply equal inputs. Treat an
   unknown interval as touching every row. Cache no failures.
2. Select a consecutive row range disjoint from the unproved draws
   of **both** sections. Only skip an equal draw's preparation if
   **all** of its possible rows are in the reusable range. At this
   capture a bottom range separated from the rest suffices. In
   general use the already established bound of the residual lists
   and the donor's prefix intervals: don't rescan all skipped paths
   to establish the same bound. An equal draw crossing the cut
   still needs ordinary preparation on the other side. No horizontal
   edge omission or clipping of contours. No inference from command
   emptiness. Keep validity and size refusals on the current inputs.
3. Reserve *every* current active paint slot even where geometry
   is skipped; maintain the stock zero-alpha and empty-path filters,
   upper limit and the paint ranks of ordinary items. Rebind current
   labels, including zero, using [the ordinal rule](shadow.md). In
   stock `prepare` construction of Item and Paint is coupled; simply
   passing a shortened DisplayList renumbers later commands.
   The reusable program includes both lists' classification, not
   just colour bytes. No reuse of a step's entire mutable palette.
4. Keep row-local slices of the already owned successful strips.
   For a contiguous band retain command and data start/end offsets
   from assembly, so even an empty first or last row is well-defined.
   Four u32 boundaries cost 16 B under the stock indexing limits.
   Reuse relative command payload offsets unchanged. Reconstruct
   each **nonempty** header with its command start and data base
   translated by the respective new band-base deltas (checked wide
   arithmetic, command starts in commands, data in u32). Keep
   zero headers zero. Restore complexity, assemble both full lists
   in current tile order, count the skipped segments and row stats
   exactly once. Don't cache a pointer into builder scratch.
   Preserve current cost counts, limits and the normal full pack
   (`c16551c37:cpp/render/overlay2d/src/frame_data.cpp:25–65`).
   Reuse only while the immutable donor is pinned. Restrict this
   example to its one successful producer epoch and partition.

This **still copies** the row slices and writes 240 headers per
reuse. Besides boundaries, account for per-draw ranks, bounds and
counts, retained stats and the donor's full lifetime. If caching
separately, a conservative payload ceiling for this particular band
is 121,856 B plus 3,840 B headers: applying the [guard](cubic.md)
to each draw and summing inclusive four-column cells × four-row
visits gives 896 incidences. At most one command (2 words) plus
one four-column mask (32 words) per incidence; span merging only
reduces the bound. This uses the X proof only for the **cost**
ceiling. The reuse decision above depends only on Y. Avoid retaining
a whole additional section for these bytes. The existing full
stream upload and every Y5 store remain charged.

## A small falsifier for the splice

[Two duplicate label nodes](cubic_labels.tsv) are the original
W-math nodes 9 and 20: both **must** be present, in that order.
Use the [blink fixture's](cubic.md) lift, solid white (paint 0),
opacity 1, entities 10 and 21. Both are confined to strip 235.
Append the blink node 2296 after them in the middle step only.
This is a constructed three-pose extraction, not three unmodified
frames. Paint order puts the blink last, but its smaller y puts
its **storage** first. Thus a hot splice of strip 235 must relocate
the command and data bases despite unchanged ranks 0 and 1.
An oracle comparing colours alone can miss either stale IDs or
a missing duplicate. Compare the complete fresh arrays and
`same_content` plus current IDs and fresh resolve, including
opening (190,941), whose position-zero sample is inside both
white draws and should return 21. Relabel the second to zero
in a new opening and require zero there. Also move the blink
into strip 235: it must reject that row **even if it misses
the white glyph horizontally**. Discarding the donor or starting
with the middle first must never require a previous-frame build.

**Where writes could actually disappear:** the paired local fold
reads held pixels only at the last step (and opening IDs separately).
With a fixed view that makes 105 × 1920 × 32 × 16 = 103,219,200 B
of earlier Y5 stores in this band alone unobserved by that reader.
This is not permission to omit them: a complete published product,
another reader, export or a graph whole-write requirement still
needs them. Don't take this saving on the compatible producer path.
