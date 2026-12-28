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
from palladion.rig.reads import now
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
    "limbs first": (SIDE_ON, LIMBS | BODY, "right"),
    "legs of two joints first": (without(SIDE_ON, "hip"), {"leg": "hips knee foot", "arm": LIMBS["arm"]} | BODY, "right"),
    "a tail first": (without(SIDE_ON, bob=(-.08, .5)), {"tail": "hips bob"} | BODY | LIMBS, "right"),
    "four legs": ({"rump": (-1, 1.0), "withers": (.4, 1.05), "neck": (.8, 1.4), "head": (1.0, 1.6), "haunch": (-.95, .9), "hock": (-1.05, .5), "hoof": (-1.0, 0.0), "shoulder": (.4, .9),
                   "knee": (.42, .5), "paw": (.4, 0.0)},
                  {"body": "rump withers neck head", "hind leg": "rump haunch hock hoof", "foreleg": "withers shoulder knee paw"}, "right"),
}
#: Legs that hang from the hips themselves, and no arms.
LEGS_ALONE = {"legs alone": (without(SIDE_ON, "hip", "shoulder", "elbow", "hand"), BODY | {"leg": "hips knee foot"}, "right"),
              "legs alone, from the front": (without(FRONT, "shoulder", "elbow", "hand"), BODY | {"leg": LIMBS["leg"]}, None)}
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


# -- what hangs from the hips -------------------------------------------------------------------------

ON_LEGS = [n for n in UPRIGHT if n != "a bust" and "body" in BUILDS[n][1]] + [*LEGS_ALONE]
on_legs = pytest.mark.parametrize("build", ON_LEGS)


def hanging(b: Rig) -> dict:
    """What of a finished figure hangs."""
    b._settle()
    return b._falls


class Dressed:
    """A figure in a skirt from its waist to `deep` thighs below its hips, and places on its two edges from the top down. `legs`: how thick its legs are drawn, in thighs; `late`: what is laid on
    comes in the other order, and they come after the skirt."""

    def __init__(self, build: str, deep: float = 1.5, wide: float = 1.0, says: dict | None = None, late: bool = False, legs: float = 0.0, **more):
        joints, chains, profile = (BUILDS | LEGS_ALONE)[build]
        self.b = b = Rig(joints=joints, chains=chains, sides=[c for c in chains if c in ("arm", "leg")], profile=profile, **more)
        s = b.skeleton
        self.leg = next(b.limbs.legs[k] for k in (0,))
        self.thigh = math.dist(s.rest[self.leg[0]], s.rest[self.leg[1]])
        x, y = s.rest[s.root]
        top, foot = y + .5 * self.thigh, s.rest[self.leg[0]][1] - deep * self.thigh
        half = .35 * self.thigh * wide + max(abs(s.rest[leg[0]][0] - x) for leg in b.limbs.legs)
        self.at = np.linspace(0, 1, 7)
        edge = lambda side: np.c_[x + side * half * (1 + .8 * np.clip(self.at * (top - foot) / self.thigh - .5, 0, 2)), top + (foot - top) * self.at]  # noqa: E731
        self.rest = [edge(-1), edge(1)]
        self.dots = [[P.Dot((*p, 0), radius=1e-3 * self.thigh) for p in e] for e in self.rest]
        cloth = P.Polygon(*((*p, 0) for p in (*self.rest[0], *self.rest[1][::-1])), fill_opacity=1)
        parts = [(cloth, "body"), *((d, "body") for e in self.dots for d in e)]
        if legs:
            parts = [(P.Limb(width=legs * self.thigh, color="#234"), f"{side} leg") for side in ("left", "right")] + parts
        for part, on in reversed(parts) if late else parts:
            b.add(part, on=on, **(says or {} if on == "body" else {}))

    def edges(self) -> np.ndarray:
        """2 sides x 7 places."""
        return np.array([[d.get_center()[:2] for d in e] for e in self.dots])

    def goes(self) -> np.ndarray:
        """The same by the way its body bends, at once and on a figure that isn't turned itself."""
        how = self.dots[0][0]._bent.how
        return self.b._posed(how, np.concatenate(self.rest), self.dots[0][0]).reshape(2, -1, 2)

    def out(self) -> np.ndarray:
        """How far each edge is turned at its foot, against how it was drawn, from the hips down."""
        way = lambda e: np.arctan2(e[-1, 0] - e[3, 0], e[3, 1] - e[-1, 1])  # noqa: E731
        return np.array([way(e) - way(r) for e, r in zip(self.edges(), self.rest)])


@on_legs
def test_a_skirt_is_as_it_was_drawn_until_somebody_moves(build: str) -> None:
    for deep in (.8, 1.5):
        d = Dressed(build, deep)
        assert len(hanging(d.b)) == 1
        d.b.set_pose({n: .3 for n in ("left shoulder", "right elbow") if n in d.b.skeleton.rest})
        assert np.allclose(d.edges(), d.rest, atol=2e-3 * d.thigh)


@on_legs
def test_a_skirt_hangs_down_when_its_wearer_leans(build: str) -> None:
    lean = .5
    for sign in (-1, 1):
        d, stiff = Dressed(build), Dressed(build, says={"hangs": 0})
        for f in (d, stiff):
            f.b.set_pose({f.b.skeleton.root: sign * lean})  # its legs stay as they stand
        assert not hanging(stiff.b) and np.abs(stiff.out() - sign * lean).max() < .1
        assert np.abs(d.out()).max() < .25 * lean


@on_legs
def test_legs_never_come_through_a_skirt(build: str) -> None:
    for deep, stride in itertools.product((.8, 1.6), ((.6, -.4), (1.1, 0.0), (1.5, .2), (0.0, .5), (-.7, .7))):
        d = Dressed(build, deep)
        s, look = d.b.skeleton, d.b.skeleton.profile or 1
        joint = [leg[1] if leg[0] == s.root else leg[0] for leg in d.b.limbs.legs]
        pose = {j: look * a for j, a in zip(joint, stride)} if s.profile else {j: k * abs(a) * .6 for j, a, k in zip(joint, stride, (-1, 1) if s.rest[joint[0]][0] < s.rest[joint[1]][0] else (1, -1))}
        d.b.set_pose(pose)
        left, right = d.edges()
        for leg in d.b.limbs.legs:
            a, b = (d.b[j].get_center()[:2] for j in leg[:2])
            for share in np.linspace(.2, 1, 9):
                x, y = a + share * (b - a)
                if y < max(left[-1, 1], right[-1, 1]):
                    continue  # below the hem
                low, high = (np.interp(-y, -e[:, 1], e[:, 0]) for e in (left, right))
                assert low - .06 * d.thigh < x < high + .06 * d.thigh, (deep, stride, leg, share)
        # Nor does the cloth stand up: it is lifted as far as a knee is, not farther.
        top = max(d.b[leg[j]].get_center()[1] for leg in d.b.limbs.legs for j in (0, 1))
        assert max(left[-1, 1], right[-1, 1]) < top + .3 * d.thigh, (deep, stride)


@on_legs
def test_a_hem_stays_on_the_ground(build: str) -> None:
    d = Dressed(build, 2.0)
    s = d.b.skeleton
    ground = min(s.rest[leg[2]][1] for leg in d.b.limbs.legs)
    d.b.set_pose({s.root: {"shift": (0, -.8 * d.thigh)}} | {leg[2]: {"at": s.rest[leg[2]]} for leg in d.b.limbs.legs})
    low = d.edges()[..., 1].min()
    assert ground - .4 * d.thigh < low < ground + .2 * d.thigh


@on_legs
def test_a_skirt_in_any_order_and_of_a_copy(build: str) -> None:
    pose = lambda b: {b.skeleton.root: .4}  # noqa: E731
    first, last = Dressed(build), Dressed(build, late=True)
    twin = first.b.copy()
    dots = [m for m in twin.get_family() if isinstance(m, P.Dot)]
    for b in (first.b, last.b, twin):
        b.set_pose(pose(b))
    assert np.allclose(first.edges(), last.edges(), atol=.02 * first.thigh)
    first.b.set_pose(first.b.rest)
    assert np.allclose(np.array([m.get_center()[:2] for m in dots]).reshape(2, -1, 2), last.edges(), atol=.02 * first.thigh)
    assert np.allclose(first.edges(), first.rest, atol=2e-3 * first.thigh)


@on_legs
def test_what_is_said_of_how_it_hangs(build: str) -> None:
    turned = {}
    for name, says in {"nothing": {}, "all": {"hangs": 1}, "half": {"hangs": .5}, "none": {"hangs": 0}, "silk": {"hangs": P.Spring(2.5, .2, weight=.6)}, "a word": {"hangs": P.Hang(much=.5)}}.items():
        d = Dressed(build, says=says)
        d.b.set_pose({d.b.skeleton.root: .5})
        turned[name] = d.out().mean()
    assert turned["nothing"] == pytest.approx(turned["all"]) and turned["half"] == pytest.approx(turned["a word"])
    assert abs(turned["all"]) < abs(turned["half"]) < abs(turned["none"])
    # Said of a pocket that comes last it is said of the coat as well.
    for name, how in {"half": .5, "none": 0, "all": 1}.items():
        d = Dressed(build)
        d.b.add(P.Dot((*d.rest[0][3], 0), radius=1e-3 * d.thigh), on="body", hangs=how)
        d.b.set_pose({d.b.skeleton.root: .5})
        assert d.out().mean() == pytest.approx(turned[name], abs=.01)


@each
def test_what_doesnt_hang(build: str) -> None:
    """A shirt that ends at the hips, trousers, a bust's coat, what an animal wears: nobody has said that it does."""
    b = built(build)
    s = b.skeleton
    if "body" not in s.chains:
        return
    x, y = s.rest[s.root]
    size = .2 * max(abs(q) for _, q in s.rest.values())
    deep = 3 * size if build in ("a bust", "four legs") else .2 * size
    b.add(P.Polygon((x - size, y + size, 0), (x + size, y + size, 0), (x + size, y - deep, 0), (x - size, y - deep, 0), fill_opacity=1), on="body")
    for chain in ("arm", "leg"):
        if chain in BUILDS[build][1]:
            b.add(P.Limb(width=.1 * size, color="#234"), on=f"left {chain}")
    assert not hanging(b)


def test_cloth_hangs_from_a_bar_and_from_the_end_of_an_arm_if_somebody_says_so() -> None:
    bar = Rig(joints={"pole": (0, 0), "tip": (2, 0)}, chains={"bar": "pole tip"})
    arm = Rig(joints={"top": (0, 2), "end": (0, 1)}, chains={"arm": "top end"})
    ends = {bar: [((.2, 0), (.2, -1.6)), ((1.8, 0), (1.8, -1.6))], arm: [((-.3, 1), (-.3, -.4)), ((.3, 1), (.3, -.4))]}
    for b, how, joint in ((bar, 1, "pole"), (arm, P.Hang(below="end", on=()), "top")):
        dots = [[P.Dot((*p, 0), radius=1e-3) for p in pair] for pair in ends[b]]
        cloth = P.Polygon(*((*p, 0) for p in (*ends[b][0], *ends[b][1][::-1])), fill_opacity=1)
        b.add(cloth, *(d for pair in dots for d in pair), on=next(iter(b.skeleton.chains)), hangs=how)
        for turn in (-.5, .5):
            b.set_pose({joint: turn})
            for a, z in dots:
                x, y = (z.get_center() - a.get_center())[:2]
                assert abs(math.atan2(x, -y)) < .2 * abs(turn) and math.hypot(x, y) == pytest.approx(1.6 if b is bar else 1.4, rel=.05)
    b = built("hips and chest")
    cape = P.Polygon((-.1, .9, 0), (.05, .9, 0), (.02, .3, 0), (-.2, .3, 0), fill_opacity=1)
    b.mark({"nape": (0, .88)}, on="chest")
    with pytest.raises(ValueError, match="along a chain"):
        b.add(cape, on="chest", hangs=.5)
    with pytest.raises(ValueError, match="no end of"):
        b.add(cape, on="body", hangs=P.Hang(below="chest"))
    with pytest.raises(TypeError, match="how much of it hangs"):
        b.add(cape, on="body", hangs="a lot")


@on_legs
def test_a_body_bows_where_its_hands_carry_it_and_where_it_is_pressed(build: str) -> None:
    if build in LEGS_ALONE:  # no hands to hang on, and no shoulders to bow under
        return
    joints = BUILDS[build][0]
    if "chest" not in joints or not BUILDS[build][2]:
        return
    look = 1 if BUILDS[build][2] == "right" else -1
    bows = {}
    for name, more in {"gives": {}, "stiff": {"gives": 0}, "more": {"gives": 2}}.items():
        for how in ("hangs", "pressed", "stands"):
            b = Rig(joints=joints, chains=BUILDS[build][1], sides=("arm", "leg"), profile=BUILDS[build][2], **more)
            s = b.skeleton
            low, high = np.array(s.rest["hips"]), np.array(s.rest["chest"])
            spot = P.Dot((*(low + .5 * (high - low)), 0), radius=1e-4)
            b.add(spot, on="body")
            hand = b.limbs.arms[0][2] if b.limbs.arms else None
            if how == "hangs" and hand:
                b.set_pose({"hips": {"shift": (-.3 * look, -.05)}} | {hand: {"at": (.1 * look, .9)}})
            elif how == "pressed":
                b.set_pose({"body": {"stretch": .8}})
            at = spot.get_center()[:2]
            a, c = (b[j].get_center()[:2] for j in ("hips", "chest"))
            way = (c - a) / np.hypot(*(c - a))
            bows[name, how] = -look * ((at - a) @ np.array([way[1], -way[0]])) / np.hypot(*(high - low))
    assert all(abs(bows[n, "stands"]) < 1e-6 for n in ("gives", "stiff", "more")) and abs(bows["stiff", "pressed"]) < 1e-3 and abs(bows["stiff", "hangs"]) < .03
    assert bows["gives", "pressed"] > .03 and bows["more", "pressed"] > bows["gives", "pressed"]
    if hand:
        assert bows["gives", "hangs"] > bows["stiff", "hangs"] + .02


def test_a_pressed_body_widens_at_the_belly_and_hardly_at_the_collar() -> None:
    b = built("hips and chest")
    rows = {"belly": .6, "collar": .86}
    dots = {n: [P.Dot((x, y, 0), radius=1e-4) for x in (-.05, .05)] for n, y in rows.items()}
    b.add(*(d for pair in dots.values() for d in pair), on="body")
    wide = lambda n: math.dist(*(d.get_center()[:2] for d in dots[n])) / .1  # noqa: E731
    b.set_pose({"body": {"stretch": .75}})
    assert wide("belly") > 1.18 and 1.0 < wide("collar") < wide("belly") - .08
    b.set_pose({"body": {"stretch": 1.25}})
    assert wide("belly") < .88 and wide("collar") > wide("belly") + .05


# -- whatever came first --------------------------------------------------------------------------------


def sitting(b: Rig) -> dict:
    """One thigh lifted, and the back a little forward."""
    s, look, leg = b.skeleton, b.skeleton.profile or 1, b.limbs.legs[1]
    return {leg[1] if leg[0] == s.root else leg[0]: 1.15 * look, s.root: -.2 * look}


@pytest.mark.parametrize("build", ("hips and chest", "both legs on the hips", "from the front", "legs alone"))
def test_a_figure_is_the_same_however_its_chains_are_listed(build: str) -> None:
    joints, chains, profile = (BUILDS | LEGS_ALONE)[build]
    seen = []
    for names in itertools.permutations(chains):
        LEGS_ALONE["now"] = joints, {n: chains[n] for n in names}, profile
        try:
            d = Dressed("now")
        finally:
            del LEGS_ALONE["now"]
        s = d.b.skeleton
        assert s.back == "body" and s.own["body"][0] == s.root and all(s.root not in s.own[c] for c in s.chains if c != "body")
        d.b.set_pose(sitting(d.b))
        seen.append(d.goes())
    assert all(np.allclose(e, seen[0], atol=1e-9) for e in seen) and np.abs(seen[0] - np.array(d.rest)).max() > .2 * d.thigh


def test_a_tail_is_no_back() -> None:
    joints = SIDE_ON | {"bob": (-.08, .5)}
    for chains in ({"tail": "hips bob"} | BODY | LIMBS, BODY | LIMBS | {"tail": "hips bob"}, {"tail": "hips bob", "top": "hips chest head"} | {"leg": LIMBS["leg"]}):
        b = Rig(joints={n: p for n, p in joints.items() if n in " ".join(chains.values()).split()}, chains=chains, sides=[c for c in chains if c in LIMBS], profile="right")
        assert b.skeleton.back == ("body" if "body" in chains else "top") and b.limbs.back == b.skeleton.back
        b.set_pose({"tail": .7})
        assert np.allclose(b["chest"].get_center()[:2], joints["chest"]) and not np.allclose(b["bob"].get_center()[:2], joints["bob"], atol=.01)
        b.add(P.Polygon((-.12, .52, 0), (-.04, .52, 0), (-.04, .3, 0), (-.12, .3, 0), fill_opacity=1), on="tail")
        assert not hanging(b)


@on_legs
def test_a_skirt_lies_on_legs_that_are_drawn_before_it_and_after_it(build: str) -> None:
    def dressed(**order):
        return Dressed(build, 1.6, legs=.8, **order)

    first, last, bare = dressed(), dressed(late=True), Dressed(build, 1.6)
    for d in (first, last, bare):
        d.b.set_pose(sitting(d.b))
    assert np.allclose(first.goes(), last.goes(), atol=1e-9)
    if first.b.skeleton.root not in first.leg:  # or a leg's drawing begins at its knee
        assert np.abs(first.goes() - bare.goes()).max() > .03 * first.thigh


@on_legs
def test_what_is_said_last_of_how_it_hangs_holds_for_all_of_it(build: str) -> None:
    x, y = BUILDS.get(build, LEGS_ALONE.get(build))[0]["hips"]
    pocket = lambda d: P.Dot((x, y - .3 * d.thigh, 0), radius=.02 * d.thigh)  # noqa: E731
    plain, stiff, below = Dressed(build), Dressed(build, says={"hangs": 0}), Dressed(build, says={"hangs": P.Hang(below="head", on=())})
    assert hanging(plain.b) and not hanging(stiff.b)
    for d in (plain, stiff, below):
        d.b.add(pocket(d), on="body", hangs=P.Hang(below="hips"))
        assert len(hanging(d.b)) == 1
        d.b.set_pose(sitting(d.b))
    assert np.allclose(stiff.goes(), plain.goes(), atol=1e-9) and np.allclose(below.goes(), plain.goes(), atol=1e-9)
    plain.b.add(pocket(plain), on="body", hangs=0)
    assert not hanging(plain.b)


def test_what_nothing_hangs_or_bows_of_is_as_it_was() -> None:
    """A bust, a short shirt: no value and no width for what they never do, until somebody has them do it."""
    shirt = lambda low: P.Polygon((-.08, .87, 0), (.08, .87, 0), (.08, low, 0), (-.08, low, 0), fill_opacity=1)  # noqa: E731
    for build, low in (("a bust", .3), ("hips and chest", .5)):
        b = built(build)
        b.add(shirt(low), on="body")
        b.set_pose({"right elbow": .4, "head": {"stretch": 1.1}} if build == "a bust" else {"right elbow": .4})
        assert not hanging(b) and not b._trunk.bowed and len(b._goes_by) == len(b._trunk.names)
        way, _ = b._columns["body", 0]
        assert way.first.volume == .5 and way.second is b._trunk
    b.set_pose({"right hand": {"at": b["left knee"]}})
    assert not hanging(b) and not b._trunk.bowed  # a hand on its own knee carries nothing
    b.set_pose({"right hand": {"at": (.3, .9)}})
    b._settle()
    assert b._trunk.bowed and b._columns["body", 0][0].first.volume == .5
    b.set_pose({"chest": {"stretch": .9}})
    b._settle()
    assert np.ptp(b._columns["body", 0][0].first.volume) > .5


@pytest.mark.parametrize("on", ("the belt", "a dot on the belt", "what the other elbow has on it", "a dot that comes to be there", "told to reach"))
def test_a_hand_on_its_own_body_carries_nothing(on: str) -> None:
    def figure(says):
        b = built("hips and chest")
        b.mark({"belt": (.08, .64)}, on="hips")
        spot = P.Dot((0, .63, 0), radius=1e-4)
        b.add(spot, on="body")
        dot = P.Dot((.3, .9, 0) if on == "a dot that comes to be there" else b["left elbow" if "elbow" in on else "belt"].live.get_center())
        says(b, dot)
        b.set_pose({"hips": {"shift": (-.3, 0)}})
        return b, spot

    def there(b, dot) -> None:
        if on == "told to reach":
            b["right hand"].reach(b["belt"].live.get_center())
        else:
            b.set_pose({"right hand": {"at": b["belt"] if on == "the belt" else dot.live.get_center()}})
        if on == "a dot that comes to be there":
            dot.move_to(b["belt"].live.get_center())
            b._hand_over()  # as before a play

    def with_a_bar(b, dot) -> None:
        there(b, dot)
        b.set_pose({"left hand": {"at": (.05, .9)}})

    (held, a), (_, c), (bar, e), (_, f) = figure(there), figure(lambda b, dot: None), figure(with_a_bar), figure(lambda b, dot: b.set_pose({"left hand": {"at": (.05, .9)}}))
    at = lambda m: m.get_center()[:2]  # noqa: E731
    assert np.allclose(at(a), at(c), atol=1e-9) and not held._trunk.bowed
    where = "left elbow" if "elbow" in on else "belt"
    assert np.allclose(at(held["right hand"]), at(held[where]), atol=1e-3)
    assert np.allclose(at(e), at(f), atol=1e-9) and np.abs(at(e) - at(c)).max() > .005  # the hand on the bar carries as much with the other on the belt
    assert np.allclose(at(bar["right hand"]), at(bar[where]), atol=1e-3)


def test_a_rope_that_comes_to_her_carries_her() -> None:
    """What a hand holds may go by her back, where she can reach it, and carry her all the same."""
    bows = []
    for goes in (False, True):
        b = built("hips and chest")
        b.add(P.Dot((0, .63, 0), radius=1e-4), on="body")
        x = b["chest"].live.get_center()[0] if goes else b["chest"].get_center()[0] - .3
        b.set_pose({"right hand": {"at": P.Dot((x + .25, .95, 0)).live.get_center()}, "hips": {"shift": (-.3, 0)}})
        b._settle()
        bows.append(now(b._goes_by[-1].node.base("value"), "the bow"))
    assert np.abs(bows[0]).max() > .005 and np.allclose(*bows, atol=1e-6)


def test_how_pressed_a_back_is_goes_by_what_is_between_hips_and_shoulders() -> None:
    joints = SIDE_ON | {"waist": (0, .62)}
    at = {}
    for name, says in {"chest": [{"chest": {"stretch": .8}}], "and a head put back": [{"head": {"stretch": .5}}, {"head": {"stretch": 1}, "chest": {"stretch": .8}}],
                       "and a waist told to stay": [{"waist": {"stretch": 1}, "chest": {"stretch": .8}}], "a head": [{"head": {"stretch": .5}}], "nothing": []}.items():
        b = Rig(joints=joints, chains={"body": "hips waist chest neck head"} | LIMBS, sides=("arm", "leg"), profile="right")
        spot = P.Dot((0, .62, 0), radius=1e-4)
        b.add(spot, on="body")
        for pose in says:
            b.set_pose(pose)
        at[name] = spot.get_center()[0]
    assert at["chest"] < -.004 and at["chest"] == pytest.approx(at["and a head put back"], abs=1e-9) == pytest.approx(at["and a waist told to stay"], abs=1e-9)
    assert at["a head"] == pytest.approx(at["nothing"], abs=1e-9)


@pytest.mark.parametrize("build", ("hips and chest", "looks to the left", "limbs first"))
def test_a_hem_stays_on_the_ground_where_a_walk_has_left_it(build: str) -> None:
    high = .25
    d = Dressed(build, 2.0)
    s, look = d.b.skeleton, d.b.skeleton.profile
    walk = P.Walk(d.b, by=2.0 * look, ground=lambda x: high * float(np.clip(look * x - .3, 0, 1)))
    for n, v in walk._end.items():
        d.b._step(n).set_value(v)
    feet = [d.b[leg[2]].get_center()[1] for leg in d.b.limbs.legs]
    assert np.allclose(feet, s.rest[d.leg[2]][1] + high, atol=.01)
    ground = min(feet) - (s.rest[d.leg[2]][1] - 0.0)
    for low in (.0, .1, .19):
        d.b.set_pose({s.root: {"shift": (0, -low)}})
        assert d.goes()[..., 1].min() > ground - .02, low
    foot = d.b.limbs.legs[0][2]  # one that is held up in the air stands on nothing
    was = d.goes()
    d.b.set_pose({foot: {"at": (d.b[foot].get_center()[0], feet[0] + .15)}})
    assert np.abs(d.goes()[..., 1].min() - was[..., 1].min()) < .02


@pytest.mark.parametrize("what", ("a hip", "the figure", "its back"))
@pytest.mark.parametrize("build", ("hips and chest", "from the front", "legs alone"))
def test_a_skirt_goes_all_the_way_round_without_a_jump(build: str, what: str) -> None:
    """Looked at closer and closer wherever it goes far in a step."""
    d = Dressed(build, 1.5)
    s, leg, turned = d.b.skeleton, d.leg, [0.0]
    joint = leg[1] if leg[0] == s.root else leg[0]

    def at(a: float) -> np.ndarray:
        if what == "the figure":
            d.b.rotate(a - turned[0], about_point=P.ORIGIN)
            turned[0] = a
        else:
            d.b.set_pose({joint if what == "a hip" else s.root: float(a)})
        return d.goes()

    far = lambda p, q: np.linalg.norm(p - q, axis=2).max() / d.thigh  # noqa: E731
    row = [(a, at(a)) for a in np.linspace(-math.pi - .1, math.pi + .1, 45)]
    assert max(far(p, q) for (_, p), (_, q) in zip(row, row[1:])) > .1
    for one, other in zip(row, row[1:]):
        while far(one[1], other[1]) > .2:
            middle = (one[0] + other[0]) / 2
            assert other[0] - one[0] > 1e-3, (middle, far(one[1], other[1]))
            half = middle, at(middle)
            one, other = max((one, half), (half, other), key=lambda two: far(two[0][1], two[1][1]))


def test_a_first_bone_of_next_to_nothing() -> None:
    joints = SIDE_ON | {"pelvis": (0, .5401)}
    b = Rig(joints=joints, chains={"body": "hips pelvis chest neck head"} | LIMBS, sides=("arm", "leg"), profile="right")
    pleats = [P.Polygon((x, .7, 0), (x + .002, .7, 0), (x + .003, .2, 0), (x - .001, .2, 0), fill_opacity=1) for x in np.linspace(-.1, .1, 60)]
    b.add(*pleats, on="body")
    falls, = hanging(b).values()
    assert falls.threads.hem.rise > .1 and len(falls.threads.hem.out[0]) < 200
    b.set_pose({"right hip": 1.2})
    low, high = (np.array([p.get_center()[:2] for p in pleats])[k] for k in (0, -1))
    assert high[0] > .12 and abs(low[0] + .1) < .1
