# Authoring a mathematical shot

Start with the relationship the viewer should see. Here a point travels along a parabola, and its label stays above it. The fade lasts half a second; the motion lasts two seconds and starts **during** the fade.

Save this as `scene.py`:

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

From a checkout with the release tools built, run `tools/env python3 scene.py --encode --lint --out preview`. Watch `preview/scene.mp4`. In a narrated scene it has the narration, at an even loudness, and its captions are `preview/scene.vtt`. The closed scene is `preview/scene.pldn`; the renderer does not need the Python script to play it. Use `--sheet` instead of `--encode` to inspect individual poses, not to judge motion.

## Make an edit

Change `.5 * u**2` to `.25 * u**2` and the sweep from `run_time=2` to `run_time=3`. Nothing else needs retiming. The curve and the point both read `on_curve`. The label reads the point, and neither follower uses a Python loop.

At 30 fps, the original crosses the vertex at frame 30 and reaches the right end at frame 60. The revision crosses at 45 and reaches the end at 90. Both fades finish at frame 15. Watch the first half-second: a stationary point that jumps onto the curve at frame 15 would give the right final still and the wrong explanation.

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
        pair = P.Text(f"({a}, {b})", font_size=30, key=f"roll_{a}_{b}")
        pairs[a, b] = pair.move_to(((a - 3.5)*1.65, (3.5 - b)*.76, 0))
scene.add(*pairs.values())
scene.wait(1)

keep = {(a, b) for a, b in pairs if a + b >= threshold}
excluded = [item for roll, item in pairs.items() if roll not in keep]
scene.play(P.FadeOut(*excluded, run_time=.5))

columns = [[pairs[a, b] for b in faces if (a, b) in keep] for a in faces]
columns = [col for col in columns if col]
moves = []
for i, col in enumerate(columns):
    x = (i - (len(columns) - 1)/2) * 1.65
    for j, item in enumerate(col):
        y = ((len(col) - 1)/2 - j) * .76
        moves.append(item.animate(run_time=1.2).move_to((x, y, 0)))
scene.play(*moves)
answer = P.Text(f"{len(keep)} out of 36", font_size=43).shift(3 * P.DOWN)
scene.play(P.FadeIn(answer, run_time=.4))
scene.wait(1.5)
P.run(scene)
```

Change only `threshold` from 10 to 8. Six surviving rolls in three columns become fifteen in five. Watch `(5, 5)`: it stays visible as its column moves. The number of occupied columns determines the first column’s x coordinate. Each column’s length determines its own top y coordinate. No new labels are needed for the survivors.

Why don’t they cross? Different columns stay ordered horizontally. In a column, the second die stays ordered vertically. Every pair moves along a straight line with the same easing and duration, so the gap on the separating axis stays between its starting and ending values. Stagger those moves, change the label widths or wrap the rolls into new columns and you need to check the paths again.

## Choose when a value is read

- **As authored:** `.base` ignores timeline edits. A static square's base center is a number vector. Here `point.base.get_center()` still contains expressions because the point was defined in terms of a tracker. It is not a snapshot of frame zero. A plain read after a play may instead describe a pose the earlier plays left. If the builder cannot prove that pose, it will not guess it.
- **At every frame:** use expressions such as `x.value`, the `.live` view or an attachment such as `label.always.next_to(...)`. A path parameter, distance along a path and the end of a partial reveal are different things. Use `curve.reveal_tip` for a marker that follows the ink as it appears.
- **At a particular cut:** give a separate tracker an instant assignment at that cut. [The tangent shot](../examples/live_tangent/scene.py) captures a coefficient for a comparison curve. Its moving point and tangent keep reading the live curve; the comparison no longer changes.

A live number can itself move: `clock = P.DecimalNumber(P.expr.time(), value_range=(0, 4))`, then `scene.add(clock)` and `scene.play(clock.animate.shift(P.RIGHT))`. To place a marker **once** at the end of that move, use `scene.play(marker.animate(run_time=0).next_to(clock, P.UP))` with a marker already in the scene. To keep it **following**, use `scene.play(P.Add(P.Dot(clock.live.get_center() + P.DOWN)))`. A plain `clock.get_center()` after the move cannot give you a frozen copy of a changing number.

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
does not change the curve. A transform applied to the graph alone is not part
of this coordinate conversion.

Use `count` for a fixed number of strips whose shared edges move. Use `dx`
for a fixed step over a fixed range. Its final strip can be shorter, and
`width_scale_factor=1` removes the small paint overlap without changing any
sample. [The right-sum example](../examples/foundation_seams/strips.py)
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

## Choose the timeline notation

In `scene.play`, unanchored actions start together. An anchor such as `.at(fade.end)` can place an action later in the same play. The next play starts when the last action finishes. For a reusable score, replace the `play` and `wait` calls above with this tree, leaving `scene.add` and `P.run` in place:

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

An unbound narration plays silence with estimated word times, so every cue resolves. A sentence already recorded keeps its real times. The estimate is for staging and pacing: against two recordings, words fell within about 0.5 s over 11 s and 1.2 s over 57 s. Check cues that must hit a word exactly once the speech is bound. Without the flag, an unbound scene still stops before building.

### Remember where the point was when the fade finished

In the first example, replace the lines from `label =` through the `scene.play` call with this. The lower dot records the moving point’s x coordinate once:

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

## Replace a member, then move the group

In this second scene a square becomes a circle. The upward move is written against the **pair**, not the circle. Change the replacement's duration from 1 to 1.17 seconds: the move starts at frame 35 instead of 30 and still takes the circle and triangle with it. The old square stays off screen.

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

## Review the motion

When reviewing a revision, check the mathematics at the cuts, the movement between them and the identity of what persists. A reference movie can help with spacing and rhythm. The equation, timing and intended relationships tell you whether this shot is right.

## Review the whole film

Run `tools/env python3 scene.py --storyboard --strict`. It renders one still for each picture the scene comes to rest in, so an eight-minute film is read in about nine pages, and no equation that comes and goes is missed.

- **`<stem>.storyboard.<page>.png`**: the stills, twelve a page, each numbered with its frame and time. Open every page. Contrast, clutter and whether the picture says what the narration says are yours to judge; nothing measures them.
- **`<stem>.storyboard.md`**: for each still, the words spoken since the last one and the texts on screen, new ones in bold. Read it against the script: a wrong digit, a label left from the step before and a formula that arrives after its sentence show up here. Below it is every action with its source line and the word it is pinned to. To go from something wrong on screen to the line that made it, find the frame there.
- **`<stem>.lint.json`**, and the lines printed: text printed over text, a line through letters, text past the frame's edge, and things never seen. Lint looks at the whole film, between the stills too.

A finding can be what you meant. Say so where the script makes the element, with the reason, and `--strict` lets it through:

```python
needle = P.Line(hub, tip, key="needle")
one = P.MathTex("1", key="one")  # lint: ok TEXT_STRUCK the needle comes to rest on its numeral
```

The comment accepts one finding at that statement. Where a statement makes many elements, name the one you mean by words of the message: `# lint: ok TEXT_STRUCK[mark12] why`. A comment that no longer accepts anything is itself reported.

The stills do not show motion. Watch the encoded film, or a run of consecutive frames, before calling a movement right.
