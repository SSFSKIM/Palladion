# Exact hot columns from an opening Y5 record

**Keep one unpruned opening, not a sequence of previous pictures.**
Use the immutable program to find every possible paint dependency.
Resolve only those candidates, and compare their eight stored halves
to get the actual changed 8×4 columns. An ID-only edit does not need
a colour resolve. A geometry or support match alone never proves
that the records are equal.

[Separate CPU probe](opening.cpp) · [controls](opening_test.cpp).
**Source only.** No grid, graph, producer, encoder or shader edits.

## Evidence before this probe

Coordinated CPU report :329 on `f17d2faf1`. The boundary checks went
red at `a04fffb8f`; the same retained fix as `097eef4f3` passed all
four Retained tests including the 65,536th paint, empties, failed
calls, tiny positive alpha and seeks. The prior red grid control
(eight builds instead of two) now passed. The N1 owner separately
confirmed the benchmark package SHA-256
`3ae5f41db69abddc807aaf512f6256a381cca4fd6f3b76e1ea26707d14dcf4e9`.

For w_math frames [0,15), 1920×1080, eight actual shutter instants:

* Two program builds, 118 hits, 4,624 resource fetches, 6,032,092 B
  peak retained and 24,679,744 B materialized. The latter is
  5,657,864 + 5,785,112 + 118 × 112,176, **not** device traffic.
* Narrower mask: 24,150,528 resolved sites and 18,299,712 Y5 loads.
  At 16 B per record, 386,408,448 B writes + 292,795,392 B reads.
  The page export and fresh RGBA each retained its prior digest;
  packet, clock, progressive and sample-aspect-ratio checks passed.
  The two formats are not the same byte stream. These are not counts
  from the hot-column probe or evidence of native timings.

## What is invariant and what isn't

Stay inside the retained producer's fixed context: validated live
Direct Resource fills, stock Hybrid64, standard samples, same package,
placement bits and rules in the same positive-alpha order. Preserve
duplicates and the empty-path rank map. No pixel proof on a product
hit whose strips are not demanded. Do not fetch or prepare to find
one. Invalidate the anchor on a program install, **not** on a bypass
or by comparing possibly recycled allocation addresses.

1. At a demanded resident opening, seed every 8×4 column in the
   immutable command support, before any plan-local pruning. Keep
   premultiplied float RGBA per paint and full packed records per
   supported page. The Y5 absent value is eight zero halves.
   The assigned owner label in the seed resolve is **rank + 1**:
   bit-zero point coverage is geometric and every paint in the
   successful program has strictly positive float alpha. The last
   such update wins independently of opacity magnitude, rounding,
   occlusion in colour or entity. Zero sentinel therefore needs a
   17th bit at the format limit; use u32. Look up today's opening
   palette at the stored rank, even for entity zero. Never reuse
   the previous label or derive ownership from rounded colour.
2. Build a reverse list per paint occurrence, not per resource.
   For every command append (original header << 8) | mask of its
   inclusive local x span divided into eight-column groups. Include
   all draws, even apparently hidden ones. No extra edge-influence
   halo on a **program hit**: coverage, neighbour classification,
   offsets and ordering are already fixed. This is not a valid
   shortcut for insertions.
3. Compare the current and anchor premultiplied float bits by rank.
   Normalized floats determine opacity flags and fixed channels at
   this producer. Never use just the fixed colour, just RGB, just
   points or rounded palette entries. OR only the changed ranks'
   postings into 8,100 bytes. The prototype makes an extra palette
   pass; this can instead be fused into bind if its tentative bits
   are discarded on mismatch. Neither path scans dense pixels.
4. Outside those bits every ordered command sees identical operands,
   including the point updates. Inside, replay the **whole** local
   program, retaining the original wide-tile x for coverage and 4×4
   classification. Only output addressing and work selection change
   in the [pinned CPU mirror](opening.cmake). Compare 32 × 16 bytes
   per candidate against opening. Only a differing page sets an
   exact bit. This distinction catches opaque suffixes, quantization
   and record changes confined to sample alpha. Equivalence is Y5,
   not pre-half float equality or equality of the final picture.
5. A hot opening advances only differing pages in place and replaces
   the complete reference palette, including IDs. Later poses return
   sparse overrides and **never** advance opening. A,B,A must have
   no overrides at step two. If the opening is supplied externally,
   call skip_opening(). A short opening, a later install, or a cache
   refusal returns an ordinary borrowed view for existing production.
   Do not substitute empty. A later role cannot seed an opening.
   This control consumes each result before the next call. To gather
   eight together keep the later overrides through the exposure, or
   consume them serially; do not retain a borrowed palette.

For a paired no-view gather, OR exact later bits across the exposure.
Unmarked columns have a single repeated raw value, not necessarily
zero. Else select each step's override or its opening record. Keep
all time weights, repeated adds, raw run boundaries, and independent
opening picks. A full fallback step without a comparison prevents
the all-held shortcut. An unchanged column could additionally reuse
finished output only with an independent background/view, fold,
output settings and arithmetic identity proof.

## Price and discriminators

Conditional payload arithmetic using the full program's 25,263
commands, 2,337 paints and 198,976 supported sites (6,218 pages;
the full openings in the earlier paired grid,
`8f59b4a85:perf/pq_shot/no_view_fold.md`). These are unpruned
opening sites, not the sum of the new pruned later reads.

| Additional retained payload | Bytes |
|---|---:|
| Opening pages, eight halves per pixel | 3,183,616 |
| Owner ranks | 795,904 |
| Compact directory | 32,400 |
| Current opening palette | 112,176 |
| Reverse starts and one posting per command | 110,404 |
| Total beyond retained program | 4,234,500 |

That is 10,266,592 B including the reported program, **not** within
its original 8 MiB cap. A separate 5 MiB anchor cap checks vector
capacities and object before activation. Excludes per-step output,
mask scratch, current offsets, temporaries, allocator overhead and
the independent oracle. A candidate costs 32 pixel resolves and a
512 B anchor comparison, a changed later page another 512 B logical
payload. The control stages float planes before packing. A low
changed count alone is no win if most candidates have to be replayed.
Measure candidate support and posting traffic before narrowing the
index to individual covered lanes. If all pages are candidates,
prefer the ordinary compact path. Owner ranks can be omitted on a
never-pick path; the current control always checks them.

When separately authorized, use the existing pinned package and
a private build of the f17d2faf1-based source ref:

```sh
d=perf/c11/pq_incremental/n1
cmake --preset release -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/$d/opening_attach.cmake"
cmake --build --preset release --target pq-opening-test -j1
build/release/bin/pq-opening-test --gtest_filter='MathPackage.PinnedOpening:MathPackage.IdentityOcclusionAndReturn'
```

The default test-only traversal seeks 0,1,2,14,60,599,1. Only the
independent oracle uses dense resolution, full image comparison and
an exhaustive exact-mask reconstruction. A served opening's exact
mask refers to the preceding **retained** opening, skipping any
bypasses. Later masks refer to this exposure's opening. The fixture
also checks hidden input changes, label zero, a fixed-zero paint
that still owns the point, return to opening, omitted opening and
zero budget. No timing or inclusion claim before those checks.

## Pricing a split after step three

Each `batches` line describes one visit, including the repeated
frame 1. Omit opening from both counts. If any later pose needs the
ordinary fallback, report unavailable, never zero. For each original
8×4 page let bit k−1 mean candidate at step k (1 through 7). The
test accumulates these bits outside the timed call, directly from
the page numbers passed to resolve, not from the changed outputs.

* Q sums candidate pages over seven steps, D sums exact differing
  pages. These are page-step counts; the test checks D against the
  dense oracle and requires each difference to have its candidate bit.
* I counts distinct pages with at least one candidate in **both**
  k1–3 and k4–7. R counts those I pages missing at least one k4–7
  candidate, once per page regardless of the number of holes.
* With the opening read common, materializing later records costs
  512 × min(2Q, Q+2D) B choosing the cheaper of two policies after
  the fact: store and read every candidate, or compare each against
  opening and store/read just differences. D isn't known for free.
  A 3+4 fused comparison charges at most 512 × (4I+R) B for a 32 B
  state per pixel written and read across batches, plus at most one
  opening reload per overlap page with a hole. This excludes common
  work, command reads, metadata, spills and synchronization.

Every complete overlap has ≥5 candidates and a partial one ≥2, so
Q ≥ 5I−3R. When 4R ≤ I, the fused bound is already ≤ Q pages of
traffic even before charging D. This is a byte comparison, not an
execution result or a kernel selection policy.
