# Adaptive layout: a revision refits the picture

Status: approved by the owner on 2026-12-22, as designed: content that cannot fit stops the build, and live ranges are the second stage. Parent: workstream 4 of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` ("Production readiness beyond Phase 1").

## Purpose

An agent revises a lesson: other data, a longer equation, one more case, a wider range. Everything that said *where* things go should follow, so that the edit contains the new mathematics and words and no repairs. The same mechanism keeps a layout right while its inputs move on screen, which Manim CE cannot do: there, positions are numbers computed once.

The author still composes the picture: which areas the frame has, what goes in each, on which side a label stands. The SDK does the arithmetic that follows from content. No optimizer moves things the author placed.

## What goes wrong today

- **The decay revision** (fourth trial): 56–82 of 316 changed lines repaired layout. By cause: a range changed and the plot or number line had to be rescaled (c1, c4, c5: 44 lines); end labels fell on each other (c2: 17); an equation outgrew its place (c7: 5). The rest were rounding, a teaching choice and small placements.
- **The owner's productions:** over 829 distinct scripts, 13,577 `move_to` calls take typed numbers, against 11,296 `next_to`. In 298 production transcripts the clearance checker stopped 3,437 runs; it reported crowded text pairs in 254 productions, text against a curve or line in 201 and text past the frame edge in 158. These counts include intended contacts and pilots: of 25 sampled failures about nine were real layout defects, five of them a label against a mark, tick or neighbour and three a stack of text too tall or tight. The usual repair was another typed number.
- **What the SDK does with the same cases** (probed 2026-12-22): `Flex` and `Grid` place items in named areas, but an equation 6.5 units wide in a 3-unit column overflows without a message; axes cannot take the size of their cell; an axis range that follows a value is refused (`TIME_VARYING_READ`); `avoid` takes only fixed candidate positions; `Axes` does not check its tick labels against each other or against the axis name.

## The design

Built in two stages: areas, fitting, label columns and the guide first; live ranges second.

### 1. Areas that content is fitted to

The frame is divided once, by the `Grid` that exists. An area with fixed or `fr` tracks can be used before anything is in it:

```python
page = P.Grid(width=13.2, height=7.0, columns=(5.4, "1fr"), column_gap=.7, areas=["math plot"])
ax = P.Axes(x_range=(0, 1), y_range=P.data_range(values, zero=True),
            within=page.area("plot"), names=("year", "grams"), numbers=True)
math = page.area("math")
short = math.place(P.MathTex(...), align=P.UL)
longer = math.place(P.MathTex(...), align=P.UL)     # replaces it later, at the same type size
```

- `within=` sizes the axes so that ticks, numbers and names stand inside the area, from their measured sizes. What needs room is declared in the constructor. A label column gets its own area, or is declared there too. An addition that needs room the axes no longer have is refused.
- `data_range` gives round limits that contain the data. It is the remedy for the commonest repair: the data changed and nothing moves.
- `ax.c2p` is the one map for everything drawn on the plot, in any expression, including a flight from one plot to another. An author who gets that has no reason to write a private map.
- `place` positions and fits an object and leaves it an ordinary object: it can be morphed, animated and shifted.
- **Fit rule**, for text and equations, width and height together: natural size; then break (text at words, an equation before a relation, then before a sum's operator, continuation lines indented); then smaller type, down to 85%; then the build stops. The first placement in an area fixes the type size of the forms after it; a later form that needs less stops the build and names the size that fits them all. Every shrink is reported and all misfits come in one run. The author can state the breaks or forbid them.
- `Flex` takes the same rule for a stack in an area.

### 2. A column of labels that keep apart

```python
P.LabelColumn({dot: label, ...}, side=P.RIGHT, within=page.area("ends"))
```

Each label stands level with its mark, or as near as a minimum gap allows (least squares in a fixed order), with a leader where it had to move. The positions are a closed formula of the marks, so they hold while the marks move, with no jumps. The order is the marks' order when the labels first show, and the given order where they coincide or can't be known. If marks change places later, the labels keep their order and the leaders cross. (The draft stopped the build there; that needed a second evaluation of the timeline in Python, which kept producing wrong answers.) Once one label has to move, every label gets a leader, so a column never shows some and not others. The ranked charts contain a private version of this rule; both should share one.

`Axes` checks its own labels: numbers never touch each other or the axis name.

Choosing a clear side for a single label stays with the existing `avoid`. A label riding a moving point is not in this design: one side rarely stays clear for a whole sweep.

### 2b. Labels beside curves

```python
P.CurveLabels({curve: label, ...}, within=ax)
```

Asked for by the lesson trials: a projectile film searched for places by hand, and one more path broke the search. Each label stands beside its own curve, nearer to it than to any other, off everything drawn and the axes' numbers and names, near the crest or the end, on one side for the family. The search is over places along the curves, on numbers. No clear place: the labels get smaller, down to 85%, then the build stops.

- **It does not use the engine's `Avoid`.** `Avoid` refuses a curve whose formula reads a value, and that is how these films draw curves; and nearer-than-any-other is not a clearance.
- **A curve that a value draws** is known only once the timeline says how far the value goes. The places are then found at the compile, against everything the curve draws over all the values it is ever given, in no order: no evaluation of the timeline.
- **A label does not move.** A curve that bends, or is moved or morphed without its label, stops the build while the label is on screen.

### 3. Second stage: ranges that follow a value

```python
years = P.ValueTracker(1)
ax = P.Axes(x_range=(0, years.value), x_limits=(0, 2), within=...)
scene.play(years.animate.set_value(2))
```

The plot stays in its area; curves, marks and everything placed through the axes follow; type and stroke keep their size. The limits are declared, because the room for the numbers and the set of ticks are fixed when the axes are made. Ticks come from round steps, and a finer step fades in when its numbers have room and out before they touch; at rest every number is fully on or off. This is a change of the plot's scale, not the camera's: a camera zoom enlarges type.

What leaves the range: a curve is cut at the plot's edge and a mark fades there. The engine has no general clip, so the cut is made on the curve's own domain.

Scope: linear `Axes` and `NumberLine`, with plots, marks and fills under one curve. Logarithmic axes, `NumberPlane` and Riemann strips refuse a live range by name. Before the syntax is promised, one shot must work: draw the curve with `Create`, change the range, then fill under it. Today each step meets a refusal or a constant path (`functions.py`, `graphing.py`, `axes.py`).

### 3b. Bars, where axes cross, and plots that share edges

```python
ax = P.Axes(x_range=P.bar_range(chances), y_range=P.data_range(chances, zero=True), within=page.area("plot"), numbers=True)
bars = ax.plot_bars(chances)
rows = P.aligned_axes([page.area("top"), page.area("bottom")], x_range=..., y_range=[..., ...], numbers=True)
```

Asked for by the sampling trial, whose revision (another share, larger samples) repaired 21 lines of bars and axes drawn by hand.

- **The axis is made from the bars**, so `bar_range` carries what the axes must know: half a bar of room at each end, ticks that fall on bars, and the names of named bars. With it the vertical axis stands at the left and, where bars go below 0, the horizontal one lies along the bottom with a line at 0. `cross_at=` overrides that, for any axes.
- **Bars finer than their gaps** are one outline, since two-pixel gaps shimmer. A bar or a range is still taken by key: the outline is cut there, which is possible only before the first animation has it.
- **A change of the number of bars** is matched by place: both sets are cut at the edges of all their bars, and each piece changes height where it stands. A morph in Manim's order would slide bars along the axis, which says something false about the data. Named bars are matched by name.
- **Edges** are shared by fitting each plot alone, taking the innermost edges, and fitting again between them, so `aligned_axes` makes the plots together: a plot made alone cannot know what another's numbers need.
- **`BarChart`** exists for authors who know Manim CE: its arguments and look over the same bars. It is a group of the axes and the bars and not axes that hold bars, since a replacement inside axes leaves them unusable as one object after it, and a group follows it. It does not animate `change_bar_values`; `ReplacementTransform(chart.bars, chart.plot_bars(values))` does.

### 4. The guide teaches this first

Neither script of the fourth trial used `Axes`, `NumberLine`, `Flex`, `Grid` or `avoid`, and the guide did not invite it: its second example types coordinates. The guide will open with a page, its areas and axes inside one, followed by a revision that refits. Refusals name the form to write. Without this the other parts go unused.

### 5. What does not fit is said

A placement this design owns either fits or stops the build with the object, the area and the shortfall. Text over other ink, or off the frame, by free placement stays with lint (`C8`); the production counts above are evidence for its priorities.

## What it does not do

- No global optimizer, no automatic composition, no choice of which areas a frame has.
- No reflow of a paragraph while it is on screen (a text has one setting per scene, `V8`'s named limit).
- 3D labels wait for `C5`.

## Evidence that it can be built

A prototype in an ordinary scene script, on the public SDK with no engine change, but with its own small axes and not the SDK's `Axes` or `plot`: growth sweeps continuously into decay, then the axis extends from one year to two, then back. Five end labels, both axes' numbers and the vertical range follow the one number; the equation breaks into two lines. 10.8 s of 720p film in 1.1 s of wall time on the mini. Inspected as a contact sheet, not frame by frame. It shows two flaws the design has to answer: numbers half faded at rest, and leaders crossing the curve once the plot runs past the marks.

The label formula agrees with an independent least-squares routine on 20,000 random cases to 4e-15. `TransformMatchingTex` was tried across a one-line and a two-line form: matching terms travel to their new places and the rest fades.

Open risks: live ranges in the existing plot code (above); finding the relations inside an equation given as one string; and the label formula, which grows with the cube of its length and past about a dozen labels needs stored intermediate values.

## Acceptance

1. **The lesson that failed.** Rewrite the growth lesson with these forms, same picture. Then make the decay revision again, changing mathematics, words and order. Layout repairs: at most 5 lines (56–82 before). Regression evidence only, since the case is known.
2. **Unseen lessons:** two authors with only the public guide, each a new lesson and its revision: no repair of layout or dependent animation. Record whether they chose these forms without being told. These count toward the twelve.
3. **In every frame of these films,** checked from the built package and independently of the layout code: no two texts touch, no text leaves the frame, every mark is where its data says, no leader crosses a curve at rest, no number rests half faded.
4. **Generated cases** for the arithmetic of columns, ticks and breaks as plain functions, with ties and areas too small, and a handful of full builds.
5. **In motion:** no jump in any label or number between frames, reviewed by eye. Scenes that use none of this render as fast as before.
6. **Against Manim CE:** the layout tasks of the comparison in the C3 plan, chosen before either side is written and including one with static axes, which CE does well.

## Order

The checks of acceptance 3 and the guide's opening page; areas, fitting and `data_range`; the label column; the decay lesson again and the unseen lessons; then live ranges. The first stage does not wait for the second.
