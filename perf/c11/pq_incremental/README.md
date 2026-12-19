# Private C11 package replay

## Start here

- [Control bounds at 8×8](bands.md): identify the large expanded outlines
  and compare per-band intervals with exact winding across the gaps.
  [Direct gather](bands.md#direct-gather-distinguish-empty-from-held):
  separate empty blocks from held ink before reading overlay records.
- [Cubic capture support](cubic.md): the line-only proof's limit,
  [two extracted blinks](cubic_blink.tsv) and [15-group fixture](cubic_lift.h).
- [Reuse prepared rows](packets.md): isolated bands that can skip CPU
  geometry work without changing the dense product or reusing old IDs.
- [Pre-strip shutter proof](projection.md): bound changing rows under
  reorders, duplicates, changing camera headers and ID-only edits.
- [When a colour hit still rebuilds strips](shadow.md): opening IDs,
  graph shadow production, [CPU relabel check](ordinal.cpp) and the
  limit of looking past camera-header changes.
- [Skip zero writes and read directly](pages.md): pair the real producer
  and 8×8 consumers; guarded dense versus packed cells, including slot costs.
- [Zero-default Y5](blank.md): store only certified support and read
  exact dense records on demand; compare lookup and edit relocation.
- [Whole dense scheduling](schedule.md): exact interval placement, return
  visits, cost-weighted re-emission and the retry capacity penalty.
- [One dense overlay plus changed records](anchor.md): repeated pose,
  eviction, edit and external input against dense recycling and broadcast.
- [Mixed run state](mixed.md): prove 8×8 overlay invariance from ordered
  strip inputs, compare cheaper presence tests and price false positives.
- [Adjacent half changes](halves.md): how small overlay-record changes
  interact with the run test. Inter-frame only, not shutter samples.
- [Single-buffer span sharing](spans.md): pack equal payloads once per
  frame without device residency. Includes math and flat illustration.
- [Single static encoding](patch.md): recover only newly complex edges;
  includes a matched two-page control and the dense loss boundary.
- [Resident admission](admit.md): cold content identity, conflicting
  generations and the publication break-even on the same sheet.
- [Direct consumption](stream.md): reuse a static command prefix,
  index coverage at the source, count 256-lane staging and barriers.
- [Track colour composition](dual.md): which static edges switch
  encoding under moving contacts, and the price of exact repair.
- [Stroke reach](reach.md): reject distant subpaths before expansion
  for sparse picks. Includes a long miter with no colour change.
- [Contact sheet](sheet.md): share opening picks by motion track
  across a moving revision. Includes invalidation and global motion.
- [Exact current picks](point.md): first-step overlay IDs directly
  from current strips, separately from colour-only reuse. Without
  strips [batch cold picks](batch.md) in a single geometry pass.
- [Repeated motifs](motif.md): certify narrow controls despite distinct
  double inputs. Includes shutter pressure and a phase-change failure.
- [Moving stroke windows](reveal.md): generate caps at both changing
  ends, retain exact interior joins, price both sparse and poor cases.
- [Encoder-wide allocation check](wide.md) and [site lifetimes](sites.md):
  private M4 follow-up; include the cost outside Path32.
- [Path32 allocation price](narrow.md): separate M4 engine pin, actual
  later-frame misses, hash buffering and conversion measured separately.
- [Guarded camera translations](pan.md): exact device translation can
  change colour; aligned and chronological multi-phase controls.
- [Hidden motion](hidden.md): an opaque cover can hide paint without
  hiding its effect on the next edge. Exact temporal class certificates.
- [Playback](bounded.md): 16 complete 2D timelines, 1080p and a 4K pilot,
  proof/fallback counts, operator costs, original revision controls.
- [Revision baseline](book.md): keep 4 bytes of support per draw instead
  of original paths or strips. This is metadata, not the old image.
- [Ordered matching](order.md): two separated edits need not invalidate
  the slots in between. Includes the full-vs-compact preparation distinction.
- [Stream stroke joins to edges](drain.md): retain endpoints, not a
  second whole path. Physical addressing through Hybrid64 row assembly.
- [Single-sample stroke proof](piece.md): exact cuts on new cubic controls
  after credit for whole placed-stroke reuse.
- [Moving expression fields](driver.md): cut shared block work inside
  actual per-instant path calls, after the Worker's own memo decisions.
- [Placed geometry novelty](novel.md): cost above existing reuse, before
  row processing, including bounded copies and worker assignment.
- [Optional row support](row_support.md): use spare book bytes on conservative
  polygon footprints; price the extra proof against the C11 locality join.
- [Direct Worker assembly](worker_rows.md): private producer interface and
  sparse CPU headers. Use `description_totals.py --direct` for this driver.
- [FrameDescription consumer](description.md): build the witness from the
  renderer's actual inputs and bridge only selected current draws.
- [Block witnesses](witness.md): dropping the old evaluator trades hash
  work and memory pressure against larger dirty regions.
- [Expansion](expansion.md): complementary case where an expanded base
  is still available. Different memory assumptions.
- [Header and row preparation](rows.md), [hollow outlines](outline.md)
  and the [initial pilot](results.md) explain what the earlier policies missed.
- [Four-record coverage](leaf.md): what dropping fine witnesses would cost;
  no assumption of access to N1 identity leaves.
- [Raw overlay fixture](native.md): validated native Vulkan and Metal on the reviewed pin.
- [Single CPU diagnostic](diagnostic.md): compare proof and preparation
  inclusive of cold starts, and the cost of admitting full-selection work.

Portable reproduction and individual pins are in each study. The GPU trial
lives on the separate unmodified a702f5cde pin. A kernel fixture pass there
does not validate these later policies or their throughput.

## Which version?

This is a private experiment log with reproducible local pins, **not a recommended
production policy**. The [initial results](results.md) compare A–C, including
an independent challenge (A) and full 1080 development sweep (C). The
[outline test](outline.md) (D, 9d20fa4a6) and [direct assembly](rows.md)
(S, 3a0cc3c20) keep the same wire format and scope. The original challenge
is a disclosed regression for everything after A. Only the historical A
predicate matches the native procedural fixture. No inference from any of
these replay results to timing on a device.

F (db50d44f1) builds on S. Count active, nonempty draws when deciding if a
local selection is actually full preparation. After two consecutive non-holds
refused for extent having spent at least two grids' worth of outline work
each, take dense immediately on the next 16 non-holds. Don't scan or re-test
for early admission. Holds consume no attempts. Reset on an independent
original-revision pair. This only declines potential reuse; no new admission
depends on the previous hit rate. table.py checks the history and rebase debt
from raw positions. The `grid` field in S/F counts **all** assembled headers;
in A–D it counts stock grids only (see results.md for conversion).

## Policy C (bounded refresh)

Keep B, but count the actual segments built for local patches against this base.
When the total reaches eight times max(1, base segments), rebase on the **next**
otherwise local plan, before any new build. Holds, repaint and same don't trigger it.
Every dense build resets debt. This is work accounting, not image comparison.
A cold empty scene followed by a substantial introduction refreshes quickly; a
small stable moving foreground stays on its base longer. If the same complex
geometry keeps moving, refreshing can be wasted; count these losses too.

## Policy B (40eb83a29, follow-on, not the original unseen test)

Use the same protocol as policy A below. Replace pairwise overlap tests with
one bit per wide tile in a 64-bit word per row (30/60 columns). Mark old and new
support before admitting; deduplicate before applying the strip limit. Refuse
after 8 × grid + old and new draw counts worth of row probes. A scene with every
slot changing geometry refuses before marking. On equal count, slot changes include
activity, entity, fill rule and geometry. For unequal count, match exact common
prefix and suffix only; dirty both unmatched middles. Outside damage the active
ordered subsequence and edge participation are therefore identical. Inside damage
all current contributing draws are rebuilt in current order. On pure paint/ID
changes with stable active geometry, rebind paints. Picks still refuse. Keep a
single bounded base as in A, including the same extent and no adaptive threshold.

Run `pq-corpus --controls` for insertion, removal, returning to the original base,
reorder, activity, distributed subpixel motion, global movement and ID refusal.
To stage additional shots with the same SDK, put the three C11 release tools
(palladion, palladiond, pld-ir) in RUNTIME/cli and original C11 key streams under
RUNTIME/streams. Under tools/env, `python3 -B -m perf.c11.pq_incremental.stage RUNTIME NAME`
checks original keys and writes to RUNTIME/input. Add --revision for suite.edit.
These are trusted repository inputs, not arbitrary Python. Keep the challenge as a
post-disclosure regression only for all follow-ons.

## Original policy A (1502e65c8)

Base af966fac2. Opt-in offline CPU study; not part of a build, gate or cache contract.
Production preparation, Hybrid64, standard four samples, tolerance .05, one step, transparent
overlay only, 1920×1080 or 3840×2160. No Tier 1, picks or mixed effects. The goal is to
avoid work **before** strip building or resolve; the oracle only runs after the decision.

## Frozen protocol

* One package: play in order from cold, only the immediately previous equal frame key is
  free for **both** arms (colour, not IDs). A hold keeps the last view, including its
  override. No historical key cache. Two packages: at each position reset, cold original
  then corresponding revision. Report seeds and revisions separately and charge seeds
  in cold totals. Independent external C11 development challenge committed before
  disclosure: selection+edit SHA256 1900e2de34058aaa636bea2129772d4f3c604ea3b149ae2a57641347eb82a531.
  Both **pairs and ordered revision** from its specified start, 64 positions, 1080 pixels mode.
  No selection by outcomes. No tuning on project anchors.
* Identical plan.h to a702f5cde. One immutable dense base plus at most one current patch;
  compare to the base even after many local moves. A global frame-width change refuses;
  actual camera motion already folded into geometry gets no shortcut. A mismatch of
  count, entity, rule or activity, all-draw movement, all-selected, probe or area exhaustion
  or >4096 packed 64×4 tiles refuses. On refusal discard and rebase dense immediately.
  Retain at most 64 MiB of variable base recipe payload (paths, lists, CPU strips);
  above that don't retain the recipe. At most one dense Y5 plus 16 MiB override payload
  plus rank at these extents in a serial producer. This is **not** an allocator or RSS bound.
* Repaint scans pinned command incidence and remaps current active paints. Local uses
  old+new whole-draw support, builds all current overlaps in order, then compacts including
  empty replacements. The stock local builder still materializes a full CPU header grid.
  No knowledge of fresh strips, C11 visibility status, position, labels or output pixels
  in selection. No extrapolation to partial contour deletion or an arbitrary renderer.
* Every position gets an independent fresh build. Compare commands including complex bits,
  order, paint values, masks and data after slot/offset indirection, plus IDs except on holds.
  Cold and rebase check full strip equality. Pixels mode also resolves and compares every
  channel and point alpha bit and non-hold entity on every reuse; equal-key holds check
  colour and sample alpha only against the previous fresh output. Stop on first mismatch.
  Key equality never licenses serving a pick. Prior A→B→A, subpixel, boundary, clear,
  full-change and pan controls: a702f5cde and 308c633e4. Pilot: complete vertex_form,
  camera_pixels, illustration, recap and vertex_form paired edit. Additional development
  shots only following pilot. No throughput inference from this test.

## Replay

In an isolated checkout under tools/env, with a dedicated release cache:
```sh
cmake --preset release -DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/perf/c11/pq_incremental/attach.cmake"
cmake --build --preset release --target pq-corpus -j4 -- -l "$PALLADION_BUILD_LOAD"
exe=build/release/bin/pq-corpus
"$exe" 1080 pixels "$start" 64 "$original" "$revision" > "$out/pairs.csv"
"$exe" 1080 pixels "$start" 64 "$revision" > "$out/sequence.csv"
python3 -I perf/c11/pq_incremental/sum.py "$out/pairs.csv" "$start" 64 --pairs
python3 -I perf/c11/pq_incremental/sum.py "$out/sequence.csv" "$start" 64
```
Use commands instead of pixels for wide sweeps, 0 0 for whole timeline, and
`--keys NAME.jsonl.gz` on reduction to verify against the independently produced
original package stream. Require exit zero before reducing. With tools/measure only,
record diagnostic process ns (pool size 1). Snapshot+key common; expansion includes
list extraction, path decoding and stroking, common to both non-hold arms. Proof includes
dropping previous override, plan includes compact/rank and recipe accounting, dense_ns
is a separate stock build reusing output vectors. Excludes verifier, counters, final
destructors, package setup, device work, consumer and I/O. Same process, candidate first;
not a timing row. Raw hold expand/dense fields are verifier only; reducer excludes them.
seg=flattened segments; grid=CPU headers; tiles=resolve output cells including blanks,
occ=nonempty; cmd=resolved commands, complex=wide tiles with complex bits;
wire=logical strip+paint+index+rank bytes excluding push constants, alignment and padding.
d prefix=dense skipping same holds. Multiply tiles by 4096 for Y5 bytes written; a full
consumer still reads 4096 per destination. clear counts occupied base to empty override.
Host variable capacity bytes omit allocator/deque overhead, builder scratch and oracle.
temp covers selected/dirty vectors and local strips, not proof scratch. CPU base strips
for repaint are charged; no persistent device recipe. No residency or timing claim on GPU.
