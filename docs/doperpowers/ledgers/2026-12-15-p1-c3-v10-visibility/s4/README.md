# AD15's public forms and V5's two unmeasured shapes in the owner's scenes (C3 V10, S4, 2026-12-16)

Two questions, both asked of the owner's Manim scenes:

- **Job A (for V12, AD15).** How often do the owner's scenes use the morph forms whose public meaning AD15 binds?
  The forms are MoveToTarget, Restore, `generate_target`, `save_state` and `.animate.become`, plus each Transform
  argument other than the two objects (`path_arc`, `path_func`, `path_arc_axis`, `path_arc_centers`,
  `replace_mobject_with_target_in_scene`, `introducer`, `reverse_rate_function`, `suspend_mobject_updating=False`).
  The job also counts calls whose target is absent or None.
- **Job B (for V5).** How often does each of two shapes appear? **B1** is a PhaseFlow played on an object, or on a
  group holding one, that has an updater-form follow. **B2** is a morph whose source or target follows, with
  something the follow reads moving during that morph's play. Then, under the pinned release, what does Manim draw
  for each shape?

The counts are a **shape match**. `forms.py` reads the source and runs nothing of the owner's. It imports only
`manim`, which it needs for the release's Transform family and its signatures. Counts give distinct scenes first,
then files with their copies in brackets.

## Method

- **Populations.** The enumeration is glyphs_all.py's, taken verbatim (`../redraw/`).
  - **Whole owner set:** every class defining `construct` in every `.py` under each INDEX.md video's `source/`,
    with `media/` skipped. That is 4,232 distinct scenes in 5,674 entries, from 4,299 files, all of which parsed.
    Two copies are the same distinct scene under either of two rules: (i) their class source is identical once
    whitespace is normalised; (ii) they share a video and a class name, and exactly one of them is under `patch/`
    or `repair/`.
  - **P1 core:** the 557 updater-scene files of P1's census (`scenes.json` "default"). Distinct scenes come from
    P1's `copies.json` components (432 distinct). All 557 files are inside the whole set's enumeration.
  - **When a scene matches:** a distinct scene matches when any of its copies does.
- **What is read.** Each scene is read through the functions its class can reach. These are the class chain's
  methods and the author helpers those methods call by name, followed transitively into sibling modules
  (redraw.py's module walk). Every scene was scanned.
- **The Transform family.** It is every `manim.Transform` subclass that the pinned release exports (`sig.md`). Note
  that FadeIn, FadeOut, Indicate, GrowArrow, GrowFrom*, Rotate and FocusOn are Transform subclasses in 0.20.1. To
  these the scan adds TransformMatchingTex and TransformMatchingShapes, which pass their keywords on to Transform.
  It also adds author subclasses of any of them: the only one found is `Pulse(Transform)`.
  - **Arguments by position:** a positional argument is mapped through the pinned class's own `__init__`
    signature.
  - **Defaults:** a value is judged against the class's effective default. That is its own signature first, then
    Transform's, then Animation's. ReplacementTransform forces `replace_mobject_with_target_in_scene=True`.
  - **Constant expressions:** expressions over PI, TAU, DEGREES, `np.pi` and `math.pi` are evaluated. Any other
    expression is reported as `?`.
- **Follows (Job B).** A follow is any of these: `x.add_updater(f)`, `x.always.m(...)`, `x = always_redraw(f)`,
  `f_always(x.m, ...)`, or manimlib's `always(x.m, ...)`.
  - **What a follow reads:** the names its callable reads, with the callable's parameters and its local stores
    left out. The callable may be a lambda, a nested def, a `self` method or a module function.
  - **Scope:** a local name is scoped to its function, and a `self.*` name to the whole scene.
  - **When an object follows:** an object follows when it has a follow attached directly, or when it is a group
    holding a follower. A group is a VGroup, Group, VDict, list or tuple, or anything later given `.add(x)`; `x[i]`
    following also counts.
  - **Order:** a follow attached later in the same function does not count. Across methods, the order of
    `self.*` follows is not checked, so the count can be too high.
- **B2+, what "moves during the play" means.** It means one of these:
  - a name the follow reads is the subject of another animation in the same play, or the root of a `.animate`
    there;
  - a group holding that name is animated in the same play;
  - the name is the morph's own source;
  - the name has a follow of its own. This last test is an **upper bound**: having a follow does not prove that
    the name moves during that play. The other three tests are the strict ones.

## The pinned release (Manim CE 0.20.1, `sig.md`)

```
Transform.__init__(self, mobject: 'Mobject | None', target_mobject: 'Mobject | None' = None, path_func: 'Callable | None' = None, path_arc: 'float' = 0, path_arc_axis: 'np.ndarray' = array([0., 0., 1.]), path_arc_centers: 'Point3DLike | Point3DLike_Array | None' = None, replace_mobject_with_target_in_scene: 'bool' = False, **kwargs) -> 'None'
Animation.__init__(self, mobject, lag_ratio=0.0, run_time=1.0, rate_func=smooth, reverse_rate_function=False, name=None, remover=False, suspend_mobject_updating=True, introducer=False, *, _on_finish=..., use_override=True)
```

`manim/utils/paths.py` has `__all__ = ['straight_path', 'path_along_arc', 'clockwise_path', 'counterclockwise_path']`.
The callables it defines are `straight_path()`, `path_along_arc(arc_angle, axis=OUT)`,
`path_along_circles(arc_angle, circles_centers, axis=OUT)`, `clockwise_path()`, `counterclockwise_path()` and
`spiral_path(angle, axis=OUT)`. Each subclass's signature is in `sig.md`; for example, ClockwiseTransform's and
CounterclockwiseTransform's take `path_arc=∓π` as their third positional argument.

## Job A: the forms (shape match)

| form | whole set, distinct [files] | P1 core, distinct [files] | sites (whole set) |
|---|---|---|---|
| MoveToTarget | 34 [41] | 2 [2] | 47 |
| Restore | 10 [13] | 0 [0] | 14 |
| `.generate_target()` | 35 [42] | 2 [2] | 49 |
| `.save_state()` | 12 [16] | 0 [0] | 16 |
| `.animate.become(...)` | 34 [45] | 2 [2] | 60 |
| `.animate(path_arc=...)` (a MoveToTarget form, counted apart) | 46 [53] | 5 [5] | 101 |
| a morph call (Transform, ReplacementTransform, TransformFromCopy, Clockwise/CounterclockwiseTransform, MoveToTarget, FadeTransform(Pieces), TransformMatchingTex/Shapes) | 2,300 [3,050] | 186 [238] | 9,029 |
| any Transform subclass (the FadeIn, FadeOut, Indicate and Grow* families included) | 4,174 [5,611] | 431 [556] | 89,135 |

These are the arguments found on Transform-family calls. No argument was passed by position anywhere, so every
count below is by keyword.

| argument | whole set, distinct [files] | P1 core | sites | values (sites) |
|---|---|---|---|---|
| `path_arc`, non-default | 48 [54] | 1 [1] | 87 | `-PI / 2` 17, `-PI / 3` 16, `PI / 2` 9, `PI / 3` 9, `-PI / 4` 6, `-1.2` 4, `-0.5` 4, `-0.6` 3, `-PI * 0.5` 3, `PI * 0.8` 2, `PI / 4` 2, `0.5` 2, `-PI * 0.6` 2, `0.9` 2, `-PI / 2.5`, `-1.0`, `1.2`, `PI`, `-60 * DEGREES`, `0.6` 1 each (20 values); by class: TransformFromCopy 39, ReplacementTransform 24, TransformMatchingTex 12, Transform 9, CyclicReplace 2, TransformMatchingShapes 1 |
| `path_arc`, passed at its default | 4 [4] | 0 [0] | 6 | |
| `path_func` | 0 | 0 | 0 | none, so there are no path_func groups to show |
| `path_arc_axis` | 0 | 0 | 0 | |
| `path_arc_centers` | 0 | 0 | 0 | |
| `replace_mobject_with_target_in_scene` | 0 | 0 | 0 | |
| `introducer` | 0 | 0 | 0 | |
| `reverse_rate_function` | 0 | 0 | 0 | |
| `suspend_mobject_updating=False` | 6 [10] | 2 [6] | 12 | all on FadeIn |
| target_mobject absent | 0 | 0 | 0 | |
| target_mobject `None` | 0 | 0 | 0 | |
| `**kwargs` the read cannot see into | 85 [147] | 1 [1] | 155 | Indicate 104, FadeOut 27, GrowArrow 10, FadeIn 9, Rotate 3, TransformMatchingTex 2 |

These are examples of each form, given as video, file, class, line:

- **MoveToTarget:** amc10-u1c03-deduction, scenes.py, S04_SnakesSolved, 368.
- **Restore:** amc10-u2c03-averages, scenes.py, S11_PoseB19, 877.
- **save_state:** the same scene as Restore, line 875.
- **`.animate.become`:** amc10-u2c02-rates-ratios, scenes.py, S08_FactorySolve, 687.
- **`.animate(path_arc=...)`:** amc10-u1c03-deduction, scenes.py, S03_Contrapositive, 79.
- **`path_arc=`:** the same scene, line 277; also amc10-u2c02-rates-ratios, scenes.py, S03_ContainersPose, 246.
- **`suspend_mobject_updating=False`:** ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py,
  S06_KineticModel, 1162.

`forms.md` has three examples per row and the full per-class table. `forms_matches.jsonl` has every matched site,
one row each.

## Job B: the two shapes

### Counts (shape match)

These are follow sites by spelling, over every follow whether it matched or not:

| spelling | whole set, distinct [files] | P1 core | sites |
|---|---|---|---|
| `add_updater` | 1,627 [2,206] | 360 [467] | 4,862 |
| `.always` | 0 | 0 | 0 |
| `always_redraw` | 1,728 [2,343] | 216 [287] | 7,328 |
| `f_always` (and manimlib `always()`) | 0 | 0 | 0 |

| shape | whole set, distinct [files] | P1 core | sites |
|---|---|---|---|
| any PhaseFlow call | 0 | 0 | 0 |
| **B1** PhaseFlow on a follower, or on a group holding one | **0** | **0** | 0 |
| B2: a morph with a following operand | 60 [79] | 3 [7] | 106 |
| the source follows | 48 [56] | 2 [4] | 76 |
| the target follows | 12 [23] | 1 [3] | 27 |
| both follow | 1 [1] | 0 | 3 |
| by spelling: `add_updater` direct / through a group | 15 [19] / 5 [7] | 2 [4] / 0 | 26 / 7 |
| by spelling: `always_redraw` direct / through a group | 39 [52] / 1 [1] | 1 [3] / 0 | 72 / 1 |
| by spelling: `.always`, `f_always` | 0 | 0 | 0 |
| **B2+, strict:** what the follow reads is animated in the same play | **2 [2]** | **0** | 2 |
| **B2+, upper bound:** strict, or what the follow reads has a follow of its own | **8 [11]** | **0** | 18 |
| B2+ by spelling (upper bound): `add_updater` / `always_redraw` | 2 [3] / 6 [8] | 0 / 0 | 4 / 14 |
| B2+ by role (upper bound) | the source follows in all of them | 0 | 18 |

B2+ by morph class (upper bound, sites): TransformFromCopy 9, ReplacementTransform 6, Transform 3. The strict
matches are both an always_redraw source under ReplacementTransform:

- regress-c422-02049f73-eval23-wxdjnw, S03_Nudge.py, S03_Nudge, 121. A redraw reads `rise`, which a sibling
  ReplacementTransform in the same play moves.
- c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1, S17_EdgeTimesTrades.py, S17_EdgeTimesTrades, 220.

An upper-bound example is ap1-u2c05-friction-springs, scenes.py, S11_HookesLaw, 2364: TransformFromCopy of an
always_redraw force arrow that reads the block, which has its own follow.

B2 examples:

- **The target follows:** amc10-u6c03-similar-triangles, scenes.py, S02_ScaledCopies, 199, which is
  `TransformFromCopy(blue, yel)` with `yel` an always_redraw.
- **The source follows:** amc10-u3c02-complement, scenes.py, S09_LineSolve, 655.

### Release check (Manim CE 0.20.1; `shapes.py`)

**Setup.** Each case is rendered twice, once with the follow attached as `x.always.next_to(c, d)` (`"follow":
"always"`) and once as `x.add_updater(lambda m: m.next_to(c, d))` (`"follow": "add_updater"`).
- **Run settings:** 10 fps, dry run.
- **The record:** a `renderer.render` hook writes the boxes for each drawn frame.
- **The play:** a 1 s play followed by `wait(0.3, frozen_frame=False)`. A wait with no dt-taking updater is
  otherwise a frozen frame, which never calls render.
- **The spellings are byte-identical:** for every case, the `always` rows equal the `add_updater` rows except for
  the `follow` tag (B1 39 = 39 rows, B2 52 = 52).
- **The last frame:** the play draws frames at t = 0, 0.1, …, 0.9. The state at alpha = 1 is first seen in the
  wait's first frame.

**B1, PhaseFlow on a follower** (`B1.jsonl`, sha256 `953c244cd78ddf441256aa796c1c1b3258dc241178fdb3d6cc47ab1ff7afa3a5`).
The flow and the follow interleave every frame, and the follow comes second. PhaseFlow is copy-less and leaves the
object's updaters running (`suspend_mobject_updating=False`). In each frame:

1. its interpolate displaces the object's points by dt·f(p);
2. the scene then runs the object's follow;
3. then it draws.

The follow is `next_to(c, UP)`, which only translates. So the drawn center equals the follow's target every frame,
whether c is still or moving. The flow's own translation is erased each frame: in the record, the center just
after the flow step is (-2.023, 0.53), and the drawn center is (-2.0, 0.77). The flow's non-translational part
does accumulate: the square's orientation turns from 45° to 102° over the play, with the flow field a rotation about
the origin plus a drift. In the group case, the group's other member, which has no follow, flows freely. After
the play the flow stops, and the follow alone holds the object.

**B2, a morph whose source or target follows**, with c moving by `c.animate.shift(4 RIGHT)` in the same play
(`B2.jsonl`, sha256 `a54f9e7630895873f64c4c39293b93c7ade8e05137fa782610f4f4515442242b`).

- **What follows during the play.** Both copies follow c every frame:
  - Transform's `begin` copies the objects. The target copy is `b.copy()`; the starting copy is made before the
    source's updaters are suspended. Both copies carry the follow, and so does b itself.
  - Each frame, `Animation.update_mobjects` runs the follows on every one of those objects except the drawn
    mobject.
  - The drawn object is `interpolate(start copy, target copy, alpha)`, so the morph's endpoint follows c each
    frame. If the source follows, its start point does.
- **Ordering matters.** The scene runs each animation's `update_mobjects`, then its interpolate, in the play's
  argument order.
  - With the Transform listed **before** `c.animate`, the copies read c's position from the previous frame: a lag
    of one frame (`target-first`, `source`).
  - Listed **after** it, they read c's position in the current frame (`target-second`).
- **The endpoint stops short.** `finish()` interpolates to alpha = 1 without running the follows again. So the
  morphed object ends where the target copy last was: x = 1.835 with the Transform listed first, and 1.954 listed
  second, while c ends at 2.0.
- **After the play, under Transform (target follows).** The drawn source has no follow of its own, so it stays
  there; b is not on screen.
- **After the play, under ReplacementTransform.** b replaces a on screen. b's own follow, which ran all play, puts
  it at c's final position (2.0) on the first wait frame, a jump of 0.165 from the morph's last frame.
- **After the play, when the source follows.** a's updaters resume at `finish()`. On the first wait frame, a
  (now b's shape) jumps from b's place at (3, 2) back to `next_to(c, DOWN)` at (2.0, -0.73).
- **Which copies follow.** The start copy follows only when the source follows. The target copy, and b itself,
  follow only when the target follows.

## Runs (palladion-cpu, the pinned release, nice 10, each started below a one-minute load of 48 with 40 GB free)

| step | start (UTC) | load at start | end (UTC) | load at end | exit |
|---|---|---|---|---|---|
| sig | 2026-12-16T15:00:12Z | 5.55 | 15:00:13Z | 5.55 | 0 |
| forms (first) | 15:00:12Z | 5.55 | 15:05:00Z | 38.73 | 0 |
| shapes (first, waits not drawn) | 15:01:21Z | 31.77 | 15:01:27Z | 35.47 | 0 |
| shapes | 15:04:15Z | 47.62 | 15:04:16Z | 47.62 | 0 |
| forms (adds the morph row and `forms_matches.jsonl`) | 15:08:38Z | 35.08 | 15:13:46Z | 71.47 | 0 |

The markers and their pids are in `runs/`.
- **The two forms runs:** their full `forms.jsonl` outputs are byte-identical (102,728 rows, sha256
  `8372230d2274d99543b79e11722a006860f6df45c74bc98310c8cc593cde5434`). It is not committed, at 19.7 MB.
  `forms_matches.jsonl` is every row of it except the per-call, per-follow and unmatched-PhaseFlow rows.
- **The first shapes run** used a static wait, so it drew no wait frames; the committed run replaces it.
- **The leak check:** every committed file passed the exact leak check on the host (`host_literals` and
  `exact_leak` from `tests/parity/oracle/run.py`, loaded by AST, plus the MacBook's literals).

Command: `run.sh STEP`. The pinned interpreter is
`env -i HOME=$HOME PATH=<TinyTeX>/bin/x86_64-linux:/usr/bin:/bin PYTHONHASHSEED=0 <suspension env>/bin/python -I`.
