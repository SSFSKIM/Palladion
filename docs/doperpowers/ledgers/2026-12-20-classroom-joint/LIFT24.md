# Can an edit repair both exposure rates and the opening query?

Yes on the frozen illustration trajectory change, 35 → 105 on
frame 200. **Retain the right original for each job.** The eight
midpoints serve the preview; 24 serve the final. Neither determines
the true opening labels. This is one 1080p Screen edit, not a
continuing cache or a proof for arbitrary packages.

## What survived the edit

[First run](lift24.counts) at `ee5aa497c`, using the same two
packages as [the original row test](../2026-12-21-lift-rows.md).
A is the old shot, B the edit. Retire the A evaluator before
loading B. Keep only the two integrated colour planes, labels,
view and checks, and 292,804 B of support including one digest
and 25 bounds per ordinal. No old geometry or old strips are
needed for B. Both stages preflight all 25 instants (opening,
eight centres, sixteen sides). The preview precedes side raster,
**not** all side evaluation: finding the union requires even
late-only changes, including expanding the changed strokes.

For the edit, compare ordered draws including entity at all slots.
Gather old and new extents of changed ordinals, including strokes
after expansion. Add unchanged draws from the current package
whose bounds at that pose intersect the union. Sweep selected
rows, preserve order and hidden contacts, pack the same ordered
64×4 tiles even if now empty. [Compare the two side programs to
their own centre](REFINE.md#compare-each-new-sample-to-its-own-preview-pose)
on the compact raster. Gather picks separately at the opening.

| Frame 200 | Cold A | Repair B |
|---|---:|---:|
| Per-draw signatures examined across poses | 55,425 | 55,425 |
| Draws expanded / strokes | 55,425 / 29,600 | 900 / 275 |
| Path resource bytes requested | 39,216 | 242,600 |
| Segments / packed commands | 3,501,626 / 1,154,007 | 93,050 / 62,365 |
| Pilot / additional display pixel solves | 2,517,486 / 2,573,411 | 224,626 / 231,180 |
| Opening sites | 2,073,600 | 138,240 |
| Pilot bank / replay peak B | 41,590,648 / 48,472,902 | 2,233,432 / 4,616,576 |

Only 24 of 2,217 ordinals changed. Their supports covered 474
tiles before and after, but not the same tiles: the union covered
540, including 66 departures and 66 arrivals. Repair gathered
600 mover and 300 overlap draw-poses. It still built 25 programs,
swept 2,350 row-poses, emitted 85,990 commands before packing and
wrote 3,429 explicit empty headers. Cold A and repair B are different
versions, **not** a timing ratio or two ways of rendering B. The
fresh verifier separately paid for 33 full programs per version.

Both images for both packages matched fresh stock colour bits,
rounded bytes and every opening label. Three ways to get that wrong:

* Using only new bounds leaves 8,816 stale rounded final pixels
  and 5,967 stale picks on the departures.
* Replacing the previous final with the revised preview outside
  the union changes 156,393 continuous pixel triples where the edit
  itself changes nothing.
* Of 77,947 changed picks, **3,304** had identical continuous colour
  at both rates. A colour-difference mask cannot select pick repairs.

## Keeping an old preview is a trade

The first run copied all 107,827,200 B of A planes to form B and
scattered 7,188,480 B over those copies. This cost is distinct from
the RGB8 pictures at the recipient. Keep A24 and apply A24→B8 then
B8→B24: 216,342 + 67,602 B in full-frame colour comparisons.
Keeping A8 too allows comparisons only in the damaged tiles for
A8→B8 and A24→B24. The first message shrinks to 170,015 B, but
the second **grows** to 173,619 B. A24 is the wrong predictor
for the changed region even though it is perfect outside it.

A receiver retaining A24 can reconstruct A8 using a 68,418 B
inverse correction instead of keeping a 6,220,800 B uncompressed
second image between edits. Restoring it still copies another full
image during repair. The trial validates this chain separately
with its own donor receipt. All comparisons here exclude the
common opening update: 288,144 B for compressed explicit address
and new label pairs, more than either individual colour update.

## Publish and transmit a sparse revision

[Second run](lift24-sparse.counts) at `3a8f83c59`. Keep the 540
tiles of B in compact order: 7,188,480 B total new image storage,
not a second set of full planes. A 16,280 B view maps addresses
to these replacements or their matching A plane. Delivery reads
that view directly. Only the independent verifier constructs
full-resolution B planes, using a forward scatter and checking
every logical element against the view. The support, solve counts,
full-frame verification hashes, damage and old-only witnesses
matched the first run. Peak process RSS before audit fell from
410,756 to 316,136 KiB. This removes the producer's full-plane
copy, not storage of A or the recipient's decoded pictures.

For picks, group adjacent changes to the same entity within a
row. Across consecutive rows with equal run counts, predict
position, length and owner from the corresponding preceding run.
Of 3,436 runs, 2,431 used prediction. The packet went from
**288,144 to 4,012 B** under the same Zstd1-or-literal rule. The
recipient needs the exact old labels but no damage mask. The
full 8,294,400 B donor hash at each end, staging copy and two
parses remain. All 77,947 updates, including 17,799 clears, and
all unchanged labels were verified.

For colour, **use two sources for the final**. First update the
restored A8 to B8. Then start from A24, copy B8 into the affected
tiles, and send only their B8→B24 corrections. The 183 B selector
binds both receipts and includes the compressed tile mask. It
induces a 414,720 B copy. The 29,636 B correction modifies 20,831
pixels, as opposed to 43,572 if refining B8 over the whole screen.

| Receiver strategy | Preview incl. picks B | Both incl. picks B |
|---|---:|---:|
| Keep A24, transition through B8 | 220,354 | 287,956 |
| Keep both, correct rates independently | 174,027 | 347,646 |
| Restore A8, then select between B8 and A24 | 174,027 | 203,846 |
| Only request B24 from A24 | — | 177,631 |

The earlier 68,418 B inverse packet must already be local in the
third case. Sending it too makes 272,264 B. The probe retains A24
while copying 6,220,800 B each for the restored preview and a
working final. Wire size is not memory use. These are isolated
packets in one trusted job; no persistent format, general
concurrency contract or production playback assumption follows.

Reproduce with `pq-lift24 palladiond pld-ir` on the indicated
private pin and `perf/c11/pq_incremental/n1/lift24.py` under the
[Linux guard](HOLDOUT.md#reproduction-and-limits). The script
rebuilds both SDK inputs and checks their package identities.
The original eight-left keys establish a changed job; they do
not stand in for the actual midpoint or opening comparisons.

## Keep one current generation through a second edit

[Resident test](lift24-chain.counts) at `eb7522c5a`, same target,
`lift24.py --chain`. The second edit sets lift to 70. At each edit,
the planner uses new snapshots and current support, **not** previous
snapshots, full decoded planes or an earlier repair. Construct a successor
by retaining the unchanged 2,193 ordinal records and replacing the
other 24 signatures and their 600 bounds with those obtained during
damage discovery. It still writes and checks a full 292,644 B record
array. This is independent of the stored pictures: even an invisible
edit that changes no tile can change the support.

Each of the 8,100 tile slots owns its current preview, final and
opening labels. Store the display channels as float words after a
bitwise round-trip check, predict the final from the pilot, shuffle
bytes and choose Zstd1 or literal per tile. Before swapping any slot,
decode **all** staged replacements and verify every submitted word.
The incumbent generation remains intact on an invalid late value.
The caller binds the package plus a separate support key within this
fixed frame and preset. The check is not a general persistent key or
a concurrency mechanism.

| Lift | Replaced tiles | New payload B | Superseded payload B | Store incl. directory and allocation slack B | Total incl. support and binding B |
|---:|---:|---:|---:|---:|---:|
| 35 | 8,100 | 5,701,067 | 0 | 6,201,640 | 6,494,900 |
| 105 | 540 | 703,562 | 734,246 | 6,171,256 | 6,464,516 |
| 70 | 508 | 711,908 | 701,834 | 6,181,544 | 6,474,804 |

These are retained bytes after candidate destruction, not peak RSS.
A fair uncompressed baseline already narrows the same exact colour
words to float: 58,060,800 B for both rates and labels, not the
107,827,200 B of the widened verification buffers. The compact
store trades an extra encode and decode of all inserted tiles for
lower residency. The second repair read its 6,762,496 B of compact
input planes twice, for packing and verification. It retained
7,592 slots without decoding their payloads during replacement.

The verifier separately visits **every** slot of each sealed
generation, rebuilds the 55,425 bounds and all signatures against
full stock lists, and compares full images and labels with an
independent dense evaluation. The verifier's full decoded outputs
and evaluator expire before the next edit. The six images and
three opening planes matched, including unchanged A and B hashes
from the sparse delivery run. Full verification also checks the
viewer's decoded RGB8 pictures and opening plane against the store
at all three stages. The process high-water mark of 505,020 KiB
includes the audits. The largest named store transaction alone
used 7,168,192 B, excluding caller buffers and allocator internals.

### Do storage and delivery work together?

**Yes for this ordered CPU job.** Before rendering the sixteen new
side poses, restore just the selected pilot and owner records, send
the preview and pick updates and apply them at a separate in-memory
viewer. After side raster, check and install all resident replacements,
then refine the viewer from the two sources. The producer keeps
three packet receipts (96 B, within the binding). It never uses
the viewer's decoded planes as its cache. The viewer retains
20,736,184 B, including both RGB8 rates and the label plane.

| State | Prior payload read B | Preview RGB / owner B | Selector / final correction B | Total wire B |
|---|---:|---:|---:|---:|
| Original | 0 | 512,765 / 114,577 | 0 / 68,382 | 695,724 |
| First edit | 734,246 | 170,015 / 4,012 | 183 / 29,636 | 203,846 |
| Second edit | 701,834 | 150,987 / 4,429 | 185 / 29,614 | 185,215 |

For the edit reads, the seven-word layout costs a full tile decode
even to obtain just the pilot and labels: 3,870,720 then 3,641,344 B.
The second edit needed fewer tiles but a larger label update and a
larger replacement payload. No estimate here assumes constant bytes
per dirty tile. The recipient updates its prior final in place,
copying 414,720 then 390,144 RGB8 bytes from the revised previews.
Ordered receipt chaining replaces full-plane label hashing per edit.
There is no retry, restart, packet reordering or concurrent-reader
claim. Selection is for this sampled Screen exposure, not an
unsampled continuous bound.

The earlier store-only control passed all dense checks but
yielded the guest at the closing priority check (status 77).
The integrated run above exited cleanly and matched all six
earlier image hashes, owner hashes and fresh support checks.

## Four frames resident together

[Window test](lift24-window.counts), `c355d0127`, same target and
guard with `lift24.py --window`. Keep **all four** positions alive.
One evaluator per package updates A in presentation order, then B
as 201,198,200,199 and C as 200,201,199,198. Every position binds
its package **and** frame, including the selector, labels and colour
packets. A frame's preview reaches the viewer before its side
raster. The window is complete only after all four final updates.
No concurrent or atomic multi-frame swap is implied.

| Window | Replaced tile-frames / 32,400 | Pilot + additional solves | Segments incl. opening | Producer retained B | Total wire B |
|---|---:|---:|---:|---:|---:|
| A | 32,400 | 10,061,080 + 10,301,810 | 14,007,273 | 25,986,352 | 2,791,111 |
| B | 2,049 | 889,761 + 934,658 | 368,397 | 25,894,496 | 832,208 |
| C | 1,927 | 892,689 + 930,647 | 368,397 | 25,922,480 | 762,051 |

The last edit touched fewer tiles, but pilot work actually grew.
Both edits still expand changed geometry at 25 instants per frame.
The first edit read 2,930,545 compressed donor bytes and sent
683,915 B preview colour, 15,305 B labels and 132,988 B refinement
including selectors. The second read 2,830,539 B and sent 612,610,
16,874 and 132,567 B respectively. The four full decoded viewers
held another 82,944,800 B. Peak RSS including audit was 583,608 KiB.
These are four adjacent exposures on one moving shot, not a
long-running memory bound, a transport timing or four independent
wins that can be multiplied.

After each complete window, reopen and check in presentation
order. All 24 images and 12 opening planes were exact. Frame 200
also reproduced the single-position hashes. All 44 misrouted
packets, including independently relabelled selectors with renewed
checksums, were refused before mutation. The first run hard-coded
200 in some diagnostic rows despite using the right render times.
This receipt is from the corrected run. All 24 image and owner
hashes matched across the two runs, and the replay counters now
identify the actual frame even when requests arrive out of order.

## Scrub with one decoded viewer

**Park cold positions, not the one being edited.** The [four-frame
trial](lift24-park.counts) at `3c1719c75` uses the same packages,
orders and guards with `lift24.py --park`. For measurement, it parks
even the latest frame after each completed publication. The measured
active case keeps that frame's cold copy while viewing it.

| State | Four parked B | One also decoded B | Seek codec peak B | Edit parking codec peak B |
|---|---:|---:|---:|---:|
| A | 2,793,031 | 23,529,031 | 23,981,653 | 40,619,012 |
| B | 2,780,870 | 23,516,870 | 23,967,654 | 40,617,622 |
| C | 2,784,321 | 23,520,321 | 23,971,560 | 40,610,836 |

Compare 82,944,800 B continuously decoded. The last two columns
include other parked positions and named codec buffers, not the
producer, live transport scratch or full-frame auditor. Process peak
including all audits was 538,376 KiB. Producer payloads and wire
sizes did not change; allocator capacities varied slightly.

Each [local record](../../../../perf/c11/pq_incremental/n1/lift24_park.h)
is independent: absolute RGB8 pilot, correction to its own final,
absolute opening labels. Retain the three live receipts, **not** the
local packet tails, as the next edit's donor identity. Verify the
three decoded hashes before any swap. Each round seeks 201,200,199,
198,201,198. Read-only seeks discard decoded planes without encoding
or sending; only a new edit consumes its donor record. All 24 image
comparisons, opening labels and live packet bills matched the
unparked run, including 44 wrong-frame refusals. The cold path
also rejected 48 foreign-frame or stale-receipt restores.

This trades memory for real work. Twelve parks encoded 176,277,050
raw bytes and copied 8,352,462 compact bytes. Eighteen seeks plus
eight edit restores read 18,080,467 compact bytes, decoded 381,923,100
raw bytes and hashed 539,136,000 plain bytes. Do not infer lower
latency. A hot edit should not pay this full-plane round trip just
to change a small region.

## Update a parked window without decoding an image

**Keep colour changes relative to the original preview, not a chain
of prior frames.** This is a second option for positions edited
while offscreen. [Fold](../../../../perf/c11/pq_incremental/n1/lift24_fold.h)
retains the first compressed absolute pilot and labels. On later
packets, [per-tile state](../../../../perf/c11/pq_incremental/n1/lift24_fold_tiles.h)
composes modular pilot deltas and overwrites pick spans, including
zero. The final is relative to the current pilot. A selector replaces
*every* covered correction tile, including a completely empty new
correction. Untouched tiles keep their final differences. At most
one pilot/label page and one correction page per tile, independent
of revision count. A restored label can still occupy an override:
returning to A does not imply the original storage size.

[Seven-window tour](lift24-fold.counts), `7e95f7b4c`, same target
and guards with `lift24.py --fold`. Run both directions of all
three transitions. The folded receiver sees only live packets,
never the producer's selection or the decoded viewer. Keep the
original viewer as a separate oracle. Each round seeks backwards
and revisits the ends as in the parking test.

| State | Wire B | Folded retained B | Update peak B | Seek peak B |
|---|---:|---:|---:|---:|
| A cold | 2,791,111 | 3,945,888 | 11,505,163 | 24,682,560 |
| B | 832,208 | 5,130,400 | 6,745,808 | 25,867,072 |
| C | 762,051 | 4,939,584 | 6,859,724 | 25,676,256 |
| A | 772,298 | 4,078,496 | 6,237,616 | 24,815,168 |
| C | 768,194 | 4,939,648 | 6,381,008 | 25,676,320 |
| B | 762,044 | 5,137,328 | 6,828,496 | 25,874,000 |
| A | 836,172 | 4,078,080 | 6,610,032 | 24,814,752 |

The peaks include the other three receivers, not the borrowed input
packet allocations (at most 302,097 B per noncold call), oracle,
SDK, producer or audit. Process peak including all checks was
600,912 KiB. Across six revisions, 4,732,967 wire bytes expanded
into 7,721,999 B of update bodies. No full donor was decoded or
encoded **for an update**. Tile processing still read 4,331,850 B
of old page payload and wrote 6,357,112 B. Viewing the result
requires actual reconstruction: the 42 scrubs alone read
26,249,251 B of compressed anchors before applying the pages.
Prefer whole-frame parking for cold untouched positions. The
extra retention here buys local work when edits keep arriving.

After each preview and each final, independently decode the
receiver for audit. All 56 publications plus 42 scrub reads matched
the original viewer's available planes and receipts. The first
visit to each (frame, version) also compared to a fresh dense SDK
solve. All 16 later frame visits matched those same continuous
pilot, final, owner and support digests. The earlier 24 dense
receipts and the first three windows' live delivery bills agreed
across runs. The live oracle refused 108 wrong-frame routes;
separate folded controls exercised 13 refusals, empty corrections,
explicit clears and repeated page replacement. Still an ordered
reliable link, not concurrent mutation or a recovery protocol.
