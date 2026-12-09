# What this package ports from Manim

The modules here are written from Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Written from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `transform.py` (`ReplacementTransform`) | `manim/animation/transform.py`, `manim/utils/paths.py` (`path_along_arc`) | The source is not changed: a morph node takes its paint slot for the animation's length, its geometry and style baked by the build from the source at the start and the target at the end (Manim's alignment, the engine's) and interpolated by Manim's alpha, straight or along the arc; the target takes the slot at the end. An arc about IN is the arc about OUT reversed |

The frames equal the pinned release's (golden `tests/parity/goldens/v5_transform_morph.json`,
compared in evaluation of the built package by `python/palladion/animation/tests/golden.py`).
