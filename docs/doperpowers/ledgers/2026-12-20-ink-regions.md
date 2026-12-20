# A persistent ink change in a moving illustration

**Question:** if every picture misses, can an editor keep most of a
lossless intermediate without reading back the old pictures to find
what changed? This is about two immutable revisions in private scratch,
not a new cache, video codec, or production sink.

## Trial boundary

Source `5fd1e8cfadc2baabd121126d1d5abb594886f980`, direct child of
`b7cc909b2`. Under the advisor's Linux guest guard (one pinned CPU,
nice 18, 1 GiB ceiling, 600 s, short absolute private `TMPDIR`):

```sh
tools/env ninja -C build/release -j1 pq-ink-regions palladiond
tools/env python3 -Bu cpp/media/tests/delivery/ink_regions.py
```

Use the real illustration's four consecutive flight frames [198,202),
60 Hz, eight authored instants per picture. Replace the wing disc and
band orange (#FF692D) with turquoise (#00CED1) on a staged copy. No
painted rectangle on decoded pixels or old trajectory inventory.
Require four distinct CPU frame keys in each window with no intersection.
The SDK's build-only daemon has a private socket and cache root; the
trial verifies both packages with `pld-ir`. After sealing the candidate
it rebuilds each package on the same staged script path, requiring
matching package hash, file SHA-256 and ordered frame keys.

## What constitutes a reusable region

Each 1920×1080 picture has 15 × 9 regions of 128×120 pixels. Each
contains exactly 2 × 30 entire Hybrid64 strip headers. This matters:
the original command order, coverage-base offsets, sample pattern and
4×4 complex classification still apply. A cropped scene rendered from
scratch would need a different proof at its new edges.

Cold discovery scans the eight poses' actual command headers and paint
references. Mark a region whenever a command using one of the four
target fills reaches it, even when hidden. The edit selector is known
on the cold path. This is not evidence that an arbitrary edit arriving
later can discover support at this cost. The old index retains a
commitment to the full evaluated snapshot and the union of marked
regions per destination. No cross-time matching.

At repair the new snapshot must differ by exactly the ink substitution
in this restricted fixture. First expand its own display lists and
resources. Then normalize only the matching opaque, non-stroked fills
in the private snapshot buffer, exactly four per step. Compare the
complete normalized buffer hash with the cold commitment. It includes
geometry and resource hashes, opacity, order, view and background.
Changed alpha, a moved draw or an unrelated edit is not admitted.
The display lists already own the **edited** colour. Every pose still
builds full strips. Resolve only the selected headers as a 128-wide
stack; keep all eight binary16 components for the ordered shutter run
test. Decode the actual signed background to the uploaded half precision.
Output is colour only; no pick or ID reuse.

## Accounting

* Both whole pictures and regions use independent Zstandard level 1
  records with checksums and content size. These are matched controls,
  not the daemon's level-3 cache wire. Each region submits 61,440 B
  versus 8,294,400 B per whole picture. Report the call count too:
  cold has 540 records against four.
* Count both versions' backing, not just the patch file. The 5,168 B
  region index per version includes positions, frame keys, snapshot
  commitments, support and offset/size pairs. Each whole index is
  200 B. Keep the old payload, **including** superseded records.
  A new index can reference either backing. No compaction is free.
* The repair process reads one old directory and no old colour payload.
  That does not mean no reads. Charge the full snapshot normalization
  hash, discovery, expanded geometry, rebuilt strip program and selected
  header copies. Discovery fields charge the inspected RGB or RGBA
  tuple, two header words per header and one command word plus a paint
  membership byte per scanned command. These are logical operand prices,
  not hardware traffic. Program sizes are not memory bandwidth.
* Cold packing gathers all pixels into tile order. Repair natively
  produces that order. Full playback still reads all selected compressed
  records, decompresses 33,177,600 B per version and scatters the same
  number of bytes to row-major pictures. Reads use exact `pread`
  extents, not claims about disk blocks or filesystem readahead. Count
  the separate verifier's sealing passes and stale-control reads too.
* Each version's independent dense rendering supplies the whole-picture
  control. Check directory shape, frame order, exact extents, compressed
  record count and size, and rejoined RGBA against that fresh rendering.
  Require a valid obsolete record at its real tile location to fail the
  pixel comparison. Both test arms share Tier 0 and the colour fold.
* Any later ordinary full-window RGBA video encode still needs four
  submissions and 33,177,600 logical bytes. No timing, device, stock
  encoder speedup or production artifact follows from this comparison.

## Result: cheaper lossless repair, not cheaper strip preparation

Advisor run at `9c5ec3808` (same probe files and Tier 0), receipt
`4b5928bca:docs/doperpowers/ledgers/2026-12-20-ink-regions.counts`.
Both packages repeated exactly, all eight ordered pictures matched the
fresh renders, and an intact prior tile at position 198, region 22
failed the comparison. With no whole-key hits the edited version still
inherited 513 of 540 records. The 6, 6, 6 and 9 selected regions cut
both resolve sites and colour encoder input to 5% of dense. They did
not reduce path expansion or strip generation at all.

| Logical quantity | Whole pictures | Independent regions |
|---|---:|---:|
| Original backing B | 2,163,130 | 2,190,987 |
| Incremental backing B | 2,173,944 | 288,396 |
| Both versions retained B | 4,337,074 | 2,479,383 |
| Edited resolve pixel-poses | 66,355,200 | 3,317,760 |
| Edited encoder calls / input B | 4 / 33,177,600 | 27 / 1,658,880 |
| Edited full playback payload B, excluding index | 2,173,744 | 2,197,545 |

For repair, the old directory read plus 851,328 B of pigment fields
and 8,421,616 B of snapshot hashing are smaller than the 31,518,720 B
saved in colour input. That comparison alone misses 70,944 expanded
draws (28,609,539 B including paths), 167,193,480 B of generated strips
and 207,360 B of copied headers. Cold discovery also inspected
10,560,329 B of fields. The extra full-picture gathers at cold and
scatters at playback each move as many pixels as a whole encode accepts.
The case for this design is strongest for repeated edits before export.

## Follow-up: reuse coverage, not rendered samples

Private child `964b6e44d5e395b97ae81f85a5227edd71fb3de5` of
`5fd1e8cfa`, same runner and limits. To avoid repeating all that geometry,
keep the strip programs for just the 8×4 cells touched by wing commands
in **any** pose. Every selected cell needs **all eight** poses, including
the moving background when the wing isn't there. Cold now stages eight
full strip buffers per exposure until the union is known. Track this in
strip capacity and process peak, not persistent backing.

The CPU resolve works independently on complete 4×4 domains. Keep
their complexity flags, sample bits, paint order, and clipped runs of
the original column-major mask or analytic data. The last opaque fill
covering an entire cell resets its colour fragments, point transmittance
and entity, so earlier commands there can be dropped. This does **not**
preserve diagnostic overflow counts. A pose-local palette keeps both
float and fixed colours. One checksummed Zstd1 stream per exposure holds
the union and its eight programs. A separate 176 B index records extents,
word counts and raw digests. This is a private same-binary wire.

The same native snapshot and full normalization proof still run. Reject
an otherwise valid program retagged for the next position on the stored
snapshot alone. Only after proving identity, patch the two colour
representations, replay as an eight-wide stack, fold in shutter order
and scatter directly over decoded donors. Unlike the first probe this
reads the selected **old** colour records, to preserve unmodified cells
in the larger 128×120 storage units. Require donor decode bytes to equal
repair encoder input and old compressed reads to equal obsolete payload.
Keep the independent dense checks, rebuild, stale tile and stock debt.

Count generated full strips and reconstituted compact strips separately.
Zero expanded draws would not mean no draw visits. Count extraction
source fields (including repeated scans), program compression inputs,
hashing, decoding, compact reconstruction, donor reads and scatter;
these are logical volumes, not a sum of bus traffic. With unchanged
colour outputs the sidecar has 1,857,691 B of headroom before the
two-version storage advantage vanishes. Any further amortization assumes
new independent recolours of that same support and equal patch sizes,
not measured additional revisions.

### What replay bought

Advisor run `6e5030a12`, receipt
`baa402896:docs/doperpowers/ledgers/2026-12-20-ink-programs.counts`.
Both SDK rebuilds and all eight dense comparisons passed. The four
colour files (two indices, two payloads) kept their earlier SHA-256s.
The retagged program at 199 and old tile 22 at 198 both failed.

* Cold: 754,236 B of program input compressed to 190,677 B plus the
  176 B directory. Including colour, 2,381,840 B cold and 2,670,236 B
  for both revisions, 1,666,838 B below whole pictures. Strip capacity
  peaked at 42,764,592 B; process peak 270,996 KiB. Extraction charged
  1,758,924 B of source operands beyond the original discovery scan.
* Repair: 467,523 B of backing reads = 190,853 programs and directory
  + 5,168 colour index + 271,502 donors. Decode 754,236 B of programs
  and 1,658,880 B of colour. Reconstruct 1,142,664 B of compact strips,
  rebind 128 paints, resolve 2,744 cells × 32 pixels × 8 = 702,464
  pixel-poses, scatter 351,232 B. No path fetch for expansion, display
  list or full strip build. Same 27 colour submissions and 288,396 B
  written. Peak 106,624 KiB. No elapsed-time claim.
* Backing reads exclude package I/O, evaluation, verification and
  in-memory proof. Repair still hashes 8,421,616 B of snapshots and
  754,236 B of programs. Discovery's 858,704 B = 70,944 RGB triples
  plus 461 palette RGBA tuples. Field counts omit pointer/index walks,
  opacity/stroke/flag checks, normalization stores, temporary maps,
  copies, allocator traffic and the resolve's repeated operand reads.
  Separate verifier: 10,336 B directory rereads, 5,340,472 B seals,
  plus dense controls, rejoin and negative reads.
* Exact decoded colour is not a complete file. The edited directory
  borrows 1,914,317 B from the original. Independent tile records are
  neither row-major pictures nor stock video packets. The whole control
  was encoded from fresh renders, not spliced from these records. Stock
  export still owes a full rejoin, four ordered inputs (33,177,600 B),
  encoding, timestamps, mux and finalization, then file verification.

### Unknown target: promote on first use, not on the cold render

No full-program compression measurement here. Keeping the stock
167,193,480 B stream would need about **90:1** including indexing to
fit the 1,857,691 B two-version margin. That is a budget, not a bound
on a different representation. Don't scale the wing's compression by
area or count sparse analytic cuts as complete stock coverage.

Keep ordinary colour regions. On an unanticipated edit compare both
evaluated snapshots by position, pose and original draw ordinal, allowing
only opaque solid RGB changes. Charge fetching and evaluating the old
package, or retain a normalized snapshot digest plus exact old RGB by
slot (851,328 B raw for every draw here, before framing or sharing).
Never identify a changed draw by shared pigment. Refuse geometry,
activation, order, view, sample-setting or alpha drift.

On the first eligible miss, pay for one edited geometry pass. At
`baa402896:perf/c11/pq_incremental/n1/`, use `motion::Gate::roll`:
each borrowed band exposes eight ordered stock streams and paint-rank
to draw-ordinal maps at once. Union touched cells **within that row**,
repair from the new commands, and save only their closed programs before
the callback expires. Charge gate, classification, rejected work and
staging. Do not reuse colour-dependent equality decisions after a
rebind. The `retained::Producer` single-program fill path does not cover
this moving stroked flight. Keep a bounded promotion only for small
support; replay later edits against the pinned base when all changed
slots are covered. Otherwise regenerate or fall back. This is a proposal,
not a first-edit speed result.

## First-edit promotion trial

Private source `458f4c0f2bef5d73bef879048402d2488130828f` on
`baa402896`, same guest runner. Scope is still four flight exposures,
opaque solid fill RGB changes, CPU colour only. Both edits branch from
the same immutable original; the violet version needs the promoted
program but not the turquoise pictures.

1. Before staging any edit, render the original through the incremental
   producer's rolling bands. Save colour regions, the snapshot commitments
   and one Zstd1 record per exposure of **every** draw's raw RGB words,
   in order, plus position and eight draw counts. This adds 851,472 B of
   compressor input and a 176 B index. No support marking or coverage
   persistence at cold. Resolve and fold within each four-pixel band.
2. For turquoise, compare the two ordered RGB sequences, saving changed
   slots by pose and ordinal. Substitute those slots' old bits, hash
   the entire snapshot against cold, undo the substitution. Run the
   rolling producer on the new values. While all eight streams coexist,
   union the changed commands' 8×4 cells, gather their full shutter
   programs, and retain the ordinal lists and tagged palettes. Limit
   admission to nonempty support at most one eighth of an exposure.
   Consume the newly assembled words directly, not via a disk reread.
3. Repeat the comparison for violet. Require **exactly** the promoted
   ordinals at each step, rebind float and fixed paints from that
   snapshot, and prohibit another geometry pass. Both edits decode only
   replaced colour records from the original. A separate SDK build of
   violet with approach lift 35 → 75 must decline at 198 via the same
   snapshot check before publishing output. The three admitted versions
   owe independent rebuilds and dense comparisons.

`strip_B` and `expanded_B` price the dense control, **not** rolling
production. Cold and promotion each owe 1,080 band callbacks, gate
stroke expansions, full header/command/data emission and the unused
Wide classification (`unused_gate_proof_B`, already included in the
per-exposure proof lines). No colour-dependent sharing decision is
inherited. Also charge capture, wire assembly, RGB and program codecs
and hashes separately. Named peaks exclude allocator and internal
scratch; don't sum peaks or treat field counts as timing. The probe
aborts on failed admission; no production fallback or atomic commit
protocol is tested.

### Result and close

Advisor pin `f43a5c10d`, receipt
`9ae1fb3f4:docs/doperpowers/ledgers/2026-12-20-ink-promotion.counts`.
All 12 ordered pictures were exact after the SDK rebuilds. Both stale
tiles and the retagged program failed. The changed lift declined at
position 198 after 6,220 B of backing reads and one 2,105,404 B
snapshot, before any row, program payload, colour decode or output.

| Stage | Backing read B | New backing B | Gate rows | Resolved pixel-poses |
|---|---:|---:|---:|---:|
| Original | 0 | 2,193,963 | 1,080 | 66,355,200 |
| First edit, including promotion | 279,646 | 479,361 | 1,080 | 702,464 |
| Second edit | 470,611 | 286,905 | 0 | 702,464 |

The ordered RGB file and index cost just 2,976 B here. First edit
adds a 190,965 B program bank beside 288,396 B of colour. Both edits
found 128 changed slots, used 2,744 cells and decoded/re-encoded 27
colour records each. Each still hashed 8,421,616 snapshot bytes and
851,472 RGB bytes, plus 754,876 B of program. Total backing 2,960,229 B
vs 6,507,709 B for three whole versions; no stock export included.

**Promotion avoids geometry only from the second edit.** Original
and promotion each paid for 70,944 draws, 17,177 stroke expansions,
4,147,200 header, 11,762,600 command and 146,841,568 coverage bytes,
plus 55,537,308 B of unused classification operands. Rolling limited
the named producer peak to 7,998,372 B; capture peaked at another
358,960 B and joining it copied 754,332 B. Replay needed none of that
producer work but did reconstruct 1,142,664 B of compact strips.
Keep this evidence for repeated edits to the same slots. It does not
show that a first edit accelerates, that other targets have small
support, or that an RGB witness covers a moving outline. Colour-only
investigation closed.
