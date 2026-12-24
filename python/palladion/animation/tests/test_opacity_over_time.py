"""Fills, opacities and places over a film, with updaters that come and go: random films of a ring made without a
fill and a disc made with one, against a replay of each film by plain numbers, a frame at a time, as Manim runs it.
What a film builds is what the replay gives, and a film is refused only for a thing the replay names."""

from __future__ import annotations

import random
import re

import pytest

import palladion as P
from palladion.animation import bake
from palladion.ir.diagnostics import DiagnosticError

from . import golden
from .conftest import pld_ir  # noqa: F401

FRAMES = 3
AREAS = {"left": P.Area(-6, -3, -2, 3, "left"), "right": P.Area(1, -2, 6, 2, "right")}
SETS = "attach", "detach", "clear", "suspend", "resume"  # what takes no time
BAKE_LIMITS = ("a bake does not step around a hold yet|two writers of one property|first writes|"
               "a value another clip animates before or within the bake's window")


def updaters(v, w) -> dict:
    """What an updater does to its object at a frame, by the values of two trackers (functions of no argument)."""
    return {"opacity": lambda m: m.set_opacity(v()), "fill": lambda m: m.set_fill(P.BLUE, opacity=w()),
            "stroke": lambda m: m.set_stroke(opacity=v()), "place": lambda m: m.set_x(w())}


DOES = [*updaters(None, None)]


def written(rng: random.Random, still: bool) -> list:
    """A film as a list of `(what, of whom, argument)`; a list among them is one play, its items in turn, and an
    animation named `in a group` is in an `AnimationGroup`, which holds the updaters of what it moves. `still`: the
    trackers keep their values."""
    film, on = [], set()
    for _ in range(rng.randint(3, 9)):
        lines, who = len(film), rng.choice(["ring", "ring", "ring", "disc"])
        what = rng.choice(["attach", "attach", "detach", "clear", "value", "value", "fill", "opacity", "group", "place",
                           "suspend", "resume"])
        if what == "attach":
            kind = rng.choice([k for k in DOES if (who, k) not in on] or ["none"])
            if kind == "none":
                continue
            on.add((who, kind))
            film.append((what, who, kind))
        elif what == "detach":
            kinds = sorted(k for h, k in on if h == who)
            if kinds:
                film.append((what, who, kind := rng.choice(kinds)))
                on.discard((who, kind))
                film.append(("value", rng.choice("vw"), rng.choice([.2, .4, .9])))
        elif what in ("clear", "suspend", "resume"):
            film.append((what, who, None))
            if what == "clear":
                on = {(h, k) for h, k in on if h != who}
        elif what == "place":
            film.append((what, who, rng.choice(sorted(AREAS))))
        elif what != "value" and rng.random() < .25:
            film.append((what + " in a group", who, rng.choice([0., .3, .7])))
        else:
            film.append((what, rng.choice("vw") if what == "value" else who, rng.choice([0., .3, .5, .7, 1.])))
        if len(film) > lines > 0 and film[-1][0] not in SETS and film[-2][0] not in SETS and rng.random() < .3:
            last = film.pop()
            film[-1] = [*(film[-1] if isinstance(film[-1], list) else [film[-1]]), last]
    film.append(("value", "v", .6))
    calm = {"value": lambda x: ("wait", None, None)} if still else {}
    return [[calm.get(x[0], lambda x: x)(x) for x in p] if isinstance(p, list) else calm.get(p[0], lambda x: x)(p)
            for p in film]


def replayed(film: list) -> tuple[list, set, set]:
    """`{(who, what): value}` at each frame, what of the film no line of it says, so that it may be refused, and
    `(frame, who)` where the updaters of `who` change."""
    looks = {"ring": dict(has=False, fill=0., stroke=1., x=-1., y=0.), "disc": dict(has=True, fill=.8, stroke=1., x=1., y=0.)}
    said = {"ring": False, "disc": True}  # whether it has a fill, by the lines alone
    values, on, frames, why = {"v": 1., "w": .5}, {"ring": [], "disc": []}, [], set()
    moved, edges = set(), set()  # `moved`: what an updater has moved
    held = set()  # whose updaters are suspended

    def shown():
        return {(h, k): look[k] for h, look in looks.items() for k in ("fill", "stroke", "x", "y")}

    frames.append(shown())
    for play in film:
        for what, who, arg in play if isinstance(play, list) else [play]:
            if what in SETS:
                edges.add((len(frames) - 1, who))
            if what == "attach":
                on[who].append(arg)
                continue
            if what in ("detach", "clear"):
                on[who] = [k for k in on[who] if what == "detach" and k != arg]
                continue
            if what in ("suspend", "resume"):
                held = held | {who} if what == "suspend" else held - {who}
                continue
            grouped, what = " in a group" in what, what.partition(" ")[0]
            still = held if not grouped else {*looks} if what == "group" else held | {who}
            goes = {}  # (who, look) -> (from, to)
            if what == "wait":
                pass
            elif what == "value":
                start = values[who]
            elif what in ("opacity", "group"):
                for h in looks if what == "group" else (who,):
                    goes[h, "stroke"] = looks[h]["stroke"], arg
                    if looks[h]["has"]:
                        goes[h, "fill"] = looks[h]["fill"], arg
                        if not said[h] and ("fill" not in on[h] or h in still):
                            why.add("a line written without knowing of the fill an updater gave")
            elif what == "fill":
                goes[who, "fill"] = looks[who]["fill"], arg
                said[who] = arg != 0
                if "opacity" in on[who] and who not in held and looks[who]["has"] != (arg != 0):
                    why.add("a fill given or taken while set_opacity runs")
                looks[who]["has"] = arg != 0
            else:
                area = AREAS[arg]
                goes[who, "x"], goes[who, "y"] = (looks[who]["x"], area.x0 + .5), (looks[who]["y"], area.y1 - .5)
                if "place" in on[who] and who not in still:
                    why.add("a place an updater sets while it is moved")
                if who in moved:
                    why.add("a place no line knows, after an updater has moved it")
            for k in range(1, FRAMES + 1):
                p = k / FRAMES
                if what == "value":
                    values[who] = start + (arg - start) * p
                for (h, name), (a, b) in goes.items():
                    looks[h][name] = a + (b - a) * p
                for h, kinds in on.items():
                    look = looks[h]
                    for kind in () if h in still else kinds:
                        if kind == "opacity":
                            look["stroke"] = values["v"]
                            if look["has"]:
                                look["fill"] = values["v"]
                        elif kind == "fill":
                            look["fill"], look["has"] = values["w"], True
                        elif kind == "stroke":
                            look["stroke"] = values["v"]
                        else:
                            look["x"] = values["w"]
                            moved.add(h)
                frames.append(shown())
    return frames, why, edges


def scene(film: list, declared: bool, still: bool):
    s = P.Scene(fps=10)
    things = {"ring": P.Circle(radius=.5, key="ring").shift(P.LEFT), "disc": P.Circle(radius=.5, fill_opacity=.8, key="disc").shift(P.RIGHT)}
    values = {"v": P.ValueTracker(1), "w": P.ValueTracker(.5)}
    group = P.VGroup(*things.values())
    s.add(group, *values.values())
    read = (lambda: 1., lambda: .5) if still else (values["v"].get_value, values["w"].get_value)
    fns = {(h, k): fn for h in things for k, fn in updaters(*read).items()}

    def item(what, who, arg):
        slow = dict(run_time=FRAMES / 10, rate_func=P.linear)
        if " in a group" in what:
            return P.AnimationGroup(item(what.partition(" ")[0], who, arg))
        if what == "attach":
            return P.AddUpdater(things[who], fns[who, arg])
        if what == "detach":
            return P.RemoveUpdater(things[who], fns[who, arg])
        if what in ("clear", "suspend", "resume"):
            return {"clear": P.ClearUpdaters, "suspend": P.SuspendUpdating, "resume": P.ResumeUpdating}[what](things[who])
        if what == "wait":
            return P.Wait(FRAMES / 10)
        if what == "value":
            return values[who].animate(**slow).set_value(arg)
        if what == "place":
            return things[who].animate(**slow).place_in(AREAS[arg])
        if what == "fill":
            return things[who].animate(**slow).set_fill(opacity=arg)
        return (group if what == "group" else things[who]).animate(**slow).set_opacity(arg)

    if declared:
        s.timeline = P.Sequential(*(item(*x) for play in film for x in (play if isinstance(play, list) else [play])))
    else:
        for play in film:
            s.play(P.Sequential(*(item(*x) for x in play)) if isinstance(play, list) else item(*play))
    return s


@pytest.mark.parametrize("baked", [False, True], ids=["traced", "baked"])
@pytest.mark.parametrize("seed", range(40))
def test_a_film_is_what_its_replay_gives(seed, baked, pld_ir, tmp_path):  # noqa: F811
    rng = random.Random(seed)
    film, declared = written(rng, baked), rng.random() < .4
    frames, why, edges = replayed(film)
    try:
        s = scene(film, declared, baked)
        if baked and any(x[0] == "attach" for x in film):
            with bake.forced(s):
                bake.provide(s, bake.record(s))
                ev = golden.Evaluated(pld_ir, s, tmp_path)
        else:
            ev = golden.Evaluated(pld_ir, s, tmp_path)
    except (ValueError, NotImplementedError, DiagnosticError) as e:
        assert why or baked and re.search(BAKE_LIMITS, str(e)), (film, declared, str(e))
        return
    for f, want in enumerate(frames):
        for who in ("ring", "disc"):
            if baked and (f, who) in edges:
                continue  # a bake shows its first step on that frame, and a traced updater on the next
            p = ev.points(who, f)
            got = {"fill": ev.prop(who, "fill_opacity", f)[0], "stroke": ev.prop(who, "stroke_opacity", f)[0],
                   "x": (p[:, 0].min() + p[:, 0].max()) / 2, "y": (p[:, 1].min() + p[:, 1].max()) / 2}
            for what, v in got.items():
                assert v == pytest.approx(want[who, what], abs=1e-6), (film, declared, f, who, what)


def test_a_frame_of_a_film_alone_is_the_films(tmp_path):
    """What a shape has over the film is decided the same where one frame is written (`Scene.to_wire(at=...)`)."""
    from palladion.timeline.tests.oneframe_plugin import Builder, compare

    builder, asked, did = Builder(tmp_path.resolve()), 0, set()
    for seed in range(40):
        rng = random.Random(seed)
        film, declared = written(rng, False), rng.random() < .4
        try:
            s = scene(film, declared, False)
            s.to_wire()
        except (ValueError, NotImplementedError, DiagnosticError):
            continue
        got = compare(s, builder, 4)
        assert not got["wrong"] and got["whole_same"] and not got["none"], (film, declared, got)
        asked += got["frames"]
        did |= {x[2] if x[0] == "attach" else x[0] for p in film for x in (p if isinstance(p, list) else [p])}
    assert asked > 60 and did >= {"opacity", "fill", "stroke", "place", "detach", "clear", "suspend"}, (asked, did)


def test_shapes_made_quickly_have_the_fill_their_setters_would_say(monkeypatch):
    """`StyleMixin._first_paint` against `set_color`, `set_fill` and `set_stroke`: each film the same bytes, or the same
    refusal."""
    from palladion.mobject import style

    def told(film, declared):
        try:
            return scene(film, declared, False).to_wire()  # one line: a wire holds its caller's
        except (ValueError, NotImplementedError, DiagnosticError) as e:
            return type(e), str(e)

    wires = 0
    for seed in range(40):
        rng = random.Random(seed)
        film, declared = written(rng, False), rng.random() < .4
        got = []
        for quick in (True, False):
            with monkeypatch.context() as m:
                if not quick:
                    m.setattr(style, "_own_setters", lambda cls: True)
                got.append(told(film, declared))
        assert got[0] == got[1], (film, declared)
        wires += isinstance(got[0], bytes)
    assert wires > 15
