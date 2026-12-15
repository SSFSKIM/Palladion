# The time pin, SDK side (V10 for C3, 2026-12-15)

The SDK at the landed thirty-first (main b60c79f4b2afe792c97d384d2b0f03a6495f7ad6, synced with `tools/on --commit`,
pld-ir rebuilt there) set against the release side (`../timepin.jsonl`, and `rel_phases.jsonl` here). Both ran on
palladion-cpu: the SDK side 13:11:19Z–13:11:21Z at load 37.5, the release phases 13:13:49Z, at nice 10.

The SDK's Scene has no `time` and no renderer, so an SDK updater has no clock to read. What it is given is its call:
the frame the bake makes it at, and its dt. `timepin_sdk.py` records every call the Python stepped bake's loop makes
(`bake.Builder.call`), under both frame clocks, at 30 and 10 fps, forced to bake and not, for the release TimePin
scene and for each phase as its own scene. A reader's write goes either to its own object ("own") or to a dot of its
own that no play animates ("sink"), so that no refusal comes from the write. `timepin_rel_phases.py` plays the same
phase scenes under Manim CE 0.20.1. `compare.py` sets them side by side (`compare.out`).

- **Release.** Every call's `Scene.time` and `renderer.time` is k/fps, where k is the frame being made (as
  `timepin.jsonl` found for the full scene).
- **Manim's frame clock.** In every admitted phase (B, C, and so F, the play's last frame, inside C), the SDK's calls
  are the release's original-object calls, frame for frame and dt for dt. The only difference is the one
  `add_updater(..., call_updater=True)` call, which the SDK makes at the script's line rather than in the loop.
  So a `time()` that returned k/fps for a call at frame k would read what the release reads.
- **The default clock.** Calls fall on the same set of frames as the release's. Where a wait or a play begins, the
  release makes dt-0 calls (its zero steps, two or three at each boundary), and the SDK makes one call with dt = 1/fps
  instead. This is the named difference that `frame_clock="manim"` restores. A k/fps read at a call would still equal
  the release's read at that frame; a sum of dts would not.
- **Refused on both clocks.** O and A, where the reader's own object is suspended by its play (`sq.animate`,
  `Indicate(dot)`): "a bake does not step around a hold yet". The whole TimePin scene is refused for the same reason.
- **O unsuspended** (`Indicate(dot, suspend_mobject_updating=False)`): on the default clock with sink writes, it is
  admitted, but the release's 27 copy calls (at 30 fps) are not made. Under Manim's clock it is refused: "is called on
  a live copy of <Dot>, which a bake does not draw yet". With own writes it is refused on both clocks as two writers
  of the translation.
- **Not forced to bake** (rows with `forced: false`): with sink writes, B and C bake as when forced. With own writes,
  they trace, so there are no Python calls to record. Under Manim's clock a tracing updater is refused, because that
  build does not write zero steps for traced updaters.
