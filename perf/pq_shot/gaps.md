# An implicit exposure between events, even on a camera orbit

**Promote a one-view, held-overlay experiment, not a new default.**
In the archived W-3d camera census roughly 40% of interior pixel-steps
could avoid even touching their shutter accumulator by deferring the
background. This needs neither coherent geometry across the shutter
nor opaque overlays. The proof uses **counts**, not fingerprint equality.
The result is about logical memory operations, not speed or peak storage.

## The event representation

The consumer of a changing view normally keeps a running sum for every
pixel. Replace “every step writes a new prefix” with **“this prefix is
valid through step j, and all later omitted steps have one known input”**.
No event queue, second visibility pass, inter-frame claim or scene change.
Use the existing 32 B held-overlay run at `60a36a37b`:
shaders/regions/compose.slang:75–108,148–191 and
cpp/render/regions/src/composite.cpp:25–63,213–257. Restrict the arithmetic
here to eight steps. Keep ordered float operations and the same half inputs.

* First step unchanged: initialize every run slot and pick current IDs.
  A single overlay record (including absence) applies for the entire
  exposure. It may have arbitrary coverage.
* Interior step: if Y10 is **resolved** (edge word zero) and its seven
  consumed float words after exact half expansion bit-match D =
  (linear background RGB,+0 weight,+0 scene RGB), do **nothing** to
  the run. This is sufficient regardless of overlay b: for a resolved
  pixel no sample weights are applied. No need to test geometric
  emptiness, infer it from a depth or compare a fingerprint. Use
  exactly the operand supplied for replay, including signed zeros;
  a mismatch merely costs an opportunity. The graph already supplies
  a background in the table prefix (composite.cpp:117–128; compare
  view3d/src/prepare.cpp:112–138,181–190). Never infer D from the
  half-rounded summary at an edge.
* On each other step **and unconditionally at the last**, load the
  open run. Its existing s.w is the number of steps actually accounted
  for, exact at this arity. Through the previous step, fill the gap
  with ordinary ordered additions of D and unit counts, then apply
  the actual contribution. Keep all four original ordered weighted
  samples for edges. Store the run or close on the last step as before.
  This needs the current ordinal. No extra push word: for a single-run
  **interior** variant the total count is unused there (held tiles
  return early), so the same field can name the ordinal. Keep n on
  the last step. The actual push structure is already 128 bytes.

By induction the stored prefix followed by this unique missing suffix
is the dense state. This includes disappear/reappear, disocclusion
and repeated empty steps after arbitrary coloured ones. Every add
still happens, some later and potentially in a divergent loop. The
current input is classified **before** considering a run load. If the
compiler speculates the load, part of the benefit is gone. An opaque
shortcut is not required. No shortened view list, approximate occlusion,
new product identity or assumed match to a prior frame.

This can be tried entirely in the consumer with existing Y10. It still
reads edge and, on the equal path, both textures. A strong control for
**both** schedules reads the held overlay only at unresolved samples,
at the last close and for opening picking as required. Do not count
that common improvement. A fused private view could test packed words
as they are made, but cannot commit a provisional tail pixel twice
(shaders/view3d/resolve.slang:32–81, resolve_store.slang:14–45).
Do not debit savings for any pass that still has a reader. Preserve
judgments, retry and complete prefix initialization on replay. No
extra permission to elide an input or retry only part of the sum.

## Evidence without a joint history capture

Use the **camera-only** 1080p census of
`60a36a37b:docs/doperpowers/ledgers/2026-12-13-c12-motion-findings.md:86–103,141–147`.
Not the moving title and not the synthetic timing matrix. Source
`7d186236f:perf/tools/w3d/tools/upstream.cpp:30–41,80–103,115–136`:
eight frames (0,17,…,119), overlay, cards and models held within
each exposure, compare the seven later steps to the opening. The
camera moves; regions.cpp:64–69 at main falls back to full. Empty
means **zero accepted layers on all four samples**, including the
opaque draw if present. The fourth trace word is a count, not a hash:
`7d186236f:shaders/tier1/tier1_resolve.slang:95–106` and
`cpp/render/tier1/src/tile_mtl.mm:361–371`. Empty implies D for this
positive constant background (tier1_list.slang, endStack, combineSamples).
Nonempty can also equal D; no credit for it. The census used a different
backend generation; this is a projection onto the event algorithm,
not measured event counts for the current graph.

Let Q = 8 × 1920 × 1080 opening pixels, P = 7Q = 116,121,600 comparisons.
The ledger gives N ≈ 69 million active pairs, E=P−N empty at **both**
ends. The order match is 96.40% of active pairs. An activation (empty
opening, nonempty later) must fail this test: some layer **count**
changed, independent of hash collisions. Hence activations A ≤ M =
0.036 N using the published rounded figures. If Z openings are empty,

    E = 7 Z − A.
    Among p disjoint interior groups, at least p Z − A
    pixel-groups are entirely empty, hence skippable.
    Lower bound = [p E − (7−p) M] / 7.

One activation spoils at most one group, including when the group
is two steps. No independence of steps or spatial clustering assumed.
Cross-check: over all 256 binary occupancy words (bit k = occupied
at step k), with M counted as changes vs bit 0, minimum slack
7 × skipped − p E + (7−p) M was zero for each grouping below, with
65, 28, 10 equality words respectively. An actual order mismatch
between occupied steps only loosens the bound.

### Cost per 1080p frame, averaged over those eight

Figures below substitute the rounded aggregates; not exact limits on
the original unrounded capture. Logical run bytes only, decimal MB.
32 B initial write + 32 B final read + 64 B per interior group and
pixel in the ordinary schedule. A skipped group avoids a read and a
write. Always process the first and last groups.

| Steps per dispatch (ordered) | p | Estimated minimum skips across eight frames | Ordinary MB | Event MB at that minimum |
|---|---:|---:|---:|---:|
| 1,1,1,1,1,1,1,1 | 6 | 40.04 M | 928.97 | 608.69 |
| 1,2,2,2,1 | 3 | 18.78 M | 530.84 | 380.64 |
| 2,2,2,2 | 2 | 11.69 M | 398.13 | 304.62 |

Even at illustrative N=70 M and 96.3% order matches the first two
rows project 39.16 M and 18.29 M skips. The first row inspects
12,441,600 middle pixel-steps per frame (up to seven word comparisons
each, after the ordinary edge test) and may defer six additions to
one invocation. All 8 × 2,073,600 view contributions, 33,177,600
display-linear output bytes and, when requested, 8,294,400 pick bytes
remain. No new device slot or list; still 66,355,200 B of dense run
capacity. An ideal packed **28 B** control with implicit count and
seven float sums moves 812.85 MB unpaired, 464.49 MB with three middle
pairs, 348.36 MB fully paired. Thus simple deferral alone is not
enough reason to give up affordable pairing.

Compare rows at the **same number of simultaneously live views**.
The second is the pairing schedule of the older Fold.Matrix study
(motion findings:186–199); only the ordinary schedule was timed there,
on synthetic data. In an interior paired kernel test both inputs,
skip both if D,D; otherwise catch up and add both normally. Two sets
of three handles and one address fit by repurposing the four unused
ID and output fields in that interior variant's push layout. Row
three is an optimistic control, not a demonstrated binding layout:
pairing opening IDs may require another dispatch or indirection.
If all views are independently live already and bindings permit,
an ordered gather in one invocation could have **zero** external
run traffic. Don't retain them just for this: Y10 alone needs 24 B
per full pixel before edge store, padding and IDs (cpp/graph/src/forms.cpp).
Second 1080p view ≥49.77 MB; seven more ≥348.36 MB. A pass consuming
two views cannot recycle one over the other before that read.
Main has actual opt-in recycling (view3d/src/view.cpp:504–512 and
cpp/graph/src/instance.cpp, recycle_groups); the historical trace is
not proof the extra lifetimes are free today.

## Falsifiers

1. **D is not a no-op.** Over a red sum of 1, two successive red
   background contributions of 2⁻²⁴ leave 1 by ties-to-even. Adding
   their subtotal gives 1.0000001192092896. Gap length times colour
   is not an ordered replay. This is a half-input arithmetic example,
   not W-3d's red. Preserve W and scene additions too.
2. **No implicit gaps for arbitrary runs without run events.** With
   moving overlays a D step can change the record and close the
   previous run. For example two identical translucent overlays
   separated by absence must not share one tone map if the outer
   views differ. One exact generalization would defer only the
   pair (D, all-zero raw overlay), storing the absolute progress
   separately in Run.closed.w and replaying the gap *including*
   both possible splits. That requires both n and k and a full
   multi-run state; no quantitative win established here.
3. **Dense changing full-screen geometry** with every contribution
   different from D saves nothing and adds comparisons. Alternating
   empty and busy neighbours can leave most memory transactions and
   wave work intact. Isolated D steps within nonempty pairs do not
   qualify either. Do not infer bus savings from the table.

**Handoff.** First compare ordinary vs gap-aware 32 B with the same
one-view lifetime, full camera motion, held overlay and captures of
all linear words and opening IDs, including a forced replay. An
eight-step small synthetic arithmetic fixture fits one CPU process
but cannot decide this: the necessary measurement is native, on an
already authorized renderer lane, at 1080p with one slot, also dense
and interleaved losers. Count skipped groups and actual reads/writes
or issued transactions where available. Decline a universal change.
