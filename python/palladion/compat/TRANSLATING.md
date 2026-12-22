<!-- C3 owns this file: other lanes send C3 their lines. Every code block here, and every form the
prose names, builds as written: compat/tests/test_translating.py runs them. -->

# Translating a Manim CE scene

For an agent translating a Manim CE script into Palladion. Read it before you write. Each code
block here builds as written.

## The play form

A scene class's `construct` runs at the hand-over, with `setup` and `tear_down` around it,
as Manim runs it. `self.play(...)` and `self.wait(...)` append to the timeline in script
order, and the hand-over takes the plays as the root `Sequential`. A scene plays, or it sets
`scene.timeline`. It never does both (PLAY_AND_TIMELINE).

```python
from palladion import *


class Moves(Scene):
    def construct(self):
        sq = Square()
        self.play(Create(sq))
        self.play(sq.animate.shift(2 * RIGHT))
        self.wait(0.5)
        dot = Dot().next_to(sq, UP)  # where the plays left sq: above x = 2
        self.play(FadeIn(dot))


Moves().to_wire()
```

## Reads after a play

A plain read after a play answers where the plays before it leave the object, as Manim's
script reads it. The base, which every play starts from, never changes:

- `mob.base.<read>` reads the object as it was before the timeline;
- `mob.live.<read>` is an expression of where it is at each instant, as the timeline plays.

A read whose answer at that line is not known here is refused (PLAY_READ_UNKNOWN): an updater
moves the object every frame, a play of several animations touched it where they do not stand
apart (a read after a play of several is answered where each is one whose end is known beside
others, none touches an object another writes and none reads another object: `s.play(FadeIn(a),
FadeIn(b))` answers, `s.play(a.animate.shift(RIGHT), b.animate.next_to(a, UP))` does not; playing
them in separate `s.play` calls answers it, but runs them one after another), or the play that touched it is not on the proved list of ends (its class and
argument shape, its rate function's end, a reversal, a lag, or what it reads). A play that writes
paint alone leaves the geometry readable. The message names the play that does the same thing,
whose reads are the engine's state when it starts.

```python
from palladion import *

s = Scene()
sq, c = Square(), Circle()
s.play(Create(sq))
s.play(sq.animate.shift(RIGHT))
assert np.allclose(sq.get_center(), (1, 0, 0)) and np.allclose(sq.base.get_center(), (0, 0, 0))
s.play(Add(c))
s.play(c.animate(run_time=0).next_to(sq, UP))  # placed against sq as the engine has it at this play
s.to_wire()
```

## Edits after a play

The engine plays every object from its base. So an edit of the base after a play
(BASE_EDIT_AFTER_TIMELINE), or of the scene's lists (SCENE_EDIT_AFTER_PLAY), would take
effect from the first frame. In Manim, such an edit takes effect at its line. Each refusal
names the zero-length play that makes the change at that line:

<!-- Once the lowering lands, add: "These become plain statements (`s.add(c)`, `sq.set_color(RED)`)
written between plays: the build writes the zero-length play for you." -->

```python
from palladion import *

s = Scene()
sq, c = Square(), Circle()
s.play(Create(sq))
s.play(Add(c))  # for s.add(c)
s.play(sq.animate(run_time=0).set_color(RED))  # for sq.set_color(RED)
s.play(FadeOut(c, run_time=0))  # for s.remove(c)
s.to_wire()
```

## Transform and ReplacementTransform

Choose by which handle should refer to the drawing after the morph.

- `Transform(a, b)` morphs what `a` shows into `b`'s shape and keeps `a` as its handle: a
  later play of `a` (a move, a fade, an `Indicate`, another `Transform`) acts on that
  drawing. `b` is never shown by it, and stays an object of its own that nothing done to
  `a` edits. Use it for a display that persists, such as a matrix entry. A box attachment
  made before the morph (`label.always.next_to(a, UP)` or `a.live.get_center()`) follows
  the drawing through the morph and afterwards. A raw `a.node.read_box(...)` instead
  reads the original node.
- `ReplacementTransform(a, b)` puts `b` in `a`'s place: later lines name `b`. A
  reference to `a` does not become a reference to `b`.
- `TransformMatchingTex(a, b)` keeps the equation role just like `Transform`,
  but pairs equal parts first and uses syntax for remaining glyphs where
  the provider supplies it. For example, a brace on `a[2].live` in
  `MathTex("x", "+", "y", "+", "x")` follows the y when the other terms
  merge. Use `term_pairs=[(0, 4)]` to send the first part to the fifth
  instead of relying on reading order. Pairs count from zero in the
  currently displayed and target formulas, not the original Python list.
  A later rewrite matches the last completed formula. Unmatched glyphs
  fade in place; an external formula without a syntax tree uses parts only.

Keep the target fixed during a persistent transform. For a glyph inside a typeset
owner, transform the entire equation or use a replacement for the selected part.

```python
from palladion import *

s = Scene()
a, b = Square(), Circle().shift(2 * RIGHT)
s.play(Create(a))
s.play(Transform(a, b))  # a now shows b's shape; b is not on screen
s.play(a.animate.shift(UP))  # moves what a shows
s.play(FadeIn(b))  # b where it was written: the plays of a never edited it
c = Triangle().shift(2 * LEFT)
s.play(ReplacementTransform(b, c))  # c takes b's place
s.play(c.animate.shift(DOWN))  # later lines name c
s.to_wire()
```

## The frame clock

Use the default clock (`"exact"`). The same solver places plays and waits as an explicit
timeline: `s.play(a, b)` makes a `Parallel(a, b)`, followed by the next play in sequence.
At 30 fps a fade of `23 / 30` seconds takes 23 frames, even if you append narration later.
A constraint on that motion, such as a cue that ends an elastic beat, can retime it.

`Scene(frame_clock="manim")` is temporary, for historical comparisons that require the
release's frame counts. It cannot place narration, cue anchors or elastic durations.
A refusal never retries the scene on a different clock.

```python
from palladion import *

s = Scene()
d = Dot()
d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
s.add(d)
s.wait(1)
s.to_wire()
```

## Traps already met

- **Frozen waits.** A native wait advances the timeline and keeps updates running.
  Omit `frozen_frame`: both `True` and `False` belong only to the historical frame
  loop and are refused on the native timeline. To keep a wait running you need no
  dummy updater:

  ```python
  from palladion import *

  s = Scene()
  s.play(Create(Square()))
  s.wait(1)
  s.to_wire()
  ```

- **An updated object under its own animation.** Manim draws the two kinds differently:
  - An object with `add_updater` is drawn, during an animation of it, from the animation's
    copies, which run its updaters every frame. A following number keeps ticking through its
    own `.animate.set_color(...)`, and an opacity an updater sets never fades under
    `.animate.set_opacity(...)`. This build does not draw this case as Manim does yet: check
    those frames.
  - An `always_redraw` object is frozen at its last redraw while an animation of it plays,
    and snaps back to following when it ends.
- **Cue times.** Place an item at a word by the narration's cue itself, as
  `FadeIn(x).at(n.cue("word"))`. Never use a time rounded from it: a rounded time is another
  instant, and it can land on another frame than the word.
- **The local dry run.** Before a host build, hand the scene over on this machine, with
  `pld-measure` for typesetting (`$PALLADION_TYPESET_TOOL`, else the release build), under
  `tools/env`:

  ```python
  # requires: pld-measure
  from palladion import *
  from palladion.mobject import using_measure_provider
  from palladion.tex import TypesetToolProvider

  with using_measure_provider(TypesetToolProvider()):
      s = Scene()
      s.play(Write(MathTex(r"e^{i\pi} + 1 = 0")))
      s.to_wire(for_build=True)
  ```

- **Updaters that need the stepped bake** (a branch on a position, or state kept in Python)
  build only through a harness. It calls `bake.record(scene)`, then
  `bake.provide(scene, samples)`, before the compile. `palladion build` and render refuse such
  a scene with BAKE_NEEDS_RUNNER until the runner's two-run stage lands.
  <!-- Remove this item when V5's stage 2 (the runner's two-run stage) lands. -->

  ```python
  from palladion import *
  from palladion.animation import bake

  s = Scene()
  d = Dot()
  state = {"v": 1.0}


  def bounce(m, dt):
      if m.get_x() > 0.25:
          state["v"] = -abs(state["v"])
      m.shift(RIGHT * state["v"] * dt)


  d.add_updater(bounce)
  s.add(d)
  s.wait(0.5)
  bake.provide(s, bake.record(s))
  s.to_wire()
  ```
