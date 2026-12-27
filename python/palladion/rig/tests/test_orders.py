"""Who has what goes by the order of the film and by nothing else: not by when a line made an act, by which timeline it is in or by which of two that play
together is named first. Whatever way of writing it, a thing is where it is when every act is a play of its own."""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl
from .test_holding import FPS, R, frames

LIES, HAND, DOWN = (-1.2, 2.6), (-1.0, 2.9), (-.9, 2.8)


class Stage:
    """What there is: a girl, another beside her, a cup, a pen of two parts and a rope."""

    def __init__(self):
        self.g, self.h = girl(), girl().stretch(-1, 0, about_point=P.ORIGIN).shift((-2.3, 0, 0))
        self.cup = P.Square(.2, key="cup").move_to((*LIES, 0))
        self.pen = P.VGroup(P.Rectangle(width=.5, height=.05, key="pen"), P.Dot(radius=.02, key="nib").move_to((.25, 0, 0))).move_to((*LIES, 0))
        self.rope = P.Line((-1.3, 4, 0), (-1.3, 1, 0), key="rope")

    def all(self) -> list:
        return [self.g, self.h, self.cup, self.pen, self.rope]

    def copy(self) -> Stage:
        new = object.__new__(Stage)
        new.__dict__.update({k: v.copy() for k, v in vars(self).items()})
        new.cup.node.key, new.pen[0].node.key = "cup", "pen"
        return new


def act(of, *poses):
    """What makes an act of so many poses, `(second, what the right hand does, more)`."""
    return lambda: P.Act(of, {t: {R: hand, **dict(*more)} for t, hand, *more in poses})


#: What happens: steps one after another, each some acts side by side.
HAPPENS = {
    "carries it": lambda c: [[act(c.g, (.8, {"at": c.cup, "by": (.05, 0), "holds": c.cup}))], [act(c.g, (.8, {"at": HAND, "turn": .3}))]],
    "puts it down": lambda c: [[act(c.g, (.8, {"at": c.cup, "by": (.05, 0), "holds": c.cup}))], [act(c.g, (.8, {"at": DOWN, "holds": None}))], [act(c.g, (.8, {"at": None}))]],
    "takes it twice": lambda c: [[take := act(c.g, (.8, {"at": c.cup, "holds": c.cup}))], [act(c.g, (.8, {"at": DOWN, "holds": None}))], [take], [act(c.g, (.8, {"at": HAND, "turn": .3}))]],
    "hands it on": lambda c: [[act(c.g, (.8, {"at": c.cup, "holds": c.cup}))],
                              [act(c.g, (.8, {"at": HAND}), (2.0, {"at": HAND})), act(c.h, (1.4, {"at": c.cup, "holds": c.cup}), (2.0, {"at": (-1.5, 2.7)}))],
                              [act(c.g, (.8, {"at": None})), act(c.h, (.8, {"at": (-1.6, 2.5), "holds": None}))]],
    "hands it on as she turns": lambda c: [[act(c.g, (.8, {"at": c.cup, "holds": c.cup}))],
                                           [act(c.h, (1.2, {"at": c.cup, "holds": c.cup}), (2.0, {"at": (-1.5, 2.7)})), act(c.g, (.8, {"at": HAND, "turn": .5}))]],
    "they have it by turns": lambda c: [[act(c.g, (.8, {"at": c.cup, "holds": c.cup}), (1.8, {"at": HAND})), act(c.h, (1.4, {"at": c.cup, "holds": c.cup}), (1.8, {"at": (-1.3, 2.75)}))],
                                        [act(c.g, (.6, {"at": c.cup, "holds": c.cup}), (1.2, {"at": HAND})), act(c.h, (1.2, {"at": None}))]],
    "writes with a pen": lambda c: [[act(c.g, (.8, {"at": c.pen, "holds": c.pen}))], [act(c.g, (.8, {"at": HAND}))], [act(c.g, (.8, {"at": (-1.1, 2.4), "with": c.pen[1], "aims": "down"}))],
                                    [act(c.g, (.8, {"at": DOWN, "with": "palm", "turn": 0, "holds": None}))]],
    "is round a rope and lets go": lambda c: [[act(c.g, (.8, {"at": (-1.3, 2.9), "round": c.rope}))], [act(c.g, (.6, {"round": None}))], [act(c.g, (.8, {"at": c.cup, "holds": c.cup}))],
                                              [act(c.g, (.8, {"at": DOWN, "holds": None}))]],
}


def played(s, c, steps):
    for step in steps:
        s.play(*(make() for make in step))


def of_one(group, **how):
    def whole(s, c, steps):
        return group(*(made[0] if len(made := [make() for make in step]) == 1 else P.Parallel(*made) if group is P.Sequential else P.AnimationGroup(*made) for step in steps), **how)

    return whole


def made_first(s, c, steps):
    for step in [[make() for make in step] for step in steps]:
        s.play(*step)


def each_made_once(s, c, steps):
    once = {}
    for step in steps:  # the one that is done twice is played again
        s.play(*(once[make] if make in once else once.setdefault(make, make()) for make in step))


def of_copies(s, c, steps):
    once = {make: make() for step in steps for make in step}
    s.play(P.Sequential(*(P.Parallel(*(once[make].copy() for make in step)) for step in steps)).copy())


def the_other_first(s, c, steps):
    for step in steps:
        s.play(*(make() for make in reversed(step)))


def made_and_never_played(s, c, steps):
    for step in steps:
        [make() for make in step]
        act(c.h, (.5, {"at": c.cup, "holds": c.cup}))()
        s.play(*(make() for make in step))


def after_an_edit(s, c, steps):
    for step in steps:
        c.cup.shift((.3, 0, 0)), c.cup.shift((-.3, 0, 0))
        s.play(*(make() for make in step))


def declared(s, c, steps):
    s.timeline = P.Sequential(of_one(P.Sequential)(s, c, steps), P.Wait(.6))


#: And how it is written.
WRITTEN = {
    "the other first": the_other_first, "all made before the first is played": made_first, "with some that nobody plays": made_and_never_played, "after an edit": after_an_edit,
    "each act made once": each_made_once, "a sequence of copies": of_copies,
    "a sequence": lambda s, c, steps: s.play(of_one(P.Sequential)(s, c, steps)), "a succession": lambda s, c, steps: s.play(of_one(P.Succession)(s, c, steps)),
    "a group": lambda s, c, steps: s.play(of_one(P.AnimationGroup, lag_ratio=1)(s, c, steps)), "a timeline": declared, "copies": played, "one": played,
}


def filmed(happens, written, tmp, pld_ir) -> tuple:  # noqa: F811
    """Where cup and pen are at each frame and how they are turned, and where the script says they are after it all."""
    c, s = Stage(), P.Scene(fps=FPS)
    c = c.copy() if written == "copies" else c
    s.add(*c.all())
    lay = np.array([c.cup.get_center()[:2], c.pen[0].get_center()[:2]], float)
    WRITTEN[written](s, c, HAPPENS[happens](c))
    says = None if written == "a timeline" else np.array([c.cup.get_center()[:2], c.pen[0].get_center()[:2]], float)
    if written != "a timeline":
        s.wait(.6)
    return s, middles(frames(s, tmp, pld_ir, "cup", "pen"), lay), says


def middles(x, lay) -> np.ndarray:
    """Of things that lay there as they were made."""
    a, (u, v) = x[:, :, 2], np.reshape(lay, (-1, 2)).T
    return np.stack([x[:, :, 0] + np.cos(a) * u - np.sin(a) * v, x[:, :, 1] + np.sin(a) * u + np.cos(a) * v, a], axis=2)


KEPT: dict = {}


def one_by_one(happens, tmp, pld_ir) -> tuple:  # noqa: F811
    if happens not in KEPT:
        KEPT[happens] = filmed(happens, "one", tmp, pld_ir)[1:]
    return KEPT[happens]


def angles_apart(a, b):
    return np.abs(np.remainder(a - b + np.pi, 2 * np.pi) - np.pi).max()


@pytest.mark.parametrize("written", [w for w in WRITTEN if w != "one"])
@pytest.mark.parametrize("happens", HAPPENS)
def test_a_thing_is_where_it_is_however_it_is_written(happens, written, pld_ir, tmp_path) -> None:  # noqa: F811
    was, said = one_by_one(happens, tmp_path, pld_ir)
    s, x, says = filmed(happens, written, tmp_path, pld_ir)
    ends = np.cumsum([.8, *{"hands it on": (2.0, .8), "hands it on as she turns": (2.0,), "they have it by turns": (1.2,), "is round a rope and lets go": (.6, .8, .8)}.get(
        happens, [.8] * (len(HAPPENS[happens](Stage())) - 1))])
    ends += 1.0 if happens == "they have it by turns" else 0.0
    assert abs(len(x) - len(was)) < 2
    for t in ends:  # in a group what comes to rest after an act does so before its end, and else after it
        k = min(round(t * FPS), len(x) - 1, len(was) - 1)
        assert np.allclose(x[k, :, :2], was[k, :, :2], atol=.02), (t, x[k, :, :2].round(3).tolist(), was[k, :, :2].round(3).tolist())
    assert np.allclose(x[-1, :, :2], was[-1, :, :2], atol=1e-3) and angles_apart(x[-1, :, 2], was[-1, :, 2]) < 1e-2, (x[-1].tolist(), was[-1].tolist())
    assert np.linalg.norm(np.diff(x[:, :, :2], axis=0), axis=2).max() < .25, x[:, :, :2]
    assert np.allclose(x[-1, :, :2], said, atol=2e-3), (x[-1].tolist(), said.tolist())
    if says is not None:
        assert np.allclose(says, said, atol=1e-3), (says.tolist(), said.tolist())
    assert s.to_wire() == s.to_wire()  # what an act has learned is no more by another writing of it


@pytest.mark.parametrize("happens", HAPPENS)
def test_a_frame_by_itself_has_it_there(happens, pld_ir, tmp_path) -> None:  # noqa: F811
    import json
    from fractions import Fraction

    s, _, _ = filmed(happens, "a sequence", tmp_path, pld_ir)
    x = frames(s, tmp_path, pld_ir, "cup", "pen")
    for k in range(12, len(x), 17):
        (tmp_path / "a.wire").write_bytes(s.to_wire(at=Fraction(k, FPS)))
        run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
        run("build", str(tmp_path / "a.wire"), "-o", str(tmp_path / "a.pldn"))
        ids = {n.get("key"): str(n["id"]) for n in json.loads(run("dump", str(tmp_path / "a.pldn")))["composition"]["nodes"]}
        row = json.loads(run("evaluate", str(tmp_path / "a.pldn"), "--frames", f"{k}:{k + 1}").splitlines()[0])["nodes"]
        for i, key in enumerate(("cup", "pen")):
            m = np.array([float.fromhex(v) for v in row[ids[key]]["world"]])
            assert np.allclose((*m[12:14], np.arctan2(m[1], m[0])), x[k, i, :3], atol=1e-9), (k, key)


WIRE = """
import hashlib, palladion as P
from palladion.rig.tests.test_holding import R, with_thumbs, FPS
from palladion.rig.tests.test_orders import HAPPENS, Stage, played
out = hashlib.sha256()
for name in HAPPENS:
    c, s = Stage(), P.Scene(fps=FPS)
    s.add(*c.all())
    played(s, c, HAPPENS[name](c))
    out.update(s.to_wire())
s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)  # who takes nothing, too
s.add(g)
s.play(P.Act(g, {.5: {R: {"at": (-1, 2.8), "fingers": "up", "lies": "before", "with": "wrist"}}, 1.0: {R: {"at": (-1, 2.4), "hold": 1}}, 1.6: {R: {"at": None}}}))
out.update(s.to_wire())
print(out.hexdigest())
"""


def test_the_package_is_the_same_whatever_order_the_process_has_its_sets_in() -> None:
    root = Path(P.__file__).parents[1]
    seen = {subprocess.run([sys.executable, "-W", "ignore", "-c", WIRE], env={**os.environ, "PYTHONHASHSEED": str(seed), "PYTHONPATH": f"{root}{os.pathsep}{os.environ.get('PYTHONPATH', '')}"},
                           capture_output=True, text=True, check=True).stdout for seed in (1, 2, 3)}
    assert len(seen) == 1


def test_an_act_that_nobody_plays_has_done_nothing(pld_ir, tmp_path) -> None:  # noqa: F811
    """Of a figure that isn't even in the scene."""
    c, s = Stage(), P.Scene(fps=FPS)
    s.add(c.g, c.cup)
    act(c.h, (.5, {"at": c.cup, "holds": c.cup}))()
    s.play(P.Act(c.g, {.8: {R: {"at": c.cup, "holds": c.cup}}, 1.4: {R: {"at": HAND}}}))
    assert np.allclose(c.cup.get_center()[:2], HAND, atol=1e-3) and np.allclose(middles(frames(s, tmp_path, pld_ir, "cup"), LIES)[-1, 0, :2], HAND, atol=5e-3)
    assert [f() for f, _ in c.cup.__dict__["_lent"].hands] == [c.g]


@pytest.mark.parametrize("again", ["played twice", "with its copy"])
def test_a_timeline_used_twice_does_it_all_twice(again, pld_ir, tmp_path) -> None:  # noqa: F811
    """Each time the cup is taken from where it lies then, by an act that knows when that is."""
    c, s = Stage(), P.Scene(fps=FPS)
    s.add(*c.all())
    there = P.Sequential(act(c.g, (.8, {"at": c.cup, "holds": c.cup}), (1.6, {"at": HAND}))(), act(c.g, (.8, {"at": DOWN, "holds": None}))())
    if again == "played twice":
        s.play(there)
        s.play(there)
    else:
        s.play(P.Sequential(there, there.copy()))
    assert np.allclose(c.cup.get_center()[:2], DOWN, atol=1e-3)
    s.wait(.6)
    x = middles(frames(s, tmp_path, pld_ir, "cup"), LIES)[:, 0, :2]
    for t, p in ((.8, LIES), (1.6, HAND), (2.4, DOWN), (3.2, DOWN), (4.0, HAND), (4.8, DOWN), (5.4, DOWN)):
        assert np.allclose(x[min(round(t * FPS), len(x) - 1)], p, atol=.02), (t, x[min(round(t * FPS), len(x) - 1)].tolist(), p)


def test_what_is_done_with_a_thing_is_judged_when_the_act_begins() -> None:
    c, s = Stage(), P.Scene(fps=FPS)
    s.add(c.g, c.pen)
    take, use = P.Act(c.g, {.8: {R: {"at": c.pen, "holds": c.pen}}}), P.Act(c.g, {.8: {R: {"at": (-1.1, 2.4), "with": (LIES[0] + .25, LIES[1]), "aims": "down"}}})  # its end as it lies now
    s.play(take)
    s.play(P.Act(c.g, {.8: {R: {"at": HAND, "turn": .4}}}))
    s.play(use)
    assert np.allclose(c.pen[1].get_center()[:2], (-1.1, 2.4), atol=1e-2)
    empty = P.Act(c.h, {.8: {R: {"at": (-1.5, 2.4), "aims": "down"}}})
    with pytest.raises(ValueError, match="holds nothing yet"):
        s.play(empty)
