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

From a checkout with the release tools built, run `tools/env python3 scene.py --encode --lint --out preview`. Watch `preview/scene.mp4`. The closed scene is `preview/scene.pldn`; the renderer does not need the Python script to play it. Use `--sheet` instead of `--encode` to inspect individual poses, not to judge motion.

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

## Choose the timeline notation

Each `scene.play` starts its arguments together. Successive calls run in order. For a reusable score, replace the `play` and `wait` calls above with this tree, leaving `scene.add` and `P.run` in place:

```python
scene.timeline = P.Sequential(
    P.Parallel(P.FadeIn(point, label, run_time=.5),
               x.animate(run_time=2, rate_func=P.linear).set_value(2)),
    P.Wait(.5),
)
```

Use one notation per scene. Put actions that must see a previous result in sequence rather than relying on their argument order. For narration, name the word that matters instead of estimating a delay. [The circle proof](../examples/circle_area/scene.py) starts its formula at `narration.cue("pi r squared")`.

When reviewing a revision, check the mathematics at the cuts, the movement between them and the identity of what persists. A reference movie can help with spacing and rhythm. The equation, timing and intended relationships tell you whether this shot is right.
