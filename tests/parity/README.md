# Parity goldens (C3 contract Z5)

A **golden** is numbers the pinned Manim CE 0.20.1 produces on inputs composed here.
Tests read goldens and never import Manim; Manim is not a dependency of the
repository or of any test.

- `goldens/<name>.json` is `{"manim": "0.20.1", "generator": "<repository path of the
  script>", "cases": [...]}`. Each case is an object of the generator's own fields.
  An array of numbers is `{"f64le": "<base64>", "shape": [...]}`, little-endian
  float64, exact (a number is an array of shape `[1]`). Decode it with
  `numpy.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])`.
- `goldens/v10_composed.json` is the one exception to that encoding: its numbers are
  decimal text at nine places, as registered (its hash is in the parity ledger on
  `main`, so writing it as `f64le` arrays needs a new registration), and it has two
  top-level keys beside the three above, `fps` and `pixel`.
- `goldens/v10_authoring.json` has one top-level key beside the three, `recipe`: the digest
  of `authoring/recipe.py` its cells came from.
- `generators/<name>.py` makes `goldens/<name>.json` offline, under the pinned
  release's venv:
  `~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/<name>.py`.
  `generators/_golden.py` writes the file (`f64`, `write`) and refuses another
  Manim version. Copy `rate_functions.py` for a new one.
- A golden of method calls is a list of **programs**, run on both sides by one
  interpreter, `programs.py` (numpy only): the generator injects Manim's classes,
  colour and recorder, the test Palladion's. Its docstring defines the steps; extend
  it rather than writing a second decoder.
- Inputs are composed for the mechanism under test, never taken from the owner's
  material. Keep a file under about 1 MB; a larger one is a gate blob
  (`tools/gate blobs add`, `.doperpowers/repo-facts.md`).

Every `goldens/<stem>.json` is made by `generators/<stem>.py`, and its `generator`
field names that script. A generator that writes several goldens says so in
`SHARED` of `python/palladion/mobject/tests/test_parity_harness.py` (today `v2_paths`:
`v2_dash`, `v2_partial`, `v2_shape_key`; `v2_morph`: `v2_align`, `v2_warp`; `v7_coords`: `v7_number_line`, `v7_axes`, `v7_polar_plane`). That test (c3-sdk) enforces both, so adding
a golden needs no edit here.

`authoring/` is the authoring grid (V10): every animation class on every kind of subject, built
as an author's run builds it, against `authoring/outcomes.toml`. The classes are every class the
coverage table (`palladion.compat.table`) lists among the release's animations, less those that
are not one animation of a subject (they compose other animations, are an abstract base, or hold
nothing; listed in `authoring/recipe.py`). The kinds are one subject per way the SDK represents
what an animation acts on: each node kind a drawn handle wraps, each collection, each selection,
and each composite whose members an animation reaches otherwise than a plain collection's
(`recipe.KINDS`). The cells are `recipe.py`'s, played by the SDK's side and by the pinned release's
(`generators/v10_authoring.py`). A cell the release itself refuses is its own outcome, set apart
from the others and owned by no one, and so is a cell that builds and changes nothing where the
release's own run of it changes nothing drawn; both come from the golden
`goldens/v10_authoring.json`. A class that introduces its subject is also held to its place at
the end, where the release's own run leaves the subject at rest: a cell's expected end state
comes from the release's run, not from a still scene of ours (the cells it does not reach are
listed in `outcomes.toml`'s header). The last frame is held to the still scene's by its draws, or,
where the draws differ, by both frames rendered on the CPU (`pld-overlay-pdl` and `pld-tier0`, so the
grid needs the release build's `bin/` as well as `pld-ir`); a cell at its place only in pixels reads
`{builds = "pixels"}`. A head edits the line of a cell whose outcome it changes;
everything else in `authoring/` is V10's.

`camera/` is the 2D camera in pixels (V10). `examples/camera_pixels` is drawn by a renderer and
read with `measure.py` at its registered frames (`camera/registered.py`). Its readings are
compared with the pinned Manim's readings of the same scene written as a `MovingCameraScene`
(`generators/v10_camera.py`, `goldens/v10_camera.json`), and with its no-camera twin
(`camera/twin.py`), the camera folded into the content by hand. `camera/compare.py` does both:
on the GPU hosts in the gate job `v10-camera-pixels`, and with Tier 0's CPU path in
`test_camera.py`.
