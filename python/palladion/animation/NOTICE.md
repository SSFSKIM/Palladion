# What this package ports from Manim

The modules here are written from Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

What is ported is each animation's arithmetic and its defaults as the constructor
computes them: what the start and the target are, the path between them, the rate
function, run time and lag ratio. What changed is the same everywhere: Manim mutates a
copy of the object on every frame, and here each class compiles that arithmetic to
clips the engine evaluates (C3 AD5, AD7, AD8): a property as a function of progress
and of its value when the animation starts, a path's visible range, a warp, a morph.

| Here | Written from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `fading.py` | `manim/animation/fading.py` | The fade is the node's opacity; the shift and scale are recorded on the kernel's view of the subject |
| `rotation.py` | `manim/animation/rotation.py` | A turn of each node about the point, read when the animation starts |
| `movement.py`, `_proportion.py` | `manim/animation/movement.py`, `manim/mobject/types/vectorized_mobject.py` (`point_from_proportion`) | The subject's translation follows the path's point, an expression of progress: a choice over the path's curves by their length table, read through the path's world transform |
| `creation.py` | `manim/animation/creation.py` | A partial path is the path's visible range (the engine's trim), asked of each drawn member |

The frames equal the pinned release's (goldens `tests/parity/goldens/v5_*.json`, compared
in evaluation of the built package by `tests/golden.py`).
