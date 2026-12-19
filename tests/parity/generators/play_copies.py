"""Golden: what a play draws when its object follows something (C3 V5's copies class). Runs
under the pinned release's venv, never in a test:

    <the pinned 0.20.1 venv>/bin/python -I tests/parity/generators/play_copies.py [--check]

It writes `play_copies.json`, `play_copies_keywords.json` and `play_copies_subjects.json` (`FILES`).

Manim draws most plays from copies of their object, and a copy carries its object's updaters
and suspended flag as they stood when it was made. Each case plays one play of one second at
30 fps through a real Scene (`_scene_loop`'s settings) and records, after the release's own
`update_to_time` of the play's middle frame (j = 15, alpha 0.5), the square's centre and its
fill and stroke opacity (`probe`), or a line's start and end.

Two families of cases:

- `consumption`: per Manim class, the square `sq` follows a dot with `sq.always.move_to(dot)`
  (its place) and a tracker with `sq.add_updater(lambda m: m.set_opacity(t.get_value()),
  call_updater=True)` (its paint, the SDK's `sq.always.set_opacity(t.live.get_value())`),
  while the same play moves the dot right by 2 and the tracker from 0.8 to 0.1; once with the
  copies born live (`live`), once with `sq.suspend_updating()` before the play (`held`). A
  channel whose middle value differs between the two is one the class's interpolation reads
  from a live copy: the table `animation/copies.py` `CONSUMES` is pinned by
  `python/palladion/animation/tests/test_play_copies.py` against these rows.
- `cases`: the scenes of the copies class's findings that build, and the remedies of those it
  refuses, as written in that test (`SuspendUpdating(obj)` before the play is Manim's
  `obj.suspend_updating()` there, `ResumeUpdating(obj)` after it `obj.resume_updating()`).
- `frames`: per frame, live and held (the carrier suspended before the play), the cases of the
  narrowing and of the census (`NARROWING`, `CENSUS`), and, over a play and the wait after it,
  owner scenes' shapes (`AFTER`), where a row records what the release raised in place of
  frames it could not draw.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from manim import BLUE, DOWN, LEFT, ORIGIN, PI, RED, RIGHT, UP, config  # noqa: E402

FPS, MID = 30, 15


def _settle(media: str) -> None:
    config.dry_run, config.disable_caching, config.media_dir = True, True, media
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 64, 36, FPS


def run(setup, plays, probe) -> list:
    """Plays `setup(scene) -> objs`, then each of `plays(objs) -> [(before, animations, after)]`
    in turn (`before` and `after` callables run between plays; `animations` a callable making
    them after `before`, as a script writes the play's line after it), and returns
    `probe(objs)` read after the release's `update_to_time` of the middle frame of the last
    play."""
    got: dict = {}

    class Loop(manim.Scene):
        reading = False

        def update_to_time(self, t):
            super().update_to_time(t)
            if self.reading:
                got.setdefault("frames", []).append(probe(self.objs))

        def construct(self):
            self.objs = setup(self)
            steps = plays(self.objs)
            for i, (before, anims, after) in enumerate(steps):
                if before is not None:
                    before()
                self.reading = i == len(steps) - 1
                self.play(*anims(), run_time=1)
                self.reading = False
                if after is not None:
                    after()

    Loop().render()
    return [float(v) for v in got["frames"][MID]]


def run_each(setup, plays, probe) -> list:
    """As `run`, every play's middle frame in turn, then once the last play has returned (its
    finish and the resume of updaters done: what the next frame shows)."""
    got: list = []

    class Loop(manim.Scene):
        frame_k = -10 ** 9  # counted from each play's first frame

        def update_to_time(self, t):
            super().update_to_time(t)
            self.frame_k += 1
            if self.frame_k == MID:
                got.append(probe(self.objs))

        def construct(self):
            self.objs = setup(self)
            for before, anims, after in plays(self.objs):
                if before is not None:
                    before()
                self.frame_k = -1
                self.play(*anims(), run_time=1)
                if after is not None:
                    after()
            got.append(probe(self.objs))

    Loop().render()
    return [[float(v) for v in g] for g in got]


def run_frames(setup, plays, watch, own_times: bool = False, every: bool = False, played: list | None = None) -> list:
    """As `run`, every frame of the last play (after the release's `update_to_time` of
    frame j, j = 0 .. 29) and once it has returned (frame 30, what the next frame shows):
    per frame, for each name in `watch`, `frame_record` of that object. With `own_times`,
    the play's animations keep their own run times (no `run_time=1` on the play); with
    `every`, every play's frames, in order, each play's once it has returned among them.
    With `played`, the `descriptor` of each animation the release begins in the plays read
    is appended to it."""
    got: list = []

    class Loop(manim.Scene):
        reading = False

        def begin_animations(self):
            if self.reading and played is not None:
                played.extend(descriptor(a) for a in self.animations)
            super().begin_animations()

        def update_to_time(self, t):
            super().update_to_time(t)
            if self.reading:
                got.append([frame_record(self, self.objs[k]) for k in watch])

        def construct(self):
            self.objs = setup(self)
            steps = plays(self.objs)
            for i, (before, anims, after) in enumerate(steps):
                if before is not None:
                    before()
                self.reading = every or i == len(steps) - 1
                self.play(*anims(), **({} if own_times else {"run_time": 1}))
                if self.reading:
                    got.append([frame_record(self, self.objs[k]) for k in watch])
                self.reading = False
                if after is not None:
                    after()

    Loop().render()
    return got


def descriptor(anim) -> dict:
    """What the release plays, read off the animation `Scene.begin_animations` is about to begin
    (`animation/copies.py`'s admissions are checked against these in `test_play_copies.py`): its
    class, its subject's and target's trees (`tree`), and the keywords of Manim's `Animation` the
    copies' admission reads (the rate by name)."""
    target = getattr(anim, "target_mobject", None)
    return {"class": type(anim).__name__, "subject": tree(anim.mobject),
            **({"target": tree(target)} if target is not None else {}), **_keywords(anim)}


def tree(mob) -> list:
    """A mobject's class and its members' trees, in order: `[class, [member trees]]`."""
    return [type(mob).__name__, [tree(m) for m in mob.submobjects]]


def _keywords(anim) -> dict:
    return {"rate_func": anim.rate_func.__name__, "lag_ratio": float(anim.lag_ratio),
            **{k: bool(getattr(anim, k)) for k in ("reverse_rate_function", "suspend_mobject_updating", "remover",
                                                   "introducer")}}


def frame_record(scene, mob) -> list:
    """An object as drawn: the box of its family's points (x min, y min, x max, y max), the
    paint of its first member with points (fill RGBA, stroke RGBA, stroke width), whether it
    is in the scene's family, and how many of its members have points."""
    members = mob.family_members_with_points()
    pts = np.concatenate([m.points for m in members]) if members else np.zeros((1, 3))
    first = members[0] if members else mob
    if not isinstance(first, manim.VMobject):  # nothing drawn, no paint (a ValueTracker): zeros
        style = [0.0] * 9
    else:
        fill, stroke = manim.utils.color.ManimColor(first.get_fill_color()), \
            manim.utils.color.ManimColor(first.get_stroke_color())
        style = [*fill.to_rgb(), float(first.get_fill_opacity()), *stroke.to_rgb(),
                 float(first.get_stroke_opacity()), float(first.get_stroke_width())]
    present = mob in scene.get_mobject_family_members()
    return [[float(v) for v in (*pts[:, 0:2].min(axis=0), *pts[:, 0:2].max(axis=0))], [float(v) for v in style],
            bool(present), len(members)]


def square_probe(o) -> list:
    sq = o["sq"]
    c = sq.get_center()
    return [c[0], c[1], sq.get_fill_opacity(), sq.get_stroke_opacity()]


# -- consumption: one row per class ----------------------------------------------------------

def _follower(scene, shape=None):
    sq = manim.Square(0.5) if shape is None else shape()
    sq.set_fill(manim.WHITE, opacity=0.8)
    sq.set_stroke(opacity=0.8)
    dot = manim.Dot(LEFT * 2)
    t = manim.ValueTracker(0.8)
    sq.always.move_to(dot)
    sq.add_updater(lambda m: m.set_opacity(t.get_value()), call_updater=True)
    return {"sq": sq, "dot": dot, "t": t}


CLASSES = {
    "_MethodAnimation": lambda sq: sq.animate.scale(1.5),
    "Indicate": lambda sq: manim.Indicate(sq),
    "Rotate": lambda sq: manim.Rotate(sq, angle=PI / 2, about_point=LEFT),
    "FadeIn": lambda sq: manim.FadeIn(sq, shift=UP),
    "FadeOut": lambda sq: manim.FadeOut(sq, shift=UP),
    "GrowFromCenter": lambda sq: manim.GrowFromCenter(sq),
    "Create": lambda sq: manim.Create(sq),
    "Uncreate": lambda sq: manim.Uncreate(sq),
    "Write": lambda sq: manim.Write(sq),
    "DrawBorderThenFill": lambda sq: manim.DrawBorderThenFill(sq),
    "Homotopy": lambda sq: manim.Homotopy(lambda x, y, z, t: (x + 0.4 * t * y, y, z), sq),
    "ApplyWave": lambda sq: manim.ApplyWave(sq),
    "Wiggle": lambda sq: manim.Wiggle(sq),
    "Rotating": lambda sq: manim.Rotating(sq, angle=PI, about_point=LEFT, run_time=1),
    "ApplyPointwiseFunction": lambda sq: manim.ApplyPointwiseFunction(lambda p: p + RIGHT, sq),
    "ApplyMatrix": lambda sq: manim.ApplyMatrix([[1.0, 0.4], [0.0, 1.0]], sq),
    "FadeToColor": lambda sq: manim.FadeToColor(sq, RED),
    "ScaleInPlace": lambda sq: manim.ScaleInPlace(sq, 1.5),
    "MoveAlongPath": lambda sq: manim.MoveAlongPath(sq, manim.Line(LEFT, RIGHT + UP)),
    # the plain-rule wave: every other class the model has a row for, so each is placed by its CE row
    "Animation": lambda sq: manim.Animation(sq),
    "Add": lambda sq: manim.Add(sq),
    "Transform": lambda sq: manim.Transform(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    "ReplacementTransform": lambda sq: manim.ReplacementTransform(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    # the square as the target, which Manim's TransformFromCopy animates (transform.py:310: `Transform(target,
    # source)`), from a copy of the circle: the square given as the source is copied and not drawn, so its own
    # follow is all the square probe would read (`w_transform_from_copy_place` plays that form)
    "TransformFromCopy": lambda sq: manim.TransformFromCopy(manim.Circle(radius=0.3).shift(RIGHT), sq),
    "ClockwiseTransform": lambda sq: manim.ClockwiseTransform(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    "CounterclockwiseTransform": lambda sq: manim.CounterclockwiseTransform(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    "GrowFromPoint": lambda sq: manim.GrowFromPoint(sq, LEFT),
    "GrowFromEdge": lambda sq: manim.GrowFromEdge(sq, DOWN),
    "SpinInFromNothing": lambda sq: manim.SpinInFromNothing(sq),
    "ShrinkToCenter": lambda sq: manim.ShrinkToCenter(sq),
    "ApplyComplexFunction": lambda sq: manim.ApplyComplexFunction(lambda z: z * 1j, sq),
    # (ApplyPointwiseFunctionToCenter has no row: 0.20.1's raises at construction, transform.py:536)
    "ComplexHomotopy": lambda sq: manim.ComplexHomotopy(lambda z, t: z + 0.4 * t, sq),
    # (nor SmoothedVectorizedHomotopy: 0.20.1's raises at its first frame, movement.py:118 names VMobject
    # without importing it)
    "PhaseFlow": lambda sq: manim.PhaseFlow(lambda p: np.array([1.0, 0.0, 0.0]), sq),
    "ShowPassingFlash": lambda sq: manim.ShowPassingFlash(sq),
    "Unwrite": lambda sq: manim.Unwrite(sq),
    "FocusOn": lambda sq: manim.FocusOn(sq),
    # the classes the model has a row for that were left without a CE row (V10's dry run)
    "GrowArrow": lambda sq: manim.GrowArrow(sq),
    "CyclicReplace": lambda sq: manim.CyclicReplace(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    "Swap": lambda sq: manim.Swap(sq, manim.Circle(radius=0.3).shift(RIGHT)),
    # (ShowIncreasingSubsets and ShowSubmobjectsOneByOne have none: a square has no members for them to show,
    # and over a group whose member follows its opacity the release runs that follow over the subsets' opacity,
    # `w_increasing_subsets_paint`, `w_one_by_one_paint`, which this build does not)
}
# the object a class's row plays on where a square is not one it takes
SHAPES = {"GrowArrow": lambda: manim.Arrow(LEFT * 0.5, RIGHT * 0.5, buff=0)}


def consumption(name: str, make) -> dict:
    from manim.animation.animation import prepare_animation

    # whether its begin leaves the square it is given suspended (`Animation.begin` does where its
    # `suspend_mobject_updating` says so; `Add`'s begin does nothing, `FocusOn` plays a Dot of its own)
    shape = SHAPES.get(name)
    given = manim.Square() if shape is None else shape()
    given.add_updater(lambda m: None)
    anim = prepare_animation(make(given))
    # the keywords of Manim's `Animation` the row is made with (`animation/copies.py` `PROVED`)
    params, played = _keywords(anim), [descriptor(anim)]
    anim.begin()
    out = {"class": name, "params": params, "played": played, "suspends": bool(given.updating_suspended)}
    for how in ("live", "held"):
        def setup(scene):
            o = _follower(scene, shape)
            scene.add(o["dot"], o["t"])
            if name != "FadeIn":
                scene.add(o["sq"])
            return o

        def plays(o, how=how):
            before = o["sq"].suspend_updating if how == "held" else None
            return [(before, lambda: [make(o["sq"]), o["dot"].animate.shift(RIGHT * 2),
                                      o["t"].animate.set_value(0.1)], None)]

        out[how] = run(setup, plays, square_probe)
    return out


# -- the findings' scenes that build, and the refused ones' remedies -----------------------

def _opacity_follower(scene, value=None):
    sq = manim.Square(0.5)
    t = manim.ValueTracker(0.8)
    if value is None:  # the SDK's `sq.always.set_opacity(t.live.get_value())`
        sq.add_updater(lambda m: m.set_opacity(t.get_value()), call_updater=True)
    else:
        sq.always.set_opacity(value)
    scene.add(sq, t)
    return {"sq": sq, "t": t}


def _suspended_around(o, key, anims):
    """`SuspendUpdating(o[key])`, the play (`anims()`, made after it), `ResumeUpdating(o[key])`."""
    return [(o[key].suspend_updating, anims, o[key].resume_updating)]


def _line_follower(scene):
    a, b = manim.Dot(LEFT), manim.Dot(RIGHT)
    line = manim.Line(LEFT, RIGHT)
    line.add_updater(lambda m: m.put_start_and_end_on([a.get_x(), a.get_y(), 0], [b.get_x(), b.get_y(), 0]),
                     call_updater=True)
    scene.add(a, b, line)
    return {"a": a, "b": b, "line": line}


def _line_probe(o) -> list:
    s, e = o["line"].get_start(), o["line"].get_end()
    return [s[0], s[1], e[0], e[1]]


def _group_follower(scene):
    a, b = manim.Square(0.5).shift(UP * 0.5), manim.Square(0.5).shift(UP * -0.5)
    dot = manim.Dot(ORIGIN)
    g = manim.VGroup(a, b)
    g.always.move_to(dot)
    scene.add(dot, g)
    return {"a": a, "b": b, "g": g, "dot": dot}


def _group_probe(o) -> list:
    return [o["a"].get_center()[1], o["b"].get_center()[1]]


def _mover(scene):
    sq = manim.Square(0.5)
    dot = manim.Dot(LEFT * 2)
    sq.always.move_to(dot)
    scene.add(dot, sq)
    return {"sq": sq, "dot": dot}


CASES = {
    # 7: an opacity follow under Create: the paint is the object's own, frozen at the begin
    "f7_create_opacity": (_opacity_follower, lambda o: [(None, lambda: [manim.Create(o["sq"]),
                                                              o["t"].animate.set_value(0.1)], None)], square_probe),
    # 13a: the updaters suspended or cleared on the handle before a fade: the copies carry none live
    "f13a_suspend_updating": (_opacity_follower, lambda o: [(o["sq"].suspend_updating, lambda: [
        manim.FadeOut(o["sq"]), o["t"].animate.set_value(0.1)], None)], square_probe),
    "f13a_clear_updaters": (_opacity_follower, lambda o: [(o["sq"].clear_updaters, lambda: [
        manim.FadeOut(o["sq"]), o["t"].animate.set_value(0.1)], None)], square_probe),
    # 13b: suspended, then a finished Indicate resumes it, then a fade: its copies are live (refused)
    "f13b_resumed": (_opacity_follower, lambda o: [
        (o["sq"].suspend_updating, lambda: [manim.Indicate(o["sq"])], None),
        (None, lambda: [manim.FadeOut(o["sq"]), o["t"].animate.set_value(0.1)], None)], square_probe),
    # 1 and 6, the remedy: an opacity follow under a fade, suspended around it
    "f6_remedy_fadeout": (_opacity_follower, lambda o: _suspended_around(o, "sq", lambda: [
        manim.FadeOut(o["sq"]), o["t"].animate.set_value(0.1)]), square_probe),
    "f1_remedy_constant": (lambda s: _opacity_follower(s, 0.8), lambda o: _suspended_around(o, "sq", lambda: [
        manim.FadeOut(o["sq"])]), square_probe),
    # 4a and 8, the remedy: a place follow under a shift and under Rotating
    "f4_remedy_shift": (_mover, lambda o: _suspended_around(o, "sq", lambda: [
        o["sq"].animate.shift(UP), o["dot"].animate.shift(RIGHT * 2)]), square_probe),
    "f8_remedy_rotating": (_mover, lambda o: _suspended_around(o, "sq", lambda: [
        manim.Rotating(o["sq"], angle=PI, about_point=LEFT, run_time=1)]), square_probe),
    # 11, the remedy: an introducer's Create in a group, suspended around it
    "f11_remedy_group_create": (_mover, lambda o: _suspended_around(o, "sq", lambda: [
        manim.AnimationGroup(manim.Create(o["sq"]), o["dot"].animate.shift(RIGHT * 2))]), square_probe),
    # 15: a group's follow, one member shifted (refused); the remedy suspends the group
    "f15_group": (_group_follower, lambda o: [(None, lambda: [o["a"].animate.shift(UP)], None)], _group_probe),
    "f15_remedy": (_group_follower, lambda o: _suspended_around(o, "g", lambda: [o["a"].animate.shift(UP)]),
                   _group_probe),
    # 17: a line whose points follow two dots, suspended while one dot moves
    "f17_points_held": (_line_follower, lambda o: _suspended_around(o, "line", lambda: [o["a"].animate.shift(UP)]),
                        _line_probe),
}


# a stopped follow's remedy (`SuspendUpdating(sq)` where `clear_updaters()` stood) with a later
# play on the square: held through the dot's move and its own play, resumed at that play's finish
EACH = {
    "stopped_remedy_later_play": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [o["dot"].animate.shift(RIGHT * 2)], None),
        (None, lambda: [o["sq"].animate.set_color(RED)], None)], square_probe),
}


# -- the narrowed boundary's release cases (C3's ruling): a follow on a play's copies is
# refused where (i) the play itself writes a channel the follow writes, or (ii) what the follow
# reads changes over the play; elsewhere the play's freeze is the release's frame. Each case on
# both sides of its predicate, every frame of the play recorded (`run_frames`).

def _next_to(scene):
    dot = manim.Dot(LEFT * 2)
    sq = manim.Square(0.5)
    sq.always.next_to(dot, UP)
    scene.add(dot, sq)
    return {"sq": sq, "dot": dot}


def _number(scene, shown: bool):
    """A number that follows a still tracker (the SDK's `DecimalNumber(t.live.get_value())`)."""
    t = manim.ValueTracker(2.5)
    d = manim.DecimalNumber(2.5, num_decimal_places=1)  # MathTex digits, as the SDK's (it sets no others)
    d.add_updater(lambda m: m.set_value(t.get_value()), call_updater=True)
    scene.add(t)
    if shown:
        scene.add(d)
    return {"d": d, "t": t}


def _target_follower(scene):
    """A square, and a circle that follows a still dot, the square's target (not on the scene)."""
    dot = manim.Dot(RIGHT * 2)
    sq = manim.Square(0.5).move_to(LEFT * 2)
    circ = manim.Circle(0.4)
    circ.always.next_to(dot, UP)
    scene.add(dot, sq)
    return {"sq": sq, "dot": dot, "circ": circ}


NARROWING = {
    # (i): the play writes paint, the follow place: admitted; the play writes place too: refused
    "n_i_admit_set_color": (_next_to, lambda o: [(None, lambda: [o["sq"].animate.set_color(RED)], None)], ["sq"], "sq"),
    "n_i_refuse_shift": (_next_to, lambda o: [(None, lambda: [o["sq"].animate.shift(RIGHT)], None)], ["sq"], "sq"),
    # (ii): what the follow reads is still over the play: admitted; it moves in the same play: refused
    "n_ii_admit_still": (_mover, lambda o: [(None, lambda: [o["sq"].animate.set_color(RED)], None)], ["sq"], "sq"),
    "n_ii_refuse_moving": (_mover, lambda o: [(None, lambda: [o["sq"].animate.set_color(RED),
                                                              o["dot"].animate.shift(RIGHT * 2)], None)], ["sq"],
                           "sq"),
    # (i) where the play's change is not in the copy the follow runs on: a reveal draws the
    # object from its starting copy, unchanged; a fade without a shift changes only paint;
    # Indicate's target carries its scale, which the follow places anew
    "n_i_create_still": (_next_to, lambda o: [(None, lambda: [manim.Create(o["sq"])], None)], ["sq"], "sq"),
    "n_i_fadeout_still": (_next_to, lambda o: [(None, lambda: [manim.FadeOut(o["sq"])], None)], ["sq"], "sq"),
    "n_i_indicate_still": (_next_to, lambda o: [(None, lambda: [manim.Indicate(o["sq"])], None)], ["sq"], "sq"),
    # a transform to the author's own target: its copies are the object's and that target's as they are
    "n_i_replace_given_still": (_next_to, lambda o: [(None, lambda: [manim.ReplacementTransform(
        o["sq"], manim.Circle(0.4).move_to(RIGHT * 2))], None)], ["sq"], "sq"),
    "n_i_replace_target_follows_still": (_target_follower, lambda o: [(None, lambda: [manim.ReplacementTransform(
        o["sq"], o["circ"])], None)], ["sq"], "circ"),
    # a number that follows a still value, under its own reveal or fade
    "n_num_fadein": (lambda s: _number(s, False), lambda o: [(None, lambda: [manim.FadeIn(o["d"])], None)], ["d"], "d"),
    "n_num_write": (lambda s: _number(s, False), lambda o: [(None, lambda: [manim.Write(o["d"])], None)], ["d"], "d"),
    "n_num_fadeout": (lambda s: _number(s, True), lambda o: [(None, lambda: [manim.FadeOut(o["d"])], None)], ["d"],
                      "d"),
}


# -- the shapes of the existing tests a follow on copies now refuses (C3's census of the 26):
# each as the test writes it, its animations' own run times, live and held, the follower's
# frames over the play recorded

def _pair(scene):
    """timeline/tests/test_suspension.py's `pair`: `a` kept above `b` (`next_to(b, UP)`)."""
    a = manim.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 0]])
    b = manim.VMobject().set_points_as_corners([[3, 0, 0], [4, 0, 0], [4, 1, 0], [3, 1, 0], [3, 0, 0]])
    a.set_fill(RED, opacity=1.0).set_stroke(width=0)
    b.set_fill(manim.BLUE, opacity=1.0).set_stroke(width=0)
    a.add_updater(lambda m: m.next_to(b, UP), call_updater=True)
    scene.add(a, b)
    return {"a": a, "b": b}


def _tracked(scene):
    """animation/tests/test_transform_kin.py's `_following`: a square whose x follows a tracker."""
    t = manim.ValueTracker(0.0)
    a = manim.Square()
    a.add_updater(lambda m: m.set_x(t.get_value()), call_updater=True)
    b = manim.Circle().shift(UP * 2)
    scene.add(a, t)
    return {"a": a, "b": b, "t": t}


def _s06(scene):
    """ladderval-u1c02-elimination S06_Singular.py:130-149, its tracker's slide over (c at 3): three numbers
    following the still tracker (that scene clears their updaters before the play; here they run), and the
    MathTex digits each is Transformed to, in one play of 0.8 s."""
    c = manim.ValueTracker(3.0)
    gold = manim.GOLD_C
    head = manim.DecimalNumber(3.0, num_decimal_places=1, color=gold, font_size=34).move_to([2.0, 3.35, 0])
    sysn = manim.DecimalNumber(3.0, num_decimal_places=1, color=gold, font_size=40).move_to([-3.6, 2.3, 0])
    res = manim.DecimalNumber(0.0, num_decimal_places=1, color=RED, font_size=40).move_to([-3.6, 0.8, 0])
    head.add_updater(lambda m: m.set_value(c.get_value()))
    sysn.add_updater(lambda m: m.set_value(c.get_value()))
    res.add_updater(lambda m: m.set_value(c.get_value() - 3))
    scene.add(c, head, sysn, res)
    return {"c": c, "head": head, "sys": sysn, "res": res,
            "three": manim.MathTex("3", color=gold, font_size=40).move_to(sysn, aligned_edge=LEFT),
            "zero": manim.MathTex("0", color=RED, font_size=40).move_to(res, aligned_edge=LEFT),
            "head_three": manim.MathTex("3", color=gold, font_size=34).move_to(head, aligned_edge=LEFT)}


def _s06_play(cls, cleared: bool):
    """`cls` (Transform or ReplacementTransform) of each number to its digit, in one play, then 0.4 s after it;
    with `cleared`, the numbers' updaters cleared before the play, as S06 does (S06_Singular.py:141-142)."""
    def plays(o):
        clear = (lambda: [o[k].clear_updaters() for k in ("head", "sys", "res")]) if cleared else None
        return [(clear, lambda: [cls(o["sys"], o["three"], run_time=0.8), cls(o["res"], o["zero"], run_time=0.8),
                                 cls(o["head"], o["head_three"], run_time=0.8)], None),
                (None, lambda: [manim.Wait(0.4)], None)]
    return plays


# every frame of the play and of the wait after it; the follow's carriers (all three) held in `held`. Where the
# release raises, the row records what it raised in place of the frames.
AFTER = {
    f"c_number_{cname}_s06{'_cleared' if cleared else ''}": (_s06, _s06_play(cls, cleared), watch,
                                                             ("sys", "res", "head"))
    for cname, cls, watch in (("transform", manim.Transform, ["sys", "res", "head"]),
                              ("replacement", manim.ReplacementTransform,
                               ["sys", "res", "head", "three", "zero", "head_three"]))
    for cleared in (False, True)
}


def _frames_or_raised(*args) -> dict:
    played: list = []
    try:
        return {"frames": run_frames(*args, played=played), "played": played}
    except ValueError as e:
        return {"raises": f"{type(e).__name__}: {e}", "played": played}


# each family of change made to a following number (or a Variable) as a whole, by name
WHOLE_CHANGES = {
    "move_to": lambda d: d.animate.move_to(RIGHT * 2),
    "next_to": lambda d: d.animate.next_to(ORIGIN + RIGHT * 2, UP),
    "align_to": lambda d: d.animate.align_to(RIGHT * 2, LEFT),
    "to_edge": lambda d: d.animate.to_edge(LEFT),
    "to_corner": lambda d: d.animate.to_corner(UP + LEFT),
    "set_x": lambda d: d.animate.set_x(2.0),
    "set_y": lambda d: d.animate.set_y(1.0),
    "set_z": lambda d: d.animate.set_z(0.5),
    "scale": lambda d: d.animate.scale(2.0),
    "FadeToColor": lambda d: manim.FadeToColor(d, RED),
    "set_color": lambda d: d.animate.set_color(RED),
    "set_fill": lambda d: d.animate.set_fill(RED, opacity=0.5),
    "set_stroke": lambda d: d.animate.set_stroke(RED, width=2),
    "set_opacity": lambda d: d.animate.set_opacity(0.5),
    "fade": lambda d: d.animate.fade(0.5),
}


CENSUS = {
    # test_suspension: a's fill beside b's move, in a Parallel (a's own 0.5 s) and in an AnimationGroup
    "c_parallel_fill_beside_lead": (_pair, lambda o: [(None, lambda: [
        o["a"].animate(run_time=0.5).set_fill(opacity=0.5), o["b"].animate(rate_func=manim.linear).shift(RIGHT)],
        None)], ["a"], "a"),
    "c_group_fill_beside_lead": (_pair, lambda o: [(None, lambda: [manim.AnimationGroup(
        o["a"].animate(run_time=0.5).set_fill(opacity=0.5), o["b"].animate(rate_func=manim.linear).shift(RIGHT))],
        None)], ["a"], "a"),
    "c_nested_succession_fill_beside_lead": (_pair, lambda o: [(None, lambda: [manim.AnimationGroup(
        manim.AnimationGroup(manim.Succession(o["a"].animate(run_time=0.5).set_fill(opacity=0.5))),
        o["b"].animate(rate_func=manim.linear).shift(RIGHT))], None)], ["a"], "a"),
    # test_suspension: a shift shorter than a frame (0.025 s at 30 fps)
    "c_brief_shift": (_pair, lambda o: [(None, lambda: [o["a"].animate(run_time=0.025).shift(LEFT)], None)],
                      ["a"], "a"),
    # test_composition_goldens: the group freezing a followed object (its set_opacity beside the lead's move)
    "c_golden_group_opacity_beside_lead": (_pair, lambda o: [(None, lambda: [manim.AnimationGroup(
        o["a"].animate(run_time=0.5).set_opacity(0.5), o["b"].animate(rate_func=manim.linear).shift(RIGHT))],
        None)], ["a"], "a"),
    # test_transform_kin: TransformFromCopy and ReplacementTransform of a square following a moving tracker
    "c_transform_from_copy_tracked": (_tracked, lambda o: [(None, lambda: [
        manim.TransformFromCopy(o["a"], o["b"]), o["t"].animate.set_value(3.0)], None)], ["b"], "a"),
    "c_replacement_tracked": (_tracked, lambda o: [(None, lambda: [
        manim.ReplacementTransform(o["a"], o["b"]), o["t"].animate.set_value(3.0)], None)], ["a"], "a"),
    # test_changing: a following number under its own shift and its own Indicate, its value still
    "c_number_shift": (lambda s: _number(s, True), lambda o: [(None, lambda: [o["d"].animate.shift(UP)], None)],
                       ["d"], "d"),
    "c_number_indicate": (lambda s: _number(s, True), lambda o: [(None, lambda: [manim.Indicate(o["d"])], None)],
                          ["d"], "d"),
    # a play no frame shows past its start: an input moving in it, and the frame's own length and a hair over
    "c_brief_moving_input": (_mover, lambda o: [(None, lambda: [
        o["sq"].animate(run_time=0.025).set_color(RED), o["dot"].animate(run_time=0.025).shift(RIGHT * 2)], None)],
        ["sq"], "sq"),
    "c_one_frame_shift": (_pair, lambda o: [(None, lambda: [o["a"].animate(run_time=1 / FPS).shift(LEFT)], None)],
                          ["a"], "a"),
    "c_hair_over_a_frame_shift": (_pair, lambda o: [(None, lambda: [
        o["a"].animate(run_time=1 / FPS + 1e-6).shift(LEFT)], None)], ["a"], "a"),
    # a still following number under each family of changes made to it as a whole
    **{f"c_number_{name}": (lambda s: _number(s, True), (lambda make: lambda o: [(None, lambda: [make(o["d"])],
                                                                                 None)])(make), ["d"], "d")
       for name, make in WHOLE_CHANGES.items()},
}


# -- the fail-closed rows: main's silent wrong frames the copies class closes ----------------------

def _fade_transform_pair(scene):
    """A square on the scene and a circle that follows a constant opacity (the SDK's
    `b.always.set_opacity(0.8)`), the target of a FadeTransform."""
    a = manim.Square(0.5).move_to(LEFT * 2)
    b = manim.Circle(0.4).move_to(RIGHT * 2)
    b.add_updater(lambda m: m.set_opacity(0.8), call_updater=True)
    scene.add(a)
    return {"a": a, "b": b}


def _fade_transform_stepped(scene):
    """The square of `_fade_transform_pair` with an `add_updater` callback setting its fill opacity, the
    circle plain."""
    a = manim.Square(0.5).move_to(LEFT * 2)
    b = manim.Circle(0.4).move_to(RIGHT * 2)
    a.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
    scene.add(a)
    return {"a": a, "b": b}


def _plain_square(scene):
    sq = manim.Square(0.5)
    scene.add(sq)
    return {"sq": sq}


def _live_and_constant_fill(scene):
    """A square whose fill a callback sets to red at an opacity that follows a tracker (the SDK's
    `sq.always.set_fill(color=RED, opacity=t.live.get_value())`)."""
    sq = manim.Square(0.5)
    t = manim.ValueTracker(0.8)
    sq.add_updater(lambda m: m.set_fill(RED, opacity=t.get_value()), call_updater=True)
    scene.add(sq, t)
    return {"sq": sq, "t": t}


def _constant_colour(scene):
    sq = manim.Square(0.5)
    sq.always.set_color(RED)
    scene.add(sq)
    return {"sq": sq}


def _overwritten_after_clear(scene):
    """A constant opacity follow cleared, then another attached that writes the same output."""
    sq = manim.Square(0.5)
    sq.always.set_opacity(0.8)
    sq.clear_updaters()
    sq.always.set_opacity(0.5)
    scene.add(sq)
    return {"sq": sq}


def _stepped_fill(scene):
    """A square whose fill opacity an add_updater callback sets to 0.8."""
    sq = manim.Square(0.5)
    sq.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
    scene.add(sq)
    return {"sq": sq}


def _fade_transform(cls):
    """`cls(a, b)` in one play; `drawn_b` is the copy of `b` its group draws (`FadeTransform.__init__`,
    transform.py:846: `Group(mobject, target_mobject.copy())`)."""
    def plays(o):
        def anims():
            anim = cls(o["a"], o["b"])
            o["drawn_b"] = anim.mobject[1]
            return [anim]
        return [(None, anims, None)]
    return plays


def _copied_follower(scene, resumed: bool = False):
    """`a` follows a constant opacity; `b = a.copy()` (Manim's copy carries the updater), with
    `resumed` after `a`'s updating was suspended and resumed (the copy keeps the flag: live)."""
    a = manim.Square(0.5).move_to(LEFT * 2)
    a.add_updater(lambda m: m.set_opacity(0.8), call_updater=True)
    if resumed:
        a.suspend_updating()
        a.resume_updating()
    b = a.copy().move_to(RIGHT * 2)
    scene.add(a, b)
    return {"a": a, "b": b}


class _MyFade(manim.FadeOut):
    """An author's subclass of FadeOut that changes nothing."""


class _BackwardsFade(manim.FadeOut):
    """An author's subclass of FadeOut whose rate function defaults to 1 - t."""

    def __init__(self, mobject, rate_func=lambda t: 1 - t, **kwargs):
        super().__init__(mobject, rate_func=rate_func, **kwargs)


def _second_follows(scene):
    """Two squares in a group, the second (`b`) following a constant opacity."""
    a = manim.Square(0.5).move_to(LEFT)
    b = manim.Square(0.5).move_to(RIGHT)
    b.add_updater(lambda m: m.set_opacity(0.8), call_updater=True)
    g = manim.VGroup(a, b)
    scene.add(g)
    return {"a": a, "b": b, "g": g}


def _constant_opacity(scene):
    return _opacity_follower(scene, 0.8)


def _added_mover(scene):
    """`_mover`'s square following a dot the timeline gives a time updater (AddUpdater) later."""
    return _mover(scene)


def _cleared_then_new(scene):
    """The square's place follow cleared, then a new opacity follow attached (`clear_updaters()`
    between two `.always`)."""
    sq = manim.Square(0.5)
    dot = manim.Dot(LEFT * 2)
    sq.always.move_to(dot)
    sq.clear_updaters()
    sq.add_updater(lambda m: m.set_opacity(0.8), call_updater=True)
    scene.add(dot, sq)
    return {"sq": sq, "dot": dot}


FAIL_CLOSED = {
    # FadeTransform and FadeTransformPieces of a square into a circle that follows a constant opacity
    # (what is drawn of the target is the play's group's second member, its copy: `drawn_b`)
    "x_fade_transform_target_follows": (_fade_transform_pair, _fade_transform(manim.FadeTransform),
                                        ["a", "drawn_b"], "b"),
    "x_fade_transform_pieces_target_follows": (_fade_transform_pair, _fade_transform(manim.FadeTransformPieces),
                                               ["a", "drawn_b"], "b"),
    # FadeTransformPieces of a square whose fill an add_updater callback sets
    "x_fade_transform_pieces_stepped": (_fade_transform_stepped, _fade_transform(manim.FadeTransformPieces),
                                        ["a", "drawn_b"], "a"),
    # a group's .animate member on a square whose fill an add_updater callback sets: the target, made at the
    # line before the group suspends the square, runs the callback every frame
    "x_group_member_stepped_fill": (_stepped_fill, lambda o: [(None, lambda: [manim.AnimationGroup(
        o["sq"].animate.set_fill(opacity=0))], None)], ["sq"], "sq"),
    # a copy of a follower (`b = a.copy()`) faded out
    "x_copy_of_follower_fadeout": (_copied_follower, lambda o: [(None, lambda: [manim.FadeOut(o["b"])], None)],
                                   ["b"], "b"),
    # the same, the original's updating suspended and resumed before the copy
    "x_copy_of_resumed_follower_fadeout": (lambda s: _copied_follower(s, True), lambda o: [
        (None, lambda: [manim.FadeOut(o["b"])], None)], ["b"], "b"),
    # a FadeIn of one frame of a constant opacity follower: the first frame draws the faded starting copy
    # as its follow leaves it
    "x_one_frame_fadein_opacity": (_constant_opacity, lambda o: [(None, lambda: [manim.FadeIn(
        o["sq"], run_time=1 / FPS)], None)], ["sq"], "sq"),
    # an author's subclass of FadeOut on a constant opacity follower
    "x_subclass_fadeout": (_constant_opacity, lambda o: [(None, lambda: [_MyFade(o["sq"])], None)], ["sq"], "sq"),
    # ApplyMatrix (the SDK's MatrixTransform) on a place follower of a still dot: a quarter turn
    "x_apply_matrix_place": (_mover, lambda o: [(None, lambda: [manim.ApplyMatrix([[0, -1], [1, 0]], o["sq"])],
                                                 None)], ["sq"], "sq"),
    # the followed dot given a time updater on the timeline before the square's own recolour
    "x_added_updater_moves_input": (_added_mover, lambda o: [(lambda: o["dot"].add_updater(
        lambda m, dt: m.shift(RIGHT * dt)), lambda: [o["sq"].animate.set_color(RED)], None)], ["sq"], "sq"),
    # a place follow cleared before another follow is attached, then the followed dot moves
    "x_cleared_then_new_follow": (_cleared_then_new, lambda o: [(None, lambda: [o["dot"].animate.shift(RIGHT * 2)],
                                                                 None)], ["sq"], "sq"),
    # a still following number flipped by a negative scale
    "x_number_scale_negative": (lambda s: _number(s, True), lambda o: [(None, lambda: [o["d"].animate.scale(-1)],
                                                                         None)], ["d"], "d"),
    # a constant opacity follower faded by its own .animate, which suspends it: its finish resumes the
    # follow, which puts 0.8 back
    "x_constant_restored_by_finish": (_constant_opacity, lambda o: [
        (None, lambda: [o["sq"].animate.set_opacity(0)], None)], ["sq"], "sq"),
    # a FadeOut of one frame, reversed, of a constant opacity follower: its first frame is at progress 1
    "x_one_frame_reversed_fadeout": (_constant_opacity, lambda o: [(None, lambda: [manim.FadeOut(
        o["sq"], run_time=1 / FPS, reverse_rate_function=True)], None)], ["sq"], "sq"),
    # a one-frame play of an author's FadeOut whose rate function defaults to 1 - t, on a constant opacity
    # follower: its first frame is at progress 1
    "x_one_frame_backwards_subclass": (_constant_opacity, lambda o: [(None, lambda: [_BackwardsFade(
        o["sq"], run_time=1 / FPS)], None)], ["sq"], "sq"),
    # a one-frame FadeOut of a group at a negative lag ratio, its second member following a constant opacity:
    # that member's first frame is past its start
    "x_one_frame_negative_lag_fadeout": (_second_follows, lambda o: [(None, lambda: [manim.FadeOut(
        o["g"], lag_ratio=-0.5, run_time=1 / FPS)], None)], ["b"], "b"),
    # the group member's stepped fill, the callback added on the timeline (no call at the line)
    "x_group_member_added_stepped_fill": (_plain_square, lambda o: [(lambda: o["sq"].add_updater(
        lambda m: m.set_fill(opacity=0.8)), lambda: [manim.AnimationGroup(o["sq"].animate.set_fill(opacity=0))],
        None)], ["sq"], "sq"),
}


# -- the A rows: admissions the model makes, and the remedies' frames --------------------------------

def _move_to_target(o):
    """`MoveToTarget` of the square, its target (`generate_target()`, a copy that carries the
    follow) moved up."""
    o["sq"].generate_target()
    o["sq"].target.shift(UP)
    return [manim.MoveToTarget(o["sq"])]


def _restore(o):
    """`Restore` of the square, its saved state (`save_state()`, a copy that carries the follow)
    moved up."""
    o["sq"].save_state()
    o["sq"].saved_state.shift(UP)
    return [manim.Restore(o["sq"])]


def _one_frame_box(scene):
    """A square kept beside a line's box (`next_to`), the line created in one frame."""
    line = manim.Line(LEFT, RIGHT)
    sq = manim.Square(0.5)
    sq.add_updater(lambda m: m.next_to(line, UP), call_updater=True)
    scene.add(line, sq)
    return {"sq": sq, "line": line}


MODEL_ROWS = {
    # a colour change of an opacity follower: the colour and the opacity are written apart
    "y_set_color_of_opacity_follower": (lambda s: _opacity_follower(s, 0.8), lambda o: [(None, lambda: [
        o["sq"].animate.set_color(RED)], None)], ["sq"], "sq"),
    # plays that map their output from the starting copy: a still dot's place follower
    "y_wiggle_still": (_mover, lambda o: [(None, lambda: [manim.Wiggle(o["sq"])], None)], ["sq"], "sq"),
    "y_rotating_still": (_mover, lambda o: [(None, lambda: [manim.Rotating(o["sq"], angle=PI / 2)], None)],
                         ["sq"], "sq"),
    "y_apply_wave_still": (_mover, lambda o: [(None, lambda: [manim.ApplyWave(o["sq"])], None)], ["sq"], "sq"),
    # FadeIn's copy of its target, the object itself, on a still dot's place follower
    "y_fadein_still_place": (_mover, lambda o: [(None, lambda: [manim.FadeIn(o["sq"])], None)], ["sq"], "sq"),
    # MoveToTarget (transform.py:431-433) and Restore (transform.py:619-620) of a still dot's place
    # follower: the target, the object's copy, carries the follow
    "x_move_to_target_place": (_mover, lambda o: [(None, lambda: _move_to_target(o), None)], ["sq"], "sq"),
    "x_restore_place": (_mover, lambda o: [(None, lambda: _restore(o), None)], ["sq"], "sq"),
    # a PhaseFlow of one frame on a place follower: the follow undoes the flow at the next frame
    "x_one_frame_phaseflow": (_mover, lambda o: [(None, lambda: [manim.PhaseFlow(
        lambda p: np.array([1.0, 0.0, 0.0]), o["sq"], run_time=1 / FPS)], None)], ["sq"], "sq"),
    # a Create of one frame of a line whose box a square follows
    "y_one_frame_create_box": (_one_frame_box, lambda o: [(None, lambda: [manim.Create(o["line"], run_time=1 / FPS)],
                                                           None)], ["sq"], "sq"),
    # a Create of one frame of a square that follows a dot's place beside it, reading its own box:
    # the frame after it is the updater's on the whole square
    "x_one_frame_create_own_box": (_next_to, lambda o: [(None, lambda: [manim.Create(o["sq"], run_time=1 / FPS)],
                                                         None)], ["sq"], "sq"),
    # a constant opacity follow cleared and replaced by one that writes the same output: a wait after it
    "z_constant_overwritten_after_clear": (_overwritten_after_clear, lambda o: [(None, lambda: [manim.Wait(0.5)],
                                                                                 None)], ["sq"], "sq"),
}

# Per class with arguments, one where an argument other than its default writes the channel the
# follower's updater writes (`animation/copies.py` `SAME_CHANNEL`): a still dot's place follower
# (`_mover`), or a constant colour follower (`_constant_colour`), under one play.
def _constant_colour_arrow(scene):
    sq = manim.Arrow(LEFT * 0.5, RIGHT * 0.5, buff=0)
    sq.always.set_color(RED)
    scene.add(sq)
    return {"sq": sq}


def _one(make):
    return lambda o: [(None, lambda: [make(o["sq"])], None)]


_TARGET = lambda: manim.Circle(radius=0.3).shift(UP)  # noqa: E731
SAME_CHANNEL = {name: (setup, _one(make), ["sq"], "sq") for name, (setup, make) in {
    "w_animate_shift_place": (_mover, lambda sq: sq.animate.shift(UP)),
    "w_indicate_colour": (_constant_colour, lambda sq: manim.Indicate(sq, color=BLUE)),
    "w_rotate_place": (_mover, lambda sq: manim.Rotate(sq, angle=PI, about_point=RIGHT)),
    "w_fadein_shift_place": (_mover, lambda sq: manim.FadeIn(sq, shift=UP)),
    "w_fadeout_shift_place": (_mover, lambda sq: manim.FadeOut(sq, shift=UP)),
    "w_grow_from_center_colour": (_constant_colour, lambda sq: manim.GrowFromCenter(sq, point_color=BLUE)),
    "w_write_colour": (_constant_colour, lambda sq: manim.Write(sq, stroke_color=BLUE)),
    "w_unwrite_colour": (_constant_colour, lambda sq: manim.Unwrite(sq, stroke_color=BLUE)),
    "w_draw_border_colour": (_constant_colour, lambda sq: manim.DrawBorderThenFill(sq, stroke_color=BLUE)),
    "w_homotopy_place": (_mover, lambda sq: manim.Homotopy(lambda x, y, z, t: (x, y + 0.5 * t, z), sq)),
    "w_apply_wave_place": (_mover, lambda sq: manim.ApplyWave(sq, amplitude=0.5)),
    "w_wiggle_place": (_mover, lambda sq: manim.Wiggle(sq, scale_value=2)),
    "w_pointwise_place": (_mover, lambda sq: manim.ApplyPointwiseFunction(lambda p: p + UP, sq)),
    "w_fade_to_colour": (_constant_colour, lambda sq: manim.FadeToColor(sq, BLUE)),
    "w_scale_in_place": (_mover, lambda sq: manim.ScaleInPlace(sq, 2)),
    "w_move_along_path_place": (_mover, lambda sq: manim.MoveAlongPath(sq, manim.Line(DOWN, UP))),
    "w_transform_place": (_mover, lambda sq: manim.Transform(sq, _TARGET(), path_arc=PI / 2)),
    "w_replacement_transform_place": (_mover, lambda sq: manim.ReplacementTransform(sq, _TARGET(), path_arc=PI / 2)),
    "w_transform_from_copy_place": (_mover, lambda sq: manim.TransformFromCopy(sq, _TARGET(), path_arc=PI / 2)),
    "w_clockwise_transform_place": (_mover, lambda sq: manim.ClockwiseTransform(sq, _TARGET())),
    "w_counterclockwise_transform_place": (_mover, lambda sq: manim.CounterclockwiseTransform(sq, _TARGET())),
    "w_grow_from_point_place": (_mover, lambda sq: manim.GrowFromPoint(sq, RIGHT)),
    "w_grow_from_edge_place": (_mover, lambda sq: manim.GrowFromEdge(sq, UP)),
    "w_spin_in_place": (_mover, lambda sq: manim.SpinInFromNothing(sq, angle=PI)),
    "w_complex_function_place": (_mover, lambda sq: manim.ApplyComplexFunction(lambda z: z + 1, sq)),
    "w_complex_homotopy_place": (_mover, lambda sq: manim.ComplexHomotopy(lambda z, t: z + 0.4j * t, sq)),
    "w_phase_flow_place": (_mover, lambda sq: manim.PhaseFlow(lambda p: np.array([0.0, 1.0, 0.0]), sq)),
    "w_passing_flash_place": (_mover, lambda sq: manim.ShowPassingFlash(sq, time_width=0.5)),
    "w_grow_arrow_colour": (_constant_colour_arrow, lambda sq: manim.GrowArrow(sq, point_color=BLUE)),
    "w_cyclic_replace_place": (_mover, lambda sq: manim.CyclicReplace(sq, _TARGET(), path_arc=PI)),
    "w_swap_place": (_mover, lambda sq: manim.Swap(sq, _TARGET(), path_arc=PI)),
}.items()}
# the subsets shown (their `int_func` counts them, set as each member's opacity) beside a member following a
# constant opacity: no row places either class
SAME_CHANNEL.update({name: (_second_follows, lambda o, cls=cls, f=f: [(None, lambda: [cls(o["g"], int_func=f)], None)],
                            ["b"], "b")
                     for name, cls, f in (("w_increasing_subsets_paint", manim.ShowIncreasingSubsets, np.ceil),
                                          ("w_one_by_one_paint", manim.ShowSubmobjectsOneByOne, np.floor))})


# Per placed class whose row suspends, its row's play told not to suspend (`suspend_mobject_updating=False`)
# over a still follower: the square's place follows a still dot and its opacity is a constant 0.8, so its own
# updaters run each frame on it after the play's step (`animation/copies.py` `NON_SUSPENDING`)
def _still_follower(shape=None, added=True, paint=True, stepped=False):
    """`paint`: the opacity follow beside the place's; `stepped`: the place followed by an add_updater
    callback, not `.always`."""
    def setup(scene):
        sq = manim.Square(0.5) if shape is None else shape()
        sq.set_fill(manim.WHITE, opacity=0.8)
        dot = manim.Dot(LEFT * 2)
        if stepped:
            sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
        else:
            sq.always.move_to(dot)
        if paint:
            sq.add_updater(lambda m: m.set_opacity(0.8), call_updater=True)
        scene.add(dot, *([sq] if added else []))
        return {"sq": sq, "dot": dot}
    return setup


def _not_suspending(make):
    def plays(o):
        def anims():
            from manim.animation.animation import prepare_animation

            anim = prepare_animation(make(o["sq"]))  # `.animate`'s builder made into its play first
            anim.suspend_mobject_updating = False
            return [anim]
        return [(None, anims, None)]
    return plays


def _non_suspending_rows() -> dict:
    out = {}
    for name, make in CLASSES.items():
        if name in ("MoveAlongPath", "PhaseFlow", "Add"):  # rows made not suspending already
            continue
        out[f"s_{name}"] = (_still_follower(SHAPES.get(name), added=name != "FadeIn"), _not_suspending(make), ["sq"],
                            "sq")
    return out


NON_SUSPENDING = _non_suspending_rows()
# the same plays over a follower of the still dot's place alone, sharing no channel with what most of them
# write (`s2_<class>`), and, for the forms the release tests write, a place followed by an add_updater callback
# (`s3_<class>`)
_PLACE_ONLY = ("_MethodAnimation", "Indicate", "Rotate", "FadeIn", "FadeOut", "GrowFromCenter", "Write", "Unwrite",
               "DrawBorderThenFill", "Homotopy", "ApplyWave", "Wiggle", "Rotating", "ApplyPointwiseFunction",
               "ApplyMatrix", "FadeToColor", "ScaleInPlace", "GrowFromPoint", "GrowFromEdge", "SpinInFromNothing",
               "ApplyComplexFunction", "ComplexHomotopy", "GrowArrow", "ShrinkToCenter")
NON_SUSPENDING.update({f"s2_{name}": (_still_follower(SHAPES.get(name), added=name != "FadeIn", paint=False),
                                      _not_suspending(CLASSES[name]), ["sq"], "sq") for name in _PLACE_ONLY})
# `.animate` with a method that writes paint alone (its methods are its arguments), so it too shares no channel
# with the place follow
NON_SUSPENDING["s2__MethodAnimation"] = (_still_follower(paint=False), _not_suspending(
    lambda sq: sq.animate.set_color(RED)), ["sq"], "sq")
NON_SUSPENDING.update({f"s3_{name}": (_still_follower(added=name != "FadeIn", paint=False, stepped=True),
                                      _not_suspending(CLASSES[name]), ["sq"], "sq")
                       for name in ("_MethodAnimation", "FadeIn", "FadeOut")})


# Per placed class not linear already, its row's play at `rate_func=linear` over a follower of a still dot's
# place (`l_<class>`), and told not to suspend besides for the classes admitted so (`l2_<class>`); `.animate`
# with a paint method (`animation/copies.py` `LINEAR`)
def _at_linear(make, suspends=True):
    def plays(o):
        def anims():
            from manim.animation.animation import prepare_animation

            anim = prepare_animation(make(o["sq"]))
            anim.rate_func = manim.linear
            if not suspends:
                anim.suspend_mobject_updating = False
            return [anim]
        return [(None, anims, None)]
    return plays


def _linear_rows() -> dict:
    out = {}
    for name, make in CLASSES.items():
        if name in ("Write", "Unwrite", "Rotating", "PhaseFlow", "Add"):  # linear in their own rows; Add has no length
            continue
        make = (lambda sq: sq.animate.set_color(RED)) if name == "_MethodAnimation" else make
        setup = _still_follower(SHAPES.get(name), added=name != "FadeIn", paint=False)
        out[f"l_{name}"] = (setup, _at_linear(make), ["sq"], "sq")
        if name in ("Animation", "CyclicReplace", "Swap", "FocusOn", "FadeIn", "FadeOut", "FadeToColor",
                    "_MethodAnimation", "MoveAlongPath"):
            out[f"l2_{name}"] = (setup, _at_linear(make, suspends=False), ["sq"], "sq")
    return out


LINEAR = _linear_rows()
# FadeIn and FadeOut with no shift, which writes the followed place
LINEAR.update({f"l3_{name}": (_still_follower(added=name != "FadeIn", paint=False), _at_linear(make), ["sq"], "sq")
               for name, make in (("FadeIn", lambda sq: manim.FadeIn(sq)), ("FadeOut", lambda sq: manim.FadeOut(sq)))})


# The classes the owner's scenes play over a carrier other than a square (V10's exposure: FadeIn of Dots and
# of a Text, FadeOut of a Group holding a ValueTracker carrier), their row's play at its own keywords over
# such a subject, following a still dot's place and a constant opacity, or (`2`) the place alone
# (`animation/copies.py` `SUBJECTS`): `d_<class>` a Dot, `t_<class>` a Text, `v_<class>` a VGroup of two
# squares whose first follows; `g_<class>` a Group of a square and a ValueTracker, the tracker following the
# dot's x and the square the tracker
SUBJECT_CLASSES = ("FadeIn", "FadeOut")
def _follows(m, dot, paint):
    m.always.move_to(dot)
    if paint:
        m.add_updater(lambda x: x.set_opacity(0.8), call_updater=True)


def _dot_subject(paint):
    def setup(scene):
        dot, sq = manim.Dot(LEFT * 2), manim.Dot(RIGHT)
        _follows(sq, dot, paint)
        return {"sq": sq, "dot": dot, "s": sq}
    return setup


def _text_subject(paint):
    def setup(scene):
        dot, sq = manim.Dot(LEFT * 2), manim.Text("ab", font_size=48)
        _follows(sq, dot, paint)
        return {"sq": sq, "dot": dot, "s": sq}
    return setup


def _group_subject(paint):
    def setup(scene):
        dot, sq, b = manim.Dot(LEFT * 2), manim.Square(0.5), manim.Square(0.5).shift(RIGHT * 2)
        for m in (sq, b):
            m.set_fill(manim.WHITE, opacity=0.8)
        _follows(sq, dot, paint)
        return {"sq": sq, "b": b, "dot": dot, "s": manim.VGroup(sq, b)}
    return setup


def _tracker_subject(scene):
    dot, sq, t = manim.Dot(LEFT * 2), manim.Square(0.5), manim.ValueTracker(0)
    sq.set_fill(manim.WHITE, opacity=0.8)
    t.add_updater(lambda m: m.set_value(dot.get_x()), call_updater=True)
    sq.add_updater(lambda m: m.set_x(t.get_value()), call_updater=True)
    return {"sq": sq, "t": t, "dot": dot, "s": manim.Group(sq, t)}


def _on_subject(setup, name):
    def made(scene):
        o = setup(scene)
        scene.add(o["dot"], *([] if name == "FadeIn" else [o["s"]]))
        return o
    return made


def _subject_rows() -> dict:
    out = {}
    for name, make in CLASSES.items():  # a Dot, the second leaf beside the square, under every class that takes one
        if name in ("GrowArrow", "Transform"):  # an arrow's own; never plays in the SDK
            continue
        # Add has no length alone: played beside a half-second wait, as `x_constant_faded_out_then_added`
        plays = (lambda make, more: lambda o: [(None, lambda: [make(o["s"]), *more()], None)])(
            make, (lambda: [manim.Wait(0.5)]) if name == "Add" else list)
        for two, paint in (("", True), ("2", False)):
            out[f"d{two}_{name}"] = (_on_subject(_dot_subject(paint), name), plays, ["sq"], "sq")
    for name in SUBJECT_CLASSES:
        plays = (lambda make: lambda o: [(None, lambda: [make(o["s"])], None)])(CLASSES[name])
        for two, paint in (("", True), ("2", False)):
            out[f"t{two}_{name}"] = (_on_subject(_text_subject(paint), name), plays, ["sq"], "sq")
            out[f"v{two}_{name}"] = (_on_subject(_group_subject(paint), name), plays, ["sq", "b"], "sq")
        out[f"g_{name}"] = (_on_subject(_tracker_subject, name), plays, ["sq"], ("sq", "t"))
    return out


SUBJECTS = _subject_rows()


# the Dot rows' scene over the class row's square, for the classes whose function moves the points the
# follower's place is read from (`q2_<class>`)
def _square_subject(scene):
    dot, sq = manim.Dot(LEFT * 2), manim.Square(0.5)
    sq.set_fill(manim.WHITE, opacity=0.8)
    _follows(sq, dot, False)
    return {"sq": sq, "dot": dot, "s": sq}


# the morphs' Dot rows into a square target, the second leaf of the target (`d3_<class>`): a Dot following a
# still dot's place, morphed into a square (TransformFromCopy: the Dot the target it animates, from a square)
def _into_square(name):
    def plays(o):
        target = manim.Square(0.5).shift(RIGHT * 2)
        make = {"TransformFromCopy": lambda: manim.TransformFromCopy(target, o["s"])}.get(
            name, lambda: getattr(manim, name)(o["s"], target))
        return [(None, lambda: [make()], None)]
    return plays


SUBJECTS.update({f"d3_{name}": (_on_subject(_dot_subject(False), name), _into_square(name), ["sq"], "sq")
                 for name in ("ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
                              "CounterclockwiseTransform")})


# a ValueTracker under `.animate`, the carrier its value's follow (a constant, `vt_`; a still dot's x, `vt2_`),
# and a square whose opacity follows the tracker, drawn
def _tracker_follower(constant):
    def setup(scene):
        dot, t, sq = manim.Dot(LEFT * 2), manim.ValueTracker(0.8), manim.Square(0.5)
        sq.set_fill(manim.WHITE, opacity=0.8)
        if constant:
            t.add_updater(lambda m: m.set_value(0.8), call_updater=True)
        else:
            t.add_updater(lambda m: m.set_value(-dot.get_x() / 4), call_updater=True)
        sq.add_updater(lambda m: m.set_opacity(t.get_value()), call_updater=True)
        scene.add(dot, t, sq)
        return {"sq": sq, "t": t, "dot": dot, "s": t}
    return setup


SUBJECTS.update({f"vt{two}__MethodAnimation": (_tracker_follower(not two), lambda o: [
    (None, lambda: [o["t"].animate.set_value(0.0)], None)], ["sq"], "t") for two in ("", "2")})


SUBJECTS.update({f"q2_{name}": (_on_subject(_square_subject, name),
                                (lambda make: lambda o: [(None, lambda: [make(o["s"])], None)])(CLASSES[name]),
                                ["sq"], "sq")
                 for name in ("ApplyComplexFunction", "ApplyPointwiseFunction", "ComplexHomotopy")})


# The owner's carrier plays as they run (V10's measured table): FadeIn at scale 0.4 of a Dot, and FadeIn of a
# Text of three letters beside a FadeIn at scale 0.4 of a square that carries nothing, each carrier with a
# stepped updater that writes its place, following a still dot or (`m`) one moving beside the play; FadeOut of
# a ValueTracker carrying a stepped updater that writes its value
def _stepped_place(make, moving, text):
    """`moving`: False, the dot still; "shift", its `.animate.shift(UP)` beside the play (`om_`); "sibling",
    brought in by `FadeIn(dot, scale=0.5)` beside the play, the follower on its top (`os_`, S03_TwoParticleCM's
    form)."""
    def setup(scene):
        dot, sq, free = manim.Dot(LEFT * 2), make(), manim.Square(0.5).shift(DOWN * 2)
        if moving == "sibling":
            sq.add_updater(lambda m: m.move_to(dot.get_top()), call_updater=True)
        else:
            sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
            scene.add(dot)
        return {"sq": sq, "dot": dot, "s": sq, "free": free}

    def plays(o):
        fades = [manim.FadeIn(o["s"]), manim.FadeIn(o["free"], scale=0.4)] if text else \
            [manim.FadeIn(o["s"], scale=0.4)]
        mover = {"shift": lambda: [o["dot"].animate.shift(UP)],
                 "sibling": lambda: [manim.FadeIn(o["dot"], scale=0.5)]}.get(moving, list)
        return [(None, lambda: [*fades, *mover()], None)]
    return setup, plays


def _tracker_alone(scene):
    dot, t = manim.Dot(LEFT * 2), manim.ValueTracker(0)
    t.add_updater(lambda m: m.set_value(dot.get_x()), call_updater=True)
    scene.add(dot, t)
    return {"t": t, "dot": dot, "s": t}


OWNER_SUBJECTS = {}
for _m in ("", "m"):
    for _key, _make in (("dot", lambda: manim.Dot(RIGHT)), ("text", lambda: manim.Text("abc", font_size=48))):
        _setup, _plays = _stepped_place(_make, "shift" if _m else False, _key == "text")
        OWNER_SUBJECTS[f"o{_m}_FadeIn_{_key}"] = (_setup, _plays, ["sq"], "sq")
_setup, _plays = _stepped_place(lambda: manim.Text("abc", font_size=48), "sibling", True)
OWNER_SUBJECTS["os_FadeIn_text"] = (_setup, _plays, ["sq", "dot"], "sq")
OWNER_SUBJECTS["o_FadeOut_tracker"] = (_tracker_alone, lambda o: [(None, lambda: [manim.FadeOut(o["s"])], None)],
                                       ["t"], "t")
SUBJECTS.update(OWNER_SUBJECTS)


# A Variable (`Variable(1, "x")`): its number follows its still tracker, under a play of the whole Variable
# (the SDK's tex/tests/test_changing.py forms: its reveals, its fades, Indicate, `.animate.shift`, and each other
# change made to it as a whole, as `c_number_*` makes them to a number), the Variable and its number watched
def _variable(shown):
    def setup(scene):
        v = manim.Variable(1, "x")
        if shown:
            scene.add(v)
        return {"v": v, "n": v.value, "s": v.value}
    return setup


SUBJECTS.update({f"n_var_{name}": (_variable(name not in ("Write", "FadeIn")),
                                   (lambda make: lambda o: [(None, lambda: [make(o["v"])], None)])(make),
                                   ["v", "n"], "s")
                 for name, make in (("Write", manim.Write), ("FadeIn", manim.FadeIn), ("FadeOut", manim.FadeOut),
                                    ("Unwrite", manim.Unwrite), ("Indicate", manim.Indicate),
                                    ("_MethodAnimation", lambda m: m.animate.shift(UP)),
                                    *WHOLE_CHANGES.items())})


# A MathTex of three string arguments that follows a still tracker, faded in (`n_mtex_FadeIn`): the tree Manim
# makes of a multi-string MathTex, recorded as the play's subject, against which the SDK's undeclared equation is
# read (`copies._parts_undeclared`)
def _mathtex_parts(*args):
    def setup(scene):
        t = manim.ValueTracker(0.0)
        m = manim.MathTex(*args)
        m.add_updater(lambda x: x.set_x(t.get_value()), call_updater=True)
        scene.add(t)
        return {"m": m}
    return setup


# ... and of one argument whose `{{ }}` group Manim splits off as a part of its own (`n_mtex_group_FadeIn`)
SUBJECTS.update({row: (_mathtex_parts(*args), lambda o: [(None, lambda: [manim.FadeIn(o["m"])], None)], ["m"], "m")
                 for row, args in (("n_mtex_FadeIn", ("a", "=", "b")), ("n_mtex_group_FadeIn", ("{{a}}=b",)))})


# Three kinds of updater whose calls differ under copies, each a square's own, under FadeIn, FadeOut and
# Animation at their own keywords: `k_dt_` takes dt (a drift), `k_plain_` takes none (the still dot's place),
# `k_state_` keeps its state outside the square (a count, advanced once per call on each live copy)
def _kind(kind):
    def setup(scene):
        dot, sq = manim.Dot(LEFT * 2), manim.Square(0.5)
        sq.set_fill(manim.WHITE, opacity=0.8)
        if kind == "dt":
            sq.add_updater(lambda m, dt: m.shift(RIGHT * 0.5 * dt))
        elif kind == "plain":
            sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
        else:
            n = [0]

            def count(m):
                n[0] += 1
                m.set_opacity(max(0.0, 0.8 - 0.01 * n[0]))
            sq.add_updater(count)
        return {"sq": sq, "dot": dot, "s": sq}
    return setup


KINDS = {f"k_{kind}_{name}": (_on_subject(_kind(kind), name),
                              (lambda make: lambda o: [(None, lambda: [make(o["s"])], None)])(CLASSES[name]), ["sq"],
                              "sq")
         for kind in ("dt", "plain", "state") for name in ("FadeIn", "FadeOut", "Animation")}


# every frame of each play: the remedy's span split at the object's own play, and a constant
# follow restored at the resume
REMEDY_ROWS = {
    "z_hold_split_at_writer": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [o["dot"].animate.shift(RIGHT)], None),
        (None, lambda: [o["sq"].animate.shift(UP)], None),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    # the same span with the dot recoloured, not moved: what the square follows stays still
    "z_hold_still_into_writer": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [o["dot"].animate.set_color(RED)], None),
        (None, lambda: [o["sq"].animate.shift(UP)], None),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    # the same span as one Succession: the square's shift a member after the dot's move, then after a
    # recolour that leaves the dot still, and a recolour of the square after the dot's move
    "z_held_into_succession_member": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [manim.Succession(o["dot"].animate.shift(RIGHT),
                                                             o["sq"].animate.shift(UP))], None),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    "z_held_still_into_succession_member": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [manim.Succession(o["dot"].animate.set_color(RED),
                                                             o["sq"].animate.shift(UP))], None),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    "z_held_over_succession_recolour": (_mover, lambda o: [
        (o["sq"].suspend_updating, lambda: [manim.Succession(o["dot"].animate.shift(RIGHT),
                                                             o["sq"].animate.set_color(RED))], None),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    # a constant opacity follower faded out, which its finish resumes while it is off, then brought
    # back: by an Add beside a wait, or by a FadeIn
    "x_constant_faded_out_then_added": (_constant_opacity, lambda o: [
        (None, lambda: [manim.FadeOut(o["sq"])], None),
        (None, lambda: [manim.Add(o["sq"]), manim.Wait(0.5)], None)], ["sq"], "sq"),
    "x_constant_faded_out_then_faded_in": (_constant_opacity, lambda o: [
        (None, lambda: [manim.FadeOut(o["sq"])], None), (None, lambda: [manim.FadeIn(o["sq"])], None)],
        ["sq"], "sq"),
    # a fill whose colour is a constant and whose opacity follows a tracker, recoloured blue between a
    # suspension and a resume: the resume puts red back
    "z_live_and_constant_fill_restored": (_live_and_constant_fill, lambda o: [
        (o["sq"].suspend_updating, lambda: [o["sq"].animate.set_fill(BLUE)], o["sq"].resume_updating),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    # a constant colour follower's Indicate (there and back) between a suspension and a resume: it ends red
    "z_indicate_back_to_constant_colour": (_constant_colour, lambda o: [
        (o["sq"].suspend_updating, lambda: [manim.Indicate(o["sq"])], o["sq"].resume_updating),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    "z_constant_restored_at_resume": (lambda s: _opacity_follower(s, 0.8), lambda o: [
        (o["sq"].suspend_updating, lambda: [o["sq"].animate.set_opacity(0)], o["sq"].resume_updating),
        (None, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    # a constant follow and a follow of a still dot cleared, then a wait and a move of the square
    "z_constant_cleared": (lambda s: _opacity_follower(s, 0.8), lambda o: [
        (o["sq"].clear_updaters, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
    "z_still_place_cleared": (_mover, lambda o: [
        (o["sq"].clear_updaters, lambda: [manim.Wait(0.5)], None)], ["sq"], "sq"),
}


def _held(plays, carrier):
    """`plays`, the follow's carrier (a name, or a tuple of them) suspended before the first
    (`suspend_updating()`): its copies are born suspended, so the release draws the play
    alone, as the freeze does."""
    def held(o):
        steps = plays(o)
        before = steps[0][0]

        def first():
            for k in (carrier,) if isinstance(carrier, str) else carrier:
                o[k].suspend_updating()
            if before is not None:
                before()
        return [(first, *steps[0][1:]), *steps[1:]]
    return held


# The leaves (`animation/copies.py` `LEAF_NAMES`): per pinned class, which of VMobject's copy, interpolation,
# become and family methods it or a class between it and VMobject defines (`LEAF_METHODS`); a leaf defines none
LEAF_NAMES = ("VMobject", "Polygram", "Polygon", "Rectangle", "Square", "Triangle", "RegularPolygon", "Arc", "Circle",
              "Dot", "Ellipse", "Line")
LEAF_METHODS = ("copy", "__deepcopy__", "interpolate", "interpolate_color", "become", "get_family",
                "family_members_with_points", "add", "remove", "add_to_back", "align_family", "align_points",
                "pointwise_become_partial", "set_submobjects")


def leaves() -> dict:
    out = {}
    for name in LEAF_NAMES:
        cls = getattr(manim, name)
        mro = cls.__mro__[:cls.__mro__.index(manim.VMobject)]
        out[name] = sorted({m for c in mro for m in LEAF_METHODS if m in vars(c)})
    return out


def _write_compact(name: str, cases: list, generator: str, **header):
    """`_golden.write`'s document, each case on a line of its own, written without spaces (the frames rows
    are long): the values `json.load` reads are the same."""
    import json

    from _golden import ROOT

    if manim.__version__ != "0.20.1":
        sys.exit(f"goldens are made with Manim CE 0.20.1, not {manim.__version__}")
    out = ROOT / "tests" / "parity" / "goldens" / f"{name}.json"
    head = {**header, "manim": "0.20.1", "generator": Path(generator).resolve().relative_to(ROOT).as_posix()}
    lines = [json.dumps(c, sort_keys=True, separators=(",", ":")) for c in cases]
    top = json.dumps(head, sort_keys=True, separators=(",", ":"))[:-1]
    out.write_text(top + ',"cases":[\n' + ",\n".join(lines) + "\n]}\n")
    return out


def _frames_played(setup, plays, watch, own) -> dict:
    played: list = []
    return {"frames": run_frames(setup, plays, watch, own, played=played), "played": played}


def main() -> None:
    """`--cases a,b`: only those cases of the tables, each written in place of (or after) its
    namesake in the existing golden, every other entry kept as it is. The golden is written as the
    three files of `FILES`, each entry to its table's."""
    only = next((a.split("=", 1)[1].split(",") for a in sys.argv if a.startswith("--cases=")), None)
    if only:
        named = {*CLASSES, *NARROWING, *CENSUS, *AFTER, *FAIL_CLOSED, *MODEL_ROWS, *SAME_CHANNEL, *NON_SUSPENDING,
                 *LINEAR, *SUBJECTS, *KINDS, *REMEDY_ROWS}
        if set(only) - named:
            sys.exit(f"no such case: {sorted(set(only) - named)}")
    with tempfile.TemporaryDirectory() as media:
        _settle(media)
        rows = [consumption(name, make) for name, make in CLASSES.items() if not only or name in only]
        cases = [] if only else [{"case": name, "mid": run(*spec)} for name, spec in CASES.items()]
        cases += [] if only else [{"case": name, "each": run_each(*spec)} for name, spec in EACH.items()]
        for table, own, every in ((NARROWING, False, False), (CENSUS, True, False), (AFTER, True, True),
                                  (FAIL_CLOSED, True, False), (MODEL_ROWS, True, False), (SAME_CHANNEL, True, False),
                                  (NON_SUSPENDING, True, False), (LINEAR, True, False), (SUBJECTS, True, False),
                                  (KINDS, True, False), (REMEDY_ROWS, True, True)):
            if only:
                table = {k: v for k, v in table.items() if k in only}
            cases += [{"case": name, "watch": watch,
                       "carrier": carrier if isinstance(carrier, str) else list(carrier),
                       **({"every": True} if every else {}),
                       **(_frames_or_raised(setup, plays, watch, own, every) if every else
                          _frames_played(setup, plays, watch, own)),
                       "held": run_frames(setup, _held(plays, carrier), watch, own, every)}
                      for name, (setup, plays, watch, carrier) in table.items()]
    if "--check" in sys.argv:
        for r in rows:
            print(r["class"], np.round(r["live"], 4), np.round(r["held"], 4))
        for c in cases:
            if "raises" in c:
                print(c["case"], "live raises:", c["raises"])
            elif "frames" in c:
                apart = max(1.0 if a[w][2:] != b[w][2:] else
                            float(np.max(np.abs(np.r_[a[w][0], a[w][1]] - np.r_[b[w][0], b[w][1]])))
                            for a, b in zip(c["frames"], c["held"], strict=True) for w in range(len(a)))
                print(c["case"], f"live vs held: {apart:.5f}",
                      [[np.round(r[0], 4).tolist(), np.round(r[1], 3).tolist(), r[2], r[3]]
                       for r in (c["frames"][0][0], c["frames"][len(c["frames"]) // 2][0], c["frames"][-1][0])])
            else:
                print(c["case"], np.round(c["mid"] if "mid" in c else c["each"], 4))
        return
    if only:
        import json

        goldens = Path(__file__).resolve().parents[1] / "goldens"
        old = [c for name in FILES for c in json.loads((goldens / f"{name}.json").read_text())["cases"]]
        new_rows = {r["class"]: r for r in rows}
        new = {c["case"]: c for c in cases}
        kept = [new.pop(c["case"], c) if "case" in c else new_rows.pop(c["class"], c) for c in old]
        last = max((i for i, c in enumerate(kept) if "class" in c), default=-1)  # class rows stay first
        kept[last + 1:last + 1] = list(new_rows.values())
        rows, cases = [], [*kept, *new.values()]
    for name, tables in FILES.items():
        mine = [c for c in [*rows, *cases] if _file_of(c) == name]
        out = _write_compact(name, mine, __file__, fps=FPS, frame=MID, **({"leaves": leaves()} if not tables else {}),
                             probe="square: centre x, centre y, fill opacity, stroke opacity; line: start x, y, end "
                                   "x, y; group: a's centre y, b's centre y; frames (the narrowing's cases): per frame "
                                   "of the play and once after it, per watched object, [box x min, y min, x max, y "
                                   "max], [fill RGBA, stroke RGBA, stroke width] of its first member with points, in "
                                   "the scene's family, members with points")
        print(f"{out.name}: {len(mine)} entries")


# The golden in three files, each under the size a golden keeps to: the admissions' keyword rows and their
# subject and updater-kind rows apart from the rest (`play_copies.json`, with the class rows and `leaves`)
FILES = {"play_copies": (), "play_copies_keywords": ("SAME_CHANNEL", "NON_SUSPENDING", "LINEAR"),
         "play_copies_subjects": ("SUBJECTS", "KINDS")}


def _file_of(entry) -> str:
    """The file of `FILES` an entry is written to."""
    name = entry.get("case")
    for file, tables in FILES.items():
        if any(name in globals()[t] for t in tables):
            return file
    return "play_copies"


if __name__ == "__main__":
    main()
