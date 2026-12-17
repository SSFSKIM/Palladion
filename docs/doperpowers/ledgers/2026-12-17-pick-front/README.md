# Pick the first positive layer without sorting the accepted list

Private CPU [probe](pick.cpp) at bc28d3a60. Run
`bash docs/doperpowers/ledgers/2026-12-17-pick-front/run.sh` in an
assigned checkout. This asks what the **3D** producer can infer once
fragments are already accepted. It changes no graph root, renderer,
failure policy, readback, shader or job.

**Use the full fold's existing winner when making the picture.** The
selection itself worked, but the sparse query alone did not prove a
single cold pose would fit. [Linux CPU observations](observed.txt):

| Opening view | raw links | full four-lane folds | sorted sample-zero comparisons | linear rank comparisons | edge records / upper bound |
|---|---:|---:|---:|---:|---:|
| 320×180 f7 | 170,016 | 183,052 | 62,265 | 30,065 | 20,684 / 20,956 |
| 320×180 f51 | 186,355 | 197,269 | 75,710 | 33,578 | 21,401 / 21,847 |
| 1920×1080 f51 | 3,751,179 | 7,099,638 | 2,733,307 | 1,211,245 | 558,496 / 605,013 |

Both opening alternatives matched the full fold's key at every pixel.
At 1080p both read the same 3,751,179 links, evaluated 1,774,838
depths and needed no signed fallback. Full resolve made 10,934,281
sort comparisons. Of 2,073,600 picks, 563,593 chose a translucent
draw, 660,892 the opaque end and 849,115 neither. Restrict the reducer
to 8,160 grid points and it visits 14,657 links for 4,725 comparisons.
That last line excludes discovery, validation and the other pixels'
results; it is **not** a replacement for a frame-local ID plane.

Across the eight 1080p poses, creation of 30,022,994 links (960,735,808
bytes of records in aggregate, not peak memory) precedes the query.
Full resolve folded 56,832,388 distinct sample layers. The actual edge
count was 4,472,628 vs a conservative 4,844,923. Even granting all
nodes and queues, **0 of 24** poses across all three trials fit the
initial edge allocation. Even at a learned capacity of exactly 558,496,
the 1080p opening fits but this proof must defer. No speedup or reduction
in actual graph allocation follows from the smaller comparison count.

The defensive controls (including 8,192 shuffled lists) forced 1,415
sample-zero re-sorts, 28,744 more link visits and 39,241 additional
sort comparisons. With 4,096 distinct equal-depth draws, linear took
4,095 rank comparisons vs 41,482 for sorted sample zero and 16,384
full folds. A 4,097th raw link at a different pixel, not covering
sample zero, prevented publication even under a nonzero overlay or
outside the opening pose. The equal-count two-pixel control demanded
zero vs two edges; a one-record allocation cannot infer fit from
those counts.

## Exact query under the existing rules

At fff70c1e1 see `shaders/tier1/{tier1_list,tier1_depth,tier1_abuf,
tier1_card,tier1_card_build}.slang`, `shaders/view3d/{tail_order,
resolve_store}.slang` and `cpp/render/view3d/src/prepare.cpp`.

1. Use the current opening opaque winner and the same accepted
   post-depth masks. When transparent and opaque depths tie, the
   later draw wins; opaque storage holds **draw+1**. A launch mask
   is not an accepted mask. Restrict to covered sample zero. Evaluate
   the exact sample depth expression in the original arithmetic;
   moving it across contraction boundaries needs a parity check.
2. For each (float depth, full u32 key), the greatest unsigned BA,
   then RG, wins. Only that fragment's **stored half alpha** counts.
   The key includes the original card sub-element; it is not the
   compact glyph offset. A zero-alpha card with nonzero half radiance
   contributes colour but cannot win the pick. Depth +0 and −0 compare
   equal; don't sort raw depth bits. NaNs are outside this contract.
3. Among finite sign-clear alpha encodings, every positive half beats
   +0 at the same depth/key: alpha occupies BA's high 16 bits. Any
   equal-alpha colour tie gives the same pick. Thus in one walk keep
   the lexicographically greatest (depth,key) with positive alpha.
   **But** a sign-set zero wins unsigned BA even against a positive
   alpha. Keep the greatest rank with sign set as a veto. If that
   rank reaches or beats the candidate, re-elect by exact sample-zero
   sorting and deduplication. Otherwise no veto can cancel the chosen
   positive. The conservative fallback may fire for an unrelated key.
   With no positive, use the opaque end, or no draw. Use validity
   separate from the key: draw zero is real.
4. Only now map the winner through the **current** entity table.
   A winner mapped to zero does not reveal the next layer. Opening
   overlay ID, if nonzero, takes priority (`shaders/regions/compose.slang`).
   Neither an overlay nor an empty point set bypasses frame validation.
   The model uses a synthetic mapping with zero and renumbering checks.

## What's priced and what isn't

The [mesh source](../2026-12-17-shallow/README.md) produces fresh
two-sided, snapped W-3d geometry, moving camera and objects, eight
poses over **half** a frame. Both arms see the same accepted links
and opaque ends. Use diagnostic half colours and alpha 0.5, no cards
in the population. The separate fixtures cover cards, opaque ties,
partial masks, a sample-vs-centre inversion, underflow, signed zero,
coincident keys and arbitrary list order. The contradictory sign
fixtures are defensive inputs, not claims that a mesh with constant
material alpha produces such a pair.

On this builder a mesh's alpha comes from the single material
record. Each card sub-element has a fixed colour-alpha × opacity,
multiplied by nonnegative snapped coverage. In particular a −0
factor doesn't make a positive elsewhere for the same sub-element.
The online veto is useful precisely because it does not require these
authoring facts to stay true. It makes no change to the acceptance
of a faint card: its pre-quantization opacity isn't a pick test.

Full reference sorts each covered lane, elects each distinct winner,
folds premultiplied colour and coverage front to back and compares
rounded sample words. A stronger reference sorts **only** sample zero
and stops at the first positive group. The reducer walks even the
uncovered links, but can ignore RG and discard +0 before evaluating
depth. `visits` counts logical per-lane traversals, not physical
transactions. Comparisons are CPU sort predicates vs candidate rank
tests, not the cost of the shader's register pages or tail network.
For example a full 4,096-link tail has 78 compare stages per sample
of 2,048 pairs each: 638,976 pair slots over four samples in
`shaders/view3d/tail.slang`, independent of how many links cover
sample zero. That path already gathers the links once and reuses
the permutation. Do not multiply its link traffic by four.
`grid16` queries x and y multiples of 16, including blank pixels.
No query upload, readback or timing credit.

## Publication is a separate question

The accepted stream is not free. Keep geometry, rasterization, all
coverage/depth decisions, current opaque draws, card filtering, raw
link allocation and all upstream refusal checks on every required
pose. Reusing earlier IDs, skipping colour-dependent card admission,
or deciding on a partially filled arena is not tested. At fff70c1e1:

* `shaders/view3d/{request_count,tail_route,shallow}.slang` and
  `cpp/render/view3d/src/view.cpp:341–360`: walk limit 4,096 **raw
  links per pixel**, not sample-zero's visible or unique depth count.
  Prove every count or walk the lists to certify them. Incomplete
  grants are not a bound on final occupancy. Preserve queue classes
  and retry from complete input, never publish partial results.
* The sample store depends on rounded colour disagreement, which
  counts alone cannot predict. Bound it by charging every nonempty
  list plus every potentially different opaque-only end (here any
  colour or draw difference; include domain in a native test).
  One entry per such pixel suffices. If it might not fit, return to
  the full resolve and original judge, never label uncertainty a
  refusal or admit a pick on faith. The study isolates the initial
  pixels/16 edge capacity with other capacities satisfied; it does
  not simulate memory admission, page reservation or scheduler growth.
* The toy gate requires a full set of clean pose decisions, a final
  successful attempt and no external error. The original resource,
  backend and cancellation verdicts are still prerequisite, not
  predictions of that gate. Any unproved outcome needs the stock
  path. In particular, `cpp/graph/tests/instance_test.cpp:2664`
  still requires the picture for an IDs-only root. Motion picking
  is already a four-byte readback product per pixel
  (`cpp/render/regions/src/composite.cpp:277–288`). There is no
  demonstrated saving from *adding* this reducer to the current
  picture path. Legacy `jobs.cpp:1225–1229` similarly asks the
  delegate to render before querying the entity buffer.
