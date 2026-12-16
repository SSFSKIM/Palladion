# Can the producer drop the original evaluator?

Experimental c6cf67001. The [ordered support arm](order.md) regenerates old
snapshots but not old lists. A block witness instead lets the revision
**decision** take only the revision snapshot, current resource accessor,
checked original frame key, expected current key, context, and retained
metadata. No original evaluator, geometry or path pointer. The old image is
still required downstream. The harness itself retains both packages to
reconstruct original strips **after** the decision for verification.

Keep the same 40-byte directory plus four bytes per draw. Add the two
32-byte section hashes for the fixed view and empty Tier 1 to each stored
non-hold. In original paint order, group 1 or 16 consecutive draws and
store one 32-byte BLAKE3 digest per group. The digest input is the ordered
concatenation of fixed 36-byte records (canonical Draw2D digest and explicit
little-endian entity). Include the entity conservatively; no ID reuse.
This uses the engine's content-hash identity assumption just like frame
keys. No short hashes, similarity threshold or use of output for admission.

Check the stored source key and current canonical key plus view and Tier 1,
then compare ordered equal-size groups, bounding lookahead at eight groups.
Every draw in both unmatched ranges gets the usual old/new support treatment.
This cannot improve support precision over knowing all the exact matches;
the question is what avoiding the old snapshot gives up. Charge the draw
hash and group reduction on each successfully stored original, again on
changed probes, and a new 32-byte-per-group temporary digest vector. No
partial entries. A held entry aliases its predecessor's metadata.

Use `PQ_PACK_FULL=1 PQ_GROUP=16 PQ_SUPPORT_BYTES=4194304` with the
[book replay](book.md) at 1080p, label w16 and --witness --full-prep
in the reducer; use group 1 and w1 for comparison. Both tested whole
timelines of physics, illustration, recap, standing_wave from cold. Extra
w16 pixel window at Flight 174..191: all 11 changed positions matched
fresh, 5,397 / 89,100 cells, no old snapshots for admission. Controls
check ordering, changed view, activity, implicit path dependencies and
unavailable source in the respective arms. Not a timing claim.

On these four pairs f48b0849e regenerated 103,463,344 old snapshot
bytes to write 2,977,014 / 20,250,000 cells, with 72,765 expansions
of 390,413. W16 eliminated the old evaluator but required 14,389,222
cells and 165,329 expansions. 880,600 original draw digests and 56,851
additional block digests on cold seed, then 390,413 draw and 25,643 block
digests at revision. Both arms pay 28,998,000 cells of original work
before revision. The coarse version is appealing for Flight (89/89
local, 42,282 override cells instead of 36,123) but collapses in physics
(7/925 local). A changing draw can force a large, unchanged neighbor
into the damage set. Reject fixed 16-draw blocks as a general solution.

[Per-draw witnesses](witness.tsv), w1, instead give 4,092,143 / 20,250,000
cells. They match every admitted position count on physics and standing_wave,
including failures of the full-selection guard. But they fill the arena
after only 82 Flight positions, missing all changes, and miss 57 probes on
recap. Each arm excludes both the old evaluator and all old geometry from
the decision. Neither fixed granularity dominates. A smaller hash is not an
acceptable remedy; vary block width only as a capacity decision.

### Capacity-aware width

e401aefbd fixes the choice **before** seeing a revision. At position i with
n positions in the shot, assign the remaining arena divided by (n−i) as a
soft byte budget. Use the smallest group in 1, 2, 4, 8, 16 that fits it;
if none fits, try 16. Never exceed actual remaining capacity. Reserve one
additional word per materialized position for the choice; an immediate hold
shares its predecessor and leaves more room later. The comparison reads
the **stored** group, never recomputes it from the revision, and refuses on
a missing slot. This is a chronological policy; order affects hit rate,
not a valid hit's pixels.

Use `PQ_GROUP=auto`, label wa; otherwise same commands and checks as fixed
groups. The reducer verifies each stride against the remaining budget and
both key streams, including holds, group counts, and that revision decisions
generated zero bytes of old snapshots. An initial reducer checked the
share **after** adding the current boxes. The assertion caught that accounting
error on recap at 1,004; it now checks against the available capacity before
the position, as the producer does. All raw replays are unchanged.

On the four pressure pairs, all 4,427 original positions fit. 2,988,769
cells vs f48b0849e's 2,977,014 of 20,250,000. 75,732 vs 72,765 new draw
expansions; 29,393,669 vs 29,091,593 segments. Extra cold work: 880,600
canonical draw hashes and 208,882 block hashes. On the edit: 390,413 draw
hashes and 143,618 block hashes. These are operation counts, not a reason to
assume the witness wins on CPU.

[All sixteen pairs](auto.tsv): 21,407 / 21,407 stored, maximum used
4,163,736 bytes on flask, in 4,194,304 reserved per shot. Adjacent holds
and unchanged keys identical to f48b0849e. 8,128 local, two zero-damage and
194 fresh. 5,377,904 / 67,424,400 cells vs 4,960,878 with old snapshots.
37,999,441 vs 36,561,025 of 105,714,935 segments. 150,687 vs 131,687
current expansions of 957,244. Eliminates the 182,908,056 bytes of old
snapshots regenerated for admission. Additional work: 1,745,571 draw
and 668,590 block hashes cold; 957,244 draw and 408,588 block hashes on
revision. 8,324 frame hashes and lookup probes on revision vs 16,648
each for the old-snapshot control. Same 117,352,800 cold cells both.
**Projectile** accounts for 398,489 of the 417,026 extra writes. Similar
aggregate hit rates can conceal much larger dirty regions.
