"""Every way of saying how a figure stands in some of its drawings, played in every way a film may play it: one table (`WAYS`), one film (`played_through`), and what holds in all of them."""

from __future__ import annotations

import math
import sys
from typing import Callable, NamedTuple

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401
from palladion.rig.passing import MISSES
from palladion.rig.reads import now
from palladion.rig.stances import composed

from .as_it_was import NEAR, evaluated, sums
from .evaluation import iter_values
from .test_figure import place, values, watched
from .test_stances import BENDS, CHAINS, COATS, SEATED, STANDS, outline

ARMS = {"right elbow": (.35, 2.0), "right hand": (.3, 1.45)}  # the hand hangs nearer to the hips than the elbow
NODS = {"chest": -.6, "right elbow": 1.8}


class Way(NamedTuple):
    """A figure as it was declared: `stands`, of each of its stances where joints and marks are said to be; `drawn`, of each part and stance the corners of what was drawn; `plain`: what is no drawing of a
    stance; `swings`: how long what hangs on it still swings."""

    g: P.Rig
    stands: dict[str, dict]
    drawn: dict[str, dict]
    plain: dict[str, list] = {}
    swings: float = 0.0


def figure() -> P.Rig:
    return P.Rig(joints={**STANDS, **ARMS}, chains={**CHAINS, "arm": "chest elbow hand"}, sides=("arm", "leg"), profile="right", alive=0)


def shape(corners, key=None) -> P.Polygon:
    return P.Polygon(*((x, y, 0) for x, y in corners), color=P.WHITE, fill_opacity=1, stroke_width=0, key=key)


def both(places: dict) -> dict:
    """With "knee" said of the left one and the right one."""
    return {a: p for n, p in places.items() for a in ([n] if n in STANDS or f"right {n}" not in STANDS else [f"left {n}", f"right {n}"])}


def put(g: P.Rig, drawings: dict, on, name="coat", hangs=0) -> dict:
    """Gives the figure a part with these drawings; back: these. On the back it goes on straight below the hips, unless it `hangs`, and swings."""
    g.add(P.Drawings({n: shape(c, f"{name} {n}") for n, c in drawings.items()}), on=on, name=name, hangs=hangs if on == "back" else None)
    for n, one in g._staged[name].part._ones.items():
        one.node.key = f"{name} {n} there"
    return {name: drawings}


def by_places(on="back", stances=("sit",), hangs=0, swings=0.0, **more) -> Way:
    g, says = figure(), {"sit": SEATED, "bend": BENDS}
    for n in stances:
        g.drawn(n, says[n], **more)
    return Way(g, {n: both(says[n]) for n in stances}, put(g, {n: COATS[n] for n in ("stand", *stances)}, on, hangs=hangs), swings=swings)


def by_a_list() -> Way:
    way = by_places((n for n in ["chest", "hips", "right knee", "head"]))
    way.g.add(shape(COATS["stand"], "plain"), on=["chest", "hips", "right knee", "head"])  # of the figure as it was made, by the same joints
    return way._replace(plain={"plain": COATS["stand"]})


def by_a_pose(**places) -> Way:
    g, twin = figure(), figure().set_pose(NODS)
    g.drawn("nods", places or None, made_for=NODS)
    stands = {j: tuple(twin[j].get_center()[:2]) for j in ("hips", "chest", "right elbow", "right hand", "right foot")} | places
    return Way(g, {"nods": stands}, put(g, {"stand": COATS["stand"], "nods": COATS["bend"]}, "back"))


def with_marks(after: bool, part: bool = True) -> Way:
    g = figure()
    marks = lambda: g.mark({"button": (0, 2.2)}, on="chest").mark({"pearl": (.05, 2.1)}, on="button")  # noqa: E731
    said = SEATED if after else {**SEATED, "button": (-.1, 1.5)}
    if not after:
        marks()
    g.drawn("sit", said)
    if after:
        marks()
    return Way(g, {"sit": both(said)}, put(g, {n: COATS[n] for n in ("stand", "sit")}, "button hips") if part else {})


def with_the_same_points() -> Way:
    g = figure().drawn("sit", SEATED)
    way = Way(g, {"sit": both(SEATED)}, put(g, {"stand": COATS["stand"], "sit": COATS["sit"][:3] + COATS["sit"][4:]}, "back"))
    assert g._staged["coat"].part.apart is None, "they are one path"
    return way


def on_a_joint() -> Way:
    g = figure().drawn("sit", SEATED)
    return Way(g, {"sit": both(SEATED)}, put(g, {"stand": [(-.1, 2.9), (.3, 2.9), (.1, 3.4)], "sit": [(-.5, 2.2), (0, 2.2), (0, 2.6), (-.5, 2.6)]}, "head", "head"))


def seen(turn: float, near: float = .1) -> dict:
    """Where the joints are seen from another side, the arms and legs `near` one another."""
    out = {n: (STANDS[n][0] * np.sin(turn), STANDS[n][1]) for n in ("hips", "chest", "neck", "head")}
    for sign, a in ((1, "left"), (-1, "right")):
        for n, far in (("elbow", .4), ("hand", .45), ("hip", .15), ("knee", .18), ("foot", .18)):
            x, y = {**STANDS, **ARMS}[f"right {n}"]
            out[f"{a} {n}"] = x * np.sin(turn) + sign * far * np.cos(turn), y
    return out


FRONT = [(-.4, .7), (.4, .7), (.4, 1.6), (.3, 2.7), (-.3, 2.7), (-.4, 1.6)]


def from_a_side() -> Way:
    g = figure().mark({"button": (.1, 2.2)}, on="chest").mark({"pearl": (.1, 2.1)}, on="button")
    says = {**seen(0), "button": (.05, 2.2)}
    g.drawn("front", says, turn=0, good=.3)
    return Way(g, {"front": says}, put(g, {"side": COATS["stand"], "front": FRONT}, "back"))


def two_limbs_and_a_side() -> Way:
    g, drawn, stands = figure().drawn("front", seen(0), turn=0), {}, {"front": seen(0)}
    for a in ("left", "right"):
        g.drawn(f"{a} up", made_for={f"{a} elbow": 1.5})
        stands[f"{a} up"] = {j: ({**STANDS, **ARMS})[j] for j in ("hips", "chest", "right foot")}
    for a in ("left", "right"):
        sleeve = [(.1, 2.5), (.5, 2.0), (.4, 1.4), (.2, 1.4), (.2, 1.95), (-.1, 2.3)]
        drawn |= put(g, {f"{a} hangs": sleeve, f"{a} up": [(.1, 2.5), (.5, 2.0), (1.0, 2.1), (1.0, 1.9), (.4, 1.8), (.2, 1.9), (-.1, 2.3)]}, f"{a} arm", f"{a} sleeve")
    return Way(g, stands, drawn)


def by_a_turn_of_the_head() -> Way:
    """No bone tells of it, and an eye is elsewhere there."""
    g, says = figure().mark({"eye": (.1, 3.1)}, on="head"), {"eye": (.2, 3.15)}
    g.drawn("tilts", says, made_for={"head": .4})
    face = {"straight": [(-.1, 2.9), (.3, 2.9), (.25, 3.4)], "tilts": [(-.1, 2.85), (.3, 3.0), (.05, 3.45)]}
    return Way(g, {"tilts": {**{j: STANDS[j] for j in ("hips", "chest", "head")}, **says}}, put(g, face, "head", "face"))


ELBOWS = {"left": (.45, 1.95), "right": (.45, 2.05)}  # where the drawings of a bent arm have the button on it


def two_arms_with_a_mark_each(good=None) -> Way:
    g = figure()
    for a in ELBOWS:
        g.mark({f"{a} button": (.33, 1.8)}, on=f"{a} elbow")
    for a, at in ELBOWS.items():
        g.drawn(f"{a} up", {f"{a} button": at}, made_for={f"{a} elbow": 1.5}, good=good)
    return Way(g, {f"{a} up": {**{j: {**STANDS, **ARMS}[j] for j in ("hips", "chest", "right foot")}, f"{a} button": at} for a, at in ELBOWS.items()}, {})


WAYS: dict[str, Callable[[], Way]] = {
    "places, on a chain": by_places,
    "places, on a way through joints": lambda: by_places("head chest hips right knee"),
    "places, by a list of joints": by_a_list,
    "names of what counts": lambda: by_places(made_for="right knee"),
    "good for less": lambda: by_places(good=.3),
    "three of them": lambda: by_places(stances=("sit", "bend")),
    "and each hangs by its own rest": lambda: by_places(stances=("sit", "bend"), hangs=P.Spring(4, 1.0), swings=1.5),
    "a pose": by_a_pose,
    "a pose, and a place beside it": lambda: by_a_pose(head=(.9, 2.7)),
    "marks before": lambda: with_marks(after=False),
    "marks after": lambda: with_marks(after=True),
    "marks and no part": lambda: with_marks(after=False, part=False),
    "drawings of the same points": with_the_same_points,
    "on a joint, called as it": on_a_joint,
    "a side": from_a_side,
    "two limbs, and a side": two_limbs_and_a_side,
    "a turn that no bone shows": by_a_turn_of_the_head,
    "two arms, and a mark on each": two_arms_with_a_mark_each,
}


def shares(scene, g: P.Rig) -> dict[str, list[str]]:
    """Dots that are at how much of each of a part's stances there is, as the figure stands and as the shapes go."""
    out = {}
    for name, c in g._choosers.items():
        out[name] = [f"{name} share {i}" for i in range(len(c.names))]
        for key, v in zip(out[name], c.parts):
            scene.add(P.Dot(key=key).move_to((v.node.read("value", 0), v.node.read("value", 1), 0)))
    return out


def much(frame: dict, g: P.Rig, part: str) -> dict:
    """How much of each of its drawings is seen, by stance."""
    it, out = g._staged[part], {}
    for n, st in zip(it.names, it.stances):
        node = frame[f"{part} {n} there"]
        out[st] = float.fromhex(node["properties"]["layer_opacity"][0]) if node["visible"] else 0.0
    return out


def always(i: int, f: dict, way: Way, dots: dict[str, list[str]]) -> None:
    """What holds in every frame of every film."""
    g = way.g
    for name, its in dots.items():
        all_of = np.array([place(f, k) for k in its])  # stance, (as it stands, as the shapes go)
        assert all_of.min() >= 0 and np.abs(all_of.sum(axis=0) - 1).max() < 1e-9, f"{name}: what there is of its drawings is one whole"
        if g._staged[name].part.apart is None:
            continue
        c = g._choosers[name]
        there = {c.names.index(st): v for st, v in much(f, g, name).items() if v > 0}
        assert max(there.values()) == 1.0, f"{name}, frame {i}: one of them is there whole"
        assert len(there) == 1 or tuple(sorted(there)) in {tuple(sorted(p)) for p in c.proven}, f"{name}, frame {i}: {there} at once, which were never laid on each other"


def stands_so(frame: dict, way: Way, name: str, at: dict[str, str], but: tuple = ()) -> None:
    for j, p in way.stands[name].items():
        if j in at and j not in but:
            assert np.allclose(place(frame, at[j]), p, atol=1e-6), (name, j, place(frame, at[j]), p)


def is_as_drawn(frame: dict, way: Way, part: str, stance) -> None:
    g = way.g
    it = g._staged[part]
    if stance not in it.stances:
        return
    n = it.names[it.stances.index(stance)]
    if it.part.apart is None:
        points = np.array([float.fromhex(v) for v in frame[g._bending[-1].node.key]["geometry"]["points"]]).reshape(-1, 2)
    else:
        assert much(frame, g, part)[stance] == 1.0, (part, stance)
        points = outline(frame, it.part._ones[n])
    for corner in way.drawn[part][n]:
        assert np.linalg.norm(points - corner, axis=1).min() < 3e-4, (part, n, corner)


@pytest.mark.memory
@pytest.mark.parametrize("name", WAYS)
def test_declared_so_and_played_in_every_way(pld_ir, tmp_path, name) -> None:  # noqa: F811
    way = WAYS[name]()
    g, s, checks = way.g, P.Scene(fps=20), []
    joints = [j for j in dict.fromkeys(j for says in way.stands.values() for j in says)]
    rest = {**STANDS, **ARMS} | {n: m.at for n, m in g._marks.items()}
    s.add(g)
    at, dots, frame = dict(zip(joints, watched(s, *(g[j] for j in joints)))), shares(s, g), 0

    def then(check, *acts, wait=.15) -> None:
        """What is to hold when these are over."""
        nonlocal frame
        wait += way.swings
        for a in acts:
            s.play(act := P.Act(g, a))
            frame += round(act.seconds * 20)  # a play is so many frames
            wait = max(wait, math.ceil((act._whole - act.seconds) * 20) / 20 + .15 + way.swings)  # it comes to rest after its last pose
        s.wait(wait)
        frame += round(wait * 20)
        checks.append((frame - 1, check))

    def at_rest(f) -> None:
        for j, key in at.items():
            if j in rest:
                assert np.allclose(place(f, key), rest[j], atol=1e-6), j
        for part in way.drawn:
            is_as_drawn(f, way, part, None)
        for key, corners in way.plain.items():
            points = np.array([float.fromhex(v) for v in f[key]["geometry"]["points"]]).reshape(-1, 2)
            assert all(np.linalg.norm(points - c, axis=1).min() < 3e-4 for c in corners), key

    def there(stance, *of, but=()):
        def check(f) -> None:
            stands_so(f, way, stance, at, but)
            for part in of or way.drawn:
                is_as_drawn(f, way, part, stance)
        return check

    def shown(stance, stands, part):
        def check(f) -> None:
            stands_so(f, way, stands, at)
            assert much(f, g, part)[stance] == 1.0 if g._staged[part].part.apart is not None else place(f, dots[part][g._choosers[part].names.index(stance)])[0] == pytest.approx(1.0, abs=1e-9)
        return check

    then(at_rest)
    for stance in way.stands:
        then(there(stance), {.6: stance})
        then(at_rest, {.6: g.rest})
        then(there(stance), {.1: stance})  # so fast that all between is passed over
        for part in way.drawn:
            if stance in g._staged[part].stances:
                own, word = (g._staged[part].names[g._staged[part].stances.index(st)] for st in (None, stance))
                then(shown(None, stance, part), {.05: {part: own}}, wait=.35)
                then(shown(None, stance, part), {.05: {"drawing": word}}, wait=.35)  # the part's word goes before the figure's
                then(shown(stance, stance, part), {.05: {part: None}}, wait=.35)
                then(shown(None, stance, part), {.05: {"drawing": own}}, wait=.35)
                then(shown(stance, stance, part), {.05: {"drawing": None}}, wait=.35)
        if "right foot" in way.stands[stance] and stance != "front" and not g._views:
            def aside(f, st=stance):
                assert np.allclose(place(f, at["right foot"]), (.4, 1), atol=1e-6), "its own place goes, whatever the stance says of it"
                stands_so(f, way, st, at, ("right foot", "right knee", "right toe"))
            then(aside, {.5: g.pose(stance, {"right foot": {"at": (.4, 1)}})})
        then(at_rest, {.6: g.rest})
    pending = dict(checks)
    for i, f in enumerate(iter_values(s, tmp_path, pld_ir)):
        always(i, f, way, dots)
        if i in pending:
            pending.pop(i)(f)
    assert not pending, "the film ended before the last checks"


@pytest.mark.parametrize("name", WAYS)
def test_a_film_begins_with_what_it_would_hold(pld_ir, tmp_path, name) -> None:  # noqa: F811
    """Six tenths of the way to a stance, and in it: what is seen in the first frame is what stays."""
    for share in (.6, 1.0):
        way = WAYS[name]()
        g, stance = way.g, next(iter(way.stands))
        pose = g.pose(stance)
        g.set_pose(pose if share == 1 else {TURN: g._views.own * (1 - share)} if g._views else P.rig.pose.mix(g.rest, pose, share))
        s = P.Scene(fps=24)
        s.add(g)
        at = dict(zip(way.stands[stance], watched(s, *(g[j] for j in way.stands[stance]))))
        dots = shares(s, g)
        s.wait(.5)
        frames = values(s, tmp_path, pld_ir)
        for i, f in enumerate(frames):
            always(i, f, way, dots)
        for part in way.drawn:
            if g._staged[part].part.apart is not None:
                assert len({tuple(much(f, g, part).items()) for f in frames}) == 1, (part, share)
            if share == 1:
                is_as_drawn(frames[0], way, part, stance)
        if share == 1:
            stands_so(frames[0], way, stance, at)


TURN = "turn"


@pytest.mark.parametrize("own, words, out", [
    ((1, 0), (), (1, 0)),
    ((.4, .6), ((0, 0), (0, 0)), (.4, .6)),
    ((0, 1), ((0, 1), (1, 0)), (1, 0)),
    ((0, 1), ((0, 1), (0, 1)), (0, 1)),
    ((0, 1), ((.5, 0), (0, 0)), (.5, .5)),
    ((0, 1), ((1, 0), (0, .25)), (.75, .25)),
    ((0, 1), ((1.033, -.012), (0, 0)), (1, 0)),
    ((1, 0), ((0, 0), (.8, .8)), (.5, .5)),
])
def test_one_account_of_what_there_is_of_each(own, words, out) -> None:
    assert np.allclose([float(v) if not hasattr(v, "const") else v.const for v in composed(own, words)], out)


@pytest.mark.parametrize("good, held", [((.95, .55), (.575, .125, .30)), ((.95, .55), (.3, .125, .575)), ((.2, .9), (.45, .4, .15)), ((None, None), (.35, .33, .32))])
def test_of_three_that_are_held_one_is_seen(pld_ir, tmp_path, good, held) -> None:  # noqa: F811
    """Said to be good for different shares, each of three may be better than the next, round and round: nothing moves, and nothing changes."""
    g = figure()
    for n, says, so_far in zip(("sit", "bend"), (SEATED, BENDS), good):
        g.drawn(n, says, good=so_far)
    put(g, COATS, "back")
    s = P.Scene(fps=24)
    s.add(g)
    s.wait(.25)
    s.play(P.Act(g, {.25: {"coat": dict(zip(COATS, held))}}))
    s.wait(1)
    shown = [tuple(much(f, g, "coat").items()) for f in values(s, tmp_path, pld_ir)[20:]]
    assert len(set(shown)) == 1, shown


def test_what_one_arm_does_moves_no_mark_of_the_other(pld_ir, tmp_path) -> None:  # noqa: F811
    way, s = two_arms_with_a_mark_each(), P.Scene(fps=24)
    g = way.g.set_pose({"left elbow": .5})
    s.add(g)
    at = watched(s, g["left button"], g["right button"])
    s.play(P.Act(g, {1.0: {"left elbow": .5, "right elbow": 1.5}}))
    left, right = (np.array([place(f, k) for f in values(s, tmp_path, pld_ir)]) for k in at)
    assert np.ptp(left, axis=0).max() < 1e-9 and np.allclose(right[-1], ELBOWS["right"], atol=1e-6)


def test_a_stance_that_nothing_tells_moves_no_mark() -> None:
    g = figure().mark({"eye": (.1, 3.1)}, on="head")
    with pytest.raises(ValueError, match=r"'eye' is elsewhere there, .* nothing tells when .*made_for="):
        g.drawn("winks", {"chest": STANDS["chest"], "head": STANDS["head"], "eye": (.2, 3.15)})
    assert not g._declared and now(list(g["eye"].get_center()[:2]), "the eye") == pytest.approx([.1, 3.1])


def test_a_stance_is_what_was_said_when_it_was_declared() -> None:
    says = {n: np.array(p, float) for n, p in SEATED.items()}
    g = figure().drawn("sit", says)
    says["head"][0] += 1
    g.mark({"button": (0, 2.2)}, on="chest")
    assert g._stances["sit"].rest["head"] == SEATED["head"] and g._declared["sit"].places["head"] == SEATED["head"]


def test_what_follows_a_value_is_carried_and_ends_no_drawing(pld_ir, tmp_path) -> None:  # noqa: F811
    """On the head, beside a coat of two drawings that goes up to it: a hat, and what moves on it by itself."""
    v, g, s = P.ValueTracker(0.0), figure().drawn("sit", SEATED), P.Scene(fps=24)
    put(g, {n: COATS[n] for n in ("stand", "sit")}, "back")
    moves = [P.Dot((.1, 3.2 + v.value, 0), key="dot"), P.Dot(key="moved").move_to((.2, 3.2 + v.value, 0)), P.Polygon((0, 3, 0), (.2, 3, 0), (.1, 3.2 + v.value, 0), key="grows")]
    g.add(P.VGroup(shape([(-.1, 2.9), (.3, 2.9), (.1, 3.4)], "hat"), *moves), on="head")
    assert [[p.h.node.key for _, p in e.over] for e in g._ends.values()] == [["hat"], ["hat"]]
    s.add(g)
    s.play(v.animate.set_value(.3), run_time=.5)
    first, *_, last = values(s, tmp_path, pld_ir)
    assert place(last, "moved") - place(first, "moved") == pytest.approx((0, .3))


def test_a_part_lies_where_it_was_given_and_is_its_chains() -> None:
    g = figure().drawn("sit", SEATED)
    under, over = shape(COATS["stand"]), P.Drawings({n: shape(COATS[n]) for n in ("stand", "sit")})
    g.add(under, over, on="back")
    assert [m for m in g["back"]] == [under, over]
    order = [m for m in g.submobjects if m is under or m is over]
    assert order == [under, over]


@pytest.mark.parametrize("pose", [{"head": .9}, {"neck": -.7, "head": -.6}, {"neck": .7, "head": -.6}])
def test_the_end_of_a_neck_that_was_out_of_sight_goes_with_the_head(pld_ir, tmp_path, monkeypatch, pose) -> None:  # noqa: F811
    from palladion.rig.staging import Stages

    neck = [(-.2, 2.3), (.25, 2.3), (.3, 3.2), (-.15, 3.2)]

    def off(stance) -> float:
        """How far from where the head has them the two corners are that it hides."""
        g = figure().mark({"one": neck[2], "other": neck[3]}, on="head").drawn("sit", SEATED)
        put(g, {"stand": neck, "sit": [(x - .38, y - .7) for x, y in (neck[0], (0, 2.28), *neck[1:])]}, "back", "neck")
        g.add(P.RegularPolygon(n=40, radius=.42, stroke_width=0, fill_opacity=1).move_to((.05, 3.15, 0)), on="head")
        g.set_pose(g.pose(stance, pose) if stance else pose)
        s = P.Scene(fps=20)
        s.add(g)
        corners = watched(s, g["one"], g["other"])
        s.wait(.1)
        first = values(s, tmp_path, pld_ir)[0]
        points = outline(first, g._staged["neck"].part._ones[stance or "stand"])
        return max(np.linalg.norm(points - place(first, k), axis=1).min() for k in corners)

    now = off(None), off("sit")
    monkeypatch.setattr(Stages, "_covers", lambda *_: None)
    before = off(None), off("sit")
    assert max(now) < .005 and min(before) > .03, (now, before)


def test_what_is_kept_of_two_drawings_is_named_by_their_paint() -> None:
    from palladion.rig import passing

    def name(**paint) -> str:
        g = figure().drawn("sit", SEATED)
        one = {"color": P.WHITE, "fill_opacity": 1, "stroke_width": 0} | paint
        coats = {n: P.Polygon(*((x, y, 0) for x, y in COATS[n]), **one) for n in ("stand", "sit")}
        before = set(passing._FOUND)
        g.add(P.Drawings(coats), on="back", name="coat")
        return next(iter(set(passing._FOUND) - before), "")

    passing._FOUND.clear()
    first = name()
    assert first and name() == "", "the same again"
    others = [name(color=P.RED), name(fill_opacity=.5), name(stroke_width=6), name(stroke_width=6, color=P.RED)]
    assert all(others) and len({first, *others}) == 5


def test_the_less_a_mark_is_met_the_shorter_both_are_seen(monkeypatch) -> None:
    from palladion.rig import staging

    real, (few, many) = staging.going_over, MISSES
    for missed, lasts in ((few, 1), ((few + many) / 2, .5), (many, None)):
        monkeypatch.setattr(staging, "going_over", lambda *a, missed=missed: real(*a)._replace(missed=missed, sure=1.0))
        assert by_places().g._choosers["coat"].proven.get((0, 1)) == (lasts and pytest.approx(lasts))


def test_the_worst_mark_counts_and_not_the_mean(monkeypatch) -> None:
    """Three buttons that both have in one place, and an eye that is 6 % of the drawing off: 1.5 % in the mean."""
    from palladion.rig import passing

    monkeypatch.setattr(passing, "by_content", lambda kind, key, make: make())
    monkeypatch.setattr(passing, "_FOUND", {})
    monkeypatch.setattr(passing._Laid, "half", lambda self, places, way: np.array([[0, .06 * 2.4 * (i == 3 and way > 0)] for i in range(len(places))]))
    g = figure().mark({"a": (-.2, 1.0), "b": (.2, 1.0), "c": (0, 2.6), "eye": (.1, 2.0)}, on="chest")
    g.drawn("nods", {**STANDS, **{n: m.at for n, m in g._marks.items()}, "head": (.3, 2.9)})
    box = [(-.3, .5), (.3, .5), (.3, 2.9), (-.3, 2.9)]
    g.add(P.Drawings({"stand": shape(box), "nods": shape([*box, (-.3, 1.7)])}), on=("hips", "a", "b", "c", "eye"), name="coat")
    assert g._found["coat", None, "nods"].missed == pytest.approx(.06, rel=.02) and not g._choosers["coat"].proven


def test_a_foot_lifts_between_places_of_one_height(pld_ir, tmp_path) -> None:  # noqa: F811
    g = figure().drawn("sit", SEATED)
    g.drawn("far", {n: (x + .5, y) for n, (x, y) in SEATED.items()})
    s = P.Scene(fps=24)
    s.add(g.set_pose("sit"))
    s.play(P.Act(g, {1.0: "far"}, push=0))
    key, = watched(s, g["right foot"])
    y = np.array([place(f, key)[1] for f in values(s, tmp_path, pld_ir)])
    assert y[0] == pytest.approx(.15) and y[-1] == pytest.approx(.15, abs=1e-6) and y.max() > .2


def test_a_place_on_the_ground_says_nothing_of_a_walk_or_another_place(pld_ir, tmp_path) -> None:  # noqa: F811
    """A stance that comes later in the film changes no frame before it, nor the place where a foot is put by its own word."""
    def film(later: bool) -> np.ndarray:
        g = figure().drawn("sit", SEATED)
        s, acts = P.Scene(fps=20), [P.Act(g, {.4: {"right foot": {"at": (.1, .28), "turn": -.7}}}), P.Act(g, {.3: g.rest}), P.Walk(g, by=1.5)]
        s.add(g)
        for a in acts:
            s.play(a)
            if a is acts[0]:
                s.wait(.35)  # until the foot rests where it was put
        dots = watched(s, g["right foot"], g["right toe"])
        until = 7 + sum(round(a.seconds * 20) for a in acts)
        if later:
            s.play(P.Act(g, {.5: "sit"}))
        return np.array([[place(f, k) for k in dots] for f in values(s, tmp_path, pld_ir)[:until]])

    a, b = film(False), film(True)
    assert np.allclose(a[14, 0], (.1, .28), atol=1e-6) and a[14, 1, 1] < -.02, "as it was said, though the toes are in the ground"
    assert np.abs(a[:-1] - b[: len(a) - 1]).max() < 1e-9


#: All that a figure may do that is drawn in one stance: marks that move, one on another, a body that goes with its arms, a hand on a mark, a foot put down turned, both let go, and a walk. (A text, for
#: a scene's bytes name the lines it was written on.)
IN_ONE_STANCE = """
g = P.Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7), "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
          chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), alive=0)
for side in ("left", "right"):
    g.add(P.Limb(width=(.34, .27, .2), color=P.BLUE), on=f"{side} leg")
    g.add(P.Limb(width=(.28, .23, .17), color=P.RED), on=f"{side} arm")
g.add(P.Limb(width=(.85, .75, .3), color=P.RED), on="body")
g.mark({"button": (.1, 2.5)}, on="chest").mark({"cuff": (.93, 1.8)}, on={"left hand": .7, "left elbow": .3})
g.add(P.Square(.4).move_to((.1, 2.4, 0)), on=("button", "chest", "hips"))
s = P.Scene(fps=24)
s.add(g, P.Dot().move_to(g["button"].live))
s.play(P.Act(g, {.5: {"left elbow": 1.1, "chest": .3, "button": (.05, .02)}, 1: {"right hand": {"at": g["button"]}, "left foot": {"at": (.6, .3), "turn": .4}}}))
s.play(P.Act(g, {.5: g.rest}))
s.play(P.Walk(g, by=1))
wire = s.to_wire()
"""
#: Of the same: how many bytes, and all numbers of the film (`as_it_was.sums`). First taken before figures were drawn in more than one stance (f89c9b0649), and anew for the 55th: its walk is over as both
#: feet stand, 3 frames of 85 sooner, and the right elbow comes to the button evenly. All that the figure had it has, and one value more.
BEFORE = 598800, (565350, (-1439.892499, 591.145685, -806.274066, 688.77321, 143.26313, 564.233893))


def test_a_figure_in_one_stance_moves_as_it_did(monkeypatch, tmp_path, pld_ir) -> None:  # noqa: F811
    monkeypatch.chdir(tmp_path)
    monkeypatch.setattr(sys, "argv", ["in_one_stance.py"])  # it names the script as well
    here = {"P": P}
    exec(compile(IN_ONE_STANCE, "in_one_stance.py", "exec"), here)
    size, (many, says) = BEFORE
    got = sums(evaluated(here["wire"], pld_ir, tmp_path))
    assert got == (many, pytest.approx(says, abs=NEAR)), got
    assert len(here["wire"]) == pytest.approx(size, rel=.005, abs=256)  # numbers that are alike are written once, and how many are is another on another machine
