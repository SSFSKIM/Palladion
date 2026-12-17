# Contact-sheet picks: share answers across changing poses, not just whole frames

This experiment asks for the same sparse set of output positions on
each pose of a 2D animation, then on an edited animation queried out of
order. It concerns **opening-step overlay entity IDs only**. It is not
a proof about colour, opacity, later shutter steps or 3D. A change in
paint order, path, grouping, query coordinates, pattern, raster extent,
tolerance or rule invalidates the plan, not a handful of cached rows.

[Driver](sheet.h), [raw counts](sheet.tsv). The test reuses the
[previous](point.md) synthetic 1920×1080 fixture, 2,513 rectangles
including the deep stack, 16×16 box plus the same 4,096 scattered
requests. The frozen opening has 10,052 flattened segments and 71,901
commands. No SDK, package rebuild or schema migration. The input is a
valid immutable program already containing expanded paths. Fixed
Hybrid64, standard positions and 64×4 strips.

## Why interleaved tracks work

A covered positive-alpha draw writes its entity at position zero.
Label eligible input draw i by i+1 in the original paint order, not
by entity. Zero now means uncovered. Within a track, solve the same
[point winding](batch.md) under the live transform and activity.
The winning ordinal at any query is the **maximum** of those track
answers. Track members need not be consecutive. Each draw's winding
and gap convention are independent of which other draws cause Hybrid64
to choose a mask rather than analytic coverage: the position bits agree.
Relabel each final winning ordinal from **this** pose's entity map.
A foreground entity of zero therefore still masks a prior overlay ID.
No old ID is ever evidence for this result.

Each animation instance owns three fixed tracks: scenery and two
independently moving sets of interleaved draws. The track assignment
is authored, not discovered from the output. At each request the
program supplies the three translations, three visibility bits and
entity mapping. These are the complete variable inputs. Key by both
float bit patterns (signed zero included) and activity, one key per
track. Whole-pose control: same bank capacity in bytes, each record
keyed by all three inputs and storing the whole winning ordinal array.
Neither arm knows later positions or the edit at fill time. Never look
up by temporal offset, panel index, pixel equality or entity ID.

## Admission and invalidation

* Bind the track lists once in source order. A track entry holds
  4,352 u16 winners, with a retained key; a disabled track stores
  zeros. Linear key search, 16 entries per track, FIFO replacement,
  no recency adjustment, writes priced even on the first query.
  The whole control gets all 48 slots. There are no stored images or
  global per-frame answers in the split plan.
* A key miss can't use the old entry. Compute its replacement,
  retaining other tracks and even older versions if still resident.
  This is logical invalidation, not a sweep over guessed dirty pixels:
  changing a track can expose a different winner anywhere. Re-merge
  **every** requested position, including during a label-only edit.
* Bootstrap all tracks on the first request. When all tracks miss
  thereafter, use a single current cold solve without insertion.
  This limits wasted work on a pan, but cannot adapt to a wholly new
  repeating sequence. It does not save the key probes or initial plan.
* First visit 16 panels chronologically; move the second animated
  track for panels 3–12 in the edit, turn it off at 6 and 11, relabel
  at 1 and 8, visit in order (7j+1) mod 16. Do not clear the bank at
  revision. A separate pair resets everything and also translates the
  entire scene fractionally at every pose with an additional edit shift.
* After both candidates, compute a fresh full-list cold batch and
  a grouped current-strip lookup, and independently resolve the
  entire stock strip buffer. Check every ordinal's returned **entity**
  against all controls. Only the verifier holds the original ID arrays
  to count actual changes.

## Results and decision

**If valid current strips are already available, use them.** With no
section, it is worth testing a fixed selection factored by track for
repeated local edits, not for global motion. This is only an operation
census: a command-word read, a comparison, a segment and a label
lookup are not commensurable. No timing or corpus inference.

For original plus local edit, 139,264 requested positions:

* Fresh cold builds 321,512 segments. The whole control reuses 6/16
  edited panels, builds 261,200 segments, and pays 15,789,420
  comparisons including sorting the requests on every miss. Splitting
  takes 12,692 + 760 = **13,452** segments and 3,687,501 comparisons.
  It takes **43** separate cold calls vs 26 whole, often on tiny
  sublists. No free shared query sort. Initial discovery is one pass
  over 2,513 memberships. The split plan is 444,296 B including all
  unused slots, member lists and counters, excluding input program
  and output. The queries occupy 34,816 B of the shared input.
* On the edit alone: 391 entry probes, 36/48 track hits and 12
  replacements (including two disabled states). Refill writes
  52,224 ordinals. Recombination reads 208,896 ordinals, does 139,264
  max comparisons and 69,632 label lookups. Every pose also writes
  4,352 output IDs. The same complete merge is paid on the original.
  Across both sheets, reads plus writes of stored u16 ordinals cost
  1,227,264 logical bytes. There is no eviction sweep or per-output
  invalidation mask. Replacing indices in a new scene is not covered.
* Of 8,928 changed answers, 4,352 are from the label-only panel, 178
  from motion alone, 46 from disabling, and the rest from the combined
  motion/relabel panel. 18 change to zero. A separate fixed-placement
  active / disabled / active sequence validates 3511 → 3510 → 3511 at
  one foreground location as well as all other positions. The unshared
  control failed the repeated-static-work check; removing activity from
  the key failed this sequence with `stale activity`.
* On the edited sheet **given strips**, scalar queries inspect
  848,697 command headers. Grouping inspects 325,039, costs 974,096
  sort comparisons and still reads 154,201 mask words. **Building
  those strips** if absent costs 160,680 flattened segments, 1,152,915
  commands and 18,342,040 data words. No charge for colour solve in
  any candidate.
* Under global motion, 31/32 poses bypass after bootstrap. No segment
  savings vs fresh (321,320 either way); still pay 93 track probes,
  the full reserved bank and 142,523 extra comparisons at bootstrap.
  A single recurring track need not guarantee savings either, e.g.
  a small recurring mark over expensive changing backgrounds.

## Reading and reproducing the table

For each stage the fresh, whole and split rows report: cold calls,
draws visited, draws flattened, segments, pieces, event records, sort
and search comparisons, largest cold workspace as in [batch](batch.md),
record probes (one or three motion tuples per key), hits, evictions,
u16 writes, u16 reads, max comparisons, bypass calls, draw records
bound, late label lookups, membership visits and retained plan size.
Bound records include label assignment on direct fresh/bypass calls;
late lookup is only the extra ordinal-to-entity pass. In addition to
workspace, each cold call uses the bound sublist and a temporary
u32 answer per request. Not peak RSS, bytes moved or timing.

Strip rows: stage, full segments, commands, data words; then grouped
queries, headers, command first words, offsets, alpha bit words,
mask halves, paint alpha reads, ID reads, sort comparisons; total
changed answers vs corresponding original, then local-only label-only,
motion-only, disabled and changed-to-zero counts (last overlaps).
Scalar rows: stage, queries, headers, commands, offsets, alpha and
mask words, paint alpha reads, ID reads, longest search.

All 278,528 positions over both pairs were compared to fresh CPU
resolution on each arm. Standard library sorting counts can vary.
On the assigned Linux CPU, from the private pin:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" sheet
build/sheet | cmp - "$d/sheet.tsv"
```

Also rerun the [original checks](point.md) when changing the shared
fixture. Their three tables were byte-identical after extracting the
backdrop.
