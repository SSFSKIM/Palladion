# Adaptive layout: a revision refits the picture

Status: draft for the owner. Nothing here is built except a prototype. Parent: workstream 4 of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` ("Production readiness beyond Phase 1").

## Purpose

An agent revises a lesson: other data, a longer equation, one more case, a wider range. Everything that said *where* things go should follow, so that the edit contains the new mathematics and words and no repairs. The same mechanism keeps a layout right while its inputs move on screen, which Manim CE cannot do: there, positions are numbers computed once.

The author still composes the picture: which areas the frame has, what goes in each, on which side a label stands. The SDK does the arithmetic that follows from content. No optimizer moves things the author placed.

## What goes wrong today

- **The decay revision** (fourth trial): 56–82 of 316 changed lines repaired layout. By cause: a range changed and the plot or number line had to be rescaled (c1, c4, c5: 44 lines); end labels fell on each other (c2: 17); an equation outgrew its place (c7: 5). The rest were rounding, a teaching choice and small placements.
- **The owner's productions:** over 829 distinct scripts, 13,577 `move_to` calls take typed numbers, against 11,296 `next_to`. In 298 production transcripts the clearance checker stopped 3,437 runs; it reported crowded text pairs in 254 productions, text against a curve or line in 201 and text past the frame edge in 158. These counts include intended contacts and pilots: of 25 sampled failures about nine were real layout defects, five of them a label against a mark, tick or neighbour and three a stack of text too tall or tight. The usual repair was another typed number.
- **What the SDK does with the same cases** (probed 2026-12-22): `Flex` and `Grid` place items in named areas, but an equation 6.5 units wide in a 3-unit column overflows without a message; axes cannot take the size of their cell; an axis range that follows a value is refused (`TIME_VARYING_READ`); `avoid` takes only fixed candidate positions; `Axes` does not check its tick labels against each other or against the axis name.

## The design

Four parts. Each works alone.

### 1. Areas that content is fitted to

The frame is divided once, by the `Grid` that exists. An area can be used before anything is in it:

```python
page = P.Grid(width=13.2, height=7.0, columns=(5.4, "1fr"), column_gap=.7, areas=["math plot"])
ax = P.Axes(x_range=(0, 1), y_range=(0, 1), within=page.area("plot"))
short, long = page.area("math").place(P.MathTex(...), P.MathTex(...), align=P.UL)
```

- `within=` sizes the axes so that ticks, tick labels, axis names and end labels are inside the area, from their measured sizes.
- `place` positions one object, or several forms that replace each other, at one common type size. They stay ordinary objects: they can be morphed, animated and shifted.
- **Fit rule**, for text and equations: natural size; then break (text at words, an equation before a relation, then before a sum's operator, continuation lines indented); then smaller type, down to 85%; then the build stops and says what does not fit and by how much. The author can state the breaks or forbid them. Nothing overflows silently.
- `Flex` takes the same rule for a stack in an area, so a column too tall is reported too.

### 2. Labels that keep apart and keep clear

```python
P.LabelColumn({dot: label, ...}, side=P.RIGHT)      # end labels of curves, marks on an axis
label.always.next_to(dot, clear_of=[curve, ax])     # one label beside a moving point
```

- **The column** puts each label level with its mark, or as near as a minimum gap allows (least squares in a fixed order), with a leader where it had to move. The positions are a closed formula of the marks, so they hold while the marks move, with no jumps. Labels keep their order; if marks change order, leaders cross. The ranked charts already contain a private version of this rule; they and the column should share one.
- **Beside a point:** the eight sides are the candidates, relative to the moving point; the existing swept check picks the first that stays clear and refuses when none does. Changing side during the shot stays an explicit act (`Rechoose`).
- **Axes check their own labels:** tick labels never touch each other or the axis name.

### 3. Ranges that follow a value

```python
years = P.ValueTracker(1)
ax = P.Axes(x_range=(0, years.value), y_range=P.data_range(values, zero=True), within=...)
scene.play(years.animate.set_value(2))
```

A range may be live, like any other value in the SDK. The plot stays in its area; curves, marks and everything placed through the axes' coordinates follow; type and stroke keep their size. Ticks come from round steps, and a finer step fades in when its labels have room and out before they touch. `NumberLine` does the same. `data_range` gives round limits that contain the data, for the case where the data changed and nothing moves.

This is a change of scale of the plot, not of the camera: the camera's zoom enlarges type.

### 4. What does not fit is said

A placement this design owns either fits or stops the build with the object, the area and the shortfall. Text over other ink, or off the frame, by free placement stays with lint (`C8`); the production counts above are evidence for its priorities.

## What it does not do

- No global optimizer, no automatic composition, no choice of which areas a frame has.
- No reflow of a paragraph while it is on screen (a text has one setting per scene, `V8`'s named limit).
- 3D labels wait for `C5`.

## Evidence that it can be built

A prototype in an ordinary scene script, on the public SDK with no engine change: growth sweeps continuously into decay, then the axis extends from one year to two, then back. Five end labels, both axes' ticks and the vertical range follow the one number; the equation breaks into two lines by itself. 10.8 s of 720p film in 1.1 s of wall time on the mini. Inspected as a contact sheet, not frame by frame. The label formula agrees with an independent least-squares routine on 20,000 random cases to 4e-15.

The open risks: a live range needs a bounded set of ticks (from the values its tracker takes over the scene, known at the compile, as `NumberPlane` already settles its form there); and the formula for a column grows with the cube of its length, so past about a dozen labels it needs stored intermediate values.

## Acceptance

1. **The lesson that failed.** Rewrite the growth lesson with these forms, same picture. Then make the decay revision again, changing mathematics, words and order. Layout repairs: at most 5 lines (56–82 before). This is regression evidence, since the case is known.
2. **A lesson nobody here has seen,** with its revision, by an author using only the public guide: no repair of layout or dependent animation. This counts toward the twelve.
3. **Every frame of both,** checked from the built package and independently of the layout code: no two labels touch, no text leaves its area or the frame, every mark is where its data says.
4. **Generated cases:** random marks, ranges, equations and area sizes, including ties, crossings, an empty range and an area too small; either the properties in 3 hold or the build stops by name.
5. **In motion:** no jump in any label or tick between frames, reviewed by eye; the rendered speed of a scene without these features does not change.
6. **Against Manim CE:** the same growth-to-decay task written idiomatically in CE, judged by the six criteria in the C3 plan.

## Order

Parts 1–3 are independent and can be built side by side on top of the four corrective branches; then the growth lesson is rewritten and the revision repeated. The checks of acceptance 3 come first, since every part is judged by them.
