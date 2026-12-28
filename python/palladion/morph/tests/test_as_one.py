"""Two drawings that go over as one shape (`Transform(a, b, as_one=True)`): what is under way, drawn here in numbers, and what a film makes of it."""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
import warnings
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import Tracker
from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir.diagnostics import DiagnosticError
from palladion.morph.as_one import drawn as D
from palladion.morph.as_one.figure import Figure
from palladion.morph.as_one.stage import Curve, between, ring_verbs, shares, stage

ROOT = Path(__file__).resolve().parents[4]
HEAD = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 400 300">'
BLUE, ORANGE = (31 / 255, 111 / 255, 235 / 255), (1.0, 123 / 255, 57 / 255)
SHIP = HEAD + '''<defs><linearGradient id="h" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#a85b2c"/><stop offset="1" stop-color="#4d2413"/></linearGradient></defs>
<rect x="193" y="30" width="9" height="180" fill="#5b3a22"/><path fill="#f6ead0" d="M188 45 C130 80 110 130 105 185 L188 185 Z"/><path fill="#e8d3a6" d="M208 60 C270 95 285 140 290 185 L208 185 Z"/>
<path fill="url(#h)" d="M60 200 L345 200 C335 245 300 270 270 272 L130 272 C95 268 70 240 60 200 Z"/><circle cx="200" cy="245" r="9" fill="#ffd98a"/></svg>'''
CLOUD = HEAD + '''<path fill="#cfdcf2" d="M80 230 C20 230 15 160 70 150 C60 90 130 70 160 105 C180 45 270 45 285 110 C340 95 385 140 360 185 C385 225 340 240 310 230 Z"/>
<path fill="none" stroke="#7f95bf" stroke-width="5" stroke-linecap="round" d="M95 190 C100 170 130 165 145 180 M250 170 C270 150 310 155 315 180"/></svg>'''
SUN = HEAD + '''<circle cx="200" cy="150" r="120" fill="#f7c531"/><circle cx="172" cy="130" r="12" fill="#3a2a10"/><circle cx="228" cy="130" r="12" fill="#3a2a10"/><circle cx="169" cy="126" r="3.5" fill="#fff"/>
<circle cx="225" cy="126" r="3.5" fill="#fff"/><circle cx="148" cy="165" r="12" fill="#f59a5a"/></svg>'''
OWL = HEAD + '''<path fill="#6b4a34" d="M120 70 L150 95 C180 80 220 80 250 95 L280 70 C292 120 300 180 280 230 C262 280 138 280 120 230 C100 180 108 120 120 70 Z"/><ellipse cx="160" cy="138" rx="14" ry="18" fill="#241509"/>
<ellipse cx="240" cy="138" rx="14" ry="18" fill="#241509"/><circle cx="156" cy="130" r="4" fill="#fff"/><circle cx="236" cy="130" r="4" fill="#fff"/><path fill="#f0a030" d="M190 152 L210 152 L200 174 Z"/></svg>'''
CYCLOPS = HEAD + '''<path fill="#6b4a34" d="M110 60 L290 60 L290 270 L110 270 Z"/><circle cx="185" cy="135" r="13" fill="#2a1a0c"/></svg>'''
MARK = HEAD + '''<path fill="#1f6feb" fill-rule="evenodd" d="M200 25 A125 125 0 1 1 199.9 25 Z M200 75 A75 75 0 1 0 200.1 75 Z"/>
<path fill="#ff7b39" d="M200 100 L216 135 L254 138 L225 162 L234 199 L200 179 L166 199 L175 162 L146 138 L184 135 Z"/></svg>'''


def boy(arm, lean=0) -> str:
    ax, ay = arm
    return HEAD + f'''<g transform="rotate({lean} 200 270)"><path id="legs" fill="#3f4b74" d="M165 190 L160 280 L190 280 L200 215 L212 280 L242 280 L235 190 Z"/><path fill="#d24c40" d="M162 115 C170 100 230 100 238 115 L240 200 L160 200 Z"/>
<path fill="none" stroke="#b33f36" stroke-width="26" stroke-linecap="round" stroke-linejoin="round" d="M230 125 L{(230 + ax) / 2 + 12} {(125 + ay) / 2 + 8} L{ax} {ay}"/><circle id="hand" cx="{ax}" cy="{ay}" r="14" fill="#e8b088"/>
<circle id="head" cx="200" cy="70" r="34" fill="#e8b088"/><circle cx="190" cy="74" r="4" fill="#222"/><circle cx="214" cy="74" r="4" fill="#222"/></g></svg>'''


def read():
    """Gives what reads the files, and measures words."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject import set_measure_provider

    if not (exe := ROOT / "build" / "release" / "bin" / "pld-measure").exists():
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL"):
            pytest.fail("pld-measure is not built")
        pytest.skip("pld-measure is not built")
    return set_measure_provider(TypesetToolProvider(exe))


@pytest.fixture(autouse=True)
def tool():
    from palladion.mobject import set_measure_provider

    previous = read()
    yield
    set_measure_provider(previous)


@pytest.fixture(scope="module")
def art(tmp_path_factory):
    """`art(text)`: a drawing, 4 high."""
    from palladion.mobject import set_measure_provider

    at = tmp_path_factory.mktemp("art")

    def made(text: str, height: float = 4.0):
        path = at / f"{hashlib.md5(text.encode()).hexdigest()}.svg"
        path.write_text(text)
        previous = read()
        try:
            return P.SVGMobject(str(path), height=height)
        finally:
            set_measure_provider(previous)

    return made


def number(node, prop):
    from palladion.rig.reads import as_it_begins

    return tuple(as_it_begins(v) if isinstance(v, Expr) else float(v) for v in D.base(node, prop))


def values(its):
    from palladion.rig.reads import as_it_begins

    return [as_it_begins(v) if isinstance(v, Expr) else float(v) for v in its]


def drawn(h):
    return D.Drawn([(m.node, D.STILL, 1.0) for m in h._carriers()], number, D.line_of, None, values)


class Pair:
    def __init__(self, a, b, marks=()):
        self.first, self.second = drawn(a), drawn(b)
        self.curve = Curve(self.first, self.second, marks)

    def seen(self, r: float, n: int = 300) -> tuple[np.ndarray, np.ndarray]:
        """The one shape at a share of the way, colours by how much is there and how much, and how much of each square its outline covers."""
        c = self.curve
        its = D.Drawn([(stage(self.first, self.second, c, r), D.STILL, 1.0)], number, D.line_of, None, values)
        rings = np.concatenate([c.at(k, r) for k in range(len(c.lines))]) + c.middles[0]
        low, high = rings.min(0), rings.max(0)
        cell = float((high - low).max()) / (n - 20)
        low = (low + high) / 2 - n / 2 * cell
        return its(low, cell, (n, n)), D.cover(ring_verbs([k for line in c.lines for k in line.counts]), rings, low, cell, (n, n)), (low, cell)


def told(look: np.ndarray) -> np.ndarray:
    """On grey."""
    return look[..., :3] + (1 - look[..., 3:]) * .5


@pytest.fixture(scope="module")
def ship(art):
    return Pair(art(CLOUD), art(SHIP))


@pytest.fixture(scope="module")
def mark(art):
    return Pair(art(MARK), art(SHIP))


@pytest.fixture(scope="module")
def boys(art):
    return Pair(art(boy((262, 195))), art(boy((300, 60), -6)))


# -- the shape under way ------------------------------------------------------------------------------------
@pytest.mark.parametrize("name", ["ship", "mark", "boys"])
def test_it_begins_as_the_one_drawing_and_ends_as_the_other(name, request):
    pair = request.getfixturevalue(name)
    for r, own in ((0.0, pair.first), (1.0, pair.second)):
        look, _, (low, cell) = pair.seen(r)
        if r:
            low = low - pair.curve.middles[0] + pair.curve.middles[1]
        off = np.abs(told(look) - told(own(low, cell, look.shape[:2]))).max(2)
        assert off.max() < .2 and off.mean() < 3e-4  # on its edge, where lines stand for the curves


@pytest.mark.parametrize("name", ["ship", "mark", "boys"])
def test_its_outline_is_one_all_the_way_and_never_longer_than_at_an_end(name, request):
    from scipy import ndimage

    c = request.getfixturevalue(name).curve
    counts = [k for line in c.lines for k in line.counts]
    long = []
    for r in np.linspace(0, 1, 41):
        rings = np.split(np.concatenate([c.at(k, r) / c.grows ** r for k in range(len(c.lines))]), np.cumsum(counts)[:-1])
        long.append(sum(np.linalg.norm(np.roll(p, -1, 0) - p, axis=1).sum() for p in rings))
        q = np.concatenate(rings)
        cell = np.ptp(q, 0).max() / 280
        a = np.pad(D.cover(ring_verbs(counts), q, q.min(0) - 5 * cell, cell, (300, 300)), 1) > .5
        pieces = sorted([*np.bincount(ndimage.label(a)[0].ravel())[1:], *np.bincount(ndimage.label(~a)[0].ravel())[1:]], reverse=True)
        assert sum(pieces[1 + len(counts):]) < 1e-3 * a.sum()
    assert max(long) < 1.02 * max(long[0], long[-1])


def sharpest(curve, r: float, wide: float = .02) -> float:
    """The smallest radius of the outline under way, in sizes of the drawing, over so long a stretch."""
    least = np.inf
    for k, line in enumerate(curve.lines):
        for p in np.split(curve.at(k, r) / curve.grows ** r, np.cumsum(line.counts)[:-1]):
            size, s = np.sqrt(np.prod(np.ptp(p, 0))), np.r_[0, np.cumsum(np.linalg.norm(np.roll(p, -1, 0) - p, axis=1))]
            u, h = np.arange(0, s[-1], .005 * size), wide * size / 2
            x, y, z = (np.stack([np.interp(np.mod(u + d, s[-1]), s, np.r_[p[:, c], p[0, c]]) for c in (0, 1)], 1) for d in (-h, 0, h))
            a, b = y - x, z - y
            least = min(least, h / size / np.abs(np.arctan2(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0], (a * b).sum(1))).max())
    return least


@pytest.mark.parametrize("name, begins, ends", [("ship", .3, .65), ("mark", 0.0, .65)])
def test_what_comes_or_goes_of_the_outline_is_round_and_never_a_nick(name, begins, ends, request):
    curve = request.getfixturevalue(name).curve
    for r in np.linspace(begins, ends, 15):  # after the corners of the one have gone, and before those of the other come: the ring has none
        assert sharpest(curve, r) > .025


@pytest.mark.parametrize("name", ["ship", "mark"])
def test_nothing_is_seen_through_it_nor_beside_it(name, request):
    from scipy import ndimage

    pair = request.getfixturevalue(name)
    for r in (.4, .5, .6):
        look, much, _ = pair.seen(r)
        inside, outside = ndimage.binary_erosion(much > .99, iterations=2), ndimage.binary_erosion(much < .01, iterations=2)
        assert look[..., 3][inside].min() > .99 and look[..., 3][outside].max() < .01


def test_a_hole_closes_on_what_stands_in_it_in_its_own_paint(mark):
    shows = []
    for r in np.linspace(0, .34, 12):
        look, *_ = mark.seen(r)
        there = look[..., 3] > .98
        colour = look[there][:, :3]
        blue, orange = (np.linalg.norm(colour - c, axis=1) < .02 for c in (BLUE, ORANGE))
        shows.append([(look[..., 3] > .5).sum(), blue.mean() + orange.mean()])
    holes = np.array(shows)
    assert holes[-1, 0] > 1.2 * holes[0, 0]  # it has closed
    assert holes[:5, 1].min() > .985  # and its edge had one colour while the star is sharp


def test_an_arm_turns_and_stays_an_arm(boys):
    assert boys.curve.one and boys.curve.weak is None

    def hand(r: float) -> np.ndarray:
        look, _, (low, cell) = boys.seen(r)
        y, x = np.nonzero((np.linalg.norm(look[..., :3] - (232 / 255, 176 / 255, 136 / 255), axis=2) < .03) & (look[..., 3] > .98))
        at = low + np.stack([x + .5, y + .5], 1) * cell
        at = at[at[:, 0] > boys.curve.middles[0][0] + .75]  # not the head
        return at.mean(0)

    ways = np.array([hand(r) for r in np.linspace(0, 1, 9)])
    steps = np.linalg.norm(np.diff(ways, axis=0), axis=1)
    straight = np.linalg.norm(ways[-1] - ways[0])
    assert steps.sum() > 1.08 * straight and steps.max() < 2.5 * np.median(steps)  # round the shoulder, and evenly


def test_what_is_painted_inside_lies_on_one_place_when_the_paint_goes_over(boys):
    a, b = (boys.curve.met.met()[k] for k in (0, 1))
    first, second = boys.curve.met.seen
    on = boys.curve.met.much
    off = lambda x, y: float((np.abs(x - y).max(2) * on).sum() / on.sum())  # noqa: E731
    assert off(first, second) > .015 and off(a, b) < .003


def test_a_detail_that_both_have_goes_to_its_place_and_is_never_gone(art):
    pair = Pair(art(SUN), art(OWL))
    eyes, *others = [d for d in pair.curve.details if d.closed], [d for d in pair.curve.details if not d.closed]
    assert len(eyes) == 4 and others == [[]]  # two eyes, and what glints in each; the cheek and the beak have none
    apart = []
    for r in np.linspace(0, 1, 7):
        look, _, (low, cell) = pair.seen(r)
        dark = np.argwhere((look[..., :3].max(2) < .24) & (look[..., 3] > .98)) * cell
        left, right = (dark[side] for side in (dark[:, 1] < dark[:, 1].mean(), dark[:, 1] >= dark[:, 1].mean()))
        assert min(len(left), len(right)) * cell ** 2 > .05
        apart.append(right[:, 1].mean() - left[:, 1].mean())
    assert (np.diff(apart) > 0).all()


def test_one_of_two_eyes_alone_goes_nowhere(art):
    assert Pair(art(SUN), art(CYCLOPS)).curve.details == []


def test_marks_make_one_thing_of_two_that_lie_far_apart(art):
    a, b = art(boy((262, 195))), art(boy((262, 195), 40))
    assert not (c := Pair(a, b).curve).one and c.weak[0] == "far"
    middle = lambda h: np.array(h.get_center()[:2], float)  # noqa: E731
    marks = [(middle(a[n]), middle(b[n])) for n in ("head", "hand", "legs")]
    assert Pair(a, b, marks).curve.one


# -- poses of one figure ----------------------------------------------------------------------------------------
class Poses:
    """Two poses as `between` takes them over: `at(k, r)`: where the outline of the `k`th part of the first is at a share of the way."""

    def __init__(self, a, b, same=(), names=({}, {})):
        self.figure = f = between(drawn(a), drawn(b), (), same, names)
        assert isinstance(f, Figure) and f.weak is None
        self.of = {i: k for k, (i, _) in enumerate(f.got.pairs)}

    def at(self, k: int, r: float) -> np.ndarray:
        m = self.figure.moved
        s = m.limbs[self.of[k]].strands[0]
        return np.einsum("nkd,k->nd", m.told[s.at:s.at + len(s.ends[0])], np.array(shares(r, m.shares), float))

    def shows(self, r: float, n: int = 240) -> np.ndarray:
        return D.Drawn([(self.figure.stage(r), D.STILL, 1.0)], number, D.line_of, None, values)(np.array([-3.0, -3.0]) + self.figure.middles[0], 6 / n, (n, n))


LEGS, COAT, ARM, HAND, HEAD_ = range(5)
WAY = np.linspace(0, 1, 9)


@pytest.fixture(scope="module", params=[((300, 60), 25), ((300, 60), 80), ((150, 150), -30)], ids=["leans", "falls", "crosses"])
def poses(art, request):
    return Poses(art(boy((262, 195))), art(boy(*request.param)))


def test_every_part_of_a_figure_is_met_in_its_other_pose(poses):
    assert sorted(poses.figure.got.pairs) == [(k, k) for k in range(7)] and not poses.figure.riders


def test_a_limb_keeps_its_length_and_a_head_its_roundness_and_they_stay_joined(poses):
    long = lambda x: np.linalg.norm(np.diff(x, axis=0), axis=1).sum()  # noqa: E731
    arms = [long(poses.at(ARM, r)) for r in WAY]
    shorter, longer = sorted((arms[0], arms[-1]))  # the two are not drawn quite as long
    assert .97 * shorter < min(arms) and max(arms) < 1.03 * longer
    assert all(.93 * shorter < long(poses.at(ARM, r)) < 1.07 * longer for r in (-.1, 1.1))  # and where a rate goes beyond
    for r in WAY:
        head = poses.at(HEAD_, r)
        middle = head.mean(0)
        round_ = np.linalg.norm(head - middle, axis=1)
        assert round_.std() < .01 * round_.mean()
        eyes = [poses.at(k, r).mean(0) for k in (5, 6)]
        assert all(np.linalg.norm(e - middle) < .6 * round_.mean() for e in eyes)
        hand, end = poses.at(HAND, r).mean(0), poses.at(ARM, r)[-1]
        assert np.linalg.norm(hand - end) < .03  # where the arm ends


def test_the_gap_between_two_legs_stays_open(poses):
    from palladion.morph.laid.outline import area

    much = [abs(area(poses.at(LEGS, r))) for r in WAY]
    assert min(much) > .95 * much[0] and max(much) < 1.05 * much[0]


def test_its_colours_are_those_of_the_drawing_all_the_way(poses):
    paints = np.array([[int(c[k:k + 2], 16) / 255 for k in (0, 2, 4)] for c in ("3f4b74", "d24c40", "b33f36", "e8b088", "222222")])
    for r in (.25, .5, .75):
        look = poses.shows(r)
        there = look[..., 3] > .99
        off = np.abs(look[there][:, None, :3] - paints).max(2).min(1)
        assert (off < .01).mean() > .96  # but for the edges between them


def test_it_moves_without_a_jump(poses):
    at = np.array([np.concatenate([poses.at(k, r) for k in range(7)]) for r in np.linspace(0, 1, 49)])
    steps = np.linalg.norm(np.diff(at, axis=0), axis=2)
    assert np.abs(np.diff(steps, axis=0)).max() < .1 * steps.max()


def limbs(arm: str, before: bool, more: str = "") -> str:
    """A coat with an arm behind or before it."""
    its = [f'<path fill="none" stroke="#3a6ea5" stroke-width="22" stroke-linecap="round" d="{arm}"/>', '<rect x="150" y="100" width="90" height="140" fill="#d24c40"/>']
    return HEAD + '<rect x="160" y="230" width="70" height="60" fill="#333"/>' + more + "".join(its[::-1] if before else its) + '<circle cx="195" cy="72" r="28" fill="#e8b088"/></svg>'


def test_an_arm_from_behind_comes_before_while_it_lies_over_least(art):
    one = Poses(art(limbs("M165 115 L110 190", False)), art(limbs("M165 115 L230 180", True)))
    arm = next(k for k, p in enumerate(one.figure.looks[0].parts) if p.wide)
    twice = [fade for what, fade in one.figure.order if what == one.of[arm]]
    assert len(twice) == 2 and {f[0] for f in twice} == {0, 1} and twice[0][1] == twice[1][1]
    blue = lambda r: ((np.abs(one.shows(r)[..., :3] - (58 / 255, 110 / 255, 165 / 255)).max(2) < .02)).sum()  # noqa: E731
    much = [blue(r) for r in (0.0, .9, 1.0)]
    assert much[1] > 1.1 * much[0] and abs(much[1] - much[2]) < .1 * much[2]


def test_a_leg_that_one_drawing_hides_comes_out_from_behind_its_twin(art):
    leg = lambda x: f'<path fill="#333" d="M185 230 L215 230 L{x + 14} 292 L{x - 14} 292 Z"/>'  # noqa: E731
    body = '<rect x="160" y="100" width="80" height="140" fill="#d24c40"/><circle cx="200" cy="72" r="28" fill="#e8b088"/></svg>'
    one = Poses(art(HEAD + leg(200) + body), art(HEAD + leg(160) + leg(240) + body))
    assert len(one.figure.got.pairs) == 4 and len(one.figure.got.behind) == 1 and not one.figure.riders


def test_a_figure_of_which_every_part_is_named_is_one(art):
    a, b = (art(HEAD + f'<rect id="torso" x="{x}" y="150" width="100" height="110" fill="#36c"/><circle id="skull" cx="{x + 50}" cy="70" r="40" fill="#e84"/></svg>') for x in (150, 180))
    s = scene_of(a)
    s.play(P.Transform(a, b, same=["torso", "skull"]))
    s.to_wire()
    from palladion.timeline.shapes import _subtree

    of = lambda h, name: {id(n) for m in h[name]._carriers() for n in _subtree(m.node)}  # noqa: E731
    middle = lambda h: np.array(h.get_center()[:2], float)  # noqa: E731
    names = ("torso", "skull")
    assert isinstance(between(drawn(a), drawn(b), [(middle(a[n]), middle(b[n])) for n in names], [(of(a, n), of(b, n)) for n in names], ({}, {})), Figure)


def test_what_an_author_says_is_the_same_goes_there(art):
    from palladion.timeline.shapes import _subtree

    def juggler(*ids) -> str:
        balls = "".join(f'<circle id="{name}" cx="{x}" cy="150" r="16" fill="#2f9e58"/>' for name, x in zip(ids, (110, 290), strict=True))
        return HEAD + '<rect x="160" y="100" width="80" height="140" fill="#d24c40"/><circle cx="200" cy="72" r="28" fill="#e8b088"/>' + balls + "</svg>"

    a, b = art(juggler("one", "two")), art(juggler("one", "two"))
    of = lambda h, name: {id(n) for m in h[name]._carriers() for n in _subtree(m.node)}  # noqa: E731
    assert (2, 2) in Poses(a, b).figure.got.pairs
    assert {(2, 3), (3, 2)} <= set(Poses(a, b, same=[(of(a, "one"), of(b, "two"))]).figure.got.pairs)


def test_every_corner_of_a_part_is_there_as_it_begins(art):
    """Poses that differ too much for the same places of an outline to go together as they are told."""
    a, b = art(boy((262, 195))).stretch(1.6, 0), art(boy((300, 60), 20))
    one = Poses(a, b)
    for k, p in enumerate(one.figure.looks[0].parts):
        here = one.at(k, 0.0) + one.figure.middles[0]
        corners = p.line if len(p.line) < 10 else p.line[::7]
        assert np.linalg.norm(corners[:, None] - here[None], axis=2).min(1).max() < .02


def shaped(leg: str, more: str = "") -> str:
    """A cup on a box, and something else."""
    return HEAD + f'<g transform="rotate({leg} 200 150)"><rect x="150" y="150" width="100" height="100" fill="#3366cc"/>{more}</g></svg>'


@pytest.mark.parametrize("more", [
    '<path d="M120 40 L200 140 L280 40" fill="#e84" stroke="#fff" stroke-width="8"/>',  # an open line round what is filled
    '<path d="M130 270 L270 270" fill="#e84" stroke="#fff" stroke-width="8"/>',  # and one with nothing in it
    '<circle cx="200" cy="100" r="40" fill="#e84"/><g opacity=".5"><path d="M120 40 L280 260" stroke="#fff" stroke-width="8"/><path d="M280 40 L120 260" stroke="#a22" stroke-width="8"/></g>',
    '<circle cx="200" cy="100" r="40" fill="#e84"/><circle cx="150" cy="200" r="60" fill="#6cc" style="mix-blend-mode:multiply"/>',
], ids=["open", "line", "crossed", "multiplied"])
def test_a_drawing_that_only_turns_looks_the_same_all_the_way(art, tmp_path, more):
    a, b = art(shaped("0", more)), art(shaped("0", more)).shift([.02, 0, 0])
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True), run_time=.5, rate_func=P.linear)
    still = scene_of(art(shaped("0", more)).shift([.01, 0, 0]))
    still.wait(.2)
    assert (np.abs(Film(s, tmp_path).picture(5) - Film(still, tmp_path).picture(1)).max(2) > .1).mean() < 3e-4


def test_a_page_is_cut_whenever_the_drawing_itself_shows(art, tmp_path):
    a, b = ends(art, two=(boy((262, 195)), boy((470, 60))))
    s = scene_of(a)
    s.play(P.ReplacementTransform(a, b, as_one=True, rate_func=P.there_and_back), run_time=.5)
    s.wait(.2)
    s.play(P.ReplacementTransform(b, c := art(boy((262, 195))).move_to([0, 0, 0]), as_one=True), run_time=.5)
    s.wait(.2)
    s.play(P.Transform(c, ends(art, two=(boy((262, 195)), boy((470, 60))))[1], as_one=True), run_time=.5)
    s.wait(.2)
    film = Film(s, tmp_path)
    still = scene_of(ends(art, two=(boy((262, 195)), boy((470, 60))))[1])
    still.wait(.2)
    want = Film(still, tmp_path).picture(1)
    assert np.abs(film.picture(12) - want).max() < .02 and np.abs(film.picture(40) - want).max() < .02


def test_more_shapes_than_can_be_looked_through_are_no_figure(monkeypatch, art):
    from palladion.morph.as_one import parts

    monkeypatch.setattr(parts, "MOST", 5)
    assert not Figure(drawn(art(boy((262, 195)))), drawn(art(boy((300, 60), 25)))).good


def test_lines_are_laid_on_each_other_a_few_at_a_time_as_all_at_once(monkeypatch):
    from palladion.morph.as_one import parts

    rng = np.random.default_rng(1)
    a, b = (np.cumsum(rng.normal(size=(n, parts.TOLD, 2)) @ (1, 1j), axis=1) for n in (7, 5))
    whole = parts.lies(a, b, True)
    monkeypatch.setattr(parts, "AT_ONCE", 700)
    assert all(np.allclose(x, y) for x, y in zip(whole, parts.lies(a, b, True), strict=True))


def test_two_things_are_no_figure(art):
    assert all(isinstance(between(drawn(art(a)), drawn(art(b)), (), (), ({}, {})), Curve) for a, b in ((CLOUD, SHIP), (OWL, SHIP), (MARK, SHIP)))


def test_what_alone_is_alike_does_not_melt(art):
    """A star of five and one of five that is slimmer keep their points; a cloud and a ship have none in common."""
    def star(small: int, colour: str) -> str:
        at = [(200 + (120 if k % 2 == 0 else small) * np.sin(np.pi * k / 5), 150 - (120 if k % 2 == 0 else small) * np.cos(np.pi * k / 5)) for k in range(10)]
        within = f'<circle cx="200" cy="150" r="{small * .7:.0f}" fill="#111"/>' if small > 60 else '<rect x="196" y="60" width="8" height="150" fill="#ffe"/>'
        return HEAD + f'<path fill="{colour}" d="M' + " L".join(f"{x:.1f} {y:.1f}" for x, y in at) + f' Z"/>{within}</svg>'

    far = lambda c, r: np.linalg.norm(c.at(0, r) - c.at(0, r).mean(0), axis=1).max()  # noqa: E731
    stars = Pair(art(star(50, "#d24c40")), art(star(80, "#2f9e58"))).curve
    assert not stars.one and far(stars, .5) > .93 * far(stars, 0.0)


# -- in a film ------------------------------------------------------------------------------------------------
def _exe(name: str, *where: str) -> str:
    exe = (name == "pld-ir" and os.environ.get("PALLADION_PLD_IR")) or str(ROOT.joinpath("build", "release", *where, name))
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1" and name == "pld-ir":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {name}")
        pytest.skip(f"no {name}: build the release preset")
    return exe


class Film:
    """A scene as the engine has it. `ask`: values by name, given at every frame."""

    def __init__(self, scene, tmp_path, *, pictures_only=False, **ask):
        self.seats = {}
        for name, v in ask.items():
            its = [Tracker(key=f"{name} {k}") for k in range(len(v))]
            for t, x in zip(its, v, strict=True):
                t.value = (x, 0.0)
            scene.core.root.add(*its)
            self.seats[name] = [t.key for t in its]
        self.wire = scene.to_wire()
        self.at = tmp_path / f"{len(list(tmp_path.iterdir()))}.pldn"
        (wire := self.at.with_suffix(".wire")).write_bytes(self.wire)
        if pictures_only:  # the picture tool runs the full build, including typesetting; pld-ir does not
            return
        self._ask("build", wire, "-o", self.at)
        self.ids = {n.get("key"): str(n["id"]) for n in json.loads(self._ask("dump", self.at))["composition"]["nodes"]}
        self.frames = self.evaluated()

    def _ask(self, *args) -> str:
        got = subprocess.run([_exe("pld-ir", "cpp", "ir"), *map(str, args)], capture_output=True, text=True)
        assert got.returncode == 0, got.stderr
        return got.stdout

    def evaluated(self, frames: str | None = None) -> list:
        return [json.loads(line)["nodes"] for line in self._ask("evaluate", self.at, *(["--frames", frames] if frames else [])).splitlines()]

    def __getitem__(self, name) -> np.ndarray:
        return np.array([[float.fromhex(f[self.ids[k]]["properties"]["value"][0]) for k in self.seats[name]] for f in self.frames])

    def picture(self, frame: int, wide: int = 640) -> np.ndarray:
        exe, at = _exe("pld-n5-package", "bin"), self.at.parent / f"{self.at.stem}-{frame}.wire"
        at.write_bytes(self.wire)
        got = subprocess.run([exe, f"{wide}@{frame}", str(at)], capture_output=True, text=True)
        assert got.returncode == 0, got.stderr
        head, body = at.with_suffix(".pam").read_bytes().split(b"ENDHDR\n", 1)
        k = dict(line.split(b" ", 1) for line in head.split(b"\n") if b" " in line)
        most = int(k[b"MAXVAL"])
        return np.frombuffer(body, ">u2" if most > 255 else np.uint8).reshape(int(k[b"HEIGHT"]), int(k[b"WIDTH"]), -1).astype(float) / most


def scene_of(*on):
    s = P.Scene(fps=20)
    s.add(*on)
    return s


def ends(art, k=.8, two=(CLOUD, SHIP)):
    return art(two[0]).scale(k).move_to([-3, 0, 0]), art(two[1]).scale(k).move_to([3, .5, 0])


#: Of two things, which melt; and of one figure, whose parts go over each by itself.
BOTH = pytest.mark.parametrize("two", [(CLOUD, SHIP), (boy((262, 195)), boy((300, 60), 25))], ids=["things", "poses"])


def middle(h) -> list:
    return [h.live.get_center()[k] for k in (0, 1)]


@BOTH
@pytest.mark.parametrize("form", [P.Transform, P.ReplacementTransform])
def test_its_first_picture_is_the_one_and_its_last_the_other(art, tmp_path, form, two):
    a, b = ends(art, two=two)
    s = scene_of(a)
    s.wait(.2)
    s.play(form(a, b, as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.2)
    film = Film(s, tmp_path)
    for frames, h in (((3, 4), ends(art, two=two)[0]), ((24, 26), ends(art, two=two)[1])):
        still = scene_of(h)
        still.wait(.2)
        still = Film(still, tmp_path).picture(1)
        off = [np.abs(film.picture(f) - still).max(2) for f in frames]
        whole = off[0] if frames[0] == 3 else off[-1]
        assert whole.max() == 0  # before it begins, and from its end on, it is the drawing itself
        assert off[1 if frames[0] == 3 else 0].max() < .06  # and beside that, but for the last bit of its edge


@pytest.mark.parametrize("form", [P.Transform, P.ReplacementTransform])
def test_what_is_under_way_is_not_cut_off_where_a_page_ends(art, tmp_path, form):
    out = [boy((470, 60)), boy((460, 180), 10)]  # both reach beyond the page
    a, b = ends(art, two=out)
    s = scene_of(a)
    s.play(form(a, b, as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.2)
    s.play((a if form is P.Transform else b).animate.shift([-1, 0, 0]), run_time=.2)
    s.wait(.1)
    film = Film(s, tmp_path)
    much = [(film.picture(f, 320)[..., :3].max(2) > .02).sum() for f in (0, 1, 10, 19, 21, 28)]
    assert min(much) > .9 * min(much[0], much[-1])
    still = scene_of(ends(art, two=out)[1].shift([-1, 0, 0]))
    still.wait(.2)
    assert np.abs(film.picture(28) - Film(still, tmp_path).picture(1)).max() < .02


@BOTH
def test_a_frame_alone_is_the_films_and_a_second_compile_writes_the_same(art, tmp_path, two):
    def made():
        a, b = ends(art, two=two)
        s = scene_of(a)
        s.play(P.Transform(a, b, as_one=True), a.animate.rotate(.5), run_time=.5)
        return s

    film = Film(made(), tmp_path)
    assert film.evaluated("4:5") == film.frames[4:5]
    assert Film(made(), tmp_path).wire == film.wire


def test_it_goes_there_by_its_own_place_along_an_arc_and_past_it_smoothly(art, tmp_path):
    a, b = ends(art)
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True, path_arc=np.pi), run_time=1, rate_func=P.linear)
    c, d = ends(art)
    s.add(c)
    s.play(P.Transform(c, d, as_one=True, rate_func=P.ease_out_back), run_time=1)
    s.wait(.1)
    film = Film(s, tmp_path, arc=middle(a), past=middle(c))
    arc, past = film["arc"], film["past"]
    assert np.allclose(arc[0], (-3, 0), atol=.02) and np.allclose(arc[21:], (3, .5), atol=.02)
    assert arc[:20, 1].min() < -2.5  # half a turn, below
    assert past[20:40, 0].max() > 3.2 and np.allclose(past[-1], (3, .5), atol=.02)
    assert np.abs(np.diff(past[20:], 2, axis=0)).max() < .7


def test_in_a_group_that_moves_and_turns_it_ends_as_much_further(art, tmp_path):
    a, b = ends(art)
    g = P.VGroup(a, P.Square().shift([-3, -2, 0]))
    s = scene_of(g)
    s.play(g.animate.shift([1, 0, 0]), P.Transform(a, b, as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.1)
    x = Film(s, tmp_path, at=middle(a))["at"]
    assert np.allclose(x[-1], (4, .5), atol=.02) and np.abs(np.diff(x[:20], 2, axis=0)).max() < .02


def test_what_follows_it_goes_along_without_a_jump(art, tmp_path):
    a, b = ends(art)
    dot = P.Dot().always.next_to(a, P.UP)
    s = scene_of(a, dot)
    s.wait(.2)
    s.play(P.Transform(a, b, as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.2)
    x = Film(s, tmp_path, at=middle(dot))["at"]
    assert np.linalg.norm(np.diff(x, axis=0), axis=1).max() < 1.4 * np.linalg.norm(x[-1] - x[0]) / 20


@BOTH
@pytest.mark.parametrize("form", [P.Transform, P.ReplacementTransform])
def test_one_that_begins_inside_another_goes_on_from_there(art, tmp_path, form, two):
    a, b = ends(art, two=two)
    c = art(MARK).scale(.8).move_to([0, 2, 0])
    s = scene_of(a)
    first = form(a, b, as_one=True, run_time=1, rate_func=P.linear)
    second = form(a if form is P.Transform else b, c, as_one=True, run_time=1, rate_func=P.linear)
    s.play(P.AnimationGroup(first, P.Succession(P.Wait(.5), second)))
    s.wait(.2)
    film = Film(s, tmp_path)
    still = scene_of(art(MARK).scale(.8).move_to([0, 2, 0]))
    still.wait(.2)
    assert np.abs(film.picture(32) - Film(still, tmp_path).picture(1)).max() == 0
    pictures = [film.picture(f, 320) for f in range(7, 14)]
    steps = [np.abs(x - y).mean() for x, y in zip(pictures, pictures[1:])]
    assert steps[2] < 2 * np.median(steps)  # from frame 9 to 10, on which the second begins


@BOTH
def test_one_drawing_shows_at_a_time_and_a_rate_that_comes_back_gives_it_back(art, tmp_path, two):
    a, b = ends(art, two=two)
    s = scene_of(a)
    s.wait(.2)
    s.play(P.Transform(a, b, as_one=True, rate_func=P.there_and_back), run_time=1)
    s.wait(.2)
    film = Film(s, tmp_path)
    assert np.abs(film.picture(26) - film.picture(1)).max() == 0


@BOTH
def test_a_colour_and_an_opacity_given_meanwhile_and_after_hold(art, tmp_path, two):
    a, b = ends(art, two=two)
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True), a.animate.set_fill("#30a050"), run_time=1)
    s.play(a.animate.set_opacity(.5), run_time=.5)
    s.wait(.1)
    want = ends(art, two=two)[1].set_fill("#30a050").set_opacity(.5)
    still = scene_of(want)
    still.wait(.2)
    assert np.abs(Film(s, tmp_path).picture(31) - Film(still, tmp_path).picture(1)).max() < .02


def test_a_picture_goes_as_one_without_a_word(art, tmp_path):
    y, x = np.mgrid[:120, :160]
    there = (x - 80) ** 2 / 70 ** 2 + (y - 60) ** 2 / 50 ** 2 < 1
    paint = np.dstack([np.where(x < 80, 220, 40), y * 2, np.full_like(x, 60), there * 255]).astype(np.uint8)
    a, b = ends(art)[0], P.ImageMobject(paint, height=2).move_to([3, 0, 0])
    s = scene_of(a)
    s.play(P.Transform(a, b), run_time=.5)
    s.play(a.animate.shift([-1, 0, 0]), run_time=.25)
    s.wait(.1)
    still = scene_of(P.ImageMobject(paint, height=2).move_to([2, 0, 0]))
    still.wait(.2)
    assert np.abs(Film(s, tmp_path).picture(16) - Film(still, tmp_path).picture(1)).max() < .02
    with pytest.raises(NotImplementedError, match="as_one=True"):
        s = scene_of(c := P.Circle())
        s.play(P.Transform(c, P.ImageMobject(paint), as_one=False))
        s.to_wire()


def test_a_part_by_part_change_after_it_goes_from_the_parts_it_has_then(art, tmp_path):
    a, b = ends(art)
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True), run_time=.25)
    s.play(P.Transform(a, P.Square(fill_opacity=1).shift([0, 1, 0])), run_time=.5)
    s.wait(.1)
    x = Film(s, tmp_path, at=middle(a))["at"]
    assert np.allclose(x[-1], (0, 1), atol=.02)


def disc(x=0.0, color="#c04030"):
    return P.Circle(radius=.8, color=color, fill_opacity=1, stroke_width=0).shift([x, 0, 0])


def test_a_fill_that_comes_meanwhile_is_under_a_line_that_had_none(art, tmp_path):
    a = P.Circle(color="#c04030")
    s = scene_of(a)
    s.play(P.Transform(a, P.Square(fill_opacity=1, stroke_width=0), as_one=True), a.animate.set_fill(opacity=1), run_time=1, rate_func=P.linear)
    look = Film(s, tmp_path).picture(6)
    assert look[look.shape[0] // 2, look.shape[1] // 2, 0] > .1


def test_what_fades_out_meanwhile_leaves_nothing(tmp_path):
    a = disc()
    s = scene_of(a)
    s.play(P.Transform(a, P.Rectangle(height=.4, width=5, color="#000000", fill_opacity=1, stroke_width=0), as_one=True), a.animate.set_opacity(0),
           run_time=1, rate_func=P.linear)
    assert Film(s, tmp_path).picture(15)[..., :3].max() < .02  # black, over black


def test_one_that_takes_no_time_is_there_at_once(tmp_path):
    a = disc(-3)
    s = scene_of(a)
    s.wait(.2)
    s.play(P.Transform(a, P.Square(fill_opacity=1).shift([3, 1, 0]), as_one=True, run_time=0))
    s.wait(.2)
    x = Film(s, tmp_path, at=middle(a))["at"]
    assert np.allclose(x[2], (-3, 0), atol=1e-3) and np.allclose(x[-1], (3, 1), atol=1e-3)


@pytest.mark.parametrize("one, two", [(True, True), (True, False), (False, True)])
def test_an_object_goes_one_way_at_a_time(one, two):
    a = disc(-3)
    s = scene_of(a)
    s.play(P.Transform(a, disc(3), as_one=one), P.ReplacementTransform(a, disc(), as_one=two))
    with pytest.raises(DiagnosticError, match="one outline goes one way"):
        s.to_wire()


def test_marks_say_which_piece_goes_with_which(art):
    a, b = P.VGroup(disc(-2), disc(2)), P.VGroup(disc(-2), disc(2))
    places = lambda c: sorted(tuple(np.sign(e[:, 0].mean()) for e in line.ends) for line in c.lines)  # noqa: E731
    assert places(Pair(a, b).curve) == [(-1, -1), (1, 1)]
    assert places(Pair(a, b, [((-2, 0), (2, 0)), ((2, 0), (-2, 0))]).curve) == [(-1, 1), (1, -1)]


def test_bars_go_as_one_where_it_is_said():
    ax = P.Axes(x_range=(0, 4), y_range=(0, 2))
    a, b = ax.plot_bars({1: 1., 2: 1.}), ax.plot_bars({1: 1., 2: 1.5, 3: 1.})
    s = scene_of(ax, a)
    s.play(P.ReplacementTransform(a, b, as_one=True))
    assert b"OneShape" in s.to_wire()


# -- what is said ------------------------------------------------------------------------------------------------
def _part_after(art):
    a, b = ends(art)
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True))
    s.play(a[0].animate.shift([1, 0, 0]))
    return s


def _part_meanwhile(art):
    a, b = ends(art)
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True), a[1].animate.shift([1, 0, 0]))
    return s


def _parts_inside(art):
    a, b = ends(art)
    s = scene_of(a)
    s.play(P.AnimationGroup(P.Transform(a, b, as_one=True, run_time=2), P.Succession(P.Wait(1), P.Transform(a, P.Square()))))
    return s


def _after_parts(art):
    a = P.Circle()
    s = scene_of(a)
    s.play(P.Transform(a, P.Square()))
    s.play(P.Transform(a, ends(art)[1], as_one=True))
    return s


@pytest.mark.parametrize("kind", ["light", "text", "formula"])
def test_a_picture_bends_what_has_no_bendable_paint(kind, tmp_path):
    if kind == "light":
        a = disc().set_light(P.Lamp(direction=(-1, 1, .5)))
    else:
        a = P.Text("Fine") if kind == "text" else P.MathTex("x^2")
    s = scene_of(a)
    s.wait(.2)
    s.play(P.Transform(a, disc(2), as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.2)
    film = Film(s, tmp_path, pictures_only=True)
    before, first, bent, last = [film.picture(k, 1920)[..., :3] for k in (3, 4, 8, 24)]
    assert before.max() > .1 and bent.max() > .1 and last.max() > .1
    assert np.abs(first - before).sum() < .08 * before.sum()
    assert np.abs(first - bent).sum() > .05 * before.sum()
    assert np.array_equal(bent, film.picture(8, 1920)[..., :3])


def a_lit_room(lamp, *on, stand=()):
    """A floor and a wall in the light of a lamp, which give it on, and what is in there."""
    ground = P.Ground(-1.7, horizon=1.2)
    floor, wall = (P.Rectangle(width=14.4, height=h, fill_color=c, fill_opacity=1, stroke_width=0).move_to((0, y, 0)) for h, c, y in ((2.6, "#8d6a4a", -2.7), (5.6, "#c9c2b4", 1.4)))
    P.VGroup(floor, wall).set_light(lamp, form={"#8d6a4a": ground, "#c9c2b4": ground.wall(-1.4)})
    for h in stand:
        h.stand_on(ground)
    s = scene_of(wall, floor, *on)
    s.wait(.2)
    return s


@pytest.mark.parametrize("where", ["room", "ground"])
def test_a_lit_figure_goes_by_its_parts_and_keeps_its_light(where, art, tmp_path, monkeypatch):
    """In a room by a far lamp, and standing on a painted ground by a near one; the other pose is on no scene."""
    from palladion.morph.as_one import stage

    figures, between = [], stage.between
    monkeypatch.setattr(stage, "between", lambda *a: figures.append(between(*a)) or figures[-1])

    def film(lit: bool):
        lamp = P.Lamp(direction=(-.7, .5, .5)) if where == "room" else P.Lamp((-3, 2), front=1.5)
        a, b = art(boy((262, 195))), art(boy((300, 60), -6)).shift((.6, 0, 0))
        for h in (a, b) if lit else ():
            h.set_light(lamp)
        s = a_lit_room(lamp, a, stand=(a, b) if where == "ground" else ())
        s.play(P.Transform(a, b, as_one=True), run_time=1, rate_func=P.linear)
        s.wait(.2)
        return Film(s, tmp_path, pictures_only=True)

    lit = film(True)
    assert isinstance(figures[0], stage.Figure) and len(figures[0].paints) >= 2 * (len(figures[0].got.pairs) - 1) >= 10  # all but the arm, a line, on which no light is
    looks = [lit.picture(k, 960)[..., :3] for k in (3, 4, 14, 22, 23, 24)]
    flat = film(False).picture(14, 960)[..., :3]
    own = np.abs(looks[2] - looks[0]).sum()
    steps = [np.abs(b - a).sum() for a, b in zip(looks, looks[1:])]
    assert steps[0] < .03 * own and steps[4] < 1.3 * steps[3], (steps, own)  # it begins as it is drawn, and lands by a step no larger than the one before
    assert np.abs(looks[2] - flat).sum() > .3 * own  # lit all the way
    assert np.array_equal(looks[2], lit.picture(14, 960)[..., :3])


def test_a_limb_drawn_as_a_line_is_one_limb_all_the_way_with_a_soft_edge_too(art, tmp_path):
    def film(soft: float):
        a, b = art(boy((262, 195))), art(boy((300, 60), 18))
        for h in (a, b) if soft else ():
            h.set_edge(soft=soft)
        s = scene_of(a)
        s.play(P.Transform(a, b, as_one=True), run_time=1, rate_func=P.linear)
        return Film(s, tmp_path, pictures_only=True).picture(10, 640)[..., :3]

    sharp = film(0)
    assert np.abs(film(.02) - sharp).sum() < .06 * sharp.sum()


def test_a_landed_light_survives_the_next_change(tmp_path):
    s = scene_of(a := disc())
    s.play(P.Transform(a, disc(1).set_light(P.Lamp(direction=(-1, 1, .5))), as_one=True), run_time=.5)
    s.wait(.2)
    s.play(P.Transform(a, disc(2), as_one=True))
    film = Film(s, tmp_path, pictures_only=True)
    before, first = [film.picture(k)[..., :3] for k in (13, 14)]
    assert before.max() > .1 and np.abs(first - before).sum() < .08 * before.sum()


def test_an_interrupted_block_keeps_its_captured_ink(tmp_path):
    s = scene_of(a := P.Text("Fine lines"))
    first = P.Transform(a, P.Text("Letters"), as_one=True, run_time=1, rate_func=P.linear)
    second = P.Transform(a, P.Text("More words"), as_one=True, run_time=1, rate_func=P.linear)
    s.play(P.AnimationGroup(first, P.Succession(P.Wait(.3), second)))
    film = Film(s, tmp_path, pictures_only=True)
    # The first stage would've switched its source off on frame 12.
    ink = [film.picture(k, 960)[..., 0].sum() for k in (5, 6, 11, 12, 13)]
    assert min(ink) > .65 * max(ink) > 0


@pytest.mark.parametrize("block", [True, False])
def test_the_sheet_margin_includes_a_soft_edge(tmp_path, block):
    a = P.Square(side_length=1, fill_opacity=1, stroke_width=0).set_edge(soft=.9)
    s = scene_of(a)
    s.wait(.2)
    s.play(P.Transform(a, P.Text("Fine lines") if block else disc(), as_one=True))
    film = Film(s, tmp_path, pictures_only=True)
    before, first = [film.picture(k, 1280)[..., :3] for k in (3, 4)]
    assert before.max() > .1 and np.abs(first - before).max() < .05


def test_a_caster_block_is_refused_too():
    a = disc()
    s = scene_of(disc(.4).set_light(P.Lamp((2, 1), front=1), casts=a), a)
    s.play(P.Transform(a, P.Text("Fine lines"), as_one=True))
    with pytest.raises(DiagnosticError, match="casts="):
        s.to_wire()


def test_a_trimmed_letter_is_refused():
    s = scene_of(a := P.Text("Fine"))
    a[0].node.trim_end = .5
    s.play(P.Transform(a, disc(), as_one=True))
    with pytest.raises(DiagnosticError, match="drawn in part"):
        s.to_wire()


def test_the_sheet_margin_includes_an_offset_shadow(tmp_path):
    a = P.Layer(disc().set_shadow([P.Shadow(color="#fa9000", opacity=1, offset=(1.5, 0), blur=.05)]))
    s = scene_of(a)
    s.wait(.2)
    s.play(P.Transform(a, P.Text("Fine lines"), as_one=True))
    film = Film(s, tmp_path, pictures_only=True)
    before, first = [film.picture(k, 1280)[..., :3] for k in (3, 4)]
    assert before[:, 790:, :].sum() > 50
    assert np.abs(first - before).sum() < .05 * before.sum()


def test_a_piece_with_no_partner_does_not_pull_the_clear_border_across_the_frame(tmp_path):
    s = scene_of(a := P.Text("Fine lines", font_size=42))
    s.wait(.2)
    s.play(P.Transform(a, P.MathTex("x^2+y^2"), as_one=True), run_time=1, rate_func=P.linear)
    s.wait(.2)
    film = Film(s, tmp_path, pictures_only=True)
    # The word keeps its counters: early on, the sum of ink goes with the size of its box,
    # rather than swelling as the spaces between letters are filled in.
    def density(k):
        a = film.picture(k, 1280)[..., 0]
        y, x = np.nonzero(a > .5)
        return a.sum() / ((np.ptp(x) + 1) * (np.ptp(y) + 1))

    assert abs(density(10) / density(4) - 1) < .15
    for k in (5, 6, 8, 21, 22, 23):
        rgb = film.picture(k, 1280)[..., :3]
        assert not np.any(rgb[:250]) and not np.any(rgb[470:])  # no ink anywhere near these rows


def test_the_light_moves_in_a_bent_drawing_and_its_frame_alone(tmp_path):
    from fractions import Fraction

    def made(moves):
        lamp = P.Lamp(direction=(-1, .35, .5))
        a = disc().set_light(lamp)
        s = scene_of(a)
        s.wait(.2)
        light = [lamp.direction.animate.set_value((1, .35, .5))] if moves else []
        s.play(P.Transform(a, disc(.4).set_light(lamp), as_one=True), *light, run_time=1, rate_func=P.linear)
        s.wait(.2)
        return s

    static = Film(made(False), tmp_path, pictures_only=True).picture(12)
    moving = Film(made(True), tmp_path, pictures_only=True)
    frame = moving.picture(12)
    assert np.abs(frame - static).max() > .1
    moving.wire = made(True).to_wire(at=Fraction(12, 20))
    assert np.array_equal(frame, moving.picture(12))


def test_a_shadow_cast_on_another_drawing_is_not_silently_dropped():
    lamp = P.Lamp((2, 1), front=1)
    a = disc().set_light(lamp)
    s = scene_of(disc(.4).set_light(lamp, casts=a), a)
    s.play(P.Transform(a, disc(-1), as_one=True))
    with pytest.raises(DiagnosticError, match="casts="):
        s.to_wire()


def _nothing(art):
    s = P.Scene()
    s.play(P.Transform(P.VGroup(), art(SHIP), as_one=True))
    return s


def _all_clear(art):
    s = scene_of(a := P.Circle(fill_opacity=0, stroke_opacity=0))
    s.play(P.Transform(a, art(SHIP), as_one=True))
    return s


def _no_size(art):
    s = scene_of(a := P.Circle())
    s.play(P.Transform(a, P.Square().scale(0), as_one=True))
    return s


def _a_computed_curve(art):
    s = scene_of(a := P.FunctionGraph(lambda x: x * x))
    s.play(P.Transform(a, art(SHIP), as_one=True))
    return s


@pytest.mark.parametrize("made, says", [
    (_part_after, r"ReplacementTransform\(x, y, as_one=True\)"),
    (_part_meanwhile, "no parts on its way"),
    (_parts_inside, "as_one=True too"),
    (_after_parts, "as_one=True too"),
    (_nothing, "draws nothing"),
    (_all_clear, "nothing of it is seen"),
    (_no_size, "with <Square>: nothing of it is seen"),
    (_a_computed_curve, "computed as the film runs"),
])
def test_what_cannot_be_is_refused_by_name_with_what_can(art, made, says):
    with pytest.raises(DiagnosticError, match=says) as e:
        made(art).to_wire()
    assert e.value.code == "MANIM_FORM_UNSUPPORTED" and "test_as_one.py" in str(e.value)


def test_what_is_given_wrong_is_refused_where_it_is_written(art):
    a, b = art(boy((262, 195))), art(boy((300, 60)))
    for given, error in (({"lag_ratio": .1, "as_one": True}, ValueError), ({"same": ["nose"]}, KeyError), ({"same": [(1, 2)]}, TypeError), ({"same": [(b[0], a[0])]}, ValueError),
                         ({"same": ["head"], "as_one": False}, ValueError), ({"as_one": "yes"}, TypeError)):
        with pytest.raises(error):
            P.Transform(a, b, **given)
    assert P.Transform(a, b, same=["head"]).as_one is True


def test_a_weak_pair_is_said_once(art):
    def one(lean) -> str:  # all of one shape: it has no parts that could be met
        return HEAD + f'''<g transform="rotate({lean} 200 270)"><path id="all" fill="#3f4b74" d="M165 280 L160 120 L90 60 L105 45 L180 95 L180 40 L220 40 L220 95 L240 120 L300 195 L280 210 L236 160 L240 280 L212 280 L200 215 L190 280 Z"/></g></svg>'''

    def warned(**given) -> list:
        a, b = art(one(0)), art(one(70))
        s = scene_of(a)
        s.play(P.Transform(a, b, **given))
        with warnings.catch_warnings(record=True) as got:
            warnings.simplefilter("always")
            s.to_wire()
            s.to_wire()
        return [str(w.message) for w in got if type(w.message).__name__ == "WeakPairWarning"]

    said = warned(as_one=True)
    assert len(said) == 1 and "same=" in said[0]


def test_poses_need_no_marks(art):
    a, b = art(boy((262, 195))), art(boy((262, 195), 40))
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True))
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        s.to_wire()


def test_a_shape_without_the_word_goes_part_by_part_as_before():
    from palladion.core.nodes import Captured

    a, b = P.Circle(), P.Square()
    s = scene_of(a)
    s.play(P.Transform(a, b))
    got = []
    from palladion.timeline import shapes

    held = shapes.Shapes.bind_boxes
    try:
        shapes.Shapes.bind_boxes = lambda self: (got.extend(self.all), held(self))[1]
        s.to_wire()
    finally:
        shapes.Shapes.bind_boxes = held
    assert [type(p.captured) for x in got for p in x.pairs] == [Captured] and not got[0].one and N.own_drawing(a.node) == 1


# -- at a line of the script ------------------------------------------------------------------------------------------------


def stands(h) -> list:
    """Its middle and its size, for a line."""
    return [*h.get_center()[:2], h.width, h.height]


def in_film(h) -> list:
    """The same, for every frame."""
    r, u = h.live.get_right(), h.live.get_top()
    x, y = middle(h)
    return [x, y, 2 * (r[0] - x), 2 * (u[1] - y)]


def of_two(x=0.0) -> P.VGroup:
    return P.VGroup(disc(x - .5), P.Square(.8, color=P.BLUE, fill_opacity=1).shift([x + .7, .4, 0]))


def the_whole(s, a):
    pass


def moved(s, a):
    s.play(a.animate.shift([.5, 1, 0]), run_time=.2)


def moved_at_a_line(s, a):
    a.shift([.5, 1, 0])


def sized(s, a):
    s.play(a.animate.scale(.5), run_time=.2)
    a.next_to([0, 2, 0], P.UP)


def as_one_again(s, a):
    s.play(P.Transform(a, of_two(2), as_one=True), run_time=.2)


def part_by_part(s, a):
    s.play(P.Transform(a, of_two(2)), run_time=.2)
    s.play(P.Transform(a, P.Square(1.5, fill_opacity=1).shift([0, 1, 0])), run_time=.2)


def with_one_more(s, a):
    a.add(disc(4))
    s.wait(.1)


def one_more_and_on(s, a):
    a.add(disc(4))
    s.play(P.Transform(a, P.Square(1.5, fill_opacity=1).shift([0, 1, 0])), run_time=.2)


@pytest.mark.parametrize("then", [the_whole, moved, moved_at_a_line, sized, as_one_again, part_by_part, with_one_more, one_more_and_on])
@pytest.mark.parametrize("target", ["drawing", "one", "group"])
def test_a_line_reads_the_whole_as_it_is_drawn(art, tmp_path, target, then):
    if target == "drawing" and then in (part_by_part, one_more_and_on):
        pytest.skip("its gradient is placed in the scene, and goes nowhere part by part")
    a = of_two()
    b = {"drawing": lambda: art(SHIP).scale(.6).move_to([3, .5, 0]), "one": lambda: disc(2), "group": lambda: P.VGroup(of_two(3), disc(3))}[target]()
    s = scene_of(a)
    s.play(P.Transform(a, b, as_one=True), run_time=.2)
    then(s, a)
    says = stands(a)
    s.wait(.1)
    at = Film(s, tmp_path, at=in_film(a))["at"]
    assert np.allclose(at[-1], says, atol=.01)
    assert np.linalg.norm(at[-1] - at[0]) > .5


def test_one_shape_that_becomes_another_is_read_at_a_line(tmp_path):
    a = disc()
    s = scene_of(a)
    s.play(P.Transform(a, of_two(3), as_one=True), run_time=.2)
    says = stands(a)
    s.wait(.1)
    assert np.allclose(Film(s, tmp_path, at=in_film(a))["at"][-1], says, atol=.01)


def test_a_copy_at_a_line_is_what_the_object_became(art, tmp_path):
    a = of_two()
    s = scene_of(a)
    s.play(P.Transform(a, of_two(3), as_one=True), run_time=.2)
    b = a.copy().shift([0, 2, 0])
    s.add(b)
    says = stands(b)
    s.wait(.1)
    film = Film(s, tmp_path, at=in_film(b))
    assert np.allclose(film["at"][-1], says, atol=.01)
    still = scene_of(of_two(3), of_two(3).shift([0, 2, 0]))
    still.wait(.2)
    assert np.abs(film.picture(5) - Film(still, tmp_path).picture(1)).max() < .02


def test_a_part_of_what_became_one_shape_is_no_part_any_more(tmp_path):
    """What it says goes for a read, a move, a play and a copy: nothing is drawn where it stands."""
    def scene():
        a = of_two()
        s = scene_of(a)
        s.play(P.Transform(a, of_two(3), as_one=True), run_time=.2)
        return s, a

    acts = {
        "read": lambda s, a: a[0].get_center(),
        "size": lambda s, a: a[1].width,
        "beside": lambda s, a: disc().next_to(a[1], P.UP),
        "copied": lambda s, a: s.add(a[0].copy()),
        "moved": lambda s, a: a[0].shift([1, 0, 0]),
        "painted": lambda s, a: a[0].set_fill(P.RED),
        "played": lambda s, a: s.play(a[0].animate.shift([1, 0, 0])),
        "changed": lambda s, a: s.play(P.Transform(a[0], disc(1))),
        "changed as one": lambda s, a: s.play(P.Transform(a[0], disc(1), as_one=True)),
        "replaced": lambda s, a: s.play(P.ReplacementTransform(a[0], disc(1))),
        "replaced as one": lambda s, a: s.play(P.ReplacementTransform(a[0], disc(1), as_one=True)),
        "copied over": lambda s, a: s.play(P.TransformFromCopy(a[0], disc(1))),
        "faded": lambda s, a: s.play(P.FadeOut(a[0])),
        "faded over": lambda s, a: s.play(P.FadeTransform(a[0], disc(1))),
        "stood on": lambda s, a: (s.add(c := disc(-3)), s.play(P.Transform(c, a[0]))),
        "taken out": lambda s, a: a.remove(a[0]),
        "taken off": lambda s, a: s.remove(a[0]),
        "put elsewhere": lambda s, a: s.add(P.VGroup(a[0])),
        "changed in its place": lambda s, a: a.__setitem__(0, disc(1)) if hasattr(a, "__setitem__") else a.remove(a[0]),
    }
    silent = []
    for name, act in acts.items():
        s, a = scene()
        try:
            act(s, a)
            s.wait(.1)
            s.to_wire()
        except DiagnosticError as e:
            if "ReplacementTransform(" not in str(e):
                silent.append((name, str(e)))
        except Exception as e:  # noqa: BLE001 - which it is, is said below
            silent.append((name, repr(e)))
        else:
            silent.append((name, "goes through"))
    assert silent == [], "\n".join(map(str, silent))


@pytest.mark.parametrize("does", [lambda g: g.animate.shift([0, 1, 0]), lambda g: g.animate.scale(.5), lambda g: g.animate.set_opacity(.5), P.FadeOut])
def test_all_its_former_parts_in_a_group_of_their_own_are_not_the_object(does):
    a = of_two()
    s = scene_of(a)
    s.play(P.Transform(a, of_two(3), as_one=True), run_time=.2)
    with pytest.raises(DiagnosticError, match="Act on the whole"):
        s.play(does(P.VGroup(*a)), run_time=.2)
        s.to_wire()


def test_the_members_of_a_part_of_it_stay_as_they_are():
    a = P.VGroup(of_two(), disc(2))
    s = scene_of(a)
    s.play(P.Transform(a, of_two(3), as_one=True), run_time=.2)
    with pytest.raises(DiagnosticError, match="taken over as one shape"):
        a[0].add(disc(5))


def test_what_is_put_into_an_object_later_makes_no_earlier_change_one_shape(tmp_path):
    a, b = of_two(), of_two(3)
    s = scene_of(a)
    s.play(P.Transform(a, b), run_time=.2)
    a.add(P.ImageMobject(np.full((4, 4, 3), 200, np.uint8), height=1).shift([0, 2, 0]))
    assert np.allclose(a[0].get_center()[:2], b[0].get_center()[:2])
    s.wait(.1)
    s.to_wire()
