# Spike C (frame values): status

Lead's running notes; the findings report will be `docs/doperpowers/ledgers/2026-12-10-archrev-frame-values-findings.md`.

## Round 1 (2026-12-11 ~06:00 UTC): verdict on development figures

- Prototype `pld-fv` (`spikes/framevalues/src/`), design v3's key (leaf = hash of the canonical record,
  generated geometry by output hash, memo keys private). Built and run on `palladion-cpu` (shared,
  load 14-28: development figures only). Packages: `tools/build_packages.sh` (fv-out/pk, not committed).
- **Reproduction:** every frame of circle_area, vertex_form, expr_surface, foundation_seams, morph_algebra
  (a composed morph scene; production's static plan is off for it), camera_grid (a composed 2D camera
  move), static_paths 10^4, W-math, glyph_tiling 715 (frames 0..60) and the edited packages reconstructs
  byte-identical to production's snapshot at 1 and 8 shutter steps, in order, shuffled, random-access, on
  4 threads with the memos capped at one entry (forced eviction), and with every step treated as varying.
- **Key classes:** identical to production's in both directions on every scene (split 0, merged 0);
  per-frame keys identical across reuse groupings (resident records vs everything dynamic, 1 vs 3 threads).
- **Edits (6):** colour, position, inserted wait (0 new keys), late animation on a constant node (only the
  added frames re-key), z renumbered without reorder (0), constant plot made read-driven late (only the
  frames after the change re-key; resident and generated forms of the same curve hash equal). Production
  and prototype re-key exactly the same frames; no bookkeeping re-key, no missed change.
- **Morphs:** the variance analysis needs one dependency production lacks (a morph's FillColor,
  FillOpacity, StrokeColor, StrokeOpacity, StrokeWidth read its MorphProgress in base_value); with it,
  `static_plan.off` is unnecessary on morph_algebra (verified every frame, every mode).
- **Paint-only share** of consecutive changed frames (geometry part incl. shows bits unchanged):
  circle_area 87/90, foundation_seams 263/342, vertex_form 47/486, morph_algebra 0/272, expr_surface 0/539.

## Round 2 (2026-12-11 ~06:30 UTC)

- Correctness matrix (`tools/verify_all.sh`, `notes/verify/`): 12 packages x 6 modes, 72 runs, 59,130
  frame comparisons, all byte-identical, classes equal; 8 edit comparisons equal to production's;
  per-frame keys equal under two groupings on 11 packages at 1 and 8 steps (`verify/grouping.txt`).
- Owner's content: `change-classes.md` (dry run, 99 scenes; paint-only 8.0 / 10.7% of changing frames;
  cause split over set B) and `census.md` (static census, 4,239 scenes; per-frame binary64 class 1.7%).
- Findings report drafted: `docs/doperpowers/ledgers/2026-12-10-archrev-frame-values-findings.md`.
- Coordinator's later points folded in: the anchor (report 8.6), PR #260 as a cross-check (report 10),
  the camera/group by-reference paragraph (report 9).

## Round 2 closed (2026-12-11 ~08:05 UTC)

- L4 timed batch 07:41-07:51Z (uptime token in notes/l4/meta.json), 80 rows, all rc=0;
  report sections 3 and 7 filled from it. Warm-worker thread scaling: development figures
  (`notes/warm-dev/`).
- Findings report complete: `docs/doperpowers/ledgers/2026-12-10-archrev-frame-values-findings.md`.

- Warm-worker thread rows on the L4 (13:35-13:40Z, same boot): `notes/warm-l4/`, report section 3.

## Next round (when asked)

- Once the nineteenth landing and K5.d are on main: rebase, drop `variance.cpp`'s morph change for
  trunk's (#260), make `reconstruct()` emit the anchored form, re-run `tools/verify_all.sh`.
- Remote checkouts keep `fv-out/pk` (and the edits on palladion-cpu) for that re-run.
