# C3.V2 — Engine paths and glyphs: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, child `V2`. That section, with `AD4`, `AD8` and `AD9` there, is the design and the acceptance; this file is their execution and is kept current by `V2`'s executor. The composite has one writer, the `C3` design session. `V2` owns contract `Z3`. A clause that does not fit the code or the pinned Manim source is a finding to bring to that session, not a seam to build around.

## Purpose

When `V2` is on trunk, the path operations Manim's animations stand on exist in the engine, ahead of flattening: a path is revealed by a visible range, dashed, warped point by point, and morphed into another; and the glyphs of a typeset node are nodes, so `Write`, a term highlight and a structural morph act on them as on any shape. `C2` builds its trim, dash and morph on the same operations, with the bars it handed over.

## Progress

- [x] M1 — trim, dash and the shape key in `cpp/curve`; then trim and dash wired through the evaluator on `V1`'s schema.
  - [x] (2026-12-07) The curve half: `spline`, `trim`, `dash`, `shape_key`, with goldens of Manim 0.20.1. #39, landed.
  - [x] (2026-12-08) The evaluator half (`path_ops`): #61, landed with the eighth landing.
  - [x] (2026-12-10) `Dash.dash_length`, Manim's DashedLine recount (schema version 17): #141, landed in the eleventh landing.
  - [x] (2026-12-10) A general pattern's seam closure decided in the engine by the SDK's local test, so that removing the SDK's `Close` leaves dashes as they are (schema version 22): #224, landed in the sixteenth landing.
- [x] (2026-12-08) M2 — glyph nodes. #42, landed with `V1`'s #40.
- [x] M3 — warp and morph.
  - [x] (2026-12-08) The curve half: Manim's `align_points`, the topology-aware rule on the registered fixture set, the warp with carried handles. #50, landed.
  - [x] (2026-12-09) The evaluator half (morph stage, `WarpClip`, their refusals): #72, landed (trunk 33d77ccf).
- [x] (2026-12-10) The glyph-choice member's binding half (`AD9`, schema version 18): #151, landed in the twelfth landing; the mini's `glyph_tiling` rows, #200.
- [x] (2026-12-10) Morph chains (`AD15`, below the SDK): a morph's endpoint may be an earlier morph held at its end (#211, no schema version), and paint on a morph after its end shows (#214, schema version 21). Both landed in the fifteenth landing.
- [ ] (2026-12-10) The morph bake under the camera's view group: `drawn_affine` and the bake's reach stop at the group, and `V1`'s two expected failures become properties. #232, in the seventeenth landing (frozen), behind the view group's #236.

## Plan of Work

### M1 — trim and dash

- **Goal and observable result:** as curve operations that return geometry ahead of flattening, so `K5`'s pinned strip output does not move: a visible range by Manim's proportion of curves (equal to goldens of Manim's partial paths) and by arc length; Manim's dash pattern (count, ratio, offset, equal lengths by arc length) and a general pattern of lengths. Arc-length trim and dashing match analytic fixtures (a circle, a straight polyline, a cubic of known length) within the flattening bound. Then, once `V1`'s first milestone is on trunk (the schema change and the calls into your functions) and its inline paths keep their verbs, the evaluator applies them from the path's fields and animatable properties, in the order `AD8` states.
- **Start at once:** the curve operations and their goldens need no schema.
- **Your first act, before the curve work:** `V1` is the one editor of the evaluator's shared files (see the notes), and its first milestone puts in the calls your members need. Read where the evaluator realizes a node's geometry, where the build binds typeset output and where the bakes run; draft the declarations of the functions to be called there (path operations from a node's realized control points to control points, for trim, dash and warp; binding typeset items to glyph nodes; the morph stage) with the place of each call, and send them to `V1`'s executor (the design session gives you its id). It ships them as stubs that refuse; you fill them.
- **The shape key, early, for `K9`.** `shape_key` is the one C++ implementation of the signature of `AD8` (`C1`'s condition): a function over an outline and a transform that returns the key, which `K9`'s `measure` calls with the item's transform under the linear part the request names. Its canonical form (Manim's key takes a part's points centred and scaled to unit height, rounded to three decimals; which points, the rounding, the exact bytes hashed) is written so that Python computes the same key for points it holds, and goes in your report and to the design session when it is fixed. Land it with trim and dash as your first pull request: if it reaches trunk after `K9.b`, `K9.b` ships `measure` without the field and adds it then.
- **Before M1's schema lands:** read `V1`'s draft diff for the members of `Z3` (trim, dash, warp clip, morph source and baked arrays, glyph node kind and key, typeset items) when the design session sends it; what you need changed goes back the same way.

### M2 — glyph nodes

- **Goal and observable result:** `V2`'s Glyph nodes acceptance: a typeset node that declares glyph children renders pixel-equal to the same node without them (CPU mirror, both forms) with `sub_element` per glyph; items bound to declared nodes by key, a mismatch refused as `GLYPH_STRUCTURE_STALE`; re-wrapped text keeping its nodes where the keys are unchanged and refused as `GLYPH_REFLOW` where they change; node ids derived under the typeset node's key; builder, build and Tier-0 cost on a `W-math`-sized scene reported.
- **Acceptance added by the schema owner** (at its approval of `V1`'s diff): the build refuses a wire form whose `Glyph.item` is not 0xFFFFFFFF, as for any field only the build writes, with its test. Until this milestone the member is refused only by `V1`'s blanket `SCHEMA_MEMBER_UNIMPLEMENTED`.
- **Interfaces it exposes:** the binding as a pure function over plain arrays (declared keys, typeset items, the outline table) that the build's typesetting stage calls; `K9` wires typesetting into the build, so until `K9.b` is on trunk the function is exercised on output of the typesetting library's own tool.
- **Binding for this milestone:** it is its own pull request and reaches trunk either before `K9.b` takes its fixture evidence or after `K9.b` has landed, never between; `C1` says which when the slot is asked. Report it for its slot as soon as it is review-clean.

### M3 — warp and morph

- **Goal and observable result:** `V2`'s Warp and morph acceptance: a warp as a clip on geometry, equal to Manim's `Homotopy` goldens on a glyph's outline, with the binding times of `AD8` shown on the two-tracker fixture and a shifted node carrying its warped shape; aligned morph arrays equal to Manim's `align_points` goldens on the registered pairs; the opt-in topology-aware rule with no self-intersection at any sampled progress on the fixture set; morphs baked in dependency order, the refusals each by its code.
- **Acceptance added by the schema owner** (at its approval of `V1`'s diff): a runtime input that reaches a morph's source or target geometry or style at the interval's edges is `RUNTIME_INPUT_IN_BAKED_SINK` (root `I1`), including through an `ExprPath` endpoint, which may carry runtime inputs itself, with its test. Until this milestone the member is refused only by `V1`'s blanket `SCHEMA_MEMBER_UNIMPLEMENTED`.
- **Interfaces it consumes:** `Z2` from `V1`: captures before activation, the read graph, expression paths with verbs kept.

## Notes and pitfalls (advisory, provisional)

- **Whose files.** `cpp/curve/` is `K5`'s and `cpp/eval/`, `cpp/ir/src/build.cpp` are `K1`'s. New files are registered in the interface ledger before they are written; registered: `cpp/curve/{include/palladion/curve,src}/trim.{h,cpp}`, `dash.{h,cpp}`, `warp.{h,cpp}`, `morph.{h,cpp}`, `shape_key.{h,cpp}`; `cpp/eval/{include/palladion/eval,src}/path_ops.{h,cpp}`, `glyph_nodes.{h,cpp}`, `morph_bake.{h,cpp}`. Ask the design session for any other name first.
- **One editor per file** (`C1`'s rule `FD2`). You do not edit `cpp/eval/src/scene.cpp`, `frame_snapshot.cpp`, `validate.cpp`, `bake.cpp`, their headers, the schema or the core emitter: `V1` is their one editor among `C3`'s children and carries the calls into your functions. A call you need changed, ask `V1`'s executor; it makes the change from its landed head. Existing files you may edit, each edit small: `cpp/eval/src/resources.cpp` and, in `cpp/ir/src/build.cpp`, the entity stage and the morph stage's place among the stages. `K9` edits `build.cpp` too (a blob stage after the bakes and before the entity stage): `K9.a` lands before your edit is built, so start it from `K9`'s stages, and rebase in the order `C1` gives at the slot request.
- **Take `V1`'s landings** as they reach trunk: your members are refused by the validator until its first milestone is there.
- **`C1`'s conditions on these files** (ledger f113e2e). `pld_eval` never includes `palladion_typeset.h` and never links the Rust library, because the package tool and the Phase 5 player use `pld_eval` without it: `glyph_nodes` takes plain data declared in its own header (items with source ranges and ordinals), and `K9`'s typeset stage converts the library's structs into it. Links run from `pld_eval` to `pld_curve` only: `cpp/curve/` stays a leaf that knows nothing of scenes, tracks or the schema, so a warp there is a map applied to control points and the map's evaluation is `cpp/eval`'s.
- **Flattening is pinned.** `K5` pins strip output at 0.05 px. Everything here produces curves that the existing flattener then takes; nothing changes the flattener or the stroker.
- **Ports.** Manim's `pointwise_become_partial`, `DashedVMobject`, `align_points` and its subpath pairing are ported with their arithmetic, the licence text and a notice beside each port (the common rules say how).
- **The topology-aware morph** is the bar `C2` handed over: shapes of different topology (a ring and a disc, one contour and two) with no self-intersection pop on a fixture set you register in your report before the first run.
- **Facts read from the code on 2026-12-07, to check before building on them:** a text or equation node is one path resource and at most two draws today; path sources are a static resource, a traced curve and a sampled function; `cpp/curve` has stroke and flatten only; the typesetting library's items carry a source range that may repeat, be empty (unknown) or be absent (`rust/palladion_typeset/include/palladion_typeset.h`, Provenance), and text is re-typeset at the content box's width at layout (`rust/palladion_typeset/src/layout.rs`).
- **Diagnostics** go in `cpp/ir/diagnostics/c3.toml` (shared with `V1` and `V3`: merge, do not replace): `MORPH_ENDPOINT`, `GLYPH_STRUCTURE_STALE`, `GLYPH_REFLOW`.

## Acceptance & Verification

`V2`'s section of the composite. Each milestone is reviewed, then lands as its own pull request through `tools/land`, its slot asked by the design session; the branch ends with `doperpowers:review-code` at `high` over `V2`'s base to its head, limited to the files above.

## Outcomes & Retrospective

(2026-12-10.) Every milestone has landed or is in the frozen seventeenth landing:
- **M1:** the trim and dash curve operations, the evaluator's path operations, Manim's `DashedLine` recount, and dash closure decided in the engine.
- **M2:** glyph nodes.
- **M3:** Manim's `align_points`, the topology-aware rule (no self-intersection on the registered set), warp and the morph stage.
- **Beyond the plan, at the composite's rulings:**
  - the glyph-choice binding (`AD9`);
  - morph chains and paint after a morph (`AD15`);
  - the bake under the camera's view group (`AD4`).

Where the plan's mechanisms were replaced, the report says why, with evidence: `docs/doperpowers/ledgers/2026-12-05-p1-c3-v2-report.md`.

Every named limit and residue is on issue #2. Each is a loud refusal or an error inside Manim's own tolerance, never a wrong frame. The main ones:
- property-level bake waits;
- distinct curve starts in `MorphData`;
- local-unit `DashedLine` counts;
- a curve endpoint under a runtime camera.

The lesson worth carrying: settle which layer owns a refusal before building it, and when a stop is introduced on a shared query, carry it to every query that shares it in the same change.
