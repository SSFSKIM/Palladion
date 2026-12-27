"""A body of any build goes with its limbs: the same few things hold however a figure is put together, whichever way it looks and in whatever order
its parts are put on."""

from __future__ import annotations

import itertools
import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.figure import Rig
from palladion.rig.skeleton import Moves
from palladion.rig.trunk import Trunk
from palladion.rig.walk import Walk

from .test_figure import place, values

QUARTER = .5 * math.pi
SIDE_ON = {"hips": (0, .54), "chest": (0, .73), "neck": (0, .9), "head": (.01, .98), "shoulder": (.004, .855), "elbow": (0, .69), "hand": (.01, .56),
           "hip": (0, .52), "knee": (-.01, .32), "foot": (-.025, .06)}
FRONT = {"hips": (0, .9), "chest": (0, 1.3), "neck": (0, 1.5), "head": (0, 1.75), "shoulder": (.2, 1.4), "elbow": (.38, 1.1), "hand": (.45, .8), "hip": (.1, .85), "knee": (.12, .47),
         "foot": (.11, .06)}
BODY = {"body": "hips chest neck head"}
LIMBS = {"arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}


def without(joints, *names, **more):
    return {**{n: p for n, p in joints.items() if n not in names}, **more}


def other_side(joints, *names):
    return {n: ((-x, y) if n in names else (x, y)) for n, (x, y) in joints.items()}


#: Each build: its joints, its chains, and which way it looks.
BUILDS = {
    "hips and chest": (SIDE_ON, BODY | LIMBS, "right"),
    "looks to the left": (SIDE_ON, BODY | LIMBS, "left"),
    "one round body": (without(SIDE_ON, "hips", "chest", "neck", body=(0, .7)), {"arm": "body shoulder elbow hand", "leg": "body hip knee foot", "top": "body head"}, "right"),
    "one round body, to the left": (without(SIDE_ON, "hips", "chest", "neck", "head", body=(0, .7)), {"arm": "body shoulder elbow hand", "leg": "body hip knee foot"}, "left"),
    "a stretch of the back": (SIDE_ON, BODY | {"torso": "hips chest"} | LIMBS, "right"),
    "both legs on the hips": (without(SIDE_ON, "hip"), BODY | {"arm": LIMBS["arm"], "leg": "hips knee foot"}, "right"),
    "both arms on the chest": (without(SIDE_ON, "shoulder"), BODY | {"arm": "chest elbow hand", "leg": LIMBS["leg"]}, "right"),
    "arms cut at the elbow": (without(SIDE_ON, "hand", upper=(0, .78)), BODY | {"arm": "chest shoulder upper elbow", "leg": LIMBS["leg"]}, "right"),
    "a bust": (without(SIDE_ON, "hip", "knee", "foot"), BODY | {"arm": LIMBS["arm"]}, "right"),
    "from the front": (FRONT, BODY | LIMBS, None),
    "from the front, the arms at the left": (other_side(FRONT, "shoulder", "elbow", "hand"), BODY | LIMBS, None),
    "from the front, one joint": (without(FRONT, "hips", "chest", "neck", "head", body=(0, 1.1)), {"arm": "body shoulder elbow hand", "leg": "body hip knee foot"}, None),
    "four legs": ({"rump": (-1, 1.0), "withers": (.4, 1.05), "neck": (.8, 1.4), "head": (1.0, 1.6), "haunch": (-.95, .9), "hock": (-1.05, .5), "hoof": (-1.0, 0.0), "shoulder": (.4, .9),
                   "knee": (.42, .5), "paw": (.4, 0.0)},
                  {"body": "rump withers neck head", "hind leg": "rump haunch hock hoof", "foreleg": "withers shoulder knee paw"}, "right"),
}
UPRIGHT = [n for n in BUILDS if n != "four legs"]
each = pytest.mark.parametrize("build", BUILDS)
upright = pytest.mark.parametrize("build", UPRIGHT)


def built(build: str) -> Rig:
    joints, chains, profile = BUILDS[build]
    return Rig(joints=joints, chains=chains, sides=[c for c in chains if c in ("arm", "leg", "hind leg", "foreleg")], profile=profile)


def turns(b: Rig, by: float) -> list[dict]:
    """The body turned about its back by so much where it carries limbs, all ways together."""
    on = b.skeleton.carriers
    return [dict(zip(on, (by * s for s in signs))) for signs in itertools.product((-1, 0, 1), repeat=len(on)) if any(signs)]


def goes(t: Trunk, points: np.ndarray, twist: dict) -> tuple[np.ndarray, np.ndarray]:
    """How far places on the body go, and how the drawing about them is stretched, by the body's going with its limbs alone."""
    s, by = t.of, {}
    m = Moves(twist=twist)
    placed = s.placed(m, np, keep=lambda kind, j, v: by.setdefault(j, v) if kind == "moved" else v)
    values = np.array(t.taken(m, by, placed, np), float)
    return t.weights(points) @ values, np.eye(2) + np.einsum("pdk,kc->pcd", t.slopes(points), values)


@upright
def test_nothing_folds_up_to_a_quarter_turn(build: str) -> None:
    b = built(build)
    t, places = b._trunk, np.array([p for n, p in b.skeleton.rest.items() if n not in b.skeleton.limbs()] + [b.skeleton.rest[j] for c in b.skeleton.carries.values() for j in c.tops])
    wide = max(c.wide for c in b.skeleton.carries.values())
    (_, low), (_, high) = places.min(0), places.max(0)
    x, y = (v.ravel() for v in np.meshgrid(np.linspace(-2 * wide, 2 * wide, 61), np.linspace(low - wide, high + .5 * wide, 60)))
    for by in (.5, .9, 1.2, QUARTER):
        for twist in turns(b, by):
            assert np.linalg.det(goes(t, np.c_[x, y], twist)[1]).min() > .02, twist


@upright
def test_what_is_carried_is_as_wide_as_the_legs_say(build: str) -> None:
    from palladion.rig.skeleton import HIPS, SHOULDERS

    s = built(build).skeleton
    if not s.profile or build == "a bust":
        return
    top = "hip" if "left hip" in s.rest else "hips"
    leg = math.dist(s.rest[f"left {top}" if top == "hip" else top], s.rest["left knee"]) + math.dist(s.rest["left knee"], s.rest["left foot"])
    assert {c.tops[0]: c.wide for c in s.carries.values()} == {j: pytest.approx(by * leg) for j, by in (("left shoulder", SHOULDERS), ("left hip", HIPS)) if j in s.parent
                                                             and not (build == "arms cut at the elbow" and by == SHOULDERS)}


@each
def test_the_shoulders_of_a_walk_go_against_its_feet_and_the_hips_with_them(build: str) -> None:
    b = built(build)
    s = b.skeleton
    legs = "leg" if "left leg" in s.chains else None
    if legs is None or not s.profile:
        assert (b._trunk is None) == (build == "four legs")
        return
    walk = Walk(s, 3.0 * s.profile, "happy")
    apart: dict = {}
    for q in np.linspace(1, walk.steps - 1, 60):
        p = s.placed(walk.moves(q, np), np)
        for name in ("foot", "shoulder", "hip"):
            if f"left {name}" in p:
                apart.setdefault(name, []).append((p[f"left {name}"].x - p[f"right {name}"].x) * s.profile)
    feet = np.array(apart["foot"])
    if any(c.tops[0] == "left shoulder" for c in s.carries.values()):
        assert np.corrcoef(feet, apart["shoulder"])[0, 1] < -.7 and np.ptp(apart["shoulder"]) > .1 * walk.leg
    if any(c.tops[0] == "left hip" for c in s.carries.values()):
        assert np.corrcoef(feet, apart["hip"])[0, 1] > .7 and np.ptp(apart["hip"]) > .03 * walk.leg


@upright
def test_a_neck_stays_under_its_head(build: str) -> None:
    b = built(build)
    if "head" not in b.skeleton.rest:
        return
    for twist in turns(b, .9):
        by, _ = goes(b._trunk, np.array([b.skeleton.rest["head"]]), twist)
        assert np.abs(by).max() < 1e-9
    if "body" in b.skeleton.chains:
        throat = P.Dot((*b.skeleton.rest["head"], 0), radius=.001)
        b.add(throat, on="body")
        b.set_pose({j: {"twist": .9} for j in b.skeleton.carriers})
        assert np.allclose(throat.get_center()[:2], b["head"].get_center()[:2], atol=1e-4)


@each
def test_a_detail_stays_on_what_it_lies_on_put_on_in_any_order(build: str) -> None:
    joints = BUILDS[build][0]
    s = built(build).skeleton
    on = "body" if "body" in s.chains else (s.root, "band")
    size = .3 * max(abs(y) for _, y in joints.values())
    limb = s.rest[next(iter(s.carries))] if s.carries else s.rest[s.root]
    root = s.rest[s.root]
    middle = (root[0] + .3 * (limb[0] - root[0]) + .02 * size, root[1] + .6 * (limb[1] - root[1]))
    where = [limb, middle, (root[0] - .15 * size, root[1])]

    def figure():
        b = built(build)
        if on != "body":
            b.mark({"band": (root[0], root[1] + size)}, on=s.root)
        return b

    def cloth():
        x, y = root
        return P.Polygon((x - size, y - size, 0), (x + size, y - size, 0), (x + size, y + size, 0), (x - size, y + size, 0), fill_opacity=1)

    def details():
        return [P.Dot((*p, 0), radius=.002 * size) for p in where]

    pose = {j: {"twist": (.7 if k else -.5)} for k, j in enumerate(s.carriers)} | {(["left arm"] if "left arm" in s.chains else [s.root])[0]: .4}
    seen = lambda ds: np.array([d.get_center()[:2] for d in ds])  # noqa: E731
    first, last, late = figure(), figure(), figure()
    before, after = details(), details()
    first.add(*before, on=on), first.add(cloth(), on=on)
    last.add(cloth(), on=on), last.add(*after, on=on)
    for b in (first, last):
        b.set_pose(pose)
    assert np.allclose(seen(before), seen(after), atol=1e-6 * size)
    # On a figure that is posed already what is put on stays where it was drawn on the figure, whatever comes after it.
    late.set_pose(pose)
    posed = details()
    late.add(*posed, on=on)
    was = seen(posed)
    late.add(cloth(), on=on)
    assert np.allclose(seen(posed), was, atol=1e-6 * size) and np.allclose(was, seen(before), atol=1e-6 * size)
    # And of a copy.
    twin = figure()
    held = details()
    twin.add(cloth(), *held, on=on)
    other = twin.copy()
    k = [m for m in other.get_family() if isinstance(m, P.Dot)]
    other.set_pose(pose)
    assert np.allclose(seen(k), was, atol=1e-6 * size) and np.allclose(seen(held), where, atol=1e-6 * size)


@upright
def test_the_body_goes_where_its_shoulders_and_hips_go(build: str) -> None:
    b = built(build)
    s, on = b.skeleton, "body"
    if on not in s.chains:
        root = s.rest[s.root]
        b.mark({"band": (root[0], root[1] + .2)}, on=s.root)
        on = (s.root, "band")
    joints = [c.tops[k] for c in s.carries.values() for k in ((1 if s.profile > 0 else 0,) if s.profile else (0, 1))]  # those one sees
    seams = [P.Dot((*s.rest[j], 0), radius=.001) for j in joints]
    b.add(*seams, on=on)
    b.set_pose({j: {"twist": .7 if k else -.5} for k, j in enumerate(s.carriers)})
    moved = np.array([b[j].get_center()[:2] - s.rest[j] for j in joints])
    assert joints and np.abs(moved[:, 0]).min() > .005
    assert np.allclose([d.get_center()[:2] for d in seams], [b[j].get_center()[:2] for j in joints], atol=.05 * np.abs(moved).max())


@upright
def test_a_twist_and_its_mirror_picture(build: str) -> None:
    b = built(build)
    s, places = b.skeleton, np.array([(.03, .6), (-.05, .8), (.0, .7)]) * max(p[1] for p in b.skeleton.rest.values())
    twist = {j: .4 * (k + 1) for k, j in enumerate(s.carriers)}
    pose = b.pose({j: {"twist": v} for j, v in twist.items()}).mirrored()
    assert {j: pose[j, "twist"] for j in twist} == {j: pytest.approx(-v) for j, v in twist.items()}
    if s.profile:
        return
    axis = s.rest[s.root][0]
    flip = lambda p: np.c_[2 * axis - p[:, 0], p[:, 1]]  # noqa: E731
    here, there = goes(b._trunk, places, twist)[0], goes(b._trunk, flip(places), {j: -v for j, v in twist.items()})[0]
    assert np.allclose(here * (-1, 1), there, atol=1e-9)


@upright
def test_a_hand_takes_a_thing_and_puts_it_down(build: str, pld_ir, tmp_path) -> None:  # noqa: F811
    """Wherever its hands are, whichever way it looks: the thing lies still until the hand has come, goes with it without a jump, and lies where it was put."""
    b, s = built(build), P.Scene(fps=24)
    end = "right " + BUILDS[build][1]["arm"].split()[-1]
    x, y, _ = b[end].get_center()
    size = .1 if "front" in build else .06
    cup = P.Square(size, key="cup").move_to((x + (-1 if BUILDS[build][2] == "left" else 1) * size, y + 2 * size, 0))
    at, to = cup.get_center()[:2], cup.get_center()[:2] - (0, size)
    s.add(cup, b, P.Dot(key="on the cup").move_to(cup.live.get_center()))
    s.play(P.Act(b, {.6: {end: {"at": cup, "holds": cup}}, 1.2: {end: {"at": tuple(to), "holds": None}}, 1.8: {end: {"at": None}}}))
    seen = np.array([place(r, "on the cup") for r in values(s, tmp_path, pld_ir)])
    assert np.allclose(seen[:14], at, atol=1e-5) and np.allclose(seen[31:], to, atol=1e-4)
    assert np.linalg.norm(np.diff(seen, axis=0), axis=1).max() < .25 * size
