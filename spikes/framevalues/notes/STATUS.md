# Spike C (frame values): status

Lead's running notes; the findings report will be `docs/doperpowers/ledgers/2026-12-10-archrev-frame-values-findings.md`.

## Where things are (2026-12-10 / 11 UTC)

- Prototype `pld-fv` (`spikes/framevalues/src/`): opens a package into a resident scene (production's evaluator,
  `variance.cpp`'s all-time variance with the morph style dependency added, one full evaluation, static slot
  records), and per frame evaluates only varying steps in per-worker persistent scenes, reads dynamic slots into
  records, keys them (leaf = hash of the canonical record; sections; frame key). `reconstruct.cpp` rebuilds
  production's FrameSnapshot from records alone.
- Built and run on `palladion-cpu` (development figures only). Packages built there by
  `tools/build_packages.sh` into `fv-out/pk/` (not committed).
- **Round 1 result (output-hash keys, v2's key):** every frame of circle_area, vertex_form, expr_surface,
  foundation_seams, static_paths (10^4) and W-math reconstructs byte-identical to production's snapshot, at 1 and 8
  shutter steps, in order, shuffled and random-access; equal-key classes identical to production's in both
  directions (split 0, merged 0).
- First dev costs (palladion-cpu, 1 step, one thread): static_paths prod 13.1 ms/frame vs proto 1.0 (all key);
  W-math 1.44 ms vs 0.74; examples 7-60 us vs 2-36 us. Not tuned yet (records allocate, key hashes 32-byte
  updates, no static-frame shortcut).

## In flight

- Subagents: Manim census (static counts of time-varying plots / always_redraw / zoomed planes), per-frame
  change classes on a fair sample of the owner's scenes (dry run).
- Lead: generator memo by input values (private; leaf keeps the output hash, per design v2), static-frame
  shortcut, arena records, paged section hash; morph scenes; the six edit tests; lazy open and 12-frame sheet
  after an edit; L4 batch request.
