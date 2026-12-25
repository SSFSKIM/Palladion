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
| `creation.py` | `manim/animation/creation.py` | A partial path is the path's visible range (the engine's trim), asked of each drawn member; the outline's style and the opacity set by count are paint on the nodes that draw each member; `SpiralIn`'s path is each shape's translation from reads of the state when it starts |
| `typewriter.py` (`AddTextLetterByLetter`, `RemoveTextLetterByLetter`, `AddTextWordByWord`, `TypeWithCursor`, `UntypeWithCursor`) | `manim/animation/creation.py` | A letter is on or off by the opacity on its node; the cursor's place is a step function of progress; `AddTextWordByWord` shows words, which the pinned release's does not |
| `dashed_reveal.py` | `manim/animation/animation.py` (`get_sub_alpha`), `manim/mobject/types/vectorized_mobject.py` (`DashedVMobject`, `pointwise_become_partial`, `get_subcurve`) | Manim's dashes, drawn one after another as members of the lag, are one dashed path's trim end: where Manim's partial of the dash being drawn ends, mapped back to the path's own parameter |
| `growing.py` | `manim/animation/growing.py` | The shrunk start is recorded on the kernel's view and run backwards; `SpinInFromNothing`'s spiral path is each node's scale, turn and translation, written directly |
| `transform.py` (`FadeToColor`, `ScaleInPlace`, `ShrinkToCenter`, `CyclicReplace`, `Swap`) | `manim/animation/transform.py` | The method is recorded on the kernel's view; `CyclicReplace`'s arc is each node's translation along it, from the centres read when it starts |
| `rotation.py` (`Rotating`; `Rotate` out of the plane) | `manim/animation/rotation.py` | A turn about another axis than OUT is each node's rotation (a quaternion) and translation on the arc, written directly |
| `add.py` | `manim/animation/animation.py` (`Add`) | An introduction at the leaf's start, and no clip |
| `_base.py` | `manim/animation/animation.py` | Manim's base keywords (`reverse_rate_function`, `remover`, `introducer`, `suspend_mobject_updating`, `name`) and `get_sub_alpha`'s reversed form, for every class here |
| `indication.py` | `manim/animation/indication.py` (all but `ApplyWave`) | The mobjects an animation makes are handles it introduces and removes, placed from what they read when it starts; a passing flash is a visible range with both ends moving; `Wiggle` is each node's translation, angle and scale |
| `specialized.py` | `manim/animation/specialized.py` | `Broadcast`'s copies are handles it introduces; each `Restore` is an affine map of progress on the copy's nodes and a tween of its opacity |
| `movement.py` | `manim/animation/movement.py` | The subject's translation follows the path's point, an expression of progress (the kernel's `mobject/proportion.py`: a choice over the path's curves by their length table), read through the path's world transform |
| `speedmodifier.py` | `manim/animation/speedmodifier.py` | The speed's piecewise remap is a traced rate function of the held animation, a copy of the author's, compiled as any animation is; the updaters that take a step are refused |
| `movement_warp.py` (`Homotopy`) | `manim/animation/movement.py` | The function is traced once into each drawn member's warp (the engine's map of the geometry captured at the start, handles carried as `VMobject.apply_function` carries them), driven by the member's progress under the rate function and lag |
| `homotopies.py` (`ComplexHomotopy`, `SmoothedVectorizedHomotopy`, `ApplyWave`) | `manim/animation/movement.py`, `manim/animation/indication.py` (`ApplyWave`) | `Homotopy`'s warp: a complex function traced on complex values whose parts are expressions (`_complex.py`, CPython's complex powers as `c_powi` and `_Py_c_pow` compute them, a zero base and exponent included); the smoothing is the warp's `smooth_handles`; the wave's branches are a choice over its phases, its width the subject's as it stands when the animation starts |
| `pointwise.py` (`ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix`, `ApplyPointwiseFunctionToCenter`) | `manim/animation/transform.py`, `manim/utils/paths.py` (`straight_path`, `path_along_arc`) | The target Manim makes once is the warp whose map is Manim's path between a point and its image, traced once per drawn member; `ApplyPointwiseFunctionToCenter`, which the pinned release cannot construct, is the move it is written to make, recorded on the kernel's view |
| `phaseflow.py` (`PhaseFlow`) | `manim/animation/movement.py` | Manim's Euler step per frame is a bounded loop in one warp's map per drawn member, over the play's frames at the scene's frame rate, the current step taken in proportion to the progress inside its frame; the handles are carried once through the whole map, which equals carrying them at each step |

The frames equal the pinned release's (goldens `tests/parity/goldens/v5_*.json`, compared
in evaluation of the built package by `tests/golden.py`).
