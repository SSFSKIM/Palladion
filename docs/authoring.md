# Authoring a mathematical shot

Divide the frame first, then fill it. How long an axis is, where a line breaks and how far apart labels stand all follow from the content. Leave them to the SDK, and a revision is an edit of the mathematics, not of coordinates.

Save this as `scene.py`:

```python
import palladion as P
from palladion import expr as X

RATE, COUNTS = 1, (1, 2, 4, 12)
TITLE = "One dollar, growing 100% a year, credited n times"
RULE = r"\left(1+\frac{1}{n}\right)^{n}"
LIMIT = RULE + r"\to e=1+1+\frac{1}{2}+\frac{1}{6}+\cdots"

scene = P.Scene(fps=30)
page = P.Grid(width=13.2, height=7, columns=(5, "1fr", 1.4), rows=(.9, "1fr"), column_gap=.5, row_gap=.4,
              areas=["title title title",
                     "math  plot  ends"])

def amount(t):
    return X.exp(RATE * t)

ends = {n: (1 + RATE/n)**n for n in COUNTS}
ax = P.Axes(x_range=(0, 1), y_range=P.data_range([amount, *ends.values()], over=(0, 1), zero=True),
            within=page.area("plot"), names=("year", "dollars"), numbers=True)
curve = ax.plot(amount, color="#55bbdc", key="curve")
dots = {n: P.Dot(ax.c2p(1, end), color="#ffbe68", key=f"end{n}") for n, end in ends.items()}
labels = P.LabelColumn({dots[n]: P.MathTex(f"{end:.3f}", font_size=32) for n, end in ends.items()},
                       within=page.area("ends"))

title = page.area("title").place(P.Text(TITLE, font_size=40))
math = page.area("math")
rule = math.place(P.MathTex(RULE, font_size=60))
limit = math.place(P.MathTex(LIMIT, font_size=60))

scene.add(title, ax)
scene.play(P.Create(curve), P.FadeIn(rule))
scene.play(*(P.FadeIn(dot, labels[dot]) for dot in dots.values()))
scene.play(P.TransformMatchingTex(rule, limit))
scene.wait(1)
P.run(scene)
```

From a checkout with the release tools built, run `tools/env python3 scene.py --encode --lint --out preview`. Watch `preview/scene.mp4`. In a narrated scene it has the narration, at an even loudness, and its captions are `preview/scene.vtt`. The closed scene is `preview/scene.pldn`; the renderer does not need the Python script to play it. Use `--sheet` instead of `--encode` to inspect individual poses, not to judge motion.

While you are changing a scene, run `tools/env build/release/bin/palladion preview scene.py --at 1.5` instead. It writes the frame at 1.5 s to `scene.out/scene.frame.png` first and says so, before it builds the rest of the scene, then the contact sheet (`--no-sheet` leaves it out). An error elsewhere in the scene comes after the picture. From the second run on it starts faster than `python3 scene.py`, and does the same otherwise.

`--shutter-angle 180` gives any of these commands motion blur of that shutter length, in degrees: 180 is a film camera's, 360 the whole frame. Without it there is none. `--shutter-steps N` is for a certain number of plain steps instead.

## Make an edit

Now the dollar shrinks instead. Change what the lesson says and nothing about where it goes:

```python
RATE, COUNTS = -1, (1, 2, 4, 12, 52)
TITLE = "One dollar, losing 100% a year, charged n times"
RULE = r"\left(1-\frac{1}{n}\right)^{n}"
LIMIT = RULE + r"\to e^{-1}=1-1+\frac{1}{2}-\frac{1}{6}+\cdots"
```

The vertical axis now ends at 1 and numbers itself in finer steps. Three of the five end values lie within .05 of each other; their labels stand a line apart, each with a line back to its dot. The formula keeps its place and its size through the rewrite.

**What each part does**

- `page.area(name)` is a rectangle of the page, usable before anything is in it. The page itself is never added to the scene.
- `area.place(mob)` fits a text or an equation: it breaks a line that is too long, then sets the type smaller, down to 85%. If that is not enough, the build stops and names the object and the shortfall. The object is then yours to animate, morph or shift. Pass `align=P.ORIGIN` for the centre; `breaks=["= c"]` states where an equation breaks.
- Place every form that will stand in the same area, as `rule` and `limit` here. They share one type size, and the build tells you if a later one needs less.
- `P.Axes(within=area, names=..., numbers=True)` makes room for its own numbers and names. Draw on it only through `ax.plot` and `ax.c2p`, never through a map of your own, and everything stays on it when the range changes.
- `P.data_range` gives round limits around lists of numbers and functions.
- `P.LabelColumn({mark: label})` puts labels beside their marks, apart from each other, also while the marks move. `P.FadeIn(labels)` shows them all; `labels[mark]` is one label with its line. To name a whole curve instead, use [`P.CurveLabels`](#name-each-curve-beside-itself).

A stack of lines is one object: `area.place(P.Flex(first, second, direction="column", gap=.3))`, and each of its lines is still animated by itself ([Animate one item of a layout](#animate-one-item-of-a-layout)).

## Plan the frame for the whole film

A film shows several pictures one after another. Give each what it needs, and let the next author change the data:

```python
cases = {25: "#ff8d6a", 100: "#f4c95d", 400: "#5cc6e0"}   # a fourth case is one more entry
page = P.Grid(width=13.2, height=7, columns=("1fr", 4), rows=(.9, "1fr", 1.2), areas=["title title", "plot  math", ".     note"])
later = P.Grid(width=13.2, height=7, rows=(.9, "1fr"), areas=["title", "table"])
```

- **A second picture gets a second `P.Grid`.** A grid used for its areas is only rectangles, so the two may cover each other; what is on screen together must not. `"."` is an empty cell.
- **Place what has words; put only short labels beside things.** `area.place(note)` breaks the lines, shrinks the type and stops the build if the note cannot fit. `note.next_to(curve)` keeps its size and goes wherever its neighbour is, over the edge too.
- **Use an area, not a gap you measured.** The space beside one curve closes when the data changes. For a part of a plot, make the area from the plot: `P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(9, 5)[:2])`.
- **Write cases once.** Loop over the data for the marks, their colours, their rows and the words they start on (`voice.cue(f"{n} people")`). Cases written out one by one are repaired one by one.
- A `LabelColumn` keeps room for all its labels, those not shown yet included. Labels for another moment go in another column.
- `area.place(eq, breaks=False)` keeps an equation on one line.

## Let one number drive the picture

Start with the relationship the viewer should see. Here a point travels along a parabola, and its label stays above it. The fade lasts half a second; the motion lasts two seconds and starts **during** the fade.

```python
import palladion as P

scene = P.Scene(fps=30)
x = P.ValueTracker(-2, key="x")

def on_curve(u):
    return (u, .5 * u**2 - 1, 0.)

curve = P.ParametricFunction(on_curve, t_range=(-2., 2.), color="#55bbdc")
point = P.Dot(radius=.1, key="point").move_to(on_curve(x.value))
label = P.MathTex("P", font_size=46, key="label")
label.always.next_to(point, P.UP, buff=.44)

scene.add(curve, x)
scene.play(P.FadeIn(point, label, run_time=.5),
           x.animate(run_time=2, rate_func=P.linear).set_value(2))
scene.wait(.5)
P.run(scene)
```

Change `.5 * u**2` to `.25 * u**2` and the sweep from `run_time=2` to `run_time=3`. Nothing else needs retiming. The curve and the point both read `on_curve`. The label reads the point, and neither follower uses a Python loop.

At 30 fps, the original crosses the vertex at frame 30 and reaches the right end at frame 60. The revision crosses at 45 and reaches the end at 90. Both fades finish at frame 15. Watch the first half-second: a stationary point that jumps onto the curve at frame 15 would give the right final still and the wrong explanation.

## Choose the timeline notation

In `scene.play`, unanchored actions start together. An anchor such as `.at(fade.end)` can place an action later in the same play; `fade.end - .4` and `fade.end + .5` are points before and after it. The next play starts when the last action finishes. For a reusable score, replace the `play` and `wait` calls above with this tree, leaving `scene.add` and `P.run` in place:

```python
scene.timeline = P.Sequential(
    P.Parallel(P.FadeIn(point, label, run_time=.5),
               x.animate(run_time=2, rate_func=P.linear).set_value(2)),
    P.Wait(.5),
)
```

Use one notation per scene. Put actions that must see a previous result in sequence rather than relying on their argument order. For narration, name the word that matters instead of estimating a delay. [The circle proof](../examples/circle_area/scene.py) starts its formula at `narration.cue("pi r squared")`.

Watch a narrated scene before buying its speech, and again after rewriting a sentence:

```sh
python3 scene.py --rehearse --encode   # writes scene.rehearsal.out/
```

An unbound narration gets estimated word times, so every cue resolves; the video has no sound. A sentence already recorded keeps its real times. The estimate is for staging and pacing: against 16 recordings of one voice, lengths came out within 11%, and words up to an eighth of the narration's length from their real place. Check cues that must hit a word exactly once the speech is bound. Without the flag, an unbound scene still stops before building.

### Narrate a section at a time

Play one section per `scene.play`: the voice, and beside it a `Sequential` of what starts on its words. A narrated scene needs a `palladion.json` in its directory: `{"format": "palladion.project/1", "project": "area-lesson"}`.

```python
import palladion as P

scene = P.Scene(fps=30)
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
page = P.Grid(width=12, height=6, columns=("1fr", "1fr"), column_gap=.6, areas=["plot math"])
ax = P.Axes(x_range=(0, 2), y_range=(0, 4), within=page.area("plot"), names=("x", "y"), numbers=True)
curve = ax.plot(lambda x: x*x, color="#55bbdc")
area, whole, third = (page.area("math").place(P.MathTex(tex, font_size=48)) for tex in (
    r"\int_0^2 x^2\,dx", r"\int_0^2 x^2\,dx=\left[\frac{x^3}{3}\right]_0^2", r"\int_0^2 x^2\,dx=\frac{8}{3}"))

curve_voice = scene.narrate("curve", "Take x squared, from zero to two, and ask for the area under it.", **VOICE)
scene.play(curve_voice, P.FadeIn(ax), P.Sequential(
    P.Create(curve, run_time=1.2).at(curve_voice.cue("x squared")),
    P.FadeIn(area, run_time=.6).at(curve_voice.cue("area"))))

fill = ax.get_area(curve, x_range=(0, 2), color="#ffbe68", opacity=.5)
sum_voice = scene.narrate("sum", "An antiderivative is x cubed over three. At two it gives eight thirds.", **VOICE)
scene.play(sum_voice, P.Sequential(
    P.FadeIn(fill, run_time=.8),
    P.TransformMatchingTex(area, whole).at(sum_voice.cue("x cubed")),
    P.TransformMatchingTex(area, third).at(sum_voice.cue("eight thirds"))),
    P.Indicate(fill, scale_factor=1).at(sum_voice.cue("eight thirds") + .3))
scene.wait(1)
P.run(scene)
```

Rewrite either sentence and every action moves with its word. If an earlier action is still playing, `.at(cue)` waits for it and warns at the line that slipped; `.until(cue)` allows the same half-second of lateness without breaking a `run_time=(min, max)` window. Use `.at(cue, late=0)` to require the word exactly or `.until(cue, late=1)` to allow a second. Neither goes early, and seconds and item edges such as `.at(fade.end)` stay exact.

- **What may share an object.** Two actions on one object must follow one another: list them in one `Sequential`, or start the second `.at(first.end)`. Actions on different objects may overlap, so give those their own place in the play.
- **Between two words.** `x.animate(run_time=(2, 12)).set_value(1).at(cue).until(later_cue)` lasts as long as the voice takes. Two that must stay together, a curve and the dot on it, each need the `.until`, or one tracker for both. In a `Sequential`, `.at` waits by itself; an action with only `.until` needs a `P.Hold()` before it to wait in.
- **A phrase said twice.** `voice.cue("the area")` is the first place it is said; `voice.cue("the area", 2)` the second.
- **After a section**, a plain read such as `ax.c2p(1, 1)` or `next_to(area)` answers where the section left the object, so later parts can be made and placed between plays.
- **Which equation is on screen.** `TransformMatchingTex(a, b)` and `Transform(a, b)` keep `a`, now looking like `b`: rewrite and fade `a`. `ReplacementTransform(a, b)` leaves `b`. The build warns when an action is given the one that is not there.

### Remember where the point was when the fade finished

In the parabola example, replace the lines from `label =` through the `scene.play` call with this. The lower dot records the moving point’s x coordinate once:

```python
saved = P.ValueTracker(-2)
marker = P.Dot((saved.value, -1.5, 0.), key="marker")
scene.add(curve, x, saved, marker)
fade = P.FadeIn(point, run_time=.5)
sweep = x.animate(run_time=2, rate_func=P.linear).set_value(2)
snap = saved.animate(run_time=0).set_value(point.live.get_center()[0]).at(fade.end)
scene.play(fade, sweep, snap)
```

The marker jumps to x = −1 at frame 15 and stays there as the point continues to x = 2. Change only the fade to one second and the marker records x = 0 at frame 30. An unanchored snapshot in the next play would always record x = 2, at the end of the sweep.

A wait advances time. Use `P.expr.time()` for elapsed scene seconds, including waits. To keep a position fixed, save the coordinate at the cut, as above, rather than trying to freeze the clock.

## Name each curve beside itself

`P.CurveLabels({curve: label}, within=ax)` puts every label beside its own curve, nearer to it than to any other, and off the other curves, the other labels and the axes' lines, numbers and names. The number beside the plot has its own area, which keeps room for the widest value it can show.

```python
import palladion as P
from palladion import expr as X

RATES = {1: "#ffd166", 2: "#74e0b8", 5: "#ff8a7a"}      # share lost per hour, and its colour

scene = P.Scene(fps=30)
page = P.Grid(width=13.2, height=7, columns=("1fr", 3.6), column_gap=.5, areas=["plot count"])
ax = P.Axes(x_range=(0, 1), y_range=(0, 1), within=page.area("plot"), names=("hours", "share left"), numbers=True)
u = P.ValueTracker(0)                                    # how far the curves are drawn, in hours
curves = {k: ax.plot(lambda t, k=k: X.exp(-k * t), x_range=(0, u.value), color=color, stroke_width=5, key=f"rate{k}")
          for k, color in RATES.items()}
names = P.CurveLabels({curves[k]: P.MathTex(f"k={k}", font_size=36, color=color) for k, color in RATES.items()},
                      within=ax)
left = P.DecimalNumber(100 * X.exp(-5 * u.value), num_decimal_places=0, value_range=(0, 100), unit=r"\%", font_size=60,
                       color=RATES[5])
count = page.area("count").place(P.VGroup(P.Text("left", font_size=40), left).arrange(P.RIGHT), align=P.RIGHT)

scene.add(ax, u, *curves.values(), count)
scene.play(u.animate(run_time=2, rate_func=P.linear).set_value(1))
scene.play(P.FadeIn(names))
scene.wait(1)
P.run(scene)
```

Add the rates 3 and 4, and draw the curves only to `set_value(.6)`: three names now stand past the ends of their curves, and the last, whose end is too close to its neighbour's, further back.

- The label stands near the end of its curve; at the top of one that rises and comes down. `at="start"`, `"end"`, `"crest"` or a share of the length, and `side=P.UP`, `DOWN`, `LEFT` or `RIGHT`, say it yourself, for all the labels or by curve: `at={curves[5]: .3}`.
- `clear_of=[arrow, note]` names what else to keep off, wherever it goes as the film plays. On a plot with no axes, give an area: `within=page.area("plot")`.
- `names[curve]` is one label. Its place is settled before its curve is drawn, by `Create` or by a value as here, so it can also be shown first. Move the plot with `P.VGroup(ax, *curves.values(), names).animate.shift(P.UP)`. A curve that bends, or moves without its label, stops the build. Name the moving end of such a curve with `P.LabelColumn`.
- Where a label has no clear place, first the labels get smaller, down to 85%, with a warning. Then the build stops and says which label, and what is in its way.
- A number that follows a value never leaves its area: `area.place` keeps the room of the widest value in its `value_range`, alone or in a row or stack (`P.VGroup(words, number).arrange(P.RIGHT)`). It grows away from its left edge; `edge_to_fix=P.RIGHT` keeps the right one still.

## Show a distribution

Ask more people and the answers draw together. Each row below is the exact chance of every share a poll can find, and the bars close to the truth stay bright:

```python
import math
import palladion as P

TRUTH, NEAR, SIZES = .5, .1, (10, 40, 160)
COLORS = ("#ff8d6a", "#f4c95d", "#5cc6e0")

def chances(n):
    return {k/n: math.comb(n, k) * TRUTH**k * (1 - TRUTH)**(n - k) for k in range(n + 1)}

polls = [chances(n) for n in SIZES]
scene = P.Scene(fps=30)
page = P.Grid(width=13.2, height=7, columns=(2, "1fr"), rows=("1fr",) * len(SIZES), column_gap=.4, row_gap=.3,
              areas=[f"name{n} plot{n}" for n in SIZES])
rows = P.aligned_axes([page.area(f"plot{n}") for n in SIZES], x_range=P.bar_range(polls, trim=.002),
                      y_range=[P.data_range(poll, zero=True) for poll in polls],
                      numbers=(lambda share: f"{100*share:g}%", True), tips=False)

for n, poll, ax, color in zip(SIZES, polls, rows, COLORS):
    name = page.area(f"name{n}").place(P.MathTex(f"n = {n}", font_size=44, color=color), align=P.LEFT)
    bars = ax.plot_bars(poll, color=color)
    far = bars.select(lambda share: abs(share - TRUTH) > NEAR + 1e-9)
    scene.play(P.FadeIn(ax, name, run_time=.5), P.GrowBars(bars))
    scene.play(far.animate.set_opacity(.3))
scene.wait(1)
P.run(scene)
```

The bars of the largest poll are too fine for gaps between them, so they are drawn as one outline, and `select` still finds its share of it.

For the edit, ask about something rare and ask more people: `TRUTH, NEAR, SIZES = .04, .02, (25, 100, 400)`. The axis now runs from 0% to 20%, numbered at the bars of the smallest poll. The bar at 0% is as wide as the others, and the vertical axis stands to its left.

- `ax.plot_bars` takes a dict by place, `{0: .2, 1: .5}`, or by name, `{"walk": 12, "bus": 7}`; a list with `at=[...]`; or a function with `at=range(11)`. A value may be an expression of trackers: its bar follows, on an axis whose range you give, `P.data_range([least, greatest], zero=True)`.
- `P.bar_range(values)` is the axis for them, with room for the whole first and last bar and the names of named bars. `trim=.002` leaves off the tails, the bars at either end under that share of the tallest. A named bar stands over its name, in whatever order a dict has them. Where names come and go, make the axis from every set, `P.bar_range([before, after])`.
- `bars[3]` is one bar, `bars.select(test)` a group, `bars.values[3]` the value it is drawn from, and `bars.top(3)` the point for an arrow or a label. `bars.get_bar_labels()` writes the values over the bars; leave them room with `P.data_range(values, zero=True, headroom=.15)`.
- `P.ReplacementTransform(bars, ax.plot_bars(others))` changes the data. When the number of bars changes, they split or join where they stand; a bar whose name is new grows, and one whose name is gone shrinks away. Fade the old numbers out and the new ones in then: a transform pairs them in order.
- `P.aligned_axes(areas, ...)` makes plots whose edges line up, one above another or side by side. A list gives each plot its own value of a keyword. `one_scale=True` also gives them one unit and one ground line (with a `LiveRange`, the same one for all).
- `P.Axes(cross_at=("low", None))` says where the axes cross. Without it they cross at 0, or at the end of the range nearest 0.

## Look closer without enlarging the type

Give the ruler all the ranges it will visit. It starts on the first, reserving room for the widest numbers. The last four answers spread out while zero fades away:

```python
import palladion as P

scene = P.Scene(fps=30)
view = P.LiveRange((0, .38), (.24, .38))
ruler = P.NumberLine(view, within=P.Area(-6, -1, 6, 1), include_numbers=True)
dots = [P.Dot(ruler.n2p(v), color="#ffbe68") for v in (0, .25, .316, .352, .364)]
scene.add(ruler, *dots)
scene.wait(.5)
scene.play(view.to((.24, .38), run_time=1.4))
scene.wait(1)
scene.play(view.to(0))  # back to the first stop
P.run(scene)
```

`view.to` takes a declared pair or its index. It travels through intervening stops in order. Time it like any animation: `view.to(1, rate_func=P.linear).at(voice.cue("look closer"))` zooms by the same factor each second. `view.low` and `view.high` are expressions, not numbers Python can read.

Use the same view for `P.Axes(x_range=view, ...)` to keep two scales in step. Either axis can move. A continuous, traceable `ax.plot` (use NumPy or `P.expr`, not `math`) and `ax.get_area(curve)` stop at the plot edges. Move the axes and the curve as one, `P.VGroup(ax, curve)`: a fill under a curve moved off its axes is refused. Dots, labels placed with `next_to` on the point and `LabelColumn` rows follow it and fade as it leaves. For a flight between maps that keeps following the second, give every mark the same `u = P.ValueTracker(0)`: place it at `P.interpolate(ax.c2p(1, v), ruler.n2p(v), u.value)` and play `u.animate.set_value(1)`.

Live ranges are for linear axes and number lines, not planes, log scales, sampled plots, Riemann strips or bars.

## Leave the path of a moving point

`P.TracedPath(dot)` is the line a dot leaves behind. Here a point on the rim of a rolling wheel draws a cycloid:

```python
import palladion as P
from palladion import expr as X

RADIUS, REACH, TURNS = .8, .8, 2

scene = P.Scene(fps=60)
angle = P.ValueTracker(0)
hub = (RADIUS * (angle.value - TURNS * P.PI), 0., 0.)
rim = P.Dot((hub[0] - REACH * X.sin(angle.value), -REACH * X.cos(angle.value), 0.), color="#ffbe68", key="rim")
wheel = P.Circle(RADIUS, color="#55bbdc").move_to(hub)
spoke = P.Line(hub, rim.live.get_center())
ground = P.Line(6.5 * P.LEFT, 6.5 * P.RIGHT).shift(RADIUS * P.DOWN)
trail = P.TracedPath(rim, stroke_color="#ffbe68", stroke_width=4)

scene.add(angle, ground, wheel, spoke, trail, rim)
roll = angle.animate(run_time=4, rate_func=P.linear).set_value(TURNS * P.TAU)
scene.play(roll)
scene.wait(1)
P.run(scene)
```

Now move the point outside the rim, and roll twice as fast: `RADIUS, REACH, TURNS = .8, 1.4, 2` and `run_time=2`. The path becomes a chain of loops that dip below the ground, and still ends under the dot at every frame. No line about the trail changes. The same holds when you add, reorder or replace motions, in `scene.play` or in a tree.

- **When.** It starts where it comes on the scene: `scene.play(P.FadeIn(trail))` later, and the path starts there. `trail.until(roll.end)` stops the drawing and keeps the line, while the dot goes on (`roll.end - .5` stops it half a second earlier). `dissipating_time=.5` keeps only the last half second, for a comet's tail.
- **Of what.** An object (its centre), or a point that follows the scene: `rim.live.get_top()`, `ax.live.i2gp(x.value, g.live)`. A plain `rim.get_center()` is one place, and is refused.
- **On what.** In a group, `P.VGroup(ax, curve, dot, trail)`, moving, scaling or fading the group carries the line, and the next part lands under the dot. On the scene, the line stays where the dot was.
- **Jumps.** A move with `run_time=0`, or a row laid out anew at once, lifts the pen. No line joins the two places. The same for a `MoveAlongPath` that begins somewhere else.

There is one vertex a frame, so a circle run in half a second shows its corners at 30 fps: raise `fps`. The line cannot be undrawn (`Uncreate`) or morphed; fade it out.

## Read a finished layout

A line under a paragraph should follow the visible text, not the column width. Build the column first. If you use `with P.Flex(...) as card:`, leave the block before asking for coordinates: another item can still change the answer while the layout is open.

```python
import palladion as P

scene = P.Scene(fps=30)
words = P.Text("Unroll the rings into a triangle.", font_size=42, key="words")
formula = P.MathTex(r"A = \frac{1}{2}(2\pi r)r = \pi r^2", font_size=54, key="area")
card = P.Flex(words, formula, direction="column", align="stretch",
              width=9.0, gap=.6, key="card")
start = words.get_corner(P.DL) + .15 * P.DOWN
end = words.get_corner(P.DR) + .15 * P.DOWN
rule = P.Line(start, end, color="#55bbdc", stroke_width=4, key="rule")
scene.add(card, rule)
scene.wait(.5)
P.run(scene)
```

Change only `width=9.0` to `width=4.4` and run the script again. The words now take two lines. The rule gets shorter and moves down; the equation moves with the layout. The rule is a snapshot taken when the script runs, not a live attachment. If you edit the layout in the same script, take the measurements **after** that edit.

For a backdrop behind each in-flow item in a static grid, use `for item, box in grid.base_slots():` instead of reading each item separately. This asks for all the slots at once. Each `box` gives the space allotted to the item (`x0`, `y0`, `x1`, `y1`), its local origin (`origin_x`, `origin_y`) and its baseline, all in the container’s coordinates. These are the initial slots, before an item's extra shift or any animation. Items outside the flow have no slot and are omitted.

A fixed `Integer` or `DecimalNumber` takes the space of its arranged digits, including custom spacing and units. Moving a digit before the timeline changes the slot; shifting the whole number offsets it from the slot. Animated digits move over that initial layout. Place a number that follows a tracker beside the container with `next_to`, not in its flow.

### Animate one item of a layout

An item of a `Flex` or a `Grid` is animated like any other object: it turns and grows about its own centre, writes itself, and morphs.

```python
import palladion as P

scene = P.Scene(fps=30)
rule = P.MathTex(r"A = \pi r^2", font_size=60, key="rule")
note = P.Text("The area of a disc", font_size=36, key="note")
dot = P.Dot(color="#ffbe68", key="dot")
card = P.Flex(rule, note, dot, direction="column", align="center", gap=.4, key="card")
scene.play(P.Write(rule), P.FadeIn(note), P.FadeIn(dot))
scene.play(rule.animate.scale(1.2))
scene.play(P.Indicate(note), dot.animate.scale(2))
scene.play(P.TransformMatchingTex(rule, P.MathTex(r"A = \pi (2r)^2", font_size=72).move_to(rule)))
scene.play(card.animate.shift(2 * P.LEFT))
P.run(scene)
```

- **The other items stay where they are.** The container is laid out once, from its items as they stand before the first play, so an item that grows can reach its neighbours. Leave room for it in `gap`, or open the room in the same play: `scene.play(rule.animate.scale(1.5), card.animate.layout(gap=.8))`.
- A size given before the timeline (`rule.scale(1.2)` with no `.animate`) does change the layout.
- After an item is morphed, `card` still moves, turns, sizes and fades whole, with the new shape in place of the old. The new shape has no slot, so play a pose of the container (`card.animate.layout(...)`, `.add(...)`, `.reorder(...)`) before the morph.
- `item.copy()` stands where the item is drawn. Put in another container, it takes its slot there.

## Replace a member, then move the group

Here a square becomes a circle. The upward move is written against the **pair**, not the circle. Change the replacement's duration from 1 to 1.17 seconds: the move starts at frame 35 instead of 30 and still takes the circle and triangle with it. The old square stays off screen.

```python
import palladion as P

scene = P.Scene(fps=30)
square = P.Square(key="square").shift(2 * P.LEFT)
triangle = P.Triangle(key="triangle").shift(2 * P.RIGHT)
pair = P.VGroup(square, triangle)
circle = P.Circle(key="circle").move_to(square)
scene.add(pair)

swap = P.ReplacementTransform(square, circle, run_time=1)
rise = pair.animate.shift(P.UP)
scene.timeline = P.Sequential(swap, rise)
P.run(scene)
```

If the two actions live in separate branches, `P.Parallel(swap, rise.at(swap.end))` expresses the same dependency. Tie the move to the end of the replacement instead of copying its duration into a wait.

Use `Sequential` for actions with their own durations. `Succession` gives the members one shared progress clock. A morph that needs its own interval may refuse that clock when a member spans a fractional number of frames. Switching to `Sequential` lets each action solve independently.

## Choose when a value is read

- **As authored:** `.base` ignores timeline edits. A static square's base center is a number vector. In the parabola example `point.base.get_center()` still contains expressions because the point was defined in terms of a tracker. It is not a snapshot of frame zero. A plain read after a play may instead describe a pose the earlier plays left. If the builder cannot prove that pose, it will not guess it.
- **At every frame:** use expressions such as `x.value`, the `.live` view or an attachment such as `label.always.next_to(...)`. A path parameter, distance along a path and the end of a partial reveal are different things. Use `curve.reveal_tip` for a marker that follows the ink as it appears.
- **At a particular cut:** give a separate tracker an instant assignment at that cut. [The tangent shot](../examples/live_tangent/scene.py) captures a coefficient for a comparison curve. Its moving point and tangent keep reading the live curve; the comparison no longer changes.

A live number can itself move: `clock = P.DecimalNumber(P.expr.time(), value_range=(0, 4))`, then `scene.add(clock)` and `scene.play(clock.animate.shift(P.RIGHT))`. To place a marker **once** at the end of that move, use `scene.play(marker.animate(run_time=0).next_to(clock, P.UP))` with a marker already in the scene. To keep it **following**, use `scene.play(P.Add(P.Dot(clock.live.get_center() + P.DOWN)))`. A plain `clock.get_center()` after the move cannot give you a frozen copy of a changing number.

### Move a live object

A shift, scale, stretch or turn stays in effect. The tracker keeps moving the object in its new place, even while the animation plays. For example:

```python
x = P.ValueTracker(1)
dot = P.Dot((x.value, 0, 0))
scene.add(x, dot)
scene.play(dot.animate.shift(P.UP))
scene.play(P.Rotate(dot, P.PI / 2, about_point=P.ORIGIN))
scene.play(x.animate.set_value(3))  # from (-1, 1) to (-1, 3)
```

Scale or turn a single object about its own centre and the centre travels with it. An arrow, a table or a pair of axes is one object too. A `VGroup` is not, even of one member: it uses one pivot, taken when the play starts.

An attachment such as `label.always.next_to(dot)` already follows the dot: a group move that includes both moves it once. So does each coordinate by itself. In a group with its dot, `P.Dot((dot.live.get_x(), -1, 0))` takes x from the dot and is moved in y. A turn cannot take such a pair apart and is refused: turn the group without that object, or let it follow in both directions. For an accent that comes back, use `P.Indicate(dot)` or `dot.animate(rate_func=P.there_and_back).shift(P.UP)`.

To **replace** a live position, use `dot.animate.move_to(point)`. The dot stays at the destination instead of returning to the tracker. So do `next_to` and `to_corner`; `set_x` replaces just x, `to_edge(P.UP)` just y. In a chain, edits apply as written: after `dot.animate.set_x(3).rotate(P.PI / 2, about_point=P.ORIGIN)` y stays at 3 and x still follows the tracker. Move a group with `move_to` and its members keep their individual bindings.

`put_start_and_end_on` sets the ends of a line drawn between fixed points, `P.Line(a, b).shift((x.value, 0, 0))`. A line whose ends are themselves expressions refuses it: animate what the ends follow. Omit `suspend_mobject_updating` for these rules: an explicit hold (`True`) gives the binding back at the cut (so with `run_time=0` nothing moves), and `False` lets the binding take precedence over a position change.

## Follow a plot by its input

Use the graph itself when the question is “what is drawn at this x?”:

```python
ax = P.Axes(x_range=(0, 2), y_range=(0, 4), tips=False)
x = P.ValueTracker(.5)
g = ax.plot(lambda t: t*t, samples=3)
marker = P.Dot(ax.i2gp(x.value, g))
strips = ax.get_riemann_rectangles(g, x_range=(0., x.value), count=4,
                                   input_sample_type="right")
```

At x = .5 the marker is halfway from (0, 0) to (1, 1): **y = .5**.
Omit `samples=3` and the formula gives **y = .25**. Use `ax.i2gc(x.value, g)`
for the data coordinates, `ax.i2gp(x.value, g)` for a point on the plot’s axes.
These read the captured graph; rebinding a name in the original Python function
does not change the curve. A plain input query uses the axes at the script
line. A transform applied to the graph alone is not part of that conversion.

For a marker that moves with the whole plot, use the live view:

```python
plot = P.VGroup(ax, g)
dot = P.Dot(ax.live.i2gp(x.value, g.live))
scene.add(x, plot, dot)
scene.play(plot.animate.shift(P.UP))
```

Live plot attachments carry the original axes through the graph's world
transform. Move the axes and graph together. A `Transform(g, h)` morphs
drawings, not data: after it, query `h`. For continuous changes to a formula,
animate a tracker inside one plot instead. In an animation target,
`at_start(ax).i2gp(x, at_start(g))` captures the graph's frame and tracker
reads together; a separately supplied input `x` keeps its own binding.
Absolute scene time cannot be captured this way. Drive the plot with a
tracker instead.

Secant labels stay upright. Fixed labels shrink to fit the actual leg
lengths, even on turned axes. Live labels keep the size you give them
and follow their legs, so a shrinking interval doesn't shrink the text.

For parametric and polar plots, the input is the parameter or angle.
With `samples=`, `i2gp` follows the straight chords, as do dashes and
`point_from_proportion` (which measures distance, not parameter).
A polar `i2gc` returns the signed radius interpolated between samples;
the chord between two rays need not lie on the ray at the given angle.
A fill under a path takes parameter bounds and projects each endpoint
to the axis at its actual x. Strips and fills between graphs instead
need a shared x: use `ax.plot` unless the parameter is itself x.

Use `count` for a fixed number of strips whose shared edges move. Use `dx`
for a fixed step over a fixed range. Its final strip can be shorter, and
`width_scale_factor=1` removes the small paint overlap without changing any
sample. A fixed cell crossing a declared gap is refused. A moving cell's
paint is clipped to the continuous piece containing its sample on each
edge graph; if the sample lands in the gap, the cell disappears.
[The right-sum example](../examples/foundation_seams/strips.py)
moves the interval and compares 4, 8 and 100 strips. Its `--late` edit
moves the guide reveal without retiming the sums.

`get_area` makes a fill. `plot_antiderivative_graph` plots a numerical
integral from zero using your requested number of trapezoid points.
Keep the interval inside one continuous piece. An integral cannot skip a
gap just because none of its trapezoid vertices fall in it.

### Leave part of the domain out

For a function defined on two intervals, keep one graph:

```python
g = ax.plot(lambda x: x*x, x_range=(0, 2), discontinuities=[1], dt=.25)
left = ax.get_area(g, x_range=(0, .75))
right = ax.get_area(g, x_range=(1.25, 2))
```

Here the graph ends at .75 and resumes at 1.25. Both endpoints are included.
The same cuts apply to a changing formula and to its derivative. A fixed
`ax.i2gp(1, g)` raises instead of inventing a point; a live input inside the
gap gives nonfinite coordinates. For a marker following the **drawn end**,
use `g.reveal_tip.point` on a traced graph: when a trim lands in the gap
the pen stays at the preceding endpoint in drawing order.

Each cut removes the interval from `t - dt` to `t + dt` in the same units
as the range, **before** axis scaling. On a base-10 log axis those are
exponents. Overlapping holes combine; one at a range end shortens it.
Use a positive, representable `dt` and fixed range ends. For a moving
fill on a disconnected domain, plot and fill each piece separately.

## Keep the observations when a filter changes

When you filter a grid, key each mark by the observation, not by its position. Here each ordered roll of two independent fair dice has its own label. The first die determines the column. Fade the excluded rolls **before** moving the survivors so a moving pair never passes through a discarded one.

```python
import palladion as P

threshold = 10  # 3 to 12; try 8
faces = range(1, 7)
scene = P.Scene(fps=30)
question = P.Text(f"Two fair dice: sum at least {threshold}", font_size=43).shift(3 * P.UP)
scene.add(question)
pairs = {}
for a in faces:
    for b in faces:
        pairs[a, b] = P.Text(f"({a}, {b})", font_size=30, key=f"roll_{a}_{b}")
dx = max(pair.width for pair in pairs.values()) + .6
dy = max(pair.height for pair in pairs.values()) + .4
for (a, b), pair in pairs.items():
    pair.move_to(((a - 3.5)*dx, (3.5 - b)*dy, 0))
scene.add(*pairs.values())
scene.wait(1)

keep = {(a, b) for a, b in pairs if a + b >= threshold}
excluded = [item for roll, item in pairs.items() if roll not in keep]
scene.play(P.FadeOut(*excluded, run_time=.5))

columns = [[pairs[a, b] for b in faces if (a, b) in keep] for a in faces]
columns = [col for col in columns if col]
moves = []
for i, col in enumerate(columns):
    x = (i - (len(columns) - 1)/2) * dx
    for j, item in enumerate(col):
        y = ((len(col) - 1)/2 - j) * dy
        moves.append(item.animate(run_time=1.2).move_to((x, y, 0)))
scene.play(*moves)
answer = P.Text(f"{len(keep)} out of 36", font_size=43).shift(3 * P.DOWN)
scene.play(P.FadeIn(answer, run_time=.4))
scene.wait(1.5)
P.run(scene)
```

Change only `threshold` from 10 to 8. Six surviving rolls in three columns become fifteen in five. Watch `(5, 5)`: it stays visible as its column moves. The number of occupied columns determines the first column’s x coordinate. Each column’s length determines its own top y coordinate. No new labels are needed for the survivors.

Why don’t they cross? Different columns stay ordered horizontally. In a column, the second die stays ordered vertically. Every pair moves along a straight line with the same easing and duration, so the gap on the separating axis stays between its starting and ending values. Stagger those moves, change the label widths or wrap the rolls into new columns and you need to check the paths again.

## Move a vertex without redrawing its links

In `Graph`, `DiGraph` and `Flowchart`, links follow the vertex body. Move the label with it if you want both to travel:

```python
from palladion.chart import Flowchart

f = Flowchart({"A": ["B"], "B": []})
scene.add(f)
scene.play(P.VGroup(f.vertices["B"], f.labels["B"]).animate.shift(2 * P.RIGHT))
```

Straight links stop at the moving outline, including when you stretch a circle into an ellipse. Layered links carry each port and its last bend with the box. They **do not** search for a new route around obstacles; check the crossings after the move. The arrowhead stays at the destination, even if you reveal the shaft separately with `Create`.

Once a vertex moves independently, its links and tips are drawn from the vertex placements. Don’t read their points, box or length in Python, or copy an individual moving mark. A plain read such as `edge.get_end()` is refused, including after a shift before the first play. A live point read such as `edge.live.get_end()` also requires fixed geometry. Read the vertex instead, or follow the link’s **live box** with `label.always.next_to(edge)` or `P.Dot(edge.live.get_center())`.

**Placement only.** A shift during `FadeIn` or `FadeOut` moves the links too. If you change a vertex’s outline to another shape or use it in a morph (`Transform`, `ReplacementTransform`, `TransformFromCopy`, `TransformMatchingShapes` or `FadeTransform`, including through a group or the whole chart), its links keep their authored paths for the entire scene. This includes moves before or after the transform. To move a vertex and keep it connected, use `.animate.move_to(...)` instead of transforming it into a translated copy.

A chart in `Flex` or `Grid` keeps its fixed routes during vertex animations: layout measures the very paths it draws. Put the chart outside the container if you need the links to move independently. A link used to drive one of its own endpoints also stays fixed rather than feeding its own position back into the move.

## Review the motion

When reviewing a revision, check the mathematics at the cuts, the movement between them and the identity of what persists. A reference movie can help with spacing and rhythm. The equation, timing and intended relationships tell you whether this shot is right.

## Review the whole film

Run `tools/env python3 scene.py --storyboard --strict`. It renders one still for each picture the scene comes to rest in, so the number of pages depends on the scene, not on its length alone. Whatever rests for a second or longer is in some still, an equation that comes and goes included; what is there for less may be in none.

- **`<stem>.storyboard.<page>.png`**: the stills, twelve a page, each numbered with its frame and time. Open every page. Contrast, clutter and whether the picture says what the narration says are yours to judge; nothing measures them.
- **`<stem>.storyboard.md`**: for each still, the words spoken since the last one, the texts that came and those that went. Read it against the script: a wrong digit, a label left from the step before and a formula that arrives after its sentence show up here. Below it is every action with its source line, the word it is pinned to, or else the action whose end or start holds it. To go from something wrong on screen to the line that made it, find the frame there.
- **`<stem>.lint.json`**, and the lines printed: text printed over text, a line through letters, text past the frame's edge, a narration's silence over a still picture, things never seen, and an element that stands somewhere else from one frame to the next with no motion between. Lint looks at the whole film, between the stills too.

A finding can be what you meant. Say so where the script makes the element, with the reason, and `--strict` lets it through:

```python
needle = P.Line(hub, tip, key="needle")
one = P.MathTex("1", key="one")  # lint: ok TEXT_STRUCK the needle comes to rest on its numeral
```

The comment accepts one finding at that statement. Where a statement makes many elements, name the one you mean by words of the message: `# lint: ok TEXT_STRUCK[mark12] why`. A comment that no longer accepts anything is itself reported.

The stills do not show motion. For a movement, take its frames from the table of actions and run `tools/env python3 scene.py --strip 832-870`: `<stem>.strip.png` holds at most twelve even frames of that run, the first and the last among them, each with its frame and time. An element that jumps, lags behind what it belongs to or passes through a label shows there. Then watch the encoded film.
