# A compact producer sidecar for exact revisions

Portable headers c33f1adb8, perf/c11/pq_incremental/support.h and prefilter.h
beside plan.h (also compatible in design with the policy B plan interface).
No change to software outside this private trial. Fixed Hybrid64 transparent
overlay, 0.05 tolerance, standard four samples, IEEE without contraction,
one-step verified snapshots, no Tier 1, 1920×1080 or 3840×2160. Colour
and four sample alphas, **never picks**. A source is usable only when a
caller has already checked the old image against the original manifest and
keeps the output transform, epoch, extent, background and sample settings
fixed. Neither raw pixels nor a digest of rendered output drive damage.
This is not a certificate that lossy decoded history is an exact source.

### What worked, including cold cost

[Replays](book.tsv): book4m is the 16 original and revision packages at 1080,
one 4 MiB budget per shot, old image available on request. Commands mode.
Both streams match the exact C11 Linux keys. First credit same-position key
equality (10,081); among 11,326 changes also credit adjacent revision holds
(3,002) to both arms. These are **ordered revision** counts, not the earlier
independent pair protocol. When skipping entire cuts an adjacent hold must
really have a predecessor staged. C11 confirmed zero broken holds on the
six-frame mapping. Includes 7,092 local, 3 no-damage, 1,229 dense refusals
(47 all changed, 827 all selected, 355 exhausted on new bounds).

* Revisions only: **12,880,381 / 67,424,400** output cells incl 19,506
  clears, 41,508,181 / 105,714,935 segments, 217,636 / 957,244 current
  draw expansions **including failed attempts**. No old expansion. For
  physics, though, 112,137 expansions vs 89,931 dense. It can lose.
* Including original production: 130,233,181 / 184,777,200 cells,
  211,863,687 / 276,070,441 segments and 1,963,207 / 2,702,815 expansions.
  Cold overhead on top of dense: 28,326 lookups, 14,488 extra key hashes,
  1,745,571 boxes over 130,263,739 input points. The 16 metadata sets
  use 7,838,564 bytes in total, max 2,550,648 individually; fixed reserve
  4,194,304 each (not a global pooled cache).
* On revision we re-evaluate old snapshots only for probes: 182,908,056
  old bytes generated. 16,648 position lookups including preflights,
  16,648 extra frame hashes (old and new), 889,793 draw comparisons,
  946,948 old support reads, 11,067,015 row probes, 62,225,204 bytes of
  gathered sub-snapshots. Common inputs 398,411,396 original and 398,591,196
  revision snapshot bytes. This doesn't price the decoded old image or the
  full encoder input. CPU program counts here do not give device timings.
* Flight: all 89 changed positions admitted. With immediate holds the
  2,217 draws × 286 original non-holds need 2,536,248 bytes of bounds plus
  14,400 bytes of directory. 4,477 new draw expansions vs 197,313. At
  4K (book4k) the same metadata size gives 130,118 / 2,883,600 cells
  over 89 changes, plus 9,266,400 both cold. At 1080 with 1 MiB instead
  (book1m), only the first 146 positions fit, missing **every** change.
  Cold 1080 writes 2,316,600 both; warm 36,123 / 720,900 with 4 MiB,
  720,900 / 720,900 with 1 MiB. No original snapshots regenerated on
  those 89 misses.
* Pixel control book18: positions 174..191 of Flight. 11 local changes,
  4,077 replacement cells, 36,076 segments, 363 selected draws. The
  delivery lead's separate software-Vulkan check 4184b897e reports exact
  file comparisons in 18-position windows of Flight, recap and physics.
  C11 independently matched all 11,326 changed-position keys against the
  exported routes. Use --routes with a new private gzip path to reproduce
  that CSV. Hold requires a staged predecessor; same and local require a
  checked old source, other results require fresh. Only local has dirty>0.

### Record once, without predicting the edit

A SupportBook belongs to one original and one configuration. Array indexed
by position: 32-byte canonical frame key, two 32-bit integers for offset and
count. Store four bytes per draw: half-open left/right columns in six bits
each, top/bottom rows in ten bits each. Holds link their immediate matching
predecessor without appending. Full capacity is reserved, including all
position headers, and each non-hold fits in full or doesn't get stored.
No eviction, no partial entries, no reprioritizing based on the future.
If even headers don't fit, disable the book. Caller manifest keys (32n),
verified packages, snapshot evaluation, output history and transient
assembly memory are **separate**. Capacity is array payload, not RSS.

During original dense preparation pass the actual input list with its
snapshot and manifest key to add. Rehash, check geometry context and store
bounds **before raster**. A successful same-position lookup alone is
insufficient: revision recomputes both snapshots' section and frame hashes,
checks both expected keys, requires identical view and empty/equal Tier 1.
Reject unknown source, missing entry, different keys, changed context, ID
demand and all-changed. Replacing an immutable source in place isn't allowed.

### Execute a revision

Compare ordered draw values; resource references in verified packages are
content identities, inline verbs/points exact. Include transforms, stroke
style and scene map, fill rule, colour, opacity and entity. With equal count
match slots; otherwise retain only an exact common prefix and suffix.
Unmatched **old** slots can be anywhere in the order; union their stored
supports first. Gather only unmatched **new** slots into one temporary
sub-snapshot for stock expansion. Union their new supports. Every changed
draw was considered even if it has no old commands. Include every still
contributing overlap, gathered separately from current values. Merge the
two subsequences by current slot order, not by entity. Return the owning
Revision through the last strip build; both path deques are frame-local.

The remaining cells keep the original active subsequence and edge
participation. For a changed cell the builder has all contributors in
order and all the edges needed for Hybrid classification. The geometry
argument and limitations for whole-draw bounds are at private 2c38c9eb6
geometry.md. No lateral clipping or removal of isolated contours. Empty
overrides really clear. At most 8 grids plus both draw counts of row
probes, ≤4,096 overrides at max extent 16,384. No use of stored strips
even on paint-only changes. Decline if no active on-screen support can
be spared (except pure removal to an empty list). Refusal builds fresh
and charges any expansion already attempted. The stock dense grid on
the selected list followed by compact is deliberate for the portable
file-comparator interface; this arm does not take S's CPU header credit.

### Reproduce

Build as in README. Start with `pq-corpus --controls`: wrong key, unavailable
source, ID request, undersized arena, hold, extent, background, reordering,
deletion, subpixel, all-changed and all-selected controls. A deliberately
disabled book failed the retention control before implementation. Run
in an isolated working directory under tools/env with prebuilt packages:

```sh
h=1080; budget=4194304; label=book4m
PQ_SUPPORT_BYTES=$budget build/release/bin/pq-corpus "$h" commands 0 0 \
  "$r/input/$name.pldn" "$r/edits/$name-edit.pldn" > "$r/$label-$name.log"
python3 -I perf/c11/pq_incremental/book_totals.py "$r" "$label" "$h" "$budget" "$name"
```

Use C11's corresponding NAME-edit.json (original_sha256 and sha256) and
NAME.keys.gz (JSON array of original and revision key arrays) under edits.
The reducer checks both SHA256s, every position and key, holds, stored slot
coverage, capacity, lookups, rehashes and fallback accounting. Keep all
positions. For the independent source-control window use pixels 174 18
and reducer --first 174 --count 18. No outputs read for admission. The
oracle builds original and fresh revision strips **after** a patch decision,
checks every command/paint/mask/data value through indirections and in
pixels mode compares resolved float bits, point alphas and witness IDs.
A hold or unchanged manifest key uses existing colour semantics, not an
ID promise. A refusal charges the measured fresh work rather than doing a
second identical build. No codec or GPU use.
