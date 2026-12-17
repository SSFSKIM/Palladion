"""The release's records of a dot's edits at once (a method called between plays: this build's
`.animate(run_time=0).<method>`), for C3's whole-scene rule: in a scene with a baked updater every play is one a
release record ran whole. Runs under the pinned release's venv only, on palladion-cpu:

    ~/c1/c3-v10-suspension/env/bin/python -I tests/parity/generators/m1b_release_at_once.py

which prints one JSON line per scene, each with `plays`, what the release played and called as it ran the scene,
`Mobject.set_x`, `Mobject.move_to` and `VMobject.set_fill` called by the scene's own code among them
(tests/parity/generators/_ce_plays.py), and what it read:

- set_fill_once_02, set_fill_once_05, set_fill_once_09: a dot d on the scene, then `Wait(1)`, `d.set_fill(opacity=v)`
  (v 0.2, 0.5, 0.9), `Wait(0.1)` and `Wait(0.5)`; another dot's dt updater reads d's fill opacity at every call:
  `calls[k]` is `[dt, d's fill opacity]`;
- set_x_once: dots d at the origin (its dt updater shifts it right by dt) and e at (1, 0, 0); `Wait(0.2)`, d's updater
  removed, `Wait(0.1)`, then e's dt updater attached with `call_updater=True` (it reads d's x on its first call and
  sets e's y to it at every call), `d.set_x(4.0)`, `Wait(0.2)` (test_bake_faithful.py's `_instant_and_call(edit_first=
  False)` with a dot); `rows[k]`, before frame k is drawn, is `[d's x, e's y]`;
- move_to_once: dots d (its dt updater shifts it right by dt) and e, both at the origin; `Wait(0.2)`,
  `e.move_to(RIGHT)`, `Wait(0.2)`; `rows[k]` is `[e's x]`."""

import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # the release's venv runs this with -I
from _ce_plays import recording  # noqa: E402

FPS = 10


def _scenes():
    from manim import RIGHT, Dot, Mobject, Scene, VMobject

    calls = ((Mobject, "set_x"), (Mobject, "move_to"), (VMobject, "set_fill"))

    def shift_right(m, dt):
        m.shift(RIGHT * dt)

    def framed(scene, read, rows):
        real = scene.renderer.render

        def render(s, time, moving):
            rows.append(read())
            real(s, time, moving)

        scene.renderer.render = render

    def set_fill_once(v):
        class SetFillOnce(Scene):
            def construct(self):
                d, m = Dot(), Dot()
                self.out = []
                m.add_updater(lambda mob, dt: self.out.append([float(dt), float(d.get_fill_opacity())]))
                self.add(d, m)
                self.wait(1)
                d.set_fill(opacity=v)
                self.wait(0.1)
                self.wait(0.5)

        return SetFillOnce, "calls"

    class SetXOnce(Scene):
        def construct(self):
            d, e = Dot(), Dot([1.0, 0.0, 0.0])
            d.add_updater(shift_right)
            cache, self.out = [], []

            def follow(m, dt):
                if not cache:
                    cache.append(float(d.get_x()))
                m.set_y(cache[0])

            self.add(d, e)
            framed(self, lambda: [float(d.get_x()), float(e.get_y())], self.out)
            self.wait(0.2)
            d.remove_updater(shift_right)
            self.wait(0.1)
            e.add_updater(follow, call_updater=True)
            d.set_x(4.0)
            self.wait(0.2)

    class MoveToOnce(Scene):
        def construct(self):
            d, e = Dot(), Dot()
            d.add_updater(shift_right)
            self.out = []
            self.add(d, e)
            framed(self, lambda: [float(e.get_x())], self.out)
            self.wait(0.2)
            e.move_to(RIGHT)
            self.wait(0.2)

    return calls, [("set_fill_once_02", *set_fill_once(0.2)), ("set_fill_once_05", *set_fill_once(0.5)),
                   ("set_fill_once_09", *set_fill_once(0.9)), ("set_x_once", SetXOnce, "rows"),
                   ("move_to_once", MoveToOnce, "rows")]


if __name__ == "__main__":
    import manim
    from manim import tempconfig

    calls, scenes = _scenes()
    for name, cls, field in scenes:
        if sys.argv[1:] and name not in sys.argv[1:]:  # the scenes named, if any
            continue
        with tempfile.TemporaryDirectory() as media, tempconfig({
                "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
                "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
            s = cls()
            with recording(s, calls) as plays:
                s.render()
        print(json.dumps({"scene": name, "release": manim.__version__, "fps": FPS, field: s.out, "plays": plays}))
