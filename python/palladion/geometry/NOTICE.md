# What this package ports from Manim

The modules here are ports of Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Ported from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `arc.py` | `manim/mobject/geometry/arc.py` | Written on Palladion's `VMobject` (`palladion.mobject`); tips a path makes are keyed from its key |
| `line.py` | `manim/mobject/geometry/line.py` | As above; `Vector.coordinate_label` needs a `Matrix` in the SDK |
| `dashed.py` | `DashedVMobject` of `manim/mobject/types/vectorized_mobject.py` (with `DashedLine` in `line.py`) | The engine draws the dashes from the parameters on the node; Manim's placement is kept for the reads Manim answers from its dashes |
| `tips.py` | `manim/mobject/geometry/tips.py` | As above |
| `polygram.py` | `manim/mobject/geometry/polygram.py` | As above; a `Rectangle`'s grid lines are keyed from its key |
| `shape_matchers.py` | `manim/mobject/geometry/shape_matchers.py` | `BackgroundRectangle`'s default colour is the theme's background; a `Cross` takes `key=` and keys its lines |
| `frame.py` | `manim/mobject/frame.py` | `FullScreenRectangle` reads the theme's frame height |
| `boundary.py` | `AnimatedBoundary` of `manim/animation/changing.py` | Its two lines are copies of the outline that stand where it stands; which part shows, how wide and in which colour is a function of the time |
| `_space.py` | `manim/utils/space_ops.py`, `manim/utils/iterables.py` | Only the helpers the shapes use |
| `labeled.py`, `_polylabel.py` | `manim/mobject/geometry/labeled.py`, `manim/utils/polylabel.py` | Labels are typeset nodes measured by a provider |
| `brace.py` | `manim/mobject/svg/brace.py`, the path conversion of `manim/mobject/svg/svg_mobject.py` | The brace's SVG path template is Manim's, read by a parser of the commands it uses, ported from `svgelements` (below) |
| `_qhull.py` | `manim/utils/qhull.py` | The first simplex is drawn from extreme points, where Manim draws it at random unseeded; insertion-ordered containers replace sets, whose order follows the process's hash seed; so `ConvexHull`'s cycle runs counter-clockwise from its lexicographically smallest vertex on every run, the outcome Manim gives most often |

`brace.py`'s path reader also ports, from `svgelements` 1.9.6 (MIT, Copyright (c) 2019
meerk40t; licence text beside this file as `SVGELEMENTS-LICENSE.txt`), the lexical
patterns of `SVGLexicalParser` and its building of a path from the relative `m`, `c`, `h`,
`v` and `z` commands: only the commands Manim's brace template uses, and segments
become Palladion's cubic curves directly rather than svgelements' segment objects.

The arithmetic is Manim's, operation for operation, so the control points equal those
of the pinned release (goldens `tests/parity/goldens/v4_*.json`).
