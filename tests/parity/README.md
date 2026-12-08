# Parity goldens (C3 contract Z5)

A **golden** is numbers the pinned Manim CE 0.20.1 produces on inputs composed here.
Tests read goldens and never import Manim; Manim is not a dependency of the
repository or of any test.

- `goldens/<name>.json` is `{"manim": "0.20.1", "generator": "<repository path of the
  script>", "cases": [...]}`. Each case is an object of the generator's own fields.
  An array of numbers is `{"f64le": "<base64>", "shape": [...]}`, little-endian
  float64, exact (a number is an array of shape `[1]`). Decode it with
  `numpy.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])`.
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

Every `goldens/<name>.json` names, in its `generator` field, the committed script
under `generators/` that made it: the script exists, is not a helper (`_`-prefixed), and
names the golden it writes as a string literal (`"<stem>"` or `"<stem>.json"`); one generator may write several goldens. `python/palladion/mobject/tests/test_parity_harness.py` (c3-sdk) enforces this, so
adding a golden needs no edit here.
