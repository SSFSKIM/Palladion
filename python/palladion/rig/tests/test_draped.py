"""What hangs over a ridge (`rig.drapes`, `palladion.rig.strand`): it is thrown, comes down over it and lies there, slides, is pulled off and falls, alike at any number of frames a second;
it is drawn in two layers that don't turn over themselves; and a film of it is the same whichever way it is worked out."""

from __future__ import annotations

import json
import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import strand as S

from .evaluation import build, lines
from .test_figure import place, values, watched
from .test_landing import M as Plain
from .test_landing import ease, woman
from .test_own_time import PLD_SCENE, described

D = P.DEGREES


class M(Plain):
    arcsin = math.asin


# -- its steps, in numbers ------------------------------------------------------------------------------------------------
def rope(long=2.4, wide=.6, rub=.5, held=False, n=8, ground=None) -> S.Rope:
    falls = (math.tau * 1.5) ** 2 * long / 6
    return S.Rope([long / n] * n, wide, falls, .96 * math.sqrt(2 * falls / long), .36 / long, rub, held, ground)


def film(r: S.Rope, root, ridge, hands=(), seconds=3.0, fps=24) -> list:
    """Its state on each frame. `ridge`: at a time its ends, how much the pose says it lies there, how far it stands out, how thick the fold is and, if said, how much is on the first side."""
    starts = np.cumsum([0, *r.long])
    loose = lambda t: [(root(t)[0], root(t)[1] - s) for s in starts]  # noqa: E731
    pairs = lambda a, b: [S.Ridge((ridge(a)[0], ridge(b)[0]), (ridge(a)[1], ridge(b)[1]), *ridge(b)[2:])]  # noqa: E731
    out = [S.lies(r, root(0), loose(0), pairs(0, 0), M)]
    for k in range(1, round(seconds * fps) + 1):
        a, b = (k - 1) / fps, k / fps
        out.append(S.step(out[-1], r, (root(a), root(b)), (loose(a), loose(b)), pairs(a, b), [(j, at(a), at(b), float(when(a)), float(when(b))) for j, at, when in hands], 1 / fps, M))
    return out


def joints(state) -> np.ndarray:
    """Where they are, and the crest under them."""
    n = (len(state) - S.REST) // (S.JOINT + S.GRASP)
    return np.array(state[:S.JOINT * n]).reshape(n, S.JOINT)[:, :3]


def of(state, what: int) -> float:
    return state[S.JOINT * ((len(state) - S.REST) // (S.JOINT + S.GRASP)) + what]


RAIL = (-1.0, .5, 1.0, .5)
FAR = lambda t: (-1.4, .8)  # noqa: E731
Q = 8


def thrown(fps=24, **how):
    return film(rope(**how), FAR, lambda t: (RAIL, ease(t, .5, .5), .15, .05), fps=fps, seconds=5)


def lying(**more):
    """On the rail from the start."""
    return dict(root=FAR, ridge=lambda t: (RAIL, 1.0, .15, .05)) | more


def test_a_towel_thrown_at_a_rail_comes_down_over_it_and_stands():
    a = thrown()
    end = joints(a[-1])
    assert of(a[-1], S.ON) == 1 and a[-1] == a[-2]  # it lies, and not a bit of it stirs
    assert abs(end[:, 0]).max() < .05 and end[:, 1].max() < .56  # under the middle of the rail
    assert abs(end[0, 1] + .65) < .05 and abs(end[-1, 1] + .65) < .05  # half of it on either side
    assert (end[:4, 2] < .11).all() and (end[5:, 2] > .19).all()  # one behind it and one before
    assert np.abs(np.hypot(*np.diff(end[:4], axis=0).T[1:]) - .3).max() < .01


def test_on_its_way_it_is_no_hoop():
    """In the picture what comes up goes up all the way to the crest, and what hangs hangs down from there: no strip of one width turns round over it."""
    r = rope()
    for state in thrown()[13:]:
        up, down, _ = layers(state, r, FAR(0))
        assert (np.diff([p[1] for p, _, _ in up]) > -1e-9).all() and (np.diff([p[1] for p, _, _ in down]) < 1e-9).all()


def test_it_comes_down_alike_at_any_number_of_frames():
    a = {fps: np.array([joints(s) for s in thrown(fps)[::fps // 6]]) for fps in (24, 30, 60)}
    assert max(np.abs(a[24] - a[fps]).max() for fps in (30, 60)) < .3
    assert max(np.abs(a[24][-1] - a[fps][-1]).max() for fps in (30, 60)) < .01


def test_it_goes_along_and_swings_after():
    a = film(rope(), **lying(ridge=lambda t: ((-1 + 2 * ease(t, .2, .3), .5, 1 + 2 * ease(t, .2, .3), .5), 1.0, .15, .05)))
    x = np.array([joints(s)[[4, 8], 0] for s in a])
    assert x[8, 1] < x[8, 0] - .05  # its end comes after
    assert np.abs(x[-1] - 2).max() < .05


@pytest.mark.parametrize("side", (1, -1))
@pytest.mark.parametrize("degrees, stays", ((20, True), (50, False)))
def test_it_slides_off_what_is_tipped_too_far(degrees, stays, side):
    def ridge(t):
        a = side * degrees * D * ease(t, .2, .5)
        return (-math.cos(a), .5 - math.sin(a), math.cos(a), .5 + math.sin(a)), 1.0, .15, .05
    a = film(rope(rub=.6), **lying(ridge=ridge))
    assert (of(a[-1], S.ON) == 1) is stays
    if stays:
        assert of(a[-1], Q) == .5
    else:
        off = next(k for k, s in enumerate(a) if of(s, S.ON) < 0)
        assert joints(a[off])[4, 0] * side < -.6 and joints(a[-1])[:, 1].max() < -5  # over its lower end


def test_the_side_that_is_much_the_heavier_takes_it_off():
    at = lambda share, rub: of(film(rope(rub=rub), **lying(ridge=lambda t: (RAIL, 1.0, .15, .05, share)))[-1], S.ON)  # noqa: E731
    assert at(.4, .3) == 1 and at(.15, .3) == -1 and at(.85, .3) == -1  # e^(.3 pi) is 2.6
    assert at(.15, .8) == 1


@pytest.mark.parametrize("joint", (8, 0))
def test_a_hand_pulls_it_over_the_rail_and_off(joint):
    at = lambda t: (.8 * ease(t, .4, .8), -.7 - 2.2 * ease(t, .4, .8))  # noqa: E731
    a = film(rope(), **lying(hands=[(joint, at, lambda t: .3 < t < 2)]))
    s = np.array([of(x, S.S) for x in a])
    k = next(k for k, x in enumerate(a) if of(x, S.ON) < 0)
    assert 10 < k < 28 and (np.diff(s[:k]) * (1 if joint == 0 else -1) > -1e-9).all()  # it comes over towards the hand, and is off
    assert np.allclose(joints(a[40])[joint, :2], at(40 / 24))  # which has it as long as it holds it
    assert joints(a[46])[:, 1].min() < -4 and joints(a[-1])[:, 1].max() < -4  # it hangs from there, and then falls


@pytest.mark.parametrize("side", (1, -1))
def test_a_hand_draws_it_along_the_rail_and_off_its_end(side):
    at = lambda t: (side * 2.4 * ease(t, .4, 1.2), -.7 + .9 * ease(t, .4, .4))  # noqa: E731
    a = film(rope(), **lying(hands=[(8, at, lambda t: .3 < t)]))
    q, on = (np.array([of(s, what) for s in a]) for what in (Q, S.ON))
    k = int(np.argmax(on < 0))
    assert 20 < k < 45 and (np.diff(q[:k]) * side > -1e-9).all() and abs(q[k - 2] - .5) > .3


def test_a_pose_that_says_again_what_it_said_throws_nothing():
    a = film(rope(), **lying(ridge=lambda t: (RAIL, 1.0 - 1e-9 * (int(t * 24) % 2), .15, .05), hands=[(8, lambda t: (0.0, -.7 - 2.2 * ease(t, .4, .8)), lambda t: .3 < t < 2)]))
    assert of(a[28], S.ON) < 0 and all(of(s, S.ON) < 0 for s in a[28:])


def test_a_hand_that_comes_no_farther_leaves_it_where_it_lies():
    a = film(rope(), **lying(hands=[(8, lambda t: (.3 * ease(t, .4, .4), -.5), lambda t: .3 < t)]))
    assert of(a[-1], S.ON) == 1 and np.allclose(joints(a[-1])[8, :2], (.3, -.5))


def test_a_hand_gathers_what_it_has_and_its_corners_hang_down():
    r, at = rope(), lambda t: (0.0, -.6 + .9 * ease(t, .5, 1.2))
    a = film(r, **lying(ridge=lambda t: (RAIL, 1.0 - ease(t, .5, .2), .15, .05), hands=[(7, at, lambda t: .3 < t < 3)]), seconds=5)
    layer = lambda state, held, which=0: S.shown(state, r, [(0.0, 0.0)] * 9, [(1.0, 0.0)] * 9, 0.0, M, held=[(7, held, .2)])[which]  # noqa: E731
    up = layer(a[24 * 3 - 6], True)  # all but a short end of it hangs from the hand, on that side
    wide = lambda j: sum(k * abs(up[min(j + i, 8)][1][0]) for i, k in ((-1, 1), (0, 4), (1, 1))) / 6  # noqa: E731
    assert .15 < wide(7) < .25 and .3 < wide(6) < .8 and wide(2) == pytest.approx(1, abs=.02), [wide(j) for j in range(9)]
    way = S.Ribbon([(0.0, -.3 * j) for j in range(9)], .3)
    seen = lambda at: at + way.weights(at) @ way.moved(up)  # noqa: E731
    side, across = np.linspace(-2.4, 0, 97), np.linspace(-.3, .3, 25)
    outline = seen(np.concatenate([np.c_[0 * side - .3, side], np.c_[across, 0 * across], np.c_[0 * side + .3, side[::-1]], np.c_[across[::-1], 0 * across - 2.4]]))
    for x in (-.2, 0, .2):  # what is drawn on it stays within its edges, right up to the hand
        line = seen(np.c_[np.full(60, x), np.linspace(-2.3, -1.2, 60)])
        turns = np.angle(np.exp(1j * np.diff(np.angle((np.r_[outline, outline[:1]][None] - line[:, None]) @ (1, 1j)), axis=1))).sum(1) / math.tau
        assert np.all(abs(turns) > .5) or np.abs(line[abs(turns) <= .5][:, None] - outline[None]).max(2).min(1).max() < .04  # which its fist covers
    end = np.array([(-.3, -2.4), (0.0, -2.4), (0.0, -2.1)])  # its short end, which is on the other side of the hand
    corner, middle, hand = end + way.weights(end) @ way.moved(layer(a[24 * 3 - 6], True, 1))
    assert corner[1] < middle[1] - .02 < hand[1] - .2, (corner, middle, hand)  # and the corners of it hang the lowest
    assert not any(a[-1][S.JOINT * 9 + S.REST:])  # and nothing is left of that once it is let go of


def test_what_a_hand_lets_go_of_opens_out_and_isnt_kicked():
    """Folded back over the hand that had it, a short end lies against the rest of it."""
    a = film(rope(long=4.2, wide=1.7, n=9), **lying(ridge=lambda t: (RAIL, float(t < .3), .15, .05), hands=[(8, lambda t: (0.0, 1.5), lambda t: .2 < t < 3)]), seconds=3.6)
    speed = np.linalg.norm(np.diff(np.array([joints(f)[:-1] for f in a[70:]]), axis=0), axis=2).max(1)
    assert speed[0] < .02 and np.all(speed[1:6] < .06 + .08 * np.arange(1, 6)), speed  # in a frame: it falls, and that gives it .11 more each


def scarf(ridge, hands=(), root=lambda t: (0.0, 0.0), **more):
    return film(rope(2.34, .34, 1.5, True, 7), root, ridge, hands, **more)


NOSE = (-.05, 1.0, .25, 1.0)


def test_what_a_neck_holds_goes_over_the_nose_and_its_springs_have_it_again():
    a = scarf(lambda t: (NOSE, ease(t, .2, .42) - (t > 1.5), .25, .03), seconds=4)
    up, down = joints(a[34]), joints(a[-1])
    assert np.allclose(up[0], 0) and of(a[34], S.S) == pytest.approx(1.03 * math.hypot(.1, 1.03, .25), abs=.02)  # as much as it takes to get there, and the rest hangs
    assert up[-1, 1] < -.1 and up[-1, 2] > .25
    assert of(a[1], S.AWAKE) == 0 and of(a[34], S.AWAKE) == 1 and of(a[-1], S.AWAKE) == 0
    assert down[-1, 1] < -2.2


def test_it_goes_no_lower_than_the_floor_and_lies_there():
    a = film(rope(ground=-1.0), **lying(ridge=lambda t: (RAIL, float(t < .3), .15, .05)))
    end = joints(a[-1])
    assert min(joints(s)[:, 1].min() for s in a) > -1 - 1e-9 and np.abs(end[:, 1] + 1).max() < .2
    assert a[-1] == a[-2]


def test_what_falls_on_its_side_slumps_and_isnt_thrown_up_by_the_floor():
    def ridge(t):
        a = -90 * D * ease(t, .2, .4)
        return (1 + 2 * math.cos(a) - 2, 2 * math.sin(a) + .5, 1 + 2 * math.cos(a), 2 * math.sin(a) + .5 - 1.8 * math.sin(-a)), 1.0, .15, .05
    a = film(rope(long=3, wide=2.4, ground=-2.2), **lying(ridge=ridge))
    k = next(k for k, s in enumerate(a) if of(s, S.ON) < 0)
    y = np.array([joints(s)[:, 1].max() for s in a[k:]])
    assert (np.diff(y) < .3).all() and y[-1] < -2.1 and of(a[-1], S.LEAN) == 0


# -- how it is drawn ------------------------------------------------------------------------------------------------------
def layers(state, r: S.Rope, root, point=0.0):
    starts = np.cumsum([0, *r.long])
    return S.shown(state, r, [(root[0], root[1] - s) for s in starts], [(1.0, 0.0)] * len(starts), point, M)


def turned_over(layer, way: S.Ribbon, half: float) -> float:
    """How much of a layer shows the wrong side, of its area. The one that comes up is seen from behind."""
    mid = np.linspace(0, way.start[-1], 121)[:-1] + way.start[-1] / 240
    w, dw = way._basis(mid)
    at, wide, sides = (np.array([v[k] for v in layer], float) for k in range(3))
    out = []
    for d in np.linspace(-half, half, 9):
        a, b = dw @ at + d * (dw @ wide) + d * d / half * (dw @ sides), w @ wide + 2 * d / half * (w @ sides)
        out.append(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0])
    return np.array(out).ravel()


@pytest.mark.parametrize("wide", (.3, .6, 1.2))
def test_neither_layer_turns_over_itself(wide):
    r = rope(wide=wide)
    way = S.Ribbon([(0, -s) for s in np.cumsum([0, *r.long])], wide / 2)
    side = -np.sign(turned_over([(p, q, (0, 0)) for p, q in zip(way.joints, way.across)], way, wide / 2)).mean()
    assert abs(side) == 1
    for ridge in (lambda t: (RAIL, ease(t, .5, .5), .15, .05), lambda t: ((-1.0, .5 - ease(t, 1, .5), 1.0, .5 + ease(t, 1, .5)), 1.0, .15, .05)):
        for state in film(r, FAR, ridge)[::2]:
            up, down, _ = layers(state, r, FAR(0))
            for layer, s in ((up, side), (down, -side)):
                j = s * turned_over(layer, way, wide / 2)
                assert np.maximum(-j, 0).mean() < .02


def test_what_is_on_the_other_side_is_laid_together_on_the_fold():
    r = rope()
    up, down, much = layers(thrown()[-1], r, FAR(0))
    assert much == pytest.approx(1.2, abs=.02)
    y = lambda layer: np.array([p[1] for p, _, _ in layer])  # noqa: E731
    assert np.allclose(y(up)[5:], .55) and np.allclose(y(down)[:4], .55) and y(down)[-1] < -.6 and y(up)[0] < -.6
    assert np.allclose([w for _, w, _ in down][:4], (1, 0)) and not np.any([d for *_, d in down])


def test_over_a_point_it_is_narrower_and_its_sides_hang():
    state, r = scarf(lambda t: (NOSE, 1.0, .25, .03))[-1], rope(2.34, .34, 1.5, True, 7)
    _, down, _ = layers(state, r, (0, 0), 1.0)
    assert down[1][1][0] == pytest.approx(S.PINCHED) and down[1][2][1] == pytest.approx(-S.DROOPS)  # at the fold
    assert down[-1][1][0] == pytest.approx(1, abs=.05) and abs(down[-1][2][1]) < 1e-9


def test_a_ribbon_at_rest_is_the_drawing_and_knows_its_slopes():
    way = S.Ribbon([(0, 0), (.3, -.5), (.2, -1.1), (.4, -1.6), (.9, -1.9)], .3)
    rng = np.random.default_rng(1)
    s, d = rng.uniform(-.1, 2.3, 60), rng.uniform(-.2, .2, 60)
    c, _, a, _, _ = way._middle(s)
    P_ = c + d[:, None] * a
    assert np.abs(way.weights(P_) @ way.rest - P_).max() < 1e-9
    v, e = rng.normal(size=way.rest.shape), 1e-6
    for i in (0, 1):
        by = (way.weights(P_ + np.eye(2)[i] * e) @ v - way.weights(P_ - np.eye(2)[i] * e) @ v) / (2 * e)
        assert np.abs(way.slopes(P_)[:, i] @ v - by).max() < 1e-4


# -- on a scene -----------------------------------------------------------------------------------------------------------
FPS = 24
needs_scene = pytest.mark.skipif(not PLD_SCENE.exists(), reason="no pld-scene built")


def towel(add=None, hangs=(-3.0, 1.0), long=2.4, wide=.6, n=6, **how):
    x, y = hangs
    t = P.Rig(joints={f"t{i}": (x, y - long * i / n) for i in range(n + 1)}, chains={"towel": " ".join(f"t{i}" for i in range(n + 1))})
    t.add(add or P.Rectangle(width=wide, height=long, fill_opacity=1, stroke_width=0, key="cloth").move_to((x, y - long / 2, 0)), on="towel")
    return t.drapes("towel", how.pop("over", None) or {"rail": how.pop("rail")}, **how)


def rail(*ends):
    a, b = ends or ((-1, .5, 0), (1, .5, 0))
    return P.Line(a, b, stroke_width=8)


THROW = {(.1, .5): {"towel": {"over": "rail"}}}


def follow(t, tmp, ir, *things, play=None, joints=None):
    s = P.Scene(fps=FPS)
    s.add(*things, t)
    names = watched(s, *(t[j] for j in joints or [j for j in t.skeleton.rest if j.startswith("t")]))
    (play or (lambda s: (s.play(P.Act(t, THROW)), s.wait(2.5))))(s)
    return np.array([[place(f, k) for k in names] for f in values(s, tmp, ir)])


def test_it_lies_there_in_a_film_as_in_its_steps(tmp_path, pld_ir):  # noqa: F811
    r = rail()
    a = follow(towel(rail=r), tmp_path, pld_ir, r)
    assert np.allclose(a[0], [(-3, 1 - .4 * i) for i in range(7)], atol=1e-6)
    assert np.abs(a[-1][:, 0]).max() < .05 and np.allclose(a[-1][[0, 6], 1], -.62, atol=.08) and a[-1][3, 1] > .45


def scene(kind="vector", at=None):
    """A towel is thrown, lies, goes along with its rail, and is pulled off by another figure's hand; beside it a scarf is thrown over a nose, and taken down again by the hand of its own figure."""
    s = P.Scene(fps=FPS)
    r = rail()
    cloth = None
    if kind == "painted":
        stripes = np.zeros((96, 24, 4), np.uint8) + np.array((190, 70, 50, 255), np.uint8)
        stripes[::8] = 240
        cloth = P.ImageMobject(stripes, height=2.4).move_to((-3, -.2, 0))
    t = towel(cloth, rail=r, ground=-3.0)
    h = P.Rig(joints={"shoulder": (3, -1), "elbow": (2.4, -1.8), "hand": (1.6, -1.2)}, chains={"arm": "shoulder elbow hand"}).add(P.Limb(width=.3), on="arm")
    w = lady(kind).shift((5, -2, 0))
    s.add(r, t, h, w)
    r.set_order(in_front_of=t["towel behind"])
    end = t["t6"]
    s.play(P.Act(t, THROW), P.Act(h, {.9: {"hand": {"at": end, "holds": end}}, 1.5: {"hand": {"at": (1.9, -1.6)}}, 1.8: {"hand": {"at": (1.9, -1.6), "holds": None}}}),
           P.Act(w, {.6: {"scarf": {"over": "nose"}, "head": 20 * D}, 1.2: {"left hand": {"at": "s5", "holds": "s5"}, "head": 0}, 1.6: {"left hand": {"at": (6.2, 0)}}, 1.8: {"left hand": {"holds": None}, "scarf": {"over": None}}}),
           P.Succession(P.Wait(.6), r.animate(run_time=.4).shift((.3, .1, 0))))
    s.wait(.7)
    return s


def lady(kind="vector", **how):
    r = woman("drawn" if kind == "vector" else kind, lands=False)
    r.mark({"nose": (.02, 3.75)}, on="head")
    r.add(P.Ellipse(width=.8, height=.3, fill_color="#c79a3a", fill_opacity=1, stroke_width=0).move_to((.1, 2.95, 0)), on="chest", name="ring")
    return r.drapes("scarf", {"nose": ("nose", .2)}, **{"rub": 1.5, "before": "ring"} | how)


@needs_scene
@pytest.mark.parametrize("kind", ("vector", "painted"))
def test_a_frame_is_the_same_however_it_is_come_to(kind, tmp_path, pld_ir):  # noqa: F811
    whole = described(pld_ir, tmp_path, scene(kind))
    n = len(whole)
    assert "refused" not in whole and len(set(whole)) > .8 * n
    for k in (0, 9, 20, 30, 41, n - 1):
        assert described(pld_ir, tmp_path, scene(kind), at=k) == [whole[k]], k
    s = scene(kind)
    assert s.to_wire() == s.to_wire() == scene(kind).to_wire()


@needs_scene
def test_what_lies_there_is_still(tmp_path, pld_ir):  # noqa: F811
    r = rail()
    s = P.Scene(fps=FPS)
    t = towel(rail=r)
    s.add(r, t)
    s.play(P.Act(t, THROW))
    s.wait(5)
    assert len(set(described(pld_ir, tmp_path, s)[-12:])) == 1


def test_a_pose_has_it_there_from_the_start(tmp_path, pld_ir):  # noqa: F811
    r = rail()
    t = towel(rail=r).set_pose({"towel": {"over": "rail"}})
    a = follow(t, tmp_path, pld_ir, r, play=lambda s: s.wait(1))
    assert np.abs(a[-1] - a[0]).max() < .1 and a[0][3, 1] > .45 and np.abs(a[0][:, 0]).max() < .02


def test_the_script_has_it_where_the_film_has_it(tmp_path, pld_ir):  # noqa: F811
    r, said = rail(), []
    t = towel(rail=r)
    a = follow(t, tmp_path, pld_ir, r, play=lambda s: (s.play(P.Act(t, THROW)), s.wait(3), said.extend(t[f"t{i}"].get_center()[:2] for i in range(7)), s.wait(.2)))
    assert np.abs(a[84] - np.array(said)).max() < .01


def test_a_copy_and_one_in_a_group_that_is_moved_and_turned_over(tmp_path, pld_ir):  # noqa: F811
    """What is done to all of it is done to what it hangs over too: each hangs as the first does, there."""
    def all_of(change):
        r = rail()
        t = towel(rail=r)
        both = change(P.VGroup(r, t))
        s = P.Scene(fps=FPS)
        s.add(both)
        names = watched(s, *(both[1][f"t{i}"] for i in range(7)))
        s.play(P.Act(both[1], THROW))
        s.wait(3)
        return np.array([place(f, k) for f in [values(s, tmp_path, pld_ir)[-1]] for k in names])
    plain = all_of(lambda g: g)
    assert np.abs(all_of(lambda g: g.copy()) - plain).max() < 1e-9
    assert np.abs(all_of(lambda g: g.shift((2, 1, 0))) - plain - (2, 1)).max() < 1e-6
    assert np.abs(all_of(lambda g: g.scale(.5, about_point=(0, 0, 0))) - .5 * plain).max() < .03  # a line is as wide as it was
    over = all_of(lambda g: g.stretch(-1, 0, about_point=(0, 0, 0)))
    assert np.abs(over - plain * (-1, 1)).max() < .02


def test_the_neck_goes_on_holding_it_and_the_nose_carries_it(tmp_path, pld_ir):  # noqa: F811
    w = lady()
    a = follow(w, tmp_path, pld_ir, joints=[f"s{i}" for i in range(7)] + ["nose"],
               play=lambda s: s.play(P.Act(w, {.6: {"scarf": {"over": "nose"}}, 1.6: {}, 2.2: {"body": -12 * D}, 3.4: {}})))
    neck, nose = a[:, 0], a[:, -1]
    top = a[:, :-1, 1].max(axis=1)
    lies = slice(30, None)
    assert (top[lies] < nose[lies, 1] + .1).all() and (top[lies] > nose[lies, 1] - .3).all()
    assert a[-1, 6, 1] < nose[-1, 1] - .4 and np.abs(nose[80] - nose[36]).max() > .2
    assert np.abs(np.diff(a[-6:], axis=0)).max() < .01 and np.hypot(*(a[:, 1] - neck).T).max() < .5


def test_what_hangs_from_the_nose_comes_before_the_ring_and_goes_behind_it_again(tmp_path, pld_ir):  # noqa: F811
    w, s = lady(), P.Scene(fps=FPS)
    s.add(w)
    s.play(P.Act(w, {.6: {"scarf": {"over": "nose"}}, 1.4: {"scarf": {"over": None}}}))
    s.wait(2)
    package = build(s.to_wire(), tmp_path, pld_ir)
    keep = {}
    for i, line in enumerate(lines(package, pld_ir)):
        if i in (0, 24):
            keep[i] = line
        keep[-1] = line
    first, lying, last = ({k: v for k, n in json.loads(keep[i])["nodes"].items() if (v := n["properties"].get("order"))} for i in (0, 24, -1))
    assert first == last and lying != first, (first, lying)


def test_a_hand_that_holds_an_end_has_it(tmp_path, pld_ir):  # noqa: F811
    r = rail()
    t = towel(rail=r).set_pose({"towel": {"over": "rail"}})
    h = P.Rig(joints={"shoulder": (3, -1), "elbow": (2.4, -1.8), "hand": (1.6, -1.2)}, chains={"arm": "shoulder elbow hand"}).add(P.Limb(width=.3), on="arm")
    s, end = P.Scene(fps=FPS), t["t6"]
    s.add(r, t, h)
    names = watched(s, end, h["hand"], t["t0"])
    s.play(P.Act(h, {.4: {"hand": {"at": end, "holds": end}}, 1.2: {"hand": {"at": (1.8, -1.9)}}, 1.6: {"hand": {"at": (2.2, -1.2), "holds": None}}}))
    s.wait(.7)
    a = np.array([[place(f, k) for k in names] for f in values(s, tmp_path, pld_ir)])
    far = np.linalg.norm(a[9:38, 0] - a[9:38, 1], axis=1)  # it stops short of the end, which comes into it from there and isn't there at once
    assert .4 < far[1] < .7 and np.all(np.diff(far[1:9]) <= 1e-9) and far[11:].max() < 1e-6
    assert a[36, 2, 0] > 1 and a[-1, 0, 1] < -3  # it came off after the hand, and fell


@pytest.mark.parametrize("joint", ("s4", "s6"))
def test_the_strip_goes_through_the_hand_that_holds_it(joint, tmp_path, pld_ir):  # noqa: F811
    w, s = lady(), P.Scene(fps=FPS)
    s.add(w)
    names = watched(s, w[joint], w["left hand"], w["s6"])
    s.play(P.Act(w, {.5: {"scarf": {"over": "nose"}}}),
           P.Act(w, {1.2: {"left hand": {"at": joint, "holds": joint}}, 1.6: {"left hand": {"at": (1.3, 1.6)}}, 2.0: {"left hand": {"at": (1.3, 1.4)}}, 2.2: {"left hand": {"holds": None}}}))
    s.wait(1.5)
    a = np.array([[place(f, k) for k in names] for f in values(s, tmp_path, pld_ir)])
    assert np.abs(a[30:50, 0] - a[30:50, 1]).max() < 6e-3 and np.abs(a[36:50, 0] - a[36:50, 1]).max() < 1e-6
    assert a[-1, 2, 1] < 1.1  # off her nose, it hangs from her neck again


@pytest.mark.parametrize("order", ("made before", "said last first", "in the next act", "set"))
def test_a_hand_lets_go_by_a_pose_that_is_older_than_its_hold(order, tmp_path, pld_ir):  # noqa: F811
    """`{"holds": None}` lets go of an end of cloth whether or not any hand had taken one when the pose was made."""
    r = rail()
    t, h = towel(rail=r), P.Rig(joints={"shoulder": (3, -1), "elbow": (2.4, -1.8), "hand": (1.6, -1.2)}, chains={"arm": "shoulder elbow hand"})
    free = h.pose({"hand": {"at": (2.2, -1.2), "holds": None}})
    s = P.Scene(fps=FPS)
    s.add(r, t, h)
    t.set_pose({"towel": {"over": "rail"}})
    takes = {.4: {"hand": {"at": t["t6"], "holds": t["t6"]}}, .9: {"hand": {"at": (2.2, -1.2)}}}
    if order == "said last first":
        takes = {1.3: {"hand": {"holds": None}}} | dict(reversed(takes.items()))
    s.play(P.Act(h, takes | ({1.3: free} if order == "made before" else {})))
    if order == "in the next act":
        s.play(P.Act(h, {.3: free}))
    elif order == "set":
        s.play(h.animate.set_pose(free))
    names = watched(s, t["t6"], h["hand"])
    s.wait(2)
    end, hand = np.array([[place(f, k) for k in names] for f in values(s, tmp_path, pld_ir)])[-1]
    assert np.linalg.norm(end - hand) > .5 and end[1] < hand[1]


@pytest.mark.parametrize("do", (lambda t: t.move_to((1, 1, 0)), lambda t: t.scale(.9), lambda t: t.rotate(.1)))
def test_a_strand_may_be_placed_before_its_rail_is_on_the_scene(do, tmp_path, pld_ir):  # noqa: F811
    last = []
    for first in (False, True):
        r = rail()
        t, s = towel(rail=r), P.Scene(fps=FPS)
        if first:
            s.add(r)
        do(t)
        s.add(r, t)
        names = watched(s, t["t6"])
        s.play(P.Act(t, THROW))
        s.wait(1)
        last.append([place(values(s, tmp_path, pld_ir)[-1], k) for k in names])
    assert np.allclose(*last, atol=1e-9)
    r = rail()
    t, s = towel(rail=r), P.Scene()
    s.add(do(t))
    with pytest.raises(ValueError, match="nobody has put it on the scene"):
        s.to_wire()


def test_what_poses_say_of_it():
    t = towel(rail=rail())
    p = t.pose({"towel": {"over": "rail"}})
    assert dict(p) == {("towel", ("over", "rail")): 1.0} and dict(t.pose({"towel": {"over": None}})) == {("towel", ("over", "rail")): 0.0}
    assert dict(p.only("towel")) == dict(p)
    with pytest.raises(KeyError, match="can't hang over 'rial'.*rail"):
        t.pose({"towel": {"over": "rial"}})
    w = lady()
    with pytest.raises(ValueError, match="takes? hold of a joint of what hangs over things"):
        w.pose({"left hand": {"holds": "head"}})


def test_it_says_what_cant_be():
    r = rail()
    with pytest.raises(ValueError, match="said once"):
        towel(rail=r).drapes("towel", {"rail": r})
    with pytest.raises(TypeError, match="what 'towel' can hang over"):
        towel(over=[r])
    with pytest.raises(TypeError, match="'rail' is a pair of places"):
        towel(over={"rail": 3})
    with pytest.raises(ValueError, match="too few to fold"):
        towel(rail=r, n=2)
    with pytest.raises(ValueError, match="rub is 0 or more and at between"):
        towel(rail=r, at=1.5)
    bare = P.Rig(joints={f"t{i}": (0, -i) for i in range(6)}, chains={"towel": " ".join(f"t{i}" for i in range(6))})
    with pytest.raises(ValueError, match="nothing is drawn on 'towel' yet"):
        bare.drapes("towel", {"rail": r})
