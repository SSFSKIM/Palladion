"""The release's records of the holds and grouped fades the bake plays (C3's whole-scene rule: in a scene with a
baked updater every play is one a release record ran, whole). Runs under the pinned release's venv only, on
palladion-cpu:

    ~/c1/c3-v10-suspension/env/bin/python -I tests/parity/generators/m1b_release_holds.py

which prints one JSON line per scene, each with `plays`, what the release played and called as it ran the scene,
read off its own objects (tests/parity/generators/_ce_plays.py), and what it drew at each frame (`rows`, read
before the frame is drawn):

- the release-parity cases the bake's hold tests build (tests/parity/generators/_release_parity.py, run by its own
  `_run`, whose rows are the release_parity goldens' for the same case): `floor_cases(("step",))` and
  `floor_cases(("argument",))` at indices 0 and 1, `back_to_back_cases()` at 0, 1 and 10 to 14; `rows[k]` is
  `[value, y's centre x]` as that module gives it;
- counter: a dot whose updater counts its calls and shifts it right by `n / 100 + dt`, through `Wait(0.3)`,
  `AnimationGroup(Wait(0.5), group=d)` and `Wait(0.5)`; `rows[k]` is `[d's centre x]`;
- group_plain, group_shift, group_member, group_member_lead: dots a at (-1, 0, 0) and b at (1, 0, 0) in
  `VGroup(a, b)`, a dot d at (0, -2, 0) on the scene, and `step(m, dt)` shifting m by 0.125 right where dt > 0,
  attached to a (member) or called on a by d's updater (plain, shift); `FadeOut(g, rate_func=linear, run_time=0.5)`
  with g on the scene (plain), else `FadeIn(g, shift=2 * RIGHT, rate_func=linear, run_time=0.5)`, played beside
  `Create(Line(ORIGIN, UP), run_time=0.5)` (`self.play(fade, create)`), or after it (member_lead:
  `self.play(create)`, then `self.play(fade)`), then `self.wait(0.3)`; `rows[k]` is `[a's centre x, b's centre x,
  a's fill opacity, b's fill opacity, a in the scene's family, b in the scene's family]`;
- add_timed: a dot whose updater sets its x to 3, never on the scene's list until `Add(d, run_time=1)` plays after a
  one-second wait and the updater's removal (test_bake_faithful.py's scene); `rows[k]` is `[d's centre x, d on the
  scene's list]`."""

import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # the release's venv runs this with -I
import _release_parity as rp  # noqa: E402
from _ce_plays import recording  # noqa: E402

FPS = 10


def _recorded(run):
    """`run()` with each scene it renders recorded: `(its result, the plays)`."""
    from manim import Scene

    plays, real = [], Scene.render

    def render(self, *a, **k):
        with recording(self) as got:
            out = real(self, *a, **k)
        plays.extend(got)
        return out

    Scene.render = render
    try:
        return run(), plays
    finally:
        Scene.render = real


def _framed(scene, read, rows):
    """`read()` appended to `rows` before each frame `scene` draws."""
    real = scene.renderer.render

    def render(s, time, moving):
        rows.append(read())
        real(s, time, moving)

    scene.renderer.render = render


def _counter():
    from manim import RIGHT, AnimationGroup, Dot, Scene, Wait

    rows = []

    class Counter(Scene):
        def construct(self):
            d = Dot()
            d.n = 0

            def step(m, dt):
                m.n += 1
                m.shift(RIGHT * (m.n / 100 + dt))

            d.add_updater(step)
            self.add(d)
            _framed(self, lambda: [float(d.get_x())], rows)
            self.wait(0.3)
            self.play(AnimationGroup(Wait(0.5), group=d))
            self.wait(0.5)

    _render(Counter)
    return rows


def _group(name, lead=False):
    from manim import DOWN, LEFT, ORIGIN, RIGHT, UP, Create, Dot, FadeIn, FadeOut, Line, Scene, VGroup, linear

    rows = []

    class Group(Scene):
        def construct(self):
            a, b, d = Dot(LEFT), Dot(RIGHT), Dot(2 * DOWN)
            g = VGroup(a, b)

            def step(m, dt):
                if dt > 0:
                    m.shift(0.125 * RIGHT)

            if name == "member":
                a.add_updater(step)
            else:
                d.add_updater(lambda m, dt: step(a, dt))
            entering = name in ("shift", "member")
            self.add(d)
            if not entering:
                self.add(g)
            fade = FadeIn(g, shift=2 * RIGHT, rate_func=linear, run_time=0.5) if entering else \
                FadeOut(g, rate_func=linear, run_time=0.5)
            create = Create(Line(ORIGIN, UP), run_time=0.5)
            family = self.get_mobject_family_members
            _framed(self, lambda: [float(a.get_x()), float(b.get_x()), float(a.get_fill_opacity()),
                                   float(b.get_fill_opacity()), a in family(), b in family()], rows)
            if lead:
                self.play(create)
                self.play(fade)
            else:
                self.play(fade, create)
            self.wait(0.3)

    _render(Group)
    return rows


def _add_timed():
    from manim import Add, Dot, Scene

    rows = []

    class AddTimed(Scene):
        def construct(self):
            d = Dot()

            def to_three(m):
                m.set_x(3.0)

            d.add_updater(to_three)
            _framed(self, lambda: [float(d.get_x()), d in self.mobjects], rows)
            self.wait(1)
            d.remove_updater(to_three)
            self.play(Add(d, run_time=1))

    _render(AddTimed)
    return rows


def _render(cls):
    from manim import tempconfig

    with tempfile.TemporaryDirectory() as media, tempconfig({
            "frame_rate": FPS, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
            "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        cls().render()


def cases():
    """`(name, case)` of each release-parity case recorded, by the grid's own name."""
    step, argument, b2b = rp.floor_cases(("step",)), rp.floor_cases(("argument",)), rp.back_to_back_cases()
    return [step[0], step[1], argument[0], argument[1], *(b2b[i] for i in (0, 1, 10, 11, 12, 13, 14))]


if __name__ == "__main__":
    import manim

    for c in cases():
        (rows, marks, _calls, flags, events), plays = _recorded(lambda c=c: rp._run(c))
        print(json.dumps({"scene": c["name"], "release": manim.__version__, "fps": FPS, "rows": rows, "marks": marks,
                          "flags": flags, "flag_events": events, "plays": plays}))
    for name, run in (("counter", _counter), ("group_plain", lambda: _group("plain")),
                      ("group_shift", lambda: _group("shift")), ("group_member", lambda: _group("member")),
                      ("group_member_lead", lambda: _group("member", lead=True)), ("add_timed", _add_timed)):
        rows, plays = _recorded(run)
        print(json.dumps({"scene": name, "release": manim.__version__, "fps": FPS, "rows": rows, "plays": plays}))
