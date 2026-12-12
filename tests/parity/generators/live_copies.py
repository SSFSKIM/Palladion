"""Golden: the table of live copies (C3 V10 records it; its rows, keys and record are V5's,
for the emitter's count of how many times Manim calls an updater per frame and at a play's
edges, `AD13`). Runs under the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/live_copies.py [--check]

One row is one animation class, where it stands (`top`; `group`, a member of an
`AnimationGroup` beside a `FadeIn` of an unrelated dot; `lagged`, the same in a
`LaggedStart`; `succession`, the same in a `Succession`; `introducer_in_group`, an
introducer member of an `AnimationGroup` with its object off the scene first) and a
variant, played through a real Scene (`_scene_loop.py`'s settings, 10 fps, the play's
`run_time=1`). The fixture: a Square `sq`, a Square `other`, a Dot `lab`, a ValueTracker `t`
advanced by its own updater (`t.increment_value(dt)`), and on `sq` five updaters, each
logging every call as (phase, frame, role, dt):

- A1 `m.shift(RIGHT * dt)` (its argument, incremental); A2 a closure counter (no dt);
- C1 closure state `s += dt`; C2 `sq.shift(UP * dt)` (the captured animated object);
- C3 `other.shift(UP * dt)` and `lab.set_x(sq.get_x())` (captured other objects).

The phase is where the release made the call, read from the call's stack: `frame`
(`Scene.update_to_time`), `resume` (`Mobject.resume_updating`), `finish`
(`Animation.finish`, outside a resume), `after_loop` (`Scene.play_internal`'s
`update_mobjects(0)`), `wait_entry` (`Scene.compile_animation_data`'s `update_mobjects(0)`
before a wait), else `other:<function>`. The role is, for a call an animation leaf makes on one of its
copies (its `update_mobjects`, read off the stack), the attribute of that leaf that holds the
object, with the index path inside it where it is a family member (`starting_mobject`,
`target_copy`, `outline`, `starting_mobject[0]`); for any other call, `self` when the object
is `sq` and `scene:<class>` otherwise. The object an animation's role names is usually a
hidden copy, but not always: `TransformFromCopy(sq, ...)` holds `sq` itself as its
`target_mobject` (the release passes its arguments swapped to `Transform`), so in those rows a
`target_mobject` call runs the square's own updaters a second time each frame, beside the
scene's `self` call. Each call also holds `is_sq`, whether its object is `sq` itself (by
identity, `m is sq`), so a reader tells a second call on the square from a call on a copy
without inferring it from the role.

The golden is `goldens/live_copies.json`: `_golden.write`'s document, whose `cases` are the
rows' records (V5's JSONL lines, one per case). Each record holds `row`, `release`, `fps`,
`run_time`, `frames`, `calls`, `drawn` (at each frame's end) and `after` (once the play has
returned), and `changed` where the fixture had to change for the class (stated, not
dropped). A row of two plays (`boundary`) has a list of each per play and a `play` on
each call.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from manim import DOWN, ORIGIN, PI, RIGHT, UP  # noqa: E402
from _golden import write  # noqa: E402
from _scene_loop import _leaves, _settle  # noqa: E402

FPS = 10
PHASES = (("update_to_time", "frame"), ("resume_updating", "resume"), ("finish", "finish"),
          ("play_internal", "after_loop"), ("compile_animation_data", "wait_entry"))
ROLES = ("starting_mobject", "target_mobject", "target_copy", "mobject")
INTRODUCERS = ("FadeIn", "Create", "Write", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "GrowArrow")


def path_in(root, m, prefix=""):
    """The index path of `m` in `root`'s submobject tree (`[0]`, `[1][0]`), or None."""
    if root is m:
        return prefix
    for i, sub in enumerate(getattr(root, "submobjects", [])):
        p = path_in(sub, m, f"{prefix}[{i}]")
        if p is not None:
            return p
    return None


def holder(a, m) -> str | None:
    """The attribute of animation `a` that holds `m`, the standard roles first."""
    names = [r for r in ROLES if r in vars(a)] + sorted(k for k in vars(a) if k not in ROLES)
    for k in names:
        v = vars(a).get(k)
        if isinstance(v, manim.Mobject):
            p = path_in(v, m)
            if p is not None:
                return k + p
    return None


class Log:
    def __init__(self):
        self.calls, self.scene, self.sq, self.frame, self.play, self.multi = [], None, None, -1, 0, False

    def phase(self) -> str:
        f = sys._getframe(2)
        while f is not None:
            name = f.f_code.co_name
            for fn, ph in PHASES:
                if name == fn:
                    return ph
            if name in ("construct", "render"):
                break
            f = f.f_back
        return "other:" + sys._getframe(3).f_code.co_name

    def caller(self):
        """The animation leaf whose `update_mobjects` made the call, or None (the scene's own
        update, a resume, a wait's entry)."""
        f = sys._getframe(3)
        while f is not None:
            if f.f_code.co_name == "update_mobjects":
                a = f.f_locals.get("self")
                if isinstance(a, manim.Animation) and not isinstance(a, manim.AnimationGroup):
                    return a
            if f.f_code.co_name in ("construct", "render"):
                return None
            f = f.f_back
        return None

    def role(self, m) -> str:
        """For a call an animation makes on one of its copies, the attribute of that animation that
        holds the object, with the index path inside it where the object is a family member
        (`outline`, `starting_mobject[0]`); for any other call, `self` (the square) or
        `scene:<class>`."""
        a = self.caller()
        if a is not None:
            held = holder(a, m)
            if held:
                return held
            return f"animation:{type(m).__name__}"
        return "self" if m is self.sq else f"scene:{type(m).__name__}"
    def note(self, name, m, dt):
        self.calls.append({"updater": name, "phase": self.phase(), "frame": self.frame, "role": self.role(m),
                           "is_sq": m is self.sq, "dt": float(dt), **({"play": self.play} if self.multi else {})})


def fixture(log: Log, sq, only_a2=False, tracker_updater=True):
    other = manim.Square(side_length=0.5).shift(DOWN * 2)
    lab = manim.Dot().shift(UP * 2)
    t = manim.ValueTracker(0.0)
    if tracker_updater:
        t.add_updater(lambda m, dt: m.increment_value(dt))
    st = {"n": 0, "s": 0.0}

    def A1(m, dt):
        log.note("A1", m, dt)
        m.shift(RIGHT * dt)

    def A2(m):
        log.note("A2", m, 0.0)
        st["n"] += 1

    def C1(m, dt):
        log.note("C1", m, dt)
        st["s"] += dt

    def C2(m, dt):
        log.note("C2", m, dt)
        sq.shift(UP * dt)

    def C3(m, dt):
        log.note("C3", m, dt)
        other.shift(UP * dt)
        lab.set_x(sq.get_x())

    for f in ((A2,) if only_a2 else (A1, A2, C1, C2, C3)):
        sq.add_updater(f)
    return {"sq": sq, "other": other, "lab": lab, "t": t, "st": st, "C1": C1}


def animation(cls: str, sq):
    """The row's animation of `sq`, and what had to change for it (None when nothing did)."""
    simple = {"FadeIn", "FadeOut", "Indicate", "Create", "Write", "GrowFromCenter", "FocusOn"}
    if cls in simple:
        return getattr(manim, cls)(sq), ("FocusOn animates a Dot of its own at the square's centre; the square is not "
                                         "its object" if cls == "FocusOn" else None)
    if cls == "animate.shift":
        return sq.animate.shift(UP), None
    if cls == "UpdateFromAlphaFunc":
        return manim.UpdateFromAlphaFunc(sq, lambda m, a: m.set_stroke(width=4 * (1 + a))), None
    if cls == "UpdateFromFunc":
        return manim.UpdateFromFunc(sq, lambda m: m.set_stroke(width=6)), None
    if cls == "Transform:given":
        return manim.Transform(sq, manim.Circle()), None
    if cls == "Transform:at_line":
        return manim.Transform(sq, sq.copy().shift(UP)), None
    if cls == "ReplacementTransform":
        return manim.ReplacementTransform(sq, manim.Circle()), None
    if cls == "TransformFromCopy":
        return manim.TransformFromCopy(sq, manim.Circle()), None
    if cls == "FadeTransform":
        return manim.FadeTransform(sq, manim.Circle()), None
    if cls == "GrowFromEdge":
        return manim.GrowFromEdge(sq, DOWN), None
    if cls == "GrowFromPoint":
        return manim.GrowFromPoint(sq, ORIGIN), None
    if cls == "GrowArrow":
        return manim.GrowArrow(sq), "the fixture's object is an Arrow (from (-1, 0) to (1, 0)) in place of the square"
    if cls == "ShowPassingFlash":
        flash = sq.copy()  # carries the square's updaters
        return manim.ShowPassingFlash(flash), "the flash is sq.copy(), which carries the square's updaters"
    if cls == "MoveToTarget":
        sq.generate_target()
        sq.target.shift(UP)
        return manim.MoveToTarget(sq), None
    if cls == "Rotate":
        return manim.Rotate(sq, PI / 2), None
    raise ValueError(cls)


CLASSES = ("FadeIn", "FadeOut", "Indicate", "animate.shift", "UpdateFromAlphaFunc", "UpdateFromFunc",
           "Transform:given", "Transform:at_line", "ReplacementTransform", "TransformFromCopy", "FadeTransform",
           "Create", "Write", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "GrowArrow", "ShowPassingFlash",
           "FocusOn", "MoveToTarget", "Rotate")


def run_row(row: dict) -> dict:
    log = Log()
    log.multi = row["variant"] == "boundary"
    out = {"row": row, "release": "manim 0.20.1", "fps": FPS}
    cls, placement, variant = row["class"], row["placement"], row["variant"]

    class Loop(manim.Scene):
        def construct(self):
            log.scene = self
            sq = (manim.Arrow(LEFT_ARROW, RIGHT_ARROW, buff=0) if cls == "GrowArrow" else manim.Square(side_length=1.0))
            log.sq = sq
            fx = fixture(log, sq, only_a2=(variant == "static_wait"), tracker_updater=(variant != "static_wait"))
            self.fx = fx
            on_scene = placement != "introducer_in_group" and not (cls in INTRODUCERS and placement == "top"
                                                                    and variant != "on_scene")
            if variant != "static_wait":
                self.add(fx["t"], fx["other"], fx["lab"])
            if on_scene:
                self.add(sq)
            plays = []
            if variant == "two_carriers":
                sq2 = manim.Square(side_length=0.5).shift(LEFT_ARROW)
                sq2.add_updater(fx["C1"])
                self.add(sq2)
                plays.append(([manim.FadeOut(sq), manim.FadeOut(sq2)],
                              "a second carrier, sq2, a Square carrying only the fixture's C1 function object"))
            elif variant in ("static_wait", "nonstatic_wait"):
                plays.append(([manim.Wait(1)], "sq carries only A2, and the tracker, other and lab are left out (the "
                              "five-updater fixture would make the wait non-static)" if variant == "static_wait" else None))
            elif variant == "boundary":
                a, ch = animation(cls, sq)
                plays.append(([a], ch))
                plays.append((None, None))  # the second, of the same class, built when its play starts
            else:
                a, ch = animation(cls, sq)
                if placement == "top":
                    group = a
                else:
                    dot = manim.Dot().shift(LEFT_ARROW + DOWN)
                    kind = {"group": manim.AnimationGroup, "introducer_in_group": manim.AnimationGroup,
                            "lagged": manim.LaggedStart, "succession": manim.Succession}[placement]
                    group = kind(a, manim.FadeIn(dot))
                plays.append(([group], ch))
            runs = []
            for k, (anims, ch) in enumerate(plays):
                if anims is None:
                    anims = [animation(cls, sq)[0]]
                log.play, log.frame = k, -1
                self._drawn = {"sq": [], "other_y": [], "lab_x": [], "t": [], "st_n": [], "st_s": []}
                self.play(*anims, run_time=1)
                runs.append({"frames": log.frame + 1, "drawn": self._drawn, "after": self.state(), "changed": ch})
            out["runs"] = runs

        def state(self):
            fx = self.fx
            return {"sq": [float(fx["sq"].get_x()), float(fx["sq"].get_y())], "other_y": float(fx["other"].get_y()),
                    "lab_x": float(fx["lab"].get_x()), "t": float(fx["t"].get_value()), "st_n": fx["st"]["n"],
                    "st_s": float(fx["st"]["s"])}

        def update_to_time(self, t):
            log.frame += 1
            super().update_to_time(t)
            s = self.state()
            for k, v in s.items():
                self._drawn[k].append(v)

    with tempfile.TemporaryDirectory() as media:
        _settle(media)
        manim.config.frame_rate = FPS
        Loop().render()
    runs = out.pop("runs")
    out["run_time"] = 1.0
    out["calls"] = log.calls
    if len(runs) == 1:
        out.update(frames=runs[0]["frames"], drawn=runs[0]["drawn"], after=runs[0]["after"])
        if runs[0]["changed"]:
            out["changed"] = runs[0]["changed"]
    else:
        out.update(frames=[r["frames"] for r in runs], drawn=[r["drawn"] for r in runs],
                   after=[r["after"] for r in runs])
        if runs[0]["changed"]:
            out["changed"] = runs[0]["changed"]
    return out


LEFT_ARROW, RIGHT_ARROW = np.array([-1.0, 0.0, 0.0]), np.array([1.0, 0.0, 0.0])


def rows() -> list:
    out = []
    for cls in CLASSES:
        for placement in ("top", "group", "lagged", "succession"):
            out.append({"class": cls, "placement": placement, "variant": "default"})
        if cls in INTRODUCERS:
            out.append({"class": cls, "placement": "introducer_in_group", "variant": "default"})
    out.append({"class": "FadeOut", "placement": "top", "variant": "two_carriers"})
    out.append({"class": "Wait", "placement": "top", "variant": "static_wait"})
    out.append({"class": "Wait", "placement": "top", "variant": "nonstatic_wait"})
    out.append({"class": "Indicate", "placement": "top", "variant": "boundary"})
    return out


def c1_per_frame(rec) -> list:
    n = [0] * rec["frames"]
    for c in rec["calls"]:
        if c["updater"] == "C1" and c["phase"] == "frame" and c["frame"] >= 0:
            n[c["frame"]] += 1
    return n


# C3's check rows: a state function's calls a frame at top level
CHECKS = {"Create": 1, "animate.shift": 3, "FadeOut": 3, "Indicate": 3, "FadeIn": 2}


def anim_roles(rec, frame=5) -> list:
    """The roles of the closure-state updater C1's calls made by an animation in one frame."""
    return sorted(c["role"] for c in rec["calls"] if c["updater"] == "C1" and c["phase"] == "frame"
                  and c["frame"] == frame and c["role"] != "self" and not c["role"].startswith("scene:"))


# stated before the table was regenerated with roles by holder (the review of 2026-12-11)
ROLE_CHECKS = {"Write": lambda r: len(anim_roles(r)) == 2,
               "FadeTransform": lambda r: len(anim_roles(r)) == 2,
               "TransformFromCopy": lambda r: "target_mobject" in anim_roles(r)
               and any(c["role"] == "self" for c in r["calls"] if c["updater"] == "C1" and c["frame"] == 5)}


def is_sq_ok(rec, c) -> bool:
    """Stated before the table was regenerated with `is_sq`: true on the scene's `self` calls and on
    TransformFromCopy's `target_mobject` calls, false on every other animation's copy roles and on
    `scene:<class>` calls."""
    if c["role"] == "self" or (rec["row"]["class"] == "TransformFromCopy" and c["role"] == "target_mobject"):
        return c["is_sq"] is True
    return c["is_sq"] is False


def check(records) -> None:
    for rec in records:
        row = rec["row"]
        if row["placement"] == "top" and row["variant"] == "default" and row["class"] in CHECKS:
            n = c1_per_frame(rec)
            want = CHECKS[row["class"]]
            if any(k != want for k in n[1:]):
                sys.exit(f"{row}: C1 ran {n} times a frame, not {want}")
        if row["placement"] == "top" and row["variant"] == "default" and row["class"] in ROLE_CHECKS:
            if not ROLE_CHECKS[row["class"]](rec):
                sys.exit(f"{row}: the animation's C1 calls at frame 5 have roles {anim_roles(rec)}")
        odd = sorted({(c["role"], c["is_sq"]) for c in rec["calls"] if not is_sq_ok(rec, c)})
        if odd:
            sys.exit(f"{row}: is_sq differs from the stated check on roles {odd}")
        bad = [c["role"] for c in rec["calls"] if c["role"].startswith("animation:")]
        if bad:
            sys.exit(f"{row}: an animation's call on an object it does not hold: {bad[:3]}")


if __name__ == "__main__":
    records = [run_row(r) for r in rows()]
    check(records)
    if "--check" in sys.argv:
        print(f"{len(records)} rows; the check rows agree")
    else:
        out = write("live_copies", records, __file__)
        print(f"{out.name}: {len(records)} rows, {out.stat().st_size} bytes")
