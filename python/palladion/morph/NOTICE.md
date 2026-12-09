# What this package ports from Manim

The modules here are written from Manim Community Edition 0.20.1 (MIT). Its two licence
texts are beside this file: `MANIM-LICENSE.txt` (3Blue1Brown LLC) and
`MANIM-LICENSE.community.txt` (the Manim Community developers).

| Here | Written from (Manim CE 0.20.1) | What changed |
|---|---|---|
| `family.py` | `manim/mobject/mobject.py` (`align_data`, `null_point_align`, `push_self_into_submobjects`, `align_submobjects`, `add_n_more_submobjects`), `manim/mobject/types/vectorized_mobject.py` (`get_point_mobject`) | Run on a tree read from the handles at the hand-over, never on the handles: it decides which leaf morphs into which and leaves the point alignment of each pair to the build. A repeat's distribution is V6's port (`palladion.tex.matching._distribute`) |
| `morphing.py` | `manim/animation/transform.py` (`Transform`), `manim/utils/paths.py` (`path_along_arc`) | One morph node per aligned pair, under a group node where there are several; a faded copy is the leaf's node with the morph node's opacity taking its paint to 0 at that end; a point is a hidden node of one null curve under its owner's node, in its owner's paint |
| `fade.py` (`FadeTransform`, `FadeTransformPieces`) | `manim/animation/transform.py` (`FadeTransform`, `ghost_to`, `FadeTransformPieces`), `manim/mobject/mobject.py` (`align_submobjects`, `replace`) | Nothing is morphed: each moving member is recorded on the kernel's view of it (`replace`), the source forward and the target backward, and fades by its node's opacity; a faded copy of a piece, drawn at opacity 0 throughout in Manim, is not drawn |
| `matching.py` (`TransformMatchingShapes`, `shape_key`) | `manim/animation/transform_matching_parts.py` (`TransformMatchingAbstractBase`, `TransformMatchingShapes.get_mobject_key`) | One leaf animation, not an `AnimationGroup`: the morphs of the keys both sides have (and of the mismatches) are its morph nodes, the fades and pieces are `FadeOut`, `FadeIn` and `FadeTransformPieces` written inside it; keys are the rounded points' bytes (Manim hashes them), taken in the source's order where Manim takes a set's |
| `kin.py` (`TransformFromCopy`, `ClockwiseTransform`, `CounterclockwiseTransform`) | `manim/animation/transform.py` | `TransformFromCopy` morphs from the source to the target at Manim's progress `1 - alpha(1 - t)` along the arc reversed, which draws what Manim's `Transform(target, source)` run backwards draws; the two arcs take `ReplacementTransform`'s handles, the target in the source's place |
| `transform.py` (`ReplacementTransform`) | `manim/animation/transform.py`, `manim/utils/paths.py` (`path_along_arc`) | The source is not changed: a morph node takes its paint slot for the animation's length, its geometry and style baked by the build from the source at the start and the target at the end (Manim's alignment, the engine's) and interpolated by Manim's alpha, straight or along the arc; the target takes the slot at the end. An arc about IN is the arc about OUT reversed |

The frames equal the pinned release's (golden `tests/parity/goldens/v5_transform_morph.json`,
compared in evaluation of the built package by `python/palladion/animation/tests/golden.py`).
