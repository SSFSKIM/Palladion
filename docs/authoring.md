# Authoring a mathematical shot

You know Manim, and most names are the same here: `Create`, `MathTex`, `VGroup`, `.animate`, `next_to`. What differs is what you type. Say what the picture shows (its data, its cases, which part of the frame each thing gets, what depends on what), and positions, sizes, ranges and times follow. A change then costs the line that changed. When the scenes of authors new to the library were changed, 149 lines had to be repaired. For 130 of them a form in this guide would have followed by itself: they had typed positions, sizes, ranges and times as in Manim, or written each case out by hand.

Save this as `scene.py`:

```python
import palladion as P

TITLE = "Where is this curve flat?"
FLAT, LOW, HIGH = (-1, 1), -2.2, 2.2          # where the slope is 0, and how far to draw

def f(x):
    return x**3 - 3*x

def kind(c):
    return ("a minimum", P.GREEN) if f(c + .01) > f(c) else ("a maximum", P.ORANGE)

scene = P.Scene(fps=30)
page = P.Grid(width=13, height=7, columns=("1fr", 5), rows=(1, "1fr"), column_gap=.6,
              areas=["title title",
                     "plot  facts"])
title = page.area("title").place(P.Text(TITLE, font_size=44))
ax = P.Axes(x_range=(LOW, HIGH), y_range=P.data_range(f, over=(LOW, HIGH)), within=page.area("plot"),
            numbers=True, cross_at=("low", "low"))
curve = ax.plot(f, color=P.BLUE)
x = P.ValueTracker(LOW)
walker = P.Dot(ax.i2gp(x.value, curve), color=P.YELLOW, z_index=1)      # on the curve wherever x is

marks, facts = {}, {}
for c in FLAT:
    words, color = kind(c)
    marks[c] = P.Line(ax.c2p(c - .5, f(c)), ax.c2p(c + .5, f(c)), color=color, stroke_width=8)
    facts[c] = P.MathTex(rf"f({c}) = {f(c):g}\text{{, {words}}}", font_size=40, color=color)
page.area("facts").place(P.Flex(*facts.values(), direction="column", gap=.4))

scene.add(title, ax, curve, walker)
for c in FLAT:
    walk = x.animate.set_value(c)
    scene.play(walk, P.FadeIn(marks[c], facts[c]).at(walk.end))
scene.play(x.animate.set_value(HIGH))
scene.wait(1)
P.run(scene)
```

Now ask the same of another curve. Two lines change:

```python
FLAT, LOW, HIGH = (-2, 0, 2), -3, 3

def f(x):
    return x**4/4 - 2*x**2 + 1
```

The axes take new ranges and steps, and a third point gets its mark, its colour, its line of text and its stop on the walk.

## What to write in place of what

| As in Manim | Here | What then follows |
|---|---|---|
| `mob.move_to((4.9, -1.8, 0))`, `to_corner`, `scale(.8)` until it fits | `page.area("note").place(mob)` | place, line breaks, type size |
| `Axes(y_range=[-6, 6, 2], x_length=7)`, then `shift` | `P.Axes(y_range=P.data_range(f, over=(0, 3)), within=page.area("plot"), numbers=True)` | ranges, steps, lengths, room for the numbers |
| like things written out one by one | a dict of cases and one loop, or a function of the case | one case more, or fewer |
| `MathTex("7.5")`, worked out on paper | `P.MathTex(f"{sum(payouts)/len(payouts):g}")` | every number that depends on the data |
| `wait(2.3)`, or a list of clock times | `.at(voice.cue("the area"))`, `.at(walk.end)`, `.until(...)` | the times |
| `always_redraw`, most updaters | `x.value` where the number would stand; `label.always.next_to(dot, P.UP)` | all that depends on `x` |
| `label.next_to(dot)` or `next_to(curve)`, nudged until clear | `P.CurveLabels`, `P.LabelColumn` | labels apart and off the curves |
| a person, an animal, a plant built of spheres or from numpy | `P.Figure("nurse")`, `P.Model("fern")`, by a name that `python3 -m palladion.library` lists | a body that acts, a leaf that looks grown |

**Someone or something in the picture that grew, or was sculpted or sewn?** Before you build it, look at what is ready: `tools/env python3 -m palladion.library` lists it by name and writes one picture of all of it, whose path it prints. What isn't there yet is [made from words](#people-creatures-and-things-by-what-they-are).

`next_to` is right for a short label on the thing it names. For anything with a sentence in it, or that must miss something else, it is not: it goes wherever its neighbour is, over the edge too.

Start with a `ValueTracker` even where `Rotating` or `MoveAlongPath` would do. The next request is usually an arc, a number or a label that depends on the same motion. What else there is, by what you want to do, is [listed at the end](#what-there-is).

**Run it.** From a checkout with the release tools built, `tools/env python3 scene.py --encode --lint --out preview` writes `preview/scene.mp4`, and with a narration its captions, `scene.vtt`. The finished video is made with `--preset master-4k`, in 10 bits, so slow gradients show no bands; `--preset master-1080p` is the quick form. On a Mac, `--encode --sink x264` makes the preview of a flat scene sooner: H.264 made on the processor, where the Mac's hardware encoder would be what everything waits for. Five minutes of flat mathematics take about 15 s in 1080p on an NVIDIA L4, lit 3D five to ten minutes, and 4K two to three times as long ([figures](../perf/c11/README.md)). `--bits 8` makes one for a player that can't show HEVC Main 10. `--output-transform` with `Rec.709`, `"Display P3"` or `PQ` (HDR10) makes the video, but no still, for a place that asks for that instead of sRGB: the same colours, in other samples. In `PQ` a lit 3D scene opens up as well: what is brighter than a middle grey stands higher, lamps and glints up to 1,000 nits. While you are changing a scene, `tools/env build/release/bin/palladion preview scene.py --at 1.5` writes the full-size frame at 1.5 s, `scene.out/scene.frame.png`, before it builds the rest of the scene, then a contact sheet (`--no-sheet` leaves it out). An error elsewhere in the scene comes after the picture. It takes every other flag of the script too and starts in a Python that is already up, so it is there in half the time: `palladion preview scene.py --strip 240-420 --lint` for twelve frames of a motion, `palladion preview scene.py --rehearse --storyboard --strict` for every picture the scene settles into. A script that plays nothing is a picture, `--at 0`; `scene.wait(1)` makes a film of it.

**Waiting for a graphics card?** Build without one, `tools/env python3 scene.py` (`--build` is the default). With the same blob store, one short job on the card can draw from the package without running Python again:

```sh
p=scene.out/scene.pldn
tools/env build/release/bin/palladion sheet "$p" --out sheet.png
tools/env build/release/bin/palladion render "$p" --frames 0,12,20-24 --out stills  # raw frames and frames.json
tools/env build/release/bin/palladion master "$p" --preset master-1080p --out scene.mp4
```

A video that says that some of its frames "were drawn on the processor, not on the graphics card" is correct, but those frames take many times longer. Most often an imported drawing has a soft shade made of hundreds of shapes stacked in one place: a gradient, or one shape with `set_blur`, in place of the stack is fast again.

The finished video (a `master` preset) has motion blur in every frame with 3D in it, or with a drawing [in the world](#a-drawn-scene-with-depth), by a film camera's shutter, 180 degrees; frames of flat 2D alone are sharp, and so is all that the other commands and presets write. On a Mac each such frame is made as the mean of eight pictures, which takes about nine times as long as a sharp one and up to about twice its memory: where a frame has no room for that, the whole video is drawn sharp, and the command says how much was needed and which smaller size should do (`DRAWN_SHARP`). What is very fast or thin can show there as a few copies side by side; on Linux it is one streak. `--shutter-angle 180` gives any of these commands motion blur of that shutter length, in degrees: 360 is the whole frame. `--shutter-steps 1` is no blur anywhere, and `--shutter-steps N` a certain number of plain steps.

On Linux most frames with motion blur are drawn from two pictures. One in which something moves is drawn as eight, which can take several times as long, where a flat drawing with an outline, a gradient or an effect stands in 3D with something in the air (a `P.Haze`, a `P.Cloud`, a glow or a cone of light), where a cut moves through something transparent or that changes its shape, where a large thing spins very fast, and where a light changes while flat drawing over the 3D changes too. The command then says which frames, for what in the script, and what helps (`BLUR_IN_STEPS`). Keep such things to the shots that need them, and look at the film with `--shutter-steps 1` until the motion is right: a frame without blur is one picture.

Where a frame is sharp, the edges of solids are drawn by four samples a pixel, in videos and pictures alike. On Linux `--edges every` draws them by how much of each pixel every surface has, so a thin rim or spoke is whole (`areas`: only the edges that can be seen): for a still, or a final sharp video with clean mathematics in 3D, which then takes about half to two thirds as long again. Leave it out where something bright shines with a glow or where glass, a card or a layer in the world ends over a bright edge: such edges can still come out too dark or too light.

`P.Scene(look="vivid")` says how the light on 3D surfaces becomes colour: `film`, the default, has contrast; `vivid` keeps a surface close to the colour you gave it; `soft` is low in contrast, as 3D was drawn before there were looks. A strong colour that carries a meaning, blood or a coded part, stays itself in strong light in `film` and in `vivid`; in `soft` it goes pale. In `film` the orange of skin and firelight turns golden as it brightens. Flat 2D colours are the same in all three. `P.Film(..., look=)` is for every scene of a film that states none, and `--look` on any of these commands shows them all in one look, whatever they state.

## Small scenes too

Ten lines of shapes gain as much. The rows of this page are its cases, and what moves is drawn between the ends of something that was placed:

```python
import palladion as P

INDEX = {"vacuum": (1, "#ffd166"), "water": (1.33, "#5cb8ff")}      # how much slower light is, and a colour

scene = P.Scene(fps=30)
page = P.Grid(width=13, height=5, columns=(2.4, "1fr"), areas=[f"{name}Name {name}" for name in INDEX])
run = P.ValueTracker(0)                                               # how far light has gone in a vacuum
for name, (n, color) in INDEX.items():
    area = page.area(name)
    strip = area.place(P.Rectangle(width=area.width, height=.6, color=color), align=P.LEFT)
    start = strip.get_left()
    here = P.interpolate(start, strip.get_right(), run.value / n)
    scene.add(page.area(name + "Name").place(P.Text(name, font_size=36, color=color), align=P.LEFT),
              strip, P.Line(start, here, color=color, stroke_width=8), P.Dot(here, radius=.15))
scene.play(run.animate(run_time=3, rate_func=P.linear).set_value(1))
scene.wait(1)
P.run(scene)
```

Add `"glass": (1.5, "#74e0b8")` to `INDEX`: the page has three rows, and a third light arrives last. To show the race twice, or once large and once small, make the loop a function of the page.

## Plan the frame for the whole film

- **`page.area(name)`** is a rectangle, usable before anything is in it; the page itself is never added. Columns and rows are lengths, shares (`"1fr"`) or a count of equal ones, and `columns=` may be left out where `areas` says how many. `"."` is an empty cell. An area's `x0`, `y0`, `x1`, `y1`, `width` and `height` are numbers to draw with.
- **`area.place(mob)`** fits and returns the object, which is then yours to animate. A text breaks into lines, an equation at its relations (`breaks=["= c"]` says where, `breaks=False` not at all), then the type gets smaller, down to 85%; if that is not enough the build stops and says by how much. `align=P.ORIGIN` puts it in the middle. A drawing or a group is made smaller whole.
- **Place every form that will stand in one area**: `short, long = (area.place(P.MathTex(t)) for t in ...)`, then `P.TransformMatchingTex(short, long)`. They share one type size, and the build says so if the long one does not fit.
- **Several texts are a `Flex`**: `area.place(P.Flex(first, second, direction="column", gap=.3))`. It breaks each in the width there is. Every item is still shown and animated by itself.
- **A second picture gets a second `P.Grid`.** A page is only rectangles, so two may cover each other; what is on screen together must not. To move a picture into an area of the next page, `race.animate.place_in(small)`: what `small.place(race)` does, with its `align=`, in motion; `race.animate.place_in(first)` brings it back to its size. One with type in it says how small that may get, `page.area("small", type_scale=.4)`.
- **An area divides further:** `left, right = page.area("facts").columns(("1fr", 4), gap=.3)`, and `rows(len(CASES), gap=.3)` for cases that share its height.
- **A free part of a plot is an area too**, `P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(9, 5)[:2])`, in the data's units and not a gap you measured. On axes with a `LiveRange` it stays where it was made.
- **Axes** made `within=` an area leave room for their own numbers and `names=("year", "dollars")`. Draw on them only through `ax.plot`, `ax.c2p` and the like. `cross_at=("low", "low")` puts the lines at the left and bottom, off the curve. `P.data_range(..., headroom=.15)` leaves room for labels over the data, `margin=.15` over and under them.

## Tie the times

In one `scene.play`, actions start together, and the next play starts when the last of them ends. `.at(walk.end)` starts one when another ends, `walk.end - .4` a little sooner, and `P.FadeIn(note).delay(.8)` .8 s after the play begins. Things in one `P.Sequential(...)` follow one another; there `.delay(.8)` is a pause before one, and `.delay(-.3)` starts it while the one before still has .3 s to go. `intro = scene.play(...)` keeps a play to go by later, `.at(intro.end + 5)`. If you know only how long a pause is, type the pause, `scene.wait(2.5)` or a delay, not the clock: `.at(8)` is 8 s from the scene's start, and stays there when something is put in before it.

For a score to reuse, set `scene.timeline = P.Sequential(P.Parallel(...), P.Wait(.5))` instead of calling `play`; a scene uses one or the other.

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

Rewrite either sentence and every action moves with its word. Watch the scene with `--rehearse --encode`, which writes `scene.rehearsal.mp4`, before buying the speech, and again after rewriting a sentence: words get estimated times, to about an eighth of the narration's length, and the video is silent. A sentence already recorded keeps its real times. Without the flag, a scene whose speech is not bound stops before building. Then `palladion-materializer run scene.py` buys the sentences that have no recording yet (of a film's script, those of all its scenes, or with `--scene NAME` of one) and keeps them in `scene.lock/` beside the script; a sentence you leave as it is is never bought twice.

- **Late.** If an earlier action still plays, `.at(...)` waits for it, up to half a second, and warns at the line that slipped. `late=0` asks for the moment exactly, `late=1` allows a second. Nothing goes early.
- **Between two words.** `x.animate(run_time=(2, 12)).set_value(1).at(cue).until(later_cue)` lasts as long as the voice takes, from 2 to 12 s; without such a pair it lasts 1 s, and `.until` is refused. An `AnimationGroup` or a `LaggedStart` takes the pair for the whole of it, `P.LaggedStart(..., run_time=(2, 12)).until(later_cue)`, and not for one action in it: write that one beside it in the play, or in a `Sequential`. In a `Sequential`, `.at` waits by itself; an action with only `.until(cue)` needs a `P.Hold()` before it.
- **A phrase said twice.** `voice.cue("the area", 2)` is the second place. Without a number it is the first, with a warning that shows both. In a loop over cases the cue comes from the case: `voice.cue(f"{n} people")`.
- **Actions on one object may overlap.** Two shifts add up, a figure goes on turning while it walks, and a move to a place ends there whatever else runs. Of two that change one colour, opacity or value, the later goes on from where the first is, and what comes back while it leaves stays. What two actions can't do together is refused at its line: put one after the other, in one `Sequential` or by `.at(first.end)`.
- **A sound effect** is `scene.add_sound("knock.wav", at=knock.end, gain=-6)`, the gain in decibels. Nothing waits for it.
- **Which equation is on screen.** `TransformMatchingTex(a, b)` and `Transform(a, b)` keep `a`, now looking like `b`: rewrite and fade `a`. `ReplacementTransform(a, b)` leaves `b`. While `a` turns into `b` it can be moved, turned and painted, and a second `Transform` of it may begin. Two drawings not made of matching parts go [as one shape](#one-drawing-into-another).
- **After a play**, a plain read such as `dot.get_center()` or `note.next_to(dot)` answers where the plays so far left the object, so later parts can be made and placed between plays. A plain line acts at that moment: `scene.add(mark)`, `note.set_color(P.RED)`, `x.set_value(3)`. Within a play the same is written `P.Do(note.set_color, P.RED).at(cue)`.

## Name each curve beside itself

`P.CurveLabels({curve: label}, within=ax)` puts every label beside its own curve and off the other curves, the other labels and the axes. The number has its own area, which keeps room for the widest value it can show.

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
count = page.area("count").place(P.Readout("left ", left), align=P.RIGHT)

scene.add(ax, *curves.values(), count)
scene.play(u.animate(run_time=2, rate_func=P.linear).set_value(1))
scene.play(P.FadeIn(names))
scene.wait(1)
P.run(scene)
```

Add the rates 3 and 4, and draw the curves only to `set_value(.6)`: three names now stand past the ends of their curves, and the last, whose end is too close to its neighbour's, further back.

- A label stands near the end of its curve, or at the top of one that rises and comes down. `at="start"`, `"end"`, `"crest"` or a share of the length, and `side=P.UP`, say it yourself, for all or by curve: `at={curves[5]: .3}`. `clear_of=[arrow, note]` names what else to keep off.
- `names[curve]` is one label. Move the plot as one: `P.VGroup(ax, *curves.values(), names)`. A curve that bends under its label stops the build. A dot that slides keeps its label at its side, and off everything wherever it stops; on a `LiveRange` the label leaves with it. Make such labels before the first play. The name of a curve on a `LiveRange` is made after the play that sets the view, and faded out before the next.
- **Marks, not curves:** `P.LabelColumn({dot: label}, within=page.area("ends"))` puts labels in a column beside their marks, apart from each other, with a line back where one had to move, also while the marks move. `side=P.DOWN` names blocks from below. `labels[dot]` is one label with its line. The column keeps room for all its labels, so labels of another moment go in another column.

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

For the edit, ask about something rare and ask more people: `TRUTH, NEAR, SIZES = .04, .02, (25, 100, 400)`. The axis now runs from 0% to 20%, numbered at the bars of the smallest poll.

- `ax.plot_bars` takes a dict by place, `{0: .2, 1: .5}`, or by name, `{"walk": 12, "bus": 7}`; a list with `at=[...]`; or a function with `at=range(11)`. It may fill only some of the places of `P.bar_range`. A value may be an expression of trackers, on an axis whose range you give.
- `P.bar_range(values)` is the axis for them; `trim=.002` leaves off the tails. Where names come and go, give every set, `P.bar_range([before, after])`.
- `bars[3]` is one bar, `bars.select(test)` a group, `bars.top(3)` the point for an arrow. `bars.get_bar_labels()` writes the values over the bars; leave them room with `P.data_range(values, zero=True, headroom=.15)`.
- `P.ReplacementTransform(bars, ax.plot_bars(others))` changes the data. Where the number of bars changes, fade the old numbers out and the new ones in.
- `P.aligned_axes(areas, ...)` lines up plots, one above another or side by side. A list gives each plot its own value of a keyword; `one_scale=True` gives them one unit; `P.aligned_axes(page.area("plots"), y_range=[r1, r2], one_scale="y")` shares one area out by the ranges, a unit of y as long in every plot.

**Counting people:** `P.Crowd` draws "9 of 1,000" as marks, by group. Change the counts and nothing else.

```python
people = P.Crowd({"ill": {"positive": 9, "negative": 1}, "well": {"positive": 99, "negative": 891}}, within=page.area("field"))
scene.play(P.FadeIn(people))
scene.play(people["ill"].animate.set_color(P.RED))
scene.play(people.split())                                         # the ill apart from the well
scene.play(people.split("ill", "well"))                            # in each, the positive from the negative
move = people.gather("positive", within=page.area("blocks"))       # 9 beside 99, larger; the others leave
scene.play(move, P.FadeIn(P.Text("ill").next_to(move.target["ill"], P.DOWN)))
```

Make its actions in the order they play. [One film with it](../examples/positive_test/scene.py).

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
scene.play(view.to((.24, .38)))
scene.wait(1)
scene.play(view.to(0))  # back to the first stop
P.run(scene)
```

`view.to` takes a declared pair or its index, and is timed like any animation. `P.Axes(x_range=view, ...)` keeps its curves (`ax.plot`, written with NumPy or `P.expr`, not `math`), fills and marks on it, and chooses its own numbers, unless every stop gives its step, `P.LiveRange((0, 8, 2), (3, 6, 1))`. A `LiveRange` is for linear axes and number lines, not for planes, log scales, bars, Riemann strips or plots with `samples=`. To enlarge everything, type too, move the camera: `scene.camera.frame.animate.set(width=6).move_to(dot)`.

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

scene.add(ground, wheel, spoke, trail, rim)
roll = angle.animate(run_time=4, rate_func=P.linear).set_value(TURNS * P.TAU)
scene.play(roll)
scene.wait(1)
P.run(scene)
```

Move the point outside the rim and roll twice as fast: `RADIUS, REACH, TURNS = .8, 1.4, 2` and `run_time=2`. The path becomes a chain of loops, and still ends under the dot at every frame.

- It starts where it comes on the scene; `trail.until(roll.end)` stops it while the dot goes on. `dissipating_time=.5` keeps only the last half second.
- It follows an object, or a point that follows the scene: `rim.live.get_top()`. A plain `rim.get_center()` is one place, and is refused.
- In a group, `P.VGroup(ax, curve, dot, trail)`, the line moves with the group. A move with `run_time=0` lifts the pen.
- It has one point a frame: raise `fps` for a fast circle. Fade it out; it cannot be undrawn or morphed.

## Lay out several things

`P.Flex` is a row or a column, `P.Grid` a table of cells; `align="baseline"` sets words and equations on one line, in `next_to` and `arrange` too. Finish the layout, then measure it:

```python
card = P.Flex(words, formula, direction="column", width=4.4, gap=.6)
rule = P.Underline(words)                       # under the text as it broke
```

- An item is shown, morphed and animated by itself (`P.FadeIn(words)`, `P.Add(words)` in a play). It cannot be given to `scene.add` alone.
- **The others stay where they are** when an item grows. Leave room in `gap`, or open it in the same play: `scene.play(words.animate.scale(1.5), card.animate.layout(gap=.8))`. After an item is morphed, `card` still moves, sizes and fades whole, but takes no new `layout`, so play that first.
- Each thing given to it is one item, a `VGroup` too: what you arranged stays arranged, and the texts in it keep their lines. `P.Flex(*group)` gives the members one by one, each breaking in the width there is.
- A `P.Readout`, and a changing number with a `value_range`, are items like any other, alone or in a group: each keeps the room of its widest value, so nothing moves as it counts. The room goes with the number when a play moves it. A layout's `padding` belongs to its box (`get_center()`, `P.SurroundingRectangle(card)`, `area.place(card)`), not to what `.live`, `.always` and `.animate` go by. Anything else that follows a value goes beside the finished layout, placed by what is in it: `P.Dot(line.get_start() + x.value*P.RIGHT)`.
- Two forms of one thing may share a cell of a `Grid` (`grid.layout(a, area="x")`, and the same for `b`), so that the cell has room for both.

## Values that change

- **At every frame:** the `.value` of a `ValueTracker` (which need not be added to the scene) in a constructor, `P.interpolate(a, b, x.value)`, `dot.live.get_center()`, `label.always.next_to(dot)`. Shapes, arcs, polygons, colours and opacities take such values; Python's `if`, `max` and `math.sin` do not: use `X.where`, `X.maximum` and `X.sin` from `palladion.expr` (`from palladion import expr as X`). `X.smoothstep(1, 3, x)` is 0 up to 1 and 1 from 3 on, as in a shader.
- **Turn, size or place anything by a value**, a group too: `wheel.rotate(-way.value / R)`, `balloon.scale(1 + x.value, about_point=knot)`. A tracker added to a group, `girl.add(wave)`, is copied with it, so `girl.copy()` waves by a tracker of its own, `copy.trackers[0]`.
- **Through values at given seconds:** `P.stops({0: 1, voice.cue("two"): 3, go.end + .5: 5})`, numbers, points or colours. A stop is a second of the scene, a word, or an action's start or end; [a whole shot](#a-shot-of-a-few-seconds) can hang on it.
- **Once, at a moment:** a second tracker set at that moment. `saved.animate(run_time=0).set_value(x.value).at(fade.end)` keeps what `x` was when the fade finished.
- **As the script stands:** a plain `dot.get_center()`. Where the answer would change on screen the build refuses it and names the live form.

**Moving something that follows a value.** A shift, scale or turn stays in effect, and the tracker goes on moving the object in its new place. `move_to`, `next_to` and `to_corner` replace the position it followed; `set_x` replaces only x. What follows something in the same group is moved once, not twice. An object that replaced another belongs to its group: after `swap = P.ReplacementTransform(square, circle)`, `pair.animate.shift(P.UP).at(swap.end)` takes the circle.

**Going along with another thing.** `cup.attach_to(tray)` has the cup go and turn with the tray from that line on, lying to it as it does then; drawn or solid, on a thing or on a part of a figure, `hat.attach_to(girl["head"])`. It joins no group and keeps its colour and its place in the order. Move it, turn it or let a hand take it as if it stood there by itself (in the play that moves the tray too, it goes from where it lay as that began and along with the tray, so `cup.animate.move_to(p)` ends beside `p` then): a line moves it once, and a hand that puts it back on the tray leaves it going along again.

- **What stays upright** is attached so: `glass.attach_to(gimbal, upright=True)`, a bird on a branch, a lantern on its hook. It never turns with what it is on, and where it touches that it stays: a bird's feet are on the same spot of the branch as that sways.
- **What only keeps a distance**, a label, a camera, a light, goes by a place: `label.always.next_to(dot)`, `lamp.move_to(cart.live.get_center() + (0, 0, 2))`. Nothing of a turn follows a place.
- **Its size** goes with what it is on, as if held in place there. What is on a part of a figure, or is ever in a hand, keeps its own; and a copy of that goes along too, where any other copy goes along with nothing.
- `cup.detach()` leaves it where it is. Both are lines between plays, not in `.animate` or `P.Do`.

## Read a plot

`ax.c2p(x, y)` is the map from data to the frame. `ax.i2gp(x.value, curve)` is the point of the drawn curve at `x`, `ax.i2gc` its coordinates; both take values that move. Given one after a play, they read the plot where that play left it and all it follows, its trackers, formula and range, live. For a mark that also moves with the whole plot, read both live: `P.Dot(ax.live.i2gp(x.value, curve.live))`. Move axes, curve and fills together, `P.VGroup(ax, curve, fill)`.

- Change a formula through a tracker inside one plot: `ax.plot(lambda t: k.value*t*t)`. `Transform(g, h)` morphs the drawing, and `g` still answers for the old one.
- `ax.get_area(curve, x_range=(0, x.value))` fills. `ax.get_riemann_rectangles(curve, x_range=(0, x.value), count=4)` keeps the number of strips, `dx=` their width.
- A function in two pieces is one plot: `ax.plot(f, x_range=(0, 2), discontinuities=[1], dt=.25)` leaves out .75 to 1.25. Fill each piece by itself.
- With `samples=n`, reads follow the straight pieces that are drawn, not the formula.
- `PLOT_APPROXIMATE` names a curve that swings faster than it can be drawn, its frames and how far off it may be. End its range before that place, plot its envelope, or accept it as in [the review](#review-the-whole-film). `PLOT_EMPTY` is a curve with no value at all at those frames, as a secant's slope where its step reaches 0: hide it there.

## A drawn scene with depth

Give a drawing a distance and it stands in the world, where one camera travels, focuses and blurs. Nothing changes until the camera moves: lay the picture out flat, as always, then say how far each part is.

```python
import palladion as P

NIGHT, HILL, LEAF, SUIT = "#1b2745", "#31456e", "#0a1020", "#e8b04a"

def tree(x, height):
    trunk = P.Rectangle(width=.3, height=height, fill_color=LEAF, fill_opacity=1, stroke_width=0)
    crown = P.VGroup(*(P.Circle(r, fill_color=LEAF, fill_opacity=1, stroke_width=0).shift(at) for r, at in (
        (1.3, (0, 0, 0)), (1, (-1, -.5, 0)), (.9, (1, -.4, 0)))))
    return P.VGroup(trunk, crown.next_to(trunk, P.UP, buff=-.8)).move_to((x, -.6, 0))

scene = P.Scene()
camera = scene.camera
sky = P.FullScreenRectangle(fill_color=NIGHT, fill_opacity=1, stroke_width=0).scale(1.5).at_distance(200)
moon = P.Circle(.6, fill_color="#fff3c4", fill_opacity=1, stroke_width=0).move_to((3, 2.2, 0)).at_distance(150)
hills = P.Ellipse(20, 5, fill_color=HILL, fill_opacity=1, stroke_width=0).move_to((0, -3, 0)).at_distance(60)
walker = P.VGroup(P.Circle(.22), P.RoundedRectangle(width=.5, height=1, corner_radius=.2).shift(.75*P.DOWN))
walker.set_fill(SUIT, 1).set_stroke(width=0).move_to((.4, -1.2, 0)).at_distance(24)
trees = P.VGroup(tree(-4, 5).at_distance(9), tree(4.5, 5).at_distance(12))
title = P.Text("The walk home").to_edge(P.UP)
name = camera.label(P.Text("Ada", font_size=30), at=walker)

scene.add(sky, moon, hills, walker, *trees, title)
camera.aperture = .2
camera.focus = trees[0]
scene.play(camera.animate(run_time=4).travel(8).set(focus=walker))
scene.play(P.FadeIn(name), walker.animate(run_time=2).move_to_distance(15))
P.run(scene)
```

- **`x.at_distance(d)`** takes any drawing or `VGroup`: one flat picture, `d` units ahead of the camera. What is flat is at 20. The nearer lies over the farther. Draw a background larger than the frame, for the camera will see past its edges.
- **`at_distance` lays a thing there without changing how it looks now; `move_to_distance` walks it there, so it grows or shrinks**: `play(x.animate.move_to_distance(15))`. Every distance is counted from where the camera first stood: after `travel(8)`, what is at 24 is 16 ahead of the lens, `at_distance(24)` written then is 16 ahead too, and what is at 7 is behind it.
- **What has no distance is flat**: a title, a caption, a diagram, over the world and sharp, where it always was. `x.at_distance(None)` makes a thing flat again; after a play it stays where it is seen. `camera.label(words, at=walker)` keeps words beside a far thing as it moves; `camera.project(walker)` is where it is seen, for an arrow.
- **What a thing turns into takes its place**: give the target of a `ReplacementTransform` no distance.
- **What stands in the world faces the camera wherever that goes**, as a card on a stand would: a tree looks the same from all round. A `P.Head` drawn from several sides shows the side you come to, `play(camera.animate(run_time=4).orbit(90*P.DEGREES))`, looks on where it looked, and stays lit from where the lamp is. Its `turn` is still what it does itself, 0 at where the camera stood when it was laid out.
- **`camera.animate.travel(forward, aside, up)`** goes through the world, past what is near. Moves of the camera that overlap go together as an object's do: a travel goes on while the camera turns, and a `set(look_at=...)` ends there. `camera.frame.animate.scale(.5)` zooms the flat things too, and moves in by 10 units: what stands nearer than that is passed.
- **`camera.focus`** is what is sharp: an object, which it then follows, or a distance, counted as all are: 24 is where a thing `at_distance(24)` stands, however far the camera has travelled. **`camera.aperture`** is how soft the rest is; 0, as it starts, is all sharp, .1 is gentle, .4 strong, and more so the nearer the focus. To have a group sharp from front to back, `camera.sharp_between(girl, 40)` sets both, by things or distances. In a finished video what the camera moves past also blurs by its movement; a figure that moves by itself stays sharp. `at_distance(d, motion_blur=True)` or `False` says otherwise; `True` blurs an object, or a group that moves as one, by its own movement too, and not parts that go each its own way.
- **Half-transparent things in the world mix as light does**, so mist or a glass pane looks lighter there than flat. Give it less opacity.
- Drawings at a distance and 3D solids do not share a scene yet.
- **Solids have no lens yet**: `camera.aperture` and `.set_blur()` are refused for them, and a drawing that lies in the world by `P.InWorld` takes no blur either. Put a picture that is soft already behind them, on a thin wall: `P.Box(16, .1, 9, color=P.ImagePaint("soft.png"))`.

### Grounds to stand on, walls, a door that opens

Draw a floor from above, as a plan, and `lay_flat` puts it into perspective under the camera. People, lamps and shadows take their places on it by the plan's own coordinates, and all are as large as they were drawn, one unit for one:

```python
import palladion as P

NIGHT, SEA, WOOD, IRON, GLOW, COAT = "#22305c", "#16203f", "#7a5a48", "#0b0f1f", "#ffd58a", "#c8443c"

def cut(shape, color, opacity=1):
    return shape.set_fill(color, opacity).set_stroke(width=0)

def lamp():
    post = cut(P.Rectangle(width=.09, height=2.6), IRON)
    light = P.VGroup(*(cut(P.Circle(r), GLOW, o) for r, o in ((.55, .12), (.32, .2), (.13, 1))))
    return P.VGroup(post, light.next_to(post, P.UP, buff=-.55))

scene = P.Scene()
camera = scene.camera
sky = cut(P.Rectangle(width=30, height=16), NIGHT).at_distance(400)
moon = cut(P.Circle(.5), "#fff3c4").move_to((.9, 2.5, 0)).at_distance(390)
sea = cut(P.Rectangle(width=400, height=400), SEA).lay_flat(below=2.4)
jetty = P.VGroup(*(cut(P.Rectangle(width=5, height=.5), WOOD).move_to((0, .56 * k, 0)) for k in range(90)))
jetty.lay_flat(below=1.6, near=1)

lamps, pools = P.VGroup(), P.VGroup()
for k in range(9):
    place = (1.5 * (-1) ** k, 5 + 5 * k)
    lamps.add(lamp().stand_on(jetty, at=place))
    pools.add(*(cut(P.Circle(r), GLOW, .13).move_to((*place, 0)) for r in (.4, .7, 1)))
pools.lay_on(jetty)

skirt = cut(P.Polygon((-.3, 0, 0), (.3, 0, 0), (0, 1.1, 0)), COAT)
girl = P.VGroup(skirt, cut(P.Circle(.15), IRON).move_to((0, 1.12, 0))).stand_on(jetty, at=(.3, 9))
boat = cut(P.Polygon((-2, .7, 0), (2, .7, 0), (1.5, 0, 0), (-1.5, 0, 0)), IRON)
boat.stand_on(P.Ground(below=2.4), at=(9, 45))

scene.add(sky, moon, sea, jetty, pools, boat, lamps, girl)
scene.play(camera.animate.travel(14), girl.animate.stand_on(jetty, at=(-.2, 30)),
           boat.animate.rotate(60 * P.DEGREES, axis=P.UP), run_time=6)
P.run(scene)
```

- **`plan.lay_flat(below=1.6)`** is a floor 1.6 under the eye, its lower edge where the camera first stands (`near=2`: 2 ahead of it) and its up leading away; `above=3` is a ceiling. **`cover.lay_on(floor)`** is a plan drawn in the floor's coordinates: a shadow, a puddle, a path. Lines are as large as they are drawn there, too: a `stroke_width` of 4 is .04 of a unit wide. Place the camera, its `fov` and its `lens_shift` before these lines or after: they are laid out for where it first stands.
- **`boy.stand_on(floor, at=(3, 12))`** stands him upright at that place of the plan, on the middle of his lower edge or on `foot=`, and the floor never cuts him. He walks straight to a place by `boy.animate.stand_on(floor, at=(5, 20))`, and round a table by `P.MoveAlongPath(boy, P.Circle(2).move_to((3, 12, 0)))`, a path drawn from above. With `above=2` a bird hangs that high over the place, and the floor hides what of it is lower. Say `above=0` for what is painted down past the ground, as a sky or a far shore, or its lower part covers the ground in front.
- **`ground = P.Ground(below=1.6)`** is a ground without a drawing, whose places count from under the camera: so far to the right, so far ahead. It is the way to build a room in metres: `floor.lay_on(ground)`, `table_top.lay_on(ground.level(.8))`, `ceiling.lay_on(ground.level(2.7))`, each drawn from above where it is in the room, and `lamp.stand_on(table_top, at=(-.9, 3.3))`. A wall is one that stands and is turned: `wall.stand_on(ground, at=(-3, 4)).rotate(90*P.DEGREES, axis=P.UP)`. Houses seen through its window stand on a street of their own, `houses.stand_on(ground.level(-6), at=(0, 30))`.
- **What is painted in perspective already stays as it is painted**: say how far away its edges are, and it moves rightly with the camera: `houses.at_distance(left=6, right=60)` is a wall, `road.at_distance(bottom=3, top=80)` a road, `water.at_distance(below=2)` a level floor whose horizon is the camera's, `shadow.at_distance(on=water)` lies on it, and `girl.stand_on(water)` stands where she is painted. Say these before the camera first moves.
- **A card turns in the world**: `door.at_distance(12)`, then `door.animate.rotate(-80*P.DEGREES, axis=P.UP, about_edge=P.LEFT)` opens it towards us. Without a distance the same words squash the drawing, as they always did.
- **`floor.point_at((3, 12))`** is where a place of a plan is seen, for a label, an arrow or `camera.focus`.
- **Light goes by where things stand here**: a lamp between two people, and their shadows over the floor and up the wall, are said [below](#light-among-things-that-stand-in-the-world).
- A floor, a wall or a turned card takes every paint but a shader's: a picture, a gradient, a soft edge, a shadow, a glow. `P.ImageMobject("paving.png", height=30).lay_flat(below=1.6)` is a painted floor; it needs about as many pixels as it is wide on the screen where it is nearest.

## A shot of a few seconds

The other sections say how a thing is written. This one is about how a shot is made, in 3D above all: some seconds of film and not a lesson. Read two of eight seconds before you begin: in [`examples/found`](../examples/found/scene.py) the camera draws back from one small thing until there are many, in [`examples/noon`](../examples/noon/scene.py) it stands still and nothing but the light moves. What happens stands together in a few lines, here those of the first:

```python
# 1 s close; the camera draws back and the mist opens; at 5 s it is seen; then the two look at each other, and are not alone
far = P.stops({-1: 3, .9: 3.3, 5.6: 56, 9: 50}, ratio=True)
view.set(distance=far, look_at=(0, 0, .5 + .09*far), azimuth=P.stops({-1: -112, 9: -72})*P.DEGREES)
mist = P.Haze(half_at=P.stops({1: 7, 4.8: 75}, ratio=True))
giant = robot(26, nod=P.stops({4.6: 0, 6.2: .42}), shine=P.stops({5: 0, 5.5: 1.5}))
```

- **Decide what the last frame shows, and let every second go there.** Eight seconds hold one event: something is seen, it changes, and the change shows what it was. If nothing new comes after the event, end there, or keep something coming: another thing that wakes, light that moves on, a slow push of the camera (2 to 4 % of the distance a second).
- **Write it as seconds and values.** `P.stops({second: value, ...})` goes smoothly through them and never swings past one. Anything that takes a value takes it: a place, an angle, a lamp's strength, the mist. `ratio=True` goes by equal factors, as a distance and a size should. Stops before the first second and after the last one let a shot begin and end in motion, as here from -1 to 9. `time=X.time() - row.late` has each of many do it a little later.
- **One thing is brightest, or stands dark against the brightest.** Shrink the picture to a stamp. If the subject isn't the first thing you see there, change the light and not the subject.
- **One lamp does the work.** Give the main light about five times what all the others give together. From the side it shows form; from behind it shows edges, fur, leaves, glass and mist; from the camera it shows nothing. A lit scene that states no lamp has such a light: a warm main lamp from the camera's left, a cool one behind on the right and a little from all round. `P.Scene(light="evening")` is a low orange sun under a blue sky, `"backlit"` a sun behind, `"night"` a moon and a small warm lamp. The first lamp that you state takes the place of a light that you didn't name.
- **The light may be all that moves.** A lamp's `direction`, its place and its strength take stops as anything does: a sun climbs, one lamp goes out as another comes up. Let it find things on its way, each brighter than the one before, in `examples/noon` a wall, a bucket, the water, and keep the last of them dark until then.
- **The subject stands in the same air as what is behind it.** The main lamp comes from where the sky is brightest and has the sky's colour there. A sky that you draw on a ball or a wall lights nothing: give it lamps that agree with it, or let one picture do both (`P.Scene(sky=)`).
- **Warm against cold.** Light from within, a window, a lantern, a fire, tells most where the light outside is of the other colour and dimmer. Keep the parts within it apart, dark iron on bright copper, or everything there glows alike and the thing the shot is about can't be read.
- **Near, middle, far.** As soon as a shot is deeper than about five times its subject, a `P.Haze` in the sky's colour takes the far things' contrast away and says how large they are. It hides the sky as well: over a sky with clouds in it, give the haze a `floor` and a `height`.
- **A face** wants the main lamp 45 degrees from where the face looks, on the camera's side, 30 to 35 high, and a small bright reflection in each eye.
- **Keep the many quiet.** Two hundred equal things of one brightness are noise. Let them differ in light and distance, let most lie in shade or mist, and light the few that matter.
- **A camera takes its time:** 1.5 to 2 s for each time the view grows 2.7 times wider, so about 5 s for twenty times, and half of that only as a jolt; a turn of 5 to 20 degrees a second. As it draws back, move what it looks at by the distance (`.5 + .09*far` above), or the subject leaves the picture on the way. Not every shot draws back: another goes in, follows, or stands still. Take the form from your event and not from the examples.
- **Look at it move.** `--strip 180-300` goes through the fastest second, another through the last two, and `--strip 236-243` shows eight neighbouring frames where the picture changes most. What jumps, stops dead or holds still too long is seen there and in no still. Look first at what flies past something that stands: things that go through each other are the fault that authors miss most. Give what flies a way round, or let it wait until the other is gone.

## A scene in 3D

Give a scene a solid, a surface or axes in space and it is seen in 3D, lit, from a camera that stands above and to one side. Heights are z (`P.OUT`), x runs to the right and y away. Here discs fill the solid that a curve sweeps about an axis:

```python
import palladion as P
from palladion import expr as X

REACH, COUNT = 4, 16

def radius(x):
    return X.sqrt(x)

scene = P.Scene(fps=60)
ax = P.ThreeDAxes(x_range=(0, REACH), y_range=(-2, 2), z_range=(-2, 2), equal_units=True, names=("$x$", "$y$", "$z$"))
unit, step = ax.x_axis.get_unit_size(), REACH / COUNT
curve = ax.plot_parametric_curve(lambda x: (x, 0, radius(x)), t_range=(0, REACH), color=P.YELLOW)
discs = [P.Cylinder(radius=unit * float(radius(x)), height=.9 * unit * step, direction=P.RIGHT, color=P.BLUE).move_to(ax.c2p(x, 0, 0))
         for x in (step * (k + .5) for k in range(COUNT))]
view = scene.camera
view.set(look_at=ax.c2p(REACH / 2, 0, 0), distance=25, azimuth=-45 * P.DEGREES, elevation=22 * P.DEGREES)
name = view.label(P.MathTex(r"r=\sqrt{x}"), at=ax.c2p(3, 0, float(radius(3))), side=P.UP)

scene.add(ax)
scene.play(P.Create(curve), P.FadeIn(name))
scene.play(P.LaggedStart(*(P.GrowFromCenter(d) for d in discs), lag_ratio=.2, run_time=3))
scene.play(view.animate.orbit(-50 * P.DEGREES), run_time=4)
P.run(scene)
```

- **The camera** looks at `look_at` (a point, or an object to follow) from `distance`, `azimuth` round and `elevation` up. Set them, animate them (`view.animate.set(look_at=ball, distance=12)`, `.orbit(azimuth, elevation)`), or give them a value: `view.azimuth = X.time() * .1` goes slowly round. **`at`** puts it at a place instead, `P.Camera(at=(0, -10, 2), look_at=ship)`: there it stays and turns after the ship. `view.animate.set(at=(4, -6, 3))` goes straight there, a move of the angles goes round, and each goes on from where the last one ended. `view.at + 3*P.OUT` is 3 higher than now. To glance aside on the way, play two moves at once: `scene.play(view.animate(run_time=6).travel(9), view.animate.set(look_at=ship).delay(2))`. `P.MoveAlongPath(view, way)` leads it along any curve, `P.Curve3D(points)` or the points themselves, evenly for the eye. With no `run_time` said, a move of the camera takes as long as its way asks for, a second for each 20° that it turns and two for each time that the picture grows or shrinks by 2.7, from 1 second to 6, and starts and ends softly, by `P.rate_functions.smootherstep`; what is animated beside it keeps its one second. `turn.run_time` and `turn.end` say how long that is; a `run_time=` or a `rate_func=` of your own wins. `view.animate(picture_speed=.25)` takes as long as the picture needs to go no faster than a quarter of the frame's width a second; .1 is calm, .5 hurried. A `distance`, by either, goes by ratio, so that a flight from 1e7 to 1 takes as long for each power of ten, with no more said. Straight above what it looks at, the azimuth stated last says which way is up; with none, x runs to the right. `view.roll` leans the picture, counterclockwise. `view.set(look_at=ship, seen_at=2*P.LEFT + P.UP)` keeps the ship at that place of the frame, whatever moves, by turning the camera; `seen_at` is animated as the others are, and takes an area's middle, `page.area("stage").get_center()`. For a camera flown or tracked, `at=` and `turn=` take the data's place and its turn, four numbers x, y, z, w or a rotation matrix. Where the data says which way it looks and which way is up, `view.set(at=p, look_at=p + forward, up=up)`: `up` is then up in the picture, as near as it goes, until a `roll` is stated. A smaller distance with a wider `fov` makes near things larger beside far ones. **What comes too near is cut**: nothing nearer than .1 is drawn, or less than that where the camera comes nearer than 5 to what it looks at, or passes within a quarter of a unit of a solid that stands still. A thing that moves or follows a value isn't counted, nor a surface by a formula: where the lens cuts one open, say how near it sees, `P.Scene(camera=P.Camera(near=.001))`. What the camera goes through, a wall or the side of a room, it cuts open, as it should; so in a scene where it does, a solid close by changes nothing, nor where its moves overlap or it follows a value: say `near` there too.
- **2D things lie in the frame, in front.** Titles, formulas and layouts need nothing said. `view.label(words, at=ball)` keeps words beside a thing of the scene, upright and sharp; `view.project(point)` is the place in the frame for an arrow or a brace. `P.InWorld(mob)` puts a flat thing into the scene itself, as a sign on a wall. It has there all that it can have flat: outlines, gradients, images, shadows and glows, blurs, blend modes, clips, masks (a `P.ShaderPaint` not yet). Several may stand on, behind and through one another, sharp in themselves at any angle. They shine in their own colours, whatever the lamps do.
- **Names on parts, that know when their part is hidden:**

  ```python
  names = view.labels({heart["aorta"]: "Aorta", heart["left ventricle"]: "Left ventricle", (lung_1, lung_2): "Lungs",
                       skull.point_at((.2, -.9, 1.1)): "Nasal bone"})
  scene.play(P.FadeIn(names))                    # one after another: the dot, the leader, the words
  scene.play(heart.animate.rotate(200 * P.DEGREES, axis=P.OUT), run_time=8)
  ```

  You place nothing. The names stand left and right of the thing, clear of it and of each other, each with a leader to its part, for as long as they show and whatever moves, the camera too; a name goes as its part goes behind something and comes back with it. Glass and what is less than 60 % opaque hides nothing, nor does what is cut away; a cut face hides, and carries leaders. A key is a solid or a part of a model, a point of a thing in its own coordinates (`thing.point_at((x, y, z))`), a point of the scene, one of many copies (`field[17]`), a flat drawing, or several in a tuple for a leader each. Words are text or any flat object. `names["Aorta"]` is one name, to bring on as the voice comes to it (`P.FadeIn(names["Aorta"])`), to colour or to fade, with its `.label`, `.leader` and `.dot`; `names["Aorta"].seen` is 1 while its part is seen and 0 while it is hidden, a value like any other. The first in the list have the first choice where there isn't room for all.

  `beside=True` puts them near their parts, for things that travel and for a thing that fills the frame (where they go there by themselves), `on=True` on their places without leaders. `hidden_opacity=.35` leaves a hidden name there, dimmed. `around=heart` says what they keep clear of, if that is more than what is named, `within=P.Area(...)` where they may stand. A new name in the list, or another way of the camera, may put the others elsewhere: look at the film again. The camera can't follow a name. Drawings on cards, light and mist in the air and shaders that draw in space don't hide a name: give it an opacity of your own there.
- **Solids:** `Sphere`, `Box(width, depth, height, bevel=.1)`, `Cylinder` and `Cone` (with `bevel=` too), `Torus`, `Dot3D`, `Line3D(a, b)`, `Arrow3D(a, b)`. `P.Extrusion(shape, depth)` draws a flat shape up, its holes too. What is none of these you [make of them](#solids-of-your-own). `P.Tetrahedron(edge_length)`, `Octahedron`, `Dodecahedron`, `Icosahedron`, `P.ConvexHull3D(*points)` and `P.Polyhedron(corners, faces)`, a face as the numbers of its corners, have parts of their own: `body.faces[2]`, the ball `body.graph[0]` and the rod `body.graph.edges[0, 1]`, seen with `graph_config={"edge_config": {"stroke_width": 2}}`. They move, turn about any axis (`P.Rotate(gear, P.PI, axis=P.RIGHT)`) and are placed as 2D things are; several are a `P.Group(ball, box)`, for a `VGroup` holds drawings only. Two faces in one plane show through each other in stripes: set one .002 in front. A radius, a height or an end follows a value: `P.Line3D(a.live.get_center(), b.live.get_center())`.
- **Turned things,** a pot, a vase: `P.SolidOfRevolution(P.Polygon((0, 0, 0), (.046, 0, 0), (.06, .088, 0), ...), axis=P.UP)` turns a shape of the x-y plane, whose left edge is on the axis, about y; `.rotate(90*P.DEGREES, axis=P.RIGHT)` stands it up along z, and `angle=turned.value` sweeps it as far as a value says.
- **A solid cut open:** `head.cut_by(P.HalfSpace(P.RIGHT))` takes away all of it to the right of its middle, or of `at=` a point, and closes what is left with a face. A `Box`, `Cube`, `Prism`, `Sphere` or `Cylinder` cuts as well; none is then drawn, and each is moved, turned and sized like any object, which opens the solid bit by bit:

  ```python
  plane = P.HalfSpace(P.RIGHT, at=2 * P.RIGHT)
  head.set(inside=P.RED_A)
  body = P.Group(head, brain).cut_by(plane, leave=brain)
  scene.play(plane.animate.shift(2 * P.LEFT), run_time=2)
  ```

  It goes along with the solid or the model it cuts; that of a `P.Group`, or with `goes_along=False`, stands in the scene. `leave=` names what stays whole. `P.Sphere(inside="#a33a3a")`, `model.set(inside=...)` and `.animate.set(inside=...)` say what colour a solid has inside, else its own; `inside=P.ShaderMatter(...)` says it place by place: [rings, layers, rust](#what-a-thing-is-made-of-inside). One with a `ShaderMaterial` shows that inside too. `cut_by(a, b)` takes away what lies in either, up to four, and a later `cut_by(...)` of the same object takes the place of the one before it, `cut_by(None)` makes it whole, both from that line on; a part's own cut and the group's both act. A model's closed parts are solids too; one whose cut stays hollow has a hole somewhere: `model.closed = True` fills it. An open `Mesh` or `ParametricSurface` is a sheet, cut without a face and shown from both sides, unless you say `closed=True`. A drawing, words, a drawn line (`stroke_width=`), light or mist in the air (`P.Halo`, `P.Haze`) or `P.Copies` cannot be cut yet: name it in `leave=`. A solid's own `glow=` stays that of the whole solid.
- **How deep a place lies in a solid:** `rock.depth_at(x, y, z)` is how far below its skin, and below 0 how far outside, for numbers or arrays: only what lies inside is drawn by `x, y, z = spots.T; P.Copies(grain, P.Rows(place=spots[rock.depth_at(x, y, z) > .05]))`. The place is counted in the solid as you made it, in metres along its own axes from its middle (from the foot of an extrusion or a `Line3D`, from its own origin a mesh or a model), whatever moves, scales or cuts it later. Of a ball, a box, a cylinder, a cone and a torus it may follow values too, and stand in a formula.
- **Inside a solid:** a camera in a ball, a box or a tube sees its inside, with nothing said: a room is a `P.Box` with a lamp in it (`P.Box(10, 8, 4)`), and a film may go in through its wall. From outside only the outside is drawn. `double_sided=True` draws both sides always, `double_sided=False` the outside alone, also of a see-through solid. The copies of a solid (`P.Copies`) show their outsides alone.
- **Round things are round from near too:** a solid is cut into as many sides as its size on the screen needs, by how near the camera comes to it in the scene. Say nothing about it; `resolution=` states a number, for a pencil of six sides.
- **A painted sky** is a ball round everything: `P.Sphere(radius=400, material=sky, casts_shadows=False)`. Without `casts_shadows=False` it shuts out the sun and every other lamp of yours outside it that throws shadows, and a `sky=` as well; the light that is there without a word comes in. The `sky` is a [material of your own](#a-surface-of-your-own) that ends in `.emitting(colour)`, which is seen as bright as you say. An image, `color=P.ImagePaint("sky.png")`, takes the lamps' light as a wall does, brighter on the side across from the sun, and is seen from inside left for right. For a photograph, or an array of linear light that should also light the scene, take `P.SkyPicture`, and for a sky with a sun `P.ClearSky`, both below: they stand behind everything and need no ball.
- **Curves:** `P.Curve3D(lambda t: (X.cos(t), X.sin(t), t/4), t_range=(0, 12))`, or `P.Curve3D(points)` through the points of a simulation, is a lit tube of radius `thickness=.02`. It takes neither `material=` nor `sheen=`: for wire give it `metalness=1, roughness=.25`; for wool use `roughness=.9`, or a tube that is a mesh of its own, with `sheen=.4`. `P.Curve3D(points, stroke_width=4)` is a drawing instead: a line in its `color` as you write it, as wide on the screen wherever it stands, on which no lamp shines and which solids hide. `P.Curve3D(points, emission=P.YELLOW, emission_strength=3)` is light, which glows round itself where the camera has a `bloom`, and lights nothing that stands by it; with a `thickness=` it is a glowing tube, which does. A straight one is `P.Line3D(a, b, thickness=.02)` or `P.Line3D(a, b, stroke_width=4)`. Either line takes `glow=True`, or a `glow=P.Glow(...)` that [says more](#shadows-glows-focus), and glows as a stroke does in 2D: light round it in the picture, as wide wherever the line stands, that fades, moves and is drawn on with it, and that what stands before the line hides. It lights nothing beside it and is seen in no mirror; what should light the wall too is a tube with `emission=`, and the glow of a line laid along it. The engine draws these lines on Linux only as yet; a Mac draws the tubes. `track.pointwise_become_partial(track, 0, share.value)` shows as much of a curve as a value says.
- **Sparks:** `P.Sparks((0, 0, 1), P.RIGHT, floor=0)` are those of a grindstone, thrown from that point that way, in metres and seconds: many small ones that are out in a moment and few large ones that go far, white-hot first and redder and darker until they are out, each falling, slowed by the air and thrown back by the `floor`. A welder is `P.Sparks(tip, P.OUT, spread=60*P.DEGREES, speed=(1, 5), rate=500, bursts=0)`, a blow `P.Sparks(at, P.OUT, spread=80*P.DEGREES, count=150, begins=hit.end)`, a sparkler `P.Sparks(end, spread=P.PI, speed=(1.5, 6), lasts=(.04, .3), rate=1500, bursts=.6)`. The place and the direction may move: each spark keeps those it was born with and takes along the speed that the place had, as from a grinder in a hand or a sparkler that is swung. `rate=` is how many are born a second, 1,000 unless you say, and `rate=600*pressed.value, most=600` follows a value; `begins=` and `ends=` are moments of the script. Three thousand a second are one object and cost a frame next to nothing. **The engine blurs what moves, so don't draw streaks by hand:** a spark is a point of light, which the camera's shutter draws out as far as it flies while it is open, and in a picture without motion blur it is a dot. They bloom with `scene.camera.set(bloom=1)` and light nothing: put a `P.Lamp` beside them for the glow on the floor, `strength=1.2*sparks.flicker`, and it goes up and down with as much of their light as burns at a time, 1 for what the stream gives on average and for the brightest moment of a blow. As lines are, they are drawn on Linux only as yet.
- **Surfaces:** `P.ParametricSurface(f, u_range=, v_range=)`; `P.Mesh(vertices, faces)`; on axes `ax.plot_surface(lambda x, y: x*y)`. `Create` draws curves, lines, axes and formula surfaces on; a closed solid comes with `GrowFromCenter` or `FadeIn`.
- **Colour that says something:** a formula's surface is coloured by its height, with thin lines along u and v, until you say otherwise: `color=P.BLUE` gives it one colour and no lines, `lines=(10, 36)` so many cells each way, `lines=False` none, `lines=P.SurfaceLines(color=P.RED, stroke_width=3)` others. `color_by="x"` or `"y"`, or `color_by=lambda u, v: ...`, any number that is a formula of u and v and may follow a value; `palette="viridis"` and `color_range=(low, high)` say which colour a number has. `P.Mesh(vertices, faces, color_by=numbers)` takes a number for each vertex, `vertex_colors=` a colour for each.
- **A mesh that bends as data says:** `P.Mesh.from_samples(24, points, faces)` draws water, a simulation or any surface you solved yourself ([cloth](#cloth-and-wind) the engine works out): `points` are moments by points by x, y, z, 24 moments a second, and `faces` hold for them all. Between two moments each point goes along a curve, so a frame may lie anywhere between them. Give `dict(place=points, velocity=v, foam=foam)` for more: with the solver's own speeds, a second, motion blur and slow motion are right where things turn or hit, and any other name is a number at each point for `color_by="foam"`. `sliding=True` says that the points are a grid's through which the thing moves, a height field over fixed x and y. `time=.25*X.time()` plays it slowly, `time=tracker.value` holds it or runs it back; after its last moment it stays. For long or large ones give a generator that yields one moment at a time: each is packed and stored as it comes, a million points in 10 to 15 MB. Its place in the scene, its colours and its light are as any mesh's, and with `uvs=` so are its images: `normal=`, and the holes of one with `alpha_cutoff=`; what is asked of its size is answered for the first moment.
- **One that is another mesh at each moment,** water that was solved elsewhere, a shape sculpted anew for each: `P.Mesh.flip_book(24, [(points, faces), (points, faces), …])`, or a generator of them. A frame shows the nearest moment. With `dict(place=points, velocity=v)` in place of the points each goes on from there by its speed, so that it blurs and may be slowed.
- **An image on a surface:** `P.Sphere(color=P.ImagePaint("earth.jpg"))` wears a picture beside the script, or an array of pixels, once round and upright, its left edge at +x (a map of the Earth that begins at 180° W wants `.rotate(P.PI)`); so do a `Box` on each face, a `Cylinder`, a `Cone`, a `Torus`, a `ParametricSurface` over its domain and a `Mesh` by its `uvs=`. `repeat=(14, 20)` lays it so many times across and up, `angle=` turns it and `offset=` slides it, 1 a whole picture on, and each may follow a value (on a flat shape it does [more](#paper-cloth-a-photograph-on-a-shape)): `P.ImagePaint("stripes.png", repeat=8, offset=(X.time() / 4, 0))`. Where the picture is not opaque the surface lets light through; with `alpha_cutoff=.5` it has holes there instead, as leaves, a fence or lace need: `P.ImagePaint("leaf.png", alpha_cutoff=.5)`. `roughness=` and `metalness=` take one too, white for 1 and black for 0; `specular=` says how much white gloss lies on what is no metal: 1 is paint, glass or skin and needs no word, 0 chalk, velvet or dry earth, which no light glints on, and above 1 a stone or a lacquer that mirrors more (25 is a mirror); as an image it says where a road is wet. `normal=P.ImagePaint("bricks_normal.png")` gives a flat wall its joints in the light, and `occlusion=` darkens what lies deep. Afterwards they are said by the same words, `ball.set(roughness=.2)`, `ball.set_color(P.ImagePaint(...))`, and a roughness or metalness that is a number is animated, `ball.animate.set(roughness=.9)`.
- **Lacquer, brushed metal, cloth:** three things may lie over a surface's own look. `coat=1` is a clear lacquer with a gloss of its own, however rough what is under it: a car's door, a violin, a wet stone; `coat_roughness=.3` makes it satin, `coat=.5` a thin or worn one, `coat_normal=` gives it a relief of its own, and without that it lies smooth over the surface's `normal=`. `sheen="#c9a2a8"` is the light that a cloth's fibres catch where it is seen along itself, a colour or a number for white: velvet with a `sheen_roughness=.3`, wool and dust with `.6`. `anisotropy=.8` draws the gloss out one way, 0 to 1, as fine scratches do, square to them: a brushed lid, a record, satin. It is drawn out along the surface's u, so round the axis of a `SolidOfRevolution` or a `Cylinder`: marks that run up it or out from its middle. `anisotropy_turn=P.PI/2` turns it a quarter, for the rings of a lathe, a pan or a watch's case. All of them are numbers, colours or images as `roughness=` is, are set and animated like it, and come with a model's file. They need lamps or a sky to show; a Mac doesn't draw them yet, and says so.
- **Glass, water, ice and gems:** `P.Sphere(clear="glass")` bends what is seen through it, and so does any solid, mesh, surface, group or model, in its constructor or later, `cup.set(clear="water")`; `clear=None` takes it off. By name there are glass, water, ice, frosted glass, diamond, ruby, sapphire, emerald, amber, whisky, and air for a bubble. `P.Clear("ruby", after=2)` changes one, and `P.Clear(ior=1.77, tint="#c8102e", after=.4)` is your own: `ior` is how much it bends, `tint` what white light has become `after` so long a way inside, so that thick places are darker than thin ones. Without `after` it is the body's own mean thickness, and a bead has the colour of a boulder. `roughness=` frosts its faces. All this stands in place of the solid's own `color=`, `metalness=` and `roughness=`.
  - It is a body with an inside, so its mesh is closed: a tumbler has a wall and a bottom, turned from its outline by `P.SolidOfRevolution(outline, clear="glass")`. Small holes are closed for you, and a mesh that stays open is refused with what to do. Where one stands in another let them overlap: water reaches a hair (.004) into its glass, or a gap of air shows between them. What only touches has air between it and the other, as in life: a glass on its table, ice on a pane, one pane on the next. A sheet that stands for a wall, a window pane or a soap bubble, is `P.Clear("glass", thin=True)`, which bends nothing.
  - It looks like what stands about it, so give it something to bend and a window or a sun to mirror. A matte thing under water is a little darker than in air, as in nature. `ruby.animate.set(clear=P.Clear("ruby", tint=P.BLUE))` changes its tint or its roughness, and it fades by its opacity; `ior`, `after` and `thin` stay as they are through a play, and a matte solid becomes a clear one by a cross-fade of two, `P.FadeTransform(matte, clear)`. A script to start from: `examples/clear_tumbler`.
  - Solids and surfaces are seen through it. Lines, flat drawings, text and what is itself see-through aren't yet, they end at its edge, so put no graph behind a glass. A `thin=True` sheet shows them all. No `P.Mark` lies on a clear one yet, and `bent_by` leaves it out: name it in `stiff=`, and it goes along.
  - Is it seen through? Then it is `clear=`. A thing that only fades, or a film without a thickness, is an `opacity=` below 1.
- **A model from a file:** `robot = P.Model("robot.glb", height=2)` reads a glTF file beside the script, 2 high along z, its front towards you. `print(robot.parts())` lists its parts, and `robot["left arm/hand"]` is one of them, an object like any other: `robot["head"].animate.shift(P.OUT)`, `P.Rotate(robot["lid"], P.PI/2, axis=P.RIGHT)`, which turns about its middle, or about `about_point=`. `robot.made_of("paint").set_color(P.RED)` takes all parts in one material of the file. The images on it come with it. What is glass in the file comes as a clear solid, and `robot.made_of("visor").set(clear="glass")` makes one of any part. A file that has what is not drawn yet, such as an iridescent film, stops the build and says what to write to go without. Its own cameras and lamps are not brought. `scene.play(robot.motion("walk", times=3), robot.animate.shift(4*P.RIGHT))` plays an animation of the file, three times over, while the whole of it moves; `print(robot.motions())` lists them. One that bends a body on a skeleton is refused by name: only parts that move as they are can be animated yet.
- **Axes** are round rods in the light of the lamps, `P.ThreeDAxes(thickness=.014)` with their radius. `P.ThreeDAxes(axis_config={"color": P.GREY_A}, stroke_width=2.5)` draws them as lines, on Linux as yet: lines, ticks and tips in their colour as you write it, as wide on the screen near and far, and every tick square to its axis from wherever it is seen. `P.ThreeDAxes(grid=True)` rules the floor at every tick, `grid=("xy", "xz")` each plane you name; it is one object, `ax.grid.set_stroke(P.BLUE_E, 1.5)`. Their numbers and names (`numbers=True`, `names=`) face the camera and are never hidden, so leave the numbers off where a surface covers the axes.
- **Light of its own:** `emission=P.YELLOW, emission_strength=4` on a solid, a curve, a surface or a model. At 1 it is as bright as a thing of that colour in full light, and what is above 1 blooms where the camera has a `bloom`. With `color=P.BLACK` it is light alone, so that a `P.Curve3D` is a glowing thread. **`unlit=True`** shows a thing in the very colour or picture you gave it: no lamp, shadow or look changes it. So a photograph stands in the scene as it is, `P.ParametricSurface(lambda u, v: (u, 0, v), u_range=(-3, 3), v_range=(-2, 2), color=P.ImagePaint("photo.jpg"), unlit=True)`; a screen that is brighter than what stands round it has the picture as its `emission=`, with `color=P.BLACK` and an `emission_strength=`.
- **Light in the air:** `glow=True` on a solid, or `ball.set_glow()`, is light round it in its own colour, as wide as the solid is, and the solid shines in that colour itself, so that it is no darker on the side away from the lamps; `P.Glow(color=, size=, strength=, white=)` says more, as it does [in 2D](#shadows-glows-focus). `P.Halo((0, 4, 3), radius=1.5, color="#ffd9a0", strength=2)` is such a light round a bare point, and shrinks into the distance; `P.PointSource((0, 4, 3), strength=40)` is a star or a far lamp, as bright from everywhere ([more](#glow-colour-and-grain-of-the-whole-picture)). It adds to what is seen through it, and solids hide the part that is behind them. A lamp that is on looks nearly white itself: `glow=P.Glow(white=1)`. The glow in the air lights nothing. A solid that shines does light what stands around it, softly and without shadows, as the build measures it, wherever a lamp or the sky throws shadows (a `P.Lamp` does unless told not to) or the scene states no light at all. Where every stated light throws none, it is only seen, and the build says so (`GLOW_LIGHTS_NOTHING`): `casts_shadows=True` on one of them has it light the rest. A small bright one whose shadows should be seen takes a `P.Lamp` at the same place, and `lights_others=0` on the solid, or its light counts twice. In a lit scene the colour is a luminance, as a surface's own light is, and `strength` above 1 makes it brighter than white paper.
- **Light that goes one way:** `P.LightCone((0, 0, 3), (0, 0, 0), radius=1.2, color="#ffe2b0")` is a lamp's light seen in dusty air, from the lamp to where it ends softly, 1.2 wide there; with `lamp=1` it is a beam, as wide everywhere. `P.LightShaft(window, direction=(1, 0, -1), length=6, color="#ffd9a0")` falls through a window, which is a thin `P.Box` or its four corners. `strength=` makes either brighter. Nothing that stands in one throws a shadow into it.
- **A cloud:** `P.Cloud("cumulus", at=(0, 40, 12), width=20, seed=3)` is a white heap on a flat base, `"congestus"` a mountain of turrets, `"cumulonimbus"` a storm that goes through a sheet of ice, which `wind=P.RIGHT` draws out. Another `seed` is another cloud of its kind, and its size changes nothing in how it looks. It is drawn by the light on it: a sun from one side makes it, one from behind the camera flattens it. `density=.3` thins it, `color=` is what it sends back of white light (dark for smoke), and it moves, turns and fades as solids do. `age` is how far its life has come: 0 nothing yet, 1 full grown, as it is made, 2 gone. `cloud.animate(run_time=8).set(age=1.4)` lets its turrets rise and boil, and a sky in time lapse is a few clouds of different ages that all go on. Under `P.Scene(sky="clear")` it is white on blue and throws its shadow on land, houses and all that is below it; a white cloud on a white or a black page is hard to read.
- **A sky full of clouds:** `P.Clouds()` is a fair-weather sky: a few large heaps and many small ones in loose rows, down to the horizon, all with their bases 1,000 metres up. `cover=.4` is how much of the sky they hide (.2 unless you say), another `seed` another sky, `width=` how wide the largest is, and `wind=P.RIGHT` which way their rows run. They shade each other and the land. `sky.animate(run_time=8, rate_func=P.linear).shift(300*P.RIGHT)` lets all of them drift, and `sky[0]` is the largest, a `P.Cloud` of its own. Over open land add `P.Haze(half_at=16000)`, so that far ones pale into the distance.
- **Smoke, a plume, a mushroom, whatever billows:** give `P.Cloud` a function in place of a kind. It places puffs, balls of mist in the scene's units from `at` on, which melt into one body with its heads, its edges and its light: `def plume(c): [c.puff((.004*k*k, c.lot(-.02, .02)*k, .12*k), .2 + .03*k, torn=k/50) for k in range(40)]`, then `P.Cloud(plume, at=chimney, color="#6b6660")`. `c.turret(at, radius, top)` boils up as a tower's do, `c.lot(a, b)` is a number by lot, the same for the same `seed`, and `c.heads`, `c.edge`, `c.thick`, `c.base` say what it is like all over ([`P.Puffs`](../python/palladion/three_d/clouds.py)). Torn puffs look dissolved, round ones as if they still grow. Particles of a simulation carry smoke as rows: `P.Cloud(P.Rows.from_samples(24, {"place": places, "radius": radii}))`. So does a formula of the row and the time, with `width=` for about how wide it all is: `P.Cloud(P.Rows(150, place=where, radius=size, thin=left), width=50)`. Its heads stand still while the puffs go through them, unless a column `came` says how far the wind has taken all of it by now, a vector: `came=lambda r: (6*P.time(), 0, 0)`.
- **Mist:** `P.Haze(half_at=40)` hides half of what is 40 away from the camera and three quarters at 80, in the scene's background unless it has a `color=`, or under a photograph as the sky in the light of its horizon, so that things fade into the distance. `P.Haze(half_at=12, color="#8fa3bd", floor=0, height=1)` lies on the ground and is a third as thick 1 above it. `haze.animate.set(half_at=10)` draws it closer. Both move, fade and change colour as solids do, throw no shadow and are not seen in a mirror. In a lit scene their colours are light, which the scene's look develops; `unlit=True` shows them as you gave them. Scripts to start from: `examples/street_lamps` (bulbs that glow, their cones, a haze and a mist on the ground) and `examples/church_window`. A Mac doesn't draw light and mist in the air yet, and says so; a Linux machine with an NVIDIA card does.
- **Light** is there without a word: one strong warm lamp from the left of the camera, a cool edge from behind on the right, what the things throw back at one another, and a little from all round (`P.Scene(fill_light=.5)` is half of these two, `0` leaves them out). The lamps are far away and stand still, placed by the middle of where the camera stands over the scene, so that nothing falls dark as it travels; a room's walls and a dome with a sky on it let them in. Clean mathematics, a surface by a formula or coloured by its values with its axes and lines, has an even, nearly white light in its place, in which a colour stays what it says.
- **`P.Scene(light="evening")`** lights it otherwise by a name: `"day"` is the one above, `"clean"` the even one, `"evening"` a low sun under a sky with a pink horizon, `"backlit"` a main lamp behind things, for leaves, fur, glass and mist, `"night"` a dim blue with one warm lamp, for what glows. `P.Film(..., light="evening")` says it for all its scenes, and a scene's own word wins. A name holds beside lamps of your own, and `light=None` is no light but those.
- Any lamp of your own ([below](#a-lamp-of-your-own)) takes the place of a light that you didn't name, as does a `sky=`, which darkens where things shut it out. `ball.casts_shadows = False` takes the shadow of one thing away (it keeps no light out, a lamp's or the sky's, so a dome behind a scene states it), `metalness=` and `roughness=` say how it shines, `P.Scene(look=)` how the picture is developed.
- **The sky in the open air:** `P.Scene(sky="clear")` is a day outside: a blue sky behind everything, its light, and a sun that throws shadows; `sky="sunset"` is the golden end of it. `P.ClearSky(elevation=8*P.DEGREES, clouds=.4)` in place of the word works out what the air makes of the sun at that height: blue above and pale at the horizon by day, golden and red as the sun goes down, violet when it has set (`elevation=-3*P.DEGREES`). It stands behind everything, lights the scene, and its sun is a lamp of the right colour that throws shadows. `from_camera=` says where the sun stands by where the camera first does: 0 behind the camera, `90*P.DEGREES` on its right, `180*P.DEGREES` behind what it looks at; `azimuth=` says it by the world. `haze=` is the dust and damp in the air, .2 on a mountain and 4 in a hot town, `clouds=` from 0 to 1 how much of it a thin high cover hides, which is part of the picture (a cloud that has a place, a shadow and a shape is a `P.Cloud`), `seed=` which one, and `strength=.3` leaves the dusk dark. Distant ground fades with a `P.Haze` beside it.
- **Polished things mirror what stands about them:** `P.Sphere(metalness=1, roughness=.1)` shows the things round it as they are lit, their shadows too, and those that they mirror, as they move. A metal looks like one by having bright and dark things to mirror. From a roughness of about .4 on this fades, and from .55 a surface mirrors the lamps and the light from all round alone; so does what is see-through, and what wears a shader. In a mirror a thing with a shader is seen in one plain colour, its own `color=` or the mean of the material's colours, and labels, cards and glows are not seen so far; nor is what lets light through by the row of a `P.Copies` (its `opacity`) or by its own shader, which throws no shadow either. A sky (`P.Scene(sky=...)`) that says `casts_shadows=False` leaves this out, and the dark where things stand close together. A painted wall that stands behind a scene as its sky says `casts_shadows=False`, or water mirrors the wall. It is drawn on Linux so far.
- **What surfaces send on** is light too: a red wall reddens the floor beside it, and a white ceiling brightens the whole room. The build measures it over all bounces in every scene with lamps, so there is nothing to say, a `P.Lamp` of your own or not; beside a `Light` of the core `P.Scene(fill_light=1)` asks for it. Another number is that many times as much, and `0` none. Under a sky it is there as well, but for one with `casts_shadows=False`. Then the shade is as dark as real light leaves it: a closed cupboard is black, and a scene under one sun has deep shadows. What is too dark wants more light where it would come from, a sky, a panel in a window, a second lamp, or a longer exposure. A lamp without shadows inside a closed thing sends nothing on. `lights_others=.3` on a solid has its glow light other things less than it shines itself, and `0` not at all.
- **All the light:** `tools/env build/release/bin/palladion frame scene.out/scene.pldn --preset master-1080p --frame 120 --png still.png --light all` follows every way that light takes from surface to surface: a room lit through its window alone, a red wall that colours the floor beside it, metal among things. The fill light stands for that light and is left out, so a scene that lives by its fill gets darker. It is drawn until its grain is fine enough everywhere, which takes seconds to minutes and is up to the scene: a bright room lit through a small window takes longest. `--light-grain 4` takes a quarter of the time and is good enough to judge light by; 2 is where nothing is said, a grain that is hard to find by eye, and 1 takes four times as long again. The reply says how far off the picture is (`light_grain`, in steps of 255). `--light-samples 256` ends it after so many samples a pixel instead. `palladion sheet` and `storyboard` take it too, and so does a video: `--light all` behind a scene's or a film's own run, or `palladion master`. Each of its frames takes as long as a still, so it is for a film that is worth hours, and for seeing what the quicker light leaves out. A shader of your own on a surface is asked wherever light lands on it, so it lights what stands beside it too. What can't be followed so far (a surface that a shader paints, a `clear` solid, drawings and text in the world, light and mist in the air) is refused by name, all of it at once.
- **Quick light, for looks while you work:** `--light quick`, on a script's run or on any `palladion` command that draws, leaves out what polished surfaces mirror of the things beside them: metal and gloss then show the sky, the lamps and the light's mean at their place. And half as many rays go through what is `clear`. And where planes meet out of focus or in motion, a wall on its floor or one card through another, a pixel takes fewer looks at them. It saves 4 to 6 ms of a 1080p frame full of metal on a data-centre card, and most of what such a meeting costs; draw the finished film without it.
- **Plain light, for previews on a Mac:** `--light plain`, in the same places, draws 3D in one go over the picture, which takes a Mac's graphics chip from a half to a tenth of the time. Shapes, colours, pictures and marks on things, cuts, see-through things, words and views are where the full light has them. What it leaves out: one sun alone throws a shadow (the first lamp far away), of one softness however large the lamp is, and a panel or a ball none, which the reply says; nothing is darker where things stand close together, so a room that is lit from outside is far too bright; polished things mirror the sky and the lamps alone; and there is no motion blur, glow or grain, and no video in PQ or Display P3. A scene with mist or light in the air, curves of `P.Curve3D`, drawings in the world, `clear` solids, or a coat or sheen has the full light from end to end, and the reply says why. Judge light and finish without it.
- **A sky of colours:** `P.Scene(sky=("#0f1737", "#75405a", "#d98a5e"))`, from overhead down to the horizon, stands behind everything and lights it. `sky=P.SkyPicture((...), strength=.12)` is as dark as an evening, in which a lamp is seen to burn.
- **A photograph as the sky:** `P.Scene(sky="harbour_dusk.hdr")` lights the scene with a picture of all directions and shows it behind everything, moving with the camera as the world would. It takes the place of the lamps that are there without a word, and the picture's sun is a lamp of its own that throws shadows. The file is a `.hdr` or an `.exr`, twice as wide as high (search for "HDRI"). `P.SkyPicture("harbour_dusk.hdr", ...)` in its place says more: `turn=30*P.DEGREES` brings another part of it before the camera, `strength=.5` dims it and `color=` tints it, `seen=False` leaves your `background` behind the scene and keeps the light. Later it is `scene.sky`: `scene.play(scene.sky.animate.set(strength=.2, turn=90*P.DEGREES))`, and `scene.sky.remove(scene.sky.suns[0])` takes the sun out of the light. Two things are not there yet: matte things are lit by how high the light comes from and not from which side, but for the sun, and shiny things mirror the picture's colours by height and not the picture itself. `P.Scene(sky="#9db8d8")` is a clear sky of a colour, which gives light alone. Things keep the light of either sky off one another and are mirrored in what is polished, so a room without a window is black under it: give it a lamp. `scene.sky.casts_shadows = False` is the fast form and leaves both out, for the whole film: a 1080p frame of 260 boxes then takes 4.5 ms and not 9.8 on a data-centre card, one that is half a mirror, water and chrome, 7.5 ms and not 47.

### Solids of your own

The ready-made solids are the raw material. What makes a thing look made and not placed is where two of them meet, that no edge is a knife's, and that it has been used:

```python
import palladion as P

wood, brass = dict(color="#7a4a2b", roughness=.55), dict(color="#b98d4f", metalness=1, roughness=.3)

box = P.Difference(P.Box(1.2, .8, .6, bevel=.02, **wood), P.Box(1.08, .68, .6).move_to((0, 0, .08)), bevel=.008)
foot = P.Extrusion([(0, 0), (.05, 0), (.05, .02), (.02, .06), (0, .06)], **wood,          # a moulding, mitred at its corners
                   along=[(.6, .4, -.3), (-.6, .4, -.3), (-.6, -.4, -.3), (.6, -.4, -.3), (.6, .4, -.3)])
knob = P.Weathered(P.Union(P.Sphere((0, -.48, 0), .05), P.Tube([(0, -.4, 0), (0, -.48, 0)], (.05, .02)), inner_radius=.02), "bronze")
stone = P.Weathered(P.Relief(P.Sphere(radius=.3), "rock", seed=2), "stone").move_to((1.1, -.2, -.1))

scene = P.Scene()
scene.add(P.Box(8, 8, .1, color="#8d8578", roughness=.9).move_to((0, 0, -.36)), box, foot, knob, stone)
scene.camera.set(look_at=(.2, 0, 0), distance=4, azimuth=-65 * P.DEGREES, elevation=22 * P.DEGREES)
scene.play(scene.camera.animate.orbit(25 * P.DEGREES), run_time=3)
P.run(scene)
```

- **Joined, cut, shared:** `P.Union(a, b, ...)`, `P.Difference(a, b, ...)`, `P.Intersection(a, b, ...)` make one solid of several, as they make [one shape of several](#shapes-from-shapes). `inner_radius=.03` fills the seam as a cast or a weld has it, and grows limbs out of a body; `bevel=.005` on the other two rounds the rim of the cut. Each part keeps its colour unless you say one for the whole; what is cut away shows the `inside=` of the first. They take a model too, if it is closed. What you give is taken as it stands on that line, needn't be added, and may change later without effect: for a cut that moves while the scene plays there is `cut_by`.
- **`P.Rounded(solid, .02)`** rounds all outer edges of any solid. Nothing real has an edge without a radius: that thin line of light is much of what one takes for real. Where a solid has a `bevel=` of its own, take that: it is exact and light.
- **`P.Tube(points, radii)`** is a round body along a way, one radius or one for each point: a neck, an arm, a branch, a horn. Several, joined with an `inner_radius=`, are a creature.
- **A shape along a way:** `P.Extrusion(shape, along=way)`: a moulding, a picture's frame, a gutter, a road, a ribbon. `way` is points or a curve; it runs smoothly through points and is mitred where it turns by more than `crease=`, 30° unless you say: `crease=P.PI` has no corner at all. The origin of the shape's own drawing runs on the way, its x to the right as one goes and its y up. `size=(1, .6, 0)` and `turn=(0, P.PI)` change along it, by a list or by a function from 0 to 1, and `up=P.OUT` keeps a road level.
- **A relief on any solid:** `P.Relief(solid, "rock")`, or `"stone"`, `"clay"`, `"plaster"`, `"hammered"`, `"bark"`, `"cracked"`, `"concrete"`, `"wood"`; `height=` is how far it goes and `size=` how large the largest thing in it is, in metres, and `seed=` another one of the kind. Your own is a function of all the points at once: `P.Relief(coin, lambda r: .002 * P.noise(r.place, .01, "cells"))`. It is for what changes the outline or throws a shadow; what is finer belongs into the [material](#a-surface-of-your-own), as `at.uneven`.
- **What has been used:** `P.Weathered(solid, "painted metal", color="#3b6f5c")` rubs the edges bare, lays dirt in the hollows and dust on what faces up. It is made of `"painted metal"`, `"painted wood"`, `"steel"`, `"rusty iron"`, `"bronze"`, `"copper"`, `"stone"`, `"concrete"`, `"terracotta"`, `"plaster"`, `"wood"`, `"rough wood"`, `"leather"` or `"plastic"`. Wood that is planed and waxed needs no relief under it: its rings and fibres are in the look, and hands make its edges darker and smoother; `"rough wood"` was sawn and left outside. `wear=`, `dirt=`, `dust=` and `growth=` (rust, patina, lichen) go from 0 to 1, and a thing ages before our eyes by `crate.animate.set(wear=.8, dirt=.7)`. Join the parts first, so that dirt lies along their seams.
- **How fine:** the mesh follows the smallest radius that you ask for. `finest=.002` says it in metres; half as large is four times the triangles.
- **`P.noise(places, size, kind=)`** gives a number for each of an array of places, `"soft"`, `"ridges"`, `"billows"`, `"cells"`, `"cracks"` or `"pieces"`, for points and rows of your own. Its soft kind is a shader's `noise`, number for number.

### Land

```python
import palladion as P

land = P.Terrain(400, 400, 70, "mountains", seed=3)
spots = P.Rows.on(land, 1800, gap=2.5, up=P.OUT, size=lambda r: .6 + .7 * r.chance,
                  where=lambda r: (r.place[2] < 24) & (r.normal[2] > .72))
trees = P.Copies(P.Cone(1.6, 7, color="#2f4a2c", roughness=.9).shift(3 * P.OUT), spots)

scene = P.Scene(sky=P.ClearSky(elevation=25 * P.DEGREES, clouds=.3, from_camera=70 * P.DEGREES))
scene.add(land, trees, P.Haze(half_at=900))
scene.camera.set(look_at=(0, 0, 25), distance=430, azimuth=-70 * P.DEGREES, elevation=13 * P.DEGREES)
scene.play(scene.camera.animate.orbit(12 * P.DEGREES), run_time=5)
P.run(scene)
```

`P.Terrain(width, depth, height, kind)` is land that rivers have cut and slopes have slid on, so that its valleys lead somewhere: `"mountains"`, `"hills"`, `"canyon"`, `"dunes"` or `"island"`, whose sea is at z = 0 (add a [`P.Sea`](#water)). `rain=` from 0 to 1 is how long the water worked, `seed=` another land. Rock, scree, soil, grass and snow lie by how steep and how high it is and where water runs; they are fields of its `material`, `land.material.animate.set(snow=.3)` for a winter that comes down, and `color=` replaces them all. For land of your own drawing `ground=lambda x, y: ...` gives the large forms, x and y two arrays in metres, and the water does the rest. [`P.Rows.on(land, ...)`](#scatter-things-over-a-surface) plants it; `land(x, y)` is how high it lies, `land.point_at(x, y)` that point, of numbers, arrays or values that change: `cart.always.move_to(land.point_at(way.value, 0))`. Light it low and from the side, and give it a `P.Haze`: that is what makes it large.

### A lamp of your own

```python
import palladion as P

scene = P.Scene(camera=P.Camera(look_at=(1.6, 0, .8), distance=13, azimuth=-80*P.DEGREES, elevation=18*P.DEGREES))
floor = P.Box(14, 10, .1, color=P.GREY_B).move_to((0, 0, -.05))
ball = P.Sphere(radius=1, color=P.BLUE).move_to((0, 0, 1))
door = P.Box(1.6, .2, 2, color="#203040", roughness=.15).move_to((4, 0, 1))

key = P.Lamp((-4, -5, 6), size=(2, 2), aim=ball)
moon = P.Lamp(direction=(.8, .5, .6), color="#89a9ff", strength=.4)
scene.add(floor, ball, door, key, moon)
scene.play(ball.animate.shift(2*P.RIGHT), key.animate.set(strength=1.5, size=(4, 1)))
scene.play(key.animate.aim_at(door), P.FadeOut(moon))

glint = P.Lamp((2, -6, 5), size=(1, .6), strength=.5).mirror_in(door, at=(4, -1, 1), distance=4)
scene.play(P.FadeIn(glint))
P.run(scene)
```

- **What a lamp is follows from its words,** for solids and for drawings alike. **`P.Lamp((-4, -5, 6), size=(2, 2), aim=ball)`** is an evenly bright panel that shines at the ball, or at a figure or a part of one, `aim=girl["head"]`, wherever either goes; the larger, the softer its shadows and highlights. **`P.Lamp(direction=(.8, .5, .6))`** is far away on that side, a sun or a moon. **`P.Lamp((2, 1), front=1.4, reach=4)`** is for [drawings](#light-on-a-drawing) alone, at that place of the picture or where an object is, 1.4 in front of it: near it, and it lights an edge; further, and it lights the front. At `reach` from it its light is half as strong. A lamp isn't seen.
- **`strength=1` is a well exposed picture** by that lamp alone, measured once as it comes on, so there is no number to find; a second lamp is usually weaker. `power=` in lumens (a panel) or `illuminance=` in lux says in units how it is made. Whatever its unit, **`strength` is how strongly it burns: 1 as it was made, 0 off**: `lamp.strength = P.stops({0: 0, 1.2: 1})` lights it slowly, `lamp.animate.set(strength=0)` puts it out.
- **Every number is its own**, in `.animate.set(...)` as in `lamp.set(strength=1 + .1*X.sin(9*P.time()))`, which flickers; `strength`, `front`, `reach` and `soft` are trackers as well, `lamp.strength.animate.set_value(2)`. **A sun goes round:** `moon.direction.animate.set_value((-.3, .5, .6))` takes the shortest way round, where `.animate.set(direction=...)` goes straight. It has a `color=`, moves, fades and is copied as a dot is. A lamp is no shape: from one to another it is `P.FadeTransform(a, b)`.
- **On drawings its light may have a shape**, a window's or a tree's: `through=`, `behind=`, `away=` and `soft=`, [below](#light-through-a-window-behind-leaves). One that hangs in a drawn room or street has `front=ground.under(foot)`, [below too](#light-and-shadow-on-the-ground). A lamp that lights solids has none of these yet, and says so.
- **It casts shadows**, softer the larger it is; `casts_shadows=False` takes them away, for the whole film. In its shadows is what the lit things throw back, and under lamps far away alone a little daylight; under a panel alone they are deep, and want a second lamp or a sky. `P.Scene(fill_light=0)` leaves both out.
- **What glints of it and what doesn't:** `P.Lamp((2, -6, 3), size=.4, aim=ball, diffuse=0)` only sets a glint, as the light in an eye; with `specular=0` it brightens the dark side and leaves no spot on what is polished. Both may be any number and move: `key.animate.set(specular=.2)`. A sky has the same two words, `P.SkyPicture("dusk.hdr", diffuse=0)` or later `scene.sky.specular = 0`: seen, mirrored and lighting nothing, or the other way about.
- **A lamp for some things:** `P.Lamp((2, -6, 5), size=(1, 1), aim=ball, only=[ball, door])` lights those and all that is in them, `exclude=floor` everything but the floor, for the whole film. Nobody sees where its light ends, for its shadows on what it lights are thrown by what it lights.
- **A highlight where you want it:** `glint.mirror_in(door, at=point, distance=4)` stands a panel where the camera sees it in the door at that point, as in a mirror; `glint.always.mirror_in(...)` keeps it there while camera and door move. It throws no shadows then unless it says `casts_shadows=True`, for the place is often below the floor.
- **A drawing beside solids** is lit by the same lamp, from where the camera sees it: `scene.add(key)`, and `fox.set_light(key)` ([below](#light-on-a-drawing)). A lamp that is only given to the drawing and not added stands in the picture, x to the right and y up, as in a scene of drawings.

### Water

```python
scene = P.Scene(fps=24)
sea = P.Sea(wind=(5, 6))                          # metres a second, the way it blows; a number blows along +x
boat = P.Model("trawler.glb").always.float_on(sea)
scene.add(sea, boat)
scene.camera.set(look_at=(0, 0, 4), distance=95, azimuth=-70 * P.DEGREES, elevation=5 * P.DEGREES)
sea.add_wave(14, at=(30, 20), when=7)             # one great wave, 14 high, its crest there at second 7
scene.play(sea.animate(run_time=6).set(wind=17))  # the wind rises, and the same waves grow
```

One unit is a metre here. The sea lies at z = 0 and reaches to the horizon, whatever the camera does. Foam comes where waves fold and thins behind them. Nothing is simulated, so a frame drawn alone is the film's. [`examples/open_sea`](../examples/open_sea/scene.py) is a scene to start from.

- **The wind makes the waves**: 2 ripples the water, 8 breaks a crest here and there, 14 is rough, 24 a storm. `fetch=` is how many metres of open water it has blown over: 2e4 makes short steep waves, 3e5, the open sea, long ones. `swell=` is how high the long waves are that come from elsewhere, and `foam=` how much of it there is beside what such a wind makes.
- **A lake, a harbour, a canal** has a `size=(width, length)`, about `at=`. That is its fetch, too: `P.Sea(wind=5, size=(12, 400), depth=2.5)`. `current=(0, 2)` carries the waves along as a river does, and what drifts on them; `rain=.8` leaves its rings.
- **Clear water** shows what lies under it: `ground=land` is a function `land(x, y)` that gives how high the ground is, below 0 under water. `ground_color=` is a colour or a picture of it from above, `clear=` how many metres down one sees. Where the ground comes up the waves break into surf. The land above the water is yours to draw, by the same function: `P.ParametricSurface(lambda u, v: (u, v, land(u, v)), ...)`.
- **What floats**: `x.always.float_on(sea)` has a thing rise, lean and drift with the waves from where it was placed, as it would lie on still water at z = 0. A long ship goes with long waves alone. All else that a script does with it is done as on still water, before or after: `boat.animate.shift((40, 0, 0))` sails it over the waves. `drifts=False` holds it as an anchor does. In place of the sea any function `f(x, y)` of the height does: a cart on hills, a leaf on a drum. `sea.point_at((x, y))` is the point of the surface there at each moment, for a label, a gauge, a camera: `buoy.always.move_to(sea.point_at((3, 9)))`.
- **What goes through it leaves waves**, with nothing said: what floats has a wake by its length, breadth, draught and speed, the V behind it with the short waves on its arms, bent where it has turned, and white water behind a hull that goes fast for its size. `x.always.float_on(sea, wake=2)` makes it twice as high, `wake=0` none. What doesn't float says it once: `sea.feels(ball)`, `sea.feels(whale)`: rings where it falls in or comes up, a wake as it goes along under the surface, the fainter the deeper. It takes any motion, a key, a formula, a path; a thing that already moves when the film begins has come the same way before, so its wake is there in the first frame. Up to eight things a sea, the largest. What floats rides the sea's own waves and no wakes.
- **Thousands that float**, pack ice, leaves, a fleet, flotsam: `P.Copies(floe, P.Rows(place=spots, size=sizes)).always.float_on(sea)`. Each rides the waves longer than itself, at once; a heavy ship, which answers late, floats by itself. It costs hardly more than copies that lie still, and `floes[17]` can still be followed by a camera or a label.
- **One wave, directed**: `sea.add_wave(height, at=, when=, length=, way=)`, its height from trough to crest, lets waves meet so that one stands there and then, and it goes down again as real ones do. `when=` takes seconds, an item of the timeline or a cue.
- **Your own**: `spectrum=lambda kx, ky: ...` says how much of the height's variance each wave number has; `shape_by=lambda x, y: ...` is a formula under all the waves, a height or `(dx, dy, dz)`; `material=P.PaintedMaterial(["#14284f", "#285a92", "#7fb0c4", "#fbf6e6"])` paints it, dark where one looks into the water and lighter where it mirrors the sky, with the last colour for foam. A `ShaderMaterial` of your own gets the waves as the surface's shape.
- **Light**: half of what one sees of water is the sky. A scene that says nothing about light has a clear one with a few clouds; say your own, `P.Scene(sky=P.ClearSky(elevation=3*P.DEGREES, from_camera=180*P.DEGREES))` for a sunrise with its path of light on the water. Its `haze=`, 1 on a fair day, softens the sky's edge; `P.Haze(half_at=4000, floor=0, height=60)` lies on the water and leaves the sky above it clear.
- **A splash seen from near** is worked out as a liquid: `scene.add(ball, P.Liquid(sea, touches=ball))` makes a box of the sea about where the ball meets the water into one that breaks, throws a crown and drops, foams and pours off what comes up; at its rim it is the sea. It goes along with what moves, a boat's bow too. `size=(4, 4, 2)` says how large the box is, along x, along y and down, `finest=.02` its cells, `around=(x, y)` where it lies if not about the thing. What is loose floats and is thrown about in it: `P.Loose(crate)` with `P.Liquid(sea, touches=crate, size=...)`. It is baked as cloth is, up to four in one sea. The sea's sheet is open where it lies, so it is added or removed at once and doesn't fade. From afar leave it out: the rings and the white patch are there without it.
- Waves of the sea itself that break over are not there. It is drawn on Linux so far.

### Thousands of one thing

`P.Copies(thing, rows)` draws a solid, a model or a group of them once for each row of a table. A hundred thousand cost a script and a frame hardly more than a few, where a loop of `P.Sphere` is slow from some hundreds on:

```python
import numpy as np
import palladion as P
from palladion import expr as X

rng = np.random.default_rng(4)
flat = rng.uniform(-9, 9, (6000, 2))
stones = P.Rows(place=np.c_[flat, np.zeros(6000)], size=rng.uniform(.04, .16, 6000), late=rng.uniform(0, 1, 6000),
                turn=lambda r: P.turn(r.number, P.OUT),
                tint=lambda r: P.interpolate_color(P.BLUE_E, P.TEAL_A, r.late))

scene = P.Scene()
ground = P.Box(20, 20, .1, color=P.GREY_E).shift(.05 * P.IN)
field = P.Copies(lambda r: P.Box(bevel=.1, color=r.tint, roughness=.6), stones)
scene.camera.set(look_at=field[17], distance=6)
name = scene.camera.label(P.Text("the 17th", font_size=24), at=field[17], side=P.UP)
scene.add(ground, field, name)
scene.play(scene.camera.animate.orbit(60 * P.DEGREES), run_time=4)
P.run(scene)
```

- **`P.Rows(name=values, ...)`** has a column for each name: an array with a value a row, one value for all, or a function of the row, worked out at every moment: `place=lambda r: (r.x, r.y, .2*X.sin(X.time() + r.x))`. A row has its columns, `r.tint`, its `r.number` and the `r.count` of them all. The names are yours but for those that say where a copy stands: `place`, `turn` (an angle about z, `P.turn(angle, axis)`, `P.turn(x=ahead, z=normal)` for where its own axes point, or a rotation matrix), `size` (one number, or three), `shown`, and `which`.
- A row's function can read a stored `P.Field` or [a field a shader makes](#a-field-that-a-shader-works-out): `place=lambda r: (r.x, r.y, waves(r.x, r.y)[2])`. With a shader you can ask for a mean, `waves(r.x, r.y, width=r.size)`; the values are the card's alone, so a camera or label cannot follow that place.
- **What each has of its own:** make the thing by a function of the row, as here. A colour, a `roughness`, a `metalness`, an `opacity` and an `emission` may differ, and so may what a material of [your own](#a-surface-of-your-own) or a [painted](#a-surface-that-is-painted) one is given: `lambda r: P.Cube(material=P.PaintedMaterial(r.tint, fill=r.fill))`. A shader number that depends on the row holds its value at the opening of the shutter, like the other looks by row. A number shared by all copies follows the shading instant. The shape is one for all, but for its bending (next): scale it by `size`, or copy a list of things and say `which`, from 0, each row is: `P.Copies([oak, birch], P.Rows(place=spots, which=kinds))`.
- **Each bent its own way:** [`bent_by`](#bend-all-of-it-at-once) on the thing may read the row, so that no two reeds lean alike and each sways in its own time: `P.Copies(lambda r: reed.copy().bent_by(lambda x, y, z: (x + (r.lean + .1*X.sin(2*X.time() + r.late))*z*z, y, z)), rows)`, with x, y and z the thing's own. Copies whose rows say the same in the columns that it reads are worked out once together, so 256 different leans over 60,000 reeds cost far less than 60,000. For some tens of thousands make the thing a `P.Mesh` with as many rows of points as the nearest one needs to look round, 6 to 16: past two million triangles over all copies it is no longer divided for you. A mesh and a solid of the library bend so, a formula's surface not yet.
- **A simulation** is `P.Rows.from_samples(fps, dict(place=positions, turn=turns), size=sizes)`, each array moment by row by numbers. Between two moments a copy goes straight on, or by its `velocity=` and `spin=` where they are among the samples: with them 24 a second look smooth. `there=` says which rows exist at a moment, and `time=.25*X.time()` plays it slowly.
- **The whole field** is an object: move it, turn it, fade it, `P.FadeIn(field)`. One copy, `field[17]`, is there to be read: a label stands beside it, the camera follows it, `field[17].get_center()` places something else.
- A row may read another, `nodes[r.start].place`, so that the edges of a network follow its nodes.

### Cloth and wind

`P.Cloth` is worked out by the engine: say what it is, what holds it, what it touches and what blows, and the folds come by themselves. Lengths are metres, so make things in their real size. A flag:

```python
import palladion as P

scene = P.Scene()
pole = P.Cylinder(radius=.03, height=4, color=P.GREY_B)
flag = P.Cloth(width=3, height=2, fabric="nylon", pinned=(P.LEFT, pole), color="#b03020")
flag.next_to(pole, P.RIGHT, buff=0, aligned_edge=P.OUT)
scene.add(P.Wind((7, 0, 0), gusts=.5), pole, flag)
scene.camera.set(look_at=flag, distance=7)
scene.wait(6)
P.run(scene)
```

And a cloth that falls over a table and lies still:

```python
import palladion as P

scene = P.Scene()
floor = P.Box(6, 6, .1, color=P.GREY_D).shift(.05 * P.IN)
table = P.Cylinder(radius=.5, height=.75, color="#6b4a2f").next_to(floor, P.OUT, buff=0)
cloth = P.Cloth(width=1.8, depth=1.8, fabric="linen", touches=[table, floor], color="#d9cfb8")
cloth.next_to(table, P.OUT, buff=.1)
scene.add(floor, table, cloth)
scene.camera.set(look_at=table, distance=4, elevation=25 * P.DEGREES)
scene.wait(3)
P.run(scene)
```

- **How it stands:** `width` and `height` stand up with their front to you, `width` and `depth` lie flat. Or give a closed flat shape, or its corners, as its cut, made where it is to lie: `P.Cloth([(0, 0, 0), (2.8, 0, 0), (0, 0, 5.4)], fabric="canvas")` is a sail, `P.Cloth(P.Annulus(.15, .9), fabric="wool")` a skirt laid flat, with its hole for the waist. Any mesh, solid or surface makes cloth of its own shape, as wide as it stands there and with its picture on it: `P.Cloth(P.Mesh(...))` is a tent or a coat out of a file, `P.Cloth(P.Sphere(radius=.4), fabric="linen")` a sack that crumples as it lands. Add the cloth and not the mesh.
- **`fabric`** says how heavy and how stiff it is, and so how wide its folds are: silk, chiffon, nylon, cotton, linen, wool, denim, canvas, leather, rubber, paper. `print(P.Fabric("silk"))` shows its numbers, and `P.Fabric("silk", weight=.12)` changes one. How it looks is yours, as on any mesh: `color=`, an `ImagePaint` over the whole piece, `roughness=`. Its edges are hemmed as such a fabric is sewn; `hem=0` leaves them raw, `hem=.05` makes them wide.
- **`pinned`** holds an edge or a corner, `P.LEFT`, `P.LEFT + P.OUT`, or a place on it; with something, `(P.LEFT, pole)`, it goes along with that; a list pins several. A corner and a place hold a small patch, sewn up as on a real sail. A place is counted in the scene as the cloth lies when you pin it; `(0, 0, 1)` and the like are directions wherever the cloth has such an edge. `clew = sail.pin((2.8, 0, 0), to=boom, slack=.05)` ties it on a rope of 5 cm, before the first play; `scene.play(clew.animate.set(slack=.5))` pays the rope out, and `sail.release(clew)` lets go at that line of the story, `sail.release()` everything.
- **`touches`** names all that it lies on or meets: solids, meshes, surfaces, groups of them, as they move and bend. What isn't named it falls through, the floor too. It meets itself in any case. It has to begin outside of what it touches. It pushes only what is loose itself (`P.Loose`, below).
- **`P.Wind(velocity, gusts=.3, lumps=1.5)`** blows on every cloth and every smoke in the scene (`only=`, `exclude=`). 2 metres a second stir a curtain, 6 fly a flag, 15 are a storm. Folds that hang behind others lie in their lee. `scene.play(wind.animate.set(velocity=(12, 3, 0)), run_time=2)` turns and freshens it.
- **On a ship or a cart,** put it in the group that moves: it feels the way as wind, and every start, stop and turn. `inertia=0` leaves that out.
- **When it begins:** a pinned cloth in a wind has been flying for two seconds already; anything else, one on slack ropes too, starts from where you put it. `settle=3` lets it move three seconds before the scene does, so that a tablecloth lies there from the first frame.
- **What it costs:** it is worked out once, and kept. A colour, a camera or a lamp costs nothing again, and a wind that turns at second 4 works out what follows second 4. `--draft` works it out coarsely in a fraction of the time, for trying out winds, pins and timing: what a wind, a pin and a pull do is right, but what falls and folds by chance falls otherwise in the final, so look at the final before you time anything to a fold. No finished video is made of a draft. Left to itself a cloth has 3,000 to 50,000 points, as close as its fabric folds: 11 mm for cotton, 8 for silk where the piece is small enough. `spacing=` says it, in metres; half of it costs six times as much. For a close shot of a napkin say `spacing=.005`.

### Things that fall, stack and roll

`P.Loose` lets solids go: they fall, slide, stack, roll and knock each other over by themselves. Say which are loose, what they are made of and what stands in their way. A steel ball into a tower of blocks:

```python
import palladion as P

scene = P.Scene()
floor = P.Box(6, 6, .1, color="#8d8377").shift(.05 * P.IN)
blocks = P.Group(*[P.Box(.08, .04, .04, color=("#c89b6a", "#9a6b3f")[k % 2]).shift((0, 0, .02 + .04 * k)) for k in range(12)])
ball = P.Sphere(radius=.03, color=P.GREY_B, metalness=1, roughness=.2).shift((-.7, 0, .25))
loose = P.Loose(blocks, ball, touches=floor, held=ball, kind={blocks: "oak", ball: "steel"}, velocity={ball: (4, 0, .5)})
scene.add(floor, loose)
scene.camera.set(look_at=(0, 0, .2), distance=1.6)
scene.wait(1)
loose.release(ball)
scene.wait(3)
P.run(scene)
```

- **What is loose:** solids, meshes and models, in their real size, for a coin turns faster than a millstone. A group is its members, each by itself; `together=hammer` names a group that holds together as one. They keep their true shape, so a cup holds what falls into it and a ring stays on its peg. What is flat or open, a sheet, has no weight: give it a thickness, or make it cloth.
- **`touches`** names what else they meet, which only the scene moves: a floor, a tray that tips, a figure that walks through them or kicks one, `touches=[floor, girl]`, a surface that swells by a formula, a thousand pegs that are `P.Copies`, each where its row says, standing or moved by its columns. What isn't named they fall through. They meet each other in any case.
- **`kind`** says how heavy a thing is, how it grips and how it bounces: wood, oak, cardboard, paper, stone, brick, concrete, clay, glass, porcelain, ice, steel, brass, gold, aluminium, plastic, rubber, cork, foam; a dict gives each its own, and may name what is touched. `mass=` (kilograms), `friction=` and `bounce=` (0 to 1) say it otherwise, and may be dicts too.
- **From which line on:** they are loose from the line that says so, and stand as the plays before it left them. What is stacked with care stands until something hits it. What is `held` stays in your hands: animate it, then `loose.release(ball)`, and it goes on as fast as you moved it, which is a throw. Or say how it goes: `velocity=(4, 0, .5)`, metres a second, `spin=(0, 0, 6)`, radians a second about that direction.
- **Cloth and loose things** move each other where one names the other: `P.Loose(balls, touches=[floor, sheet])`, or `touches=[floor, balls]` of the `P.Cloth`. A sheet sags under what falls into it and wraps it, a cloth that falls over blocks lies on them and goes over with them, and one that is pulled fast from under cups leaves them standing if it is smooth, silk, and drags them along if it is slow. Both still name the floor. What a cloth is pinned to may be loose as well, and each pulls the other: a flag, `pinned=(P.LEFT, pole)`, goes down with its pole, and a crate hangs under a parachute by `chute.pin(place, to=crate, slack=2.3)` for each of its lines. One cloth in a `P.Loose` for now, and it stands still itself or by its pins: not in a group that moves.
- **Many** are copies: `P.Loose(P.Copies(P.Sphere(radius=.01), P.Rows(place=places)), touches=bowl)`, each by itself. Columns `size`, `velocity`, `spin` and `mass` say each one's own, and `kind=` may name what is copied. Begin them apart from each other: two that begin in each other are parted slowly, and the build says which they are.
- **What breaks:** `vase = P.Shards(P.SolidOfRevolution(profile), 60)` is the vase in about 60 pieces that fit into each other, and looks as it did. `P.Loose(vase, touches=floor, kind="porcelain")` lets it fall: it stays whole until something hits it too hard, breaks where it was hit, and goes on breaking as it lands. How much it bears comes with its kind, from glass to steel; `holds=3` says it yourself, the metres a second at which it begins to break where it meets something hard. `at=(x, y, z)` makes the pieces small there and larger further off, `rough` from 0 to 1 makes the breaks flat or crooked (.75 unless you say so), `inside` is their colour, and another `seed` breaks it another way. `vase.copy()` is a second vase that breaks by itself, and one of the pieces, `vase[3].copy()`, a shard that is glued to nothing. Any closed solid, mesh or model will do, and its hollows stay hollow; its colours by value, its pictures and its vertices' colours stay on the pieces as they were on the whole. A surface's thin lines don't: make that with `lines=False`. What you see through, a pane, shows its breaks before it is hit.
- **What hangs and turns:** `joints=` of the `P.Loose` hold things to each other, to what they touch or to a place of the scene. `P.Hinge(door, frame, at=(-.5, 0, 1), axis=P.OUT)` turns about that line alone, and without `axis` any way, as a shoulder; `P.Tether(lamp, beam, at=(0, 0, 2), to=(0, 0, 3))` is a rope that isn't seen and touches nothing, as long as the way between the two or `length=`, and it may go slack. `bears=50` is how many kilograms tear it. Say them before the first play that shows what they hold, with `held=` what is to be let go later: a joint is there from the beginning.
- **Ropes:** `rope = P.Rope((0, 0, 3), (0, 0, 1.2), ties=(beam, bucket))` is one of the things, `P.Loose(rope, bucket, touches=beam)`: it hangs, swings, lies over things, falls in a heap and pulls what it is tied to. Each of `ties` is a thing, True for the place where that end is, or None for a loose end. With `length=1.8` it hangs through between two places, and through more than two it goes as they say, over a beam. `kind` is hemp, cotton, nylon, cable or rubber, `radius` half its thickness. A lantern on it: `joints=P.Hinge(lantern, rope, at=(0, 0, 2))`; `P.Tether(lantern, rope)` holds it to half way along. Until it is loose a rope is moved, turned and sized as anything is, alone or with what hangs on it, `P.Group(rope, lantern).shift(P.RIGHT)`; twice as large it is twice as thick.
- **What follows them** follows: `scene.camera.set(look_at=ball)`, a label by `scene.camera.label(words, at=ball)`, what is put at `ball.live.get_top()` or at `field[17].get_center()` of copies. It follows at once: a spring or an updater can't follow them yet, and says so. Colour, light and fading stay yours. How they stand and turn is the engine's from then on.
- **Not yet:** a `.copy()` of a loose thing is not loose; name each in the `P.Loose`. Its parts keep their places and their shape while it is loose.
- **`P.Scene(gravity=1.62)`** is the moon, for cloth and smoke too; three numbers pull another way.
- **What it costs:** worked out once and kept, as cloth is. A tower takes seconds, 600 coins that spill take a quarter of a minute.

### Water, milk, honey

`P.Liquid` is worked out by the engine as cloth is: say what holds it and how full, move the vessel, and it is poured, splashes and comes to rest by itself. In real sizes, metres. A jug into a glass:

```python
import palladion as P

def vessel(r, high, wall=.003):                                    # an outline of (radius, height), turned about z
    return P.SolidOfRevolution([(0, 0), (r, 0), (r, high), (r - wall, high), (r - wall, .006), (0, .006)], clear="glass")

scene = P.Scene(fps=30)
table = P.Box(1.6, 1, .04, color="#8a5a34").move_to((0, 0, -.02))
glass = vessel(.036, .1).shift((.11, 0, 0))
jug = vessel(.048, .15).shift((-.03, 0, .19))
water = P.Liquid(jug, "water", level=.6, touches=[glass, table])
scene.add(table, glass, jug, water)
scene.camera.set(look_at=(.02, 0, .13), distance=.95, azimuth=-86*P.DEGREES, elevation=9*P.DEGREES)
scene.play(jug.animate(run_time=2.5).rotate(78*P.DEGREES, axis=(0, 1, 0), about_point=(.018, 0, .33)))
scene.wait(1)
P.run(scene)
```

- **How much:** `level` from 0, the bottom of the hollow, to 1, its brim, or `litres=.3`. The vessel is any closed solid, mesh or model with a hollow that holds it as it stands when the scene begins, a wall and all, not a bare sheet. `P.Liquid(block, whole=True)` is all of the block, which falls as the scene begins: a wave from behind a dam, a drop from a ball. The block itself is seen only if you add it.
- **`touches`** names all it meets besides, as they move: the glass, the table, the floor. What isn't named lets it through, and what falls past everything is lost far below.
- **Kinds:** water, tea, coffee, wine, white wine, beer, whisky and oil are clear, syrup and honey clear and thick; milk, cream, juice, ink, blood, chocolate and paint are not. `color=` and `clear=` give another look, `thick=` another thickness, pascal seconds: water .001, honey 8. Thick ones run slowly, pile up and coil.
- **`finest`** is how small the smallest is that it shows, in metres; a fortieth of its vessel if left out. A thin stream wants three or four of that across it. Half of it takes about ten times as long, so set the shot up with `--draft`.
- **A tap,** a hose, a spring, a fountain: `tap = P.Tap((0, 0, .4), radius=.006, speed=1)` is a mouth that liquid comes out of, downwards or along `direction=`, and `P.Liquid(tap, "water", touches=[basin, table])` what comes. `scene.play(tap.animate.set(open=0))` shuts it; `speed` and `spread` (a spray) change the same way, and it is moved and turned as any thing is. `P.Liquid([basin, tap], level=.3)` has liquid in the basin from the start. The mouth isn't seen: draw the pipe and put the mouth at its end, leaving the pipe out of `touches`. 6 mm at 1 m/s gives a litre in nine seconds.
- **It moves what is loose:** a cork, a paper boat, ice in a glass, crates that a wave carries off. `loose = P.Loose(cork, die, touches=[tub, floor], kind={cork: "wood", die: "glass"})` and `P.Liquid(tub, "water", level=.6, touches=[cork, die])`: what is lighter than the liquid floats, what is heavier sinks and lies on the bottom, and both splash. A loose vessel that is knocked over spills what it holds. Name all that is loose in one `P.Loose`, added to the scene itself. With all else that a liquid touches 32 things at most.
- Two liquids don't mix, and air is nothing to it: a bubble closes, a bottle turned over doesn't glug.

### Sand, snow, mud

`P.Heap` is worked out in the same way, for what keeps its shape until too much is asked of it, and then slides, runs or breaks. A boot in snow, a castle that falls in, a wheel in mud, sand out of a hand:

```python
layer = P.Box(1.1, .7, .16).shift((0, 0, .08))                      # what is filled as the scene begins; it isn't seen itself
boot = P.Box(.16, .1, .14, color="#c8442c").shift((-.25, 0, .27))
scene.add(ground, boot, P.Heap(layer, "snow", whole=True, touches=[ground, boot]))
scene.play(boot.animate(run_time=.5).shift((0, 0, -.155)))
scene.play(boot.animate(run_time=.5).shift((0, 0, .3)))             # its print stays
```

- **Kinds:** "sand" and "gravel" run and lie at their own angle; "wet sand", "earth", "snow" and "packed snow" (a snowball) hold together and break into lumps, and snow stays pressed; "powder snow" is as light as dust; "mud" and "clay" flow slowly and cling. `color=` and `material=` give another look.
- **How much, what it meets, how fine:** all as for a liquid. `P.Heap(sandbox, "sand", level=.6)` fills a box; `whole=True` is all that lies in a thing, a layer, a ball, a tower; out of a `P.Tap` it is poured and piles up. What it touches presses into it, drags through it and throws it up, and what is loose in a `P.Loose` falls on it, sinks in and is carried off.
- **A look of your own** that has a pattern goes along with what slides by itself: a `ShaderMaterial` finds in `at.own`, and so in `at.noise` and `at.uneven`, where its pattern has come to lie.
- It stands on what `touches` names: without a ground it falls. A layer needs some 15 times `finest` in depth before a print in it looks soft.

### Smoke, steam and dust

`P.Smoke((0, 0, 5), radius=.5, kind="wood")` is worked out by the engine as cloth is, but **no frame shows it yet**: a film with one has everything but the smoke, and says so as it is built. Until it is drawn, make smoke with [`P.Cloud`](../python/palladion/three_d/clouds.py) and a function that places its puffs, or with the rows of a simulation of your own, as "A cloud" and "Smoke, a plume" above say.
### Scatter things over a surface

`P.Rows.on(thing, count)` gives rows that lie on a solid, a mesh, a model, a formula's surface or a group of them, and stay on it as it moves, grows, bends or changes shape: hair, scales, grass, trees, rivets, drops, lights, brush strokes.

```python
import palladion as P
from palladion import expr as X

scene = P.Scene()
hill = P.ParametricSurface(lambda u, v: (u, v, .5 * X.sin(.9 * u + X.time()) * X.cos(.8 * v)), u_range=(-4, 4), v_range=(-3, 3), color=P.GREEN_E)
trees = P.Rows.on(hill, 260, gap=.22, up=P.OUT, size=lambda r: .7 + .6 * r.chance, where=lambda r: r.normal[2] > .85)
wood = P.Copies(P.Cone(.08, .35, color=P.TEAL).shift(.17 * P.OUT), trees)
ball = P.Sphere(radius=.7).move_to((0, 0, 1.8))
hairs = P.Rows.on(ball, 9000, up=lambda r: r.normal + 1.1 * P.IN, tint=lambda r: P.interpolate_color(P.MAROON_A, P.MAROON_D, r.chance))
fur = P.Copies(lambda r: P.Cone(.012, .24, color=r.tint).shift(.12 * P.OUT), hairs)
scene.add(hill, wood, ball, fur)
scene.play(ball.animate.shift(P.RIGHT), run_time=2)
P.run(scene)
```

- **How many:** a count, or `gap=`, how near two may come, or both. A gap alone gives as many as fit. `where=` is a condition on the row, or a share from 0 to 1; `where=lambda r: ~r.inside` leaves out what would grow within another of the group's things, and `r.inside_by < .02` lets it begin 2 cm deep in one. Try a film with 300 and make it with 60,000: the first ones stay the same. `seed=` deals anew. **Places that you have** need no count: `at=points` takes the nearest on the thing to points of the scene, `uv=pairs` the places by the surface's own u and v, as `r.uv` has them: on a sphere u goes round and v from its lower pole to its upper, both from 0 to 1.
- **How they stand:** along the normal, turned at random. `up=P.OUT` keeps trees upright on a slope, `up=lambda r: r.normal + P.IN` combs fur down, and `along=` says which way each one's x lies. A direction, `along=P.IN`, is laid in as the thing stands at that line and goes with it; `along="u"` or `"v"` runs along the surface's own, the veins of a leaf. `up=P.OUT` stays the scene's: a grain belongs to the wood, a tree to gravity. A function of the row is asked at that line too, `along=lambda r: r.own - 2 * P.OUT`; one that reads the time or another thing is of the scene at every moment, as wind is. What is copied stands on its own origin, so shift a cone up by half its height. `offset=.02` lifts them all off the surface. On a leaf or a sail that is seen from both sides, `side=scene.camera` keeps them on the side that the camera is on.
- **What a row has:** `place`, `normal`, `turn`, `uv`, `chance` (its own number from 0 to 1), `r.random("tilt")` (more of them, one for every name; every row of a table has them), `grown` (how much the thing has grown since that line), `part` (which of a group's things it lies on, from 0) and `own` (its place in that thing's own space), the thing's `value` and `color` there, its picture's included, and a simulation's own numbers by name, `r.foam`. `r.image("spots.png")` is the colour that a picture of yours has at the row's u and v: fur in its colours by `tint=lambda r: r.image(coat)`, and flowers only where it is light by `where=lambda r: r.image(mask)[0]`; `alpha=True` gives how opaque it is there. `size=` is how large each is as the thing stands at that line, and it grows with the thing. State `place`, `turn` or `normal` and it takes the place of ours: `place=lambda r: r.place + r.chance * r.normal`.
- **They go by the thing alone:** add both to the scene and move the thing. They lie on it as it stands at that line, so make the rows after it has its shape.
- **Inside a thing** rather than on it: `P.Rows.inside(fruit, 90, gap=.08, where=lambda r: r.depth > .1)` spreads rows evenly through the volume of a closed thing: seeds, bubbles in a glass, cells, stars of a cluster, gravel in a jar. They go along with it as it moves, grows and bends; each is turned any way, or by `up=` and `along=`, a direction or a function of the row. `r.depth` is how far below the skin it is, `r.own` its place in the thing's own space, and `at=points` takes points of the scene that lie within. What lies within two solids of a group is filled once, sheets that only together shut a room are one solid, and one that has a hole is refused, unless `thing.closed = True` says that it counts as shut. A thing whose form changes by itself, data over time or a formula that follows the time, is refused yet.

### Paint a mark onto a thing

`P.Mark(what, on=, at=, width=)` paints a picture or a colour onto things of the 3D scene, at one place: a label, a name, a stain, a stripe that runs over a wall and its door. It has no thickness, follows any form, needs no u and v, and goes along with what it lies on.

```python
import numpy as np
import palladion as P

scene = P.Scene()
wall, door = P.Box(6, .3, 3, color=P.GREY_B), P.Box(1.2, .36, 2.2, color=P.TEAL_D).shift(1.6 * P.RIGHT + .4 * P.IN)
jar = P.Cylinder(radius=.5, height=1.4, color=P.GOLD, metalness=1, roughness=.3).move_to((-1.2, -1.6, -.8))
checks = np.zeros((8, 16, 4), np.uint8) + 255
checks[(np.arange(8)[:, None] // 2 + np.arange(16) // 2) % 2 == 0, :3] = (190, 40, 50)
stripe = P.Mark(P.ORANGE, on=[wall, door], at=(0, -1, .2), width=5, height=.25, soft=.02)
label = P.Mark(P.ImagePaint(checks), on=jar, at=(-1.2, -3, -.8), width=.7)
wet = P.Mark("#9a8f86", on=wall, at=(-2, -1, .8), width=1.4, height=.9, soft=.3, sheer=True, coat=1, blend="multiply")
scene.add(wall, door, jar, stripe, label, wet)
scene.play(door.animate.shift(.8 * P.LEFT), P.Rotate(jar, P.PI / 2, axis=P.OUT), run_time=2)
P.run(scene)
```

- **Where it lies:** where `at`, a point, is nearest to the thing, facing out there. `up=` is the way its top points, up in the scene unless you say. `facing=P.OUT` says which way it faces instead, as if it were thrown onto the thing from there: with `at=` or without, and a colour with no width then lies on all that faces that way, as snow does. It reaches as far before and behind its place as it is large, so that what stands behind has none, or `depth=`. On what turns away it thins out, from 60 to 80 degrees.
- **What it lies on:** `on=` is a solid, a mesh, a model, a group or a list of them; without it, all solids. Two that touch carry one mark over their seam, and each keeps its part when they go apart.
- **It sticks** from the line that made it, or last put it somewhere: things take it along. With `sticks=False` it stays where it is and things pass under it, as under a pattern of light. The mark itself moves too: `label.animate.shift(.2 * P.OUT)`, `P.FadeIn(label)`, `.animate.set_color(...)`. A group of both, `P.Group(jar, label).animate.shift(P.RIGHT)`, takes the label along once, and a copy of the group has it where the jar has.
- **What it is made of:** paint, which hides what is below, matte unless `roughness=`, `metalness=`, `coat=`, `coat_roughness=` or `emission=` say otherwise. `color=` tints a picture; where the picture is clear, the thing shows. `sheer=True` changes only what you state and lets the rest show: varnish is `P.Mark(None, on=table, at=p, width=1, sheer=True, coat=1)`. `blend="multiply"` darkens what is below, as a stain does; with `sticks=False` it is a drawn shadow.
- **One over another:** the later one is on top, or the one with the higher `set_z_index`. On glass a mark hides what is behind it and is in the glass's shadow. An open sheet has it on the side it faces, `side="back"` or `"both"`.
- Not drawn yet, and refused by name: drawings, videos and curves as a mark, `around=True`, and marks that stick to what bends or changes its shape; those with `sticks=False` lie on such a thing too.

### Bend all of it at once

`town.bent_by(f, stiff=[...])` bends whatever a group holds. `f(x, y, z)` gives the place where what is at x, y, z goes; say it once, and ground, houses, trees and signs follow:

```python
import palladion as P
from palladion import expr as X

scene = P.Scene()
ground = P.Box(8, 6, .2, color=P.GREEN_D)
house = P.Box(.8, .8, .8, color=P.ORANGE).move_to((-2.6, -1.8, .5))
tower = P.Group(P.Cylinder(.3, 2).shift(1.1 * P.OUT), P.Cone(.4, .5, color=P.RED).shift(2.35 * P.OUT)).shift(2.4 * P.RIGHT)
trees = P.Copies(P.Cone(.15, .5, color=P.TEAL), P.Rows(place=[(x * .45 - 1.6, y * .45 - 1.2, .35) for x in range(8) for y in range(6)]))
town = P.Group(ground, house, tower, trees)
name = scene.camera.label(P.Text("the house"), at=house)
scene.camera.set(distance=13, elevation=28 * P.DEGREES)
scene.add(town, name)

wave = lambda x, y, z: (x, y, z + .4 * X.sin(1.1 * x - 3 * X.time()))
scene.play(town.animate.bent_by(wave, stiff=[tower]), run_time=1)
scene.wait(3)
scene.play(town.animate.bent_by(None), run_time=1)
P.run(scene)
```

- **x, y and z are the scene's**, as the thing stands at that line. Afterwards the bending goes along when the thing is moved, turned or grown: a heart that beats may turn. `f` is a formula like any other: it reads the time, trackers, `ball.live.get_center()`, and what was measured, as a curve of numbers: `X.sampled(X.SampledTable(-3, 3, heights), x)`. A grid of numbers, over x and y at once, it can't read yet, and that line says so. For a bending that grows as you say, let it read a tracker: `z + bend.value * X.sin(x)`.
- **What bends and what goes along:** surfaces and solids bend, their images, materials and colours by x, y or z with them. What `P.Copies` draws keeps its shape: each copy goes to its new place and leans as the ground does there. So do lamps, lights in the air and signs (`P.InWorld`), without a word. `stiff=` names what else goes along in one piece.
- **A second line** bends what the first has bent, and a part's own bending comes before that of the whole. `bent_by(None)` makes it straight again, and `.animate` goes there or back. After a play the line acts at that moment.
- **What looks at it** sees it bent: a label's `at=`, the camera's `look_at=`, a thing that follows another. `town.get_center()`, a number for the script, is that of the unbent thing.
- A formula's surface bends at its own points: give one that is to bend in small waves more of them, `resolution=`, or leave them to the picture with `resolution="auto"`, which counts the bend in. A `P.Mesh`, a solid or a model is divided finely enough for bends that are large beside its triangles; one much smaller than the whole group is not. Where `f` puts two places in one, the thing goes through itself: nothing keeps it from that. Lines drawn in space do not bend yet, and the build says so.

## Maps and globes

The world, a continent or one country, from real borders, as drawings:

```python
import palladion as P

scene = P.Scene()
earth = P.Globe(radius=3, look_at="Korea", relief=True)
scene.add(earth)
scene.play(earth["Korea"].animate.set_fill("#ff5a4d"), run_time=1)
name = earth.label("Seoul")
way = earth.route("Seoul", "Dubai", "Rotterdam", height=.05)
scene.play(P.FadeIn(name), P.Create(way), earth.animate.set(look_at="Middle East"), run_time=4)
scene.play(earth.animate.set(projection="equal earth"), run_time=3)            # the globe opens into a map
scene.play(earth.animate.set(look_at="Egypt", zoom=1), run_time=3)
P.run(scene)
```

- **The view is animated as a whole:** `earth.animate.set(look_at=, zoom=, tilt=, roll=, turn=, projection=)`. `look_at` is a country, a group ("Asia", "European Union"), a town, a `P.Place(lat=…, lon=…)` or a list of them, and `zoom=1` fills the room with it. Finer borders come by themselves as it gets nearer. `P.WorldMap("equal earth", within=page.area("map"))` is flat from the start. `region=("Korea", "Japan")` draws only these lands.
- **Projections:** "globe"; whole maps, "equal earth", "natural earth", "robinson", "winkel tripel", "mollweide", "mercator", "miller", "gall peters", "sinusoidal", "equirectangular"; and maps about a point, "azimuthal equidistant" (every place at its true distance from the middle), "azimuthal equal area", "stereographic" and "gnomonic". `middle="Seoul"` is that point, the north pole if left out; of a whole map `middle` is the longitude in its middle, `middle=150` for the Pacific. `middle` changes the map's shape, `look_at` only what stands in the frame.
- **A projection of your own** is a formula, and the globe opens into it as into any:

```python
import palladion as P
from palladion import expr as X

scene = P.Scene()
earth = P.Globe(look_at="Seoul")
scene.add(earth)
nearby = P.Projection(distance=lambda c: X.log(1 + 4 * c))                      # about a point: how far out a place `c` radians away is drawn
scene.play(earth.animate.set(projection=nearby, middle="Seoul"), run_time=3)
cone = P.Projection(lambda lon, lat: ((1.9 - lat) * X.sin(.6 * lon), 1.3 - (1.9 - lat) * X.cos(.6 * lon)), latitudes=(-40, 85))   # x, y of a place
scene.play(earth.animate.set(projection=cone, middle=127, look_at="Asia", zoom=.8), run_time=4)
P.run(scene)
```

  The formula of a whole map takes radians, the longitude counted from its middle, and gives radii of the Earth. Write it with `X.sin`, `X.sqrt` and their like. `latitudes=(-80, 80)`, in degrees, is as far as a whole map goes, `reach=70 * P.DEGREES` as far as one about a point does. A formula that folds the map over or runs off is refused, with the place where it does. A map of yours keeps its own shapes however near the view comes, as Mercator's and those about a point do; the other whole maps show a country in its true shape once it fills the frame.
- **A route followed:** `scene.play(P.Create(way), earth.animate.set(along=way), run_time=8)` keeps the end of the line in the middle while it is drawn, as near as the view was (`zoom=.6` first: a wider look round a town). `look_at=way` is all of it.
- **A country is a drawing**, `earth["Korea"]` or `earth["대한민국"]`: `set_fill`, `set_stroke`, `shadow=`, `glow=`, `animate`. `earth.others("Korea")` are all but it. `earth["Korea"].copy()` is a still drawing of it, off the map: `scene.add` it, then move, scale or `Transform` it into something else. `earth["Greenland"].true_size()` is such a copy with the shape it has from above and the size it would have at the map's equator, to lay beside another land. Other parts: `earth.sea`, `.coast`, `.borders`, `.rivers`, `.graticule`, `.relief`: each is there once it is asked for.
- **Colour the lands by a number:** `world.animate.set(color_by={"Korea": 12.1, "Japan": 8.5}, palette="viridis", color_range=(0, 20))`.
- **Names and places** stay where they belong while the view moves and go behind the globe with it: `earth.label("Seoul")`, `side=P.UP` puts a town's name off a line beside it, `language="ko"` for the map or one label (with a `font=` that has the letters), `earth.pin("Busan", P.Star(outer_radius=.1))` for a drawing of your own. `earth.point_at("Busan")` is the point itself, for the end of an arrow: a drawing moved there would shine through from behind the globe.
- **Thousands of places from data** are one drawing: `quakes = earth.dots(lat=lats, lon=lons, radius=.014 * 1.7 ** (magnitudes - 4.5), times=years)`. `scene.play(P.Create(quakes), run_time=8)` brings each when its time comes, from the first to the last, and `quakes.time` is that time, to animate or for a counter to show, `P.Integer(quakes.time.value, group_with_commas=False)`.
- **What lies under the borders:** `relief=True` is the light and shade of mountains. `ground="satellite.jpg"` is a picture of the whole Earth with even meridians and parallels, `P.GroundPicture("alps.png", box=(5, 43, 17, 49))` one of a part. `P.FieldPaint` is measured numbers in colours, still or changing:

```python
import numpy as np
import palladion as P

scene = P.Scene()
lat = np.linspace(89, -89, 90)[:, None]
warming = np.stack([year / 10 * (1 + 2 * np.clip(np.sin(np.radians(lat)), 0, 1)) * np.ones((1, 180)) for year in range(11)])
heat = P.Field.from_samples(1, warming, y=(89, -89), x=(-179, 181), wrap="x", time=0)   # years by rows by columns, one a second
earth = P.Globe(radius=3, look_at="Asia", ground=P.FieldPaint(heat, palette="coolwarm", color_range=(-3, 3)))
scene.add(earth)
scene.play(heat.animate.set(time=10), run_time=4)                                       # from the first year to the last
P.run(scene)
```

  y is the latitude of the first and the last row and x the longitude of the columns, in degrees; under `wrap="x"` its second number is where the columns begin again. [The same paint](#numbers-on-a-grid-in-colours) goes on any shape. The coast is drawn with it (`earth.coast.set_stroke`). `earth.lay(another)` lays one more over it; what is laid is there from that line on, so lay it just before the play that brings it, `scene.play(P.FadeIn(earth.lay(another)))`.
- **Lands of your own**, provinces, districts, the states of another century or invented ones, are `P.Lands`: a file of GeoJSON or TopoJSON, or outlines by name, in degrees with the longitude first:

```python
import palladion as P

scene = P.Scene()
states = P.Lands({"North": [(97, 38), (107, 41), (118, 39), (112, 31), (101, 32)], "South": [(101, 32), (112, 31), (118, 27), (109, 22), (100, 25)]})
world = P.WorldMap("equal earth", look_at="China")
scene.add(world)
parts = world.lay(states)                                                      # over the countries; each is a drawing, without a colour until it has one
scene.play(P.FadeIn(parts), parts["North"].animate.set_fill("#c26e5a"), P.FadeIn(world.label(parts["North"])))
scene.play(parts.animate.set(color_by={"North": 3, "South": 8}, palette="viridis"))
P.run(scene)
```

  `P.Lands("districts.geojson", name="province")` names them by a property of the file, and areas of one name are one land. `only=lambda p: p["from"] <= 1392 <= p["to"]` chooses among them, and `fit_coast=True` brings the coarse outlines of a historical atlas out to our coast. `P.WorldMap(region=states)` is a map of these alone, `P.WorldMap(lands=states)` an Earth that has no others. Another year is laid as this one goes: `scene.play(P.FadeOut(parts), P.FadeIn(world.lay(later)))`.
- **Disputed borders** are dashed, and a land belongs to whom most states recognise. `borders_by="France"` draws them as France does, `borders_by="control"` by who holds them.

## Numbers on a grid in colours

`P.Field` is numbers at even places, and `P.FieldPaint` shows them where a colour goes: a heat map, heights, a spectrum.

```python
import numpy as np
import palladion as P

scene = P.Scene()
x, y = np.meshgrid(np.linspace(0, 10, 101), np.linspace(0, 5, 51))
heat = P.Field(20 + 60 * np.exp(-((x - 4) ** 2 + (y - 2) ** 2) / 3), y=(0, 5), x=(0, 10))      # rows are y, columns x
axes = P.Axes([0, 10], [0, 5], x_length=10, y_length=5)
sheet = axes.plot_field(heat, palette="magma", lines=10)                                       # a line at each ten degrees
scene.add(sheet, axes)
probe = P.Dot(axes.c2p(1, 1), color=P.WHITE)
scene.play(P.FadeIn(probe), run_time=.5)
scene.play(probe.animate.move_to(axes.c2p(9, 4)), sheet.get_fill_color().animate.set(color_range=(20, 50)), run_time=2)
P.run(scene)
```

- **On any shape**, `P.Circle(fill_color=P.FieldPaint(heat), fill_opacity=1)`: the field fills the shape's box, `x=(2, 6)` a part of it does. One of a single axis is a band of colours, along x or up y as the axis is named.
- `palette=` is a name, a list of colours, or of (colour, value) pairs; `color_range=(20, 80)` what its ends stand for; `steps=6` makes even steps. They are animated by the paint: `paint.animate.set(color_range=(0, 5))`. A colour that lets light through, `"#ff700000"`, does so in the picture.
- **One that changes** is `P.Field.from_samples(fps, samples, y=…, x=…)`, moments first, and goes by its `field.time`.
- **Places without a number** (a field takes no NaN) are a second column: `ok = np.isfinite(a)`, `f = P.Field(dict(heat=np.where(ok, a, 0), there=ok * 1.0), y=…, x=…)`, `P.FieldPaint(f["heat"], shown=f["there"])`; `missing="#888888"` gives them a colour.
- The field is read in the script too: `heat(4, 2)` is the number there, and `heat(probe.x, 1)` follows.

## Graphs and flowcharts

In `Graph`, `DiGraph` and `Flowchart` (`from palladion.chart import Flowchart`), links follow a moved vertex; take its label along: `P.VGroup(f.vertices["B"], f.labels["B"]).animate.shift(2*P.RIGHT)`. They look for no new way around others, so check the crossings. Move a vertex, do not morph it: a morphed one leaves its links behind. In a `Flex` or a `Grid` the links stay as they were laid out.

## Paint with light

A gradient goes wherever a colour goes, and `.animate` turns one into another:

```python
import palladion as P

DAY, DUSK = ("#3d8bd4", "#bfe3f5"), ("#1b1546", "#d8467e", "#ffb45e")

scene = P.Scene()
sky = P.FullScreenRectangle(fill_color=P.LinearGradient(*DAY), fill_opacity=1, stroke_width=0)
halo = P.Circle(3, fill_color=P.RadialGradient(("#ffd070", .8), ("#ffd070", 0)), fill_opacity=1, stroke_width=0,
                blend="screen")
sun = P.Circle(1, fill_color=P.RadialGradient("#fffbe0", "#ffd070"), fill_opacity=1, stroke_width=0)
hills = P.VGroup(*(P.Ellipse(7, 3, fill_opacity=1, stroke_width=0).move_to((x, -3.4, 0)) for x in (-5, 0, 5)))
hills.set_fill(P.LinearGradient("#12351f", "#4f9a5c", direction=P.RIGHT, across=hills))

scene.add(sky, halo, sun, hills)
scene.play(sky.animate(run_time=4).set_fill(P.LinearGradient(*DUSK)),
           P.VGroup(halo, sun).animate(run_time=4).shift(2.5*P.DOWN))
P.run(scene)
```

- **`P.LinearGradient(a, b, ...)`** runs from the top of the shape to its bottom. `direction=P.RIGHT` or `P.UR` turns it. `P.LinearGradient({0: a, .7: b, 1: c})` says where each colour lies, and `(a, .4)`, or `"#ffffff66"`, gives a colour an opacity.
- **`P.RadialGradient(a, b)`** runs from the middle to the sides. `focus=.4*P.UL` moves the brightest place up and left, as on a ball. One that ends in `(a, 0)` is a soft light.
- **`grain=.5`** breaks up the ways between the colours in grains, as chalk, a dry brush or a print does: `P.RadialGradient("#ffe9c9", "#d86a55", "#5a2445", focus=.4*P.UL, grain=.5)` is a ball shaded by hand. At 0 there are none, at 1 there is nothing between two colours but grains of them. The colours you name stay clean areas, so give one that is to be seen some room, `{.3: a, .4: a, 1: b}`. Another gradient with another grain animates it.
- **It lies in the shape's own box**, and goes with the shape, turned too (`set_fill` after the turn lays it upright). For one light over several shapes give each the same gradient `across=` their group. That counts where they stand before the first play. `start=` and `end=`, two points of the scene, or `at=` and `radius=`, place it by hand on the shape as it stands then, and it goes with the shape from there.
- **A tracker may stand for any of its numbers**: a colour, its place, its opacity, an end.
- A linear gradient does not turn into a radial one: lay a second shape over the first and fade it in. Letters take one colour each: `text.set_color_by_gradient(a, b)`.
- **`blend=`**, or `.set_blend(...)`, says how a thing meets what lies below: `"plus"` and `"screen"` add light, `"multiply"` darkens as a shadow does, `"overlay"`, `"soft-light"` and `"hard-light"` tint. `"color"` gives what lies below the hue of what lies on it and keeps its light and dark, so a drawing in greys is coloured by one shape over it; `"hue"`, `"saturation"` and `"luminosity"` take that one part. `"color-dodge"` burns out toward white where the light is, `"color-burn"` deepens the shadows, `"difference"` and `"exclusion"` turn colours over. `"darken"` and `"lighten"` keep the darker or the lighter of the two. `"plus-lighter"` is `"plus"` that also covers: take it for one picture that fades into another inside a `P.Layer`, where the two then add up to a whole, and `"plus"` for light. The names are those of design tools and of CSS. In a [`P.Layer`](#build-a-picture-from-layers) a mode meets what the layer holds and nothing below it. It holds for the whole scene.
- **`brightness=`**, or `.set_brightness(...)`, multiplies the light of a shape, a line, words or a layer: `.4` dims it and leaves what is behind it covered, where an opacity would let that through. In [a scene with depth](#a-drawn-scene-with-depth) it goes above 1: a flame, a spark, a wave of light, `P.Line(a, b, brightness=6, blend="plus")`, are brighter than white paper, and where such lines cross their light adds up. What lies flat on the frame ends at white. `it.animate.set_brightness(9)` flares up.

### Paper, cloth, a photograph on a shape

`P.ImagePaint` is a picture where a colour goes, on a fill or a stroke:

```python
import palladion as P

scene = P.Scene()
wall = P.FullScreenRectangle(fill_color="#e9b98a", fill_opacity=1, stroke_width=0)
coat = P.Square(3, fill_color=P.ImagePaint("art/tweed.png", width=.8), fill_opacity=1, stroke_width=0).shift(3*P.LEFT)
face = P.Circle(1.2, fill_color=P.ImagePaint("art/face.jpg"), fill_opacity=1).shift(3*P.RIGHT)
swash = P.Arc(1, stroke_width=40, stroke_color=P.ImagePaint("art/brush.png", width=4, color="#22304a"))
paper = P.FullScreenRectangle(fill_color=P.ImagePaint("art/paper.jpg", width=5, spread="reflect"), fill_opacity=1,
                              stroke_width=0, blend="multiply")
scene.add(wall, coat, face, swash, paper)
scene.play(coat.animate(run_time=2).set_fill(P.ImagePaint("art/tweed.png", width=.8, angle=45*P.DEGREES)))
P.run(scene)
```

- **It covers the shape** from its middle, in the picture's own proportions. **`width=.8`**, or `height=`, makes one picture that large and repeats it: paper, cloth, a wall. With `spread="reflect"` every other one is mirrored, so that a photograph of paper shows no seam.
- **`color=`** paints in one colour where the picture is dark, or where it is opaque if it has transparency: a brush, a pencil, a stamp.
- **Paper over a whole picture** is a rectangle above all else that multiplies, as here. Over one figure, put it in the figure's layer: `P.Layer(fox, sheet, clip=body)`.
- **It is laid on the shape as that stands when you give it, and goes with it from there:** `at=` a point says where its middle is, and wherever you then put, turn, scale or mirror the shape, or the figure it is a part of, the picture is on it as it was. For a picture that stands still while a shape moves over it, as behind a window, have the shape cut it: `P.Layer(picture, clip=shape)`. One picture over several shapes is the same paint `across=` their group.
- `offset=(1, 0)` slides it by a whole picture, along its own width, and `angle=` turns it. `.animate.set_fill(...)` with the same picture moves it there; `offset=(.1*X.time(), 0)` (`from palladion import expr as X`) lets it drift.
- For another picture, or from a colour to one, fade in a copy over it: `P.FadeIn(shape.copy().set_fill(P.ImagePaint(...)))`. Through letters it is seen by `P.Layer(panel, mask=words)`.

## Build a picture from layers

A `P.Layer` is a group drawn as one picture. It has a place, a turn, a size and an opacity of its own, and what moves it carries its parts:

```python
import palladion as P

scene = P.Scene()
sky = P.Rectangle(width=6, height=4, fill_color=P.LinearGradient("#3d8bd4", "#ffb45e"), fill_opacity=1, stroke_width=0)
hill = P.Ellipse(7, 3, fill_color="#205040", fill_opacity=1, stroke_width=0).shift(2*P.DOWN)
window = P.Layer(sky, hill, clip=P.RoundedRectangle(corner_radius=.4, width=4, height=3))

scene.play(P.FadeIn(window))
scene.play(hill.animate.shift(.6*P.UP), window.clip.animate.scale(1.3))
scene.play(window.animate.set_opacity(.4).rotate(10*P.DEGREES))
P.run(scene)
```

- **It fades whole.** `layer.set_opacity(.4)` and `P.FadeIn(layer)` fade the picture, and what lies behind a part in it does not show through. A `P.VGroup` fades each member by itself, and the lower ones show.
- **`clip=shape`** shows it inside a shape only, and **`mask=anything`** as far as the mask covers (`mask_by="luminance"`: as far as it is light). A gradient seen through letters is `P.Layer(panel, mask=words)`. `layer.clip` and `layer.mask` are those objects, to animate like any other; both move with the layer and count in no width.
- **Layers in layers** are how a figure is built: a hand in an arm in a body. Turn the arm about its shoulder while the body walks. What you say of a part is in the scene's coordinates, whatever layer holds it; what joins or leaves a layer stays where it was drawn.
- An object is in one layer. Use a `P.VGroup` for a handful of things to change together.

### On twos, round and round, slower

What a layer holds may keep time of its own. A walk that comes round, in twelve drawings, under a camera that goes on at every frame:

```python
import palladion as P
from palladion import expr as X

scene = P.Scene()
swing = 25*P.DEGREES * X.sin(2*P.PI * X.time() / 1.2)
body = P.RoundedRectangle(corner_radius=.3, width=.8, height=1.6, fill_color="#c65d3b", fill_opacity=1, stroke_width=0)
legs = [P.Line(P.ORIGIN, 1.1*P.DOWN, stroke_width=16, color="#7d3520").shift(.8*P.DOWN).rotate(a, about_point=.8*P.DOWN) for a in (swing, -swing)]
walker = P.Layer(*legs, body, loop=1.2, drawings=12).shift(4*P.LEFT)

scene.play(P.FadeIn(walker), run_time=.5)
friend = walker.copy().set(delay=.3).shift(1.6*P.LEFT)
scene.play(P.FadeIn(friend), walker.animate(rate_func=P.linear, run_time=3).shift(6*P.RIGHT))
friend.set(speed=.5)
scene.play(walker.animate.set(speed=0))
scene.wait(1)
P.run(scene)
```

- **`frames_held=2`** draws a thing on twos, where it stands included, as drawn animation is: `walker.set(frames_held=2)`. A list of holds comes round, `frames_held=[2, 2, 4]`. A layer in it may go on ones: `walker["face"].set(frames_held=1)`.
- **`loop=1.2`** begins again every 1.2 s, and `drawings=12` holds a round to twelve pictures. **`delay=.3`** is that much later, and `speed=.5` half as fast.
- **`time=lambda t: ...`** is any other time in place of these, a function of the scene's seconds: `clouds.set(time=lambda t: 3*X.sin(t/3))` goes to and fro.
- These go by what the layer *holds*. The layer itself is moved, faded and turned by the film as ever, so a walker that comes round walks on. A play that moves a part is in the layer's time: in a round, say it before the round is over.
- After a play, `friend.set(speed=.5)` is from that line on, and nothing jumps; `walker.animate.set(speed=0)` slows it to a stop. A new `delay`, `loop` or `drawings` counts at once. What is put beside a part, or follows it (`always`, `.live`), goes by where that is drawn.

### Artwork from an SVG file

```python
import palladion as P

scene = P.Scene()
fox = P.SVGMobject("art/fox.svg", height=5)
print(fox.parts())  # its tree: each part's tag, id, classes and name, and where it is

arm, shoulder = fox["arm"], fox["shoulder"].get_center()
scene.play(P.FadeIn(fox))
scene.play(P.Rotate(arm, 40*P.DEGREES, about_point=shoulder), fox.animate.shift(2*P.RIGHT))
scene.play(fox.select(".fur").animate.set_fill("#7a8ba8"), P.FadeOut(fox["mouth"]), P.FadeIn(fox["smile"]))
P.run(scene)
```

- **Every part is an object.** `fox["arm"]` is the element with that id, else the layer or group with that name in the drawing program. `fox.select(".fur")`, `"#arm path"` and `"g.leg > circle"` give a group of all that fit; `fox.select(inside=shape)` what lies in a place. `fox[0]` is its first shape, as in Manim. A `<g>` is a `P.Layer`, a shape a path: move, turn, recolour, fade, copy them.
- **What the file hides is there and not shown**, so other mouths and hands can wait in it: fade one out and another in.
- Its middle is at the origin. `height=` or `width=` sizes it. `fill_color=` and the other colours paint the whole file.
- Gradients, clips, masks, shadows, blurs and images are the file's. SVG has no stroke whose width changes along it; a path may say one itself, `data-widths="0 .5 1 .2"`, a share of `stroke-width` for each point of its `d`, control points included. What could not be carried is said once, by element and line; `strict=True` stops there.
- **A typeface that is neither in the file nor here is a limit.** Its text is set in a face of the same widths where there is one (Arial, Helvetica, Times, Courier, Calibri, Cambria, Verdana and their like), else in a plain one, and the import says which took the place of which. For the typeface itself, turn the text into outlines in the drawing program and export again.
- A path turns into another shape, `P.ReplacementTransform(fox["mouth"], other)`; a whole `<g>` or file into another drawing [as one shape](#one-drawing-into-another).

### A picture from a file

```python
import palladion as P

scene = P.Scene()
lake = P.ImageMobject("art/lake.jpg", width=16)
photo = P.Layer(P.ImageMobject("art/boat.png", height=3), clip=P.RoundedRectangle(corner_radius=.2, width=3.6, height=2.6), shadow=True)
scene.add(lake)
scene.play(P.FadeIn(photo), lake.animate(run_time=6).scale(1.2))
P.run(scene)
```

- PNG, JPEG, WebP and GIF, or an array of numbers from 0 to 255, height by width, grey or with 3 or 4 colours. Transparent stays transparent. `height=` or `width=` sizes it; `pixelated=True` keeps its pixels square. A picture has its own colours: no `set_color` changes them. It [turns into another drawing](#one-drawing-into-another) with `P.Transform`.
- `crop=(x, y, width, height)`, in pixels, takes one part of a sheet, and `.at_pixel(x, y)` is where a pixel is in the scene, counted in the whole sheet as those of `crop` are.
- Give a picture you push in on more pixels than the frame has: at twice the size it needs twice as many. A frame of 1080p shows 135 pixels a unit, of 4K 270; what is finer isn't seen, and takes time to read. What is empty about a painting costs nothing.
- `arm.copy().fade_to("#3b2145", .4)` is the picture four tenths of the way to a colour, what is empty staying so: an arm or a leg on the far side. It has no pixels of its own.

### One drawing into another

```python
import palladion as P

scene = P.Scene()
cloud, ship = P.SVGMobject("art/cloud.svg", height=4), P.ImageMobject("art/ship.png", height=5)
scene.play(P.FadeIn(cloud))
scene.play(P.Transform(cloud, ship.shift(2*P.RIGHT), as_one=True, path_arc=.6), run_time=1.6)
scene.play(cloud.animate.shift(4*P.LEFT))            # cloud is what is on the screen, now the ship
P.run(scene)
```

`Transform` pairs the parts of two objects, which is right where they are made of matching parts. `as_one=True` is for two drawings that aren't: a logo and an animal, two key drawings of one figure. The whole of the one is one shape that bends into the other, as an in-between artist draws it. With a picture on either side it goes so by itself.

- **Two things**, a cloud and a ship: details melt first, the outline turns into the other one, and its details come up at the end. What both have, drawn as shapes of plain colour, such as eyes, goes from its one place to the other. **Two drawings of one thing**, a figure in two poses, are told by their looks: limbs turn, and the paint goes over at once in the middle.
- **`same=[((0, 2), (.3, 2.4))]`** says places that are the same, each where it is seen as the change begins, the first drawing's before the second's. `same=["tail"]` goes by a part both have, and `same=[(fox["tail"], cat["brush"])]` by parts of other names. It means `as_one` too. The build warns, with the place, where a pair has nothing alike to go by; give it one there, or one more key drawing between the two.
- The object moves, turns, fades and takes a tint meanwhile, and a second change `as_one` may begin before the first is over. `ReplacementTransform` does the same and leaves the second object, with its parts.
- After `Transform(a, b, as_one=True)`, `a` is one thing: act on the whole of it. For `b`'s parts afterwards, write `ReplacementTransform` and go on with `b`.
- Lit drawings, text, formulas and film bend as [pictures on a net](doperpowers/specs/2026-12-27-c2-bent-pictures.md), even opposite plain paths. Lamps still act on the drawing, before the bend. A film matches by the outline it paints, not what moves inside. Thin separate shapes such as writing keep their strokes: the blocks move together and briefly cross-fade, unless you give matches by hand.
- Refused, with what to write in its place: a graph that is still computed, shader paint, casting onto a separate drawing by `casts=`, `lag_ratio=`. Where it can't, `P.FadeTransform` fades the one into the other.
- It looks best short, .6 to 1.5 s, on something that also moves. A figure that takes pose after pose is a [figure](#a-figure-that-acts).

### Your own video

```python
import palladion as P

scene = P.Scene()
lake = P.VideoMobject("film/lake.mov", width=128/9, trim=(2, 9.5))
name = P.Text("Baikal, March").to_edge(P.DOWN)
scene.play(P.FadeIn(lake), P.FadeOut(lake).at(lake.end - 1), P.FadeIn(name).at(1.5))
scene.wait(1)
P.run(scene)
```

- A file beside the script, a phone's too as it is: turned, uneven in time, in HLG. It is an object as any other: scale it into a corner, put it in a group, draw over it, cut it to a shape with `P.Layer(lake, clip=shape)`.
- It begins when it comes on screen and stays on its last frame. `lake.duration` is how many seconds it plays and `lake.end` the moment at which it has: `.at(lake.end - 1)`. `speed=.5`, `speed=-1` backwards, `loop=True`, `delay=1`.
- While it plays: `lake.animate.set(speed=0)` stops it softly and `speed=1` goes on from there; `lake.animate.set(time=3.2)` runs to that second of the file. `lake.set(time=4 + 2*x.value)` shows the second that a value says, so a diagram and a film can move as one.
- Its sound plays with it, fades with it and is silent while it is off screen. `gain=-12` lays it under a voice, `sound=False` leaves it out. It is heard at its own speed alone; the build says where that leaves it out.
- **On a thing:** `P.Box(4, .1, 2.2, color=P.VideoPaint("film/lake.mov"))` is a screen in a 3D scene, `P.Circle(fill_color=P.VideoPaint(...), fill_opacity=1)` a round window. It takes `trim`, `speed`, `loop`, `delay` and `time` and is silent.
- **Something cut out** shows what is behind it. A video with an alpha is read as it is: ProRes 4444, WebM, HEVC with alpha, PNG or Animation. For one without, `matte="dancer_matte.mp4"` is a second video of the same size, white where the dancer is and black where not. If the edge has a dark rim, the colours were multiplied by the alpha: `premultiplied=True`. The same words go into a `P.VideoPaint`, where `alpha_cutoff=.5` makes real holes, so that the thing has a cut-out's shadow.

### A picture in the picture

```python
import palladion as P

scene = P.Scene()
wing = P.SVGPath("M -5 0 C -2 2.4 2 2.6 5 1 C 2 .4 -2 -.6 -5 0 Z", fill_color="#7fb2d8")
veins = P.VGroup(*(P.Line((-5, 0, 0), (x, .1 * x, 0), stroke_width=1) for x in range(-3, 5)))
window = P.Circle(.5, color=P.YELLOW, stroke_width=2).move_to((-3, .4, 0))
lens = P.View(window, width=3.4).to_corner(P.DR)
rim = P.Circle(1.7, color=P.YELLOW).move_to(lens)
scene.add(wing, veins, window, lens, rim)
scene.play(window.animate(run_time=3).move_to((3, 1, 0)))
P.run(scene)
```

- `P.View` shows the scene itself, as it goes on. Given an object, it shows the place where that is and follows it. An outline without a fill is a window: the view has its shape and leaves it out. `P.View(leaf, width=4)` shows a thing with what lies round it.
- It is an object as any other: move it, scale it until it fills the frame, fade it, cut it with `P.Layer(view, clip=shape)`. It is drawn as fine as it is shown, never enlarged from pixels.
- **A 3D scene through another camera:** `P.View(P.Camera(look_at=well, distance=4), width=4, height=4)`, and that camera moves as the scene's does. It shows the world, and of flat words and arrows only those that `only=` names.
- `P.View(width=3)` is the whole picture, small. `exclude=roof` leaves something out, with its light and its shadow, `only=[engine, gears]` shows some things alone, under the scene's lamps. Where it names a lamp, that one alone lights them: `only=[engine, sun]` beside `only=[engine, moon]`. What a transform puts in the place of a thing goes with it; what `TransformFromCopy` makes of one is a thing of its own.
- **Another moment:** `P.View(time=8, speed=0)` is the scene as it stood at 8 s, and `trim`, `speed`, `loop`, `delay` and `time` are as for [a video](#your-own-video). `view.animate.set(speed=0)` holds the picture that it has then.
- **The same thing with another value:** where the size of a thing or the way it moves follows a `P.ValueTracker`, `given=` shows it beside itself with another one, built once:

  ```python
  mass = P.ValueTracker(1)
  end = (-3, 2 - .5 * mass.value, 0)
  scene.add(P.Line((-3, 3, 0), end), P.Dot(end, radius=.3))
  heavy = P.View(given={mass: 4}, width=5).to_edge(P.RIGHT)
  what_if = P.View(given={rate: 2 * rate.value})          # goes on following the scene's own
  ```

  Springs, morphs and trails are worked out anew for it. At another moment of the scene (`time=8` beside `given=`) the value is a plain number so far. A line of the script that reads such a tracker as a plain number (`if mass.get_value() > 2`) is refused, since what Python makes of it stands in every view. What a row or a grid laid out keeps its place there. A label or a line for a thing in such a view goes beside the thing itself, in the scene: `project` has no answer for it.
- **Another scene:** `P.View("shots/area.py", trim=(12.5, 20), width=5)` shows the scene that this script makes, as a video of it would be shown, but sharp at any size: a memory, a result from before, two chapters side by side. It plays from when it comes on screen, at its own frame rate, whole, with its look and its finish and without its sound; `trim`, `speed`, `loop`, `delay` and `time` are as for a video, and `.duration` and `.end` too. `scene="light"` names one of a film's script. Another camera, some of its things alone or another value (`camera=`, `only=`, `exclude=`, `given=`) are said in its own script, and refused here. The script is run with this one, which takes its time at each build.
- In an HDR video (`--output-transform PQ`) a view goes up to white and no further, as a picture on an ordinary screen does, and the render says which views that may show on.
- `lens.project(thing)` is where a thing is seen in the view: `P.Line(name, lens.project(vein))`.
- **A set beside the scene:** what stands on a `P.Stage` is in no picture but its views', with its own light, sky and background. It is for the inside of a thing, a second case, the same machine by night:

  ```python
  cell = P.Stage(membrane, pores, background="#101a24")
  inside = P.View(cell, width=5).to_corner(P.UR)
  scene.add(leaf, inside, P.Line(leaf, inside))
  scene.play(pores.animate.shift(P.UP), cell.camera.animate.orbit(40 * P.DEGREES))
  ```

  Its things are played as any are, and `cell.add(x)` puts another there. `P.View(cell, camera=other)` sees it from elsewhere, and of a flat one `P.View(window)` shows the part that a window lies on which stands there too.
- **On a thing:** `P.Box(3.2, .1, 1.8, color=P.BLACK, emission=P.ViewPaint(P.Camera(look_at=door, distance=6)))` is a monitor that shines with what that camera sees, `color=P.ViewPaint(...)` a picture that the room lights, and `P.Circle(fill_color=P.ViewPaint(leaf), fill_opacity=1)` a round window. It takes what `P.View` takes, `ratio=16/9` for its picture's proportions, and lies on the thing as an `ImagePaint` does. It doesn't show what wears it. A shader reads one as a texture, `P.ShaderPaint("glass.slang", "Rain", behind=P.ViewPaint())`. The light that such a screen throws on the things round it is that of a middle grey so far.
- A view holds neither itself nor the scene's bloom, grain and effects, nor what `fix_in_frame()` holds.

### A generated shot

```python
import palladion as P

scene = P.Scene()
title = P.Text("Why lakes freeze from the top").to_edge(P.DOWN)
lake = scene.video("lake/dawn", "a still lake at dawn, the camera drifting forward", duration_s=6)
scene.play(lake, P.Succession(P.Wait(1), P.FadeIn(title), P.Wait(3)))
scene.play(P.FadeOut(title))
P.run(scene)
```

- The clip fills the frame while it plays, wherever the camera is, over what is on screen then. What comes on after it lies over it, so it takes titles, arrows and formulas. Its sound plays with it.
- **Until it is bought** a striped plate stands in for it, for as long, so nothing moves when the clip comes. `palladion-materializer run scene.py` buys a draft; `first=True` and `last=True` give the model the scene's frames before and after it, which join it to them without a jump.
- Of a clip with another shape than the frame's the edges are cut away.
- `P.VideoMobject(lake, width=5)` stands where you put it and needs no `scene.play(lake)`; `P.VideoPaint(lake)` is on a wall. Both are the clip as [your own video](#your-own-video) is.
- **A picture** is made alike: `sky = scene.image("sky/dawn", "a pale dawn over a lake", aspect=(16, 9))`, then `P.ImageMobject(sky, height=5)`, or `P.ImagePaint(sky)` on a shape or a surface. A draft costs about $0.02, a final picture up to $0.10; `model="openai/gpt-image-2.6-sunburst"` is the other model there is.

### Painted frames, one after another

A smith at his anvil in ten paintings, `art/smith/smith1.png` to `smith10.png`, on nothing. They are one object, which shows one of them at a time:

```python
import palladion as P

scene = P.Scene(fps=24)
room = P.FullScreenRectangle(fill_color="#3a3350", fill_opacity=1, stroke_width=0)
smith = P.Drawings("art/smith/*.png", height=6, shadow=P.Shadow(offset=(.4, 0), blur=.3))
fire = P.FullScreenRectangle(fill_color=P.LinearGradient("#ff9a3c", ("#ff9a3c", 0), direction=P.RIGHT), fill_opacity=1, stroke_width=0, blend="soft-light")
scene.add(room, smith, fire)

scene.play(P.Act(smith, [0, 1, (2, 3), (3, 6), (4, 1), 5], times=3))     # he strikes three times
scene.play(P.Act(smith, {.5: [6, 7], 1.2: 9}), smith.animate(run_time=1.5).shift(P.RIGHT))
P.run(scene)
```

- **A list is an exposure sheet**: `[0, (2, 3)]` holds the first picture for two frames of 24, on twos, and the third for three. `fps=12` counts frames of 12 a second. Each changes at its moment, with nothing between. `times=3` goes round and round, the last hold too.
- **Or say when**: `P.Act(smith, {0: 3, .25: 4, .42: 5}, within=0)` holds each until the next moment. A list may be at a moment, and that may be a spoken word: `{voice.cue("strikes"): [2, 3, 4], voice.cue("rests"): 9}`. Its last picture stands until the next moment, and what that says is there at once. Without `within=0` a row runs through the pictures on the way: `{.75: 8}`, a splash.
- **Files go in the order of the numbers in their names**, and are counted from 0. With names of your own, `P.Drawings({"up": P.ImageMobject("up.png", height=6), "hits": ...})`, write `P.Act(smith, ["up", ("hits", 1)])`; these change at their moments unasked. `smith.set(drawing="hits")` is one at once.
- **Paint all of them on one size of page**, the feet in one place: then he stands still. Pictures of other sizes lie by their middles; shift each before you give them.
- **It moves, grows and fades as one thing**, and has one shadow, glow or blur, of whichever picture is shown: `smith.animate.set_blur(.1)`. One light over him and the room is a gradient above both, as here.
- **A package names a picture's file**, which lies in the blob store as it was when the script ran; a renderer reads it when a frame first shows it. So a thousand paintings leave the package small, and an edit doesn't read them again. An array of pixels, and a picture with `invert=True`, are in the package itself, 4 bytes a pixel.
- A figure of parts that you pose, in place of a painting for each moment, is [below](#a-figure-that-acts).

### A drawn picture as shapes

```python
import palladion as P

scene = P.Scene()
fox = P.trace("art/fox-painted.png", height=5, ground="white")
print(fox.parts())  # areas from the back, named by their colours, then the lines over them

tail = fox.select(inside=P.Ellipse(width=2, height=3).move_to((2.2, .4, 0)))
scene.play(P.FadeIn(fox["areas"]), P.Create(fox["lines"].select("path")))
scene.play(P.Rotate(tail, 15*P.DEGREES, about_point=(1.3, -.6, 0)), fox.select(".orange").animate.set_fill("#8fa3b8"))
P.run(scene)
```

- `P.trace` turns a picture somebody drew, painted or had an image model make into an artwork of parts, as `P.SVGMobject` gives one. It suits flat and inked art; a photograph stays a `P.ImageMobject`. It lies where `P.ImageMobject` of the picture would.
- **Areas are closed shapes, drawn lines are strokes** along their middle, as wide in each place as the pen drew them: `set_stroke(width=...)` makes a line wider or thinner and leaves its swelling. (Such a line can be drawn on, moved, bent, dashed and morphed.) An area has its colour's name as its class (`".tan"`) and a number within it (`"tan-3"`). `fox.select(".beside-tan-3")` are the lines along that area. An area goes on beneath what lies in it and a little beneath what lies beside it, so a part that moves some way leaves no hole.
- **`select(inside=shape)`** takes the parts that lie in a place, on any artwork: an ear, a hand.
- `fox.at_pixel(x, y)` is where a pixel of the picture is in the scene, wherever the fox has gone: a place read off the picture is a point to turn about.
- **The drawing is a file beside the picture**, `fox-painted.png.trace.svg`. Open it in a drawing program to put a point right or name a part: an edited file is used as it is and never written over. Remove it to trace anew. `svg=False` writes none; two tracings of one picture need a file each, `svg="fox-coarse.svg"`.
- `colors=8`, or a list of colours, where there come out too many or too few. `lines=False` for flat art whose thin shapes came out as strokes, `lines=True` for the other way. `tolerance=1.5` (pixels a curve may be off) for fewer points. `ground="white"` takes the paper away, or use a picture with a transparent ground.
- `parts={"arm": (x, y, width, height)}` puts what lies in a box of pixels into a layer `fox["arm"]`. With `labels="fox-parts.png"`, a flat colour for each part over the same picture, `parts={"arm": "#ff0000"}` follows its shape.
- One drawing of a sheet of several: `P.trace("heads.png", crop=(x, y, width, height))`. The boxes of `parts=` and `at_pixel` go on counting in the pixels of the whole sheet. With crops of one size the drawings stay in register; SVG files drawn on pages of one size do with `P.SVGMobject(file, height=5, page=True)`.

## Shapes from shapes

```python
import palladion as P

scene = P.Scene()
shield = P.Union(P.Circle(1.2), P.Square(2.4).shift(1.2*P.UP)).round_corners(.2)
face = P.Difference(shield, P.Star(5, outer_radius=.7), fill_color=P.GOLD, fill_opacity=1, stroke_width=0)
rim = P.Outset(shield, .15, color=P.WHITE)
scene.play(P.Create(rim), P.FadeIn(face))
P.run(scene)
```

- `P.Union(a, b, ...)`, `P.Difference(a, b, ...)` (the first without the rest), `P.Intersection(a, b, ...)` and `P.Exclusion(a, b)` make a new shape of what the shapes fill, with exact curves. `P.Union(..., inner_radius=.1)` rounds the corners where they meet and leaves the tips: limbs grow out of a body.
- `P.Outset(shape, .15)` is the outline that far outside; a negative amount is inside.
- `shape.round_corners(.2)` rounds any closed shape. A corner too tight for the radius takes what fits.
- Each is made once, from the shapes as they stand on that line, and does not follow them after. To cut one moving thing by another, use a `P.Layer` with a `clip=`.

## Shadows, glows, focus

```python
import palladion as P

scene = P.Scene()
wall = P.FullScreenRectangle(fill_color=P.LinearGradient("#27304a", "#141826"), fill_opacity=1, stroke_width=0)
card = P.RoundedRectangle(corner_radius=.2, width=5, height=3, fill_color="#f4efe4", fill_opacity=1, stroke_width=0, shadow=True)
lamp = P.Circle(.3, fill_color="#ffc23c", fill_opacity=1, stroke_width=0, glow=True).shift(2.8*P.UP)
words = P.Text("lifted off the page", color="#333333", font_size=32)
note = P.Layer(card, words)

scene.add(wall)
scene.play(P.FadeIn(note), P.FadeIn(lamp))
scene.play(note.animate.shift(.15*P.UP), card.animate.set_shadow(blur=.5, offset=(0, -.45), strength=.8))
scene.play(lamp.animate.set_glow(strength=2, size=.4), note.animate.set_blur(.08))
P.run(scene)
```

- **`shadow=True`** and **`glow=True`** go with what the object draws: they move, fade, morph and come on with it, and a curve that `P.Create` draws lights up as it is drawn. They count in no width, so `next_to` and layouts go by the shape.
- How strong either is, is yours: `shadow=P.Shadow(strength=2)` is twice as dark, `glow=P.Glow(strength=.5)` half as bright. `P.Shadow(color=, opacity=, blur=, offset=)` and `P.Glow(color=, size=)` say more, in units of the scene; `glow=P.RED` is a red one, and `P.Glow(white=.65)` turns the object itself nearly white, as a neon tube is. `.set_shadow(blur=.5)` and `.set_glow(strength=2)` change what they name, and take the place of the keyword on anything made without it. `False` takes one away. Any number may follow a tracker: `strength=1 + .2*X.sin(9*X.time())` flickers.
- A shadow is two: a wide one, which the numbers are of, and a narrow one that holds the thing to what it lies on and keeps its proportion to the wide one. In a list each is one, as it says: `shadow=[P.Shadow(blur=.1)]`.
- The offset is the scene's: a card that turns keeps its shadow on the same side. `P.Shadow(inner=True)` falls inside the shape, as if it were cut out of the page; a see-through fill has it as an opaque one does, as faint as the fill. `P.Shadow(atop=True)` falls only on what its layer or figure has drawn below it.
- **`P.CastShadow(man, lamp)`** is the shadow he throws on the wall behind him: his outline, `size=1.36` times as large, seen from the lamp, an object or a point. Put it between the wall and him, `scene.add(wall, shadow, man, lamp)`: it follows both, whatever they do, fades with him, and goes on with what he turns into. A shift of the shadow itself does nothing: `offset=` pushes it. `clip=shelves.copy()` holds it to a shape.
- **`P.CastShadow(girl, ground=girl.get_bottom()[1])`** lies on the ground from that height on: `lean=.6` to the right for each unit she is high, `length=.35` up the picture for each, or towards us where that is negative. `color=` and `opacity=` are as a shadow's.
- **Its edge is crisp where she stands and softer the farther it has come**, so a jump, a ball that lands and a cat that lies there look right by themselves. `soft=` says how large the light looks, as a `P.Lamp`'s does: .005 is the sun, .04 a lamp in a room, which it is unless you say, .1 a large one near by; a `P.Lamp` that you name as the lamp has its own. Give all that stands in one light the same. On a wall all of him is as soft, and softer the larger `size` is. `blur=.2` says it by hand instead: within .2 the edge goes from light to dark, all along it on a wall, and on the ground for what is four units over that, less below and more above.
- One shadow for each lamp: `P.CastShadow(boy, ground=y, lean=1.2, soft=.02)`, `P.CastShadow(boy, ground=y, lean=-.8, soft=.06)`, each as dark as that lamp is strong beside the others. A floor drawn in perspective is `ground=P.Ground(-2.6, horizon=.9)`: the edge gets narrower toward the horizon. The outline doesn't run together there: for a long shadow on such a floor [light it](#light-and-shadow-on-the-ground).
- A room lit by the lamp, with his shadow in the light: [below](#a-room-that-a-lamp-lights). The lamp's light on him: [below too](#light-on-a-drawing).
- `shadow.size`, `.lean`, `.length`, `.soft` and `.blur` are trackers: `shadow.size.animate.set_value(1.6)` as the lamp comes nearer.
- **`.set_blur(.2)`** draws a thing out of focus, `.animate.set_blur(0)` pulls it into focus. `P.Layer(..., blur=.2)` takes its parts together, and a mask with a blur has a soft edge. It is as wide in every direction. **Blur along the way a thing moves** is a camera's shutter: `girl.set_motion_blur()`, said before the first play, smears her with all she wears and carries, as fast as she goes, while the room and whoever else moves stay sharp, those in one group or layer with her too, and `girl["hand"]`'s drawing can have it alone; `set_motion_blur(90)` half as far as a film camera's 180, 360 for a whole frame's way. Everything that moves has it by `python3 scene.py --shutter-angle 180`, and a camera that moves smears the whole picture in either. A `P.Film` is told by that flag alone.
- A `P.VGroup` has no picture of its own, and an arrow is a shaft and a tip: put them in a `P.Layer` for one shadow, glow or blur, `P.Layer(arrow, glow=True)`.
- A shape painted half transparent (`fill_opacity=.5`) shows its shadow through itself. Faded, it does not.

### A room that a lamp lights

A room by moonlight that a lamp lights is two pictures of it, the lit one seen through a pool of light. His shadow takes the lamp's light away, in the mask, and dims the moonlit room a little:

```python
import palladion as P

scene = P.Scene()
moonlit = P.FullScreenRectangle(fill_color=P.LinearGradient("#1c2450", "#0d1230"), fill_opacity=1, stroke_width=0)
lit = P.FullScreenRectangle(fill_color=P.LinearGradient("#f0b469", "#a8552c"), fill_opacity=1, stroke_width=0)
flame = P.Circle(.1, fill_color="#fff2c0", fill_opacity=1, stroke_width=0, glow=True).move_to((-1.2, -.6, 0))
man = P.Union(P.Circle(.55).shift(.9*P.UP), P.RoundedRectangle(corner_radius=.4, width=1.6, height=2.6).shift(.9*P.DOWN),
              fill_color="#3a2030", fill_opacity=1, stroke_width=0).shift(.8*P.RIGHT)

pool = P.Circle(5, fill_color=P.RadialGradient(P.WHITE, ("#ffffff", 0)), fill_opacity=1, stroke_width=0)
pool.always.move_to(flame)
room = P.Layer(lit, mask=P.Layer(pool, P.CastShadow(man, flame, opacity=.9)), mask_by="luminance")

scene.add(moonlit, P.CastShadow(man, flame, opacity=.58), room, man, flame)
scene.play(flame.animate.shift(1.8*P.UP), run_time=2)
P.run(scene)
```

### Light on a drawing

Draw it flat, in its own colours, and say where the lamp is:

```python
import palladion as P

scene = P.Scene()
night = P.FullScreenRectangle(fill_color="#241c33", fill_opacity=1, stroke_width=0)
candle = P.Dot((-2.4, 2.2, 0), radius=.1, color="#fff2c0", glow=True)
pot = P.RoundedRectangle(corner_radius=.9, width=2.6, height=2.2, fill_color="#3f8f86", fill_opacity=1, stroke_width=0).shift(.8*P.DOWN)
rim = P.RoundedRectangle(corner_radius=.22, width=2, height=.45, fill_color="#d9d2c0", fill_opacity=1, stroke_width=0).next_to(pot, P.UP, buff=-.2)
leaves = P.VGroup(*(P.Ellipse(width=.5, height=1.7, fill_color=c, fill_opacity=1, stroke_width=0).rotate(a).move_to((x, 1.5, 0))
                    for c, a, x in (("#4f7d3a", .5, -.45), ("#6fa04a", -.4, .4))))
plant = P.VGroup(leaves, pot, rim)

lamp = P.Lamp(candle, front=1.4, reach=4)
moon = P.Lamp(direction=(.8, .5, .3), color="#5989ff")
plant.set_light(lamp, moon)

scene.add(night, plant, candle)
scene.play(candle.animate.shift(4.8*P.RIGHT), run_time=3)
scene.play(plant.light.more.animate.set_value(.3))
P.run(scene)
```

- **The lamps** are those [above](#a-lamp-of-your-own), whose words and numbers are said there: one that follows the candle, `front` of the picture, and one far away. They needn't be added to the scene, and aren't seen: draw the flame.
- **`fox.set_light(lamp, moon)`** lights every filled shape of a drawing, a group or an artwork you brought in. The first lamp counts: from it come a border where light turns, the light, and hot light. The colours follow from each shape's own, at every place of it, so a gradient, a picture or a brush texture is lit as it is painted, `set_color` goes on working, and an eye stays dark. A second lamp that is far away also draws a thin edge on its side.
- `fox.set_light(lamp, shade="#463e73")` says the colour of what no lamp reaches.
- **`stuff="skin"`**, `"hair"`, `"cloth"` or `"fur"` has the borders painted as on that: wide and calm on skin, in flat dabs on hair and cloth, in fine hairs on fur. A `P.Face` and a `P.Head` are skin by themselves, and what is laid before them, behind them or `loose` is hair. For a drawing of several colours say it for each: `stuff={"#c98a5a": "skin", "#efe7d6": "hair"}`. `palette=` and `form=` take that too, and the drawing stays one body.
- `fox.light.more` brings the light further round him, `fox.light.edge` makes its borders wider; both are trackers. `grain=` and `brush=` make them rougher, and `torn=`, from 0 up, has them end in whole brush marks, as a painter leaves them: a border of light or of a shadow breaks into dabs, each on one side of it. `torn=0` gives soft painted borders, `grain=0, brush=0` clean ones.
- By hand: `palette=P.Palette(shade="#46263f", seam="#b23f1e", light="#ea8a42", hot="#ffc684")`, and a form of what the drawing doesn't say, `form=P.Form(P.Ball(head, .5), P.Capsule(chin, nose, (.2, .08), height=(.3, .5)), P.Dent(eye, .12, .1), melt=.06)`. A piece's place is a point or an object, which it follows.
- A group is lit as one body, as it stands when you say it; what grows out of nothing by a value, as what it grows to. An arm that will swing in front of the rest is a body of its own: `body.set_light(lamp)` and `arm.set_light(lamp)`. Each body brings a picture of its brush marks, up to 8 MB (`grain=0, brush=0`: none): light by itself only what moves by itself. The marks are as fine as a frame shows them where the figure is seen at its largest, by its own size and the camera's, at any time of the film, and in a [`P.View`](#a-picture-in-the-picture) that enlarges it. Where a size can't be known before the film is made (one that a spring moves, or that is as large as another object's box), they are as the plays leave it: what is large only in between, light at that size. A figure with joints (`P.Rig`), a `P.Face` and `P.Drawings` see to that themselves: `boy.set_light(lamp)` takes each limb, his head and what lies on it for bodies of their own, and the light, its brush marks included, bends with them.
- Its parts throw shadows on one another by themselves: the head on the neck, an arm on the coat. A member of the group throws one as a whole on what was drawn before it, so keep an arm with its hand in a group of its own; a single shape that lies on another, a cheek or a fold, throws none. A figure needs no groups: each limb, the head and all else that goes by itself throws one wherever it is moved, a raised arm on the chest and on the face. On a `P.Face` or `P.Head`, what is laid over another part throws its own outline on it, a lock on the brow, and the head throws its outline on the neck and the coat, all from as high as they lie; they turn and swing as the drawing does. A fern, a railing or a wheel, which no few round limbs fill, throws its own outline. `casts=[arm, beard]` says by hand which do; it may name what is lit by itself, or not at all, and stands in front, `coat.set_light(lamp, casts=[staff])`. Of a head only what you name throws its outline, `casts=[hair]`, and all of it still takes the shadows of the rest. **`shadow=0`** says that none does; it is .9 unless you say, and `fox.light.shadow` is its tracker. The hand that holds the lamp takes no light from the rest, and `direction=` lamps throw no such shadow (theirs come [through or from behind something](#light-through-a-window-behind-leaves), or lie [on the ground](#light-and-shadow-on-the-ground)).
- A lit drawing is moved, scaled, turned and copied like any other, and its light goes with it. A copy stands under the same lamp; copied in one group with the lamp, it has a lamp of its own.
- **`mouth.set_light(share=.4)`**, with no lamp named, says how much of the light reaches a part: the inside of an open mouth, a window, a cave, what is under a cloak. It loses the hot light first, and its shade is darker too. Say it before or after the figure is lit; `share=1` takes it back, and above 1 more light reaches it than the rest. Said of a whole figure or a group, as of one who stands in a doorway, it is times what each part has of its own. It may follow a value, `share=door.value`. The mouth of a `P.Face` has it by itself: `.4` for the inside, `.5` for the tongue and `.7` for the teeth, `face["teeth"].set_light(share=1)`.
- A part may be lit by itself after its group was, or not at all: `flame.set_light(None)`. A lit shape turns into another with `P.Transform(a, b, as_one=True)`. Text and a change part by part have no such light yet.

### Light through a window, behind leaves

A window lies across a room and bends over whoever stands in it; nobody has to see the window. Give the lamp what stands before it.

```python
import palladion as P
from palladion import expr as X

scene = P.Scene()
panes = P.VGroup(*(P.Square(1.4, fill_opacity=1) for _ in range(6))).arrange_in_grid(3, 2, buff=.2)
panes.apply_matrix([[1, .25], [0, 1]]).shift(1.2*P.LEFT)
moon = P.Lamp(direction=(-.8, .5, .6), color="#9fbcff", through=panes)

wall = P.Rectangle(width=16, height=9, fill_color="#7a6a58", fill_opacity=1, stroke_width=0)
ball = P.Circle(1.3, fill_color="#c98a5a", fill_opacity=1, stroke_width=0)
wall.set_light(moon, form=P.Flat(-1.5))   # level, and that far behind the ball
ball.set_light(moon)

scene.add(wall, ball)
scene.play(moon.direction.animate.set_value((-.3, .5, .6)), run_time=3)   # the light wanders through the room
P.run(scene)
```

- **`through=panes`**: the lamp lights only where the panes are. **`behind=leaves`**: only where the leaves aren't. Both may be said, a window with a tree before it. Draw the panes, the gaps of a blind, the leaves, filled: what counts is how much they cover.
- **Coloured glass** gives the light its colours: draw the window as it looks, `through=P.VGroup(red_pane, blue_pane, lead)`, an SVG, a photograph. Red glass lets the red of the light by, black lead nothing, and where two colours meet they mix as light. The colours are the lamp's seen through the glass: under a paler lamp they are more the glass's own, and `strength=` only makes them brighter. A drawing that is one grey throughout, white panes or black ones, leaves the lamp its colour. What stands in the way, `behind=`, takes all colours alike.
- **Draw it where the light or the shade is to fall** on the picture as the film begins. On a rounded form it bends, and what stands out towards you it meets nearer to the lamp's side; on what is farther back it falls farther along, and when the lamp moves it wanders. `away=` is how far before the picture it stands, so how fast it wanders: half of the way to a near lamp unless you say, and for a far one as far as it is wide. `soft=` is how wide its edge is, .12 of how thick its shapes are; `soft=0` is a hard edge, as sharp as a drawn shape's.
- It belongs to the lamp and is not seen: for leaves that are seen too, `behind=leaves.copy()`. It is animated like anything else, by the object you gave or by `moon.through` and `sun.behind`: leaves that sway, `leaf.always.rotate(.2 * X.sin(2 * P.time()))`, blinds that close, `gap.animate.stretch(.1, 1)`.
- **`form=P.Flat(height)`** is the form of a wall, a floor or a sheet of paper: level, so high over the picture, or behind it below 0. Without it a rectangle swells like a cushion.
- **`form=P.Hollow(depth)`** is the form of an opening, a niche, a pot from above, a mouth: `pot.set_light(lamp, form={"#3a2418": P.Hollow(1.2)})`, by the colour it has in the drawing. Its rim throws a shadow into it, and the deeper it is for its width, the less light reaches it, as `set_light(share=)` would say; a `share=` you say yourself counts instead. What lies wholly on it, drawn after it in the same group, is in it.

### Light and shadow on the ground

A drawing shows a room or a street. Say where its ground is, and shadows lie on the floor and break up the wall, and the light of a window falls over both.

```python
import palladion as P

scene = P.Scene()
wall = P.Rectangle(width=16, height=6, fill_color="#8d7a68", fill_opacity=1, stroke_width=0).move_to(1.9 * P.UP)
floor = P.Rectangle(width=16, height=4, fill_color="#6e4a30", fill_opacity=1, stroke_width=0).move_to(3.1 * P.DOWN)
boy = P.VGroup(P.Rectangle(width=.8, height=2, fill_color="#38507a", fill_opacity=1, stroke_width=0),
               P.Circle(.45, fill_color="#c98a5a", fill_opacity=1, stroke_width=0).shift(1.4 * P.UP)).move_to((-1, -.8, 0))

ground = P.Ground(-2.4, horizon=.9)            # feet at the picture's own distance; the height the eye looks from
sun = P.Lamp(direction=(-.7, .8, .6), color="#ffe2b8")
P.VGroup(wall, floor).set_light(sun, form={"#6e4a30": ground, "#8d7a68": ground.wall(-1.1)}, casts=boy)
boy.set_light(sun)

scene.add(wall, floor, boy)
scene.play(sun.direction.animate.set_value((.7, .5, .6)), run_time=4)    # his shadow goes round him, over the floor and up the wall
P.run(scene)
```

- **Does the camera only look at the picture? Say where its horizon is, `P.Ground(-2.6, horizon=.9)`.** That is the ground as you drew it: first where the feet are of what stands at the picture's own distance, and `horizon` is how high the eye looks from, where the ground would end if nothing stood on it. Where your floorboards run together aside of the middle, give that place, `horizon=(1.5, .9)`. `eye=` is how far before the picture the eye is: 10 unless you say, and more makes the floor deeper for the same drawing. A map or an isometric town has no horizon: `P.Ground(-2, tilt=35*P.DEGREES)`, seen from above at that angle. Put all that shares its light into one group and give that the distance, `P.VGroup(wall, floor, boy).at_distance(12)`. Does the camera travel in between them, each at its own distance? Then it is [the next section](#light-among-things-that-stand-in-the-world).
- **It is the form of what is drawn on it**, `form=ground`, and it knows the rest by where that is drawn: `ground.wall(-1.1)` the wall that faces us with its foot at that height, `ground.wall((3, -1.6), turn=90*P.DEGREES)` one that goes away from us through that place, `ground.level(1.1)` a table so high over the ground.
- **`casts=`** names what throws its shadow there, on every side of it and by lamps of either kind. It stands where its lowest places are drawn as the film begins, on the table if that is under them, and its shadow begins there. In a jump it leaves the ground. Who isn't on the scene yet throws none, and who fades takes it along.
- **`girl.stand_on(ground)`** says that she stands on that ground and on no other, or on a level of it, `ground.level(1.1)`. Who walks up or down the picture takes along where that is: `girl.stand_on(ground, foot=girl["shoe"])`, or `foot=(left, right)`, as places or objects of the drawing.
- **`bottle.set(clear=.8)`** lets so much of the light through where the bottle throws its shadow on a ground, in its colours; so does a part of a drawing, `lamp["shade"].set(clear=.6)`, while the rest throws the shadow it has. It changes only that shadow: how the bottle looks is said by its `opacity`.
- **A room keeps its light** when it moves, grows or is copied with those who stand in it. A lamp's window stays where it is, so take that along: `P.VGroup(room, sun.through).animate.shift(P.LEFT)`.
- `set_light(shadow=)` is how much shadows take.
- Shadows are crisp at the feet and softer the farther they have come; `P.Lamp(soft=.01)` is a clear noon, `.04` it has by itself, `.1` a grey day.
- **A window's light** (`through=panes`) is drawn where it falls, on the wall or the floor that is there, and goes on over the next. A window that is in the picture lets light in from behind, towards us: `P.Lamp(direction=(.3, 1, -.8), through=window.copy(), away=ground.wall(-1.1))`.
- **A street lamp** stands over a place of the ground, and its pool of light lies round that: `P.Lamp(bulb, front=ground.under(foot), reach=3)`.
- A surface is a plane; what is round, a dune or a pillar, is lit by its outline as any shape. A shadow without light, drawn where you want it, is [`P.CastShadow`](#shadows-glows-focus).

### Light that a floor, a screen or the sky gives

The patch of sun on the floor lights the wall behind it and her dress from below, and nothing has to be said for that: what is lit on one ground gives light to the rest that is lit there, and to who stands there. What is drawn bright, a television, a neon sign or a fire, is made a lamp, and so is the sky.

```python
import palladion as P

scene = P.Scene()
plain = {"fill_opacity": 1, "stroke_width": 0}
wall = P.Rectangle(width=16, height=6, fill_color="#6f6a72", **plain).move_to(1.9 * P.UP)
floor = P.Rectangle(width=16, height=4, fill_color="#6a4a34", **plain).move_to(3.1 * P.DOWN)
boy = P.VGroup(P.Rectangle(width=.8, height=2, fill_color="#8a94a4", **plain),
               P.Circle(.45, fill_color="#c98a5a", **plain).shift(1.4 * P.UP)).move_to((-1.2, -.9, 0))
red, blue = (P.Rectangle(width=2.6, height=1.6, fill_color=c, **plain).move_to((1.6, .6, 0)) for c in ("#ff5a30", "#4aa0ff"))
blue.set_opacity(0)

ground = P.Ground(-2.4, horizon=.9)
night = P.Lamp(sky="#26304e")                                    # a little light from all round
tv = P.Lamp(picture=P.VGroup(red, blue), away=ground.wall(-1.1))   # what it shows, hanging on the wall
P.VGroup(wall, floor).set_light(tv, night, form={"#6a4a34": ground, "#6f6a72": ground.wall(-1.1)}, casts=boy)
boy.set_light(tv, night)

scene.add(wall, floor, red, blue, boy)
scene.play(red.animate.set_opacity(0), blue.animate.set_opacity(1), run_time=2)   # the light on the floor and on him goes with it
P.run(scene)
```

- **How much a surface gives back:** `rug.set_light(gives=.3)`, 1 by itself, 0 for none, said of all of it or of a part, before or after it is lit; it may follow a value. More than 1 is a glow stronger than the light on it.
- **How bright the rest of the room is:** where a wall is lit, the walls and the ceiling that aren't drawn send light back too. `P.Ground(-2.4, horizon=.9, closed=.8)` is a small white room, `closed=0` a stage with nothing round it, .5 a room by itself, and 0 a street or a field, where no wall is lit. It holds for the whole film.
- **One ground is one room.** Take the same `ground` for all that is in it. Another `P.Ground(...)` is another room, and so is a copy of a room. Who isn't on it but is lit by one of its lamps is in it too.
- **`P.Lamp(picture=screen)`** is what is drawn there, as it is at each moment: change, move and fade the drawing, and its light goes with it. Add the drawing to the scene as ever; what you never add shines unseen. It shines as what glows does, many times brighter than it can be drawn: `strength=1` does for a screen or a fire in a dark room, a thin neon tube needs 2 to 5. It stands at the picture's own distance, or `front=2` before it, `front=ground.under(foot)` as far as that place, on the ground, `fire_light.stand_on(ground)`, or at a wall, `away=ground.wall(-1.1)`. There it lights the wall round itself too, `P.Lamp(picture=sign, away=street.wall(-.7), strength=2)`: it hangs a little before it, closer the thinner its lines are, `gap=.15` says how far for a wider halo, and with `gap=0` the wall stays dark.
- **`P.Lamp(sky=("#c9d6e6", "#8f9aa6"))`** is a grey day, one colour from above and one from the horizon; `sky="#26304e"` one for both. By ways it is an evening: `sky=[(P.UP, "#5a78b8"), (P.LEFT, "#ff9a5a")]`, mixed between them. It gives a figure a soft form without any other lamp, with or without a ground, and what stands on the ground, named by `casts=`, gets its dark foot.
- Such light has no border: it brightens the shade, in the thing's own colour, and the light of the other lamps lies over it. So a sun stays the light that counts, wherever you name it, and `edge=` and `torn=` do nothing to a sky.

### Light among things that stand in the world

A floor lies [under the camera](#grounds-to-stand-on-walls-a-door-that-opens), people stand on it at their distances, and the camera travels through. The words are the same, and light goes by where each of them is:

```python
import palladion as P

def cut(shape, color):
    return shape.set_fill(color, 1).set_stroke(width=0)

def person(coat):
    return P.VGroup(cut(P.Rectangle(width=.4, height=.8), "#2b2330").move_to((0, .4, 0)), cut(P.Rectangle(width=.55, height=.7), coat).move_to((0, 1.1, 0)),
                    cut(P.Circle(.15), "#d9a07c").move_to((0, 1.58, 0)))

scene, ground = P.Scene(), P.Ground(below=1.6)
floor = cut(P.Rectangle(width=16, height=40), "#7a6048").move_to((0, 20, 0)).lay_on(ground)
wall = cut(P.Rectangle(width=16, height=6), "#8d7a68").stand_on(ground, at=(0, 15))
post = P.VGroup(cut(P.Rectangle(width=.05, height=2.4), "#1a1c26").move_to((0, 1.2, 0)), cut(P.Circle(.09), "#ffe9b0").move_to((0, 2.4, 0)))
post.stand_on(ground, at=(0, 10))
girl = person("#7a3b3f").stand_on(ground, at=(-1, 8.5))
boy = person("#3f5f7a").stand_on(ground, at=(1.2, 12))

lamp = P.Lamp(post[1], reach=5)                              # it burns where the bulb is: behind her and before him
floor.set_light(lamp, casts=[girl, boy])
wall.set_light(lamp, form=P.Flat(), casts=[girl, boy])
girl.set_light(lamp)
boy.set_light(lamp, casts=girl)

scene.add(floor, wall, post, boy, girl)
scene.play(girl.animate.stand_on(ground, at=(1.5, 10.5)), scene.camera.animate.travel(2), run_time=4)
P.run(scene)
```

- **What lies on a plane needs no `form=`**: a floor from above, a table, a ceiling, a road painted in perspective and laid by `at_distance(below=1.6)`. A wall that stands says `form=P.Flat()`; it is even there, unless you say its `stuff`.
- **A lamp is where its bulb is.** One that isn't drawn stands by the same words, `lamp.stand_on(ground, at=(3, 12), above=2.4)` or `lamp.at_distance(12)`. `front=` is 0 unless you say it. A lamp far away shines from a side of the picture that the camera first sees, for the floor too: `P.Lamp(direction=(.4, .4, -1))` is a low sun ahead of us, and shadows come towards us.
- **`casts=`** names what throws its shadow, in whatever layer it stands: the shadow begins at the feet, goes over the floor and climbs the wall, and goes with whoever walks.
- **Light from outside comes through a hole**: cut it, `wall = P.Difference(house, window)`, and say `floor.set_light(sun, casts=wall)`. Glass in it, `pane.set(clear=.8)`, colours the light, and a door that is turned open lets it in. Walls that nobody names stop no light. `through=` and `behind=` are for the light of a flat picture.
- **Is the shadow of somebody near you not there?** By itself the lens sees a floor 1.6 below it from 8 ahead on; what stands nearer has its feet, and its shadow, under the frame. Take a wider `fov`, or go farther back.
- **What a floor, a screen or the sky gives** (above) goes through one picture and not from one layer to another: a painted room keeps all of its light at any distance, `P.VGroup(wall, floor, tv, boy).at_distance(12)`, and a sky lights who stands anywhere. A floor or a table that lies in the world takes neither yet, and gives none; it says so.
- `P.Lamp(soft=.015)` is how soft shadows get for each unit they come here, unless you say it.
- A floor of many stones lit with shadows is drawn faster, and without a limit of about a thousand, as one shape for each colour, `P.Union(*stones)`.

### Soft edges, washes, grain

Where a fill ends is a painter's choice too: crisp on one side and lost on the other, darker at the rim, broken up in the paper.

```python
import palladion as P

scene = P.Scene()
paper = P.FullScreenRectangle(fill_color="#efe3cc", fill_opacity=1, stroke_width=0)
plain = {"fill_opacity": 1, "stroke_width": 0}
wall = P.Rectangle(width=11, height=5.6, fill_color="#c8d5cf", **plain).set_edge(1.1, grain=.8)
table = P.Rectangle(width=12, height=2, fill_color="#d9b48f", **plain).shift(2.3*P.DOWN).set_edge([(P.UP, .05), (P.DOWN, .9)], grain=.8)

pear = P.Union(P.Circle(1.3).shift(.5*P.DOWN), P.Circle(.75).shift(1.1*P.UP), inner_radius=1, fill_color="#d8b345", **plain)
dark = P.Difference(pear, P.Circle(1.75).shift(.75*P.UR), fill_color="#8a4f2a", fill_opacity=.75, stroke_width=0)
dark.set_edge([(P.LEFT, .1), (P.UR, 1), (P.DOWN, .5)])               # crisp at the outline, lost towards the light
blush = P.Ellipse(width=1.1, height=1.5, fill_color="#d9653b", fill_opacity=.6, stroke_width=0).shift(.35*P.DOWN + .3*P.RIGHT)
blush.set_edge(.9, grain=.5)
fruit = P.Layer(pear, dark, blush, clip=pear.copy())

foot = P.Dot((-.4, -1.75, 0), fill_opacity=0)
cast = P.Ellipse(width=4.2, height=.55, fill_color="#5d3b33", fill_opacity=.6, stroke_width=0).move_to((-1.7, -1.8, 0))
cast.set_edge([(foot, .05), (P.LEFT, .8)])                           # softer the further it falls
sun = P.Circle(.6, fill_color="#f0c9a0", **plain).move_to((3.6, 1.5, 0))
sun.set_edge(.5, colors={0: P.WHITE, .45: "#e59a72", .5: ("#e59a72", 0)})   # a wash that dried darker at its rim

scene.add(paper, wall, sun, table, foot, cast, fruit)
scene.play(dark.edge.soft.animate.set_value(.4), cast.edge.soft.animate.set_value(1.5))
P.run(scene)
```

- **`shape.set_edge(.3)`** lets its fill end softly, .3 units wide, half of it inside the outline. Whatever paints it ends so: a colour, a gradient, a picture, a lamp's light. By itself, `set_edge()`, it is a tenth of what it is of.
- **`[(P.LEFT, 0), (P.DOWN, .3)]`** makes it softer in one place than in another: a direction is in the box of what you say it of, `P.ORIGIN` its middle, and an object is followed. In between it goes from one to the other.
- **`grain=.6`**, from 0 to 1, breaks up what is soft and leaves what is hard. At 1 nothing of the edge is left but grains.
- **`colors={0: P.WHITE, .45: "#e59a72"}`** is what the fill is multiplied by across the edge: 0 where it begins inside, .5 the outline, 1 its end. With an opacity, `(colour, 0)`, you say yourself where it ends.
- `shape.edge.soft` and `.grain` are trackers: `shape.edge.soft.animate.set_value(.5)`. Where you named places, `soft` multiplies them, 1 as you said them. For an edge that gets soft later, say `set_edge(0)` first.
- A drawing or an artwork takes one edge for all its shapes. A copy shares it until it gets its own, and `set_edge(None)` ends it.
- A text or an image has none: `.set_blur(.05)`, or a layer's `mask=`, which may be soft. A shape that turns into another has none either: fade from one to the other.

### Glow, colour and grain of the whole picture

What a camera's lens, its film and the developing do is said once, to the camera, and is done to everything in the picture, 2D and 3D:

```python
import palladion as P

scene = P.Scene(background="#0b1026")
moon = P.Circle(.8, fill_color="#fff6da", fill_opacity=1, stroke_width=0, brightness=4).move_to((3.5, 1.8, 0))
sea = P.Rectangle(width=16, height=3, fill_color=P.LinearGradient("#1d3a63", "#0a1430"), fill_opacity=1, stroke_width=0).to_edge(P.DOWN, buff=0)
boat = P.Polygon((-1, 0, 0), (1, 0, 0), (.6, -.45, 0), (-.6, -.45, 0), fill_color="#c9773d", fill_opacity=1, stroke_width=0).move_to((-3, -1, 0))
caption = P.Text("Nobody was awake").to_edge(P.DOWN).fix_in_frame()

scene.camera.set(bloom=1, grain=1, contrast=1.1, tint_darks=P.TEAL, tint_lights=P.ORANGE)
scene.add(sea, moon, boat, caption)
scene.play(boat.animate(run_time=3).shift(4*P.RIGHT))
scene.play(scene.camera.animate(run_time=2).set(exposure=-12))
P.run(scene)
```

- **A scene of lit solids is finished as a film without a word**, as `scene.camera.finish = "film"` says it: a soft glow of what is bright, a little more contrast and colour, darker corners and grain. Before a bare, nearly white page the corners stay as they are. A word you say replaces that word alone, `scene.camera.grain = 0`, before the finish is named or after, and **`scene.camera.finish = None`** gives the picture without any of it. A flat drawing never has it, nor a scene with [frame effects of your own](#a-look-of-your-own), nor clean mathematics: a function's surface or curve, or anything that `color_by=` colours, with what one reads it by: axes, lines, words, a plain floor, balls, arrows and boxes, however rough. A model or a mesh of your own that is no small marker, an image, a shader, a stated `metalness`, light of its own, a sky or mist makes a picture of it, and so do balls and boxes alone; `finish = "film"` gives it to any scene. It deepens every colour a little, the page's and a label's too, and a bright ground lays some of its light over a dark label on it: `fix_in_frame()` keeps a title, a label or a logo exactly as it was drawn.
- **1 is the natural amount, 0 none, 2 twice that**, of `bloom` (what is bright glows round itself), `halation` (a red rim round what is brighter than white), `glare`, `vignette` (darker corners, which lead the eye to the middle) and `grain`.
- **`bloom` begins above `bloom_from`**, 1 as it starts, which is white: a lamp glows and a page doesn't. A light needs something darker round it to be seen: on white paper it is lost. In a flat drawing a lamp is a thing with a `brightness`: at 2 it begins to glow, 4 is a lamp, 8 a strong one, and its middle is the brightest place. `glow=` alone lays light round a thing that keeps its own colour, brighter at the rim than inside. Light that is added passes white too, `blend="plus"` over something bright; a plain colour ends there. For bright colours to bloom too give it `bloom_from=.7`, and less for a haze over everything. That counts for lit solids and for a flat drawing; what is drawn or lies as a page beside lit solids glows from white on, whatever `bloom_from` says, so black words on it stay black. A sunlit wall or floor hardly glows; a lamp does. Thin lines of light need a `brightness` of 5 to 10, or `bloom_from=.4`, which also keeps their glow steady while things move fast.
- **`glare`** is for a light that blinds: a flash, a star that bursts, a welding arc. It lays a veil over all of the picture, strongest beside the light and thinner with the angle from it, as an eye sees it; at 1, by how bright the light is and how large. So a lamp's is hardly there, and a disc one unit across needs a `brightness` in the hundreds, `P.Dot(radius=.5, brightness=400)`. Without it such a flash is a flat white disc that ends in black. It goes away with its light, also when that leaves the frame. A drawing's light ends at 19,000 times white. A solid that shines and is narrower than some four pixels flickers as it moves, and its veil with it: a light that small is a `P.PointSource`.
- **`P.PointSource((3, 2), strength=300, color="#cfe0ff")`** is a point of light, on a drawing and in a 3D scene alike: a star, a far lamp, a spark. Its strength is the light that reaches the camera, so it is as bright however far it stands. 1 is a white dot without any glare; 300 the brightest star of a night, 1e4 a welding arc, and `star.animate.set(strength=1e6)` a supernova that whitens the frame. It needs `scene.camera.set(bloom=1, glare=1)` to show more than its dot, and lights nothing by itself.
- **`contrast`** and **`saturation`** leave the picture at 1. `contrast` turns about a middle grey, `contrast_around=.18`; on white paper write `contrast_around=.9`, so that the paper stays white and the ink deepens. **`contrast_color`** says how much stronger colours get by it, from 0 to 1: at 1 each channel gets the contrast by itself, as in a print, and skin in lamp light goes to orange; at 0 the picture has the same contrast and its colours stay what they were. `"film"` has .35, and with `contrast_color = 1` it has stronger, more orange skin and reds. A `saturation` above 1 goes by it too: at 0 it acts on pale colours and hardly on strong ones.
- **`tint_darks`** and **`tint_lights`** lean the dark and the light parts towards a colour, and `tint=.3` leans them farther; white paper turns slightly cream under an orange, half as much at `tint=.08`. They change no brightness.
- **`exposure`** is in stops: 1 is twice the light, -1 half. Animated to -12 it is a fade to black.
- **To find the exposure of a lit scene, measure it.** `python3 scene.py --at 4 --measure-exposure=clock` prints the line to paste, `scene.camera.exposure = 2.9`, by which the script's `clock` is a middle grey at 4 s, how far from one it stands as it is, and how much of the frame is then burnt out or black. Without a name it measures what is in focus, or else the middle of the frame, and says which; a lamp or a flame in it doesn't count, unless it is the thing you name, and mist and beams (`P.Haze`, `P.Cloud`, `P.LightCone`, `P.LightShaft`) count with what you see in them. It changes no picture. `--at` alone prints the measure too, where the frame is more than two stops from a middle grey and the script states no exposure. That is a number, not a fault: a white room and a night measure so. A script that states its exposure, `scene.camera.exposure = 0` included, isn't told. What a dark scene is about belongs one or two stops under a middle grey, a face by candlelight say: take the printed number less that. **To have it measured by each run**, while the light still changes, write `scene.camera.exposure = P.measured_exposure(clock)`, less a stop with `- 1`. It is one number for the whole scene, so nothing pumps, and the run prints it, to be written in its place once the light is settled. It is kept in `scene.exposure.json` beside the script. Commit that file with it: then every machine builds the same picture, one without a GPU too, which can't measure and takes the number from there. Without `at=`, seconds, it is the middle one of five moments spread over the scene, of those at which the clock is seen. `scene.camera.animate.set(exposure=P.measured_exposure(window, at=6))` goes from the room's to the window's.
- **What `fix_in_frame()` holds lies over all of this**, so a caption keeps its colours, and stays when the picture fades.
- Each is a value as any other: `scene.camera.animate.set(bloom=2)`, `scene.camera.exposure = -glow.value`. A film takes them for all its scenes, `P.Film(..., grain=1, contrast=1.1)`, and a scene's own win, word by word.

## A figure that acts

A figure is drawings on joints. You say where the joints are and which drawing goes with what; from then on it is moved by poses.

```python
import palladion as P

D, flat = P.DEGREES, dict(fill_opacity=1, stroke_width=0)
girl = P.Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8),
                     "shoulder": (.4, 3), "elbow": (.8, 2.4), "hand": (.95, 1.7), "hip": (.2, 1.8), "knee": (.24, 1), "foot": (.22, .12)},
             chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"},
             sides=("arm", "leg"), alive=1)                                                       # typed once, there are two
for side in ("left", "right"):
    girl.add(P.Limb(width=(.36, .28, .2), color="#27304f"), on=f"{side} leg")                     # bends along the leg
    girl.add(P.Limb(width=(.28, .23, .17), color="#d8573c"), on=f"{side} arm")
girl.add(P.Limb(width=(.85, .75, .3), color="#d8573c"), on="body")
girl.add(P.Circle(.5, color="#f2c3a0", **flat).move_to((0, 3.9, 0)), on="head")                   # goes whole with the head
girl.shift(2.6*P.DOWN + 5*P.LEFT)

UP = girl.pose({"right shoulder": 110*D, "right elbow": 40*D, "head": 8*D})                       # a pose is a value
OUT = UP | {"right elbow": 5*D}
ball = P.Dot((2.6, .2, 0), radius=.15, color="#f0c040")

scene = P.Scene(fps=24, background="#f3e6cf")
scene.add(girl, ball)
scene.play(P.Walk(girl, to=ball.get_left() + P.LEFT, mood="happy"))
scene.play(P.Act(girl, {.4: UP, .65: OUT, .9: UP, 1.15: OUT, 1.7: girl.rest}))                    # waves
scene.play(girl["left hand"].animate.reach(ball.live.get_center()))                               # and holds on to it from here
scene.play(ball.animate.shift(.8*P.UP))
P.run(scene)
```

- **Say the acting in poses at their seconds**, `P.Act(girl, {.4: UP, 1.7: girl.rest})`, not joint by joint. It draws back before it goes and passes where it stops, and the hand comes after the elbow. `push=0` takes that out, `push=1.5` says it louder; `overlap=` is how much later each joint is. A pose names only what it moves, so a walk and a wave go together. A moment may be a spoken word, `{voice.cue("hello"): UP}`. A pose at 0 is how the act begins, from its first frame.
- **She stands still until she has to go.** An arm or a leg sets out by how far it goes, a third of a second before its moment for a hand's breadth and a whole one for over the head; the back takes three quarters, and a part's other drawing is there at the moment. So three seconds between two poses are three seconds of standing, and not a drift. A slow change is said: a moment that is a pair, `{(3.6, 5): UP}`, is when it begins and when it is there; `within=float("inf")` has all of an act on its way all the time, `within={"right arm": .4}` is another time for a part. That is of a whole figure, one rig with its limbs on a body (`sides=`). An arm or a head on a rig of its own and a row of drawings (`along="rise"`) are on their way from pose to pose all the time, so that a body put together of several stays together: say how long each stands, `{3.2: {"rise": 0}, 4.4: {"rise": 2}}`, or `within=`.
- **An act is as long as its last pose says.** A hand that comes after its elbow is still coming to rest then, and does so under whatever you play next, until you say something else of that joint: another act goes on from it as it moves; a pose at 0, `set_pose` or `.animate` ends it there. In a `Succession`, a `Sequential` or a group it is the same, at the group's pace. Under a `rate_func` that isn't linear, the act's or the group's, all is at rest by the last pose.
- **`P.Act(value, {.3: 1, .8: .2, 1.4: 0})`** takes a `P.ValueTracker` through numbers in the same way, resting where two neighbours are equal: a blink, a flame, how far a door is open. `push` is 0 for it unless you say it.
- `UP | {...}` changes a pose, `P.mix(A, B, .5)` is one between, `UP.mirrored()` the same on the other side, `UP.only("right arm")` a part of it.
- **`{"hips": {"shift": (0, -.4)}}`** in a pose takes the body down and her knees bend: her feet stay where they stand whatever the body does. So she crouches before a jump, sits, leans over to one side. `{"hips": {"at": (1.2, .8)}}` says instead where in the scene they are. What takes her with her feet is `girl.shift(...)`.
- **`{"chest": {"twist": .5}}`** in a pose turns the shoulders about the back, the left one forward, and `{"hips": {"twist": -.2}}` the hips. Seen from the side the near shoulder goes one way and the far one the other. A body drawn on the back's chain or on marks goes with its limbs: the armhole stays round the arm as it swings, reaches or shrugs, the belt and its knot go with the cloth, and the waist takes up the rest. A walk and a raised arm do it by themselves; a part put on a joint, `on="chest"`, goes whole.
- **`P.Walk(girl, to=door)`** or `by=-3`: her feet don't slide, at any speed. `mood=` is one of [these](#names-for-poses), "usual", "tired", "sneaky", "run"; some of several, `{"tired": .4, "sneaky": .3}`; or one after the other on the way, `["sneaky", "run"]`. `stride=.9, bounce=.1, lean=.2` change one thing of it, `push=` all of it. **It is over when both her feet stand**; her arms and her back come to rest after that, under whatever you play next.
- **A figure walks backward** where it goes away from where it looks: one drawn from the side to its other side, another with `facing="right", by=-1`. One drawn from the front goes a short way with side steps, facing us, and farther than two legs' length in the steps of one seen from the side; `facing="us"` or `"right"` says which. **One goes along with another:** `go = P.Walk(mom, by=4)` and `scene.play(go, P.Walk(girl, along=go))`, as far and as fast as she, a quarter of a second behind (`late=`), in steps of her own legs; at a pace that is no walk for them she runs. Two who set out together don't keep step, and `late=0` has them do so. On a cart or in a boat, `girl.shift((cart.value, 0, 0))`, she walks on that.
- **Four legs go as two do.** A figure drawn from the side with two pairs of legs, `P.Rig(..., profile="right", chains={"back": "hips loin chest neck head", "hindleg": "hips hip knee hock paw", "foreleg": "chest shoulder elbow wrist hoof"}, sides=("hindleg", "foreleg"))`, has `mood=` "walk", "trot", "canter", "gallop", "bound" and the moods, and `["walk", "trot", "gallop"]` on the way.
- **`P.Act(bird, {.18: DOWN, .4: UP}, times=9)`** goes round and round: wings that beat, their tips trailing by `overlap=`, a tail that wags, a fish whose bend runs down its back.
- **`girl["right hand"]`** is a point: read it, turn it (`.animate.set_angle`), follow it, put another thing on it. `.reach(point)` puts a hand or a foot there and keeps it there, `.release()` lets go. In a pose, `{"right hand": {"at": "mouth"}}` is a hand at a place, and `{"right hand": {"at": boy["left hand"]}}` one that stays on another figure's. Its `turn` there is told against the forearm, `{"at": "mouth", "turn": 20*D}`.
- `{"right arm": {"stretch": .7}}` in a pose is an arm that comes towards us: its bones are that long.
- **Put a figure together in any order**: a part stays where it is seen and goes with the figure from there, one that was moved, posed or goes by a value too.
- `alive=1` lets her breathe and shift her weight by herself. **How she breathes** is said in poses: `{"breath": "slow"}`, `"quick"`, `"shallow"`, `"heavy"` or `"held"` from then on, until `"usual"`; and once, at a moment of an act, `{1.4: {"breath": "sigh"}}`, `"gasp"` or `"deep"`, or less of one, `{"sigh": .5}`. In numbers, `{"every": 2, "much": 1.5}`: seconds a breath, and how deep.
- **A body of one drawing goes as a body does.** Put on the back's chain, `on="body"`, a coat, a dress or a tunic drawn once hangs from the hips below them: down by its weight when she leans, on her thighs when she sits or lifts a knee, a little after her when she sets off or stops, and on the ground where she sits so low. Draw it whole, down to the hem, and the legs whole under it; pocket, buttons and folds go with it if they are put on the same chain. What ends above the middle of the thighs, a shirt or a jacket, goes with the hips as before. `hangs=.4` on that part is a stiff skirt, `hangs=0` none of it, `hangs=P.Spring(2, .25)` light cloth that swings; `P.Hang(below="end", on=())` hangs cloth from the last joint of any chain, and `hangs=1` a banner from a bar.
- **A back is a line, not a board.** Where hands hold on to something above the ground and the hips are out past the feet, her weight hangs on them and the back bows out by itself (a hand on her own belt carries nothing); so it does where `{"body": {"stretch": .8}}` presses it together, which widens the belly and hardly the collar. `P.Rig(..., gives=0)` is a stiff back, `gives=2` a limp one. It comes on top of your angles, and those can say as much themselves: a pull on a rope is `{"hips": {"shift": (-.5, -.5), "turn": 14*D}, "chest": 26*D, "head": -18*D}`, low, most of the lean in the chest and the head held against it. The same lean with all of it in the hips is a plank that tips over.
- What hangs comes after: `loose={"tail": P.Spring(1.7, .25)}` for a chain, a braid, a sash. Poses may say such a chain too, `{"tail": 40*D}` or one joint of it: where it is thrown is yours then, and how late it comes its own; a small `weight=`, `P.Spring(2.6, .3, weight=.5)`, keeps it up there. `P.Spring(2, .3).follow(x.value)` is the same for anything else.
- **What hangs loose lies on things**: after `hedda.lands("scarf")` her scarf falls over her own head, arms and shoulders, stays there, slides off when it has to, and lies on the floor. `on=["head", table, him]` names what it may lie on instead, parts of hers and other objects, moving or not; `ground=` is a floor's height, `ground=False` none. `rub=0` slides, .4 is hair, 1.5 wool on hair; `limp=0` keeps a tail's own bend there. Drawn on a thing or touching it, it lies there from the start; drawn deeper in it, it hangs before it until it has been clear of it, and so does what comes down on a shoulder with its end first. A thing holds it only while it is on the scene and shows. The wider what you draw on the chain, the wider the bends it lies in.
- **A throw is a pose, and a quick return lets go**: `P.Act(hedda, {0: {}, (.15, .35): {"scarf 0": 185*D}, (.8, .9): {"scarf 0": 0}})` whips it up before her face, and it falls from there by itself. It stays on her head when enough of it is over the crown as you let go: turn it farther, let go later, or bend its last joints over (`"scarf 4": 60*D`). A pose taken back slowly lowers it.
- `P.Spring(1.1, .2, weight=1)` with `lands` is a rope: it falls, piles up and drags by its whole weight. A strip on one chain has no folds across it and doesn't lie on itself; it lies on the outside of things as the picture shows them, not on a face tilted back. What lands and what it lies on go in one held layer, or in none.
- **What folds over a thing hangs over it**, a scarf over a face, a towel on a rail, a strap over an arm, a coat over a chair's back: `lands` is for what comes down on a thing's outline, `drapes` for what goes over a line before it, comes up behind that and hangs down on this side, on top of itself. `towel.drapes("towel", {"rail": rail}, rub=.6)` says over what it can hang, by the names that poses use: a thing that is long, a pair of places, `("left elbow", "left hand")`, or one place and how wide the crest is there, `(face["nose"], .2)`. Then `{.75: {"towel": {"over": "rail"}}}` throws it, and it lies there at that moment; `(.15, .75)` says when it sets off too, and `{"over": None}` lets it fall. It is folded over the ridge with its back to be seen where it comes up, swings, goes along with what it lies on, and slides along that or off it where it is tipped too far. `rub=.3` is silk, 1 wool; `ground=` a floor that it falls on and lies in a heap; `back=` how light its back is, or a drawing of it. Put the ridge between its two sides: `rail.set_order(in_front_of=towel["towel behind"])`. A chain takes six or more joints for it, and a towel that is loose at both ends begins with the figure's first joint.
- **A hand has an end of it** by that joint's name: `{"right hand": {"at": "scarf 5", "holds": "scarf 5"}}` on her own, `{"hand": {"at": towel["t8"], "holds": towel["t8"]}}` of another. Wherever the hand goes then, that goes along, gathered in the hand, and the rest comes after it, over the ridge and off; `{"holds": None}` drops it.
- **`P.Drawings({"open": hand, "fist": fist})`** is several drawings of one part, shown one at a time or, where they have the same paths, blended: `on="right hand"`, then `{"right hand": "fist"}` in a pose. Draw a hand `"relaxed"` first and a `"fist"` beside it: a run, a march and a stomp close it by themselves (`fist=0` leaves it open), and a pose that says `"open"` goes over that. `P.Drawings(..., along="turn")` is one value along a row of views, `P.Drawings("art/splash/*.png", height=2.4)` a row of files. `marks=` names the same places in each, by which one bends toward the next. A drawing for a whole pose, sitting, lying, seen from the front, is [further down](#drawn-for-a-pose-and-from-several-sides).
- **`P.Face(head, eyes=..., brows=..., mouth=...)`** is a head that turns and a face that acts, on places you read off the drawing: `P.Act(face, {.2: {"surprised": 1, "nod": 5*D}, 1.4: "happy"})`. `turn` is how far it is turned from us, 0 at us, .75 a three-quarter view, 1.57 to positive x, however the head is drawn: one drawn at `view=.75` stands at `turn` .75, and 0 has it look at us. [What it can do has names](#names-for-poses). `2.0: {"feels": "sad"}` in place of `"happy"` is a [change of feeling](#a-solid-figure-that-acts), eyes first and the mouth last, with a breath and with the chest and the shoulders of the figure that wears it; `"hides": .7`, `"swallows": 1` and `"trembles": .6` beside it as there. A feature may be **several drawings of your own**, `mouth=P.Drawings({"rest": closed, "smile": smile, "oh": oh})`, and so one side's eye or brow, each drawn where it lies on the head: the one is seen that is nearest to what a pose or a feeling says, by its name.
- **She looks at things**: `{"gaze": {"at": bird, "head": .3}}` in a pose, of a face or of a figure that wears one, at a point, a place by its name or an object, which she then follows. The eyes are there in two or three frames and the head comes after, `head` of the way, though never farther than its drawings show both its eyes, the eyes giving back what it takes on. She goes on looking until another pose says a gaze; `{"gaze": None}` ends it. By itself it is `face.animate.look_at(bird)`. `{"look": (.2, 0)}` moves the irises by themselves, 1 being the edge of the eye: for a last correction, not to aim.
- **So is a face between its changes.** Lids take .16 seconds, brows .3, a mouth .4, a head .6, just before the pose's moment, but a turn that goes on through a pose doesn't stop there. `within={"brows": .1}` changes one of these, `within=float("inf")` has it move all the time.
- **`overlap={"eyes": -.1, "mouth": .06}`**: the eyes a tenth of a second before the rest, the mouth after.

### Things in drawn hands

They are taken, carried, handed over and put down in the words of solid figures. Say once where a hand has things, as places in the picture, and which part of its drawing lies over them:

```python
smith.hand("right hand", palm=(2.1, 1.4), over={"fist": fingers, "hold": thumb})                  # a part for each of its drawings, or one for all

scene.play(P.Act(smith, {.8: {"right hand": {"at": mug, "holds": mug}},                           # closes on it as it comes
                         1.6: {"right hand": {"at": "mouth", "with": rim, "turn": 40*D}},         # the mug's rim goes to the mouth, tipped
                         2.8: {"right hand": {"at": offered, "turn": 0}}, 4.4: {"right hand": {"at": None}}}),
           P.Act(boy, {3.6: {"right hand": {"at": mug, "holds": mug}},                            # and it is the boy's
                       4.6: {"right hand": {"at": table_top, "holds": None}}, 5.2: {"right hand": {"at": None}}}))
```

- **While a hand holds a thing, `at` says where the thing goes**, level as it was taken; `turn` tips it. What is attached to it goes along and tips with it, `mug.attach_to(tray)`: any hand may take it off, it then goes with that hand alone, and put back on the tray it goes with the tray again. Put things down with `"holds": None` before the hand goes elsewhere.
- **Who has what goes by the film's order**, whichever line made an act and whatever group it plays in. A thing may be one drawing or a `P.VGroup`; the script moves, turns and copies it as any other, in the hand too. A copy of it is in nobody's hand, and a copy of a figure stands as that does and has nothing.
- **`"with": tip`**, a point on the thing as that is at this line or a part of it, has that go to the places instead of the thing's middle: a pen's point, a cup's rim. `"aims": "down"` is the way from the middle to it. Both last until `"with": "palm"` or `"holds": None`.
- **Two hands:** `{"right hand": {"at": tray, "by": (-.5, 0), "holds": tray}, "left hand": {"at": tray, "by": (.5, 0), "holds": tray}}`; say it of both wherever it goes, or send only the first and leave the other where it is on it.
- **From one to another, drawn or solid:** the taker says `"holds"`, the giver nothing; a giver waits until it is taken.
- **A hand closes and opens by itself**, on its drawings `"hold"`, `"fist"` or `"pinch"` by the size of the thing, or with fingers that are chains; `hand(..., holds="hold")` or the pose itself, `{"at": mug, "holds": mug, "fist": 1}`, says which. It arrives open and closes round the thing as it touches it, over about a sixth of a second.
- **`"round": rope`** closes a hand round what it doesn't carry, a rope, a rail, a rein, until `"round": None`; the palm goes behind it and the fingers before it. A rope drawn to `smith["right palm"].live.get_center()` goes where the hand has it. `{"at": rail, "hold": 1}` is the same for as long as the hand is there.
- **Hand in hand:** `{"left hand": {"joins": girl["right hand"]}}` in the one's pose and the same of this one in the other's, in the same play. Neither goes to where the other's hand is; both come to one place between them, as low as both arms reach, and stay joined whatever the two then do, until each says `{"at": None}`. **Round a wrist:** `{"right hand": {"at": girl["left wrist"], "hold": 1}}`, an arm, a knee or its own other wrist too; the hand comes to it from beside, over nothing but that limb, and turns with it as far as a wrist gives. The palm is painted behind that limb and the thumb over it, and of two joined hands the one that is painted later lies on top; `"lies"` says it otherwise, the other's hand or the limb `"before"` this hand or `"behind"` it.
- **Which way a hand points:** `"fingers": "up"`, `"forward"`, `{"down": 1, "in": .3}`, whatever its forearm does. `"with": "fingers"` or `"pinch"` puts these on the place and not the palm, once `hand(fingers=, pinch=)` has said where they are.
- **What lies before what:** a thing in a hand is painted over the palm and under the parts of `over=`. `"lies": "before"` or `"behind"` puts it before or behind the whole hand. `sword.set_order(in_front_of=girl["body"])` puts a thing between any two parts of a figure, at any moment, and `sword.set_order()` back where it was.
- **Its elbow goes by itself**, outwards under a low hand and down under one that is held out, and evenly from the one pose to the next; of a figure drawn from several sides it is only told in words that it stays on one side, so say the side where its hand passes close to the shoulder. `"right elbow": "down"` beside the hand's place says otherwise, for as long as the hand is there: `"up"`, `"down"`, `"out"` or `"in"` of one who faces us, `"forward"` or `"back"` of one from the side.
- A `ReachWarning` names the hand, the second and how far it stops short of its place as all is at that second, whoever walks there in the same play. Lean the figure (`"chest"`, `{"hips": {"shift": ...}}`) or bring the thing nearer. Of a hand that takes an end of cloth none is given, for where that is by then shows only in the frame.

### Names for poses

| Of | There is |
|---|---|
| a `P.Face`, `"happy"` or some of several, `{"happy": .5, "shy": .4}` | `"calm"` `"content"` `"happy"` `"laughing"` `"excited"` `"amazed"` `"surprised"` `"proud"` `"tender"` `"shy"` `"mischievous"` `"winking"` `"determined"` `"suspicious"` `"confused"` `"worried"` `"afraid"` `"sad"` `"crying"` `"in pain"` `"sulking"` `"angry"` `"disgusted"` `"bored"` `"sleepy"` `"curious"` `"thinking"` `"doubtful"` `"hopeful"` `"awed"` `"moved"` `"relieved"` `"dazed"` |
| its `"eyes"`, or `"left eye"` | `"rest"` `"wide"` `"smile"` `"glad"` `"low"` `"narrow"` `"shut"` `"angry"` `"sad"` |
| its `"brows"`, or `"left brow"` | `"rest"` `"up"` `"glad"` `"lazy"` `"low"` `"angry"` `"sad"` `"afraid"` |
| its `"mouth"` | `"rest"` `"smile"` `"grin"` `"laugh"` `"frown"` `"smirk"` `"sly"` `"pout"` `"sneer"` `"press"` `"snarl"` `"oh"` `"wail"` `"yawn"` |
| its numbers | `"turn"` `"nod"` `"tilt"` `"blink"` `"look"` |
| `mood=` of a `P.Walk` on two legs | `"usual"` `"natural"` `"proud"` `"tired"` `"sneaky"` `"happy"` `"strut"` `"march"` `"stomp"` `"shy"` `"old"` `"hurried"` `"jog"` `"run"` |
| `mood=` of one on four | `"usual"` `"natural"` `"walk"` `"trot"` `"jog"` `"canter"` `"gallop"` `"run"` `"bound"` `"proud"` `"happy"` `"hurried"` `"tired"` `"sneaky"` |

### Your own drawings, traced or painted

Have each part drawn whole, apart from the others, limbs straight: one sheet, every piece once, nothing touching, on nothing. A joint is a place you read off the picture.

```python
def part(box, height=4):                                           # x, y, width, height on the sheet, in pixels
    return P.ImageMobject("boy.png", crop=box, height=height*box[3]/864)

arm = part((140, 400, 85, 400))
shoulder, elbow, hand = (arm.at_pixel(x, y)[:2] for x, y in ((176, 439), (170, 576), (183, 691)))
boy = P.Rig(joints={"shoulder": shoulder, "elbow": elbow, "hand": hand}, chains={"arm": "shoulder elbow hand"})
boy.add(arm, on="arm")                                             # the painting bends with the arm
```

- A painted part, `P.ImageMobject`, bends by what is painted of it: leave what is round it empty. The far arm and leg are the near ones once more, `arm.copy().fade_to("#3b2145", .4)`, before they join the figure, and so of a shape that is painted with an `ImagePaint`. A drawing, `P.trace("boy.png", crop=..., ground="white")` or `P.SVGMobject`, bends path by path, can be lit (`boy.set_light(lamp)`) and follows a theme; one shape of it, `boy.add(art["red-1"], on="arm")`, or those of a `select`, come out of it onto the figure and stay where they are seen. The same rig takes either, or both.
- Type the joints straight where the drawing is straight. A drawn or painted limb whose joint is called elbow or knee bends there as one does, within its own thickness, with a point outside and the two halves touching inside. A `P.Limb` and any other chain, a tail, a sash, go round as a hose does; `round=.3` on a part makes it so for a sleeve. `boy["elbow"].bend = -1` says to which side the elbow goes as the hand reaches: right of the way from shoulder to hand, 1 left of it.
- Where a limb goes under another part, draw it on under there: the end of a thigh is seen when the leg swings. In an armhole paint the bare shoulder, not the dark of an empty sleeve: some of it is seen beside the arm.
- **A figure drawn three-quarters that walks to a side** has its shoulders and its hips apart: say `profile="right"`, by which it walks as one seen from the side, type the joints of both sides, `{"right shoulder": (-.5, 2.4), "left shoulder": (.6, 2.4), ...}`, and the chains without a side, `chains={"arm": "chest shoulder elbow hand"}, sides=("arm",)`.
- Draw the toes on past a last joint where they begin, `"leg": "hips hip knee foot toe"`: they bend there and lie flat on the ground as the heel comes up. The same goes for any limb whose drawing goes on past its last joint.
- A forearm out of a sleeve is a stretch of the arm: `chains={"arm": "shoulder elbow hand", "fore": "elbow hand"}`, the forearm `on="fore"` and over it the sleeve `on="arm", round=.3`, which bends close about the elbow and keeps that inside.
- A painted head turns and acts as a drawn one does: have the bald head without eyes, brows and mouth, and the hair apart, painted in register, then `face = P.Face(head, eyes=..., brows=..., mouth=..., ink={"white": P.LinearGradient("#b99a86", "#f3e6d6"), "iris": P.LinearGradient("#1c0a08", "#8a4a24"), "brow": "#4a2412"})` and `face.add(hair, over=1.32, loose=P.Spring(2.4, .26))`. What one sees behind his head between the locks, as he turns, is made of the hair by itself; `lined=False` leaves it out. Hair at the nape that you painted goes on with `behind=True`. What doesn't bend with a head, glasses, a comb, a badge, is laid on it with `stiff=True`, on each of its drawings, and goes over whole from one into the next.
- **A head stands on a neck of its own.** Have the head painted without a neck, and the neck and shoulders by themselves from the front, the neck going on up behind the jaw to the height of the nose: `P.Face(head, ..., neck=(x, y), collar=(x, y), body=bust)`, `neck` where the head turns and `collar` where the neck comes out of the shoulders. It stays as long and as thick as you drew it however he nods, and his shoulders come round a little after a large turn: `follows=.3` of it, 0 leaves them. `bends=.5` is how much of a nod is in the neck. Painted in one with its neck and shoulders, a head has `collar=` alone.
- **A head that turns all the way is drawn from several sides**, a `P.Face` for each with its own hair, and is then one face: `head = P.Head(front, quarter, side)`, `P.Act(head, {.4: {"turn": 1.57, "happy": 1}, 2: {"gaze": {"at": bird, "head": .8}}})`. `turn` is 0 at us and 1.57 at positive x, and the other side is the mirror picture. Say `view=` of each, .6 for three quarters, 1.57 from the side, where a face has one eye and brow, `eyes={"right": ...}, brows={"right": ...}`, and `mouth=` goes from its corner to the edge of the face. Draw that edge as one line, brow, nose, lips, chin, with the mouth closed: it opens with the lips and the jaw, whatever the mouth says, with an ink line or without. Where one view gives way to the next, the two are bent into one shape, and the paint of the one goes over into the other in a quarter of a second or sooner, in a fast turn at once; a head that stops there shows one of the two. Paint or draw the views to one size, 30 to 50 degrees from one to the next: front, .8 and 1.57 is a good set, front, .55, 1.05 and 1.57 a better one. Beyond some 55 degrees the far eye and the hair get long before the change. A head that goes round behind wants 2.35 and 3.14 besides. What helps most is the same things drawn in each: the same locks, ears at one height, light from one side (in the mirror picture it comes from the other). In a head of shapes give an ear, a lock and a knot of hair a closed shape each in every view that shows them, and they go whole from the one into the other; a lock that one view alone has goes back to its root before the change, and an ear at the edge of the face in behind the cheek as he turns away, however far over the head it is laid. Draw each in the order it has in that view: an ear that is behind the cheek in one and on it in the next comes out from behind the cheek. A view goes into another head as a copy, `head.views[0].copy()`, and is there as you drew it. With `set_light` a lamp stays where it is while he turns, and light and shadows go on through a change of view. Say `nose=` of each view that shows the nose before the cheek, at its tip. Give the neck and shoulders once, under all of them: `P.Head(front, quarter, side, body=bust, collar=(x, y))`. If one sees him from behind, by his turn or as the camera goes round, draw them from there too, in the same place, `back=bust_from_behind`: else the front of the coat is under the back of his head.
- **`hair.set_shadow(P.Shadow(atop=True, color="#4a1420", opacity=.55, blur=.09, offset=(-.12, -.2)))`** before it is added: its shadow falls on what of the figure lies below, the brow and the ear, and on nothing beyond. So does an arm's on the coat, a belt's, a hat's. It works in any `P.Layer`.
- Hair, and cloth that you want to lead by hand, bend by places on them: `boy.mark({"hem": (.2, .5)}, on="hips", loose=P.Spring(4, .5))`, then `boy.add(tunic, on=("collar", "waist", "hem"))`.

## A solid figure that acts

A solid figure is an artist's model with its rig, seen in 3D. It is moved by the same poses, and no bone of it need be known.

```python
import palladion as P

girl = P.Figure("rain")                                    # stands at the origin, faces -y, 1.65 m tall
table = P.Box(1, .5, .03, bevel=.006, color="#8a5a3c", roughness=.6).move_to((0, -.5, .85))
cup = P.Cylinder(radius=.035, height=.09, color="#f4efe6").next_to(table, P.OUT, buff=0).shift((-.2, .08, 0))
bird = P.Sphere(radius=.05, color="#e0483e").move_to((1.1, -1.2, 1.7))
rim, aside = cup.get_center() + (0, .035, .045), cup.get_center() + (.3, 0, 0)     # the edge that is on her side; where it goes

scene = P.Scene(fps=24, background="#5b6470")
view = scene.camera
view.set(look_at=(0, 0, 1.25), distance=2.6, azimuth=-80*P.DEGREES, elevation=5*P.DEGREES, fov=26*P.DEGREES)
scene.add(girl, table, cup, bird)
scene.play(P.Act(girl, {
    0: {"gaze": cup, "head": {"nod": -.08}, "mouth": {"press": .3}},
    1.0: {"right hand": {"at": cup, "holds": cup}},
    2.0: {"right hand": {"at": "mouth", "with": rim}},
    2.9: {"gaze": {"at": bird, "head": .6}, "brows": "up", "eyes": {"wide": .5}, "mouth": {"oh": .2}},     # she hears it, over the cup
    3.7: {"right hand": {"at": aside, "holds": None}},
    (3.6, 5.0): {"mouth": {"smile": .8}, "eyes": {"smile": .5}, "brows": {"up": .3}, "head": {"tilt": .12}},
    4.6: {"right hand": {"at": "right side", "relaxed": 1}},
}), view.animate(run_time=5).set(look_at=girl["head"], distance=1.5))
P.run(scene)
```

- **Which there are:** those that `python3 -m palladion.library` lists, [ready ones](#ready-ones-by-name) that are fetched as you name them. One [of your own](#a-figure-of-your-own), a folder in `~/.local/share/palladion/figures` or where `PALLADION_FIGURES` says, goes before a ready one of the same name. Somebody new is [made from words](#people-creatures-and-things-by-what-they-are). `print(girl.words())` says all that poses may say of this one: its expressions, the shapes of eyes, brows and mouth, the places its hands go to. Cast those together that are drawn in one manner: a face with painted eyes beside a modelled one looks like two films.
- **See its words before you choose one.** `girl.sheet(path="words.png")` draws the face in every word it knows, `girl.sheet({"shy": {"face": "shy"}, "a wave": {...}}, path="mine.png", of="body")` your own poses, in a second. Choose from the page and not by the name: what a large mouth does well is nothing on a small one, and a face that stands three metres off acts by lids, brows, the head's angle and the hands.
- **Look at the acting before you draw the film.** `girl.act(POSES).strip(3, 5, .125, path="strip.png")` draws moment after moment with what moves under each, in seconds and without the scene; `of="body"`, `of="right hand"` or `of="mouth"` says what of it. An act is good or bad by its timing, and only a run of moments shows that. `strip` knows one figure and nothing of the scene: two who play together are looked at with the `--strip` of the script. `girl.act(POSES).where("head", 15)` is where a part of it is at a second: a head goes far with every reach, and a thing that a hand brings to it is best placed from there. Then draw a few frames of the scene for light and composition, `python3 scene.py --at 2.5`, a run of its frames, `--strip 60-90`, or all of it, `--storyboard --every .25`, by which two who play together are judged best. A strip has twelve pictures: what lasts for a frame alone is seen in a run of twelve frames or fewer.
- **A pose's moment is when it is there.** Until it has to set out a thing stands still: eyes take .16 s, brows .3, a mouth .4, a head .6 at most, a hand .3 to .9 by how far it goes, one after the other. That is what makes it look alive, so say a slow change as a pair, `(3.6, 5.0): {...}`, when it begins and when it is there; it begins no earlier than what an earlier pose has the same part do is there, and a `HurriedWarning` says so where that takes from its time. `within={"head": 1}` and `overlap={"mouth": .3}` change it for a whole act, of a part or of one control or word, `within={"jawOpen": .15}`. A pose names only what it changes: what it doesn't name stays. The parts of a pose are not there all at once: eyes and hands on the moment, brows a tenth later, a mouth .17 and a head that follows a look up to half a second. An act lasts until the last of them is there, so what comes after it in time is best a pose of the same act, or is counted from `act.run_time`. Say no `run_time` on an act: that stretches every moment of it. `scene.wait(1)` or another animation beside it holds the end.
- **`"gaze": cup`** has it look at a thing, wherever that goes, at a point, at a part of another figure, `boy["head"]`, or at us, `scene.camera`, wherever that goes; `None` is straight ahead. The eyes go first and the head follows by its share: `{"at": bird, "head": .6}`. With 0 the head goes by its pose and turns only by what the eyes can't reach, some 30 degrees aside and 20 up; `"head": "still"` leaves it where it is, so that the eyes alone slip to a thing; a head that is bowed on purpose, `"head": {"nod": -.9}` with a gaze ahead, wants that too, or it comes up as far as the eyes don't reach. The longer it goes on looking, the more of it the head takes on, up to half as much again in a second and a half: at first a look is the eyes'. What `"head": {"turn": ..., "nod": ...}` says is added to all of that while the eyes stay where they look, so that somebody shakes their head at you by `"turn": .3`, then `-.3`, then `0`. A look aside is mostly the neck's, and chest and hips come round a little with one that goes far; who shall turn to somebody is turned, `"chest": {"turn": .4}`, or walks; feet come round for what is behind; `"body": "still"` leaves them as they stand, for a glance over the shoulder. For a thing on a table .1 to .2 is enough: with more, hair hides the eyes. Who stands right over a table shows us the top of the head even so: have it go down to the thing, `"hips": {"shift": (0, -.1, -.3), "nod": -.2}` with both hands on the edge, or sit; give the head 0 of the look and lift it, `"head": {"nod": .2}`; and put the camera behind the thing, low, so that thing and face are in one picture. What lies further round than a neck goes takes the chest along, then the hips, and one who stands takes two small steps for it, as far as right behind its back; who sits, walks or holds on to something goes no further than the chest does. It blinks as it turns far, which can hide the very glance you mean: `"blink": False` in the same pose leaves that out. `{"at": boy["head"], "by": (0, -.4, 0)}` looks beside it. When and at what somebody looks tells more than any expression, so begin there.
- **The face:** an expression by its name, `"face": "worried"` or `{"happy": .6}`; a feature's shape, `"brows": {"sad": .6}`, `"eyes": {"wide": .5, "smile": .2}`, `"mouth": {"smile": .7}`, one side alone, `"left brow": {"up": 1}`; or a single control, `"mouthSmileLeft": .4`, `"jawOpen": .2`. Little is much in a close-up: begin at half. What is on one side alone, a smirk, one brow, belongs on the side that the camera sees. A feature that a pose names has what the pose says and nothing of before, so a smile goes by `"mouth": "rest"`. Real feelings don't set in everywhere at once: `7.0: {"mouthSmileLeft": .5}, 7.12: {"mouthSmileRight": .5}, 7.4: {"eyes": {"smile": .4}}` is one side first and the lids last.
- **A change of feeling is one word,** `2.0: {"feels": "sad"}`, at the moment at which it strikes, with any expression's name. `"face"` puts a face on; `"feels"` has it come to that from whatever it felt before, in the order in which it goes through a person: the eyes stop and the lids answer, a breath, the brows, a slow blink, the smile goes out one corner after the other, and the new mouth comes last, with a swallow after it. A joy is in the eyes before it is in the mouth. Head, chest, shoulders and breath carry it until it feels something else. A fright takes half a second, a loss two; `(2.0, 6.0): {"feels": "sad"}` says it yourself. Two at once are `{"feels": {"hopeful": .5, "worried": .5}}`, and `"hides": .7` beside it keeps that much of it out of the mouth, which presses its lips or goes on smiling while the brows and the lids tell. `"dazed"` is somebody who isn't there, who wakes by the next feeling. What the same pose or a later one says of a feature, a hand, the head is what that does; a whole `"face"` ends the feeling. Leave a second and a half before the next change, and give it something it answers: a look, a word, a thing. Alone at a moment are `"swallows": 1` and `"trembles": .6`, a lip that is not quite held, until `"trembles": 0`; and the breath, `"breath": "sigh"`, `"gasp"`, `"deep"` once, `"slow"`, `"quick"`, `"shallow"`, `"heavy"`, `"held"` from then on until `"usual"`.
- **The body** is `"hips"`, `"chest"`, `"neck"`, `"head"`, each `{"turn": left, "nod": up, "tilt": to its right shoulder}` in radians, and the hips `"shift": (left, forward, up)` besides, where **forward is plus**, unlike in `"by"`, where it faces −y: `{"hips": {"shift": (0, 0, -.2)}}` bends the knees, since the feet stay. **It sits** by `{"hips": {"at": stool}}`, on top of what is there, with its feet under its knees; a seat is .45 high and its table .72. On a bench each sits where it stood before it; `"by"` counts from its middle. Chest and shoulders go after a hand that reaches and after a look far aside by themselves; what you say is added; the arm stretches out first, and what is more than an arm away the body goes along for. **A place of the head goes to a thing** by `{"head": {"at": flower, "with": "mouth"}}`: a nose to a flower, a bill to a fish, a snout to a hand. `"with"` is one of the figure's own places on its head (the mouth unless you say another, or the only one there is), `"by"` as for hands; neck and trunk bend for it, the hips go back over the feet or down, and the feet stay. Have it look there first, `"gaze": flower` half a second before, and say `{"head": None}` to let go. It goes no further than neck and trunk do: who stands too far off walks there first. `"right shoulder": {"up": .3}` shrugs. `"breath": 1` is a chest that is full.
- **Hands are put on things,** never bent joint by joint: `{"right hand": {"at": cup}}`, a thing, a point `(x, y, z)`, or a place of its own, `"chin"`, `"mouth"`, `"nape"`, `"left ear"`, `"left hip"`; `"right side"` lets it hang. `"with"` is what of the hand is there: `"palm"` unless you say `"fingers"`, `"pinch"` or `"wrist"`, and what suits the place on its own body; that ends as the hand goes on to another thing or somewhere else, so say it again where you mean it again. **There it lies on the skin by itself:** at `"chin"` it has the chin between thumb and forefinger, on `"mouth"`, a cheek, `"forehead"`, `"nape"`, `"chest"`, `"belly"` and a hip its fingers lie on what is there, it lies beside a nose and leaves the eyes free, and it goes along as the head turns; so say no more than the place. **So it does on somebody else:** `{"right hand": {"at": girl["right shoulder"]}}` lays it on a near shoulder or round a far one, an arm about her, round behind her and not through her, also as she sits down or turns in the same play. `{"at": "mouth", "point": 1}` hushes, `{"at": "chin", "fist": 1}` rests on a fist, and `{"right hand": {"at": "chin"}, "left hand": {"at": "belly"}}` is somebody who thinks. On a thing, palm and fingers lie on the side that the palm looks at. `"by": (x, y, z)` is how far from the thing's middle, x to the figure's left and -y forward: `"by": (-.075, 0, 0)` with a `"pinch"` is the left edge of a letter 15 cm wide. It says about where; that hand and thing touch is seen to. `"fingers"` and `"palm"` are where they point: `"forward"`, `"back"`, `"up"`, `"down"`, `"in"` to its middle, `"out"`, or several, `{"up": 1, "in": .3}`. **It finds its own hold:** `{"at": cup, "holds": cup}` says all that is needed. It takes a thing as people usually take one of that size and shape for what your poses go on to do with it, to use it, to carry it or to give it to somebody: it closes round a mug or a stick, has a pen or a card between the pads of thumb and forefinger, a ring by its side and not by its hole, a heavy plate on the palm, and a lantern hangs from its bent fingers. The elbow goes where the arm has it easy, clear of the body, and leaves the faces free for the camera; `"right elbow": "out"` in the same pose says it yourself. It turns for that as a wrist can, comes open, and each joint of each finger closes until it meets the thing's own skin. So say `"palm"`, `"fingers"`, `"with": "pinch"` or `"with": "palm"` only if you want it held otherwise than it comes to do by itself (it then turns little from what you say), and of something large which part you mean, `{"at": bucket[1], "holds": bucket}`; don't measure out a hand's thickness. `"with": "pinch"` closes on a thing without `"holds"` too. On a hand that you hold `"flat"` or `"open"` a thing lies, its weight over the palm; what would tip over there, a ring on its edge, the fingers close on all the same. It opens where it lets go, within a third of a second, so leave that before it sets out again. How it is held, if you want it otherwise: `"relaxed"`, `"flat"`, `"open"`, `"fist"`, `"point"`, `"pinch"`, `"hold"`, `{"at": cup, "hold": 1}`, or two by halves, `"relaxed": .5, "fist": .5`, which come to 1 together (`"relaxed"` is what the others leave over, so `"fist": .5` alone says the same); a finger alone is added to that, `"index": .3` or `"thumb": -.2`, 1 as in a fist, and `"spread": 1` parts them. A greeting is a hand up beside the head that shows its palm, `{"at": (x, y, 1.5), "palm": "forward", "fingers": "up"}`: its fingers come open and a little apart by themselves; a wave is that again, `"tilt": .3` and `"tilt": -.3` in turn, every quarter of a second. `"turn"`, `"nod"` and `"tilt"` turn the hand about what it is on, with what it holds: a bottle that lies with its neck away from her is set upright on its way by `{"at": place, "nod": 90*P.DEGREES}`, one whose neck points to her left by `"tilt"`. `"right elbow": "out"` where the arm goes the wrong way, and `"down"` for one that takes or holds something before it with a pinch: without that the elbow stands up beside it like a wing. An arm is as long as it is, and the whole body goes for what lies further: it leans from the hips, squats for what is on the ground, goes up on its toes for what is high, and stands again when the hand comes back; for a hand held up high, in a wave, a hail or a fist, hips and chest tilt away from it and bend back, and the head goes along. So say nothing of hips and chest for that; what you do say of them, `"chest": {"tilt": .1}`, is added. A thing on the ground is best .35 to .45 m before its feet; half a metre more than an arm's length is about as far as it gets, and past that the hand stops short and a `ReachWarning` says by how much: walk nearer. From the ground and back up takes 1.4 s each way. From a stool .65 to .7 m from its hips is comfortable, and at .85 it lies on the table. A wrist bends as far as a wrist does: told to point where it can't, the elbow goes round for it, and the hand comes as near as it gets. A hand has weight by itself: shoulder and chest set out before it, the wrist leads, it comes in slowly, and what is held up in the air drifts a little; so give it time, .4 or more between two places, .9 to its own face, and none before the last step of a walk is done: a hand that is at a chin at once is no thought. A pose close after another that lies on the way it takes anyway is passed without a stop, which makes an arc of it: `1.0: {...}, 1.25: {...}, 1.6: {...}`. Say it as a point; where a hand takes something it stops. Don't leave it hanging in the air when it has said what it had to: `{"right hand": None}` lets any limb go, a hand, a foot, a trunk, back to where it is when nothing is said of it; or put it onto the table. Seed's big arm is a limb like that, `{"big arm": {"at": (.4, -.6, 1.3)}, "big fist": 1}`: it points, takes and `"holds"`, shrinks back and hangs; its hand turns by itself, keeps a cup upright that it carries, and `"palm"` and `"fingers"` may be said of it. What a thing is taken from or put down on, a table, a shelf, is seen by itself: the hand comes over its edge, its fingers lie on it and close under the thing as that leaves it. A hand told a point that the body has come over since, as it leans for something else, comes before the body and doesn't go into it. **Arms go round what stands there by themselves:** a hand that comes up from a lap goes over the table's edge, and an elbow goes out or up where the table, a shelf or a wall would be in the arm. So say where a hand is to be, not the way there. That holds for every solid larger than a hand as it stands when the act begins, by a box round each piece of it; what the figure is in itself, a room, doesn't count. Where an arm can't be clear an `InTheWayWarning` says how deep it is in what and when: have the figure stand off, or the hand elsewhere. `girl.keep_off(tree)`, once before her acts, has her keep off the box round the whole of a thing, and off a small one; `girl.keep_off(None)` lets a ghost's arms go through all. `{"left foot": {"at": step}}` puts its sole on top of a thing, or at a point; `"nod"` below 0 lifts the heel.
- **`"holds": cup`** in a hand's pose: from that moment the thing goes with the hand, where the hand has closed on it. While it does, `"at"` says where the thing goes, upright as it was taken: `{"right hand": {"at": aside, "holds": None}}` puts it down there and lets go. It stands then on what is there: a place that is a few centimetres too high or too low is mended, and `"at": table` or `"at": saucer` is on top of that; let go well above it, it stays in the air, and its fall is yours. Say `"holds": None` before you send the hand anywhere else, or the thing comes along. `{"at": (0, -.33, 1.2), "nod": 45*P.DEGREES}` lifts a letter and turns its face to the reader. The other hand helps by `{"left hand": {"at": letter, "with": "pinch", "by": (.075, 0, 0), "palm": "up"}}` a moment later, and then goes where the letter goes. It goes on being turned so until a pose says another `"nod"`, or says anew where palm and fingers point. A thing that is taken from above and lifted to the face wants a `"nod"` of 75°, or the hand is before it. Another hand, or another figure's, takes it by saying the same, [in one play if you like](#two-who-react-to-each-other). What flies to a hand is caught in the same play, `ball.animate.shift(...)` beside the act; if a later line reads where the thing is, let it arrive in a play before. What it has from the first frame on and never lets go is added to the hand, `girl["right hand"].add(pen)`, and so is a hat to `girl["head"]`; there x is to its left, -y forward and z up. What stands on a tray that it carries, and a hat that a hand will take off, are attached, `mug.attach_to(tray)`, `hat.attach_to(girl["head"])`: they tip and nod with it until they are taken.
- **It uses what it has by a place on it.** `"with"` such a place puts that, and not the thing's middle, where `"at"` says, and `"aims"` is the way that place then looks, out from the thing's weight, or, on a flat side of it, a hammer's face, a book's cover, straight out of that: `{"right hand": {"at": spot, "with": nib, "aims": {"down": 1, "forward": .4}}}` writes, `{"at": "mouth", "with": rim, "aims": {"up": 1, "back": .5}}` with `"mouth": {"oh": .3}` drinks, and a pose later `{"aims": {"back": 1, "up": .2}}` and `"head": {"nod": .18}` tip the cup (of a round rim name any place: it drinks from the side that is handy, and carries the cup upright again when the hand next goes elsewhere), `{"at": over_the_cup, "with": spout, "aims": {"in": 1, "down": .5}}` pours; a key, a brush, a spoon or a match goes the same way. How it is rolled about that way follows: so that the arm has it easy and a doughnut keeps its icing up; bitten into by an edge, it is `{"at": "mouth", "with": edge, "aims": "back"}`. The place is a point of the scene where the thing is at that line of the script, `nib = pen.get_center() + (.075, 0, 0)`, or a part of it, `kettle[2]`. Say it in a pose after the one that takes the thing. **It strikes** with `"hits": 1`: `{2.2: {"right hand": {"at": nail, "with": face, "aims": "down", "hits": 1}}}` is a stroke of a hammer, drawn back beside her shoulder by itself, there at that very second and fastest then, where a hand comes in slowly otherwise; the nail moves from 2.2 on. The same line at 3.0 is the next stroke; `"hits": .3` is a tap, of a bare hand a knock at a door or a pat, out of the elbow alone, where from .7 on the whole arm is in it; a pose just before that has the hand raised where you want it is kept. Work lies before the shoulder of the hand that does it, some 30 cm from her belly: farther off, or on her other side, she bends over it and her arm goes across her. A fist on a table and a clap are the same word. From then on `{"at": next_spot}` is enough, in later acts too, until `"with": "palm"` has it go by its middle again, or `"holds": None` puts it down as it lay. The hand knows from the start what is to come: it takes a pen that will write as one takes it to write, and a cup so that the elbow hangs at the mouth. So play the taking and the using in one act.
- **It holds a thing out to somebody:** `{"right hand": {"gives": boy}}`, in a pose after the one that takes it. Where that is follows from the two: the one who gives reaches out nearly as far as the arm goes and the one who takes needn't, before them if they stand side by side, the lower the nearer they stand, below both faces, with the side to him by which one takes such a thing. He takes it by `"holds"` as ever, a moment later, and the giver's hand is off it by itself; the hand that takes it over gives way a little under its weight. `"by"` moves the place, `"at"` instead of `"gives"` says your own. Have two who deal with each other stand 1.2 to 1.3 m apart, which is where two stretched arms meet with the thing between them, and turned to each other, some 40 degrees each, `boy.rotate(40*P.DEGREES, axis=P.OUT)` before they are moved apart: of two who stand side by side to us only the heads turn, and that is how it looks. Who takes something draws it to himself next, `{"right hand": {"at": (.20, -.30, 1.10)}}` some .6 s later, and the giver's hand goes home a little after that: a cup that stays in the air where it changed hands looks hung there.
- **It has hold of what it doesn't carry** by `"hold": 1`: a rail, a door's handle, the edge of a table, a shoulder, `{"right hand": {"at": boy["left shoulder"], "hold": 1}}`, a wrist, `boy["left wrist"]` or its own, `girl["left wrist"]`, round which it closes and with which it goes. The hand closes on it, and goes and turns with it from there: with both hands on a wheel, `{"right hand": {"at": wheel, "by": (-.17, 0, 0), "hold": 1}, "left hand": {"at": wheel, "by": (.17, 0, 0), "hold": 1}}`, play `P.Rotate(wheel, ...)`; a door is opened by turning the door. Leave some 4 cm for the fingers between a handle and the door. The same words have the free hand join the one that carries, at a mug, a tray, a heavy book: `{"left hand": {"at": mug, "hold": 1}}`, and it goes to the mouth and back with both. **Two hands have one thing** when a pose says `"holds"` of both, `both = lambda at: {"right hand": {"at": at, "holds": box}, "left hand": {"at": at, "holds": box}}`: they take it from its two sides, and it goes level between them to wherever `both(place)` says; `"holds": None` of both puts it down.
- **It wears what you add to a part of it,** and a hand may take that off: `girl["head"].add(hat)`, the hat placed as if her head were at the origin; then `1.0: {"right hand": {"at": hat, "holds": hat}}, 1.6: {"right hand": {"at": beside}}, 2.4: {"head": {"wears": hat}}, 3.0: {"right hand": None}`. The hand brings it back by itself to where it sat. What was never on it says where its middle goes, from that part: `"wears": (crown, (0, 0, .2))`; the head, the chest or a shoulder may wear. One solid, or a `P.Group` of several, is taken off as a whole. Where the skin is that it is to lie on, the part says: `girl["head"].skin((.6, -1, 0), by=(0, 0, .08))` is the place on it that far to the left and forward, as things are placed that are added to the head, so `plaster.move_to(...)` that and add it; a scarf's rings are as wide as `girl["neck"].skin(way)` says to each side. A hand takes a thing off a part that moves too, a pear from a twig on a beast's head that nods: it comes to where that is by then.
- **It puts its weight into it:** `{"right hand": {"pushes": .8}, "left hand": {"pushes": .8}}` while both are on a crate; `"pulls": .8` on a rope; `"pushes": "down"` or `{"down": .9, "forward": .2}` on a lever. 1 is as hard as it can. The hips go first and the trunk after, a foot is set back or forward for it, who pulls sits back into it. It lasts until the hand goes elsewhere or is told `0`. What gives is yours to move, `P.stops({1.2: 0, 2.6: .5})` for the lever's turn: the slower it starts to give, the heavier it is, and the hands go with it by `"hold": 1`.
- **Where it stands:** `girl.shift((1, 0, 0))`, `girl.rotate(40*P.DEGREES, axis=P.OUT)` turns it to its left. Places in poses are the scene's, wherever it stands. One unit is a metre, so a face fills the frame from 1.2 m with `fov=20*P.DEGREES`, and a head and shoulders from 1.8. `look_at=girl["head"]` keeps the camera on it wherever it goes, `look_at=girl` on the middle of its body. How large it stands says what the shot is about: whole, from 4 to 6 m at the same angle, for where it is and that it goes; to the knees or the waist for what it does; the face for what it thinks, and nobody reads a thought in a face less than a fifth of the picture high.
- **Several shots of one scene** are cuts of its camera: `cut = lambda second, **where: view.animate(run_time=0).set(**where).at(second)`, each in the same play as the acts, `scene.play(P.Act(...), cut(2.7, **FACE), cut(4.3, **THING))`. A look, then what it looks at, then the face again is how one tells what somebody thinks. Where the camera stands in the figure's own place, take it out for that shot: `P.Do(scene.remove, girl).at(4.3), P.Add(girl).at(5.7)`; its act goes on meanwhile.
- **`alive`** is breath, blinks, small jumps of the eyes, the small moves of hips, chest, head and idle hands that nobody is without, and how it stands: on one leg, the other foot set a little ahead, and every three or four seconds on the other one, by two small steps; 1 unless you say `P.Figure("rain", alive=.5)`; `girl.alive.animate.set_value(0)` freezes it. `P.Act(girl, POSES, blinks=(2.5, 6.4))` places blinks beside its own: one before a change of mind reads as a thought. That is a body, and no thought: two who wait are only alive if one of them glances at the other, or at the way by which somebody is to come. `P.Figure("rain", blinking=0)` has none but those. A face that is held is a little more and a little less of what it shows, so a look may stay for seconds.
- **What hangs swings by itself:** a ponytail stays behind as she sets out, swings past as she stops, and comes to rest. `P.Figure("rain", loose={"ponytail": P.Spring(1.2, .2)})` has it slower and longer about it, `P.Spring(1.2, .2, inertia=1.5)` thrown further, `None` for its name held still; a name that isn't there is answered with those that are. Arms that hang and a trunk or a third arm of which nothing is said come after the body the same way, `"right hand"` and the limb's own name; `loose=False` holds all of it still.
- **Its clothes are cloth** where its card says so, or where you do: `P.Figure("queen", cloth="silk")` has all that it wears loosely be silk, `cloth={"gown": "wool", "scarf": False}` says it for each by its name, and `cloth=False` has everything go with its bones, as a coat of tin would. A gown hangs from the hips and shoulders, is pushed by the knees, stays behind as she turns and settles after she stops; it lies over the stool she sits on, blows in a `P.Wind`, and drags over whatever else you name, `cloth={"gown": {"of": "silk", "touches": floor}}`. A [cloth's](#cloth-and-wind) other words go there too: `spacing`, `hem`, `settle`, `inertia`. It is worked out when you render, with her whole performance, and anew from the first moment that you change: play an act with `cloth=False` or `--draft` until it is right.
- **Light:** without a word of yours it has a portrait's three lamps. For your own begin with **`girl.lamp(scene.camera)`**: a lamp placed from where the face looks, 45° to that side of its front on which the camera is and 35° above, which lights both eyes and lets the further cheek go darker. `scene.add(girl.lamp(view), girl.lamp(view, 3, side=150*P.DEGREES, color="#8fa6e8"), P.Mobject(Light(kind="fill", color="#59606e")))` is a face lit, parted from the ground by a second lamp behind it, and what a room sends back (`from palladion.core import Light`). The number is lux: 5 to 7 for the lamp that leads, 3 to 4 from behind; a fill's strength is how light its colour is. Its front is the one that it has at that line; `looks_at=boy["head"]` places the lamp for where it is going to look. `side=-45*P.DEGREES` lights the side away from the camera, for a darker face; `girl.lamp(window)` has the light come from there. `size=.3` is harder and `size=1.5` softer, `away=` how far it stands. **In a room by day or evening** the sun leads, `sun = Light(kind="directional", casts_shadows=True)`, `P.Mobject(sun.aim((1, .25, -.4), illuminance=14))`: for the sun `aim` takes the way that its light goes, and walls with a window in them throw its patch on floor and table. Beside it 2 to 3 lux from the window's sky, a `rectangle` as large as the window and just inside it (it lights only what is before it), one or two for what the lit things throw back, and a fill that isn't too dark, `#59606e`: what neither sun nor sky reaches, the inside of a hand, has nothing but that. It is a light like any other: place your own by `lamp = Light(kind="rectangle", size=(.8, .8), casts_shadows=True)`, `lamp.translation, lamp.color = (-1, -1.6, 2.2), "#ffd9ae"`, `scene.add(P.Mobject(lamp.aim((0, 0, 1.45), illuminance=5)))`. A lamp behind a head needs `casts_shadows=True`, or it shines through it on teeth and eyes. The spot of light in its eyes comes from your lamps by itself; `P.Figure("rain", eye_light=.5)` has it half as bright, 0 leaves it out.
- **A lamp that burns and is carried** is a light in a group with what one sees of it, and a value says how it burns. A panel this small shines nearly to all sides if it is `two_sided`; turn it so that one side looks at her.

  ```python
  burns = P.ValueTracker(1)
  flame = Light(kind="rectangle", size=(.05, .05), color="#ffb25e", two_sided=True)
  flame.aim((0, .5, .1), illuminance=9)            # 9 lux half a metre away: on her, and as much on our side
  flame.power = flame.power * burns.value
  glass = P.Sphere(radius=.032, color="#ffd08a", unlit=True, glow=P.Glow(color="#ffb25e", size=.2, strength=1.2*burns.value))
  foot = P.Cylinder(radius=.05, height=.10, color="#3d4350", metalness=.6).shift((0, 0, -.09))
  lantern = P.Group(foot, glass, P.Mobject(flame)).move_to((-.45, -.3, .86))
  scene.play(P.Act(girl, {.6: {"gaze": lantern, "right hand": {"at": lantern, "holds": lantern}}, 1.6: {"right hand": {"at": (-.25, -.42, 1.25)}}}))
  scene.play(burns.animate(run_time=1).set_value(.15))
  ```

  It throws no shadow so: `casts_shadows=True` would have it shut in by its own glass. `unlit=True` on a solid shows its colour as you wrote it, whatever the light.
- **How long:** an act lasts until the last of it is there, which for a look far aside is half a second or more after its pose, for a hand that comes back from the ground 1.4. `act.run_time` and `walk.run_time` say it before you play them, and `walk.there` when it stands; time what others do from those. The next play goes on from how it stands, so one scene with cuts needs no pose said twice; another `P.Scene` begins with `girl.shift(...)`, `girl.rotate(...)` and a `set_pose` of the last act's end. For a first look, `--size 640x360` draws a film in a fraction of the time.
- `P.mix`, `|`, `.mirrored()`, spoken words as moments, `girl.animate.set_pose(...)` and two acts at once are as [above](#a-figure-that-acts). It is drawn on Linux so far.
- **`P.Walk(girl, to=door)`** walks it over the scene's floor, on two legs or on four, and it stops before a thing with room for its knees and before another figure at a talk's distance; `before=.8` says how far from its middle. It turns to where it goes: on two legs on the spot first where that lies behind it, on four round a bend. `facing=window` is what it looks to at the end, `through=[(1, 0), (2, 1)]` places on the way, which then is a curve; `by=1.5` goes straight ahead, `by=-.5` backward, `facing=boy` alone turns it where it stands. `mood=`, `push=` and the numbers of a gait are those of the [drawn figures](#a-figure-that-acts). `ground=lambda x, y: ...` is the floor's height, for a stair or a hill.
- **A walk is added to the act,** so play both at once: `self.play(P.Walk(girl, to=table), P.Act(girl, {.3: {"gaze": table}, 1.8: {"right hand": {"at": "chin"}}}))`. Arms that hang swing, one that is somewhere stays there. Let it look at the thing before it sets out, a third of a second or more: a walk that no look has asked for is a figure being moved. Then a gaze on the way, and a face that knows why it goes. The walk takes the time of its steps and is over when both feet stand; the arms and the weight come to rest after that, under whatever you play next, and `.at(go.end - .3)` has a hand set out before.
- **It leans on things** with any part: `{"left shoulder": {"against": door}}`, `{"back": {"against": wall}}`, `{"hips": {"against": table}}`, `{"head": {"against": boy["left shoulder"]}}`. Say what touches, and nothing of how the body gets there: it leans from its feet, which stay, or from its hips where it sits, the part's skin comes to lie on the thing's face, and it goes along where that goes, a door that is opened, a shoulder that breathes. `{"back": {"against": None}}` has it stand by itself again. The parts are `"hips"`, `"chest"`, `"back"` (hips and shoulders both), `"head"`, a `"left shoulder"`, a `"left elbow"`, and the places its card names, `"left cheek"`, `"forehead"`; a hand `"against"` a wall is a hand `"at"` it. `"press"`, .3 unless you say it, is how softly it lies there, 1 for somebody asleep. `"pushes": .8` beside it is how hard it works at that thing: the hips go into it and a foot is set back. **Stand it near:** .25 to .45 m from the middle of its feet to the face for a grown figure, a little less for a shoulder; further off it gives up more and more, and a `ReachWarning` says by how much it stops short. Slide down a wall with `{"back": {"against": wall}, "hips": {"shift": (0, 0, -.4)}}`. **An elbow on a table** goes with a hand at the face, `{"left elbow": {"against": table}, "left hand": {"at": "chin"}}`; the trunk comes down for it, and the table's edge must be under the elbow, so seat it with that edge at its belly. Hair and hands that hang keep out of what it leans on.
- **It sits down and stands up:** `P.Walk(girl, to=stool, facing="away")` has it turn before the stool, look back at that over its shoulder and stand with its back to it, then `P.Act(girl, {(0, 1): {"hips": {"at": stool}}})` sits it down, bowing as it goes, and `{(0, .9): {"hips": {"at": None}}}` stands it up. Hands of which nothing is said lie on its legs then. **One movement goes into the next:** `walk.there` is the second at which its last foot is down, and `walk = P.Walk(girl, to=stool, facing="away")`, `scene.play(walk, P.Act(girl, {(walk.there, walk.there + 1): {"hips": {"at": stool}}}))` sits it down out of its turn; `rise = P.Act(girl, {(.4, 1.3): {"hips": {"at": None}}})`, `scene.play(rise, P.Walk(girl, to=door).at(rise.start + 1))` has it set out while it still comes up, in the last third of that. Give both a reason in the eyes first: a glance at the seat before it goes there, a look to where it will go before it rises. In the half second before that it breathes in, its shoulders come up and it draws a foot back under it, so leave it that time: `{.3: {"gaze": door}, (1.1, 2.0): {"hips": {"at": None}}}`. Only who stands can walk. In a timeline written as one, `scene.timeline = ...`, nothing but its walks may have moved it before a walk.
- **Two hand in hand:** `P.Act(mom, {1: {"left hand": {"joins": girl["right hand"]}}})` and in the same play `P.Act(girl, {1.1: {"right hand": {"joins": mom["left hand"]}}})`. Each says it of its own hand. They meet halfway between the two, as low as both arms reach, palm to palm, so an adult's arm hangs and a child's goes up to it; right hand and right hand of two who face each other shake hands. It holds through all that they then do, until each says `{"at": None}`. Side by side they stand .45 m apart, two grown ones .55; a hand on a shoulder is `{"at": girl["left shoulder"], "hold": 1}`.
- **One goes along with another:** `go = P.Walk(mom, to=door)` and `scene.play(go, P.Walk(girl, along=go))`. She stays where she stands from mom, wherever that one goes and turns, with steps of her own legs, a quarter of a second behind (`late=.1` for one who isn't led), so a hand that holds her draws her along before her feet go.
- **On what moves it comes along by itself.** Who sits on a seesaw's seat, `{"hips": {"at": seat}}`, goes, tilts and turns with that; who stands or sits in a cart is put into its group, `ride = P.Group(cart, girl)`, and `ride.animate.shift(...)` moves all. The rest of the body follows from how it moves: setting out leaves chest and head behind, stopping throws them forward, a seat that comes up bows them, one that falls away lets them rise, and a tilt is taken back so that the face stays up. Legs that reach no ground hang and swing. Move it as such a thing moves, a second or more for a metre, or the body is thrown as it would be.

### A drawing that follows the acting

Give a material the same movement as the figure, even before the first act. Pick a surface by one of the names in `girl.meshes` (here the file calls it `face`). Where one mesh has several materials, name one of its draws, e.g. `girl.mesh("coat/0")`. This changes what the rig already draws; don't add the surface to the scene again.

```python
head = P.frame_of(girl["head"])
ink = P.ShaderMaterial("eyes.slang", "Eyes",
                       centre=head.point((0, -.08, .03)), across=head.x, up=head.z,
                       blink=girl.control("blink"), narrow=girl.control("left eye", "narrow"))
girl.mesh("face").material = ink
```

In the painted surface use `at.position` with that frame, and `at.toEye` for the direction to the eye that sees this very spot, even in a second view. A lamp's `.arrives` lets a shadow cross the drawing. For a mark that can stay in the coordinates of a single rigid surface, `at.own` is shorter.

- `P.frame_of(thing)` gives the local zero (`.origin`) and axes (`.x`, `.y`, `.z`) in the scene, including the scale and shear of its parents. `.point(xyz)` moves a place with it, `.vector(xyz)` an offset without the translation. Use a thing with its own frame, not a selection. Add the figure to the scene for its solved pose, even if hidden. A part follows its joint, not individual points of the skin.
- `girl.control` gives a live number or one part's shape weight, not the final deformation. The common blink includes blinks the figure makes by itself and on a change of gaze. For a wink read `girl.control("eyeBlinkLeft")` separately. The same works with your own numbers, as in `crane.control("swing")`.

### The words at a glance

| Of | Word | Says |
|---|---|---|
| a place | `"at"`, `"by"` | a thing, a point `(x, y, z)` in the scene or a place of its own by name; `"by"` is added to it, metres **along the figure's own axes, however you have turned it**: it faces −y, its left is +x, so `(0, .2, 0)` is .2 nearer to it. (A gaze's `"by"` alone is along the scene's.) |
| the look | `"gaze": {"at", "by", "head": .45, "body": "still", "blink": False}` | the head's share of the way, 0 to 1, or `"still"` |
| hips, chest, neck, head | `"turn"`, `"nod"`, `"tilt"` | radians: to its left, up, to its right shoulder; .1 is seen close, .3 from afar |
| hips | `"shift": (left, forward, up)` | metres, forward is plus; the feet stay. Down is `(0, 0, -.2)`, a flinch back `(0, -.1, -.05)` |
| hips | `"at": stool`, then `{"at": None}` | sits down, stands up |
| a hand | `"at"`, `"by"`, `"with"`, `"palm"`, `"fingers"`, `"holds"`, `"aims"` | what is there, of the hand or by a place on what it has; where the palm looks and the fingers point; `"holds": cup` takes it along, `None` lets go; which way that place then looks |
| a hand at work | `"pushes": .8`, `"pulls": .8`, `"pushes": "down"`, `"hits": 1` | how hard, 0 to 1, and which way if not ahead or back; the body goes behind it |
| two hands | `"joins": girl["right hand"]` | hand in hand, or a handshake: both figures say it, each of its own hand; `"at": None` lets go |
| head, chest, a shoulder | `"wears": hat`, `"wears": (hat, (0, 0, .2))` | has it on, as it sat there or with its middle there; `None` lets it stay where it then is |
| a trunk, a third arm, a tail | `"at"`, `"by"`, `"holds"`, `"bends"`, and `"turn"`, `"nod"`, `"tilt"` | by the limb's own name, `"big arm"`. A trunk has no palm; a machine's hand with several fingers has all that a hand has. `"bends"` is the side to which it bows, `"left"`, `{"back": 1, "up": .7}` |
| a part that hangs or stands alone | the card's own words, `"ears back": .8`, `"curl": 1` | 0 at rest, 1 all of it, and more or less than none where that has a sense |
| the whole | `"feels": "worried"`, `"hides": .7` | comes to feel so from that moment, lids, breath, brows and mouth one after the other; and how much of it it keeps to itself |
| the whole | `"startled": 1`, `"greets": 1`, `"swallows": 1`, `"trembles": .6` | gives a start; the face of one who sees somebody; swallows; a lip and a breath that aren't steady, until 0 |
| tears | `(3.0, 4.2): {"tears": .2}`, then `(4.2, 7.0): {"tears": 1}`, `"tearsLeft": 1` | how far they are: at `.2` the eyes are full, at `1` one has run from each down to the jaw and left its way wet, at `2` a second. Between those one stands on the cheek for as long as you leave it there. Give it the seconds it takes, two or three a tear; a lamp from the side shows it. `"feels": "crying"` sheds none by itself: say both |
| the breath | `"breath": 1`, `"breath": "sigh"`, `"breath": "quick"` | how full the chest is, held until it is told less; once; from then on |

A walk goes by its mood. How long it takes until it stands there, for a grown figure of 1.6 m and an elephant calf of .9 m:

| | `usual` | `happy` | `hurried` | `run` | `tired` | `sneaky` |
|---|---|---|---|---|---|---|
| 1 m | 2.0 s, 2.6 s | 1.9, 1.3 | 1.5, 1.0 | 1.1, .7 | 3.7, 4.5 | 4.4, 5.3 |
| 2.5 m | 3.1 s, 4.5 s | 3.3, 2.0 | 2.2, 1.6 | 1.8, 1.2 | 6.9, 8.7 | 6.3, 10.0 |

`walk.there` says it for yours. `run_time=` on a walk hurries or slows all of it, `mood={"sneaky": .4}` mixes it with the usual one, and a list goes from one to the next on the way.

### An animal

It has the same words. What it hasn't, its card says, and a pose that asks for it is answered with what there is.

```python
calf = P.Figure("elephant").shift((0, 2.6, 0))           # it looks to -y, and to what stands at the origin
hub = (0, 0, .8)
near = P.Walk(calf, to=(0, 1.1), mood={"sneaky": .3})
sniff, starts = near.there + .1, near.there + .9
scene.play(near, P.Act(calf, {
    0: {"gaze": hub, "ears out": .5, "hips": {"shift": (0, 0, -.06)}},          # low, and all ears
    sniff - .6: {"trunk": {"at": "mouth", "by": (0, -.3, -.05)}},               # the trunk goes before it
    sniff: {"trunk": {"at": hub, "by": (0, .1, 0)}, "eyes": {"narrow": .4}, "breath": 1},
    starts: {"startled": 1.2, "trunk": {"at": "brow", "by": (0, -.17, .1)}, "curl": 1, "ears back": .8, "ears out": 0, "eyes": {"wide": .9}},
    starts + .8: {"hips": {"shift": (0, -.12, -.1)}, "tail up": .8}}))
```

- **What tells its mood from afar is not its mouth:** ears, tail, how high the body stands and where the weight is, then the head's angle. `"ears back"` with the body low is fear, `"ears out"` with the head up is interest or a threat, a tail up with a bounce of the hips is joy.
- **The trunk is a hand and covers the face.** It goes where `"at"` says by its tip; `"curl": 1` rolls the tip up and in, `-1` down and under. Blowing is `"breath": 1` with the chest up, then `0` with the trunk at the thing. Send it round what stands in its way by one more pose. With `"holds"` its tip goes round the thing by itself, to the side where it gets furthest round, so say no curl for that; what it holds leans as the head nods.
- **On four legs it walks backward too,** `P.Walk(calf, by=-.8)`; for a frightened step back keep the mood `usual` and shorten its time by `run_time=1.2`: `hurried` makes one leap of it.
- **What a figure holds has a size that stays.** A wheel that turns by a value, in a group that is held, is refused: have it hold the stick, and place the wheel by `stick.live.get_center()`; what turns with the stick and has one size is attached to it, `flag.attach_to(stick)`.

### Two who react to each other

```python
look  = 1.0                     # Mia sees the last biscuit
reach = look + .7               # and goes for it: her hand is there
sees  = reach - .25             # Lena: something moves, while the hand is on its way
who   = sees + .4               # and whose hand is that
meet  = who + .35               # Mia feels it: their eyes meet
gives = meet + 1.2              # Lena holds it out
takes = gives + .5              # Mia's fingers are on it
goes  = takes + .8              # Lena's hand is back; it set out when Mia had it
to_lena, to_mia = ({"at": who_["head"], "by": (0, -.5, 0), "head": .7} for who_ in (lena, mia))
pinch = {"at": biscuit, "with": "pinch", "palm": "down", "fingers": {"in": 1, "forward": .4}, "holds": biscuit}

scene.play(
    P.Act(mia, {look: {"gaze": biscuit}, reach: {"right hand": {"at": plate, "by": (.07, 0, .04), "palm": "down", "fingers": "forward"}},
                meet: {"gaze": to_lena, "blink": False, "brows": "up"}, meet + .5: {"right hand": {"at": "right side"}},
                takes: {"gaze": biscuit, "right hand": pinch | {"by": (.035, 0, 0)}}, takes + .9: {"right hand": {"at": (.25, -.3, 1)}, "gaze": to_lena, "mouth": {"smile": .8}}}),
    P.Act(lena, {sees: {"gaze": {"at": plate, "head": "still"}}, who: {"gaze": to_mia}, meet + .6: {"left hand": pinch | {"by": (-.035, 0, 0)}},
                 gives: {"left hand": {"at": (.1, -.42, .95)}, "gaze": to_mia}, goes: {"left hand": {"at": "left side"}}}))
```

- **Name the moments, each by what it answers.** Every time is a number that hangs on the one before it, and both acts use the same names. Then "she answers a quarter of a second later" is one number changed, and all that follows moves along.
- **How long an answer takes:** eyes go to something that moves after .3 to .4 seconds, the head after them; a look is felt and returned after .35; what needs a decision, to give, to own up, takes .5 to 1; a face falls or lights up .3 to .4 after what is understood. At once looks rehearsed, and with all at the same distance nobody seems to think. A person answers what *begins*, not what is done: a hand that is there at `reach` set out about .6 before.
- **The body thinks too.** Faces alone over a still trunk look like dolls. Give each change of mind a chest or hips: who wants something leans to it, `"chest": {"nod": -.12}`; who is given something opens up. A few hundredths of a radian are seen.
- **A start is a word:** `noise: {"startled": 1}` at the moment of a bang, a call, a hand on a shoulder. The lids are down a tenth of a second later, the shoulders come up and the head goes down, then the knees give and the hands jerk open, and all of it passes within a second. The eyes don't know yet where to look, so the gaze comes after it: `noise + .35: {"gaze": door, "eyes": {"wide": .5}}`. .3 is somebody who only stops short, and enough where the picture is a face, out of which 1 bows it; 1.5 is a fright. Two who hear the same start unlike, and one of them finds it first: .8 and a look after .35, 1.1 and a look after .6.
- **Who sees somebody shows it:** the first time in a scene that its eyes come to another figure, `{"gaze": boy}`, the brows go up for a third of a second, lids and chin with them, and something warm stays about eyes and mouth for a second or two, unless its face is grim, afraid or startled then. It does so by itself only for a gaze at a figure or a part of one, not for one at a point: there the pose says `"greets": 1` beside its gaze. `"greets": 0` in the pose of the look is somebody who shows nothing, and 1.5 one who is delighted.
- **Leave a second after the last beat,** with something in it: a breath, a look back, a bite. A film that ends as the hand arrives feels cut off.
- **One leads.** Let one do something and the other only watch, then change; two who both move at every moment have no thoughts to read. That somebody is watched without knowing it, or looks away first, says more than both faces together.
- **From hand to hand:** the one who gives holds it out and stays; the other's pose says `"at"` and `"holds"`, and from that moment it goes with that hand. The first says nothing of letting go: for a sixth of a second both have it, then its fingers open and it goes away by its next pose. Put this .7 after the other has it: said closer to that it waits as long as it can and then has to hurry.
- **Side by side, two who truly look at each other are two profiles.** As on a stage, turn each a little to us (`rotate`) and have each look a little past the other on our side: one still reads it as eye to eye. `{"gaze": girl.eye_to_eye(boy, view)}` says it for where the two stand and the camera is at that line, and `boy.eye_to_eye(girl, view)` for him; it is a gaze like any other, `{"at": boy["head"], "by": (.03, -.44, 0), "head": .7}`, to print and to change. The camera stays on one side of the line between them.

### A figure that speaks, and one that listens

```python
line = self.narrate("news", "It's from my brother. He's coming home!", **VOICE)
self.play(P.Sequential(P.Wait(.6), line), P.Says(girl, line, ahead=.5), P.Hears(boy, line),
          P.Act(girl, {0: {"gaze": letter}, line.cue("brother"): {"gaze": boy}, line.cue("home"): {"mouth": {"smile": .7}}}),
          P.Act(boy, {0: {"gaze": girl}, line.cue("coming") + .35: {"eyes": {"wide": .6}, "brows": {"up": .5}}}))
```

- **`P.Says(girl, line)`** gives a voice to a figure: lips by the line's sounds, at the times of its letters, the jaw as far down as the voice is loud, and lips that meet on every m, b and p. Its phrases are in the body: a breath before each, head and brows on the word that the voice leans on, a blink as it ends, and a hand that is held up in the air at a mere point comes down a little with each word that counts (one that is on a thing, or holds one, stays). `push=1.3` for one that speaks out, `.7` for one that mumbles; `beats=0` leaves the body to your poses. `ahead=.5` begins half a second before the voice, for the first breath, where the voice waits so long. A face comes to rest within .6 of the last word, and the next line, of either, may begin before that.
- **Your poses go under it.** A smile stays in what is said; a mouth that a pose holds open gives way while she speaks. So don't pose single sounds. (To see one there are the mouth's shapes "ah", "eh", "uh", "ee", "aw", "oo", "er", "mm", "ff", "th", "ss", "sh", "ll", "kk".)
- **`P.Hears(boy, line)`** is only attention: he holds stiller while the voice speaks, and blinks when a phrase is over. What he understands is yours, and it is the harder half. Ask at which word he gets it, and answer that word .3 to .6 seconds later, eyes first, before the line is over: `line.cue("coming") + .35`. Who waits for the end to react hasn't listened. A listener is only read if his face is seen: turn him 15° to the other, not 25, let him look at a point on our side of what he looks at, and with `"head": .3`, or hair and profile hide it all. Puzzled is a head on its side (`"tilt": .4`), eyes narrow and a mouth drawn down; it doesn't read from brows alone. While eyes are wide it doesn't blink by itself.
- **Who shows something stays off it.** Point with the fingertip at its near edge, `"with": "fingers", "by": (-.05, -.01, .01)`, the arm coming from their own side; take a thing by its end and lead it there (`"at"` may be a point made of trackers, the end of a line that unrolls); and go round it with a pose on the way, never through it. Leave air on both sides between figures and drawing.
- **Cut on words:** `cut(line.cue("home"), **BOTH)`, with [`cut` as above](#a-solid-figure-that-acts). `examples/caught_star` is five lines in seven shots: both, over a shoulder, a face, the hands, two faces, both. Show what is done where it is done: the hands that open need a shot of their own, .1 s before they begin, and the face that sees it another .3 s of nothing first.
- **Hang every pose on a word**, not on a second. Then another take of the voice, or another wording, moves the acting with it. After a moment on a word the later ones are on words too.
- **Look at it before the voice is bought:** `--rehearse` speaks silently at estimated times. `girl.act(poses, says=line).strip(0, 2, 1/24, of="mouth", wide=.15, path="lips.png")` draws the lips frame by frame; `says={.5: line}` where the voice begins later.
- **Languages:** English is looked up in a dictionary, numbers and signs as they are read, `1995`, `3.14`, `90°`. Korean and Japanese kana are said as they are spelled, and so are other languages in Latin letters. The narration's `language="es"` says which it is, or `english=False` here; without either it is guessed from the small words. A Chinese character opens and shuts the mouth once.
- A figure of your own needs nothing new if its card has a jaw and lips. Where a sound looks wrong on it, give the shape in its card, `[shapes.mouth]`: `ee = { "key:lip_i" = 1.0 }`.

### A figure of your own

Any model with bones in a binary glTF (`.glb`) or a VRM becomes a figure: a person, an animal, a machine, a plant.

```sh
python3 -m palladion.figures fox.glb ~/.local/share/palladion/figures/fox --height .55     # metres; --turn 180 if it comes out facing away
```

This writes the figure's folder and in it `fox.card.toml`, the card: which bones stand for the words of a pose. For a VRM it is filled in, and for any other file it lists the bones, each with its place in metres. The figure faces -y, x is to its left and z up. Colours come from the file's pictures and materials; colours of its points are left out, and it says so. Run it again after a change of the model: a card that is there stays. You write the card once, look, and change it; every scene after that uses the words. This is a whole one, for a fox:

```toml
breath = ["b_Spine01_02 scale.x .02"]            # what a full breath does

[body]                                           # leave out what it hasn't
hips = "b_Hip_01"                                # moves all of it, and its legs bend
chest = "b_Spine02_03"
neck = "b_Neck_04"
head = [["b_Neck_04", 0.35], ["b_Head_05", 0.65]]   # what turns as it looks, and which share each has

[eyes]                                           # with these it has a "gaze"
left = ["b_Head_05", 0.03, -0.36, 0.47]          # the bone they go with, and where they are
right = ["b_Head_05", -0.03, -0.36, 0.47]
reach = [15, 10, 10]                             # degrees they go aside, up and down alone; painted eyes that can't turn: small numbers

[limbs]                                          # what is put somewhere, by names that you give; the bones from where it hangs to its end
"left front paw" = { bones = ["b_LeftUpperArm_09", "b_LeftForeArm_010", "b_LeftHand_011"], stands = true, bends = "back" }
"right front paw" = { bones = ["b_RightUpperArm_06", "b_RightForeArm_07", "b_RightHand_08"], stands = true, bends = "back" }
"left hind paw" = { bones = ["b_LeftLeg01_015", "b_LeftLeg02_016", "b_LeftFoot01_017", "b_LeftFoot02_018"], stands = true }
"right hind paw" = { bones = ["b_RightLeg01_019", "b_RightLeg02_020", "b_RightFoot01_021", "b_RightFoot02_022"], stands = true }

[places]                                         # what a limb or a look can be put on, and what a thing can be added to
nose = ["b_Head_05", 0, -0.46, 0.42]

[own]                                            # words that only this figure has: how far each bone goes where the word is 1
wag = ["b_Tail01_012 turn.z .7", "b_Tail02_013 turn.z .4", "b_Tail03_014 turn.z .3"]
"tail up" = ["b_Tail01_012 turn.x .6", "b_Tail02_013 turn.x .5"]
```

```python
fox = P.Figure("fox")
print(fox.words())
fox.sheet({"stands": {}, "crouches": {"hips": {"shift": (0, 0, -.1)}},
           "sits": {"hips": {"nod": .55, "shift": (0, 0, -.13)}, "gaze": (-.6, -1, .6)},
           "bows": {"hips": {"nod": -.35}, "tail up": 1},
           "gives a paw": {"left front paw": {"at": (.05, -.32, .16)}, "wag": .8}}, of="body", aside=1.0, path="fox.png")
```

- **`python3 -m palladion.figures.audition fox`** tells you what still stands against it: what the card lacks, a pose that is refused, words of the face that move nothing, lids that don't shut, cloth that is drawn out like gum at a lifted knee. Beside that it writes pages to look at, its face in each word, its body in poses that go far, from before and behind, its hands. A minute or two; do it before the first film.
- **`sheet`** draws poses side by side without a scene: write a few that use every line of the card, and look. `of="body"`, `"head"` or another part of `[body]`, or a limb's or place's name; `aside` is how far round to its left one stands, in radians, `wide` how many metres the picture shows.
- **`[body]`:** three joints that turn, nod and tilt, and a head, whatever they are on this body: a lamp's foot, its two arms and its shade are `hips`, `chest`, `neck` and `head`. Then `gaze`, breath and unrest work for it as for a person. Each is a bone, or several with the share that each has of the turn, `chest = [["spine", .4], ["chest", .6]]`; the hips are one.
- **`[eyes]`:** with one bone for both, the head's, the eyes are painted and look by the head. Eyeballs with a bone each turn by themselves: `left = ["eye.L", .1, -.48, .76]`, `right = ["eye.R", -.1, -.48, .76]`, and `reach` says how far, aside, up and down. A mesh of its own over the iris, named in `clear`, is its wet front: lamps mirror themselves there and nowhere else. `glint` is the painted spot of light, and `glint_out` how far from the middle of the gaze it may go, the sine of that angle (.235 without it, .55 at the edge of a large drawn iris).
- **`[limbs]`:** the end goes where a pose puts it, `{"left front paw": {"at": ball}}`, with `"by"`, `"holds"` and, if the last bone is its end, `"turn"`, `"nod"` and `"tilt"`, all as for a hand; the joints between bend by themselves, two of them or ten. `stands = true` keeps it where it stands while the body moves. A limb whose end is not a bone, a trunk, a tail or a rod, says where that is at rest: `to = [0, .61, .2]`. One whose tip should curl ends some bones before the tip, and the tip is a word of `[own]`: `trunk = { bones = ["trunk1", ..., "trunk7"] }` and `curl = ["trunk8 turn.x -1.1", "trunk9 turn.x -1.2"]`. What closes on a thing beyond its last bone are its `fingers`, and then it takes things as a hand does: of a trunk `fingers = { tip = ["trunk8", "trunk9"] }`, one that goes round to any side, of a machine's hand `fingers = { thumb = [...], index = [...], middle = [...] }`, each from its root out; a claw has thumb and index alone. What it holds turns with its end, `{"trunk": {"at": apple, "holds": apple}}`; and `"nod"` turns the end from the way it comes there; with `level = true` it stays upright however the limb goes, as a crane's hook does. `bends` is the way its joint goes out, `"forward"`, `"back"`, `"up"`, `"out"` or `[left, forward, up]`; without it it bends on as it is bent. The joints come round with the limb as it swings; a pose says another way by `"bends"`. A long one, of five segments and more, curls up as its end comes near to where it hangs: a trunk brings an apple to the mouth under it. Where the bones of both sides are called alike but for the side, one line does for both: `sides = ["L", "R"]` at the top, and `"* paw" = { bones = ["arm.*", "hand.*"] }` is a left and a right one.
- **A line of `[own]`, `breath` or `[face]`** is `"<bone> <turn, move or scale>.<x, y or z> <how much>"`, turns in radians about the figure's own ways: about x it nods, about y it tilts, about z it turns. Several lines may turn one bone, as a lid on a round eye needs. A `*` stands for the sides here and in `[body]` and `[limbs]`, and a `~` before `turn` has the right side the other way: `"ears out" = ["ear.* ~turn.z -.6"]`. `"key:<name> 1"` is a shape key of the model. An open beak, a wing that beats, an ear that turns are such words. **With several amounts** a line says how far it is after each equal part of the way, `"hips move.z 0 -.05 -.3 -.6"`: so one gets up and lies down by steps. In place of a bone it may name the end of one of its `[limbs]`, `"left front paw move.y 0 -.1 -.3"`, also `turn` and `bends` (the way that its joint goes out), and a line on a bone of a limb that `stands` says how that is folded: its end is where it is put all the same. `[takes]` says in how many seconds a word gets there where nobody says it, `takes = { lies = 2.4 }`, and `[never]` answers who uses a word that this body hasn't: `never = { sits = "a horse lies down or stands" }`. `[face]` gives those of a [face](#a-solid-figure-that-acts), `eyeBlink`, `eyeWide`, `eyeSquint`, `jawOpen`, `mouthSmile`, their lines, for one side alone `eyeBlinkLeft`, and then `"smile"` and `"surprised"` work too.
- **`always`**, at the top as `breath` is, are lines that hold when nothing is said, for a model that is built with its wings open and stands with them shut: `always = ["wing.* ~turn.y 1.3"]`, and `"wings open" = ["wing.* ~turn.y -1.3"]`.
- **`[expressions]`** say what `"happy"` or `"afraid"` is on this body, where a face alone doesn't show it: `happy = { eyes = { wide = .35 }, mouth = "grin", "ears out" = .55, "tail up" = .6 }`. They speak of eyes, brows and mouth and of its own words, all of them numbers; what one expression has raised goes down with the next. `[shapes.eyes]` gives the eyes' shapes their lines here: `smile = { eyeSquint = .45 }`.
- **`[hangs]`** is what swings by itself: `ears = { bones = ["ear 1", "ear 2"], gives = [.3, .5], swings = [2.4, .25] }`, how much each gives way to the ground (an ear or a stiff lock little; a braid, a rope or a lead `[.7, .85, .9]`, or it stands off from a head that bows), how often a second it swings and how soon it is still (1: at once). It gives way as the figure stands, too: `falls = 0` keeps it at rest as it was modelled. `to` is where the last one ends.
- **`[goes]`** is how it gets along where that isn't on pairs of legs, and `P.Walk(car, to=gate, through=[(1, -2)])` takes it there; what turns, bends or beats on it follows from the way itself, so no wheel slips.
  - `rolls = ["wheel left", "wheel right"]`: wheels, each as large as its middle stands above the ground (or `{ "wheel left" = .3 }`), and `steers = ["fork"]` what turns them into a bend.
  - `follows = ["car 1", "car 2", "car 3"]`: a chain from the front backward that lies along the way it has come, a train, a snake, a dragon's tail; `weaves = [.1, .7]` has its way wind by the first, in metres, once in the second.
  - `hops = { each = .3, high = .1, with = "crouches" }`: leaps so long and so high; `with` is a word of `[own]` that folds it, which it does before each leap and as it lands. It is in the air as long as its height takes.
  - `flies = true`: the places that it goes to have a height, and it leans into its bends. With `with = "in flight"` beside it, it holds that word while it moves. `lands = false` beside it says that it is on the wing for good: it neither lands, walks nor sits. `strokes = { span = .72, weight = .3 }` beside its `beats` (or `true`: measured) has it use its wings as a bird does, below; without it they beat evenly. One on legs that flies as well says how, `flies = { opens = "wings open", with = "in flight", beats = { flaps = .4 }, pace = 4 }`: two words of `[own]`, for its wings from before it leaves the ground until after it has landed and for its body in the air, and what beats meanwhile. It then flies where a place is higher or lower than it stands, or by `P.Walk(..., flies=True)`, and walks otherwise.
  - `beats = { flaps = .4 }`: a word of `[own]` goes to and fro once in so many seconds, or `{ metres = .2 }` by the way; `waves = { swims = { bones = ["t1", "t2", "t3"], turn = "z", much = .4, each = .8 } }` runs along a chain. `{ seconds = .4, after = .25, much = .5 }` is half as much of it and a quarter of a beat ahead. These two are for those on pairs of legs too, a dragon that walks.
  - `pace = 1.5`: metres a second. One leg hops, and three or five step one after the other, with nothing of this said. `mood=` is "slow", "hurried", "happy", "tired", "sneaky", "heavy", and `pace=1.3, high=2, each=.8` how many times as fast, as high, as far.
- A bone that no word moves is told by its own name: `{"b_Head_05": {"turn": (0, .2, 0)}}`.

### A figure that you build

A machine, a creature or a puppet needs no model. `P.Figure.made` takes bones and what goes with them, and it then acts, walks, looks, holds and hangs by the same words as any other:

```python
RED = dict(color="#c23a1e", roughness=.35)
hose = P.Curve3D([(.04, .02, .56), (.05, -.1, .47), (.05, -.3, .62), (.05, -.45, .92)], thickness=.016, color="#1c1d20")
crane = P.Figure.made("crane",
    bones={"base": (0, 0, 0), "tower": ("base", (0, 0, .12)), "boom": ("tower", (0, 0, .5)), "stick": ("boom", (0, -.45, .95)), "hook": ("stick", (0, -.95, .6)),
           "hose 1": ("boom", (.04, .02, .56)), "hose 2": ("hose 1", (.05, -.1, .47)), "hose 3": ("hose 2", (.05, -.3, .62))},
    parts={"base": P.Box(.6, .6, .12, color=P.GREY_D).shift((0, 0, .06)), "tower": P.Cylinder(.12, .4, **RED).shift((0, 0, .32)),
           "boom": P.Line3D((0, 0, .5), (0, -.45, .95), .06, **RED), "stick": P.Line3D((0, -.45, .95), (0, -.95, .6), .04, **RED), "hook": P.Sphere((0, -.95, .6), .05, color=P.GREY)},
    skins=P.Skin(hose, along=("hose 1", "hose 2", "hose 3"), to=(.05, -.45, .92)),
    limbs={"hook": {"bones": ("boom", "stick", "hook")}}, own={"swing": ["tower turn.z 1"]})
crane.sheet({"stands": {}, "reaches": {"swing": .6, "hook": {"at": (.6, -.7, .3)}}}, of="hook", aside=.9, wide=2.4, path="crane.png")   # half a second
self.play(P.Act(crane, {(.2, 1): {"swing": .6, "hook": {"at": crate}}}))
```

- **All is written where it is at rest,** in metres, the figure facing -y, its left x, z up. **`bones`**: where each begins, and before that what it hangs from. A third entry gives a bone axes of its own, three columns, for a hinge that lies aslant.
- **`parts`**: what goes with each bone, whole: any solid, model, light, words, picture or group, or a list of them. They stay yours: `wheel.animate.set_color(P.RED)`, a glow, a lamp that lights what the figure turns to.
- **`skins`**: what bends. `P.Skin(solid, along=(...), to=...)` takes any solid, a `Curve3D`, a `Cylinder`, a `ParametricSurface`, a `Mesh`, and has each of its points go with the bones that it lies along; `blend` is how far a joint reaches, 1 a tail, .3 an elbow. Give several chains for one skin over a whole body, `along=[("spine", "neck", "head"), ("left hip", "left knee"), ...]`, or `weights=` of your own, points by bones. `shapes={"puff": lambda p: ...}` is a shape key: from all its points, n x 3, to where they are when it is 1; the line `own={"puffs": ["key:puff 1"]}` makes it a word, and `face={"mouthSmile": ["key:grin 1"], ...}` a face.
- **The rest are a card's tables** by their names, as above: `body`, `eyes`, `limbs`, `places`, `own`, `hangs`, `breath`, `stands`, `face`, `shapes`, `expressions`. A figure may leave out all of them. With `body={"hips": ..., "chest": ..., "head": ...}` and `eyes` it looks and breathes, with limbs that `"stands": True` it has legs, one or six, and `P.Walk` walks it; with `goes` it has wheels or wings.
- **What is fast at both ends**, a hose, a cable, a spring, is a limb whose end always is at a place of the figure: `limbs={"hose": {"bones": ("hose 1", "hose 2", "hose 3"), "to": (.05, -.45, .92)}}, places={"elbow": ("stick", .05, -.45, .92)}, stands={"hose": {"at": "elbow"}}`. In `hangs` it would swing by its one end.

### Drawn for a pose, and from several sides

A coat painted on somebody who stands stays that coat however it is tilted. Where a body gets another shape, sitting, lying, seen from the front, give it another drawing, and say where the figure's joints are in that one: a **stance**. Each drawing is bent from its own stance, and one goes over into the next as the figure moves.

```python
hedda.drawn("sit", {"hips": (-.4, .45), "chest": (-.3, 1.5), "neck": (-.25, 2.05), "right knee": (.6, .5), "right foot": (.7, .1)})
hedda.add(P.Drawings({"stand": coat, "sit": coat_seated}), on="neck chest hips lap hem", name="coat")
scene.play(P.Act(hedda, {.2: {"chest": .2}, .75: "sit", 1.1: hedda.pose("sit", {"head": .3})}))
```

- **`drawn(name, places)`** has a place for each joint and mark these drawings show, in the figure's coordinates and in one size with its first ones. `"knee"` is both knees, and what you leave out goes with the rest. Say it before the part is added. A mark that hangs from both legs, a hem, is better put on the hips and the knees, `on={"hips": .6, "right knee": .2, "left knee": .2}`, or it follows whichever knee goes up. A drawing with that name belongs to the stance, one with any other to how the figure was drawn at first. A part that looks the same in both, a head, a boot under the coat, needs one drawing.
- **`"sit"` is now a pose**, and `hedda.pose("sit", {...})` that pose with something changed. In it you see the drawing as you made it. Feet that stand elsewhere there step over one after the other. Draw a neck on behind the head that lies over it: what is hidden there goes with the head and stays hidden. Who lies on the ground can't gather itself downward before it rises: give that act `push=.1`.
- **Which drawing is seen follows from how the figure stands.** The change comes while it moves, takes a quarter of a second at the most, and never goes to and fro. `{"coat": "sit"}` in a pose says it for a part, `{"drawing": "sit"}` for all, `{"coat": None}` leaves it to the figure again; what is said of the part goes before what is said of all. `good=.3` in `drawn` is a drawing that is good for less of the way, of somebody pressed on a chair.
- **`made_for={"right elbow": 1.8}`** in place of the places: a sleeve drawn for an arm that is bent so far. Where its paths have the same points as the first one's, it is mixed in as the arm bends, and nothing is exchanged.
- **Mark what one knows again in both**, buttons, a pocket, the eyes, the brim of a hat: `hedda.mark({"button": (.3, 1.6)}, on="chest")`, its place in `drawn` too, and `"button"` in the `on=` of a part that goes by places. These stay one thing through the change; without a mark a button may be seen twice for some frames.
- **`turn=` is a drawing from another side**: `boy.drawn("front", {"hips": (0, 1.9), "left hand": (.7, 1.2), ...}, turn=0)`, 0 at us and 1.57 to positive x as with a head, all sides said before the first part. The other half of the round is the mirror picture of these, so a front, a three-quarter and a side view are all he needs to turn from one side to the other. What is another thing over there, a satchel, a patch over one eye, a dark sleeve on one arm, say with `add(..., alike=False)`, and it is left out of that half, or draw that side too, `turn=-1.57`. A pose then has `{"turn": .8}`, in the middle of a walk too. He walks and acts as he does from the side and is seen from there: the leg that comes towards us gets shorter, the nearer arm is painted over the coat, a lamp stays where it is, and a hand is the mirror picture of its drawing from the other side, with what is drawn in it and every mark on it. **A place is where it is in the picture,** whichever way he looks and wherever he has gone by then: `{"right hand": {"at": (x, y)}}`, a foot's `at` and `{"hips": {"at": (x, y)}}` are told as anybody would point at them, and a hand that lies on a crate stays there while he turns round. So is a way of the fingers by numbers, `"fingers": (1, .5)`. What is said of his body is his own and turns with him: `"forward"`, a bent back, a `"shift"` of the hips, plus the way he was first drawn to look.
- **A body turns one part after another**: `"chest turn"`, `"hips turn"`, `"right foot turn"` and `"left foot turn"` go on top of `"turn"`, so `P.Act(boy, {(.2, .7): {"chest turn": .9}, (.5, 1): {"turn": .9, "chest turn": 0}})` has his chest go first and the rest come after it. Said in one line, over one time, the two only cancel. Each part shows its own drawing for how far it is turned.
- **Which to have drawn**: how it stands, the end of the move, and for a large one, a fall, a lying down, one or two between them where it is furthest from both. `print(hedda.farthest({.2: HANGS, .75: "sit"}))` says at which moments that is and where the joints are then. Of a body that turns: the side, three quarters and the front, 45 degrees apart, with buttons, pockets and lapels as shapes of their own in each, and they go over whole. The build says when two drawings are too far apart to go over into one another, with the line for the one that is missing.
- **Have an image model draw them alike** by giving it the first picture beside each request: the same person, clothes, brush and light, in one size, now seated, or seen from the front. Ask for a sheet as [above](#your-own-drawings-traced-or-painted), the coat without legs and hands, whole where the other parts lie over it. Then scale each to the first by a length that is the same in both, from neck to hips. Two that differ in their light or in where a lapel sits show it at the change: ask again, it costs less than a mark.

## People, creatures and things by what they are

### Ready ones by name

```sh
tools/env python3 -m palladion.library             # all there are, and one picture of them; "old man" or plant lists those alone
tools/env python3 -m palladion.library rain        # her page: from all round, near and acting
```

Choose by the pictures it prints, then use the line beside one: `P.Figure("rain")` for [one that acts](#a-solid-figure-that-acts), `P.Model("fern")` for one that stands. Files come at first use and need no network after that. A name means the same files for good; a better Rain is `rain-2`. Your own file or figure's folder of that name comes first.

For the end titles, `P.library.credits()` gives the credits due for what the script has used so far; in a scene of their own, name them, `P.library.credits("nurse", "fern")`.

### New ones by words

Need a kettle, a heron, a nurse of your own? Say what it is and how large. A grey stand-in of that size is there at once, to place, light, film and have act:

```python
import palladion as P

scene = P.Scene(camera=P.Camera(look_at=(0, 0, .8), distance=5))
kettle = scene.thing("kettle", "an old cream enamel kettle, chipped at the spout", size=(.26, .18, .22), front="spout", made_of="enamel")
pot = P.Model(kettle).shift((0, 0, .78))
scene.add(P.Box(1.2, .7, .06, color="#7a5a3c").shift((0, 0, .75)), pot)
scene.play(pot.animate.rotate(.5, axis=P.RIGHT))
P.run(scene)
```

- **Which way for what.** Take [ready ones by name](#ready-ones-by-name). Write what is turned, sawn or bolted as solids in a function: exact, light, yours to take apart. Ask for what is grown, worn or sculpted by words. A file is `P.Model("jug.glb")`, or `mesh="jug.glb"` in a `thing` to mend, size and share it. For free furniture, tools and stones choose a **glTF** download at polyhaven.com and use the page's name: `scene.thing("chair", library="polyhaven/ArmChair_01", height=1.06)`. A glass pane is drawn by opacity, without refraction.
- `scene.thing(...)` goes where a file goes: `P.Model(kettle)`, as often as you like. `scene.person("nurse", "a night nurse of fifty with tired, kind eyes, grey bun, blue scrubs", height=1.68)` and `scene.creature("heron", "a grey heron", body="bird", height=.95)` act: `P.Figure(nurse)` ([a solid figure that acts](#a-solid-figure-that-acts)), a creature by its head, its body and its own words, with no face that speaks. `body=` is its build, which the stand-in shows: `"bird"` has a long neck and long legs, `"songbird"`, an owl or a bat too, short ones; `"four-legged"`, `"upright"`, `"fish"`, `"snake"`. Describe who it is and what it wears; pose, place and light are the scene's. **One on four legs lies down, sits and eats** by words that are planned by its own bones and skin: `{1: {"lies": 1}, 6: {"lies": 0}}` folds its legs at their joints and gets up the way it lay down, `{"sits": 1}` sits on its haunches with its forelegs standing, and `{"eats": 1}` has its mouth on the ground before its feet, at the place `"food"` of its card, `f.plain.card.places["food"]`; `{"head": {"at": bowl, "with": "mouth"}}` does the same for a thing that lies near there. They take a mouse a moment and a horse some seconds. **Say `hooves=True` of one that has them**, a horse, a cow, a deer, a pig: no mesh shows it, and it goes down on its wrists first, folds its forelegs under it and doesn't sit; to `"sits"` it then says so, as does one whose legs go out to its sides, a gecko, which is all but down as it stands. `style=` names a technique, `"Stop-motion puppet film."`, and no material: moss in it grows on everyone.
- **A creature from your own GLB.** `rabbit = scene.creature("rabbit", "a wild rabbit", body="four-legged", height=.24, mesh="rabbit.glb")` takes a mesh without bones, standing up (+y) and facing +z in glTF. For eyes that turn, give it two mesh nodes named `eye.l` and `eye.r` (the animal's left and right), each a ball behind the lids, with the iris painted on its own material. The recipe hangs each on its own bone under the head, even with `wings=2`. In a pose of `P.Figure(rabbit)`, `{"gaze": carrot}` looks at the carrot; `{"look": (1, 0)}` turns the eyes alone to the rabbit's left. Without the pair it looks by turning its head.
- **The coat travels with the mesh.** In the GLB, give the body's vertices these attributes (float32 unless noted). They stay in the finished `figure.glb` for making strands; a coat isn't drawn from them by the recipe.
  - Scalars: `_COAT_WHERE` (share, also a normalized unsigned byte), `_COAT_LENGTH` (in the same units as positions), `_COAT_LEAN` (radians).
  - Triples: `_COAT_COMB` (direction in the normals' axes, also normalized **signed** bytes or shorts, −1 to 1, never unsigned); `_COAT_COLOR` and `_COAT_TIP` (sRGB from 0 to 1, also normalized unsigned bytes).
  - On the mesh, `extras.coat` carries the numbers of `P.Fur`: `many`, `uneven`, `clump`, `tufts`, `bend`, `droop`, `messy`, `varied`, `curls` without units; `radius`, `length`, `curl` in the mesh's units. `whiskers` is a list of objects with the same names. The three lengths scale with the mesh wherever they occur in the coat; the other numbers stay as written. Other vertex attributes whose names begin with `_` follow the surviving points unchanged.
- **A person has a face that acts from near**: lips that shape each sound, a mouth with teeth, eyes that turn and shut, fingers that close; real or drawn (`style="..."`), old, stout, bearded, in glasses, a hat or a hood. Its head is made from a picture of its own, drawn from near after you have picked; the run says where that lies (`looks/taken/`), so look at it while the rest is being made: `--regenerate <id>/near`, then `--renew <id>`, gets another. At rest it is neutral even where its picture smiles, and `"happy"` at 1 is all that such a face can show; in talk .3 to .6 is much. A mask, a visor or a helmet over the face is refused while it costs next to nothing: whoever has no face to speak with is `scene.creature(..., body="upright")`. Hair is one solid form that moves with the head, and the back of a person, which no picture shows, is a guess: keep long loose hair and close shots from behind for somebody modelled by hand.
- **What opens its wings or flies** says `wings=2`, a bird as well as a bat or a dragon: `scene.creature("bat", "a fruit bat with russet fur", body="songbird", wings=2, height=.25)`, `body="four-legged", wings=2` for a dragon. `height` is that of the body, and the width is from tip to tip. It stands with its wings shut, and has them in its words, the stand-in too:

  ```python
  heron = P.Figure(scene.creature("heron", "a grey heron with a long yellow bill", body="bird", wings=2, height=.95))
  post = P.Cylinder(radius=.2, height=1).move_to((1.5, -5, .5))
  scene.add(heron, post)
  scene.play(P.Act(heron, {(.2, .8): {"wings open": 1}, 1.2: {"flaps": 1}, 1.5: {"flaps": -.8}, (1.8, 2.4): {"wings open": 0, "flaps": 0}}))    # shakes them out and shuts them
  scene.play(P.Walk(heron, to=post, through=[(.3, -2, 1.6)]))
  ```

  `P.Walk` flies wherever a place on its way is higher or lower than it stands: it crouches, takes off, beats hard as it climbs and glides as it comes down, rears up and lands, and shuts its wings. `to=post, flies=True` lands on top of a thing; `flies=True` also has it fly from one place to another of the same height. In between it walks. At the last place it lands, unless you say `lands=False`: then it is still on the wing as the shot ends.

  Where you say no height it finds its own: off the ground at once, as high as its wings need to beat clear of it, low over a short hop, a body's height or two higher on a long flight, and a little over a post before it settles on it. A place in `through=` with a height is flown through at that height, `(.3, -2, 1.6)`; one without, `(.3, -2)`, or one too near the ground for its wings, is flown over. Heights are the scene's. Uneven ground is `ground=lambda x, y: ...`: a place without a height is on it, and the flight keeps clear of what rises between. `"flaps"` is 1 with its wings up and below 0 with them down, `"wings bent"` droops their ends, `"wings drawn"` folds them at the wrist, `"wings turned"` tips their front edges down, `"tail spread"` and `"tail up"` are what it brakes with, `"in flight"` lays its body level for a pose of your own. `P.Model` of it stands with its wings wide open. What its picture hides is a guess, a tail above all: look at its page from behind. Without `wings=` a bird has them shut for good, a little finer near.
- **How it beats its wings follows from how you have it fly**, and you needn't say anything: deep and quick where it climbs, sets out or stops, shallow where it is carried, a short glide now and then, and still wings with a beat here and there as it comes down; a small bird shuts them between its beats instead. They spread on the way down and fold on the way up, the body rises and falls with them under a head that stays, and the tail steers. A heron is slow about it and a sparrow quick, by the span and weight on its card, and two of a flock never beat as one. Give it a way that rises and falls, `through=`, and it shows. `P.Walk(..., much=.6)` is smaller strokes and `much=1.3` larger, `much=0` a glide, `pace=1.4` a faster bird on quicker wings. A bird that you had before this beats evenly as it did; renewing it (below) gives it the new way, and buys nothing.
- **One that never lands** can have its feet tucked away: `dove = P.Figure(scene.creature("dove", "a white dove", body="bird", wings=2, lands=False, width=.72, mesh="dove.glb"))`. Or leave out `mesh=` to have it made in flight. It starts with wings spread (`"wings open": 1`; 0 folds them). Put it in the air, `dove.shift((0, 0, 2))`, then `scene.add(dove)` and `scene.play(P.Walk(dove, through=[(0, -2, 2.3)], to=(2, -5, 2)))`. It is on its way as that begins and still is as it ends, so one `P.Walk` goes on in the next. It stands still in the air where nothing moves it: give the birds of a flock one `run_time=`. Give heights with room for a downstroke: it flies the path you give it. It cannot walk, sit or land. For that leave `lands=False` **off the creature** and show the legs apart down to the feet; on `P.Walk` alone it just leaves that flight unfinished.
- **How large.** `size=(width, depth, height)` is the room in metres along x, y, z. `height=1.68` sets the exact height up z; the other sides are a guess until it is there (a thing's half of that), and what you placed by them (`next_to(pot, P.RIGHT)`) moves with them then: look once more. It stands on the ground (`origin="ground"`) or hangs from its `"top"`, or from a place of it by its name, and looks to -y. A thing's `front=` may be missed: turn it in the scene, `pot.rotate(P.PI / 2)`.
- **What is moved by itself is a thing of its own**: a boat and its oars are two, since what is made from words or a picture comes in one piece. `places={"hook": (0, 0, .3)}` is a point of it that something hangs on. A file of yours or a piece from the library may have parts: `parts=("lid",)` names those of its nodes that you move, `pot["lid"].animate...`.
- **How near the camera comes** decides how fine it has to be: `near=.4` for a close-up at 40 centimetres.
- **To make it,** put `{"format":"palladion.project/1","project":"my-film"}` in `palladion.json` beside or above the script. `palladion-materializer run scene.py` prints a page and a line to take each picture; paste one and run again. First four pictures (three at `tier="final"`, one with a `seed`), then the solid all round, near and acting. Count fingers and tails. Look for daylight between the legs all the way to the feet, head and tail clear of the body, no painted shadows. Describe the thing, not what it isn't or what it's as big as: "the size of a pigeon" draws pigeons.
- **While it works,** `palladion-materializer candidates --look looks` shows what you can choose already. To make other things alongside the first, in another terminal after the build: `palladion-materializer materialize --scene scene.py --manifest scene.out/requests.json kettle cup`. For a run of `assets.py` use `assets.py` and `assets.out/requests.json` instead. Even after choosing, `palladion-materializer candidates --export BLOB take.png` shows any take by its printed hash.
- **One who returns.** Add `"assets":"assets.py"` in `palladion.json`. In `assets.py`, `nurse = P.project.person("nurse", ...)`; in each scene `nurse = P.Figure(P.project["nurse"])`. `run scene.py` makes what it shows, `run assets.py` all of them. `P.project.person("nurse-winter", "in a long grey winter coat", based_on=nurse)` keeps her size and face.
- **A finer solid, for money.** `made_by="hi3d"` ($0.90 a mesh, about 8 minutes) is worth it for a person seen near, from the side or from behind: hair, collar and knitting are far better. From the front ours is as good. For a furred animal `made_by="tripo"` ($0.50, about 4 minutes) is worth it where it is seen near or turns round, since ours is good only on the side that its picture shows; the fur of both is carved, and Hi3D may make black tubes of whiskers. Nothing is painted over what they made; a person's tones alone are led to those of your pictures. Whiskers that stand out of the outline are taken out of the picture first. Leave `unlit=True` off for them: it made amber eyes black. A person takes two meshes, one of the head. Set `"made_by":"hi3d"` in `palladion.json` for all people and creatures of a film; `made_by="card"` keeps one on our own card, the free default. You pick the picture before buying; `print(nurse)` says what remains to pay. What stands stays until renewed. Run again what broke off: what was paid for is taken up, never bought twice, and where only you can find it, in the service's console, it says where to look and what to type. Keys: `HI3D_ACCESS_KEY` and `HI3D_SECRET_KEY` or `TRIPO_API_KEY`, from the environment or a folder of secrets.
- **Keep a maker’s signs with the file.** Look for `signs` in a GLB’s `asset.extras`, a figure’s `*.rig.json` or the library entry. These are the sources’ own statements of machine generation, not proof of authorship.
- **On another computer,** or in a fresh clone, the same command fetches what the lock beside the script names (commit it) from the project's store, `remote` in `~/.local/share/palladion/config.json`, and pays for nothing again.
- **Changed your mind?** Other words leave what is there on screen, with a warning, until you renew it (`palladion-materializer materialize --renew kettle --scene scene.py --manifest scene.out/requests.json`; the same with `plan --renew kettle` only says what that would make and cost); another size only scales it.

## One scene by day and by night

A theme names what a picture is made of: colours, line widths, corners, sizes of type, typefaces, the film's own shadow. A shape says the name.

```python
DAY = P.Theme(ink="#2b1d2f", coat="#d8573c", sky=("#8fd0ee", "#fdf3da"), line=3, corner=.12, title=P.Font("fonts/Fraunces.ttf"),
              edge=lambda theme: theme["coat"].darker(.3), background="#fdf3da", color="ink", stroke_width="line", shadow=P.Shadow(color="ink", opacity=.25))
NIGHT = DAY.but(coat="#6a3357", sky=("#0b1030", "#3b2a5e"), background="#0b1030", line=4)

scene = P.Scene(theme=DAY)
hill = P.Rectangle(fill_color=P.LinearGradient("sky"), stroke_width=0)
card = P.RoundedRectangle(corner_radius="corner", fill_color="coat", stroke_color="edge", shadow=True)
name = P.Text("Mira", font="title", font_size=60)            # told no colour, it has the theme's
ring = P.Circle(stroke_width=P.token("line") * 2)            # P.token(...) is the value, for arithmetic

scene.play(scene.animate.set_theme(NIGHT), run_time=4)       # dusk falls over everything that names a token
scene.set_theme(coat="#ffffff")                              # and from this line on another coat
```

- `python3 scene.py --theme NIGHT` draws the whole scene in the other theme, into `scene.NIGHT.out/`.
- A drawing that came with plain colours follows the theme by `boy.recolor({"#e46b40": "coat", "#37210a": "ink"}, near=.3)`; `near=` takes the shades of each colour along.
- A theme that stays costs a frame nothing. In one that changes, two values go into each other when they are alike: a colour and a colour, two gradients of as many colours. A typeface, a size of type and the theme's `fill_opacity` are set once, and a theme with others is refused as a goal.
- What was played on a shape before goes along too: an accent, a fill set to another token, a `Transform`. Only the outline a `Transform` leaves can't: a card whose corners a token says comes in by `ReplacementTransform`. What can't go along is refused by its name.
- A layer with [time of its own](#on-twos-round-and-round-slower) goes over into the other theme with the film, on twos with each of its drawings, where it is late or slower all through (`delay=`, `speed=`). One that goes round or changes its speed can't, and is refused by its name: give what is in it plain colours, `DAY["coat"]`, which stay.
- `theme["coat"]` is the plain colour of a theme; `DAY.but(...)` works what is a function out again.

## A look of your own

Where gradients and blends stop, write the pixel yourself: about twenty lines of [Slang](https://shader-slang.org) in a file beside the script. [`examples/print`](../examples/print/scene.py) turns a landscape into a two-ink print this way.

```slang
import palladion.shader;

struct Vignette : IFrameEffect {
    struct Params {
        [Range(0, 1)] float amount;
        [Color] float3 ink;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float edge = smoothstep(3.0, 9.0, length(at.position));
        const float grain = random(seed, 0, int3(int2(floor(at.position / 0.02)), 0)) - 0.5;
        return float4(lerp(colour.rgb, p.ink, p.amount * edge) * (1.0 + 0.1 * grain * edge), colour.a);
    }
};
```

```python
look = P.ShaderEffect("look.slang", "Vignette", amount=0, ink="#1b1546")
scene.camera.add_effects(look)
scene.play(look.animate.set(amount=.8))
```

- **`IFrameEffect`** changes a pixel from its own colour. **`IFrameFilter`** takes `FrameIn frame` between `FramePoint at` and `uint seed`: `frame.load(int2(dx, dy))` reads neighbours within Python's `reach=`. **`IDataTexel`** makes a texture once (paper, noise, a table): `P.ShaderTexture("look.slang", "Paper", size=(1024, 1024), ...)`, given to a `Tex2D` field of another shader, or to a shape, `fill_color=paper`, whose box it fills (its texels are then a `float4` of linear light, multiplied by its opacity).
- **`Params` is your own list of values**: numbers, vectors, matrices, `Tex2D` and `Sampler`, in any order. Python gives each by its name, whatever that is, and animates it with `.animate.set(...)`; `look.value("amount")` is one as it moves, and `values={"reach": 2}` gives one that is named as a word of ours. `[Color]` marks a colour, `[Range(low, high)]` holds a value between two numbers. A `Tex2D` takes a picture's file, too, whose numbers arrive as they are stored, or, as `[Color] Tex2D photo`, as colours like any other, and a `Field2<float> land` a [`P.Field`](#what-there-is), read as `p.land.at(place)` in the field's own units.
- **A table** of up to 1024 rows is an array in `Params`, `float4 rows[240]`, given as an array of as many rows; a pixel pays for the rows it reads, not for the table. A longer one is a `Tex2D` given an array of floats, height by width by 1, 2 or 4 (`np.stack([times, heights], -1).reshape(50, 100, 2)`): each number arrives as it is, read by `p.table.Load(int3(column, row, 0)).xy`. float16 stays so, any other number has 32 bits.
- **Measure in the frame's units, not in pixels**: `at.position` runs from the middle, y up, and `at.step` is a pixel's side. Then a preview and a 4K master look alike. A pattern finer than a pixel fades to its mean with `lerp(mean, pattern, resolved(period, at.step))`.
- **Colours are linear light.** What should look like ink or paint multiplies the encoded colour: `linear(encoded(colour.rgb) * paper)`.
- **There is no time.** What moves is a value the scene moves, so a frame that shows the same is drawn once. `random(seed, ...)` holds still from frame to frame; give it a value that moves to make it flicker. Editing a shader keeps its pattern; renaming its struct gives another, and so does a number of your own, `random(seed ^ p.pick, ...)`.
- **Every loop counts to a limit** with a greatest value: `for (int i = 0; i < 64 && more; ++i)`, or `clamp(p.count, 0, 64)`.
- **A shader may run many times over**, each pass reading all of what the pass before wrote: a wide glow, a flood of distances, a pattern that grows. Write `IFramePasses` for the frame or `IDataPasses` for a texture, and say how often: `static int passes(Params p, int2 extent, float step) { return ...; }`. The count may follow a value the scene moves. With `IPassSize` a pass has a size of its own, so a wide blur can go down to a small picture and up again. Nothing changes in Python, and there is no `reach=`. [`examples/growth`](../examples/growth/scene.py) has one of each.
- **A rule that the script has already** needn't be written again in Slang: [give the shader the function](#one-rule-for-the-script-and-the-shader).
- A mistake is told with the file and line, in the Slang or in the script. Each shader is tried on some pixels with what the scene gives it, at the ends of every animation of its values and between them, so a number that is none is found there, before a blur spreads it.

### One rule for the script and the shader

A flow moves the dots, and the shader paints the same flow behind them. The rule stands in the script once, and a field of `Params` is that function:

```slang
struct Streaks : IFrameEffect {
    struct Params { Formula2<float2> way; [Color] float3 ink; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float sum = 0.0;
        float2 x = at.position;
        for (int k = 0; k < 24; ++k) {                                 // along the flow, a little at a time
            const float2 v = p.way.at(x);
            x += 0.03 * v / max(length(v), 0.001);
            sum += noise(seed, float3(12.0 * x, 0.0), 0.0, 1) / 24.0;
        }
        return float4(lerp(colour.rgb, p.ink, smoothstep(0.45, 0.6, sum)), colour.a);
    }
};
```

```python
def way(x, y):
    return -y + push.get_value() * x, x + np.sin(P.time())

field = P.VectorField(lambda p: way(p[0], p[1]))
scene.camera.add_effects(P.ShaderEffect("look.slang", "Streaks", way=way, ink="#64c1db"))
scene.play(push.animate.set_value(.4))
```

- **`Formula1` to `Formula4`** say how many numbers the function takes, `<float>` to `<float4>` how many it gives. A function that gives one number gives it to all of them. With `[Color]` in front of a `float3` or `float4` it gives a colour, as `P.interpolate_color(a, b, v)` or `"#64c1db"`.
- **The function may go by all that moves**: `P.time()`, a tracker's value, where another thing is. The shader's picture then moves with it, and nothing is compiled again as you change what moves.
- Write it as for a `VectorField` or a `ParametricSurface`: arithmetic, `np.sin` and the like, `P.expr.where(x > 0, a, b)` in the place of `if`. It holds for the whole film; to change the rule let it go by a tracker.
- A table or a solved field looked up at the shader's own place isn't a formula: give the shader the numbers (`Tex2D`, `Field2`).
- With `way=None` there is none, and `p.way.given` is false in the shader, which must have asked.

### A paint of your own

A shader can paint a flat shape: hatching, water, a field of numbers in colours. The shape's edge, opacity, clips and blend stay the engine's.

```slang
import palladion.shader;

struct Hatch : IPaint {
    struct Params {
        [Color] float4 ink, paper;
        [Range(0.02, 5)] float gap;
    };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        const float across = (at.position.x + at.position.y) / p.gap;
        const float line = smoothstep(0.5, 0.7, abs(frac(across) - 0.5) * 2.0);
        const float4 c = lerp(p.paper, p.ink, lerp(0.4, line, resolved(p.gap, at.step)));
        return float4(c.rgb * c.a, c.a);
    }
};
```

```python
hatch = P.ShaderPaint("look.slang", "Hatch", ink="#f2c14e", paper="#24405c", gap=.25)
scene.add(P.Circle(fill_color=hatch, fill_opacity=1), P.Star(stroke_color=hatch, stroke_width=20))
scene.play(hatch.animate.set(gap=.5))
```

- It goes where a gradient does: `fill_color=`, `stroke_color=`, `color=`. Shapes may share one, and what moves in it moves on all of them; `hatch.copy()` goes its own way. Lamps shine on it, `shape.set_light(lamp)`, as on any other paint.
- **`at.position` is in the shape's own units, y up, and `at.box` runs from (0, 0) to (1, 1) over its box**, so the paint moves, turns and grows with the shape. `at.sample(p.photo, p.smooth)` lays a picture upright over the box. For a pattern that stays where the scene is, paint a shape as large as the frame and cut it with `P.Layer(sheet, mask=shape)`.
- **The answer is encoded and premultiplied**, as a design tool has it: `float4(c.rgb * c.a, c.a)`. So a `[Color]` field arrives sRGB-encoded in a paint, where every other shader gets linear light: a function that you share between the two needs `linear()` at the edge.
- It paints the pixels a little outside the shape too, so let it answer there.
- **A hard edge is smooth without your doing.** Write `x < edge ? a : b` or `step()`: a pixel is asked at four of its places, and at sixteen where an edge goes by, and shows their mean. So `at.step` is the side of the part of a pixel that one answer is for, which is what `resolved(period, at.step)` wants; a line two pixels wide is `2.0 * at.pixel`. For a paint that softens its edges itself, by `past`, `striped` or `at.pixel`, write `static const uint reads = kAskedOnce;`: it is asked once a pixel, at a quarter of the price.
- Not yet: a shadow, a glow or a blur of a shape so painted (put them on a plain shape of the same outline, below it), on a card in a 3D scene, on letters (`P.Layer(sheet, mask=words)` shows it through them), and along a stroke (`kReadsStroke`). A shape turns from no colour into such a paint while the scene plays; fade in a copy over it.

### A surface of your own

A shader says what a 3D surface is made of, too: marble, brushed metal, a board with glowing lines. The engine lights it, shadows it and blurs it as its own.

```slang
import palladion.shader;

struct Marble : ISurfaceMaterial {
    struct Params {
        [Range(0.05, 5)] float grain;
        [Color] float3 stone, vein;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float bend = sin(3.0 * at.own.y + 2.0 * at.own.z);
        const float line = 0.5 + 0.5 * sin(6.28 * (at.own.x + 0.3 * bend) / p.grain);
        const float seen = resolved(p.grain, max(length(at.ownX), length(at.ownY)));
        return metalRough(lerp(p.stone, p.vein, lerp(0.2, pow(line, 6.0), seen)), 0.0, 0.25);
    }
};
```

```python
marble = P.ShaderMaterial("look.slang", "Marble", grain=.7, stone="#e8e4dc", vein="#39424f")
scene.add(P.Sphere(material=marble), P.Torus(.5, .2, material=marble).shift(2 * P.RIGHT))
scene.play(marble.animate.set(grain=.3))
```

- **It goes on any surface**: a solid, a `Mesh`, a `ParametricSurface`, `robot["head"].material = marble`. Many share one, and move with its values; `marble.copy()` goes its own way.
- **A moving mark:** the numbers you give a material or a volume follow the instant at which it is shaded. For a choice that has to agree with a texture held for the frame, hold just that choice: `tile = P.at_opening(X.floor(X.time() / every))`. Pass `X.time() - every * tile` for its age; the age goes on changing. A fast view that shades only once or twice can miss a streak that moves across a still surface.
- **Return `metalRough(colour, metal, roughness)`**, and where you like `.emitting(light)`, `.withNormal(direction)` and `.occluded(share)`.
- **`at.own` is the place on the thing itself**, so a pattern moves and turns with it. A solid is made in one size and stretched: `own` runs over a ball from -1 to 1 whatever its radius. `at.position` is in the scene, `at.normal` faces the viewer already, so never turn it round (`if (dot(n, e) < 0) n = -n` draws a dark line along outlines, where a round thing's normal leans a little past the viewer), and `...X` and `...Y` are the change to the next pixel.
- **It goes on inside a solid that is cut open** ([`cut_by`](#a-scene-in-3d)): `at.own` is the place there, so marble keeps its veins, and a colour by `at.own.z` is rock in layers. `at.cut` is true on the cut face, `if (at.cut) return metalRough(p.flesh, 0.0, 0.4);`, and `at.uv` is 0 there. With `inside=` the face has that colour: a material that reads `at.base` finds it there, in place of any other the face is plain.
- **`at.noise(often, octaves)`** is an uneven stain, dirt, clouds or marble on the thing itself, 0 to 1: `often` times a unit, five octaves unless you say otherwise. `at.noise(float3(1, 30, 30))` is grain that runs along x, and a last `number` or a place `moved` gives another one: `at.noise(3.0, 5, float3(0), 7)`. What is finer than a pixel fades and isn't worked out, so it neither shimmers in motion nor costs time from afar, which a noise written by hand does.
- **`.withNormal(at.uneven(often, high, octaves))`** makes such a noise the relief: plaster, hammered metal, bark, skin, `high` metres from its lowest to its highest. What is too fine to be seen makes the surface rougher there, as it does in life. For a relief of your own, `at.raised(Amount(height, slope))` takes the height in metres and its change to the next pixel right and below, `float2(dot(d, at.ownX), dot(d, at.ownY))` with `d` its change in `at.own`.
- **`reads = kReadsUv`** gives `at.uv`, and `at.sample(p.picture, p.smooth)` a picture by it. Beyond 0 and 1 a picture goes on in the colour of its edge; for one that repeats, tiles or cloth, give the `Sampler` field `smooth=P.ShaderSampler(wrap="repeat")`, or `"mirror"`. `at.tangentNormal(texel * 2 - 1)` turns a normal map's texel for `withNormal`. What it gives, as `at.uneven` and `at.raised` do, is a `SpreadNormal`, a normal and how much it varies within the pixel, and not a `float3`: for sums of your own write `normalize(at.tangentNormal(n).direction)`.
- **Hard edges and fine patterns come out smooth.** Where your material changes within a pixel, `eval` is asked at up to 16 places of that pixel, and the surface is lit as their mean: `frac(at.uv.x * 8.0) < 0.5 ? gold : paint` has clean edges at any distance, in colour, metal, light and normal alike, and grooves finer than a pixel make it rougher instead of sparkling. This costs time only along the edges. In a video a long shader (octaves of noise of your own, many texture reads, loops) is asked at fewer places, and a very long one once, so soften the edges that matter there yourself; stills ask all. A type that softens all its edges itself may say so, `reads = kReadsUv | kAskedOnce`, and is drawn faster. What lets light through (`.withOpacity`) is asked once so far.
- **Soft edges, veils, brush strokes:** `.withOpacity(share)` says how much of what is behind a place covers, from 0 to 1, for an `ISurfaceMaterial` and an `IPaintedSurface` (`shown(colour).withOpacity(share)`) alike. Laid over one another in any order, near before far, they are mixed right, and a stroke's picture, its colour from the row and its dry end are one material on `P.Copies`. A surface whose material can do so throws no shadow; what faded in with `FadeIn` or an `opacity=` throws a fainter one.
- **An edge that you soften yourself** (under `kAskedOnce`, or of a `.withOpacity`) is a pixel wide: with `d` the distance to it in a unit of your own and `w` how much `d` changes to the next pixel (`length(float2(dot(slope, at.ownX), dot(slope, at.ownY)))` with `slope` its change in `at.own`, 1 long for a distance), write `saturate(0.5 + d / w)`; and let a line thinner than a pixel fade by `resolved`, as the marble does.
- **Numbers of your own on a mesh:** `reads = kReadsColor` gives `at.color`, the mesh's `vertex_colors=`, and `kReadsValue` gives `at.value`, a number for each vertex from `P.Mesh(vertices, faces, values=numbers, material=...)`; both are mixed between the vertices. On a mesh whose points are given over time (`P.Mesh.from_samples`) `at.value` is the first of the numbers that each moment names, as it is at that moment. `at.valueX` and `at.valueY`, `at.colorX` and `at.colorY` are their change to the next pixel, by which a line where the value is a round number stays as wide at any distance.
- **`at.base` is the surface's own `color=`**, so one material goes on many things, each in its colour: `P.Sphere(color=P.RED, material=clay)`, and `ball.animate.set_color(...)` moves it.
- It is all of the surface's look, so no `color_by=`, image or `roughness=` beside it. It cannot move the surface.
- **What it throws on its neighbours is its own**: in a scene whose light is measured (a sky with shadows, the fill that a scene with a lamp gets), the shader is asked over its surface as the package is built, so a red wall drawn by one reddens the floor beside it, a pattern does so where it is, and `.emitting(light)` lights what stands near. Only where it has no answer, as over a clip's pictures, a `color=` beside it counts, or the mean of its colours.
- It is drawn on Linux so far.

### What a thing is made of inside

A log has rings and the ground has layers, and both go on below what is seen. A shader says that place by place: it is told a place in the body, not on its skin.

```slang
struct Rings : IMatter {
    struct Params { [Color] float3 early, late; [Range(0.001, 1)] float year; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float far = length(at.place.xy) / p.year + noise(seed, 3.0 * at.place, 3.0 * at.width, 3);
        return Matter(lerp(p.early, p.late, smoothstep(0.3, 1.0, rising(far, at.width / p.year))));
    }
};
```

```python
wood = P.ShaderMatter("wood.slang", "Rings", early="#d9b27c", late="#9a6a3c", year=.06)
log = P.Cylinder(radius=.6, height=3, color="#4b3626", inside=wood)     # bark outside, rings where it is cut
log.cut_by(P.HalfSpace(P.DOWN))
beam = P.Box(4, .4, .3, material=wood, roughness=.6)                     # carved out of it, all round
scene.play(wood.animate.set(year=.1))
```

- **`at.place`** is the place in the body at rest, in metres from its middle and along its own axes, as it was made: what it is made of goes along as the body moves and turns, and is stretched as you scale it. A size that follows a value is what it is made of: a candle of `height=level.value` that burns down loses its layers and squeezes none (count them from its foot, `at.place.z + 0.5 * p.level`). `at.width` is how wide what is asked for is there: a pattern finer than that should fade, as `noise(seed, k * at.place, k * at.width, 5)` does by itself.
- **Rings, layers, tiles, stripes and lines** are drawn by three words that know how wide a pixel is there, `width` in the units of `x`: `rising(x, width)` is `frac(x)`, `striped(x, share, width)` is `frac(x) < share`, and `past(edge, x, width)` is `x > edge`, each as its exact mean over the pixel. In an effect and in a shader in space a bare `frac`, `step` or `if` leaves a staircase at every edge, and shimmers from afar. Here, in a surface's material and in a paint the engine asks the pixels of an edge again, so a bare one is smooth too, and these words spare it that.
- **`at.depth`** is how deep it lies below the skin, for rust from the rim inwards: worked out only for a type that reads it, and 0 on the skin itself. `at.seconds` is the time, for what runs through a body.
- **Return `Matter(colour)`** for what is opaque. `Matter m; m.color = ...; m.light = ...;` says light of its own too, 0 or more. What a type leaves unsaid is as the body states it.
- **Its light falls on what stands round it.** A neon tube colours the wall behind it and the cracks of a crust of lava light the floor, each from where the light comes out, by `m.light` alone; a body of red rock reddens its neighbours. There is nothing to say. Detail finer than a 64th of the body counts by its mean there.
- **`inside=`** shows where [`cut_by`](#a-scene-in-3d) opens a closed solid or a model, as smooth as its skin (`roughness=`), and is one for as many as you like. **`material=`** is a thing carved out of it: `roughness=` and `metalness=` go beside it.
- `m.way`, how far light goes in it, is for what is seen into, and is refused by name (`NOT_DRAWN_YET`) until that is drawn.

### A surface that is painted

A painter chooses the colour of the shade as freely as that of the light. `P.PaintedMaterial` gives a 3D surface such colours, each going over into the next at an edge, and the light and shadow of the scene say where:

```python
sun = P.Lamp(direction=(-.8, -.5, .6))
scene.add(sun, P.Sphere(material=P.PaintedMaterial("#d96a4a", lamp=sun)))                      # shade and light follow from one colour
scene.add(P.Cube(color="#3f8fc4", material=P.PaintedMaterial(shade="#463e73")))                # or from the thing's own `color=`
wall.material = P.PaintedMaterial(["#6a5c90", "#8f7cab", "#c79db4", "#ffd9a6", "#ffeec4"],      # or all are yours, the deepest first
                                  edges=[.10, .36, .62, .93], grain=.08, lamp=sun)
scene.play(wall.material.animate.set(fill=.4))
```

- **The colours are shown as you write them**, whatever the scene's look and exposure, as those of a thing with `unlit=True`. A 3D thing then sits beside flat drawings in one picture.
- `softness` is how far each edge goes over (small for cut paper, .3 for wash), `fill` how light the shade is, `grain` a little unevenness of the edges, `lamp` the one lamp that it follows; without it, all together.

**A rule of your own** is an `IPaintedSurface`: told how much light arrives at each point, it answers with what the picture shows there.

```slang
struct Hatched : IPaintedSurface {
    struct Params { [Color] float3 ink, paper; [Range(0.02, 1)] float gap; };
    static const uint reads = 0;
    static const uint lamps = 1;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Amount shade = 1.0 - light.lamps[0].lit;
        const float3 along = float3(2.0 / p.gap);
        const float across = abs(frac(0.5 * dot(at.own, along)) * 2.0 - 1.0);
        const Amount from = Amount(across, float2(dot(at.ownX, along), dot(at.ownY, along)));  // how it changes to the next pixel
        const float line = step(shade - from, 0.0, 0.05), seen = resolved(2.0, from.change);  // finer than pixels, lines are a tone
        return shown(lerp(p.paper, p.ink, lerp(shade.value, line, seen)));
    }
};
```

```python
P.ShaderMaterial("look.slang", "Hatched", lamps=sun, ink="#2b2a33", paper="#f4ecd8", gap=.12)
```

- `light.lamps[k]` is the lamp that `lamps=[...]` names in that place: `arrives` (the shadow alone), `facing` (the angle alone), `lit` (both), `light` and `toLamp`. `light.together` is all lamps, `light.open` how much of what is all round a place sees, `light.around`, `light.rest`, `light.unshaded` and `light.highlight` light in cd/m2. `light.shine` is how bright the highlight is, 1 being as bright as white paper square to the strongest lamp: `step(light.shine, 1, .3)` is where metal or water flashes, with a clean edge.
- **An `Amount` knows how fast it changes from pixel to pixel**, and `step(amount, edge, width)` draws an edge that is smooth at any size and in motion. Keep sums and products in `Amount`s until then, and give a pattern of your own its change, as `from` above.
- **A hard edge comes out smooth.** Where your answer changes within a pixel, your code is asked at up to 16 places of that pixel and the picture shows their mean: `frac(at.own.x * 8.0) < 0.5 ? ink : paper` has clean edges at any distance, and a line thinner than a pixel stays whole as the camera moves. This costs time only along the edges. A type that softens all its edges itself, as `Hatched` does, may say so, `reads = kAskedOnce`, and is drawn faster. What lets something through (`.withOpacity`) is asked once so far: soften its edges yourself.
- `asLight(amount)` in place of `shown(colour)` hands back light of the scene, which exposure and look then make a colour of, as of all light.

### A field that a shader works out

A heightfield, a vibrating plate, a wave in a tank, a temperature: numbers over a line or a plane, worked out anew for each frame on the graphics card. A surface is moved by them, its colours read them, and neither needs to know who made them. [`examples/plate`](../examples/plate/scene.py) sums a plate's own shapes and lets the sand gather where it stands still.

```slang
struct Ripples : IDataTexel {
    struct Params { float seconds; };
    typealias Texel = float;                          // or float2, float4
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float r = 4.0 * length(2.0 * float2(xy) / float2(extent - 1) - 1.0);
        return 0.15 * cos(6.0 * r - 5.0 * p.seconds) * exp(-0.6 * r);
    }
};
struct Tinted : ISurfaceMaterial {
    struct Params { Field2<float> height; [Color] float3 low, high; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float z = p.height.mean(at.own.xy, at.ownX.xy, at.ownY.xy);  // over the pixel
        return metalRough(lerp(p.low, p.high, smoothstep(-0.1, 0.1, z)), 0.0, 0.2);
    }
};
```

```python
ripples = P.ShaderField("pond.slang", "Ripples", x=(-4, 4), y=(-4, 4), cells=(512, 512), range=(-.15, .15), seconds=P.time())
pond = P.ParametricSurface(lambda u, v: (u, v, ripples(u, v)), u_range=(-4, 4), v_range=(-4, 4), resolution=300,
                           material=P.ShaderMaterial("pond.slang", "Tinted", height=ripples, low="#0b3a55", high="#9fe3e0"))
```

- `x=` and `y=` are its first place and its last in units of your own, with a third word for what lies past them: `(-4, 4, "repeat")`, `"mirror"`, or `"edge"`, the last value going on. `cells=` is how many places there are along each. With `x=` alone it is a line.
- `range=(least, greatest)` is what the values lie between, a tuple of one for each component where there are several: the engine knows by it where the surface can be, and holds the values to it.
- `field(x, y)` is the value in a surface's formula, `field(x, y)[1]` the second of several components. Where the surface's points stand further apart than the field's cells, `field(x, y, width=.1)` takes the mean over that width and does not flicker.
- A shader that takes several passes (`IDataPasses`) makes one just as well: a sum by Fourier's transform, a flood of distances.
- **Several fields laid out alike**, asked over one pixel, cost less by a cell: `const FieldCell cell = p.height.cell(place, right, down);` once, and `p.height.mean(cell, p.smooth)`, `p.heat.mean(cell, p.smooth)` of each, with `Sampler smooth` a `P.ShaderSampler()` among the values. The card's own mixing is good to 1/256 of the way from one number to the next: fine for colour, foam and light, too coarse for a slope that you take as the difference of two such answers.
- The values are the card's alone: no script, label or plot can ask one. What such a thing needs is a formula in Python.

**A brush mark, a tile, a leaf that has one light from edge to edge** is an `ILitAtPlace`, a painted surface that also says where its light is asked. Every pixel of a mark that says the same place is told the same light, so no shadow's edge runs through a mark, nothing in it flickers, and it turns as a whole when the sun moves.

```slang
struct Strokes : ILitAtPlace {
    struct Params { [Range(0.01, 1)] float size; [Color] float3 shade, light; };
    static const uint reads = 0;
    static const uint lamps = 1;
    static LightPlace place(Params p, PlacePoint at) {
        const float3 middle = (floor(at.own / p.size) + 0.5) * p.size;  // the mark's middle, in the thing's own space,
        const float3 on = ontoSurface(at, middle, 0.1 * p.size);  // and on the surface, the same for all the mark's pixels
        return { on, at.normal, 0.02 };  // 0.02: what is nearer than 2 cm throws no shadow on it, the thing itself most of all
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(lerp(p.shade, p.light, light.lamps[0].lit.value));
    }
};
```

- `PlacePoint` has `own`, `normal`, `uv`, `uv2`, `color` and `value`: what belongs to the thing. What hangs on who looks isn't there, or the marks would swim as the camera moves.
- **Put the place on the surface**, as `on` does for a flat face; on a ball it is `normalize(middle)`, and the normal too. A place under the surface lies in the thing's own shadow: single marks go dark in full light. So the place of what bends or breathes has to move with it, or a larger `clear` has to reach over the way it goes. **The normal is the front's**, whichever side the camera sees: the engine turns it over for the back. On a copy both are in the copied thing's own space, so a way in the scene comes in turned back and times the row's `size`, where a point is divided by it.
- Say the same place from every pixel of a mark: a middle from a grid, a cell or a table, never one worked out from the pixel. A place of its own for each pixel is right too, and dear.
- `light.open` and `light.around` stay the pixel's own; give the marks' borders a wobble of their own in `eval`.

### Something in space of your own

A nebula, a flame, northern light, the air round a planet, the cloud of an electron: what has no surface is drawn by a shader that says what a line of sight meets. Camera, solids before it, in it and behind it, glass, focus, exposure, bloom and blur are the engine's.

```slang
import palladion.space;

struct Nebula : IAlongRay {
    struct Params { [Color] float3 glow, edge; float density, drift; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 96);
        for (int i = 0; i < 96 && m.goes; ++i) {
            const float3 at = 3.0 * m.place + float3(0.0, 0.0, p.drift);
            const float cloud = max(noise(seed, at, 3.0 * m.width, 6) - 0.25 - 0.7 * dot(m.place, m.place), 0.0);
            const float heart = exp(-12.0 * dot(m.place, m.place));  // it glows from its middle
            m.add(p.density * cloud * (p.edge + 6.0 * heart * p.glow), p.density * cloud);
        }
        return m.along;
    }
};
```

```python
nebula = P.ShaderVolume("space.slang", "Nebula", size=2, density=7, drift=0, glow="#ff8a4a", edge="#4a5bd6").scale(2)
scene.play(FadeIn(nebula))
scene.play(nebula.animate(rate_func=P.linear).shift(P.RIGHT).set(drift=1), run_time=4)
```

- **It is an object as any other**: moved, turned, scaled, faded, copied. Its fields are numbers of its own, `nebula.density`, `nebula.animate.set(density=9)`. A field `color` is its colour; one named like something else that every object has goes into `values={"width": .1}`.
- **`march(ray, 96)`** walks through it in 96 steps. `m.place` is where it is, in the thing's own space, and `m.add(light, takes)` says what a unit of the way there sends and how much it takes of what lies behind: `takes=0` only shines, light 0 only darkens, and by colour, `float3(.2, .5, 1)`, what comes through turns red. Along a ray without an end (a thing without a size, before the sky) the steps grow with the distance, 1000 units far. Too few steps look grainy; walk less far first (`ray.inBall`, `ray.inBox`, `ray.within`), then take more.
- **What has a formula needs no steps**: return `Along(light, through)`, the light of the whole way and the share of what lies behind that comes through. Mist of one thickness is `exp(-thick * (ray.far - ray.near))`. Always between `ray.near` and `ray.far`: the engine asks for parts of the ray to learn how far away your light is, so that a solid stands behind some of it and motion blur moves it as it should. What the ray meets at a distance `s`, a curtain or a ring, counts where `s >= ray.near && s < ray.far`. If your code looks at neither, the run says so: all of it is then drawn before every solid, and since nothing tells how far away its light is, a blurred frame draws it up to eight times where the camera moves in its box or near it. A camera that only turns, or a box far away, needs one.
- **`noise(seed, place, width, octaves)`** makes clouds, 0 to 1. Give it how wide a step or a pixel is there (`m.width`), in the same units, and what is too fine to see fades out in place of shimmering. It serves surfaces as well.
- **`size=` is the box it lies in**, before it is scaled; make it as small as the thing. Without one it is everywhere, for a formula that says how far mist reaches. `detail=.5` draws what is soft at half the size, at a third of the cost.
- Its light is the scene's, in cd/m2; `unlit=True` shows its colours as they are written. It throws no shadow and no light on other things yet: put a lamp into a flame. It is drawn on Linux so far.

## What there is

| To | Write |
|---|---|
| **Text and numbers** | |
| put changing numbers in a line of words that stands still | `P.Readout("angle ", P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 180)), "°", font_size=36)`, all in one face and size |
| show one changing number | `P.DecimalNumber(v.value, value_range=(0, 100), edge_to_fix=P.RIGHT)`; placed in an area or given to a `Flex`, it keeps the room of its widest value, and its digits stand still as it counts. With motion blur each frame shows one number, the one its still shows, in a layer with time of its own too, while what moves the number blurs |
| set text on a background | `P.Text(...).add_background_rectangle()`; for a number `include_background_rectangle=True` |
| make a table or a matrix | `P.Table(rows, col_labels=[...])`, `.get_rows()`, `.get_cell((2, 1))`, drawn on by `scene.play(table.create())`; `P.Matrix(rows)`, `.get_entries()`, `.get_columns()`; for a list to reveal by rows, `P.Grid(*cells, columns=2)` |
| set a typeface, a file of your own too, or its letters apart | `P.set_theme(font="fonts/Outfit", number_font="fonts/Mono.ttf")` for the scene, `P.Text("…", font="fonts/Recoleta.otf", weight=600)` for one text; a folder holds a family's weights; `letter_spacing=.05`, a share of the type's size |
| style words within a text | `P.Text("the whole truth", t2c={"whole": P.YELLOW}, t2w={"truth": P.BOLD})`, or tags: `P.MarkupText('the <b>whole</b> truth, x<sup>2</sup>')`; later `text.select("whole")` is those letters |
| set several lines | `P.Text("one\ntwo", align="right")`; as lines to act on, `p = P.Paragraph("one", "two", alignment="center")`, `p[1]` |
| show a program | `code = P.Code("sort.py")`, or `P.Code(code_string="...", language="python")`; `code.line(3)`, `code.select("pivot")`, `code.band(2, 4)` a strip over lines, `code.animate.focus(3)` dims the others |
| change a program | `new = code.with_code("...")`, `P.ReplacementTransform(code, new)`: what stays moves, the rest fades |
| type a text | `P.TypeWithCursor(text)` with a bar, `P.UntypeWithCursor(text, typed.cursor)` back; `P.AddTextLetterByLetter(text)`, `P.AddTextWordByWord(text)`; of a program its `code.code_lines` |
| **Equations** | |
| take a part | `P.MathTex("a^2", "+", "b^2")[0]`, one part for each string, or for each `{{…}}` in one string (with a space before it); `eq.select_tex("b^2")` anywhere, inside a fraction too |
| colour, frame, point at a part | `eq[0].set_color(P.RED)`, `P.SurroundingRectangle(eq[0], buff=.1)`, `P.Indicate(eq.select_tex("b^2"))` |
| rewrite | `P.TransformMatchingTex(a, b)`, which keeps terms and words whole; `term_pairs=[(0, 4)]` sends the first part to the fifth, `(6, None)` fades a part out, `(None, 4)` one in |
| bring a term out of an equation | `P.TransformFromCopy(eq[4], other[0])`, part to part |
| rewrite a label that follows something | `P.ReplacementTransform(a, b)`, both following it |
| **Marks and lines** | |
| brace something | `P.BraceLabel(box, "w", P.DOWN)`; `color=` is the label's, `brace_config={"color": …}` the brace's; words: `P.BraceText`; along a slope: `P.BraceBetweenPoints(a, b)` |
| bend an arrow | `P.CurvedArrow(a, b, angle=-P.PI/3)` |
| dash a line or a plot, a changing one too | `P.DashedVMobject(curve, num_dashes=32)` |
| name a dot, off every curve | `P.CurveLabels({curve: a, dot: b, other: c}, within=ax)` |
| draw a tangent or a secant that slides | `ax.get_tangent_line(x.value, curve, length=3)`, its number `.slope`; `ax.get_secant_line(a.value, b.value, curve)` |
| mark an angle that changes | `P.Arc(radius=.5, start_angle=0, angle=v.value*P.DEGREES, arc_center=corner)` |
| cut holes, moving ones too | `P.Cutout(plate, hole)` |
| draw through measured points | `ax.plot_line_graph(xs, ys)` |
| draw a grid | `P.NumberPlane()` |
| show a flow | `lines = P.StreamLines(lambda p: ...)`, `scene.play(lines.create())`; running, `lines.start_animation(flow_speed=1.5)` until `scene.play(lines.end_animation())` |
| show chances as areas | `space = P.SampleSpace()`, `space.divide_horizontally(p.value)`, `space[0].divide_vertically(q.value)`; by a tracker's value the parts and their braces follow it |
| run a coloured line round a thing | `scene.add(P.AnimatedBoundary(card, colors=[P.BLUE, P.YELLOW]))` |
| bend a grid | `plane = P.NumberPlane(...).prepare_for_nonlinear_transform()`, `P.ApplyPointwiseFunction(f, plane)`; back: `P.Transform(plane, flat)` with `flat = plane.copy()` made before |
| fill or stroke with a gradient, light a scene | `fill_color=P.LinearGradient(a, b)`, `P.RadialGradient(a, (a, 0))`, `blend="screen"`: [above](#paint-with-light) |
| give a shape paper, cloth, a photograph, a brush's texture | `fill_color=P.ImagePaint("paper.png", width=3)`: [above](#paper-cloth-a-photograph-on-a-shape) |
| make a solid of glass, water, ice or a gem | `P.Sphere(clear="glass")`, `P.Clear("ruby", after=2)`: [a scene in 3D](#a-scene-in-3d) |
| light a 3D scene as by day, in the evening, from behind, at night, or evenly | `P.Scene(light="evening")`, `P.Film(..., light="night")`: [a scene in 3D](#a-scene-in-3d) |
| dim a light, bring it up, switch it off | `lamp.strength = .4`, `scene.play(lamp.animate.set(strength=0))`, over time `lamp.strength = P.where(P.time() < 2, 0, 1)`; the same of `scene.sky`: [above](#a-lamp-of-your-own) |
| put a scene under the open sky, or on the sea | `P.Scene(sky=P.ClearSky(elevation=8*P.DEGREES, clouds=.4))`: [a scene in 3D](#a-scene-in-3d); `P.Sea(wind=(5, 6))`: [above](#water) |
| put up a star, a far lamp, a supernova | `P.PointSource`: [glow, colour and grain](#glow-colour-and-grain-of-the-whole-picture) |
| have sparks fly from a grindstone, a welder, a blow, a sparkler | `P.Sparks(at, direction, floor=0)`, [a scene in 3D](#a-scene-in-3d) |
| let a lamp glow in 3D, show its cone of light or the sun's through a window, fill the air with mist, put clouds in the sky | `glow=True`, `P.Halo`, `P.LightCone`, `P.LightShaft`, `P.Haze`, `P.Cloud`, `P.Clouds`: [a scene in 3D](#a-scene-in-3d) |
| lift a thing off the page, let it glow, blur it | `shadow=True`, `glow=True`, `.set_blur(.2)`: [above](#shadows-glows-focus) |
| light solids by a lamp of your own | `scene.add(P.Lamp((-4, -5, 6), size=(2, 2), aim=ball))`: [above](#a-lamp-of-your-own) |
| light the eyes and not the face, or fill without a spot | `P.Lamp((2, -6, 3), size=.4, aim=ball, diffuse=0)`, `specular=0`: [above](#a-lamp-of-your-own) |
| light one thing and not what stands round it | `P.Lamp((2, -6, 5), size=1, aim=ball, only=ball)`, `exclude=floor`: [above](#a-lamp-of-your-own) |
| light a drawing by a lamp | `drawing.set_light(P.Lamp(candle))`: [above](#light-on-a-drawing) |
| light through a window or leaves | `P.Lamp(direction=..., through=panes)`, `behind=leaves`: [above](#light-through-a-window-behind-leaves) |
| let a fill end softly, in one place more than in another, or in grain | `shade.set_edge([(P.LEFT, 0), (P.DOWN, .3)], grain=.6)`: [above](#soft-edges-washes-grain) |
| have a screen, a sign, a fire or the sky light things | `P.Lamp(picture=screen)`, `P.Lamp(sky=("#c9d6e6", "#8f9aa6"))`: [above](#light-that-a-floor-a-screen-or-the-sky-gives) |
| throw a shadow on the wall or the ground | `floor.set_light(sun, form=P.Ground(-2.4, horizon=1), casts=man)`: [above](#light-and-shadow-on-the-ground); without light `P.CastShadow(man, lamp)`, `P.CastShadow(man, ground=y)`: [above](#shadows-glows-focus) |
| light drawings that stand at their distances | `floor.set_light(P.Lamp(post["bulb"]), casts=[girl, boy])`, `wall.set_light(lamp, form=P.Flat(), casts=girl)`: [above](#light-among-things-that-stand-in-the-world) |
| let a figure walk, wave, take things, look | `P.Rig`, `P.Walk`, `P.Act`, `P.Face`: [above](#a-figure-that-acts) |
| have a person, an animal, a plant or a thing that is ready | `P.Figure("nurse")`, `P.Model("fern")`, by the names that `python3 -m palladion.library` lists: [above](#ready-ones-by-name) |
| let a solid figure act: look, feel, take things and put them down | `girl = P.Figure("rain")`, `P.Act(girl, {1: {"gaze": cup, "face": "happy"}})`: [above](#a-solid-figure-that-acts) |
| draw a leaf, a cloud, a face: any curved shape | `P.SVGPath("M 0 -1 C -.9 -.3 -.6 .7 0 1.2 C .6 .7 .9 -.3 0 -1 Z", fill_color="#5a9e4b")`: SVG's path data, in units of the scene, y upwards; it bends, morphs and is lit as any shape |
| bring in drawn artwork and move its parts | `fox = P.SVGMobject("fox.svg", height=3)`, `fox["arm"]`: [above](#artwork-from-an-svg-file) |
| take a drawn or painted picture apart and move its parts | `fox = P.trace("fox.png", height=4)`, `fox.select(inside=shape)`: [above](#a-drawn-picture-as-shapes) |
| play painted or drawn frames one after another | `P.Act(P.Drawings("smith/*.png", height=6), [0, 1, (2, 3)])`: [above](#painted-frames-one-after-another) |
| show a photograph or a painted picture | `P.ImageMobject("lake.jpg", width=16)`: [above](#a-picture-from-a-file) |
| show a video, draw over it, stop it, run it by a value | `lake = P.VideoMobject("lake.mov", width=14)`, `lake.animate.set(speed=0)`: [above](#your-own-video) |
| play a video on a screen in 3D, or in a shape | `color=P.VideoPaint("lake.mov")`: [above](#your-own-video) |
| magnify a part, show a second camera's picture, compare two moments, look inside a thing | `P.View(window, width=4)`, `P.View(P.Camera(...))`, `P.View(time=8, speed=0)`, `P.View(P.Stage(...))`, on a wall or a monitor `P.ViewPaint(...)`: [above](#a-picture-in-the-picture) |
| have a person, an animal or a thing that is not among the ready ones | `kettle = scene.thing("kettle", "an old enamel kettle", height=.22)`, `P.Model(kettle)`; `P.Figure(scene.person("nurse", "a night nurse ...", height=1.68))`: [by what they are](#people-creatures-and-things-by-what-they-are) |
| fill the frame with a generated clip | `scene.play(scene.video("dawn", "a lake at dawn", duration_s=6))`: [above](#a-generated-shot) |
| join, cut, grow or round shapes | `P.Union(a, b)`, `P.Difference(a, b)`, `P.Outset(a, .1)`, `a.round_corners(.2)`: [above](#shapes-from-shapes) |
| let bright light bloom, add grain, grade the colours, fade all to black | `scene.camera.set(bloom=1, grain=1, contrast=1.1)`, `scene.camera.animate.set(exposure=-12)`: [above](#glow-colour-and-grain-of-the-whole-picture) |
| brighten or darken a lit scene to the right amount | `python3 scene.py --at 4 --measure-exposure=clock` prints the `scene.camera.exposure` for it: [above](#glow-colour-and-grain-of-the-whole-picture) |
| show one of several drawings, each for so many frames | `mouth = P.Drawings({"shut": a, "oh": b})`, then `for name, n in SHEET: mouth.set(drawing=name); scene.wait(n/24)`; or all at once, `P.Act(mouth, SHEET)` |
| draw on twos, repeat a walk, slow a thing down, let it go on later | `P.Layer(..., frames_held=2)`, `loop=1.2, drawings=12`, `speed=.5`, `delay=.4`: [above](#on-twos-round-and-round-slower) |
| give the whole picture a look of your own | `scene.camera.add_effects(P.ShaderEffect("look.slang", "Vignette", amount=.8))`: [above](#a-look-of-your-own) |
| have a shader follow the rule by which the script moves things | `P.ShaderEffect("look.slang", "Streaks", way=way)`, a function for a `Formula2<float2>`: [above](#one-rule-for-the-script-and-the-shader) |
| put the camera in a room, or under a painted sky | a `P.Box`; `P.Sphere(radius=400, material=sky, casts_shadows=False)`: [above](#a-scene-in-3d) |
| paint a shape with a pattern of your own | `P.Circle(fill_color=P.ShaderPaint("look.slang", "Hatch", gap=.25), fill_opacity=1)`: [above](#a-paint-of-your-own) |
| make a 3D surface of a material of your own | `P.Sphere(material=P.ShaderMaterial("look.slang", "Marble", grain=.7))`: [above](#a-surface-of-your-own) |
| say what a thing is made of all through: rings of wood, layers of rock, rust from the rim | an `IMatter`, by its `at.place`: `P.ShaderMatter("wood.slang", "Rings", year=.06)`: [above](#what-a-thing-is-made-of-inside) |
| fill a part of space by a rule of your own: a nebula, a flame, an electron's cloud | `P.ShaderVolume("space.slang", "Nebula", size=2, density=2)`: [above](#something-in-space-of-your-own) |
| have light surfaces brighten and colour what is near, or a glowing thing light its surroundings | nothing to write, with lamps of your own too; `P.Scene(fill_light=2)` for more of it, `lights_others=` on what glows: [a scene in 3D](#a-scene-in-3d) |
| move a surface by numbers that a shader works out: a plate, a heightfield | `P.ShaderField("pond.slang", "Ripples", x=(-4, 4), y=(-4, 4), cells=(512, 512), range=(-.2, .2))`: [above](#a-field-that-a-shader-works-out) |
| a day outside, a sunset, a sky by the height of its sun | `P.Scene(sky="clear")`, `sky="sunset"`, `sky=P.ClearSky(elevation=8*P.DEGREES, clouds=.4)`: [above](#a-scene-in-3d) |
| show the sea, a lake, a river | `P.Sea(wind=14)`, `ship.always.float_on(sea)`: [above](#water) |
| paint a 3D thing in chosen colours of shade and light | `P.Sphere(material=P.PaintedMaterial("#d96a4a", lamp=sun))`, `P.PaintedMaterial(["#6a5c90", "#c79db4", "#ffeec4"])`: [above](#a-surface-that-is-painted) |
| show a map, a globe, a country, a route, a field of temperature | `P.WorldMap("equal earth")`, `P.Globe(look_at="Korea")`, `earth["Korea"]`, `earth.route("Seoul", "Paris")`, `ground=P.FieldPaint(field)`: [above](#maps-and-globes) |
| have a thing go along with another, and turn with it | `cup.attach_to(tray)`, `hat.attach_to(girl["head"])`; one that stays upright, `glass.attach_to(gimbal, upright=True)`; `cup.detach()`: [above](#values-that-change) |
| **On screen** | |
| lay one thing over another | `z_index=1`, `.set_z_index(-1)`, `.set_order("front")` or `"back"`, at any moment; right over or under one thing, a part of another group too: `cup.set_order(in_front_of=hand)`, `arm.set_order(behind=friend)`; else what comes on later lies on top, in one play too, and what comes back lies under what still lies over it |
| show something at once | `scene.add(mob)` between plays, `P.Add(mob)` in one |
| hide a thing, and show it or a part of it again | `eq.set_opacity(0)`, then `eq[0].animate.set_opacity(1)`; a shape made without a fill stays an outline, until `set_fill(opacity=1)` |
| fade by a value | `dot.set_opacity(v.value)`, then animate `v`; a play that sets the opacity itself holds only while it plays |
| bring on a copy and move it | `scene.play(P.Add(c), c.animate.shift(P.UP))`: an animation does not show its object |
| draw a whole group at once | `P.Create(group, lag_ratio=0)` |
| write at another pace | `P.Write(eq, run_time=1)`: it takes 1 s, and 2 s from 15 letters on |
| let the letters go one after another | `P.FadeIn(text, lag_ratio=.1)`, `text.animate(lag_ratio=.1).set_color(P.RED)`; in a group, a text is one member |
| turn a logo, a picture or a drawing into another | `P.Transform(a, b, as_one=True)`, [as one shape](#one-drawing-into-another) |
| bring something back as it was | `saved = mob.copy()` before it changes, then `P.Transform(mob, saved)`; `scene.camera.frame` too; its place and size alone: `home = mob.placement`, later `mob.animate.set(placement=home)` |
| let many things flow along a line | `cells = P.Flow(cell, along=vessel, count=200, speed=.6)`; `cells.animate.set(speed=0)` stops them, `cells[17]` is one to follow |
| stand something at a place of a line | `spot = curve.at(share=.3)`, or `distance=2`; `spot.place`, `spot.turn`, `spot.beside(.2)` |
| turn, or run along a path | `P.Rotating(mob, angle, about_point=p)`; `P.MoveAlongPath(dot, ax.plot(f))` |
| move the view | `scene.camera.frame.animate.set(width=6).move_to(dot)`; each halving of the width takes as long, so it goes evenly from 10 to `1e-6` too; `frame.move_to(dot.live.get_center())` follows from that line on, and `frame.set(width=w.get_value())` has the width follow; a line after a play cuts: `frame.set(width=4)` |
| go round a 3D scene | `scene.camera.animate.orbit(60*P.DEGREES)`; for as long as it lasts: `scene.camera.azimuth = .1*X.time()` |
| put the 3D camera at a place, or fly it | `scene.camera.at = (0, -10, 2)`; `scene.camera.animate.set(at=(4, -6, 3), look_at=clock)`; Manim's `gamma`: `scene.camera.roll = 10*P.DEGREES` |
| hold a title or a counter still while the view moves | `title.to_corner(P.UL).fix_in_frame()`; after a play it holds from that line on, where it is seen, until `title.unfix_from_frame()`; axes hold what they draw too |
| give a drawn scene depth, focus and a moving camera | `hills.at_distance(60)`, `scene.camera.animate.travel(8).set(focus=girl)`: [above](#a-drawn-scene-with-depth) |
| lay a floor, stand people on it, open a door in a drawn scene | `floor.lay_flat(below=1.6)`, `boy.stand_on(floor, at=(3, 12))`: [grounds](#grounds-to-stand-on-walls-a-door-that-opens) |
| know the frame | `P.config.frame_width`, `P.config.frame_height`: 14.2 by 8 |
| **Values** | |
| number an axis in π, in degrees, in percent or in a unit | `numbers=(P.multiples_of(P.PI, r"\pi"), True)`, `P.multiples_of(P.DEGREES, "°")`, `P.multiples_of(.01, "%")`, `P.multiples_of(1, "cm")`; on a `LiveRange` too |
| go through values at given seconds or words | `P.stops({0: 3, 5: 90, 8: 80})`: [above](#values-that-change) |
| colour by a value | `P.interpolate_color(a, b, x.value)`, `X.where(x.value > 1, a, b)` |
| something from one time to another | `t = P.time()`, `P.where((t > 1) & (t < 2), a, b)`: `&` is both, `\|` either, `~` not. Each comparison in its brackets, for `&` binds more than `<` |
| let one colour mean one number all through | `heat = P.ColorScale("inferno", (0, 40))`, then `heat(x.value)`, `heat(r.warmth)` in a copy, `palette=heat` on a surface; its key is `P.ColorBar(heat, "warmth", unit="°C", within=page.area("key"))`, lying with `direction=P.RIGHT`. `heat.animate.set(range=(0, 60))` moves them all. Names: `P.ColorScale({"ill": P.RED, "well": P.BLUE})` |
| give light its true colour | `P.color_of(temperature=1900)` in kelvin, `wavelength=532` in nanometres, or of a `spectrum=`: for a lamp, an `emission=` or a shape |
| let chance decide in a formula | `X.random(4, r.number)`, from 0 to 1, the same whenever it is asked |
| read a list at a moving index | `X.sampled(X.SampledTable(0, len(ys) - 1, ys), i.value)`, straight between entries |
| a motion worked out before, a value a frame | `body.rotate(X.sampled(X.SampledTable(0, T, angles), X.time()), axis=P.RIGHT, about_point=pivot)`, over the seconds 0 to `T`; `.shift` takes three such values |
| read numbers on a grid: a map's heights, a plate's heat | `relief = P.Field(heights, y=(-90, 90), x=(-180, 180), wrap="x")`, the axes in the array's order, `smooth=False` for classes; `relief(x, y)` takes numbers, arrays and changing values. Over time: `gas = P.Field.from_samples(24, dict(heat=t, velocity=v), y=..., x=...)`, moments first, `gas["heat"](x, y)`. It draws nothing itself: [a map and its section](../examples/relief/scene.py) |
| take the mean over a stretch | `spectrum = P.Field(values, x=(380, 780))`, `spectrum.mean(500, 510)`, `ax.plot(lambda x: spectrum.mean(x - 5, x + 5))` |
| a surface over measured data | the same table read along `u` or `v` in the surface's function; it is lit as smooth, or as folded at each entry with `SampledTable(..., corners=True)` (plates, steps, a bent strip: each side of a fold by itself). An edge of the surface's faces then lies on every entry, unless the place in the table moves, both `u` and `v` move it, or there are over twice as many entries as faces: there a fold is as wide as a face, so give more `resolution=` |
| add up a changing speed | `gone.add_updater(lambda m, dt: m.increment_value(speed.value*dt))` on a tracker, and `scene.add(gone)`, which starts it |
| compute something slow once | `@P.cached` above a function of numbers, a simulation or a table: later runs read its result until its code, a value it reads or its arguments change. Its arrays can't be written to, and its random numbers come from a generator it makes itself, `np.random.default_rng(7)` |
| tell the time | `X.time()`, seconds from the scene's start; `X.maximum(X.time(since=go), 0)`, from the start of the action `go` |
| let an effect arrive later the farther it goes | `X.ago(x.value, distance / speed)`: what `x` was that long ago |

Whole films to read: [a narrated proof](../examples/circle_area/scene.py), [a tangent that follows its curve](../examples/live_tangent/scene.py), [ranks of dice totals that cross](../examples/ranked_dice/scene.py).

## A longer film is a list of scenes

One scene for one idea, up to a minute or two; a film joins its scenes with cuts, or lets one pass into the next. Each is a function that returns its scene, so shots come from the data as everything else does:

```python
import functools
import palladion as P

COUNTS = (1, 4, 12)                      # how many times a year the interest is added

def question():
    scene = P.Scene(fps=30)
    page = P.Grid(width=11, height=6, areas=["ask"])
    ask = P.Text("One dollar earns 100% in a year. What if the interest comes in parts?", font_size=48)
    scene.play(P.Write(page.area("ask").place(ask, align=P.ORIGIN)))
    scene.wait(1)
    return scene

def growth(n):
    money = [(1 + 1/n)**k for k in range(n + 1)]
    scene = P.Scene(fps=30)
    page = P.Grid(width=13, height=6, columns=("1fr", 4.5), column_gap=.6, areas=["plot sum"])
    ax = P.Axes(x_range=(0, 1), y_range=(0, 3), within=page.area("plot"), names=("year", "dollars"), numbers=True)
    line = ax.plot_line_graph([k/n for k in range(n + 1)], money, line_color=P.YELLOW, add_vertex_dots=n < 50)
    total = page.area("sum").place(P.MathTex(rf"\left(1+\frac{{1}}{{{n}}}\right)^{{{n}}} = {money[-1]:.3f}"))
    scene.play(P.FadeIn(ax, total), P.Create(line))
    scene.wait(1)
    return scene

film = P.Film(question, *(P.Shot(functools.partial(growth, n), name=f"growth{n}") for n in COUNTS))

if __name__ == "__main__":
    P.run(film)
```

Now try `COUNTS = (1, 2, 12, 365)`: another shot, and the others stay as they were.

- **Work on one scene:** `palladion preview interest.py --scene growth4 --storyboard`, or `palladion preview interest.py --scene growth4 --at 1.5`. After an edit only that scene is built and drawn again. Without `--scene` the script makes the whole film: `--encode` its video with its sound, `--sheet` a picture of every shot.
- **A scene in a file of its own** is `P.Shot("shots/area.py")`. `until=41.5` ends its picture there while its last sentence runs on under the next shot; `picture_from=.8` lets its voice begin under the one before.
- **A passage in place of a cut** stands between two shots in the list: `P.Film(question, P.Dissolve(.5), growth, P.FadeThrough("#000", 1), ending)`. In a dissolve the end of the one and the start of the other are seen at once, both moving, and the film gets shorter by it. A fade through a colour goes down over the one's end and comes up over the other's start, half its time each, and the length stays; first or last in the list it opens or closes the film. The sound of a generated clip fades with its picture; the voices, the effects and the music don't: leave a pause as long as a dissolve, or the two shots' lines meet there, which is refused. A cut is the rule and a passage says something, a new part or a lapse of time.
- **Music under the whole film:** `P.Film(..., music=P.Music("theme.mp3", gain_db=-18, fade_out=2))`. It starts and ends where you say, in seconds of the film or at a shot, `P.Music("theme.mp3", start=ask.start + 1)` with `ask = P.Shot(question)`, and goes on under the cuts.
- **What must be seen across the change belongs in one scene:** a morph, an object that travels on. Scenes know nothing of each other. What they share, colours, data, a function that draws the same axes, stands above them in the file or in a module, and an object that both put in the same place seems to stay through the cut. Give such axes a typed range, as here, or each scene takes its own.

## Say what is true, and where it is from

In a film about real things, tell the scene what a viewer will take as fact:

```python
buoy = P.Source("NDBC, station 46042", version="read 2026-12-20", address="https://www.ndbc.noaa.gov")
bars = P.BarChart([2.1, 3.4, 5.2], y_range=[0, 6, 2])
scene.add(bars)
scene.claim("The waves off Monterey grew from 2 m to 5 m in a day.", "measured", source=buoy, about=bars, value=5.2, unit="m")
```

The second word is how it is known: "measured", "computed" (give `model=`), "interpolated", "staged", "not established" or "left out". `changed=` says what you altered on purpose, "height x 2.5". `P.Rows`, `P.Field` and pictures take `source=` and `unit=` themselves. Nothing drawn depends on any of it: `--storyboard` lists the claims with the stills that show them, and the numbers said or shown that no claim is about. `scene.sources()` gives every source once, for the credits.

## Review the whole film

Run `palladion preview scene.py --storyboard --strict`. It renders one still for each picture the scene comes to rest in, so the number of pages depends on the scene, not on its length alone. Whatever rests for a second or longer is in some still, an equation that comes and goes included; what is there for less may be in none. What a shader of your own paints rests while the numbers you give it do; where they never rest there is a still about every five seconds. `--storyboard --every 1` gives a picture each second instead, twelve a page, with the words said beside each. Use it once the film moves as you want: it shows what comes too early or too late against the words, which the settled pictures do not.

- **`<stem>.storyboard.<page>.png`**: the stills, twelve a page, each numbered with its frame and time. Open every page. Contrast, clutter and whether the picture says what the narration says are yours to judge; nothing measures them.
- **`<stem>.storyboard.md`**: for each still, the words spoken since the last one, the texts that came and those that went. Read it against the script: a wrong digit, a label left from the step before and a formula that arrives after its sentence show up here. *In no cell* are texts that came and went between two stills, with how long each stood: ask whether a viewer can read it in that time. Below it is every action with its source line, the word it is pinned to, or else the action whose end or start holds it. To go from something wrong on screen to the line that made it, find the frame there.
- **`<stem>.lint.json`**, and the lines printed: text printed over text, a line through letters, text past the frame's edge, a narration's silence over a still picture, things never seen, and an element that stands somewhere else from one frame to the next with no motion between. Lint looks at the whole film, between the stills too.

A finding can be what you meant. Say so where the script makes the element, with the reason, and `--strict` lets it through:

```python
needle = P.Line(hub, tip, key="needle")
one = P.MathTex("1", key="one")  # lint: ok TEXT_STRUCK the needle comes to rest on its numeral
```

The comment accepts one finding at that statement, or at the other that the finding names, `(scene.py:12)`. Where a statement makes many elements, name the one you mean by words of the message, `# lint: ok TEXT_STRUCK[mark12] why`, or accept them all with `# lint: ok TEXT_STRUCK[*] why`. A comment that no longer accepts anything is itself reported. A helper that several scenes of a film call may carry one too: a scene that does not need it does not report it.

The stills do not show motion. **`palladion preview scene.py --strip`** does, for the whole scene or, with `--strip 832-870`, for a run of its frames: `<stem>.strip.png` holds at most twelve even frames, the first and the last among them, each with its frame, its time and how fast the picture moves there. The run says the pace in a line:

```
palladion: the picture moves 0.12 widths a second (by thirds 0.04, 0.25, 0.08), at most 0.41 at 3.10 s (it was 0.77); the fastest part is Sphere (scene.py:14), 0.52 at 3.25 s
```

A speed is of what is seen, in widths of the picture a second: the middle one of 15 places over the picture, so that a camera that goes fast past what is far counts as slow, and one that creeps past what is near as fast. State a camera's pace so, not in metres. `<stem>.strip.json` has it frame by frame. After an edit `<stem>.strip.both.png` shows the last strip's rows, each above the same moments now. So the camera, the staging and the pace are found in seconds, before any light. An element that jumps, lags behind what it belongs to or passes through a label shows in a short run. Then watch the encoded film.
