# Compact two-edit replay

Private CPU experiment, not a production cache or native timing.
For the same illustration and moving classroom, carry one current
state through APPROACH_LIFT **35 → 105 → 70** (A → B → C). Can the
receiver avoid keeping decoded cold source or hidden opening hits,
including when an edit undoes part of the preceding edit?

As in the [one-shot comparison](revision.cpp), the world, two
material versions, pose, lighting, transfer, sampling grid and
arithmetic do not change across edits. Each site is one of 16,200
sampled screen addresses, with two ordered exposures of eight
records paired to Classroom 59/60. All source and output checks
are within this population, not an assertion about every 1080p
pixel. The outer runner must ensure ordered, correctly bound inputs.
A patch alone does not authenticate its base.

## [Resident and work](compact.cpp)

* **Source.** The indexed beam store owns the current compressed
  site bodies. COLD is indexed first. The renderer transiently
  materializes one batch for A, then drops that decoded source.
  PATCH1 and PATCH2 update the same store; neither carries a chain
  of older bodies. The receiver returns changed addresses and
  exact adjacent-record masks, with complete records on the
  changed sites. The picture side reads those transient replacements,
  not a second dense materialization. No film input.
* **Colour.** Rebuild an entire eight-step exposure if **any** bit
  in that half changed, including an owner-only change. An untouched
  second endpoint no longer pays for colour. Preserve the ordering of
  all steps and use [All](DIRECT.md) signed boundary intersections
  without a whole-centroid shortcut on proved owners. Keep only the
  two display-linear RGB values and tagged pick per endpoint in a
  [local palette](compact-light.h). Continuous codes must be exactly
  recoverable. No per-pose visibility, light or run-cache reuse.
* **Opening.** A nonzero step-zero Screen owner wins. Otherwise a
  previous non-Screen selection at this exact site/opening is still
  the correct underlying selection. When newly exposed, or on cold
  start with no winning Screen label, [query only lane zero](refill.h).
  No hidden hit survives in the resident. This is for the selected
  opening pick, **not** a replacement for retaining four IDs and
  depths if the product needs those as outputs.

The receiver is sequential. A stage is sealed only after rebuilding
its endpoint outputs. Failure stops the probe, not a transactional
rollback. Recompute with a fresh base after a failed stage.

## [Verification](compact-check.h)

The driver seals C before opening **either** independent fresh
source. A deep copy of both B stores is for auditing only, never an
input to C. Keep actual refill events separately. Then reopen A for
source comparison, rebuild both fresh images on the complete sample
and query all four underlying lanes. For A's actual queries compare
the ID and binary64 depth to the same ray from the fresh B build
(the 3D key is fixed).

Compare all addresses and every reconstructed stock word, label,
type and ordered signed fan bit. Verify the independently derived
A/B and B/C masks, not only A/C: a restored slot might otherwise
appear never to have changed. Compare both linear pictures,
re-encoded continuous RGB and the tagged pick by exact bits. This
establishes the rounded codes as well. Fresh builds bypass the
indexed receiver and retained outputs, using the same rendering
math on all sites. This is a replay comparison, not a new geometric
reference or a different estimator.

## Reading the price

- `compactSealed` reports persistent bytes at each stage including
  allocated capacities, excluding allocator overhead. This includes
  a compressed source directory and tails, local RGB palettes and
  pick fields. It excludes the immutable room, input files, transient
  decoded source and all verification data.
- `compactInput` reports decoded batch capacity at the picture
  boundary. `deltaIndexBytes` belongs to the same changed vectors as
  the receiver's bill, not another wire. The audit keeps them after
  use. `beamStore` reports stage-local indexing/decoding and writes;
  `compactLight` counters are cumulative. Subtract adjacent counts
  for edit work, not capacities or peaks. A copy can have different
  capacity from the active object.
- Charge `compactColour`, geometry, signed integral, shade and run
  rows and `refillOpening` per stage. Discovery uses a new ranked
  set per endpoint and pose; counts need not be proportional to
  the number of changed sites. The deferred-aperture shadow and
  polygon checks remain controls. No sums across alternatives or
  unrelated high-water marks.
- `compactAuditOnly`, `refillAuditOnly` and the fresh solves are not
  receiver state or patch work. `compactMatch` counts actual link
  changes; `compactOverlap` distinguishes overlapping changed sites,
  overlapping changed records and exact returns. Include 2D damage,
  replay and wire work separately before judging the full revision.

## Coordinator staging

Keep the credited Japanese Classroom by NovaZeeke via Benedikt
Bitterli, CC BY 3.0, its full staged adaptation and licence notice
and the AgX notice. On `fb5f9e368`, take `compact.cpp`,
`compact-check.h`, `compact-light.h` and `refill.h` from
`7bedee9f6` and all three n1 beam headers from `92b9c3e6a`.
Same strict C++20 build and converted room stream as for one-shot;
`compact COLD PATCH1 PATCH2 FRESH1 FRESH2` in a private invocation.
Keep the full transcript of prices and controls through PASS or
failure.

## Sparse-grid result

Integrated source `4c23cfa60`, receipt
`43fa21563:docs/doperpowers/ledgers/2026-12-20-classroom-joint/compact.counts`.
Both fresh comparisons passed, each with 259,200 source records,
32,400 paired picture/pick checks and zero mismatches. Of the
755 and 636 changed sites, 615 changed twice and 136 returned
exactly to A; 3,202 record slots changed twice and returned.
A comparison of A and C alone would have missed that work.

| Stage | Resident source / picture / total B | Endpoints replayed | Visible poses | Base shades | Base views | Opening rays |
|---|---|---:|---:|---:|---:|---:|
| A | 637,321 / 738,440 / 1,375,769 | 32,400 | 135,251 | 173,468 | 19,238 | 16,728 |
| B | 633,612 / 743,048 / 1,376,668 | 1,413 | 2,966 | 3,275 | 547 | 293 |
| C | 636,528 / 743,432 / 1,379,968 | 1,145 | 1,536 | 1,958 | 433 | 119 |

Totals include eight bytes outside the two component stores. The
one-shot cold payload was 18,551,216 B. **Retention**, not peak
memory, fell about 13.5× at A. Its transient decoded batch still
cost 13,107,968 B. Sparse decoded batches were 1,723,632 and
1,628,320 B plus their index/masks. Separate B verification snapshot:
1,330,060 B. No full colour readbacks or source scans at B or C
publication. In particular, the verifier's full re-encodes are not
in those counters. The three opening refill logs matched every ID
and depth against fresh and are not resident payloads.

B avoided 97 untouched exposure halves relative to whole-site
replay: 320 visible steps, 432 shades and 40 views. The removed
97 runs were exactly 40 clear and 57 opaque. Since each untouched
endpoint had one run, the 40 already account for **all** eligible
run-backdrop reuses in the one-shot bill; an extra run cache would
have added none. A per-pose cache could still cover 366 of 2,966
visible steps, before its own storage and access costs. B and C used
179,168 and 102,753 discovery gates versus 58,472,444 and
58,501,109 fresh. Changes in owner or fan geometry at equal packed
state still matter. The patch wire is separate from resident state:
48,730 and 51,431 B transmitted. The 52,090 B coalescer result
is an **alternative** for skipping publication of B, not what this
two-publication run paid. The sparse grid samples a small part of
a global image; none of these ratios estimates repair density or
latency in a preview around the moving subject.

## Dense preview: replace source, still repair colour

For a complete 180×90 replacement, **prefer the sheet receiver**.
Source `a65fd71c9`, receipt `199d5fc2a:docs/doperpowers/ledgers/2026-12-20-classroom-joint/sheet.counts`.
At B and C, both sheet and compact matched the fresh 259,200 records
and 32,400 endpoint colours and picks per stage. They replayed the
same 25,027 and 20,995 endpoints. Sheet retained the incoming packet
with a body index, resolved all eight words of each fully opaque
endpoint immediately and queued only the rest for backdrop work.

| Edit | Opaque / queued endpoints | Mixed queue B | Compact decoded batch B | Sealed sheet / compact B |
|---|---:|---:|---:|---:|
| B | 21,672 / 3,355 | 999,664 | 13,111,168 | 1,420,292 / 1,591,287 |
| C | 19,417 / 1,578 | 516,336 | 12,926,328 | 1,398,150 / 1,567,801 |

This saves staging, not shading: both still paid all 3,571 / 2,207
visible boundary integrals. Queue and batch are capacity totals,
not process peaks. Old and new source pages coexisted at 1,361,473 /
1,369,210 B during the scans; the palette, solver scratch and audit
are separate. No latency claim. Keep indexed patching for incomplete
coverage: a sparse patch cannot become the next full source by itself.
