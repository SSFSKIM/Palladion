# C3 — Authoring Surface, Mathematics and Charts (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C3`, `parent-pin: bf6a92ff22769076a5c2358c0e332e0dcc0ecef1 (sha256:0d0ff7c9d4dcffb3fb738f078c65a888f620ccd98862aa09aa13e1a2de129122)`, read again at e5eccb0 with the rulings made at this child's dispatch (ledger 4441e97). Root: `docs/doperpowers/specs/2026-12-05-palladion-design.md` (`I1`, `I2`, `I3`, `I5`). Inherited findings: `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`; `C1`'s composite `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` (`FD2`–`FD6`, `FD11`, `FD13`–`FD15`). **Level name:** Phase 1, Wave 2.
> `C3`'s section in the parent is the design contract. This document is `C3`'s composite: it cuts that section into children `V0`–`V10` and settles what they must agree on. It has one writer, the `C3` design session. A child marked `spec` gets an execution file `docs/doperpowers/plans/2026-12-05-p1-c3-<vid>-<topic>.md`, written by this document's writer when the child nears dispatch. Contracts between `V` children live here; what a Phase 1 sibling consumes goes through the interface ledger, whose writer is the session holding the Phase 1 composite ("the schema owner" below).

## Purpose

After `C3`, an agent that knows Manim writes a Palladion scene without improvising: every public class, rate function and camera capability of Manim CE 0.20.1 that puts something on screen has a counterpart it can look up (`docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`), the default theme looks and moves as Manim does, and a Manim idiom that has no place in a declarative script fails at its own line with the form to write instead. The same script is a closed, Python-free package: what Manim does with updaters, `always_redraw`, targets and `play` is here expressions, relations and a timeline the engine evaluates at any frame.

Terms. **Handle:** a Python object standing for one node of the scene. **Base value:** what a property holds before the timeline acts on it; Python knows it. **Live value:** what the engine evaluates at a frame, tracks applied; Python holds it only as an expression. **Structure:** what the typesetting library reports about a typeset string without its outlines (items with boxes and provenance, the syntax tree). **Golden:** numbers produced by running the pinned Manim release on inputs this child composes.

## Progress

- [x] (2026-12-07) Coverage table generated and on `main` (0bcd121); grain settled against it as a composite, agreed by the Phase 1 composite's session, which also ruled the engine work `C3`'s, moved trim, dashing and morphs here from `C2`, and routed point clouds and inset views.
- [x] (2026-12-07) Composite committed (7cc9c0b) and read by the Phase 1 composite's session, whose rulings are folded: all 337 videos translated, the owner parity set registered by hash, one writer per fixture file, glyph keys by source.
- [x] (2026-12-07) Buildability review (`doperpowers:adversarial-reviewer`) folded: fifteen findings, all taken; what moved is in that commit's message.
- [x] (2026-12-07) Second, narrow review of `AD5`–`AD9` and `AD11` folded: captures are taken before activation; a group captures by its kind; a warp is a clip on geometry with its binding times stated; no bake reads what is not there yet; a glyph key binds within one request; shapes are paired on their base state; re-layout runs over a declared span. `V3` found the em of `MathTex` and `Text` (`AD4`). `V3` dispatched from d70cd6f.
- [x] (2026-12-07) Delta check of those fixes folded, and reviewing stopped there: a `Succession` is a `Sequential` (a clip on part of an interval broke root `I3` and is withdrawn); two members of a lagged group on one object are a named difference; a glyph's shape key is computed by the producer under the base transform; a morph samples its source at its start before activation. `V3`'s ruling asked and given: a handle holds its core node (`AD2`).
- [x] (2026-12-07) First landings: `V3`'s `AD12` classes (#36, daca0e5); `V2`'s trim, dash, shape key and spline in `cpp/curve` (#39, 3847863, carried by `K9`'s narration clip). `K9.b` imports `V3`'s classes.
- [ ] Schema additions of `AD6`–`AD9` landed by the schema owner.
- [ ] `V1`–`V3` on trunk (the engine additions and the SDK kernel).
- [ ] `V4`–`V9` on trunk (the vocabulary).
- [ ] `V10`: parity scenes registered here, then compared after `K9`; recomposition.

## Parent-Level Acceptance

`C3` closes when all of the following hold on trunk, on both reference machines where a renderer is involved.

1. **Coverage.** The coverage table regenerates from the pinned wheel with no unclassified entry. For every entry whose builder is `C3`: a `same` or `better` entry is importable from `palladion` under its counterpart name and constructs; a `general` entry's Manim name raises the diagnostic its row promises. A test generated from the table checks both, so the table and the SDK cannot drift. Entries routed to `C2`, `C4` and `C5` are listed in the interface ledger and close there.
2. **No missing construct.** Every Manim name the owner's 337 videos use (the table's owner counts) resolves by item 1, and the scenes of all 337 videos are translated outside the repository, each built to a package, with no construct lacking a counterpart. Building is enough; rendering is not needed. The counts of constructs met and missing are reported, and nothing derived from the scenes is committed. Twelve videos, chosen by the rule registered in `V10` before any is translated, are the first gate, so gaps surface early.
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
  - A tween runs `from + (to − from) · rate(r)` (a rotation by the shorter arc between unit quaternions), with `from_current()` resolved at build to the one latest absolute writer that ends at or before the clip, else the base. A zero-length clip is an instantaneous step. Additive clips are applied after the absolute result, running or held: they add, on `Scale` too, and compose on a rotation.
  - An expression reads constants, time, runtime inputs and its domain parameters. It cannot read another node or a track.
  - Layout poses are not interpolated between key poses. A time-varying plotted curve is realized again every frame under its certificate (6.2 ms for `t·sin t` on [0, 100]). A spring on a rotation runs per component.
  - `K3.c`'s `measure` job returns sizes only.
  - The build runs five stages in order: validate, solve, resolve, bake, entity (`cpp/ir/src/build.cpp` at 3847863). Layout and typesetting are stages `K9` adds.
- **Not available before `K9`:** a scene rendered end to end from the SDK. Tier 0's CPU mirror and the GPU renderer already run on snapshot fixtures (`K5`). Until `K9`, evidence is the Python suite, `pld-ir build`, `eval` and `snapshot` on emitted packages, C++ unit tests, snapshot fixtures through the CPU mirror, and goldens.

## Design

Root `I1`–`I3` and `I5` bind this child. The decisions below are what its children share.

### AD1. One namespace, and who owns which path

- **`[binding — K9.b, C2 and C5 write into the same package]`** `from palladion import *` is the whole surface. `C1` keeps `core/`, `ir/`, `expr/`, `client/` and the run entry point. `C3` owns these subpackages of `python/palladion/`, created by the child named:
  - `theme/` (constants, colours, the default theme), `rate/`, `mobject/` (the base classes, values, placement, style, the path API, `.animate`, trackers), `timeline/` (the scene, animations as values, groups, anchors, presence), `compat/` (Manim-idiom diagnostics): `V3`;
  - `geometry/`: `V4`. `animation/`, `morph/`: `V5`. `tex/`, `table/`: `V6`. `plot/`, `three_d/`: `V7`. `layout/`, `graph/`: `V8`. `chart/`: `V9`;
  - `text/` and `narration/` hold the fixture vocabulary `K9.b` needs (`AD12`); `text/` then passes to `C2` for the full text mobjects. `C5` adds its 3D mobjects to `three_d/` in files of its own, named in the ledger, so each file has one writer.
  - `python/palladion/vocabulary.py` is `C3`'s export list. `palladion/__init__.py` (C1's) re-exports it with one line, asked of `C1` once.
  - The core's `Node.animate(prop, to=, during=)` becomes `Node.tween` (asked of `C1`): on every handle `.animate` is the builder of `AD5`, and one name with two meanings in one package is what root `I1` rules out.
- Outside Python: `cpp/ir/diagnostics/c3.toml`; `tests/parity/` (goldens, their generators, the comparison tool); new files in `cpp/eval/` and `cpp/curve/` named in `AD6`–`AD9`; job file `ci/jobs.d/c3.toml`; `deps.d/c3.lock` if a child needs a dependency. Edits to existing `K1`, `K5` and `K8` files are listed per child and told to `C1` with the slot request.
- **Manim is MIT-licensed.** Where the same result needs the same arithmetic (shape construction, point alignment, rate functions, placement), a child ports Manim's code with its licence text and a notice beside the port. Nothing else of Manim's is vendored and Manim is not a dependency: goldens are generated offline.

### AD2. Handles: nodes, collections and owners

- **`[binding — identity is what caches, morph matching and diagnostics key on; V3 freezes it for every later child]`** Every drawable (a path, a glyph, a typeset string, a surface) is a node with `key=`, and a Python handle stands for the same node for the whole scene. A handle holds its core node, as `handle.node`, and is not one: Manim's names live on the handle and the core's on the node, since on one object they collide (`scale` is a property there and a method here, `points` and `stroke_width` differ in shape and unit). `scene.add`, the timeline and every class take handles; a collection has no node. There is no `become`, no target copy, no saved state and no `Transform` that leaves one object wearing another's shape: `ReplacementTransform(a, b)` is the morph, after which `b` is on screen (coverage table, naming rule).
- **Groups are collections, as in Manim.** `Group`, `VGroup`, a slice, the parts of an equation and a selection by TeX are ordered collections of nodes that own nothing. A node may be in several. Style, placement, reads and animations on a collection act on its members with Manim's arithmetic: one box over the family, one about-point for all. *Why:* Manim scripts put one object in many groups (a row and a column of a table; `FadeOut(VGroup(*everything))`), the core's tree gives a node one parent, and a selection of glyphs that overlaps a part cannot be a second parent of them. Top-level nodes are children of the scene's root.
- **Owners** are what the engine must treat as a unit, and nothing else: a typeset node and its glyphs, a layout container and its items, an in-world plane, the camera's content, and `C2`'s layers. They are the core's group nodes, under names `V3` fixes.
- **Base edits are Manim's.** Until the timeline has a node, its methods edit its base state as Manim edits a mobject: a shape's control points are transformed in Python, so any sequence of shifts, turns and stretches gives Manim's points, shear included; a typeset node's affine is composed. On the timeline, change is what `AD7` and `AD8` express.
- **Base and live.** `mob.get_center()` and every other read is of base values: a number when the inputs are constants (root `I1`'s escape rule), an expression when they are expressions. `mob.live` is the same handle read through the engine (`AD6`): its reads are expressions of evaluated state, tracks included, and are never concrete in Python. `a.always.next_to(b, UP)` (Manim's own name for it) is `a.next_to(b.live, UP)`: continuous anchoring.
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

  A container is open until the block or call that builds it ends; a read then goes to the daemon's layout measurement. Controls that must succeed: a `Constant`, a static shape's geometry, a constant `MathTex`'s intrinsic size, a child's box in a finished container. `V3` builds the guard mechanism with the first two cases and the first two controls; the container case and its control are `V8`'s, the speech case comes with the narration vocabulary, the external-TeX case and the `MathTex` control are `V6`'s; `V10` runs the whole matrix in the production SDK as `A5`'s evidence.
- **Manim idioms** are diagnosed from one table generated from the coverage classification (`compat/`): each `general` name and each diagnosed method (`play`, `wait`, `add_updater`, `always_redraw`, `get_value()` used as a number, `.points =`, `generate_target`, `save_state`, `become`, `Transform`) raises `MANIM_IDIOM` with the row's form to write. No mechanism beyond these exists to distrust the author (root, assumptions).

### AD4. Geometry is Manim's control points

- **`[binding — placement, Create, Transform and the goldens all read the same arrays]`** A path object holds Manim's cubic control points, four per curve, built by ports of Manim's constructions, so curve counts and subpath order are Manim's. *Why:* `Create` reveals by proportion of curves, `Transform` pairs subpaths and subdivides curves, and placement measures the points; a different segmentation changes all three.
- **Manim measures two different sets of points**, and the port keeps each as its source has it, for base and for live reads: placement and `get_critical_point` reduce the anchors of a `VMobject` family and every point of a plain `Group`'s (`Mobject.get_points_defining_boundary` is every point, `VMobject`'s the anchors); widths and heights reduce every point. Goldens include a bowed cubic whose handles lie outside its anchors, where the two differ, alone, in a `VGroup` and in a `Group`.
- Constant points travel as a path resource. Points that are expressions travel as an expression path (`AD6`). Manim's path methods (`set_points_as_corners`, `add_line_to`, …) build the arrays; reading a static path's `points` returns the constant array; assigning `points` is the `MANIM_IDIOM` diagnostic.
- **Units.** The frame is 8 units high and 1 unit is 1 metre (root `I3`); Manim's constants keep their values. Manim's `stroke_width` w is `w · 0.01` units at the default frame. Under 2D camera zoom strokes scale with the picture: the pinned camera multiplies the line width by `frame_width / frame_width`, which is 1 whatever the comment beside it says, so halving the frame doubles a stroke on screen. The engine applies a stroke's width after the transform, so the camera's content carries an inherited stroke scale (`V7`, a property through the schema owner). `MathTex(font_size=f)` sets an em of `f · 72 / (96 · 72.27)` units: Manim compiles at 10 TeX points, `dvisvgm` writes big points, and the result is scaled by `f / 960`. `Text(font_size=f)` sets an em of `f / 72`. Both are `V3`'s measurements against the pinned release, and `V3` commits a golden for each such mapping.

### AD5. Time: animations are values and the timeline is a tree

- **`[binding — every animation class and every scene is written against it]`**
  - An animation is a value: `Create(m, run_time=1, rate_func=smooth)`. It does nothing until it is a leaf of the scene's timeline. `scene.timeline = Sequential(...)`; `Sequential` and `Parallel` nest, and `Sequential.add(...)` appends. There is no `play` and no `wait` (root `I1`).
  - **Anchors.** A leaf or group of `Sequential` and `Parallel` takes `.at(point)` and `.until(point)`, where a point is a narration cue, another such item's `.start` or `.end`, or seconds from the scene's start. `scene.constrain` remains the escape hatch.
  - **Length.** `run_time=d` is fixed: whole frames when `d` is whole frames, else `K1`'s window of the frames either side. `run_time=(lo, hi)` is elastic and stretches to a pinned successor. `Wait(d=1)` is Manim's fixed hold; `Hold()` is the elastic one. In a `Sequential`, a child pinned with `.at` is preceded by an implicit `Hold`, so fixed content plays at its speed and holds, as `self.wait()` does. A narration is a fixed leaf of the timeline, its audio's length rounded up to the frame grid, placed by a clip in the package (the schema owner's ruling, ledger f096b5f); a word used as an anchor is a constraint from the leaf's start whose offset is rounded to the nearest whole frame, ties to the later, before it is written, since the solve never rounds a hard bound.
  - **Defaults are Manim's as executed, not as declared.** Where a constructor computes a default from its subject (`Write` runs 1 s for fewer than 15 drawn members and 2 s otherwise, with a lag ratio of `min(4 / n, 0.2)`), the counterpart computes the same.
  - **Manim's lagged groups are arithmetic inside one interval.** `AnimationGroup`, `LaggedStart` and `LaggedStartMap`, and `lag_ratio` over an object's parts, make no intervals of their own, so lag offsets are exact in continuous time, and a group whose run time is whole frames shows Manim's frames exactly where its members animate different objects. The pinned `AnimationGroup.begin` begins every member at once, lagged ones included, so every member computes its change from the state at the group's start (`AD7`, before activation), and the compile realizes the group, per node and property, as one clip whose expression is piecewise in the group's progress. A member has no `.start` or `.end` to anchor to: the solver cannot name a time inside an interval, and asking for one names `Sequential` and `Parallel`.
  - **Two members of a lagged group on one object compose per property**, a named difference. In Manim every member rewrites its whole object on every frame, so the last listed wins everything, a member's starting copy sees what earlier-listed members wrote at their progress 0, and a finished member writes once more on the first frame past its end. Here members that write different properties of one object both apply (a fade and a highlight of one term). Where two write the same property, it shows the last listed of those inside their own windows, holds the value last written where none is, and ends at the last listed writer's end value.
  - **`Succession` is a `Sequential` of its members**, their run times scaled to the group's and the group's rate function applied across them. Manim begins a member when the one before it ends, and the member captures then. As intervals of the solve the members hand off on the frame grid (root `I3`: clip boundaries are whole frames), each a clip that captures at its own start, so a turn followed by a scale about the centre the object then has is exact where the members' run times are whole frames. As a member of a lagged group a `Succession` starts at its offset rounded to a frame. `V5` registers what it builds for the cases Manim leaves to its sampling: a group rate function that decreases or stops short of a member, and a `Succession` with a lag ratio other than 1.
  - **Presence is derived.** Each animation class says, per subject, whether it introduces it at its start, introduces it at its end (a morph's target), removes it at its end, or neither. A node is on screen from frame 0 if `scene.add` put it there, else from its first introduction. The compile writes these as instantaneous `Visible` steps.
  - **Presence is per node.** Adding or introducing a collection or an owner introduces its members with it, as Manim adds a family. Introducing one item of an owner that is not on screen (a row of a table, at its cue) brings the owner on as a frame only: its other items stay off until their own introductions, and each keeps its slot in the layout meanwhile (joining and leaving the flow is `V8`'s re-layout). Nothing reaches back from a clip: an item already on screen before its `FadeIn` shows until the fade begins, as in Manim.
  - **Paint order is Manim's.** Among nodes of equal `z_index`, order is the order of paint slots: a node takes a slot at its first introduction; a morph's target takes its source's slot; a node introduced again after removal takes a new last slot. `z_index` sorts before slots, across the whole scene, since top-level nodes are siblings. One difference is named: inside an owner (the glyphs of a typeset node) `z_index` orders among that owner's children only.
  - **State at a time is the engine's.** `mob.animate.<method>(...)` describes a change, not a target copy: its end is an expression of the value current when it starts (`AD7`), so chains need no bookkeeping in Python.
- **Frame parity with Manim** holds where run times are whole frames: frame `k` of an `n`-frame animation has progress `k / n`, and the next leaf's first frame shows the end state. Parity scenes register frames there (parent, `C3` inheritance).
- The compile from timeline to intervals, constraints, clips and visibility steps runs in Python when the scene is handed over; the solve stays the build's.

### AD6. Engine: expressions that read nodes, trackers, and paths with expression points (`V1`)

- **`[binding — schema; V3–V9 emit it and K8 lowers it]`** An expression may read evaluated state of another node:
  - **What a read returns.** The value at the instant being evaluated (each shutter step's), with every track applied, absolute and additive. Readable: a component of a property; an element of a node's world transform, which includes its ancestors' layout origins; the anchor box and the all-points box (`AD4`) of a node's evaluated geometry.
  - **Order and cycles.** The evaluator orders what is read before what reads it; a cycle is the build error `EXPR_READ_CYCLE`, naming the nodes.
  - **Binding time.** A read carries both flags of what it reads, independently and transitively: the union over that property's base value, every clip on it, and whatever those read. A tween driven by a slider is both time-varying and runtime-input-tainted. Only the validator can prove this before a baked sink consumes a value, which is why `C3` edits it though `K1` expected it to stay closed.
  - **Keys.** The snapshot holds a read's value, as a kernel's leaf value or already realized into geometry, so frame keys stay sound by value: a reader and its writer shifted together by whole frames keep their keys when the sampled values are equal, and a reader shifted against a writer that stays put gets new keys, as it must.
  - **Evaluators.** At an instant a read is a point to the value and interval evaluators and has zero derivative in the domain parameters. Over a time range its enclosure is the property's range over that range, which `V1` provides from the tracks, conservatively, for swept bounds.
  - **Kernels.** The snapshot producer and `K8`'s lowering enumerate two leaf classes today, time and runtime inputs. A read is a third, supplied per shutter step. That is more than a table row: `V1` settles it first, with `C1` told of the files.
  - **In Python** a live read is never concrete, whatever clips are attached later: `float()` of one raises `TIME_VARYING_READ`, naming the base read.
- **A value tracker** is a node with one property, `Value` (two components, the second for `ComplexValueTracker`), and no geometry; `tracker.value` is a read of it and `tracker.animate.set_value(v)` a change of it. `get_value()` returns that expression; `tracker.base` is the number it starts from.
- **An expression path** is a path source whose verbs are a resource and whose control points are expression outputs, evaluated on the CPU per frame into the snapshot's inline path with its verbs kept (today's inline producer writes every curve as lines); a path with constant leaves is realized once. Runtime inputs are allowed in it: it is not baked.
- **Stroke join, cap and miter limit** become fields of the 2D path in the package schema, with SDK properties; the evaluator writes them through. The snapshot already accepts any limit on a miter join. The default theme takes Cairo's defaults as Manim leaves them: miter with limit 10, butt caps.

### AD7. Engine: clips that are expressions of progress and of the state at their start (`V1`)

- **`[binding — schema; how .animate, Rotate, MoveAlongPath, relative changes and Manim's groups are expressed]`** One clip content is added beside the tween: the property follows an expression whose parameters are
  - the clip's linear progress in [0, 1];
  - the components of the property's **current value on the absolute layer**: exactly what `from_current()` gives, the one latest absolute writer that ends at or before the clip's start, else the base. Overlap stays `PROPERTY_CONFLICT` and a tie stays `AMBIGUOUS_PREDECESSOR`; nothing here invents an order for unordered clips;
  - **captured reads**: any read of `AD6`, marked captured, taken at the clip's start **before activation**. That is the value the read has at that instant in the scene with every clip of positive length that starts at that instant left out: an absolute one leaves its property at its current value, an additive one adds nothing. Clips that end there are in, zero-length steps among them. This is what Manim copies at `begin`: the centre a group scales or turns about after its members have moved, another property of the same node.
- **A capture looks only backwards.** It depends on clips that started earlier, never on the capturing clip or on the clips that start with it. So a group scale that captures its members' boxes to find its pivot does not ask its own translation and scale clips for their result, and the cycle check of `AD6` does not count a captured read as an edge; steps at one instant that capture one another are `EXPR_READ_CYCLE`. A capture is a pure function of the package, the runtime inputs in force and the clip's solved start. The evaluator computes it on demand, through the captures of earlier clips where the chain leads, so a shard that starts inside a clip gets the values a render from frame 0 gets; where no runtime input is in reach the build may fold it.
- **The vocabulary writes only absolute clips.** Additive clips ride on top of the absolute layer and are not part of its current value: a base scale of 1 under a held additive 1 shows 2, and "scale by 2" on the absolute layer then shows 3. Additive stays the author's explicit tool.
- A tween is the case `current + (to − current) · rate(p)` for every property but `Rotation`, where it is the shorter arc and a relative turn composes quaternions; 2D turning uses `Angle`, which may exceed a turn.
- With this clip a scale by `k` is `current · k`: two in sequence, by 2 then by 3 from 1, end at 6. This is the scale composition the Phase 1 composite's session asked `C3` to choose: a relative end, since a multiplicative additive clip would fix only scale. A turn about a point moves the translation on an arc where a tween would cut the chord. `MoveAlongPath` and `UpdateFromAlphaFunc` are the same clip, and so is each property of a lagged group (`AD5`).
- The end value is the expression at progress 1 with the same captured values, held as a tween's is. `K1` computes end values in more than one place (evaluation, render preparation, spring baking); all take the one rule.
- `Rotate` and `.animate.rotate` therefore turn the object; Manim's `.animate.rotate` interpolates points along chords, a difference the coverage table names.
- Springs stay `K1`'s. A spring on a rotation takes the long way to a target in the opposite hemisphere (K1's limit): no Manim animation is built on a rotation spring.

### AD8. Engine: trim, dash, warp and morph (`V2`)

- **`[binding — schema; trim, dash and morph taken over from C2 with its bars, and C2 builds on them]`** Each enters as geometry ahead of flattening, so `K5`'s pinned strip output does not move.
  - **Trim.** A 2D path has a visible range `[a, b]` as two animatable properties and a mode: Manim's proportion of curves (the default theme's, for parity) or arc length (opt-in, and `C2`'s default). Fill and stroke both apply to the trimmed path, as Manim's partial paths do.
  - **Dash.** A dash pattern as Manim's `DashedVMobject` defines it (count, ratio, offset, equal lengths by arc length), and a general pattern of lengths for `C2`; the offset is animatable. Dashing follows a path whose points move.
  - **Warp.** A pointwise map of a node's geometry, as a clip of `AD7` on the geometry itself. Over the clip each control point is `map(P, p, …)`:
    - `P` is the point **captured at the clip's start** (`AD7`, before activation), in the coordinates of the node's embedding (the scene's frame, or its in-world plane): the node's geometry as it stands then (an expression path's points at that instant, an earlier warp's result) under the node's world transform then, for the runtime inputs in force;
    - `p` is the clip's linear progress;
    - every other parameter is an ordinary one: `Time`, runtime inputs and live reads are those of the shutter step being evaluated, captured reads those of the clip's start.

    The mapped points are carried back through the captured transform, so the node's authored motion during and after the clip composes with the warp, and with no such motion the result is Manim's. After the clip the node's geometry is the map at progress 1. Nothing is baked: a runtime input may drive the starting shape, the map or both, and with constant inputs the result is realized once. Overlapping warps of one node are `PROPERTY_CONFLICT`; in sequence the second starts from the first's result. Verbs are kept, and an option recomputes handles by Manim's smoothing. `V2` states what a start transform that cannot be inverted does. It is how `Homotopy`, `ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyWave` and `ApplyMatrix` (shear included) reach geometry Python never holds, a glyph's outline among it.
  - **Order on a path:** source points, then warps; the dash pattern is laid along the whole path, and the trim cuts what it leaves.
  - **Morph.** A path source naming a source node, a target node and a path arc. The morph stage runs after layout and the spring bakes. It evaluates the source's geometry and style at the morph's start (before activation, `AD7`) and the target's at its end, in the morph node's parent space; aligns them by Manim's rule (pair subpaths, subdivide curves to equal counts, null subpaths for the unmatched); and bakes the aligned arrays and both styles. The evaluator interpolates points (straight, or along the arc) and style in encoded sRGB by an animatable progress. Refused: an endpoint whose geometry is itself a morph (`MORPH_ENDPOINT`); a runtime input anywhere in what is baked, which is both endpoints' points, styles and transforms and all they read (`RUNTIME_INPUT_IN_BAKED_SINK`). The topology-aware morph that avoids self-intersection (the bar taken from `C2`) is a second alignment rule behind the same source, opt-in for mathematics and `C2`'s default.
  - **No bake reads what is not there yet.** Layout, springs and morphs run in that order, and nothing stands in for an input a stage cannot evaluate, an empty shape least of all. Morphs are baked in the order of what their endpoints reach through reads, ancestors and captures (a label that follows one morph's box and is later a morph's source), so each samples its source at its own start, before activation, with the earlier morph's geometry in place; a cycle among them is `EXPR_READ_CYCLE`. An input that reaches the output of a later stage (a spring target that reads a morph's box, an avoidance that reads spring-driven content) is the build error `BAKE_INPUT_UNAVAILABLE`, naming the chain of reads. Springs that read springs are `V1`'s to order or to refuse by that code: `K1`'s bake treats tracks as independent today.
- **Which leaf morphs into which** is decided in Python (`V5`, `V6`) for the rules that need only tree shape and keys: Manim's family alignment, author keys, TeX keys, syntax trees. `TransformMatchingShapes` pairs by shape. Manim's key is the points as they are when the transform is built, centred, scaled to unit height and rounded to three decimals, so it survives a move and an even scale and nothing else. Python pairs by the same key **of the base state**: from the points it holds for a shape; for a glyph, from the producer, which computes the key on the outline under the item's transform and the linear part of a base transform the request names (`shape_key`, the one implementation: a function of an outline and a transform), so a glyph stretched or turned in its base state has the key of what is drawn. A shape whose base points are expressions has no key and pairs only by `key_map`. Pairing therefore equals Manim's unless a clip has turned, unevenly scaled or warped a part before the transform, which Manim's key sees and this one does not; the coverage row names that difference. Pairing by evaluated points in the build is deferred until a registered scene needs it. Point alignment of each pair is the build's, where every outline is.

### AD9. Engine: glyphs are nodes (`V2`)

- **`[binding — schema and protocol; C2's text mobjects share it, K9's delegate sees it]`** A typeset node may declare a child node per typeset item (a glyph or a rule), for all of its items or none. A glyph is then an ordinary node: every property, track, animation, morph and placement applies to it, and an entity is the glyph's node with its item as `sub_element`.
- **A glyph's key binds a declaration to an item of the same request. It is not an identity across edits.** The key is the item's source byte range in the typeset node's source, with an ordinal among items that share a range, in the typesetter's order (a radical and its bar; every use of a macro's literal token; the items whose range is unknown). The builder declares the nodes from the producer's structure, and the build binds each item it typesets to the node of its key; a declaration that does not match the items is the build error `GLYPH_STRUCTURE_STALE`. Placement is always the build's.
  - **Until the build's typeset stage binds items** (`K9.b`), the build refuses a glyph left unbound, as `SCHEMA_MEMBER_UNIMPLEMENTED` naming that stage, and writes no package the evaluator would then refuse.
  - **Re-wrapping.** Mathematics never re-wraps. Text the build wraps at a solved width keeps its nodes when the wrapped items have the declared keys, wherever the lines break; a pose at which they differ (a hyphen inserted, a ligature split) is the build error `GLYPH_REFLOW`, naming the item, and the remedy is an authored width. Glyph nodes over an item set that changes during a scene are deferred.
  - **Edits.** Editing the source shifts keys: from `x+y` to `z+x+y`, the range that named `y` names `x`. What survives an edit is a selection, which is structural and resolves again on every build (`AD10`). A glyph's node id is derived under its typeset node's key, so an edit to one equation changes no node id outside it.
- **Structure is authoritative from whoever will typeset**: the daemon for the in-process engine, the builder's own TeX run for `engine="tex"` (`AD10`). Glyph nodes are declared at hand-over, after every external equation is materialized; a selection made earlier in the script is lazy and resolves then. A read that needs structure earlier asks the producer at that point, or is the cold-cache guard.
- A typeset node that declares no glyphs draws as it does today, as one path: the union of its items, filled once. With glyph nodes each item is its own paint, so overlapping items composite one over the other (visible in a fade), which is what Manim's submobjects do. The fixture vocabulary of `AD12` uses that form, so `K9.b` does not depend on this work, and the vocabulary switches to glyph nodes when `V2`'s glyph milestone is on trunk. That milestone is its own pull request and lands either before `K9.b` takes its fixture evidence or after `K9.b` lands (ledger 4441e97); `C1` says which at the slot request.
- **What must cross the daemon protocol** (for `K9`'s brief; ledger 1074036): `measure` also returns, per math or text item, its **structure**: for each typeset item its ink box, source byte range, syntax node, glyph and font ids, rule flag and shape signature (`AD8`; the request may name the linear part of a base transform, under which the signatures are computed); and the syntax tree (parent, source range, kind); in em, as the C interface has them. And `measure` accepts a layout request and returns its boxes (the control of `AD3`). No outline reaches Python.

### AD10. Mathematics text (`V6`)

- `MathTex(*strings)` is an equation node; each string argument is a part (a collection), and its glyphs are glyph nodes of the equation. An equation declares glyph nodes only when a part, a selection or a per-glyph animation uses them, which the SDK knows at hand-over; otherwise it stays one path. *Why:* a glyph node costs what any node costs. At 10⁴ glyphs on screen `V2` measured the snapshot at 25.6 ms a frame against 1.3 ms for the whole-node form, the package at 4.2 MB against 0.38 MB and `to_wire` at 240 ms against 30 ms, and Tier 0 refuses a frame of more than 65,536 visible draws. Parts are selected by argument index, by TeX substring and by syntax node, and a selection is a collection of glyph nodes (`AD2`), never a glyph index: a changed equation does not shift what a selection means. Manim's glyph-index slicing of a part (`eq[0][3:5]`) is the `MANIM_IDIOM` diagnostic naming selection by TeX.
- **Structural morphing** (`TransformMatchingTex`, deliberately better): Manim's matching where its keys match; beyond it, a tree diff on the two syntax trees with `S2`'s deterministic tie-breaks (identical subtrees largest first, then atoms by key in reading order), and author keys for many-to-one and one-to-many. Matched leaves morph; the rest fade, as in Manim.
- **`engine="tex"`** runs real TeX at build as Manim does (`latex`, `dvisvgm`), in the Python builder, into a content-addressed cache; its outlines enter the package as path resources, so the package stays closed. A width read before the cache holds the result is `UNMATERIALIZED_EXTERNAL_TEX`; the first build materializes every such equation in one batch at hand-over, and the measured width then feeds layout. A runtime input in its source is `RUNTIME_INPUT_IN_BAKED_SINK`. It is never a fallback.

### AD11. Placement and layout

- **`[binding — one arithmetic for every class]`** `next_to`, `align_to`, `move_to`, `to_edge`, `arrange`, `arrange_in_grid` and the rest keep Manim's names, parameters and arithmetic, each on the set of points Manim reduces for it (`AD4`), evaluated in Python on base values (`V3`); typeset boxes come from the producer's structure. Python lays out nothing else: flex and grid containers are solved by the build at key poses (`V8`).
- **Re-layout motion is the layout's own.** The evaluator adds a node's layout origin to its authored transform and steps it at each key pose, and the slots exist only after track resolution; a translation tween from the old slot to the new would double the move at the pose or collide with an authored shift. So the author declares, before the solve, the span in which a container's items travel to a key pose's slots: an interval of the timeline that ends at that pose. Over it each item's layout origin goes from the slot it had when the span began to the pose's slot, by the span's rate function, evaluated at every shutter step; before the span it is the earlier slot, and from the span's end the new one. A pose with no span steps, as today. Layout writes the solved endpoints into its baked output and adds no constraint to the solve. `V8` adds it (schema through the schema owner; an edit to the evaluator's layout placement; how boxes and spans are stored and found, and what a pose inside a span means, are its to settle) and shows an animated re-layout with an independent authored shift through the boundary frame.
- **Avoidance.** A label asked to avoid moving content is placed at each key pose against the swept bounds of that content over the pose's interval, from the interval evaluator and the tracks; the choice is baked. Content a spring drives is not baked when layout runs, and content a runtime input reaches is never known at build: avoiding either is refused with a diagnostic naming it.

### AD12. The fixture vocabulary: shapes for `K9.b`

`K9.b` builds only what its fixture needs. These are the shapes. Each file below has one writer at a time (ruling of the Phase 1 composite's session, 2026-12-07): `V3`'s first pull request, which is exactly these classes, is on trunk (#36, daca0e5), so `K9.b` imports them (`C1`'s call) and `V3` stays the writer.

| Class | Module | Constructor (keyword-only after `*`; every class also takes `key=`) | Lowers to |
|---|---|---|---|
| `Scene` | `timeline/scene.py` | `Scene(fps=60, *, background=BLACK, frame_height=8.0, aspect=Fraction(16, 9))`; `.add(*mobjects)`; `.timeline` | the core scene |
| `MathTex` | `tex/mathtex.py` | `MathTex(*tex_strings, font_size=48, color=WHITE, engine="typst", arg_separator=" ")` | one core `Equation`, source the strings joined, em `font_size · 72 / (96 · 72.27)` (`AD4`), fill opacity 1, stroke width 0 |
| `Text` | `text/text.py` | `Text(text, *, font_size=48, color=WHITE, font="", weight=NORMAL, slant=NORMAL)` | one core `Text`, em `font_size / 72` (`AD4`) |
| `Flex`, `Grid` | `layout/containers.py` | `Flex(*children, direction="row", wrap=False, align="start", justify="start", gap=0.0, padding=0.0)`; `Grid(*children, columns, rows=0, column_gap=0.0, row_gap=0.0)` | the core containers. `wrap=True` wraps nothing yet: a container has no main-axis size in the schema and sizes to its content. `V8` designs that size and sends the diff; until then `K9`'s build warns on a wrap that cannot take effect |
| `Axes` | `plot/axes.py` | `Axes(x_range=(-7, 7, 1), y_range=(-4, 4, 1), *, x_length=12.0, y_length=6.0, tips=True)`; `.c2p(x, y)`, `.p2c(point)`; `.plot(fn, x_range=None, *, samples=None, **style)` | a group of paths; `plot` traces `fn` to a core `ParametricCurve` in axis coordinates, and with `samples=n`, or when `fn` cannot be traced, samples it at build into a `SampledCurve` |
| `Narration` | `narration/narration.py` | `scene.narrate(asset_id, text, **spec)` returns it; `.start`, `.end`, `.cue(word_or_phrase, occurrence=1)`; it is a timeline leaf | the speech request of `C1`'s `FD3`. Bound by the lock directory, it is a fixed leaf lasting the audio's length rounded up to the frame grid, and the package's `NarrationClip`; a cue is a constraint from the leaf's start at the word's offset rounded to a whole frame, read only from `trust: cue` words. Unbound, the build stops and lists the request |
| `SpringTo` | `animation/spring.py` | `SpringTo(mobject, target, *, stiffness, damping, mass=1.0, run_time=(lo, hi))` | the core spring clip on translation |
| `ParametricSurface` | `three_d/surface.py` | `ParametricSurface(fn, *, u_range=(0, 1), v_range=(0, 1), resolution=(32, 32), color=BLUE, metalness=0.0, roughness=0.5)` | the core `Surface` |
| `InWorld` | `mobject/embed.py` | `InWorld(*children)`: a group drawn on a plane in the world, placed by its transform | a group with the planar embedding |
| a screen label | — | any 2D object not under `InWorld` is `Screen` and display-referred | the default embedding |

Colours are Manim's constants (`theme/`); a style keyword is `color`, `fill_color`, `fill_opacity`, `stroke_color`, `stroke_width`, `stroke_opacity`. The fixture's timeline is `Sequential` and `Parallel` of `FadeIn`, `Wait`, `Hold` and `SpringTo`, anchored with `.at(narration.cue(...))`; `Create` needs `V2`'s trim and is not in the fixture's set.

### Parity registration

Two sets, registered by `V10` before the first comparison of either. `A3`'s numeric rule applies to both: within one pixel at 1080p, 8/1080 units, on rate-function values through an animated coordinate and on positions and sizes of shapes placed by coordinates, at registered frames where run times are whole frames. Typeset positions and morph in-betweens are judged side by side only.

- **Owner set** (the parent draws parity scenes from the owner's videos first). Its registration file (videos, scene ordinals, frames, quantities, the selection rule's seed) is a blob in the private store; this document commits the count, the selection rule and the blob's hash, which makes the registration checkable without naming anything. The scenes are translated outside the repository, compared numerically there and rendered side by side for the owner. Nothing derived from them is committed; counts are.
- **Composed set.** Scenes `V10` composes, each a Manim script and a Palladion script of the same content at 30 fps, ordered by the usage ranking, committed with their goldens, so the gate can run them on every merge.

*(Count, rule and hash of the owner set; scenes and frames of the composed set: pending `V10`.)*

### Empirical unknowns

| Unknown | Resolved by |
|---|---|
| What a third leaf class (a read, supplied per shutter step) costs in the snapshot producer and in `K8`'s tape and kernels | `V1`, first milestone; the files and the finding go to `C1` before more is built |
| Whether evaluating a captured read at a clip's solved start stays cheap when many clips capture (one evaluation per clip, memoised), and what the first frame of a shard costs late in a chain of captured clips | `V1`, measured on a 200-glyph `Indicate` and on a chain of 200 relative clips |
| What a scene of 10⁴–10⁵ glyph nodes costs in the builder, the build and Tier 0 | Resolved by `V2` on a composed scene (L4, release): about 2.4 µs per node per snapshot and 33 µs per node in `to_wire`; at 10⁵ glyph nodes the snapshot takes 363 ms a frame and Tier 0 refuses the frame (65,536 visible draws). Recorded in the Phase 1 spec (0a6cf39) for `C2`, `C11` and `K5`; `AD10` declares glyph nodes only where used |
| Whether Manim's control points for arcs and its Pango-free shapes reproduce to 1e-9 from ported arithmetic on every platform | `V4`, goldens |
| Whether font outline segmentation leaves `Write`'s per-glyph drawing recognisably Manim's | `V10`, side by side; judged by eye by `A3`'s ruling |

## Children

### V0: Coverage table — `direct`

- **Purpose:** The classification every other child is checked against.
- **Acceptance:** done: `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`, regenerable, refusing gaps.
- **Edges:** `blocked-by: —`; `blocks: V3–V10`. **Contracts:** owns `Z1`. **Required:** required. **Status:** `landed` (0bcd121).

### V1: Engine — reads, trackers, expression paths, state-at-start clips — `spec`

- **Purpose:** What turns updaters, `always_redraw`, `.animate` and Manim's groups into things the engine evaluates: `AD6` and `AD7`.
- **Acceptance:**
  - The schema additions, as the schema owner lands them, with the round-trip and hash-sensitivity tests passing on every new field.
  - **Reads.** A tracker tweened on a timeline drives, through reads, a second node's translation and an expression path's points, whose cubic verbs reach the snapshot; the package replays with no Python. A read cycle is `EXPR_READ_CYCLE` naming both nodes. A read of a property that a slider-driven tween writes carries both taints, and reaching a baked sink through it is refused. World-transform and box reads include an ancestor's layout origin.
  - **Keys.** In a scene using all of the above: a reader and its writer shifted together by whole frames keep every frame key; a reader shifted while its writer stays put changes the keys of the frames whose values changed.
  - **Clips.** Two relative clips in sequence, scale by 2 then by 3 from 1, end at 6; the same two overlapping are `PROPERTY_CONFLICT`, and tied are `AMBIGUOUS_PREDECESSOR`. A turn about a point keeps its distance from the point at every frame within 1e-12. A group whose members were moved by earlier tweens scales about the centre it has at the clip's start: the build accepts a capture of boxes that the scale's own clips move from that instant, and two steps at one instant that capture one another are `EXPR_READ_CYCLE`. A shard that starts inside a clip late in a chain of captured clips renders the frames, with the keys, of a render from frame 0. End values agree between evaluation, render preparation and a spring that starts from one.
  - **Bakes.** A spring whose inputs reach another spring's output is baked after it, or refused by `BAKE_INPUT_UNAVAILABLE` naming the chain.
  - **Kernels.** Both expression evaluators agree with the CPU on a kernel whose expression contains a read, on both backends (`FD15`'s row).
  - Join, cap and miter limit reach the snapshot from an SDK property.
  - **The static path (`K1.e`, carried here for `C1`, ledger c215528).** `V2` measured about 2.4 µs per node per shutter step whether or not a node moves. Reads turn the evaluator's loop into ordered steps, so the static path is built on them, by `V1`: a step whose inputs are all constant keeps its evaluated value, and each shutter step runs only inheritance for it. `C1`'s terms: a pull request of its own after the reads milestone; a profile of where the time goes on the 10⁴-glyph scene sent to `C1` before the design is fixed; the same bytes at 1 and 8 shutter steps on every supported scene and a generated set (static steps under moving ancestors, a step reading a moving node, constant expressions, runtime inputs with two input sets); staticness from the package only, by the analysis that gives reads their binding times; before and after on the L4 under the measurement lock on `W-math`, `W-illus` and `V2`'s tilings, the remainder split into inheritance, snapshot serialization and keys. It stops short of reuse across time for a node that moves at some time, an incremental snapshot, and any change to the frame key; the remainder goes to `C11` with the profile.
- **Edges:** `blocked-by: —`; `blocks: V2 (the morph and warp milestone), V3 (emission), V5, V7, V8`. **Contracts:** owns `Z2`. **Design inheritance:** `AD6`, `AD7`; root `I2`, `I3`; `C1` `FD4`, `FD6`, `FD11`. **Required:** required. **Status:** `dispatched` (from 966033d; execution file `docs/doperpowers/plans/2026-12-05-p1-c3-v1-engine-values.md`).

### V2: Engine — trim, dash, warp, morph, glyph nodes — `spec`

- **Purpose:** The path operations `Create`, `DashedLine`, `Homotopy`, `Transform` and `Write` stand on: `AD8` and `AD9`. Takes over `C2`'s bars for trim, dashing and morphs.
- **Acceptance:**
  - **Trim and dash** (start now). Arc-length trim and dashing match analytic fixtures (a circle, a straight polyline, a cubic of known length) within the flattening bound; trim by proportion of curves matches Manim's partial-path goldens.
  - **Glyph nodes** (start now; its own pull request, slotted by `C1` around `K9.b`). A typeset node with glyph children renders pixel-equal to the same node without them away from overlapping items (CPU mirror, both forms). On the equation fixture alpha is exact and colour within 1e-4 of a code, and that stays asserted, so a regression there cannot hide inside the allowance for text. On wrapped text the forms may differ by at most one of 64 coverage samples per pixel, on at most 0.5% of inked pixels: a glyph's placement composed into its node's transform rounds differently from a placement applied to points at build, and exactness would cost `AD9`'s glyph frame and the sharing of outline resources. Where items overlap (a radical and its bar where they join) each item is composited, as Manim draws each submobject, and the forms differ within a tile of the overlap; the whole-node form fills the union once, and the witness differs there by up to 54 codes. Each glyph carries `sub_element`; a declaration that does not match the items the build typesets is `GLYPH_STRUCTURE_STALE`; a wrapped text re-typeset at a narrower solved width keeps each glyph's node where the item keys are unchanged and is `GLYPH_REFLOW` where the wrap changes them; an edit to one equation's source changes no node id outside it. The canonical form of the shape signature (which points, the rounding, the bytes hashed) is published for `K9`'s `measure`. Builder, build and Tier-0 cost on a `W-math`-sized scene is reported.
  - **Warp and morph** (after `V1`'s reads and expression path). A warp applied to a glyph's outline equals Manim's `Homotopy` goldens on the same points. With a cubic whose points read a tracker that keeps moving and a runtime input, warped by a map whose amplitude reads a second tracker: the warp starts from the shape at the clip's start for the runtime input in force, does not follow the first tracker after it, and follows the second at every shutter step; a node shifted during a warp carries the warped shape with it. Aligned morph arrays equal Manim's `align_points` goldens for the registered shape pairs; on the fixture set of shapes of different topology the opt-in rule shows no self-intersection at any sampled progress. A morph whose source is a spring-driven node under a laid-out parent takes the source's geometry at its solved start; a morph whose source follows an earlier morph's box bakes that source as it stands at its own start, before activation. A cycle among morphs, a spring target that reads a morph's box, an endpoint that is a morph, and a runtime input in anything baked, are each refused by their code.
- **Edges:** `blocked-by: —` for trim, dash and glyph nodes; `blocked-by: V1` for warp and morph; `blocks: V5, V6`; external: `C2` builds on it. **Contracts:** owns `Z3`. **Design inheritance:** `AD4`, `AD8`, `AD9`; `C1` `FD3`, `FD9`, `FD13`. **Required:** required. **Status:** `dispatched` (from 966033d; execution file `docs/doperpowers/plans/2026-12-05-p1-c3-v2-engine-paths.md`).

### V3: SDK kernel — `spec`

- **Purpose:** The classes and rules every vocabulary module is written in: `AD1`–`AD5`, `AD11`'s arithmetic, `AD12`.
- **Acceptance**, in the order it lands:
  - **The fixture vocabulary of `AD12`**, as its first small pull request, on what schema version 5 expresses.
  - **The contract** (`Z4`): nodes, collections and owners; values; the path API with base edits as Manim's; Manim's constants and default theme; `.animate` and trackers as far as the landed schema expresses them. All 47 rate functions equal Manim's goldens at 1,001 points within 1e-12, traced and as plain functions. Placement: each method of the table's `place` and `read` families equals Manim's goldens on a registered set of shape pairs and parameters within 1e-9, the bowed cubic of `AD4` among them.
  - **The timeline** compiles to packages `pld-ir build` accepts: fixed and elastic lengths, `.at` and `.until`, the implicit hold; Manim's group arithmetic, with member progress equal to Manim's goldens at every frame of whole-frame lagged groups whose members animate different objects; two lagged members on one property of one object following `AD5`'s rule; a `Succession` compiling to its members' intervals, the second of two relative changes of one object starting from what the first left; presence steps and paint slots, a morph's target taking its source's slot.
  - **Guards and idioms:** the guard mechanism with the cases and controls `AD3` assigns here; `BASE_EDIT_AFTER_TIMELINE`; the idiom table generated from the coverage table, each row raising.
- **Edges:** `blocked-by: V0`; emission of `AD6`–`AD9` features follows the schema landing; `blocks: V4–V10`. **Contracts:** owns `Z4`, `Z5`. **Design inheritance:** `AD1`–`AD5`, `AD11`, `AD12`; root `I1`; PR #18's timing statement. **Required:** required. **Status:** `dispatched` (from d70cd6f; execution file `docs/doperpowers/plans/2026-12-05-p1-c3-v3-sdk-kernel.md`).

### V4: Geometry vocabulary — `direct`

- **Purpose:** Every `same` shape of the table built by `C3`: arcs, lines, polygons, tips, shape matchers, braces, labelled shapes, frame rectangles.
- **Acceptance:** control points, curve counts and style defaults equal Manim's goldens over a registered sweep of constructor parameters, within 1e-9; each class also builds from expression parameters into an expression path, for every parameter that does not decide the construction's structure (a count, a choice of branch), and such a parameter given as an expression raises the guard of `AD3`; the shape matchers and `Brace` follow a target read live; the coverage test of item 1 passes for its rows. `BraceLabel` and `BraceText` are `V6`'s.
- **Edges:** `blocked-by: V3` for constant geometry; `blocked-by: V1, V2, V3 (timeline)` for expression parameters, shapes that follow a target and `DashedLine`; `blocks: V7, V10`. **Contracts:** consumes `Z4`. **Design inheritance:** `AD4`. **Required:** required. **Status:** `not-dispatched (blocked-by V3)`.

### V5: Animation vocabulary — `spec`

- **Purpose:** Every animation of the table: creation, fading, growing, indication, movement, rotation, numbers, speed, composition, and the transform family with Manim's family alignment (`AD8`).
- **Acceptance:** for each `same` animation, the animated object's control points and style at every frame of a whole-frame run equal Manim's goldens (its own `interpolate` at that progress) within 1e-9 for shapes, in evaluation of the built package; run time, rate function and lag ratio equal what Manim's constructor computes for the same subject (a short and a long `Write` among the cases), not the signature's defaults; the pointwise animations go through `V2`'s warp; `TransformMatchingShapes` pairs as Manim does on registered pairs of shapes and equations that no clip has turned or warped; each `general` animation raises its row's diagnostic. A combination the engine's transform cannot hold raises a diagnostic naming the warp or morph form.
- **Edges:** `blocked-by: V1, V2, V3`; `blocks: V6, V10`. **Contracts:** consumes `Z2`–`Z5`. **Design inheritance:** `AD5`, `AD7`, `AD8`. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V2, V3)`.

### V6: Mathematics text — `spec`

- **Purpose:** `MathTex`, `Tex` and what is built from them: parts and selection, term highlight, structural morphing, numbers that follow a value, matrices and tables, brace labels, titles and lists, `engine="tex"` (`AD10`).
- **Acceptance:** the parent's Mathematics bullet for `MathTex`: structural morphing on `S2`'s cases (repeated terms, reordering, `x + x → 2x`, `a(b + c) → ab + ac`), deterministic under shuffles; term highlight and braces; a selection by TeX, made before hand-over, selecting the same term's glyphs after the TeX before it is edited; the cold-cache read raising, a `Write` of a cold external equation building once it is materialized, and the measured width feeding a container; a `DecimalNumber` following a tracker with nothing typeset at render.
- **Edges:** `blocked-by: V2 (glyphs), V3, V5`; external: structure over the daemon protocol (`K9`); until then a provider over the typesetting library's own tool. `blocks: V10`. **Contracts:** consumes `Z3`, `Z4`. **Design inheritance:** `AD9`, `AD10`; `S2` section 5. **Required:** required. **Status:** `not-dispatched (blocked-by V2, V3, V5)`.

### V7: Coordinate systems, plots and fields — `spec`

- **Purpose:** `NumberLine`, `Axes`, the planes, function graphs, areas and `RiemannRectangles`, `ImplicitFunction`, vector fields and stream lines, `TracedPath`, the 2D camera with strokes that scale under zoom as Manim's do (`AD4`), `LinearTransformation` (`MatrixTransform`), and the coordinate logic of `ThreeDAxes` and `ParametricSurface`.
- **Acceptance:** the parent's bullet: `NumberPlane` stable at 1,000× zoom (lines generated for the view in float64; a new path source in `cpp/eval`, named in the ledger first); traced and build-time-sampled curves; `tan x`, `1/x` and `floor x` break, with an inline path clipped near a pole (K1's residue); `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`. Axis furniture and tick positions equal Manim's goldens.
- **Edges:** `blocked-by: V1, V3, V4`; `blocks: V9, V10`; external: `C5` draws the 3D entries. **Design inheritance:** `AD4`, `AD6`; `C1` `FD11`. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V3, V4)`.

### V8: Layout and graph layout — `spec`

- **Purpose:** Containers, avoidance, continuous anchoring, and layouts for graphs (`AD11`).
- **Acceptance:** the parent's Layout bullet: flex and grid containers with animated re-layout as `AD11` defines it: the items at their earlier slots before the declared span, between slots inside it and at the pose's slots from its end, shown with an independent authored shift through the boundary frame; key-pose avoidance valid over the swept interval on a fixture where a label would otherwise be crossed, and refused against spring-driven content; `always` anchoring to a tweened node inside a laid-out parent; the container guard and its control (`AD3`); Manim's graph layouts by name and a layered layout with routed edges that cross no node.
- **Edges:** `blocked-by: V1, V3`; external: the build's layout stage (`K9`); `blocks: V9`. **Design inheritance:** `AD2`, `AD11`; `S2` section 8. **Required:** required. **Status:** `not-dispatched (blocked-by V1, V3)`.

### V9: Charts and graphs — `direct`

- **Purpose:** `BarChart`, line, scatter and pie charts, `SampleSpace`, `Graph`, `DiGraph` and flowcharts.
- **Acceptance:** the parent's Charts bullet: each chart animates a change of data; ticks are chosen automatically; labels do not collide on the registered data sets (checked on evaluated boxes).
- **Edges:** `blocked-by: V5, V7, V8`; `blocks: V10`. **Required:** required. **Status:** `not-dispatched (blocked-by V5, V7, V8)`.

### V10: Parity, translation and examples — `spec`

- **Purpose:** The evidence for parent-level items 1–3 and 5, and the scenes that join `examples/`.
- **Acceptance:** the parity registration above filled in before any comparison; both sets passing `A3`'s numeric rule after `K9`; the owner set rendered side by side and shown; item 2: the twelve registered videos translated and built first, then all 337, as a fan-out whose plan (model, effort, number of agents, expected cost) goes to the Phase 1 composite's session before it runs; the whole guard matrix in the production SDK (`A5`); mathematics scenes on the supported list; the generated coverage test of item 1. A reviewer of the translations reads for structure, which the owner scan cannot see.
- **Edges:** `blocked-by: V4–V9`; external: `K9` on trunk for anything rendered; closes after the entries routed to `C2`, `C4`, `C5` land. `blocks: —`. **Required:** required. **Status:** `not-dispatched (blocked-by V4–V9, external K9)`.

## Cross-Child Contracts

- **`Z1` — the coverage table.** Owner `V0`. It is the list every child's rows are checked against; a child that finds a row wrong brings it to this document's writer, who changes the classification file.
- **`Z2` † — reads, trackers, expression paths, state-at-start clips, stroke fields** (`AD6`, `AD7`). Owner `V1`, schema through the schema owner. Consumers `V2`–`V9`, `K8` (a third leaf class), `C2`, `C5`.
- **`Z3` † — trim, dash, warp, morph, glyph nodes, and structure over the protocol** (`AD8`, `AD9`). Owner `V2`. Consumers `V5`, `V6`, `C2`, `K9` (protocol, delegate).
- **`Z6` † — layout motion** (`AD11`). Owner `V8`, schema through the schema owner. Consumer `K9` (the build's layout stage).
- **`Z4` — the kernel's classes and rules** (`AD2`–`AD5`, `AD11`). Owner `V3`, at its contract milestone. Binds `V4`–`V10`.
- **`Z5` — goldens.** Owner `V3` for the generator and format (`tests/parity/`): a golden names the Manim version, the script that made it and its inputs, and is generated offline. Each child adds its own.

## Ordering & Dependency Map

```
V0 (landed) ─► V1 engine: values ─┐
              V2 engine: paths ───┼─► V4 geometry ──┐
              V3 SDK kernel ──────┘   V5 animations ─┼─► V6 math text ─┐
                                      V7 plots ──────┤                 ├─► V10 parity (after K9)
                                      V8 layout ─────┴─► V9 charts ────┘
```

`V1`, `V2` and `V3` start together: the schema diff of `AD6`–`AD9`, one diff written by `V1`, goes to the schema owner first, and `V3` builds everything schema version 5 already expresses while it lands. `V1` is the one editor, among `C3`'s children, of the evaluator's shared files (`C1`'s `FD2`), and its first milestone puts in the calls `V2`'s members need; `V2` writes its own new files. Within `V2`, trim, dash and the shape key start at once, glyph nodes follow `V1`'s first milestone, and warp and morph follow `V1`. `V4`, `V7` and `V8` start on `V3`'s contract milestone. Code landings follow `C1`'s one order, a slot asked through the Phase 1 composite's session.

## Verification

- This composite: one buildability review by `doperpowers:adversarial-reviewer`.
- Each code branch: `doperpowers:review-code` at `high` over its base to its head, limited to its paths; the owner scan on every head pushed.
- Recomposition: the lineage check, then the six parent-level items; an integration review at `high` over `Z2`–`Z4`.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Per-glyph nodes change what `K9`'s delegate and cache see | the whole-node form stays; the glyph milestone is its own landing, slotted by `C1` |
| Collections make a group animation many clips (one per member and property) | measured by `V1` on a 200-glyph `Indicate`; an owner is the unit where the engine needs one |
| A design claim about the engine or about Manim is stated from memory | the buildability review found seven; each child checks the clause it builds on against the code and the pinned source before building, and brings a mismatch here |
| A harvest of the owner's scripts leaks an identifier | only names the public release defines are written, everything else is counted unnamed (ledger rule); the scan does not yet see identifiers |
| Goldens encode a Manim bug as the target | a `better` row is the only place a difference is allowed, and each is named in the table |
| Dynamic plots are slow in long scenes (6.2 ms a frame) | reported to `C11` with `V7`'s scenes; static leaves are realized once |
| Edits to `K1`, `K5`, `K8` files collide with `C1` | named per child, told with each slot request; new behaviour in new files |

## Deferred / Out of Scope

- **Routed, not built here:** text, SVG, image, point-cloud, boolean and 2D inset-view entries (`C2`); 3D mobjects and the 3D camera (`C5`); a scene through a second camera (`C4`).
- **Deferred, each until a registered scene needs it:** pairing by evaluated points in the build for `TransformMatchingShapes` (`AD8`); glyph nodes over an item set that changes during a scene (`AD9`).
- **Out of scope:** emulation of `.points` mutation, updaters or `play` (root `I1`); a mechanical checker beyond the guards of `AD3`; lint (`C8`).

## Tracking Map

> **Approved baseline commit:** `289eae0`: the split, agreed by the Phase 1 composite's session on 2026-12-07 (the owner gates nothing here), revised once since by the second review of `AD5`–`AD9` and `AD11`. A child's Base SHA is the trunk commit its execution file landed at.

| Child | Grain | Base SHA | Artifact | Status | Notes |
|---|---|---|---|---|---|
| `V0` | `direct` | pre-cut | `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md` | landed (0bcd121) | — |
| `V1` | `spec` | 966033d | `docs/doperpowers/plans/2026-12-05-p1-c3-v1-engine-values.md` | dispatched | schema diff approved by the schema owner (ledger efee156) and by `C1` with five conditions on the head; #40 (the schema members) takes the version after the clip's; #43 (reads, trackers, ordered steps; 15de7d0) read by `C1`, lands after #40 and #42; captures and `ProgressClip` in progress; `K1.e` follows `C1`'s `K1.f` |
| `V2` | `spec` | 966033d | `docs/doperpowers/plans/2026-12-05-p1-c3-v2-engine-paths.md` | dispatched | #39 (trim, dash, the shape key, spline) on trunk at 3847863; #42 (glyph nodes, 443b766) review-clean, lands after #40; path operations wait for #43; the morph's curve half in progress, its fixture set registered in `V2`'s report before the first run |
| `V3` | `spec` | d70cd6f | `docs/doperpowers/plans/2026-12-05-p1-c3-v3-sdk-kernel.md` | dispatched | #36 (the `AD12` classes, 8085744) on trunk at daca0e5; the narration compile next in `C1`'s order now that `K9`'s clip is on trunk (3847863); the contract milestone in review |
| `V4` | `direct` | — | brief held by the design session | not-dispatched | starts on `V3`'s contract milestone; a second milestone (expression parameters, shapes that follow a target, `DashedLine`) after #43, `V2`'s path operations and `V3`'s timeline |
| `V5` | `spec` | — | — | not-dispatched | — |
| `V6` | `spec` | — | — | not-dispatched | — |
| `V7` | `spec` | set at dispatch | `docs/doperpowers/plans/2026-12-05-p1-c3-v7-plots.md` | not-dispatched | execution file written ahead; starts on `V4`'s first milestone |
| `V8` | `spec` | set at dispatch | `docs/doperpowers/plans/2026-12-05-p1-c3-v8-layout.md` | not-dispatched | execution file written ahead, so `K9` can read what its layout stage will be asked for (a container's size, spans, items joining and leaving the flow); starts on `V3`'s contract milestone, its engine milestones after #43 |
| `V9` | `direct` | — | — | not-dispatched | — |
| `V10` | `spec` | — | — | not-dispatched | — |

## Outcomes & Retrospective

Pending — written after Recomposition verifies Parent-Level Acceptance.
