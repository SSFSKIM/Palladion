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
