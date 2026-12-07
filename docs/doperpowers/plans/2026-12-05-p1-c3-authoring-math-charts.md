# C3 — Authoring Surface, Mathematics and Charts (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C3`, `parent-pin: bf6a92ff22769076a5c2358c0e332e0dcc0ecef1 (sha256:0d0ff7c9d4dcffb3fb738f078c65a888f620ccd98862aa09aa13e1a2de129122)`, read again at e5eccb0 with the rulings made at this child's dispatch (ledger 4441e97). Root: `docs/doperpowers/specs/2026-12-05-palladion-design.md` (`I1`, `I2`, `I3`, `I5`). Inherited findings: `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`; `C1`'s composite `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` (`FD2`–`FD6`, `FD11`, `FD13`–`FD15`). **Level name:** Phase 1, Wave 2.
> `C3`'s section in the parent is the design contract. This document is `C3`'s composite: it cuts that section into children `V0`–`V10` and settles what they must agree on. It has one writer, the `C3` design session. A child marked `spec` gets an execution file `docs/doperpowers/plans/2026-12-05-p1-c3-<vid>-<topic>.md`, written by this document's writer when the child nears dispatch. Contracts between `V` children live here; what a Phase 1 sibling consumes goes through the interface ledger, whose writer is the session holding the Phase 1 composite ("the schema owner" below).

## Purpose

After `C3`, an agent that knows Manim writes a Palladion scene without improvising: every public class, rate function and camera capability of Manim CE 0.20.1 that puts something on screen has a counterpart it can look up (`docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`), the default theme looks and moves as Manim does, and a Manim idiom that has no place in a declarative script fails at its own line with the form to write instead. The same script is a closed, Python-free package: what Manim does with updaters, `always_redraw`, targets and `play` is here expressions, relations and a timeline the engine evaluates at any frame.

Terms. **Handle:** a Python object standing for one node of the scene. **Base value:** what a property holds before the timeline acts on it; Python knows it. **Live value:** what the engine evaluates at a frame, tracks applied; Python holds it only as an expression. **Structure:** what the typesetting library reports about a typeset string without its outlines (items with boxes and provenance, the syntax tree). **Golden:** numbers produced by running the pinned Manim release on inputs this child composes.

## Progress

- [x] (2026-12-07) Coverage table generated and on `main` (0bcd121); grain settled against it as a composite, agreed by the Phase 1 composite's session, which also ruled the engine work `C3`'s, moved trim, dashing and morphs here from `C2`, and routed point clouds and inset views.
- [ ] Composite committed; buildability review folded.
- [ ] Schema additions of `AD6`–`AD9` landed by the schema owner.
- [ ] `V1`–`V3` on trunk (the engine additions and the SDK kernel).
- [ ] `V4`–`V9` on trunk (the vocabulary).
- [ ] `V10`: parity scenes registered here, then compared after `K9`; recomposition.

## Parent-Level Acceptance

`C3` closes when all of the following hold on trunk, on both reference machines where a renderer is involved.

1. **Coverage.** The coverage table regenerates from the pinned wheel with no unclassified entry. For every entry whose builder is `C3`: a `same` or `better` entry is importable from `palladion` under its counterpart name and constructs; a `general` entry's Manim name raises the diagnostic its row promises. A test generated from the table checks both, so the table and the SDK cannot drift. Entries routed to `C2`, `C4` and `C5` are listed in the interface ledger and close there.
2. **No missing construct.** Every Manim name the owner's 337 videos use (the table's owner counts) resolves by item 1, and the scenes of at least twelve of those videos, chosen by the rule registered in `V10` before any is translated, translate with no construct lacking a counterpart. The translations stay outside the repository; the count of constructs met and missing is reported.
3. **Parity.** The parity scenes registered in this document (section "Parity registration") pass `A3`'s parity bullet: within one pixel at 1080p on rate-function values and on positions and sizes of shapes placed by coordinates, at the registered frames; a white shape at half opacity over black reads 128 ± 1; the owner has seen the side-by-side renders.
4. **Guards.** In the production SDK, `float()` and `bool()` raise on each of root `I1`'s five cases before the script can branch, each with its own code and a message naming the reactive form, and succeed on the controls (a `Constant`, static geometry such as `circle.radius` and a constant `MathTex`'s width).
5. **Mathematics, layout and charts.** Each named behaviour of the parent's Mathematics, Layout and Charts bullets is shown by a scene in `examples/` that is on the supported list, plus the fixtures the owning child names (`V2` for the curve bars taken over from `C2`: arc-length trim and dashing against analytic fixtures, morphs between shapes of different topology with no self-intersection pop on the fixture set).
6. **Closure.** A scene using trackers, live anchoring, expression-driven paths, a morph and a per-glyph `Write` builds to a `.pldn` that replays with no Python to bit-identical frames on the same host, and a beat shifted by whole frames keeps its frame keys.

## Grounding Baseline

- **The vocabulary** (coverage table, 0bcd121): 189 mobject classes (135 same, 32 better, 22 general), 75 animation classes (61, 2, 12), 49 rate functions (47 same, 2 excluded), 16 camera and scene classes with 239 own methods, and 475 method and attribute names in use. In the owner's videos the weight sits on `always_redraw` (7,074), trackers (`get_value` 11,992, `set_value` 10,565), placement (`move_to` 40,530, `next_to` 18,410, `arrange` 7,398), `FadeIn`, `Write`, `Create`, `Indicate`, `ReplacementTransform` and `MathTex` (22,941).
- **What trunk's engine does today** (read at 3926079; K1's hand-back confirms):
  - A `Text` or `Equation` is one path resource and at most two draws; no property varies per glyph, `sub_element` has no source and `provenance_map` is unread. Typesetting is not yet wired into the build (`K9`).
  - Path sources are a static resource, a traced curve and a sampled function. There is no trim, dash, morph or path with expression points, in the schema, the evaluator or `cpp/curve` (stroke and flatten only).
  - The package schema has no stroke join or cap; the evaluator writes miter and butt.
  - A tween runs `from + (to − from) · rate(r)` with `from_current()` resolved at build; a zero-length clip is an instantaneous step; an additive clip adds, on `Scale` too.
  - An expression reads constants, time, runtime inputs and its domain parameters. It cannot read another node or a track.
  - Layout poses are not interpolated between key poses. A time-varying plotted curve is realized again every frame under its certificate (6.2 ms for `t·sin t` on [0, 100]). A spring on a rotation runs per component.
  - `K3.c`'s `measure` job returns sizes only.
- **Not measurable before `K9`:** anything rendered. Until then evidence is the Python suite, `pld-ir build`, `eval` and `snapshot` on emitted packages, C++ unit tests, and goldens.

## Design

Root `I1`–`I3` and `I5` bind this child. The decisions below are what its children share.

### AD1. One namespace, and who owns which path

- **`[binding — K9.b, C2 and C5 write into the same package]`** `from palladion import *` is the whole surface. `C1` keeps `core/`, `ir/`, `expr/`, `client/` and the run entry point. `C3` owns these subpackages of `python/palladion/`, created by the child named:
  - `theme/` (constants, colours, the default theme), `rate/`, `mobject/` (the base classes, values, placement, style, the path API, `.animate`, trackers), `timeline/` (the scene, animations as values, groups, anchors, presence), `compat/` (Manim-idiom diagnostics): `V3`;
  - `geometry/`: `V4`. `animation/`, `morph/`: `V5`. `tex/`, `table/`: `V6`. `plot/`, `three_d/`: `V7`. `layout/`, `graph/`: `V8`. `chart/`: `V9`;
  - `text/` and `narration/` hold the fixture vocabulary `K9.b` needs (`AD12`); `text/` then passes to `C2` for the full text mobjects.
  - `python/palladion/vocabulary.py` is `C3`'s export list. `palladion/__init__.py` (C1's) re-exports it with one line, asked of `C1` once.
  - The core's `Node.animate(prop, to=, during=)` becomes `Node.tween` (asked of `C1`): on every handle `.animate` is the builder of `AD5`, and one name with two meanings in one package is what root `I1` rules out.
- Outside Python: `cpp/ir/diagnostics/c3.toml`; `tests/parity/` (goldens, their generators, the comparison tool); new files in `cpp/eval/` and `cpp/curve/` named in `AD6`–`AD9`; job file `ci/jobs.d/c3.toml`; `deps.d/c3.lock` if a child needs a dependency. Edits to existing `K1`, `K5` and `K8` files are listed per child and told to `C1` with the slot request.
- **Manim is MIT-licensed.** Where the same result needs the same arithmetic (shape construction, point alignment, rate functions, placement), a child ports Manim's code with its licence text and a notice beside the port. Nothing else of Manim's is vendored and Manim is not a dependency: goldens are generated offline.

### AD2. A handle is a node, and nothing becomes another

- **`[binding — identity is what caches, morph matching and diagnostics key on]`** Every vocabulary object is a node of the scene (a subclass of the core's node classes) with `key=`; a composite object is a subtree whose generated children are keyed by their role or datum. A Python handle stands for the same node for the whole scene. There is no `become`, no target copy, no saved state and no `Transform` that leaves one object wearing another's shape: `ReplacementTransform(a, b)` is the morph, after which `b` is on screen (coverage table, naming rule).
- **Base and live.** `mob.get_center()` and every other read is of base values: a number when the inputs are constants (root `I1`'s escape rule), an expression when they are expressions. `mob.live` is the same handle read through the engine: its reads are expressions of the node's evaluated properties, tracks included. `a.always.next_to(b, UP)` (Manim's own name for it) is `a.next_to(b.live, UP)`: continuous anchoring.
- **Editing the base after the timeline has the node** (`dot.set_color(RED)` written between two animations, expecting it to happen then) raises `BASE_EDIT_AFTER_TIMELINE`, naming `dot.animate.set_color(RED)` and its instant form. *Why:* it is the one mistake a builder-style timeline invites, and it fails silently otherwise.

### AD3. Values, and the five guards

- **`[binding — one rule for every class that returns a number]`** Every quantity a class accepts or returns (a coordinate, length, angle, colour, opacity, count that sizes nothing) is a number or an `Expr`; a point is three of them. With constants a point reads as a `numpy` array, as in Manim; otherwise as a vector of expressions that supports the same arithmetic, indexing and `numpy` ufuncs.
- **Guards** (parent `A5`, root `I1`). `float()`, `int()`, `bool()`, indexing and iteration that need a concrete value raise, at the author's line, with the reactive form in the message:

| Case | Code | File |
|---|---|---|
| a time-varying value | `TIME_VARYING_READ` | `k1.toml` (on trunk) |
| a runtime-input value | `RUNTIME_INPUT_READ` | `k1.toml` (on trunk) |
| a bound placed by a container that is still open | `UNFINISHED_LAYOUT_READ` | `c3.toml` |
| a speech duration with no bound asset | `UNMATERIALIZED_SPEECH_DURATION` | `c3.toml` |
| a width of `MathTex(engine="tex")` with a cold cache | `UNMATERIALIZED_EXTERNAL_TEX` | `c3.toml` |

  A container is open until the block or call that builds it ends; a read then goes to the daemon's layout measurement. Controls that must succeed: a `Constant`, a static shape's geometry, a constant `MathTex`'s intrinsic size, a child's box in a finished container.
- **Manim idioms** are diagnosed from one table generated from the coverage classification (`compat/`): each `general` name and each diagnosed method (`play`, `wait`, `add_updater`, `always_redraw`, `get_value()` used as a number, `.points =`, `generate_target`, `save_state`, `become`, `Transform`) raises `MANIM_IDIOM` with the row's form to write. No mechanism beyond these exists to distrust the author (root, assumptions).

### AD4. Geometry is Manim's control points

- **`[binding — placement, Create, Transform and the goldens all read the same arrays]`** A path object holds Manim's cubic control points, four per curve, built by ports of Manim's constructions, so curve counts, subpath order and bounding boxes (the extent of the control points, as Manim computes them) are Manim's. *Why:* `Create` reveals by proportion of curves, `Transform` pairs subpaths and subdivides curves, and `next_to` measures boxes; a different segmentation changes all three.
- Constant points travel as a path resource. Points that are expressions travel as an expression path (`AD6`). Manim's path methods (`set_points_as_corners`, `add_line_to`, …) build the arrays; reading a static path's `points` returns the constant array; assigning `points` is the `MANIM_IDIOM` diagnostic.
- **Units.** The frame is 8 units high and 1 unit is 1 metre (root `I3`); Manim's constants keep their values. Manim's `stroke_width` w is `w · 0.01` units (its Cairo line-width multiple at the default frame), constant on screen under 2D camera zoom, as in Manim. `MathTex(font_size=f)` sets an em of `f / 96` units (Manim compiles at 10 pt and scales by `f / 960` per point); `V3` fixes each such mapping from the pinned source and a golden.

### AD5. Time: animations are values and the timeline is a tree

- **`[binding — every animation class and every scene is written against it]`**
  - An animation is a value: `Create(m, run_time=1, rate_func=smooth)`. It does nothing until it is a leaf of the scene's timeline. `scene.timeline = Sequential(...)`; `Sequential` and `Parallel` nest, and `Sequential.add(...)` appends. There is no `play` and no `wait` (root `I1`): `Wait(d)` is a leaf.
  - **Anchors.** Any leaf or group takes `.at(point)` and `.until(point)`, where a point is a narration cue, another item's `.start` or `.end`, or seconds from the scene's start. `scene.constrain` remains the escape hatch.
  - **Length.** `run_time=d` is fixed: whole frames when `d` is whole frames, else `K1`'s window of the frames either side. `run_time=(lo, hi)` is elastic and stretches to a pinned successor; `Wait()` with no length is the elastic hold. In a `Sequential`, a child pinned with `.at` is preceded by an implicit elastic hold, so fixed content plays at its speed and holds, as `self.wait()` does.
  - **Manim's composition is arithmetic inside one interval.** `AnimationGroup`, `LaggedStart`, `LaggedStartMap` and `Succession`, and `lag_ratio` over an object's parts, do not make intervals: each member's progress is Manim's function of the group's progress (its start offset, its run time, the group's rate function), composed into the member's rate expression. A group whose run time is whole frames therefore shows Manim's frames exactly, and lag offsets are exact in continuous time. This holds for a group rate function that never decreases; where group time runs backwards Manim's result depends on which members earlier frames began, and `V5` registers what it builds for that case.
  - **Presence is derived.** A node is on screen from frame 0 if `scene.add` put it there, else from the start of the first leaf that touches it; a remover (`FadeOut`, `Uncreate`, a morph's source) takes it off at its end. The compile writes these as instantaneous `Visible` steps. Paint order among unordered siblings is order of introduction, then `z_index`, as in Manim.
  - **State at a time is the engine's.** `mob.animate.<method>(...)` describes a change, not a target copy: its end is an expression of the value current when it starts (`AD7`), so chains and reorderings need no bookkeeping in Python.
- **Frame parity with Manim** holds where run times are whole frames: frame `k` of an `n`-frame animation has progress `k / n`, the next leaf's first frame shows the end state. Parity scenes register frames there (parent, `C3` inheritance).
- The compile from timeline to intervals, constraints, clips and visibility steps runs in Python when the scene is handed over; the solve stays the build's.

### AD6. Engine: expressions that read nodes, trackers, and paths with expression points (`V1`)

- **`[binding — schema; V3–V9 emit it and K8 lowers it]`** An expression may read a component of another node's evaluated property. The evaluator orders nodes and properties by these reads; a cycle is the build error `EXPR_READ_CYCLE`, naming the nodes. A read's binding time is that of the property read: `Time` if it has a clip or a time-varying base, `RuntimeInput` if a runtime input reaches it. To an expression kernel a read is a leaf whose value the evaluator supplies, as `Time` and a runtime input are, so `K8` gains a table row and no mechanism. A read's value is a function of clip-local time, so whole-frame shifts keep frame keys.
- **A value tracker** is a node with one property, `Value` (two components, the second for `ComplexValueTracker`), and no geometry; `tracker.value` is a read of it and `tracker.animate.set_value(v)` a tween of it. `get_value()` returns that expression.
- **An expression path** is a path source whose verbs are a resource and whose control points are expression outputs, evaluated on the CPU per frame into the snapshot's inline path; a path with constant leaves is realized once. Runtime inputs are allowed in it: it is not baked.
- **Stroke join, cap and miter limit** become fields of the 2D path in the package schema, with SDK properties; the evaluator writes them through. The default theme takes Cairo's defaults as Manim leaves them (miter with limit 10, butt), which changes the snapshot's fixed miter limit of 4 for miter joins: a schema-owner call, put with the diff.
- Existing files touched: the validator (binding times through reads, the cycle check), the evaluator's property pass, `K8`'s lowering table (one row), the core's emitter. *Why the validator, which `K1` expected to stay closed:* a read makes a property's binding time depend on another property's, which only the validator can prove before a baked sink consumes it.

### AD7. Engine: clips that are expressions of progress and of the current value (`V1`)

- **`[binding — schema; how .animate, Rotate, MoveAlongPath and relative changes are expressed]`** One clip content is added beside the tween: the property follows an expression whose parameters are the clip's linear progress in [0, 1] and the components of the value `from_current()` would give. A tween is the case `current + (to − current) · rate(p)`. With it: a scale by `k` is `current · k`, however many are chained (this is the scale composition the Phase 1 composite's session asked `C3` to choose: a relative end, since a multiplicative additive clip would fix only scale); a turn about a point moves the translation on an arc where a tween would cut the chord; `MoveAlongPath`, `Homotopy` on a transform and `UpdateFromAlphaFunc` are the same clip. The end value is the expression at progress 1, held as a tween's is.
- `Rotate` and `.animate.rotate` therefore turn the object; Manim's `.animate.rotate` interpolates points along chords, a difference the coverage table names.
- Springs stay `K1`'s. A spring on a rotation takes the long way to a target in the opposite hemisphere (K1's limit): no Manim animation is built on a rotation spring.

### AD8. Engine: trim, dash and morph (`V2`)

- **`[binding — schema; taken over from C2 with its bars, and C2 builds on them]`** Each enters as geometry ahead of flattening, so `K5`'s pinned strip output does not move.
  - **Trim.** A 2D path has a visible range `[a, b]` as two animatable properties and a mode: Manim's proportion of curves (the default theme's, for parity) or arc length (opt-in, and `C2`'s default). Fill and stroke both apply to the trimmed path, as Manim's partial paths do.
  - **Dash.** A dash pattern as Manim's `DashedVMobject` defines it (count, ratio, offset, equal lengths by arc length), and a general pattern of lengths for `C2`; the offset is animatable. Dashing follows a path whose points move.
  - **Morph.** A path source naming a source node, a target node and a path arc. At build, after the solve, the stage evaluates the source's geometry and style at the morph's start and the target's at its end, in the morph node's parent space, aligns them by Manim's rule (pair subpaths, subdivide curves to equal counts, null subpaths for the unmatched), and bakes the aligned arrays and both styles; the evaluator interpolates points (straight, or along the arc) and style in encoded sRGB by an animatable progress. A source that depends on a runtime input is `RUNTIME_INPUT_IN_BAKED_SINK`. The topology-aware morph that avoids self-intersection (the bar taken from `C2`) is a second alignment rule behind the same source, opt-in for mathematics and `C2`'s default.
- Which leaf of one object morphs into which leaf of another (Manim's family alignment, and matching by key) is decided in Python (`V5`, `V6`): it depends on tree shape and keys, which Python has, and never on outlines. Point alignment is decided at build, where every outline is.

### AD9. Engine: glyphs are nodes (`V2`)

- **`[binding — schema and protocol; C2's text mobjects share it, K9's delegate sees it]`** A typeset node may declare a child node per typeset item (a glyph or a rule). The build binds each to its item's outline, placed transform and provenance; the typeset result carries items, and a declared item count that differs from the typeset one is a build error. A glyph is then an ordinary node: every property, track, animation, morph and placement applies to it, `MathTex` parts are groups of glyph nodes, and an entity is the glyph's node with its item as `sub_element`.
- A typeset node that declares no glyphs draws as it does today, as one path. The fixture vocabulary of `AD12` uses that form, so `K9.b` does not depend on this work, and the vocabulary switches to glyph nodes when `V2`'s glyph milestone is on trunk. That milestone is its own pull request and lands either before `K9.b` takes its fixture evidence or after `K9.b` lands (ledger 4441e97); `C1` says which at the slot request.
- **What must cross the daemon protocol** (for `K9`'s brief): `measure` also returns, per math or text item, its **structure**: for each typeset item its ink box, source byte range, syntax node, glyph and font ids and rule flag; and the syntax tree (parent, source range, kind); in em, as the C interface has them. And `measure` accepts a layout request and returns its boxes (the control of `AD3`). No outline reaches Python: selection, part boxes for placement, `Write`'s stagger and morph matching need structure only. The build's typeset stage must produce the same items for the same request, which holds because both call one library at one build id.

### AD10. Mathematics text (`V6`)

- `MathTex(*strings)` is an equation node; each string argument is a part (a keyed group), each part's glyphs are glyph nodes. Parts are selected by argument index, by TeX substring and by syntax node, and a selection is a group of glyph nodes, never a glyph index: a changed equation does not shift what a selection means. Manim's glyph-index slicing of a part (`eq[0][3:5]`) is the `MANIM_IDIOM` diagnostic naming selection by TeX.
- **Structural morphing** (`TransformMatchingTex`, deliberately better): Manim's matching where its keys match; beyond it, a tree diff on the two syntax trees with `S2`'s deterministic tie-breaks (identical subtrees largest first, then atoms by key in reading order), and author keys for many-to-one and one-to-many. Matched leaves morph; the rest fade, as in Manim.
- **`engine="tex"`** runs real TeX at build as Manim does (`latex`, `dvisvgm`), in the Python builder, into a content-addressed cache; its outlines enter the package as path resources, so the package stays closed. A width read before the cache holds the result is `UNMATERIALIZED_EXTERNAL_TEX`; the first build materializes every such equation in one batch at hand-over, and the measured width then feeds layout. A runtime input in its source is `RUNTIME_INPUT_IN_BAKED_SINK`. It is never a fallback.

### AD11. Placement and layout

- **`[binding — one arithmetic for every class]`** `next_to`, `align_to`, `move_to`, `to_edge`, `arrange`, `arrange_in_grid` and the rest keep Manim's names, parameters and arithmetic on boxes (`V3`), evaluated in Python on base values; typeset boxes come from the daemon's measurement. Python lays out nothing else: flex and grid containers are solved by the build at key poses (`V8`).
- **Containers.** Layout poses are not interpolated by the evaluator; when a container's layout changes between key poses, `V8` writes the tween of each child from its old slot to its new one.
- **Avoidance.** A label asked to avoid moving content is placed at each key pose against the swept bounds of that content over the pose's interval, from the interval evaluator; the choice is baked. A runtime input in what it avoids is refused.

### AD12. The fixture vocabulary: shapes for `K9.b`

`K9.b` builds only what its fixture needs. These are the shapes; `V3` builds the same classes, and whichever lands first, the other adopts it.

| Class | Module | Constructor (keyword-only after `*`; every class also takes `key=`) | Lowers to |
|---|---|---|---|
| `Scene` | `timeline/scene.py` | `Scene(fps=60, *, background=BLACK, frame_height=8.0, aspect=Fraction(16, 9))`; `.add(*mobjects)`; `.timeline` | the core scene |
| `MathTex` | `tex/mathtex.py` | `MathTex(*tex_strings, font_size=48, color=WHITE, engine="typst", arg_separator=" ")` | one core `Equation`, source the strings joined, em `font_size / 96`, fill opacity 1, stroke width 0 |
| `Text` | `text/text.py` | `Text(text, *, font_size=48, color=WHITE, font="", weight=NORMAL, slant=NORMAL)` | one core `Text` |
| `Flex`, `Grid` | `layout/containers.py` | `Flex(*children, direction="row", wrap=False, align="start", justify="start", gap=0.0, padding=0.0)`; `Grid(*children, columns, rows=0, column_gap=0.0, row_gap=0.0)` | the core containers |
| `Axes` | `plot/axes.py` | `Axes(x_range=(-7, 7, 1), y_range=(-4, 4, 1), *, x_length=12.0, y_length=6.0, tips=True)`; `.c2p(x, y)`, `.p2c(point)`; `.plot(fn, x_range=None, *, samples=None, **style)` | a group of paths; `plot` traces `fn` to a core `ParametricCurve` in axis coordinates, and with `samples=n`, or when `fn` cannot be traced, samples it at build into a `SampledCurve` |
| `Narration` | `narration/narration.py` | `scene.narrate(asset_id, text, **spec)` returns it; `.start`, `.end`, `.cue(word_or_phrase, occurrence=1)`; it is a timeline leaf | the speech request of `C1`'s `FD3`; cues from the lock directory's `trust: cue` words |
| `SpringTo` | `animation/spring.py` | `SpringTo(mobject, target, *, stiffness, damping, mass=1.0, run_time=(lo, hi))` | the core spring clip on translation |
| `ParametricSurface` | `three_d/surface.py` | `ParametricSurface(fn, *, u_range=(0, 1), v_range=(0, 1), resolution=(32, 32), color=BLUE, metalness=0.0, roughness=0.5)` | the core `Surface` |
| `InWorld` | `mobject/embed.py` | `InWorld(*children)`: a group drawn on a plane in the world, placed by its transform | a group with the planar embedding |
| a screen label | — | any 2D object not under `InWorld` is `Screen` and display-referred | the default embedding |

Colours are Manim's constants (`theme/`); a style keyword is `color`, `fill_color`, `fill_opacity`, `stroke_color`, `stroke_width`, `stroke_opacity`. The fixture's timeline is `Sequential` and `Parallel` of `FadeIn`, `Create`, `Wait` and `SpringTo`, anchored with `.at(narration.cue(...))`.

### Parity registration

Two sets, registered here by `V10` before the first comparison of either.

- **Numeric set.** Scenes `V10` composes, each a Manim script and a Palladion script of the same content with whole-frame run times at 30 fps, ordered by the usage ranking. For each: the frames compared and the quantities (rate-function values through an animated coordinate; positions and sizes of shapes placed by coordinates). Tolerance: one pixel at 1080p, 8/1080 units. Typeset positions and morph in-betweens are not in this set.
- **Owner set.** Scenes of the owner's videos, named by video and scene ordinal only, translated outside the repository and rendered side by side for the owner. Nothing derived from them is committed; counts are.

*(Registered scenes and frames: pending `V10`.)*

### Empirical unknowns

| Unknown | Resolved by |
|---|---|
| Whether a read lowers in `K8`'s tape and kernels as a supplied leaf with one table row | `V1`, first milestone; if not, the finding goes to `C1` before more is built |
| What a scene of 10⁴–10⁵ glyph nodes costs in the builder, the build and Tier 0 | `V2`, measured on a `W-math`-sized scene and reported to `C11` |
| Whether Manim's control points for arcs and its Pango-free shapes reproduce to 1e-9 from ported arithmetic on every platform | `V4`, goldens |
| Whether font outline segmentation leaves `Write`'s per-glyph drawing recognisably Manim's | `V10`, side by side; judged by eye by `A3`'s ruling |

## Children

### V0: Coverage table — `direct`

- **Purpose:** The classification every other child is checked against.
- **Acceptance:** done: `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`, regenerable, refusing gaps.
- **Edges:** `blocked-by: —`; `blocks: V3–V10`. **Contracts:** owns `Z1`. **Required:** required. **Status:** `landed` (0bcd121).

### V1: Engine — reads, trackers, expression paths, progress clips — `spec`

- **Purpose:** What turns updaters, `always_redraw` and `.animate` into things the engine evaluates: `AD6` and `AD7`.
- **Acceptance:**
  - The schema additions, as the schema owner lands them, with the round-trip and hash-sensitivity tests passing on every new field.
  - A tracker tweened on a timeline drives, through reads, a second node's translation and an expression path's points; the package replays with no Python; a read cycle is `EXPR_READ_CYCLE` naming both nodes; a runtime input reaching a baked sink through a read is refused.
  - A relative clip chain (`scale 2` then `scale 3` from base 1) ends at 6 whatever order the solve gives two unordered clips an order for; a turn about a point keeps its distance from the point at every frame within 1e-12.
  - Both expression evaluators agree with the CPU on a kernel whose expression contains a read, on both backends (`FD15`'s row).
  - A beat shifted by whole frames keeps every frame key in a scene using all of the above.
  - Join, cap and miter limit reach the snapshot from an SDK property.
- **Edges:** `blocked-by: —`; `blocks: V3 (emission), V5, V7, V8`. **Contracts:** owns `Z2`. **Design inheritance:** `AD6`, `AD7`; root `I2`, `I3`; `C1` `FD4`, `FD6`, `FD11`. **Required:** required. **Status:** `not-dispatched (dispatchable now)`.

### V2: Engine — trim, dash, morph, glyph nodes — `spec`

- **Purpose:** The path operations `Create`, `DashedLine`, `Transform` and `Write` stand on: `AD8` and `AD9`. Takes over `C2`'s bars for trim, dashing and morphs.
- **Acceptance:**
  - Arc-length trim and dashing match analytic fixtures (a circle, a straight polyline, a cubic of known length) within the flattening bound; trim by proportion of curves matches Manim's partial-path goldens.
  - Aligned morph arrays equal Manim's `align_points` goldens for the registered shape pairs; on the fixture set of shapes of different topology the opt-in rule shows no self-intersection at any sampled progress.
  - A typeset node with glyph children renders pixel-equal to the same node without them (CPU mirror, both forms), carries `sub_element` per glyph, and refuses a wrong count. Builder, build and Tier-0 cost on a `W-math`-sized scene is reported.
  - A morph whose source is a moving, expression-driven path takes the source's geometry at its solved start.
- **Edges:** `blocked-by: —`; the glyph milestone lands as `C1` slots it around `K9.b`; `blocks: V5, V6`; external: `C2` builds on it. **Contracts:** owns `Z3`. **Design inheritance:** `AD4`, `AD8`, `AD9`; `C1` `FD9`, `FD13`. **Required:** required. **Status:** `not-dispatched (dispatchable now)`.

### V3: SDK kernel — `spec`

- **Purpose:** The classes and rules every vocabulary module is written in: `AD1`–`AD5`, `AD11`'s arithmetic, `AD12`.
- **Acceptance:**
  - The base classes, values and the path API; Manim's constants and default theme; all 47 rate functions equal Manim's goldens at 1,001 points within 1e-12, traced and as plain functions.
  - Placement: each method of the table's `place` and `read` families equals Manim's goldens on a registered set of shape pairs and parameters within 1e-9.
  - The timeline compiles to packages `pld-ir build` accepts: fixed and elastic lengths, `.at` and `.until`, the implicit hold, Manim's group arithmetic (member progress equals Manim's goldens at every frame of whole-frame groups), presence steps and introduction order.
  - The guard matrix of `AD3`, five cases and four controls, in a test named for `A5`; `BASE_EDIT_AFTER_TIMELINE`; the idiom table generated from the coverage table, each row raising.
  - The fixture vocabulary of `AD12`.
- **Edges:** `blocked-by: V0`; emission of `AD6`–`AD9` features follows the schema landing; `blocks: V4–V10`. **Contracts:** owns `Z4`, `Z5`. **Design inheritance:** `AD1`–`AD5`, `AD11`, `AD12`; root `I1`; PR #18's timing statement. **Required:** required. **Status:** `not-dispatched (dispatchable now)`.

### V4: Geometry vocabulary — `direct`

- **Purpose:** Every `same` shape of the table built by `C3`: arcs, lines, polygons, tips, shape matchers, braces, labelled shapes, frame rectangles.
- **Acceptance:** control points, curve counts and style defaults equal Manim's goldens over a registered sweep of constructor parameters, within 1e-9; each class also builds from expression parameters into an expression path; the coverage test of item 1 passes for its rows.
- **Edges:** `blocked-by: V3`; `blocks: V10`. **Contracts:** consumes `Z4`. **Design inheritance:** `AD4`. **Required:** required. **Status:** `not-dispatched (blocked-by V3)`.

### V5: Animation vocabulary — `spec`

- **Purpose:** Every animation of the table: creation, fading, growing, indication, movement, rotation, numbers, speed, composition, and the transform family with Manim's family alignment (`AD8`).
- **Acceptance:** for each `same` animation, the animated object's control points and style at every frame of a whole-frame run equal Manim's goldens (its own `interpolate` at that progress) within 1e-9 for shapes, in evaluation of the built package; defaults (run time, rate function, lag ratio) equal the inventory's; each `general` animation raises its row's diagnostic.
- **Edges:** `blocked-by: V1, V2, V3`; `blocks: V6, V10`. **Contracts:** consumes `Z2`–`Z5`. **Design inheritance:** `AD5`, `AD7`, `AD8`. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V2, V3)`.

### V6: Mathematics text — `spec`

- **Purpose:** `MathTex`, `Tex` and what is built from them: parts and selection, term highlight, structural morphing, numbers that follow a value, matrices and tables, brace labels, titles and lists, `engine="tex"` (`AD10`).
- **Acceptance:** the parent's Mathematics bullet for `MathTex`: structural morphing on `S2`'s cases (repeated terms, reordering, `x + x → 2x`, `a(b + c) → ab + ac`), deterministic under shuffles; term highlight and braces; the cold-cache read raising and the measured width feeding a container; a `DecimalNumber` following a tracker with nothing typeset at render.
- **Edges:** `blocked-by: V2 (glyphs), V3, V5`; external: structure over the daemon protocol (`K9`); until then a provider over the typesetting library's own tool. `blocks: V10`. **Contracts:** consumes `Z3`, `Z4`. **Design inheritance:** `AD9`, `AD10`; `S2` section 5. **Required:** required. **Status:** `not-dispatched (blocked-by V2, V3, V5)`.

### V7: Coordinate systems, plots and fields — `spec`

- **Purpose:** `NumberLine`, `Axes`, the planes, function graphs, areas and `RiemannRectangles`, `ImplicitFunction`, vector fields and stream lines, `TracedPath`, the 2D camera, `LinearTransformation` (`MatrixTransform`), and the coordinate logic of `ThreeDAxes` and `ParametricSurface`.
- **Acceptance:** the parent's bullet: `NumberPlane` stable at 1,000× zoom (lines generated for the view in float64; a new path source in `cpp/eval`, named in the ledger first); traced and build-time-sampled curves; `tan x`, `1/x` and `floor x` break, with an inline path clipped near a pole (K1's residue); `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`. Axis furniture and tick positions equal Manim's goldens.
- **Edges:** `blocked-by: V1, V3, V4`; `blocks: V9, V10`; external: `C5` draws the 3D entries. **Design inheritance:** `AD4`, `AD6`; `C1` `FD11`. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V3, V4)`.

### V8: Layout and graph layout — `spec`

- **Purpose:** Containers, avoidance, continuous anchoring, and layouts for graphs (`AD11`).
- **Acceptance:** the parent's Layout bullet: flex and grid containers with animated re-layout; key-pose avoidance valid over the swept interval on a fixture where a label would otherwise be crossed; `always` anchoring to a tweened node; Manim's graph layouts by name and a layered layout with routed edges that cross no node.
- **Edges:** `blocked-by: V1, V3`; external: the build's layout stage (`K9`); `blocks: V9`. **Design inheritance:** `AD2`, `AD11`; `S2` section 8. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V3)`.

### V9: Charts and graphs — `direct`

- **Purpose:** `BarChart`, line, scatter and pie charts, `SampleSpace`, `Graph`, `DiGraph` and flowcharts.
- **Acceptance:** the parent's Charts bullet: each chart animates a change of data; ticks are chosen automatically; labels do not collide on the registered data sets (checked on evaluated boxes).
- **Edges:** `blocked-by: V5, V7, V8`; `blocks: V10`. **Required:** required. **Status:** `not-dispatched (blocked-by V5, V7, V8)`.

### V10: Parity, translation and examples — `spec`

- **Purpose:** The evidence for parent-level items 1–3 and 5, and the scenes that join `examples/`.
- **Acceptance:** the parity registration above filled in before any comparison; the numeric set passing after `K9`; the owner set rendered side by side and shown; the translation count of item 2; mathematics scenes on the supported list; the generated coverage test of item 1.
- **Edges:** `blocked-by: V4–V9`; external: `K9` on trunk for anything rendered; closes after the entries routed to `C2`, `C4`, `C5` land. `blocks: —`. **Required:** required. **Status:** `not-dispatched (blocked-by V4–V9, external K9)`.

## Cross-Child Contracts

- **`Z1` — the coverage table.** Owner `V0`. It is the list every child's rows are checked against; a child that finds a row wrong brings it to this document's writer, who changes the classification file.
- **`Z2` † — reads, trackers, expression paths, progress clips, stroke fields** (`AD6`, `AD7`). Owner `V1`, schema through the schema owner. Consumers `V3`–`V9`, `K8` (one row), `C2`, `C5`.
- **`Z3` † — trim, dash, morph, glyph nodes, and structure over the protocol** (`AD8`, `AD9`). Owner `V2`. Consumers `V5`, `V6`, `C2`, `K9` (protocol, delegate).
- **`Z4` — the kernel's classes and rules** (`AD2`–`AD5`, `AD11`). Owner `V3`, at its first milestone. Binds `V4`–`V10`.
- **`Z5` — goldens.** Owner `V3` for the generator and format (`tests/parity/`): a golden names the Manim version, the script that made it and its inputs, and is generated offline. Each child adds its own.

## Ordering & Dependency Map

```
V0 (landed) ─► V1 engine: values ─┐
              V2 engine: paths ───┼─► V4 geometry ──┐
              V3 SDK kernel ──────┘   V5 animations ─┼─► V6 math text ─┐
                                      V7 plots ──────┤                 ├─► V10 parity (after K9)
                                      V8 layout ─────┴─► V9 charts ────┘
```

`V1`, `V2` and `V3` start together: the schema diff of `AD6`–`AD9` goes to the schema owner first, and `V3` builds everything schema version 5 already expresses while it lands. `V4`, `V7` and `V8` start on `V3`'s first milestone. Code landings follow `C1`'s one order, a slot asked through the Phase 1 composite's session.

## Verification

- This composite: one buildability review by `doperpowers:adversarial-reviewer`.
- Each code branch: `doperpowers:review-code` at `high` over its base to its head, limited to its paths; the owner scan on every head pushed.
- Recomposition: the lineage check, then the six parent-level items; an integration review at `high` over `Z2`–`Z4`.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Per-glyph nodes change what `K9`'s delegate and cache see | the whole-node form stays; the glyph milestone is its own landing, slotted by `C1` |
| A harvest of the owner's scripts leaks an identifier | only names the public release defines are written, everything else is counted unnamed (ledger rule); the scan does not yet see identifiers |
| Goldens encode a Manim bug as the target | a `better` row is the only place a difference is allowed, and each is named in the table |
| Dynamic plots are slow in long scenes (6.2 ms a frame) | reported to `C11` with `V7`'s scenes; static leaves are realized once |
| Edits to `K1`, `K5`, `K8` files collide with `C1` | named per child, told with each slot request; new behaviour in new files |

## Deferred / Out of Scope

- **Routed, not built here:** text, SVG, image, point-cloud, boolean and 2D inset-view entries (`C2`); 3D mobjects and the 3D camera (`C5`); a scene through a second camera (`C4`).
- **Out of scope:** emulation of `.points` mutation, updaters or `play` (root `I1`); a mechanical checker beyond the guards of `AD3`; lint (`C8`).

## Tracking Map

> **Approved baseline commit:** pending this document's first commit. The split was agreed by the Phase 1 composite's session on 2026-12-07; the owner gates nothing here.

| Child | Grain | Base SHA | Artifact | Status | Notes |
|---|---|---|---|---|---|
| `V0` | `direct` | pre-cut | `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md` | landed (0bcd121) | — |
| `V1` | `spec` | — | — | not-dispatched | — |
| `V2` | `spec` | — | — | not-dispatched | — |
| `V3` | `spec` | — | — | not-dispatched | — |
| `V4` | `direct` | — | — | not-dispatched | — |
| `V5` | `spec` | — | — | not-dispatched | — |
| `V6` | `spec` | — | — | not-dispatched | — |
| `V7` | `spec` | — | — | not-dispatched | — |
| `V8` | `spec` | — | — | not-dispatched | — |
| `V9` | `direct` | — | — | not-dispatched | — |
| `V10` | `spec` | — | — | not-dispatched | — |

## Outcomes & Retrospective

Pending — written after Recomposition verifies Parent-Level Acceptance.
