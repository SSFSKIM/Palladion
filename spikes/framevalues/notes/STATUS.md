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

## In flight

- Subagents: Manim census (static counts), per-frame change classes on a fair sample of the owner's
  scenes (dry run).
- L4 batch (`tools/l4_batch.sh`, ~15 min timed) waits for a window from the dispatcher.
