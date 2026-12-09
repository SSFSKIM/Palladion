# C3.V3 — SDK kernel: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, child `V3`. That section, with `AD1`–`AD5`, `AD11` and `AD12` there, is the design and the acceptance; this file is their execution and is kept current by `V3`'s executor. The composite has one writer, the `C3` design session. `V3` owns contracts `Z4` and `Z5`; a clause that does not fit the code or the pinned Manim source is a finding to bring to that session, not a seam to build around.

## Purpose

When `V3` is on trunk, every other child of `C3` writes its classes in one set of rules that already works end to end as far as the wire: a handle is a node, a group is a collection, a value is a number or an expression, a shape is Manim's control points, an animation is a value on a timeline tree, and a Manim idiom fails at its own line with the form to write. An agent can already write a scene with shapes it builds from points, equations and text as whole nodes, containers, axes with plots, narration cues and the timeline's groups, and `pld-ir build` accepts what the scene emits.

## Progress

- [x] (2026-12-07) M1 — the fixture vocabulary of `AD12` (its own small pull request): review-clean at 8085744 on `c3/v3-sdk-kernel` after three rounds at `high`, waiting for its landing slot. Handles are has-a (`AD2` as revised); two item-relative-pin timing cases shipped as known (M3, below).
- [x] (2026-12-07) M2 — the contract `Z4`: handles, values, paths, theme, rate functions, placement; the golden format `Z5`. Review-clean at b5d60df after six rounds of task review (`doperpowers:task-reviewer`, sol at xhigh), then merged with trunk and with the narration compile (#45). `Z4` as built is under M2 below.
- [x] (2026-12-07) The narration compile (`AD5`) on `K9`'s clip: #45, head 3b41183, review-clean.
- [x] (2026-12-08) M3 — the timeline: the compile of `AD5`, `.animate`, trackers, live reads, presence and paint order, updater suspension through `V1`'s `Clip.release`, and `V8`'s layout seam. It stands on `V1`'s `release` and captures and on #60. Review history:
  - six rounds of task review (sol at xhigh), plus a review of the merge with #60's branch;
  - `doperpowers:review-code` at `high` (`reviewer-high`, astra at high) over `V3`'s paths for 448bf62e..8cd651a5, with two fix waves and a final verification. The last two regressions were checked by their repros.
  - What differs from pinned Manim is in the pull request: nine named differences, and refusals each with its rewrite. One finding is shipped: a custom traceable `Succession` rate can dip between the 1,025 samples of the decreasing-rate check.
- [ ] M4 — guards, the idiom table, the export list; whole-branch review at `high`.
  - [x] (2026-12-08) Its timeline-free part, a pull request of its own from `c3/v3-m4`: review-clean at b9be91f after six rounds of task review (sol at xhigh), with a `reviewer-medium` pass (sol at xhigh) on its final delta; it landed in the seventh landing at c75dcf45. It includes the guard mechanism (`mobject/guards.py`), `c3.toml`, `compat/`'s generated idiom table and coverage gate, the export list by subpackage, the speech case, the branch forms with `mob.visible`, VDict and CurvesAsSubmobjects, and the `Z4` corrections below. Left for the timeline pull request: the idiom rows that need M3 (`mob.animate.become` and the like, `get_value()` used as a number), and the scalar-`Expr` reach of guard cases, which waits on C1's `add_escape_case` hook (`c3/v1-expr-escape`), with strict xfails in place.

## Plan of Work

### M1 — the fixture vocabulary (`AD12`)

- **Goal and observable result:** the classes of `AD12`'s table exist at its paths with its constructors, and a scene written with them (an equation, a text, a flex row in a grid, axes with a traced plot and a sampled plot, a parametric surface, an in-world group, a narration with two cues, a timeline of `Sequential` and `Parallel` over `FadeIn`, `Wait`, `Hold` and `SpringTo` anchored with `.at`) emits a wire `pld-ir build` accepts as far as trunk's build goes without typesetting and layout (those stages are `K9`'s), with the timing solved as `AD5` says: the pinned child preceded by a hold, fixed content at its length.
- **Interfaces it exposes:** `AD12`'s table, exactly. It is what `K9.b` imports if this lands first, so nothing outside the table is promised yet.
- **Scope boundary:** schema version 5 only: no glyph nodes, no trim, no trackers. The classes are thin and are rebuilt on M2's base classes without changing their constructors. `Narration` reads the lock directory through `palladion_materializer.formats` and places its cues as constants from a narration that starts at a stated constant time; a narration at a solved time waits for the package field `K9` adds.
- **Binding for this milestone:** it is one small pull request, review-clean as early as possible; report it for its slot at once. One writer per file: if told that `K9.b` has started first, stop work on these files and adopt `K9.b`'s when it lands.

### M2 — the contract (`Z4`, `Z5`)

- **Goal and observable result:** the base classes of `mobject/` (a node handle; a collection; an owner), values and points (`AD3`), the path API with base edits that transform control points as Manim does (`AD2`, `AD4`), `theme/` with Manim's constants by value and the default theme, `rate/` with all 47 rate functions, and Manim's placement and read methods (the coverage table's `place`, `read`, `style`, `group`, `copy` and `path` families). Goldens: rate functions at 1,001 points within 1e-12, traced and plain; placement and reads on a registered set of shape pairs within 1e-9, a bowed cubic whose handles lie outside its anchors among them.
- **Interfaces it exposes:** `Z4` for `V4`–`V10`: how a class declares its points, its style defaults and its generated children's keys; how a collection distributes an operation; the two point sets Manim reduces. `Z5`: the golden format and one generator the other children copy (`tests/parity/`).
- **Scope boundary:** no shape classes beyond what the goldens need to stand on (a path from points, and the few `V4` shapes the placement goldens use, which `V4` then owns); no animation classes.
- **Settled before M2 (binding for `Z4`; reasons in `AD2`):**
  - *Handles.* A handle holds its core node as `handle.node`, made when the handle is constructed (`palladion/mobject/handle.py`, `Mobject`; `Mobject(node)` wraps a core node). Manim's names live on the handle, the core's on the node. A collection (`Group`, `VGroup`) has no node; `scene.add`, the timeline and every vocabulary class expand a collection to its members' nodes. An owner (container, in-world plane, typeset node with glyphs later) exposes the owner node as `.node`. M1's classes are rebuilt on M2's base classes with their constructors unchanged.
  - *A path's base state* is Manim's control points as a constant n×3 array plus a translation that may be an `Expr` (the node's `translation`): an affine base edit with a constant linear part transforms the points and maps the translation; a linear part that is an expression on a path is refused with a message naming the expression-path form (`AD6`, `V1`) until that lands. Reads reduce points plus translation, so they are numbers for constants and expressions otherwise (`AD3`).
  - *A typeset handle* (`MathTex`, `Text`) measures its ink box through a provider interface the handle asks at first need (a read, a placement, or the hand-over, since Manim centres it at construction); its base affine is composed into the node's translation, rotation and scale. The default provider is the daemon's `measure` once `K9` wires the client; until then, and in unit tests, a provider of recorded boxes stands in, and asking with none raises naming what to set.
- **Goldens to add:** placement and reads (`place`, `read` families) on a registered set of shapes and parameters within 1e-9, the bowed cubic among them; the em mappings of `MathTex` and `Text` (`AD4`).
- **`Z4` as built (b5d60df):**
  - *Bases.* A handle class subclasses one of four. `VMobject`: it makes its core `Path` node, takes its style defaults and `key=` through `super().__init__` (a value not given is the current theme's), and builds its points in `generate_points()` or after `super().__init__` with the path methods. Internally it uses `_set_points`, `_append_points` and `_clear_points`, because Manim's public names are `MANIM_IDIOM` rows in M4. `Mobject(node)` wraps a core node whose geometry is the build's. `Typeset` is a node whose ink box comes from the measure provider. `Owner(node, *members)` is a core group whose members' nodes become its children; `RIGID=False` gives a grouping owner whose edits pass to its members. A handle a class generates is keyed `child_key(role)`.
  - *Family.* `submobjects` changes only through the family methods, which all go through one membership path (`membership.py`). The family is live, as in Manim: membership is settled whole from the handles at every change and at hand-over, before any hook reads parentage. A node reached through several owners belongs to its innermost owner, and owner geometry reads follow that same rule.
  - *Placement and reads* (`placement.py`) run on four primitives that a subclass overrides only for geometry of a new kind: `_point_groups(anchors)`, `_shift_own`, `_affine_own(func, L, about)` and `_geometry_children`. Class flags choose Manim's point sets: anchors for `VMobject`, `VGroup` and typeset, every point for `Group` and `Mobject`. Reads observe the node's current transform; an edit folds it into the points.
  - *Measurement.* `set_measure_provider(p)` takes an object with one method per question. `p.ink_box(TypesetRequest)` is the only one so far. `RecordedBoxes` serves tests.
  - *Not yet available* (refused, worded as not yet): `SpringTo` on a collection or on a handle whose members have nodes of their own (`V5` gives it one shared displacement); a control-point edit reaching glyph outlines (the engine's warp, `AD8`).
  - *Frame.* The theme holds the frame. A `Scene` frame argument that differs from the current theme's raises, naming how to set the theme's frame.
- **`Z4` corrections (M4's timeline-free part, b9be91f):**
  - *Scene coordinates.* Every read and edit through a handle is in scene coordinates, as Manim's points are. A member's point groups are mapped up its ancestor chain through `Owner._member_groups(member, groups)`: identity for a grouping owner, the node's affine for a rigid one. Edits map their vectors through `Owner._member_linear(member)` and their about-points through the inverse. Curve functions, lengths and proportions read the scene curve. A copy that leaves an owner keeps its scene place.
  - *Pre-read hook.* `Owner._member_read(member)` runs up the chain before any member's own geometry is evaluated, and an owner's extent reads members through `Owner._read_member`. A shift never calls it. Layout containers (`V8`) override it and `_member_groups` for `UNFINISHED_LAYOUT_READ` and their slots.
  - *Container items.* A base shift of an item of a layout container writes the node's translation, which offsets the item from its slot. A linear edit folds into the points, so it changes the room the item takes. A shift made before the item joins stays in its shape.
  - *Indexing* follows Manim's `split()`, and an owner leaves itself out of it, so `owner[0]` is its first member.
  - *Guards.* `guards.register(Case)` is the one entry point, and registered cases take precedence over `K1`'s two. A reactive index raises the guard, through a `Static` ndarray view on the arrays the SDK returns. Once C1's hook lands, `register` forwards to `palladion.expr.add_escape_case`.
  - *Idioms* are diagnosed after normal attribute lookup fails, so probes such as `hasattr` stay quiet. A Manim hook (`construct` on an empty scene, `interpolate_mobject` and the like) is diagnosed where the class is used. The star name `Animation` is the idiom's; the vocabulary's classes subclass the internal base.

### M3 — the timeline (`AD5`)

- **Goal and observable result:** the compile from a timeline tree to intervals, constraints, clips, visibility steps and paint slots, on `V1`'s schema once it is on trunk: fixed and elastic lengths, `.at`, `.until`, the implicit hold; Manim's groups as one interval with activation, capture and hand-off, checked against goldens of member progress at every frame of whole-frame groups and, for two members of a `Succession` on one property of one node, of the object's state; `.animate` as state-at-start clips; trackers; `mob.live` and `always`; presence and paint slots, a morph's target taking its source's slot.
- **Interfaces it consumes:** `Z2` (`V1`): the read leaf, the tracker property, the state-at-start clip, through the core classes `V1` adds to the emitter.
- **Scope boundary:** the animation base class and the composition classes only; every other animation is `V5`'s.
- **Carried from M1's review:** (a) an item-relative pin (`.at(x.start)`) whose item is itself pinned at a time leaves elastic content before it unstretched, where `.at(<that time>)` stretches it; (b) a follower `.at(spring.end)` in a Parallel that outlasts the source branch shortens an elastic source, because the solve trades the Parallel's hold against the hold before a cue pin. M1 lowers a cue/time pin's implicit hold as an empty group and an item-relative pin's as a free wait; M3 finds a lowering without these trades, or brings the solver question to the design session.
- **Presence is per node** (`AD5` as revised at 2ceb816): adding or introducing an owner introduces its members; introducing one item of an owner not on screen brings the owner on as a frame only. M1 refuses an item whose container is not on screen and a node two parallel branches could each introduce first; M3 replaces both refusals with presence in solved time.
- **As built (2026-12-08):**
  - The timing cases (a)–(c) went to the design session as the solver question. `C1`'s K1.i, a three-rank objective, answers it. When K1.i lands, the M1 lowerings for (a) and (c) and case (b)'s strict xfail come out.
  - Both of M1's presence refusals are replaced by presence in solved time.
  - The follow-ups ruled for after this milestone are `frame_clock="manim"` (F1–F4), the marks (`Section`, `Caption`, `Sound`; rows pending as "V3-marks"), `rate/`'s sampled fallback on K1.h, and lifting the turned-box refusal once `V1`'s support read lands.
- **Narration clips:** built as #45 (see Progress). Its shipped finding, (c) a cue pin beside an elastically placed narration, joins (a) and (b) above; all three are on issue #2.
- **Onto `V1`'s core accessors** (#43: `scene.compiling(also=nodes)`, `site=(file, line)` on the timing and clip calls, `node.base(name)`): once they are on trunk, the compile's journal gives way to `compiling(also=<nodes the timeline introduces>)`, and the provenance and base reads use the accessors. A c3-sdk test then fails on underscore-attribute access of core objects from outside `core/`.

### M4 — guards, idioms, exports

- **Goal and observable result:** the guard mechanism with the cases and controls `AD3` assigns to `V3`; `BASE_EDIT_AFTER_TIMELINE`; `compat/`'s table generated from the coverage classification files, each row raising `MANIM_IDIOM` with its form to write; `cpp/ir/diagnostics/c3.toml` with the codes of `AD3`; `vocabulary.py`; the generated coverage test of parent-level item 1, running for the rows that exist and listing the rest as pending by child.

## Notes and pitfalls (advisory, provisional)

- **The core is `C1`'s.** `python/palladion/core/`, `ir/` and `expr/` are not yours to edit. Handles hold their node; the core's tween method is `Node.tween`. The compile moves onto `V1`'s accessors when they land (M3). Ask through the design session for anything else the core must change.
- **Whole nodes for equations and text** until `V2`'s glyph milestone: `MathTex` and `Text` emit one core node. Structure (parts, selections) is `V6`'s, on `V2`.
- **Placement is a port, not a design.** Port Manim's methods with their arithmetic and read which points each reduces from the pinned source (`get_critical_point` goes through the anchors of the family; `length_over_dim` through every point). Do not write one bounding box and reuse it.
- **Typeset sizes before `K9`:** an equation's box comes from a provider interface. Until the daemon's `measure` is on trunk (`K3.c`), tests use a provider over the typesetting library's own tool (`pld-typeset-corpus items`, math only) or recorded boxes; do not start a daemon in unit tests that can do without one.
- **Timing** is stated for you in pull request #18, "Timing: stated behaviour for consumers". A group ends at its named child; elastic content stretches before a group holds; an unanchored chain of fractional beats drifts by up to half a frame a beat. Verify what the compile emits by building it and reading the solved intervals, not by reading the emitter.
- **Golden generators run offline** under the pinned venv and are committed with their output; a test never imports Manim.
- **Owner material.** This child has no reason to read the owner's videos. Scenes in tests are composed here.

## Acceptance & Verification

`V3`'s section of the composite, with jobs in `ci/jobs.d/c3.toml` (the Python suite on `mac` and `linux` in `premerge`). Each milestone is reviewed before the next builds on it and lands as a pull request through `tools/land`, its slot asked by the design session. The branch ends with `doperpowers:review-code` at `high` over `V3`'s base to its head, limited to `V3`'s paths.

## Outcomes & Retrospective

Pending.
