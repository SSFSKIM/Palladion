# Stock mixed edits beyond the reflection panel

For the next consumer, see [opaque routing and actual RGB8 delivery](OPAQUE.md).
The counts below refer to the earlier pinned revisions.

**Use request density to decide which work to skip.** Empty-row
rejection removed most of the dispersed discovery work. It saved no
row visits in a contiguous window. Conversely the tiny AgX table
that did well in the [moving-eye panel](PANEL-STUDY.md) hit rarely
on dispersed sites and never in this window. Do not infer a time
ratio or a general view-cache recommendation.

The [standalone CPU consumer](scatter.cpp) uses the same
[compact chain](COMPACT.md) population twice: first one deterministic
address per 128 display pixels spread across 1920×1080, then a
contiguous 180×90 window. Each has 16,200 sites. Use the original
eight Screen steps at 200 and 201 paired by index with Classroom
59 and 60, and lane zero at the opening. These **are not** the
synchronized moving-eye midpoints. The real SDK lift values are
35 → 105 → 70. Each edit replays both material colours on every
affected eight-step endpoint; an unchanged half needs no playback.

## Hold the picture fixed

For each of six publications, verify all 259,200 Screen records and
32,400 endpoints after the last seal. Compare all 12 binary64 fields
(continuous RGB and display-linear RGB for two materials), tagged picks,
exact adjacent masks and the ordered signed fan inputs. Every emitted
event must also match a separate ranked grid *before* consumption,
not merely lead to the same final answer. Compare the nine light
fields at each visible site and every issued opening ID and depth.
Fresh pictures use the original geometry dispatch and shading, all
addresses, and all four scalar opening rays. Audit snapshots and
the reference work are not part of the proposed route.

## Row and ray work

Use a separate [row directory](scatter-row.h) per nonempty pose.
Transpose the requested sites by column within each 64-row band.
A face's original projected x extent now selects a bit set of
occupied y values. Process just those rows in order. Before testing
individual rows, a bound can certify a gate always passes over the
original rectangle. Do not tighten the endpoints used by the other
gates: that can change rounding. This leaves span order, depth
comparisons and the local aperture solver alone.

The [opening solver](scatter-pick.h) sees only actual uncovered
requests not already known from the previous tag. Group by longer
screen axis into packets of at most 16 actual rays. Bound packets
against the existing hierarchy, then keep exact ray-specific leaf
entry, near/far, ordinal and depth semantics. A common strict sign
rejection can avoid an individual triangle test. Charge those sign
tests and packet setup separately.

| Work over all three publications | Dispersed: previous → trial | Window: previous → trial |
|---|---:|---:|
| Triangle rows entering gates | 12,380,230 → 2,119,780 | 34,560 → 34,560 |
| Individual row gate tests | 58,809,697 → 5,765,356 | 138,240 → 56,160 |
| Additional constant-pass bounds | 457,910 | 1,920 |
| Rank calls including scatter | 22,941,837 → 3,308,973 | 128,246 → 128,246 |
| Ordered events, unchanged | 572,276 | 15,336 |
| Opening requests, unchanged | 17,140 | 10,164 |
| Ray boxes including packet and leaf checks | 9,255,622 → 1,884,582 | 6,515,066 → 781,496 |
| Exact ray triangle tests | 2,205,178 → 280,806 | 1,420,736 → 31,576 |
| Additional sign dots | 1,078,822 | 524,462 |

In the dispersed case, transpose construction read 8,967,548 and
wrote 3,181,286 logical bytes. Probing read 14,660,481 B. In the
window, those three costs were 624,632 / 605,992 / 747,040 B.
The [adaptive follow-up](scatter-adaptive.counts) kept the bounds
but walked occupied rows when at least one in 64 cells in the request
bounding box was occupied. All 48 window grids took the walk: 34,560
row visits, no transpose construction or probes. All 48 dispersed
grids still transposed. Gate, rank and event counts matched the table.
This removes the directory cost, not the row reads or temporary masks.
[Retaining the immutable window](RIBBON.md) is another option under
a fixed camera schedule.

## Lighting and storage

The [face and material cache](scatter-light.h) retains fixed normal,
sun and surface terms, not a previous response to a different ray.
On dispersed addresses, 178,701 side tests needed 45,741 face builds.
59,261 metal hits and six eraser hits exercised paths absent on the
window. The trial still evaluated all 139,456 lit GGX responses on
the dispersed set and 94,453 in the window. Shared channels or
material sums must diverge before, not after, a differing addition.

The [film](scatter-film.h) keeps one slot per endpoint. Shared paint
collisions get a private tuple. Allocate sums and closed prefixes on
demand; fork the second material before its first differing addition.
On dispersed frame 200 cold, film capacity fell from 2,851,200 to
836,888 B, including the trial cache. The base view counts transfer
poorly: just 1,878 hits on 20,218 requests dispersed; zero on 20,150
in the window. Matching the second material to the first is a
separate benefit, not a base hit.

Stop probing a frame when the first 64 base lookups all miss. This
preserved every dispersed hit and reduced the window to 384 probes
(19,766 bypasses). Logical window key comparisons fell from 481,296
to 6,912 B and entry writes from 967,200 to 18,432 B. **No window
view transforms were removed:** the bypass still evaluates AgX,
including any distinct second material. Late repeats after a unique
prefix would lose hits, not precision. This is a heuristic for the
CPU study, not a measured timing crossover.

The [resident picture](scatter-picture.h) interns exact RGB triples
in fixed pages. Shared values have stable handles; the last user frees
a slot without relocating or relinking other sites. Keep wide pick IDs
and a distinct material in an extension when needed. The [replay input](scatter-source.h)
instead stages raw transitions with a separate boundary mask and
ordered edge payload. Opening labels can explicitly clear. Full tap
words survive when the binary shortcut is inapplicable.

| Capacity, bytes | Dispersed A / B / C | Window A / B / C |
|---|---:|---:|
| Temporary replay batch | 932,768 / 84,480 / 82,368 | 916,384 / 1,096,608 / 883,616 |
| Picture including palette slack | 634,264 / 634,264 / 634,264 | 547,720 / 562,056 / 562,056 |
| Compressed source + picture | 1,271,585 / 1,267,876 / 1,270,792 | 1,368,376 / 1,426,799 / 1,390,449 |

Cold dispersed decode had been 13,107,968 B; the old cold picture
was 738,440 B. These are separate components; the table does not
add packets, geometry, ray queues, shared room, driver arrays or
verification. Source construction reads one indexed body at a time.
The two active batches replayed 1,413 then 1,145 dispersed endpoints
versus 25,027 then 20,995 in the window.

## Do not decode an entire edit before staging it

The first attempt moved most transient memory to the **input**
of the new batch. On the first window edit the caller held a
13,142,112 B expanded delta. Instead, [visit changed records](../../../../perf/c11/pq_incremental/n1/beam_patch.h)
once and [stage](../../../../perf/c11/pq_incremental/n1/beam_store.h)
both the compact batch and compressed replacement bodies. Do not
publish either until the last byte is validated. The store then
moves the ordered bodies into their slots without allocating.
The transaction here covers only patch decoding, not later
render or delivery failures.

| Compared staging components, B | A → B | B → C |
|---|---:|---:|
| Dispersed, expanded delta + batch build | 1,799,032 | 1,700,496 |
| Dispersed, pending directory + bodies + batch build | 164,735 | 161,174 |
| Window, expanded delta + batch build | 14,194,616 | 13,774,736 |
| Window, pending directory + bodies + batch build | 2,075,786 | 1,800,761 |

Use the [first extraction](scatter-expanded.counts) only for
the expanded baseline, not picture reads or validation. Columns use
the named source build bound, including page slack and growth.
They exclude original resident bodies, patch wire, transient donor
and update site, parser and writer scratch. For the first window
edit the [new receipt](scatter.counts) includes 388,824 B pending
directory and 589,514 B bodies, plus 1,097,448 B build bound.
The packet itself is 913,911 B. This is not a process peak.

## Reproduction and limits

[Staged two-population run](scatter.counts), `137fc3d6e`. Across the
two grids all 1,555,200 source records and 194,400 endpoints passed.
Controls cover a bad suffix, truncation, no-op and mixed updates,
visible zero transmission, explicit tag clear, wide IDs, signed
zeros and the first real material divergence. An isolated copy
without the alpha guard failed with `invalid scatter source accepted`.
The final verifier checks each 16-bit mask, not just each affected
half. Full snapshot reads for the audit do not count as viewer work.

The adaptive playback at `796c669f3` passed both grids again on
identical packet bytes. Separate focused controls at `69a06787b`
exercise the first distinct material after a zero-hit pilot and
charge dense disjoint visits to the same counters as the stock
walker. Before the accounting fix only walkVisits charged those
rejections. The full window had none: every walked row entered the
gates. These controls call filmControls and rowControls directly;
the full chain was not repeated for the counter fix.

Follow [the original fixture and credit](COMPACT.md#coordinator-staging)
and the guarded Linux CPU environment, including the Japanese
Classroom by NovaZeeke via Benedikt Bitterli (CC BY 3.0) at
`01fd2283d:perf/c11/library/classroom` with its licence and the AgX
notice. Build `pq-beam-revision palladiond pld-ir`; compile
`scatter.cpp` with clang++-20, C++20, -O2 -Wall -Wextra -Wpedantic
-fno-fast-math -ffp-contract=off. In separate new private
PLD_CUT_EXPORT directories run [beam_chain.py](../../../../cpp/media/tests/delivery/beam_chain.py)
unflagged then with `--crop --clip --stream`. Verify each using
the same flags followed by `--verify` and absolute ordered COLD,
PATCH1, PATCH2, FRESH1 and FRESH2 paths. Supply the same paths to
the binary from the checkout with room.txt on stdin. The files
exist before playback; the consumer opens independent reference
files only after sealing C. The reference checks the optimization
against the existing arithmetic, not geometric truth.
