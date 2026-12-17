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

## The frame clock

A scene that plays and gives no `frame_clock` runs on Manim's frame clock. Each play then
takes Manim's count of frames, and a translation's frames line up with Manim's. There
are two exceptions:

- A scene that holds a narration, an elastic `run_time`, `.at` or `.until` builds on the exact
  clock, and nothing is said. The solve places these, and Manim has no frame count for them.
- A scene holding something this build cannot yet place on Manim's clock builds on the exact
  clock, with the warning FRAME_CLOCK_FALLBACK naming it. Such things are a group nested in a
  group, a composite outside the admitted ones, three groups in one play, or an updater
  (until updaters build there).

`Scene(frame_clock="exact")` chooses the exact clock and drops the warning. A scene that gives
`frame_clock="manim"` keeps that clock and is refused where the clock cannot place something.

```python
from palladion import *

s = Scene(frame_clock="exact")
d = Dot()
d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
s.add(d)
s.wait(1)
s.to_wire()
```

## Traps already met

- **Frozen waits.** Manim's `wait` runs no updater where none is active (a frozen frame). A
  tracker's `set_value` written between plays therefore shows from the next played frame, not
  during the wait. Where an updater that does nothing kept a Manim wait played, drop the
  updater and keep the wait played:

  ```python
  from palladion import *

  s = Scene()
  s.play(Create(Square()))
  s.wait(1, frozen_frame=False)
  s.to_wire()
  ```

  `frozen_frame=` means something on Manim's clock alone. The exact clock refuses it.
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

  s = Scene(frame_clock="exact")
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
