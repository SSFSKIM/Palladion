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
