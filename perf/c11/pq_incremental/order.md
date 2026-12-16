# Resynchronizing partial edits

Measurement follow-on to the [4 MiB support book](book.md), not a relabeling
of its first survey. The old policy keeps only common ends across a change
in draw count and assumes fixed slots for equal counts. One insertion and
one deletion can therefore invalidate every draw in between even when the
inserted and deleted foreground elements are tiny.

094d61fb5 retains an exact common suffix. For the remaining left-to-right
scan, an unequal entity is a reason to **look** up to eight slots ahead
on either side for an exact draw, not proof of a match. At the first
full match classify the skipped elements on that side as changed. At
no match classify both elements as changed and advance both. Every
successful comparison advances both indices strictly. Thus the paired
slots form a monotone, one-to-one common subsequence. Dirty **every**
other old and new support. Missing a longer subsequence can cost work
but can't admit reuse outside the proof. At most one failed suffix
test plus 17 × min(old count, new count) comparisons including matches;
an inline draw comparison can still examine all its bytes.

An insertion before and removal after a full-size static background
failed on the prior policy. The new control preserves this foreground
ordering and matches fresh resolved pixels. At 1080 this recovered all
355 previous extent refusals on the physics walk revision. Compared to
the initial c33f1adb8 pass over the same Linux inputs:

* 925 / 925 changed non-holds are local. 497,885 vs 3,632,412 output
  cells (7,492,500 dense); 18,126 clears. 27,078 vs 112,137 current
  expansions (89,931 dense, the earlier count included wasted attempts).
  15,113,162 vs 20,060,318 segments (23,101,782 dense). The gap between
  tile and geometry savings remains.
* Draw comparisons increase from 47,557 to 91,264. Recap and tetrahedron
  also ran end to end at this pin; neither gained any avoided writes.
  Recap comparisons rose from 60,296 to 124,656. See [counts](order.tsv).
  The same checked-source caveat applies: each newly local result needs an
  old source, where the old fallback didn't.

### Full preparation option

f48b0849e adds a separate switch. Default false still refuses all-selected.
With `PQ_PACK_FULL=1` (trailing `pack_full=true` in SupportBook::patch),
when at least one slot is unchanged but **every** potentially visible
support is selected, still offer the compact output for at most 1/4 of
the grid and never exceed the 4,096-cell capacity. Every selected draw
must still be prepared in this case. Keep this counter separate. An
all-changed scene still declines immediately. The control required both
the ordinary refusal and a checked pixel-identical override under the
switch. This variant also includes the new matching policy.

### Combined result, 1080p

[Joined counts](joined.tsv), same 16 development pairs, same two-pass
order and both original and revision key streams as [before](book.md).
Use f48b0849e with `PQ_SUPPORT_BYTES=4194304 PQ_PACK_FULL=1`, commands 0 0,
joined-NAME.log, and book_totals.py with label joined and --full-prep.
The reducer's --routes and --details exports let an independent consumer
join both keys, decisions and per-position CPU counts without retaining
a dump of real packages here.

11,326 changed positions: 3,002 adjacent revision holds, 8,127 local,
3 no damage, 194 dense refusals. These are **not** free whole-film
repeats. A caller skipping entire unchanged cuts must have the previous
revision output available before taking a hold. 680 of the locals use
the all-selected switch (650 standing_wave, 30 tetrahedron). The first
policy had 1,229 refusals. Every patch's resolve program matched fresh
in the complete replay. No upstream decision used the verification result.

* With a checked source supplied, **4,960,878 / 67,424,400** wide-cell
  writes (92.6% fewer), 28,758 clears. 36,561,025 / 105,714,935 segments,
  131,687 / 957,244 new draw expansions including failed work. No old
  list preparation. At 384 bytes/cell this models 1,904,977,152 bytes of
  new NV12 readback; not the cost of producing an actual file.
* Charge the cold originals and the numbers are 122,313,678 / 184,777,200
  cells (33.8% fewer), 206,916,531 / 276,070,441 segments (25.0% fewer)
  and 1,877,258 / 2,702,815 expansions (30.5% fewer).
* Same storage and validation counts, **more** comparisons (1,004,933 vs
  889,793) and gathered bytes (80,441,580 vs 62,225,204). Still regenerated
  182,908,056 old snapshot bytes; 956,131 reads and 11,091,544 row probes.
  In standing_wave writes fell to 2,333,766 / 9,396,000 from 6,887,562,
  but it builds the same 11,157,526 segments as before. The decoder has
  more old positions to supply. Never infer throughput from these counts.
* Physics 612..629 is the **first maximum-refusal 18-position window**
  aligned to six frames (17 refusals under c33f1adb8, 18 local now),
  selected after seeing results. Not an independent or representative
  sample. New counts: 565,573,578,581,502,547,547,551,515,523,535,537,
  553,567,569,574,575,624. Sum 10,016. The delivery lead reports at
  6d13f4688 that all counts and decoded hashes matched on the software
  Vulkan RGBA8–FFV1 path, with 10,256,384 bytes of new readback but
  149,299,200 still decoded and piped. This is a file control, not timing.

### Native 4K pressure

[Four complete pairs](joined4k.tsv), same pin and settings except 2160
height, joined4k label. The support uses the same bytes as 1080. Physics
still admits all 925 changes after holds: 1,742,469 / 29,970,000 cells,
plus 35,737,200 on each cold original side. But standing_wave now runs
into the single-strip limit during marking of **old** support 595 times;
it writes 20,788,118 / 37,584,000 cells plus 45,846,000 original. Recap
360,802 / 10,562,400 plus 25,142,400, vertex_form 71,596 / 3,110,400
plus 15,778,800. No extrapolation from 1080 or request for a new wire.

### One old outline on refusal, not a wider strip

5018237ed, same 4K standing_wave, same 4 MiB support cap, plus
`PQ_RESCUE=1`, reducer --rescue. This arm still requires the old evaluator.
If there's exactly one old and one new unmatched slot and the old box
**alone** exceeds strip capacity, re-expand just that old draw, verify its
box and apply [D's edge and gap proof](outline.md) to both outlines.
Decline on unsupported curves, out-of-range coordinates, exhaustion or too
many cells. No other old geometry is prepared. A thin rectangular frame
failed the capacity control before this change and passed against fresh
pixels after it. The original f48b0849e headers used by the delivery probe
remain frozen; the later rescue variant also needs the survey's Outline.

[Complete result](rescue.tsv): all 595 extent refusals recovered, one
all-changed refusal remains. 2,092,274 writes instead of 20,788,118 of
37,584,000 dense. Keep the 45,846,000 cold cells in both denominators.
Charge 595 additional old expansions **on top of** 14,615 current draw
expansions (vs 16,682 current without rescue), 21,071,326 outline units
and 63,693,556 bytes of gathered FlatBuffers. This is predominantly an
output saving: 11,198,298 / 11,720,004 segments remain and 675 admitted
positions select every potentially active draw.
