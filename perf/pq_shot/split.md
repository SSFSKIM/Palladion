# What should cross the 3+4 shutter cut?

**Keep the exact lane overrides if another consumer needs them.
For a closed no-view fold, test a one-mask carry instead.** Plain
32-byte state on every candidate lost even to materializing seven
sets of sparse overrides in the original CPU comparison. The
lowest-traffic arm tested sent state only where opening was a poor
predictor. A simpler mask should do slightly better on these inputs.
These are logical bytes and CPU correctness, not a speed ranking.

## Actual comparison, original roles

Private `f1d0e0711` on `bcb086f23`, coordinated Linux CPU, **2/2
passed**. [Code](split.h), [tests](split_test.cpp), receipts at
`98805ab57:docs/doperpowers/ledgers/2026-12-20-split.counts`.
Opening control and candidate roles:
`ba62dcf19:docs/doperpowers/ledgers/2026-12-20-opening.counts`,
the [same w_math benchmark](fusion.md). These are seeks, not fifteen
sequential frames. Visits 0 (frame 0, program change) and 4 (frame
60, bypass) are unavailable, **not zero**. Visit 6 returned to frame
1. These are original paint-dependent candidates before plan-local
pruning, not the later white proof.

Opening is step 0; only steps 1–3 and 4–7 are batched. An 8×4
page contains 32 pixel lanes. Every later step selected the same
I pages **within** each paired visit (`partial_pages=0`, not an
inference from equal counts). Q = 7I candidate page-steps, D the
number with any raw change, M the number of actual changed lane-steps.
A change is relative to this exposure's opening, compared in all
eight binary16 fields including labelled point alpha.

| Visit / frame | I | Q | D | M | Early M | Early lanes with 0 / 1 / ≥2 differences |
|---|---:|---:|---:|---:|---:|---:|
| 1 / 1 | 3,589 | 25,123 | 9,507 | 72,881 | 29,914 | 104,560 / 214 / 10,074 |
| 2 / 2 | 3,589 | 25,123 | 9,436 | 72,776 | 29,989 | 104,519 / 292 / 10,037 |
| 3 / 14 | 3,589 | 25,123 | 9,384 | 72,966 | 29,542 | 104,426 / 243 / 10,179 |
| 5 / 599 | 3,506 | 24,542 | 9,013 | 60,234 | 24,538 | 103,702 / 293 / 8,197 |
| 6 / 1 | 3,589 | 25,123 | 9,507 | 72,881 | 29,914 | 104,560 / 214 / 10,074 |

**Instrumented logical boundary bytes**, including one common
6,218 × 512 = 3,183,616 B opening read. Additionally charge each
opening reload and both writing and consuming every mask, raw record
and state. No metadata rank or allocator cost inferred from these
serial streams. No savings credited for the common input producer,
anchor, per-step palettes, cell work, opening IDs or output.

| Visit | All lane overrides | Early only | Plain 32 B state | Hybrid |
|---|---:|---:|---:|---:|
| 1 | 9,391,928 | 6,064,568 | 10,533,888 | 5,597,720 |
| 2 | 9,388,568 | 6,066,968 | 10,533,888 | 5,598,440 |
| 3 | 9,394,648 | 6,052,664 | 10,533,888 | 5,603,688 |
| 5 | 8,897,584 | 5,848,048 | 10,363,904 | 5,465,664 |
| 6 | 9,391,928 | 6,064,568 | 10,533,888 | 5,597,720 |

All arms use the same cell projection. The following charges
**exclude** the one common opening read:

* **All lane overrides:** 1,080I + 32M. One additional opening
  read per candidate lane **per batch**, not seven. One u32 mask
  per candidate step-page, one 16 B record for each differing lane,
  both written and read. This beats plain state if M < 30.25I.
* **Early only:** 536I + 32 × early M. Materialize the first three
  steps as sparse overrides. In the second batch reconstruct from
  opening, then fold the last four directly.
* **Plain:** 2,048I. The whole open run crosses for each candidate:
  previous raw uint4, float3 closed, length. No close at the cut.
* **Hybrid:** 536I + 32S + 48T for S single and T multiple early
  differences. Same early masks. Zero: reread opening, four copies.
  One: also read back one stored record; the masks identify its
  time. Otherwise carry the open run instead and skip rereading
  opening. When late holes exist a carried lane may need that read
  after all. Early-only pages can finish before the cut.
* Hybrid saved 382,384–468,528 B/visit over early only. Its largest
  cut payload was 372,684 B versus 522,892 B early only; the
  corresponding **maximum vector capacities** were 598,016 and
  589,824 B. Smaller payload did not mean a smaller allocation.

## After the white proof: reprice, don't relabel the run

Separate 4/4 CPU PASS `b1660d5eb`, rows
`8f2e7a99c:docs/doperpowers/ledgers/2026-12-20-white-prior.counts`.
A prior proof for white fills with unchanged opaque classification
excludes candidate page-steps while preserving every raw difference
against the same stock oracle. It leaves Q = 53,123 across the
five visits; all 46,847 differing pages and thus all **351,738
changed lanes** remain. At 6.62 differing lanes per candidate,
even comparing to opening separately every step costs only
520Q + 32M = **38,879,576 B** vs **54,397,952 B** writing and
reading every surviving 512 B page, above common opening. Break-even
15.75 lanes. This reverses the whole-page-only choice even without
amortizing opening reads. Include extra address/index costs before
choosing a physical layout.

**Derived prices**, not another execution of split. Same common
opening as in the measured table. The guarded rows have R = 0,
Q = 7I and each late count equals I, so the four late sets coincide.
The figures below use equal early sets too. If early-only pages
exist, the all-overrides column is a lower bound (more comparison
reads); early-only, hybrid and one-mask are upper bounds (some
early differences finish without crossing). Plain is unchanged.
No change to the earlier data or test expectations.

| Visit | I | All lane overrides | Early only | Plain | Hybrid | One mask |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 1,532 | 7,170,368 | 4,962,016 | 6,321,152 | 4,495,168 | 4,474,080 |
| 2 | 1,532 | 7,167,008 | 4,964,416 | 6,321,152 | 4,495,888 | 4,476,048 |
| 3 | 1,532 | 7,173,088 | 4,950,112 | 6,321,152 | 4,501,136 | 4,480,512 |
| 5 | 1,461 | 6,688,984 | 4,751,928 | 6,175,744 | 4,369,544 | 4,350,856 |
| 6 | 1,532 | 7,170,368 | 4,962,016 | 6,321,152 | 4,495,168 | 4,474,080 |

**One mask:** write one u32 per crossed page identifying any lane
that departed opening during steps 1–3. Set: store the 32-byte
state. Clear: reconstruct from opening. A,B,A is **not** clear.
Price 520I + 48(S+T). With three early roles per crossed page,
this beats hybrid by 16(I−S) B: even on visit 5 only 293 single
lanes vs 1,461 pages. Savings are small; the reason to prefer it
is eliminating two bitmaps and the separate lone-record stream.
Re-evaluate if early steps have disjoint support.

## Actual cell work and next comparison

The full program projected to 52,955 postings, 1,151,524 B allocated
including the bound-sized reserve. For visits 1,2,3,6 each arm
processed 14,356 cell-batches (13,276 complex), 73,784 staged
postings, 1,810,768 coverage words, 258,244 paints, 803,936 sites.
Visit 5: 14,024 (13,264 complex), 73,828, 1,812,816, 258,398,
785,344 respectively. At 8/4/48 B these stage inputs cost 20.23
or 20.24 MB logically, **outside the boundary table**. They do not
scale uniformly with page count. Don't prorate those figures for
the white proof.

The measured maxima were only **10 postings and 256 coverage words**
per 4×4 cell, not the conservative 16 and 512 in [fusion](fusion.md).
A subset can only lower those maxima. That changes the next test:
keep opening, but compare the two batches with **one** 128-thread
group per cell (16 sites × 7 later poses, 16 opening/fold owners).
At these maxima commands + coverage + seven paint sets + eight
packed results need 6,512 B shared before padding. Under the same
provisional Apple stress arithmetic the existing resolve terms
are 100 + 7×5 + 7×10×47 + 7×256×1.7 + 10×0.7 + 20×5 =
6,578.4 µs, below the 8 ms default **before** adding fold terms.
This is not the old whole-wide replay, a valid calibrated row, or
proof of an acceptable dispatch count. Price deepest lanes, cuts,
spills and order, and check against all raw and final words. The
remaining boundary prize over the one-mask white control on visit 1
is just 1,290,464 B plus potential coverage reuse. A materialized
writer can share coverage too.

Keep dirty delivery separate: `8a07919db` with `c53f1b69e`, verified in
`98805ab57:docs/doperpowers/ledgers/2026-12-20-dirty-output.counts`,
sent two full supports and thirteen patches (31,064 pages,
4,097,692 B), 6,193,152 gather loads including opening, 12,270,976
canvas bytes written and an independent closed-file decoded match.
That schedule can skip whole unchanged outputs. The split control
uses the five paired seeks and closes every supported pixel; it
did **not** produce that movie. Compare with the same dirty mask
and output obligations, including restores and picking, before
claiming an end-to-end saving.

## Replay

On the private `bcb086f23` tree, take only `split.cmake`, `split.h`
and `split_test.cpp` under `perf/pq_shot` from `f1d0e0711`. Include
`"${CMAKE_SOURCE_DIR}/perf/pq_shot/split.cmake"` after
`opening.cmake` in the private regions target file. Build
`pq-split-test` serially and run with the same `PLD_W_MATH`.
Require both tests, the package key, five paired rows and two
unavailable. The [include](split.cmake) checks the stock mirror
hash and slices only the pixel helpers and body.

[Program and raster](split.h#L66) preserve order, redirect coverage
offsets, retain the original classifier, snapshot later palettes
and consume the last borrowed coverage before the next build.
The opening probe supplies unpruned opening and candidate IDs;
its later exact results never select fused work. Each arm rerenders
both 4×4 halves per candidate and [consumes its own streams](split.h#L258).
The stock oracle checks raw fields, split positions, linear and
packed output on support, the zero exterior and opening picks.
The separate negative includes a point-only code change, bit 31,
a crossing hole and a dropped candidate. Two producers, dense
checks and repeated traversals are diagnostics, not production
costs. No GPU rank/prefix, allocation or speed claim.
