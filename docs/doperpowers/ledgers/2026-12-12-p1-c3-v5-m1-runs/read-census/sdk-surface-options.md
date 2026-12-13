# Building in a step what raises today: four option rows (V5's estimates, rough, at f6bc7c961)

Every size below is an estimate from reading the code, not a measurement. "Traced" is head 1's step clip; "external" is a step the bake runs in Python on working values (the stage and session pages); "expression" is a form the compile follows with no updater. The scene counts are V10's, from the same run.

## 1. `always_redraw` and `become` in a step

- **In the package.** It depends on what the closure builds.
  - (a) A shape whose points are functions of what it reads (`Line(a.get_center(), b.get_center())`, `DashedLine`, a `Polygon` over dots, an arrow between two objects). This is an existing node with an `ExprPath` (points as `ExprRef`) or its existing properties. There is no schema step.
  - (b) Text formatted from a value (`MathTex(f"{t.get_value():.2f}")`, `DecimalNumber(t.get_value())`). This is item 4's following number.
  - (c) Anything else (`axes.plot(lambda x: f(x, t))`, `Brace(other)`, `SurroundingRectangle(other)` when other's points change, a family whose member count changes). This is geometry that changes per frame. Its only writer today is a `WarpClip` over one source, so it needs a schema step: a per-frame baked geometry clip, or a path source that follows another node's evaluated geometry.
  - `become(other)` inside a step is (c), plus a replacement of style.
- **The form.**
  - (a) goes as an expression. The compile calls the closure once with handles whose reads are expressions, and the constructors take expression coordinates. These closures are stateless; how many of the census's closures are of this kind is V10's count, not known here. This is exactly the re-authoring the compat row names: "`always_redraw(lambda: Shape(f(tracker.get_value())))` is the shape built once from `tracker.value`: its points are expressions, and nothing is rebuilt per frame".
  - (b) goes through item 4.
  - (c) can only be an external step of the bake, with the geometry baked per frame.
  - `become` alone has the compat row's re-authoring: a morph (`mob.animate.become(other)`), or an `Add` of the other node.
- **What it needs.**
  - (a): V3 (the compat row and the views), and each constructor reached must accept expression points (V7 for plot and geometry classes, V2's paths). No schema change.
  - (c): main for the schema step, V1 for the stage and evaluator of the new clip, and the morph stage's rules for a family that changes shape.
- **Size.**
  - (a): about 400–800 lines in the SDK, as one head, plus a constructor sweep that grows with the classes admitted.
  - (c): several heads of over 1,500 lines, across schema, evaluator, bake and SDK.
- **Traps.**
  - Manim's `always_redraw` makes a **new mobject every frame**, so identity, z-order, the family list and every updater on a member are rebuilt. An expression form keeps one node, and a scene that holds the old object is a named difference.
  - (c)'s baked geometry is frames × points in the package. Every frame then has its own geometry key, which defeats per-frame caching.
  - Re-typesetting text per frame (a (b) closure written as (c)) would be a materializer call per distinct string. Item 4 is the only acceptable form for numbers.

## 2. Reads of points on a view (`points`, `get_start`, `get_end`, `point_from_proportion`, `get_anchors` and kin)

- **In the package.**
  - On a node whose local geometry is constant (most of them): none. The read is the local points (constants) under the node's world transform, which `put_start_and_end_on` already does (`_View._put_ends`, `_captured_ends`).
  - On geometry that changes (during a morph, under a warp, an `ExprPath`, under trim): a **new read channel** for the evaluated geometry (a point by index, or by proportion). That is a schema step, because `ReadChannel` today has only Property, World, AnchorBox and PointsBox.
- **The form.**
  - Constant geometry: a traced step, or an expression.
  - `point_from_proportion(alpha)` with `alpha` an expression needs an expression operation for a point at an arc-length proportion of a constant path, or a sampled table. Both are small, and neither is a schema step if the table is baked at compile.
  - Changing geometry: an external step only, served by the stage from its evaluated geometry.
- **What it needs.**
  - Constant geometry: V3 (`mobject/animate.py`'s `_point_groups` and `_points` refusals are V3's).
  - Changing geometry: main for the channel, and V1 for the stage's evaluation of a node's geometry at a read's state. That geometry is computed today for drawing, not for reads.
- **Size.**
  - Constant geometry: about 150–300 lines, one head.
  - The changing-geometry channel: one schema head plus a stage head, about 600–1,000 lines.
- **Traps.**
  - **Index semantics.** Manim's `points[i]` indexes its four-per-curve cubic layout. A morph's alignment subdivides curves, so an index names a different point mid-play, and `get_anchors` counts change. Indices must be defined against the release's layout, or refused when the layout changes.
  - `get_start` and `get_end` are safe. A read of a member's points under an owner adds the owner's world transform (as `_member_changes` does today).

## 3. Colour reads on an object that paints (`get_color` and kin, so `match_color`, `match_style`, `set_color(other.get_color())`)

- **In the package.** None. `FillColor` and `StrokeColor` are properties (3 components each), and a read of one is an existing read record (channel Property, a component). This is reading what the package already holds.
- **The form.**
  - External step: direct. The stage serves the components, and the step gets a concrete colour.
  - Traced step: the SDK's colour type must hold expressions. Today it cannot ("a colour of the SDK cannot hold" it, `animate.py:1322`). Manim's colour arithmetic (interpolation, `average_color`, `color_gradient`, lighten and darken in encoded sRGB) is linear, so it is expressible. A comparison or `to_hex()` on it is a concrete read (I1) and stays refused, or sends the scene to the bake.
- **What it needs.** V3: the colour type and the views' `_get_paint`, plus the style getters (`get_style` for `match_style`, which reads fill and stroke colour, the opacities and the width). Nothing from main or V1 for the traced form.
- **Size.** About 300–500 lines, as one head. The colour-type change touches every place that consumes a colour, which is the risk.
- **Trap.** A colour that holds expressions leaks into code that expects numbers: `ManimColor` subclasses, hex formatting, the gradient helpers, and a typeset's own-paint record. Each consumer must refuse by name, not take `float()` of an expression. `match_style` also copies sheen and background stroke, which have no property today. That is a named difference or a refusal.

## 4. A number's `set_value` on a view (`DecimalNumber`, `Integer`)

- **In the package.** No new member beyond V6's following number: one `Equation` whose digit slots are glyph nodes picking by `Choice` (`AD9`'s member, `Choice = 30` in the schema), with `Choice` and `Translation` as expressions of the number's value. A step that sets the value writes the value. The slots follow by expression.
- **The form.** A traced step writing the number's value, which is then a step clip on a `Value` the slots read. In an external step it is the same, with the value concrete. The SDK's idiom today, which the refusal names, is a `ValueTracker` the number reads, or `ChangeDecimalToValue`.
- **What it needs.** V6's following number built first. V6's page says it waits on the glyph-choice member and its schema version. After that, our side is small.
- **Size.** About 100–200 lines on top of V6's head, so one small head after V6's, which is the large one.
- **Traps.**
  - Manim's `set_value` re-typesets: the width changes, `edge_to_fix` holds, and glyphs are replaced, so anything holding an old glyph breaks. The following number keeps glyph identity, and its box is the number's cells, not the digits' ink. That is a named difference V6's page already records (up to 0.016 units).
  - A value outside the declared `value_range` shows the comparison sign, not the digits.
  - A step that sets a value whose digit count exceeds the slots needs the range inferred from the step, and for a stepped value the range cannot be read off a clip's ends.

## Across the four

- Items 3 and 2 (constant geometry) are SDK-only and do not touch the package. Item 4 rides on V6. Item 1 splits: (a) is the large share and is SDK-only; (c) is a schema step with a real cost in package size and caching.
- An external step of the bake serves items 2 and 3 with no new SDK types, once its stage has the reads: 3 has them today, and 2 needs the new channel. This is one more reason the bake's read table should include a colour read when the census shows a price for it.
