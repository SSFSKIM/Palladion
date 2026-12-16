# A four-record minimum: coverage proxy, not a new scene key

The question: how much more work is forced by grouping draws in fours
before even considering the savings from reusing identity work already
done? d6b092d47 uses the [capacity policy](witness.md), but starts at
4 and can go only to 8 or 16. Set PQ_GROUP=floor4, PQ_PACK_FULL=1 and
PQ_SUPPORT_BYTES=4194304. The short final group keeps its true length.
Same IR digest and entity check as the earlier test; the adaptive
width and **all** preparation, mapping, source demand, extent guards
and fresh checks remain. This does **not** time a cheaper hash path.

What 9a3bec1a0 actually offers, from cpp/scene:

* include/palladion/scene/leaf4.h and src/leaf4.cpp:66 use a different
  keyed BLAKE3 domain over four length-delimited Draw2 encodings,
  including the record count and padding. A four-draw slot count alone
  does not make these hash values compatible with snapshot witnesses.
* include/palladion/scene/description.h:91 and :189: entities are outside
  identity. In-view placement and stroke scale also need the overlay
  header. A changing camera can leave the entire list root equal. Require
  the full resolved context (including placement mode, header, normalized
  geometry, extent, preset and epoch) and never infer a pick.
* src/writer.cpp:1638–1703 builds the changed leaves; unmodified groups
  can skip leaf production. src/writer.h:137–142 deliberately does not
  retain all leaves. The current step carries roots, not a stable full
  leaf array. A consumer would have to acquire complete named witnesses,
  account for building missing leaves and byte retention, or conservatively
  give up. A pointer to the mutable writer's last state isn't a receipt.
  No edits to N1 were made.

The first four pairs preserved the same hold and cold denominators.
With the floor of four, 8,532,125 writes versus 2,988,769 with the earlier
adaptive policy and 2,977,014 using f48b0849e. **Physics** explains
5,389,446 of the additional cells over unrestricted widths. It incurs
618 all-selected and 13 new-budget refusals, vs zero combined before.
Flight doesn't change; recap adds 588 and standing_wave 153,322 cells.
Even perfect free access to four-record digests would not make those
admissions as precise as the earlier policy.

[All sixteen, 1080](leaf.tsv). Same 4 MiB reserve per original, 21,407 /
21,407 records fit. 11,697,040 vs 5,377,904 vs 4,960,878 of 67,424,400
warm cells (floor 4, unrestricted, old snapshot respectively). 47,042,605
segments vs 37,999,441 vs 36,561,025 of 105,714,935. Cold denominators
unchanged. Of 855 refusals (vs 194), 631 additional refusals are physics
and 30 are circle_area. The floor uses 18,790,948 bytes total across
all 16 books vs 30,218,628 without that restriction. These are used bytes,
not peak reservations. No old snapshot regeneration for either witness.

### Secondary record experiment

125313d53, PQ_GROUP=refine4, label r4 and --refine in addition to
--full-prep --witness. Keep the four-record floor. For a position with a
four-record group width that fits its current share, each additional
40 bytes can buy a draw index, entity and canonical record hash. Allow at
most ceil(draws/4) such witnesses **total**, not one compulsory choice in
each group. Rank a draw by the sum, over the other draws of its quartet,
of how many of its box cells are outside that neighbor's box. Skip zero
scores, favor the earlier slot on ties. Two sorts, at most three other
boxes visited per record, and up to one (score,index) pair of scratch per
draw. Do not inspect a future frame to choose.

When revising, preserve all exact group matches. Only in between those
anchors, walk original records with additional witnesses in increasing
order and try current candidates within eight slots either side, never
backtracking across an accepted match. Entity alone only filters probes.
Check the full canonical hash, or mark unmatched. The resulting mapping
must be strictly increasing and one-to-one before it can drive damage.
The equal-count insertion/deletion control with a static screen-sized
background first failed admission at the four-record floor; refinement
recovers it and passes fresh pixel comparison. The extra hashes and
searches are charged independently; this is still an IR coverage proxy.

First challenge: the **four largest floor penalties** in the prior sweep
(physics, area_scale, circle_area and standing_wave). This is a deliberately
adverse subset, not another unseen test. From 9,095,941 cells and 810
refusals to 3,235,007 and 149 against 20,120,400 cells dense. The
unrestricted width policy on this subset used 2,958,907. Secondary checks
here add 37,831 seed hashes, 48,909 new slot probes, 13,867 extra revision
hashes and 9,366 recovered matches. In physics the bound-only control f48
wrote 497,885 cells, floor-four 5,887,331, refined 692,644. All 925
non-holds again admitted. Refinement selects 62,325 current draw expansions
there, still much more than the 27,078 of f48.

### All sixteen, same inputs and order

[Refined counts](refine.tsv) at 125313d53. Run the [two-pass replay](book.md)
as above, commands 0 0, r4-NAME.log. Both key streams and package digests
checked; admitted patches compared against fresh command programs, not
full pixel resolves. The remaining twelve shots complete the development set,
not a new blind trial.

* 10,081 unchanged, 3,002 adjacent holds, 8,129 local, one same and 194
  dense (47 all-changed, 147 all-selected). Of the locals, 766 still
  require full preparation. 28,758 occupied-to-empty overrides. No old
  snapshots in the candidate. **The old image is still required.**
* 5,342,719 / 67,424,400 warm cells (92.1% avoided), or 122,695,519 /
  184,777,200 charging the original once (33.6% avoided). This removes
  all 661 additional refusals of the four-record floor. The 35,185
  fewer cells than unrestricted widths hide very different outcomes:
  projectile saves 322,308, physics adds 194,759. The latter is also
  responsible for 1,546,049 of the 1,764,920 additional segments.
* Compared with unrestricted, current draw expansions rise from 150,687 to
  187,422 (+24.4%), segments from 37,999,441 to 39,764,361 (+4.6%).
  Dense is 957,244 expansions and 105,714,935 segments. Used metadata
  drops 14.9% to 25,704,204 bytes summed across shots; maximum 4,055,420
  of 4,194,304 bytes in one shot. All 21,407 positions fit. Spending
  spare bytes on secondary records can force later groups to be wider.
* This implementation still hashes 1,745,571 draws and 300,613 groups on
  seed, 957,244 draws and 183,380 groups on revision. Secondary work adds
  181,521 seed hashes, 149,307 slot probes and 34,073 revision hashes for
  13,377 recovered record matches. These are extra calls, not unique
  records. No claim of hash-time savings.

**What a renderer-owned receipt would have to cover.** For each r4 log,
sum `draws` and `ceil(draws/4)` by arm and stored width where
`fingerprints` is nonzero. Width four alone covers 932,119 (53.4%) of
seed draws and 580,541 (60.6%) of revision draws. To cover wider groups
too would require composing compatible ordered quartet digests, not
just taking every second or fourth digest. With identical draw boundaries
that would mean 441,901 quartet inputs on seed and 242,716 on revision,
including short tails. These are demand counts, **not** available N1
leaves. Even with all of them, individual checks, context validation,
grouping, old output access and patch preparation still cost work.

Keep unrestricted widths as the no-old-evaluator comparison. Do not
adopt a floor alone or change N1 for this result. Only test refinement
as a cheaper path if the producer can supply equivalent exact identity
and charge it end to end. Compare against both unrestricted and the
old-snapshot control, including source retrieval and full-selection losses;
the near tie on output cells cannot decide that comparison.
