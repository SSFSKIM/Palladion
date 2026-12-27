"""Light, gradients and pictures on a figure: its bodies, the nets under what bends, and that these go where the drawings go."""

from __future__ import annotations

import json
import math
import subprocess
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import light
from palladion.core import nodes as N
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.rig import Drawings, Limb, Rig, sheet
from palladion.rig.reads import now
from palladion.rig.sheet import lying

from .test_figure import girl
from .test_head import PLACES, face


def paints(h) -> list:
    return [c for m in h.get_family() if m.node is not None for c in m.node.children if isinstance(c, N.FormPaint)]


def nets_of(h) -> list:
    return [m.node.rest for m in h.get_family() if m.node is not None and getattr(m.node, "rest", None) is not None]


def as_written(look, *things, scene=None):
    """What `look` sees of a scene as its package is written, which is taken back after."""
    s, out, settle = scene or P.Scene(), [], light.settle  # the last
    s.add(*things)
    with pytest.MonkeyPatch.context() as at:
        at.setattr(light, "settle", lambda *a: (settle(*a), out.append(look())))
        s.to_wire()
    if scene is None:
        s.remove(*things)
    return out[0]


def under(path) -> tuple[np.ndarray, np.ndarray]:
    """Where the path's outline is now by the figure's own account, and by the way its net is bent."""
    on = lying(path)
    on.by._settle()
    sheet = on.by._sheet(on.sheet)
    there = on.by._posed(path._bent.how, _pts(path, on), path)
    points = _pts(path, on)
    return there, points + sheet.way.weights(points) @ now([v for pair in sheet.values for v in pair], "a net").reshape(-1, 2)


def _pts(path, on) -> np.ndarray:
    return path._pts[:, :2] @ on.M.T + on.t


def test_each_limb_is_a_body_and_what_lies_on_it_shares_its_net() -> None:
    g = girl()
    cuff = Limb(width=.27, color=P.GREEN)
    g.add(cuff, on="left arm")
    g.set_light(P.Lamp((2, 2)))
    assert as_written(lambda: len(paints(g)), g) == 8  # her face is a ring
    bent = [m for m in g.get_family() if getattr(m, "_bent", None) is not None]
    assert {on.body for on in map(lying, bent)} == {(id(g), c) for c in ("left arm", "right arm", "left leg", "right leg", "body")}
    sleeve, other = next(m for m in g["left arm"] if m is not cuff), g["right arm"][0]

    def shares() -> None:
        assert sleeve.node.rest is cuff.node.rest is not None and sleeve.node.rest is not other.node.rest
        for m in g.get_family():
            if m.node is not None and any(isinstance(c, N.FormPaint) for c in m.node.children):
                assert (m.node.rest is None) == (getattr(m, "_bent", None) is None) == (m.node.fill_paint.unit == "user")

    as_written(shares, g)
    assert not paints(g) and not nets_of(g)  # what is written is not the script's
    assert as_written(lambda: paints(g) + nets_of(g), g.set_light(None)) == []


def test_what_was_lit_before_it_joined_a_figure_keeps_its_light() -> None:
    lamp, D = P.Lamp((2, 2)), P.DEGREES
    marks = lambda q: {"l": q.get_left(), "r": q.get_right(), "t": q.get_top()}  # noqa: E731

    def drawings(before: bool, marked: bool, **how) -> int:
        two = {k: P.VGroup(P.Square(w, fill_opacity=1), P.Dot((.2, 0, 0))) for k, w in (("a", 1), ("b", 1.2))}
        for q in two.values() if before else ():
            q.set_light(lamp)
        d = P.Drawings(two, **how | ({"marks": {k: marks(q) for k, q in two.items()}} if marked else {}))
        if not before:
            d.set_light(lamp)
        s = P.Scene(fps=10)
        s.add(d)
        s.play(d.animate.set(**{"turn" if how else "b": .5}))
        many = as_written(lambda: len(paints(d)), scene=s)
        assert s.to_wire(at=.5)
        return many

    for how in ({}, {"along": "turn"}):
        for marked in (False, True):
            assert drawings(True, marked, **how) == drawings(False, marked, **how) >= 2
    arm = Rig(joints={"a": (0, 1), "b": (0, 0), "c": (0, -1)}, chains={"arm": "a b c"})
    ball, plate, cuff = P.Circle(1, fill_opacity=1).stretch(.3, 0), P.Rectangle(width=.4, height=2, fill_opacity=1), P.Circle(.2, fill_opacity=1)
    for m in (ball, plate, cuff):
        m.set_light(lamp)
    ball.scale(.8).shift(.1 * P.UP)  # its curves are cut to bend, and its light goes by where it was lit
    arm.add(ball, plate, on="arm").add(cuff.shift(P.DOWN), on="c")
    s = P.Scene(fps=10)
    s.add(arm)
    s.play(P.Act(arm, {.5: {"b": 40 * D}}))
    middles = lambda: [_middle(m.node) for m in (ball, plate, cuff)]  # noqa: E731
    assert np.allclose(as_written(middles, scene=s), [(0, .1), (0, 0), (0, 0)], atol=1e-6)  # the cuff's from its joint
    head = P.Face(**PLACES, round=((0, 0), 2, 2.6)).add(P.Circle(1, color=P.RED, fill_opacity=1).set_light(lamp))
    assert as_written(lambda: len(paints(head)), head) == 1


def test_a_head_is_lit_as_skin_and_what_it_wears_as_hair() -> None:
    dot = lambda x, c: P.Circle(.4, color=c, fill_opacity=1).shift(x * P.RIGHT)  # noqa: E731
    skull, back, hair, hat = P.Circle(1, color="#c98a5a", fill_opacity=1), dot(-1, P.RED), dot(0, P.GREEN), dot(.3, P.BLUE)
    head = P.Face(skull, **PLACES, round=((0, 0), 2, 2.6)).add(back, behind=True).add(hair, over=1.3, loose=P.Spring(2, .3)).add(hat, over=1.1)
    worn, lamp = [m for h in (back, hair, hat) for m in h.get_family()], P.Lamp((2, 2))
    stuffs = lambda: ({m.node.lit.stuff for m in head.get_family() if m.node is not None and "lit" in vars(m.node) and not any(m is w for w in worn)}, {m.node.lit.stuff for m in worn})  # noqa: E731
    S = light.STUFFS
    head.set_light(lamp)
    assert stuffs() == ({S["skin"]}, {S["hair"]})
    head.set_light(lamp, stuff={P.BLUE: "cloth"})
    assert stuffs() == ({S["skin"]}, {S["hair"], S["cloth"]}) and hat.node.lit.stuff == S["cloth"]
    head.set_light(lamp, stuff="fur")
    assert stuffs() == ({S["fur"]}, {S["fur"]})
    Rig(joints={"neck": (0, -1), "head": (0, 0)}, chains={"body": "neck head"}).add(head, on="head").set_light(lamp)
    assert stuffs() == ({S["skin"]}, {S["hair"]})


def _middle(node) -> tuple:
    """Where on the shape, as it was drawn, the middle of its form is."""
    (piece,) = next(c for c in node.children if isinstance(c, N.Form)).pieces
    (a, b, c, d, e, f), (w, h) = piece.place, piece.size
    x, y = (a * w + c * h) / 2 + e, (b * w + d * h) / 2 + f
    bent = node.__dict__.get("bent")
    return (x + node.base("translation")[0], y + node.base("translation")[1]) if bent is None else tuple(bent.M @ (x, y) + bent.t)


def test_a_net_goes_where_its_drawing_goes() -> None:
    g = girl()
    g.mark({"hem left": (.4, 1.5), "hem right": (-.4, 1.5), "waist": (0, 2.4)}, on="hips")
    g.add(P.Square(.8, color=P.RED, fill_opacity=1).move_to((0, 2, 0)), on=("hem left", "hem right", "waist"))
    g.set_pose({"left elbow": .9, "body": .3, "hem left": (.2, .1)})
    head = face()
    head.set("happy", turn=.2, nod=.1)
    blend = Drawings({"a": P.Circle(1, color=P.RED, fill_opacity=1), "b": P.Circle(1, color=P.RED, fill_opacity=1).stretch(1.6, 0).shift(P.UP)}).set(b=.7)
    square = lambda *at: P.Square(1, color=P.BLUE, fill_opacity=1).shift(at[0])  # noqa: E731
    marked = Drawings({"a": square(P.ORIGIN), "b": square(P.RIGHT)}, marks={"a": {"l": (-.5, 0), "r": (.5, 0), "t": (0, .5)}, "b": {"l": (.5, 0), "r": (1.8, .2), "t": (1, .7)}}).set(b=.4)
    marked["t"].shift((.1, .1, 0))
    seen = set()
    for thing, off in ((g, 1e-9), (head, 1e-9), (marked, 1e-9), (blend, .03)):
        for m in thing.get_family():
            if getattr(m, "_bent", None) is None or lying(m).body[1] == "face" and m._bent.how[0] != "art":  # a feature moves on the face
                continue
            a, b = under(m)
            assert np.abs(a - b).max() < off, m
            seen.add(type(m._bent.by()).__name__)
    assert seen == {"Rig", "Face", "Drawings"}


def test_a_feature_has_the_form_of_all_the_head_that_it_moves_on() -> None:
    head = face().set_light(P.Lamp((2, 2)))
    scene = P.Scene()
    scene.add(head)
    scene.play(head.animate.set("laughing"))  # its mouth goes far past the place it had as it was lit

    def sizes() -> list:
        drawn = {id(h.node) for them in head._pieces.values() for h, *_ in them}
        forms = {id(m.node) in drawn: m.node.fill_paint.node.form for m in head.get_family() if m.node is not None and isinstance(getattr(m.node.__dict__.get("fill_paint"), "node", None), N.FormPaint)}
        return forms[True].pieces[0].size, forms[False].pieces[0].size

    features, own = as_written(sizes, scene=scene)
    assert min(features) > .9 * min(own)


def test_less_light_reaches_the_inside_of_a_mouth() -> None:
    head = face()
    head["teeth"].set_light(share=.9)
    head.set_light(P.Lamp((2, 2)), share=.5)
    with pytest.raises(NotImplementedError, match="is a place, and nothing is drawn by it"):
        head["mouth"].set_light(share=.2)
    scene = P.Scene()
    scene.add(head)

    def gains() -> list:
        return [next(c for c in head[name].node.fill_paint.node.children if isinstance(c, N.FormLight)).gain for name in ("left eye white", "mouth inside", "tongue", "teeth")]

    white, *mouth = as_written(gains, scene=scene)
    assert np.allclose(np.array(mouth) / white, (.4, .5, .9))


def test_a_mark_moved_after_the_light_moves_the_net() -> None:
    square = lambda at: P.Square(1, color=P.BLUE, fill_opacity=1).shift(at)  # noqa: E731
    d = Drawings({"a": square(P.ORIGIN), "b": square(P.RIGHT)}, marks={"a": {"l": (-.5, 0), "r": (.5, 0)}, "b": {"l": (.5, 0), "r": (1.8, .2)}})
    d.set_light(P.Lamp((2, 2)))
    s = P.Scene()
    shapes = lambda: [n.terms[1][0].shape for n in nets_of(d)]  # noqa: E731
    before = as_written(shapes, d, scene=s)
    d["l"].shift((0, .3, 0))
    assert as_written(shapes, scene=s) == [(n, k + 1) for n, k in before] != []


def test_gradients_and_pictures_lie_on_what_bends_as_it_was_drawn() -> None:
    g = girl()
    g.add(*(cuffs := [P.Square(.3, fill_opacity=1, stroke_width=4).stretch(2, 0).move_to(g["left elbow"]) for _ in range(4)]), on="left arm")
    whole, across, picture, plain = cuffs
    whole.set_fill(P.LinearGradient(P.RED, P.BLUE)).set_stroke(P.LinearGradient(P.RED, P.BLUE, start=(0, 0), end=(1, 0)))
    across.set_fill(P.LinearGradient(P.RED, P.BLUE, across=g["left elbow"].rig))
    picture.set_fill(P.ImagePaint(np.zeros((4, 8, 4), np.uint8)))
    x, y = map(float, g["left elbow"].get_center()[:2])
    g.set_pose({"left elbow": 1.2})
    s = P.Scene()

    def look() -> list:
        assert whole.node.rest is across.node.rest is picture.node.rest is not None is plain.node.rest
        assert whole.node.stroke_paint.unit == across.node.fill_paint.unit == "rest"
        return [m.node.fill_paint.place for m in (whole, picture)]

    box, middle = as_written(look, g, scene=s)  # as it was drawn, however the arm is bent
    assert np.allclose(box, (.6, 0, 0, .3, x - .3, y - .15)) and np.allclose(middle, (.6, 0, 0, .6, x, y))
    assert whole.node.fill_paint.unit == "box" and nets_of(g) == []

    def lit() -> list:
        assert all(m.node.fill_paint.unit == "rest" and m.node.rest is plain.node.rest is not None for m in cuffs)
        assert plain.node.fill_paint.node.base_paint is None and across.node.fill_paint.node.base_paint.unit == "rest"
        return [m.node.fill_paint.node.base_paint.place for m in (whole, picture)]

    g.set_light(P.Lamp((2, 2)))  # it shines on them where they lay
    assert np.allclose(as_written(lit, scene=s), (box, middle))


def _holding(**how) -> Rig:
    """One in a coat, his head before it, and an arm with its hand before both."""
    r = Rig(joints={"hips": (0, 0), "chest": (0, 1), "neck": (0, 1.5), "head": (0, 2), "shoulder": (.4, 1.3), "elbow": (.5, .6), "hand": (.55, 0)},
            chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand"})
    r.add(Limb(width=(.9, .8, .5), color=P.RED, key="coat"), on="body").add(P.Dot(radius=.02, key="button"), on="hips").add(P.Circle(.5, key="head", fill_opacity=1).move_to((0, 2, 0)), on="head")
    r.add(Limb(width=(.26, .2), color=P.BLUE, key="sleeve"), on="arm").add(P.Dot(radius=.13, key="palm").move_to(r["hand"]), on="hand")
    return r.set_light(P.Lamp((3, 3)), P.Lamp(direction=(-1, .5, .3)), **how)


def _shaded(*figures) -> list[dict]:
    """Of the first and its copies what is shaded by what, by the first's keys."""
    keys = [m.node and m.node.key for m in figures[0].get_family()]

    def look() -> list[dict]:
        every = [{id(m.node): (key, m.node) for key, m in zip(keys, h.get_family(), strict=True) if key} for h in figures]
        lit = [[(key, n.fill_paint.node) for key, n in of.values() if isinstance(getattr(getattr(n, "fill_paint", None), "node", None), N.FormPaint)] for of in every]
        return [{key: {of[id(c.node)][0] for c in paint.casters} for key, paint in them} for of, them in zip(every, lit)]

    return as_written(look, *figures)


def test_each_part_of_a_figure_takes_the_lamp_from_those_behind_it() -> None:
    all_ = {"coat": {"head", "sleeve", "palm"}, "button": {"head", "sleeve", "palm"}, "head": {"sleeve", "palm"}, "sleeve": {"palm"}, "palm": set()}
    r = _holding()
    assert _shaded(r, r.copy().shift(P.RIGHT)) == [all_, all_]
    assert _shaded(_holding(shadow=0)) == [dict.fromkeys(all_, set())]
    said = _holding(casts=[])
    assert _shaded(said) == [dict.fromkeys(all_, set())]
    said.set_light(P.Lamp((3, 3)), casts=[said["arm"], *said["body"]])
    assert _shaded(said) == [{k: {"sleeve"} - {k} for k in ("coat", "button", "head", "sleeve")} | {"palm": set()}]
    with pytest.raises(ValueError, match="has no shapes"):
        said.set_light(P.Lamp((3, 3)), casts=said["hand"])  # a place


def _reaching(kind: str) -> tuple:
    """Two arms drawn apart, and the pose in which one comes to lie on the other: bent along their chains, or by marks."""
    if kind == "marks":
        marks = {"left": lambda x: (x - .7, 0), "right": lambda x: (x + .7, 0), "top": lambda x: (x, .3)}
        bars = [P.Drawings({"one": P.Rectangle(width=1.4, height=.3, fill_opacity=1, key=k).shift((x, 0, 0))}, marks={"one": {n: at(x) for n, at in marks.items()}})
                for k, x in (("left arm", -4), ("right arm", 4))]
        return P.VGroup(*bars), lambda much: [b[n].shift((-k * 4 * much, 0, 0)) for b, k in zip(bars, (-1, 1)) for n in marks]
    r = Rig(joints={"hips": (0, 0), "chest": (0, 1.2), "neck": (0, 1.5), "head": (0, 1.9), "shoulder": (.45, 1.2), "elbow": (1.1, 1.2), "hand": (1.8, 1.2)},
            chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand"}, sides=("arm",))
    for side in ("left", "right"):
        r.add(Limb(width=.18, key=f"{side} arm"), on=f"{side} arm")
    return r, lambda much: r.set_pose({"left shoulder": -3.0 * much, "right shoulder": 2.6 * much})


@pytest.mark.parametrize("kind", ["chains", "marks"])
def test_limbs_that_were_drawn_apart_shade_one_another_when_they_meet(kind) -> None:
    lamp = P.Lamp((3, 3))
    for order in ("light, pose", "pose, light", "light, act"):
        r, pose = _reaching(kind)
        s = P.Scene(fps=10)
        s.add(r)
        for step in order.split(", "):
            if step == "light":
                r.set_light(lamp)
            elif step == "pose":
                pose(1)
            elif kind == "chains":
                s.play(P.Act(r, {.5: {"left shoulder": -3.0, "right shoulder": 2.6}}))
            else:
                s.play(*(b.animate.shift(k * 4 * P.RIGHT) for b, k in zip(r, (1, -1))))
        parts = {m.node.key: m.node for m in r.get_family() if m.node is not None and m.node.key}

        def look() -> dict:
            return {k: {c.node.key for c in n.fill_paint.node.casters} for k, n in parts.items() if k.endswith("arm")}

        got = as_written(look, scene=s)
        assert sorted(map(len, got.values())) == [0, 1], (order, got)


def test_a_figure_shades_itself_alike_whenever_it_was_lit_and_scaled() -> None:
    lamp = P.Lamp((3, 3))

    def shaded(*steps) -> tuple:
        """What throws a shadow on the coat, how far that reaches and how thick the sleeve's capsules are, in the coat's own lengths."""
        r = Rig(joints={"hips": (0, 0), "chest": (0, 1), "neck": (0, 1.5), "head": (0, 2), "shoulder": (.4, 1.3), "elbow": (.5, .6), "hand": (.55, 0)},
                chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand"})
        coat, sleeve = Limb(width=(.9, .8, .5), color=P.RED, key="coat"), Limb(width=(.26, .2), color=P.BLUE, key="sleeve")
        r.add(coat, on="body").add(sleeve, on="arm")
        does = {"scale": lambda: r.scale(4), "less": lambda: r.scale(.25), "sleeve": lambda: sleeve.set_light(lamp), "all": lambda: r.set_light(lamp, casts=[sleeve]),
                "coat": lambda: coat.set_light(lamp, casts=[sleeve])}
        for step in steps:
            does[step]()

        def look() -> tuple:
            paint = coat.node.fill_paint.node
            return [c.node.key for c in paint.casters], *paint.shadow, *now([v for c in paint.casters for v in c.form.components], "a mark")

        names, *numbers = as_written(look, r)
        assert names == ["sleeve"]
        return numbers

    plain = shaded("sleeve", "coat")
    for steps in (("sleeve", "scale", "coat"), ("scale", "sleeve", "coat"), ("sleeve", "coat", "scale"), ("sleeve", "less", "coat"), ("scale", "sleeve", "less", "coat"),
                  ("all",), ("all", "scale"), ("scale", "all"), ("sleeve", "scale", "all"), ("all", "scale", "sleeve", "coat")):
        assert np.allclose(shaded(*steps), plain, rtol=2e-2, atol=1e-3), steps


def test_what_throws_a_shadow_lies_on_the_form_of_what_is_seen() -> None:
    r = _holding()
    coat = next(m for m in r.get_family() if m.node is not None and m.node.key == "coat")

    def heights() -> list[float]:
        """How high the coat's form is in its middle, and its ground."""
        out = []
        for form in (coat.node.fill_paint.node.form, coat.node.fill_paint.node.ground):
            (q,), (rows, columns) = form.pieces, form.pieces[0].heights.shape
            (a, _, _, d, x, y), (w, h) = q.place, q.size
            out.append(q.low + (q.high - q.low) * q.heights[int((1 - (.8 - y) / (d * h)) * rows), int(-x / (a * w) * columns)] / 65535)
        return out

    form, ground = as_written(heights, r)
    assert ground == pytest.approx(form, rel=.03) and ground > .3


def test_what_throws_a_shadow_bends_with_the_limb_and_lies_on_what_it_is_moved_before() -> None:
    r = _holding()
    sleeve = next(m for m in r.get_family() if m.node is not None and m.node.key == "sleeve")
    on = lying(sleeve)

    def marks() -> np.ndarray:
        casters = {c.node.key: c for m in r.get_family() if m.node is not None and m.node.key == "coat" for c in m.node.fill_paint.node.casters}
        assert all(c.lies for c in casters.values())
        return now([v for v in casters["sleeve"].form.components], "a mark").reshape(-1, 4)

    s = P.Scene(fps=10)
    s.add(r)
    was = as_written(marks, scene=s)
    points = was[:, :2] @ on.M.T + on.t
    assert 2 < len(was) < 13 and (was[:, 2] >= .2 * was[:, 3]).all() and (was[:, 3] < .16).all() and np.ptp(points[:, 1]) > .8
    r.set_pose({"shoulder": 1.1, "elbow": 1.4})
    there = on.by._posed(sleeve._bent.how, points, sleeve)
    got = as_written(marks, scene=s)
    assert np.allclose(got[:, :2] @ on.M.T + on.t, there, atol=2e-3) and np.abs(there - points).max() > .5
    assert np.allclose(got[:, 2:], was[:, 2:])


def evaluated(scene, k: int, pld_ir, tmp, **at) -> dict:  # noqa: F811
    """Frame `k` of a scene, or of its wire of one frame, as the engine evaluates it."""
    (tmp / "k.wire").write_bytes(scene.to_wire(**at))
    subprocess.run([pld_ir, "build", str(tmp / "k.wire"), "-o", str(tmp / "k.pldn")], check=True, capture_output=True)
    out = subprocess.run([pld_ir, "evaluate", str(tmp / "k.pldn"), "--frames", f"{k}:{k + 1}"], check=True, capture_output=True, text=True).stdout
    return json.loads(out)["nodes"]


def test_one_frame_of_a_lit_figure_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    lamp = P.Lamp((2, 3), front=1)
    g.set_light(lamp)
    twin = g.copy().shift(2 * P.RIGHT)
    mine, its = as_written(lambda: [{*map(id, nets_of(h))} for h in (g, twin)], g, twin)
    assert len(mine) == len(its) > 4 and not mine & its
    s = P.Scene(fps=10)
    s.add(g, twin, lamp)
    s.play(g.animate.set_pose({"left elbow": 1.2}), twin.animate.set_pose({"right knee": -.6}), lamp.animate.shift(3 * P.LEFT))

    for k in (0, 7):
        whole, one = evaluated(s, k, pld_ir, tmp_path), evaluated(s, k, pld_ir, tmp_path, at=Fraction(k, 10))
        assert len(one) > 30 and all(n["geometry"] == whole[i]["geometry"] and n["world"] == whole[i]["world"] for i, n in one.items())


def _figure():
    g = girl().set_light(P.Lamp((2, 3)), P.Lamp(direction=(-1, .5, .3)))
    return [g], lambda s: s.play(g.animate.set_pose({"left elbow": 1.2}))


def _shades():
    r = _holding()
    return [r], lambda s: s.play(r.animate.set_pose({"shoulder": 1.2, "elbow": 1.4}), r.light.shadow.animate.set_value(.4))


def _copy():
    a = P.VGroup(P.Circle(1, fill_opacity=1), P.Square(.5, fill_opacity=1)).set_light(P.Lamp((2, 3)))
    return [a], lambda s: (s.play(P.FadeIn(a.copy().shift(2 * P.RIGHT))), s.play(a.animate.scale(3)))


def _grows():
    v, a = P.ValueTracker(0), P.Circle(1, fill_opacity=1)
    a.scale(v.value).set_light(P.Lamp((2, 3)))
    return [a], lambda s: s.play(v.animate.set_value(2))


@pytest.mark.parametrize("made", [_figure, _shades, _copy, _grows])
def test_one_frame_of_what_is_lit_is_drawn_as_in_the_film(made, pld_ir, tmp_path) -> None:  # noqa: F811
    things, play = made()
    s = P.Scene(fps=10)
    s.add(*things)
    play(s)
    whole, one = (fb.ScenePackage.GetRootAs(container.read(w).ir, 0).Composition() for w in (s.to_wire(), s.to_wire(at=Fraction(9, 10))))
    stops = [sum(c.Nodes(k).KindType() == fb.NodeKind.GradientStop for k in range(c.NodesLength())) for c in (whole, one)]
    assert stops[0] == stops[1] > 0  # those of no opacity too, where a light ends
    keys = Path(pld_ir).parents[2] / "bin" / "pld-scene"
    if not keys.exists():
        pytest.skip("pld-scene is not built")
    for k in (4, 9):
        got = []
        for at in ({}, {"at": Fraction(k, 10)}):
            (tmp_path / "k.wire").write_bytes(s.to_wire(**at))
            subprocess.run([pld_ir, "build", str(tmp_path / "k.wire"), "-o", str(tmp_path / "k.pldn")], check=True, capture_output=True)
            got.append(subprocess.run([keys, "keys", str(tmp_path / "k.pldn"), "--frames", f"{k}:{k + 1}"], check=True, capture_output=True, text=True).stdout)
        assert got[0].split()[1] == got[1].split()[1] != "refused"  # the hash of what is drawn


@pytest.mark.parametrize("edit", [lambda m: m.rotate(.7), lambda m: m.flip(P.UP), lambda m: m.stretch(2, 0).rotate(.4).shift(.1 * P.UP),
                                  lambda m: m.apply_matrix([[1, .3], [0, 1]])])
def test_what_was_turned_after_it_was_lit_joins_a_figure(edit) -> None:
    dots = {k: {"l": (-w, 0), "r": (w, 0), "t": (0, w)} for k, w in (("a", .5), ("b", 1.2))}
    for how in ("bent by marks", "bent by a limb"):
        m = edit(P.Ellipse(.5, 1.4, fill_opacity=1).set_light(P.Lamp((2, 2))))
        by = P.Drawings({"a": m, "b": P.Circle(1.2, fill_opacity=1)}, marks=dots) if how == "bent by marks" else \
            Rig(joints={"a": (0, 1), "b": (0, 0), "c": (0, -1)}, chains={"arm": "a b c"}).add(m, on="arm")
        size, got = as_written(lambda: _corners(m.node), by)
        there = edit(P.Rectangle(width=size[0], height=size[1])).get_vertices()[[2, 3, 1], :2]
        assert np.allclose(got, np.array(there, float), atol=1e-6), how  # its form is turned with it


def _corners(node) -> tuple:
    """How large the picture is that a shape's form is, and where its lower left, lower right and upper left lie on the figure."""
    (piece,) = next(c for c in node.children if isinstance(c, N.Form)).pieces
    (a, b, c, d, e, f), (w, h) = piece.place, piece.size
    return (w, h), [node.bent.M @ (a * x + c * y + e, b * x + d * y + f) + node.bent.t for x, y in ((0, 0), (w, 0), (0, h))]


def test_the_features_of_a_lit_face_have_a_net_whatever_is_drawn_of_the_head(pld_ir, tmp_path) -> None:  # noqa: F811
    """No drawing of it, one that lies farther out, and one that doesn't show: the features' light goes by how the head is turned."""
    bare = lambda: P.Face(**PLACES, round=((0, 0), 2, 2.6))  # noqa: E731
    hidden = face()
    hidden[1].visible = False
    for f in (bare(), bare().add(P.Circle(1, color=P.RED, fill_opacity=1), over=1.05), hidden):
        s = P.Scene(fps=10)
        s.add(f.set_light(P.Lamp((2, 2))))
        s.play(f.animate.set("happy", turn=.3, nod=.1), run_time=.5)
        assert as_written(lambda: nets_of(f), scene=s) and s.to_wire() == s.to_wire()
        for k in (0, 3):
            whole, one = ({(str(n["geometry"]), str(n["world"])) for n in evaluated(s, k, pld_ir, tmp_path, **at).values()} for at in ({}, {"at": Fraction(k, 10)}))
            assert len(one) > 10 and one <= whole


def test_copies_of_a_figure_share_the_nets_it_was_drawn_on(monkeypatch) -> None:
    made, net = [], sheet.net
    monkeypatch.setattr(sheet, "net", lambda *a, **k: (made.append(1), net(*a, **k))[1])
    for written_first in (False, True):
        g = girl().set_light(P.Lamp((2, 3)))
        made.clear()
        if written_first:
            as_written(lambda: None, g)
        its = as_written(lambda: nets_of(g), g, *[g.copy().shift(k * P.RIGHT) for k in range(4)])
        assert len(made) == len({id(n) for n in its}) == 5  # two arms, two legs and the body


def test_a_limb_is_painted_with_a_smaller_brush_than_the_body() -> None:
    """One that is smaller by the root of how much smaller the limb is, and its picture is as large as a frame shows it."""
    def bodies(g) -> dict:
        nodes = [(m, m.node.__dict__.get("lit")) for m in g.set_light(P.Lamp((2, 3))).get_family() if m.node is not None]
        return {on.body[1]: lit.body for m, lit in nodes if lit and lit.body.drawn and (on := lying(m))}

    whole, small = bodies(girl()), bodies(girl().scale(.2))
    size, reach = ({k: f(b) for k, b in whole.items()} for f in (lambda b: max(b.grid.size), lambda b: b.image()[1]))
    for limb in ("left arm", "right leg"):
        assert size[limb] < size["body"] and reach[limb] / reach["body"] == pytest.approx((size[limb] / size["body"]) ** .5, rel=.25)
        assert max(whole[limb].image()[0].shape) <= 270 * size[limb] + 1
        assert max(small[limb].image()[0].shape) == pytest.approx(270 * .2 * size[limb], abs=1)


def test_what_grows_on_a_figure_is_lit_as_what_it_grows_to() -> None:
    v, lamp, D = P.ValueTracker(0), P.Lamp((2, 2)), P.DEGREES
    arm = Rig(joints={"a": (0, 1), "b": (0, 0), "c": (0, -1)}, chains={"arm": "a b c"}).add(P.Rectangle(width=.4, height=2, fill_opacity=1), on="arm")
    hat = P.Circle(.3, fill_opacity=1).shift(P.UP).scale(v.value)
    arm.add(hat, on="a").scale(2).set_light(lamp)
    body = hat.node.lit.body
    assert np.allclose(body.grid.size, .6 * 136 / 128) and body.scale == pytest.approx(2)
    s = P.Scene(fps=10)
    s.add(arm)
    s.play(v.animate.set_value(1), P.Act(arm, {1: {"b": 40 * D}}))
    assert as_written(lambda: len(paints(arm)), scene=s) == 2


def test_a_hand_of_several_drawings_lies_where_its_joint_was_drawn_and_only_the_one_that_is_seen_throws_a_shadow() -> None:
    r = Rig(joints={"hips": (0, 0), "chest": (0, 1), "shoulder": (.4, 1), "hand": (.4, .2)}, chains={"body": "hips chest", "arm": "chest shoulder hand"})
    r.add(Limb(width=(.9, .8), color=P.RED, key="coat"), on="body")
    hands = {n: P.Circle(size, key=n, fill_opacity=1).move_to((.4, .2, 0)) for n, size in (("open", .2), ("fist", .15))}
    r.add(P.Drawings({"open": P.VGroup(hands["open"], P.Dot((.4, .3, 0), radius=.03)), "fist": hands["fist"]}), on="hand", name="hand drawing")
    r.set_pose({"shoulder": 1.0})
    on = {n: lying(h) for n, h in hands.items()}
    assert all(o.by is r and np.allclose(o.points.mean(0), (.4, .2), atol=.02) for o in on.values())
    assert on["open"].turns[0][0] == on["fist"].turns[0][0] and on["open"].turns != on["fist"].turns
    assert _shaded(r.set_light(P.Lamp((3, 3)))) == [{"coat": {"open", "fist"}, "open": set(), "fist": set()}]


def test_a_head_turns_in_the_light_whichever_of_its_drawings_shows() -> None:
    from palladion.rig.form import rotation

    from .test_turnaround import view

    way = 1.3 * np.array([.6, .3, .742]) / np.linalg.norm([.6, .3, .742])  # as long as the light is strong
    h = P.Head(*(view(a) for a in (0, .8)))
    frame = lambda yaw, pitch: (lambda r: np.vstack([r, np.cross(*r)]))(np.array(rotation(yaw, pitch)))  # noqa: E731
    level = lambda v, a: np.array([np.cos(a) * v[0] + np.sin(a) * v[1], np.cos(a) * v[1] - np.sin(a) * v[0], v[2]])  # noqa: E731
    for turn, nod, tilt in ((.4, 0, 0), (.7, -.2, .3), (-.3, .1, 0)):
        h.set(turn=turn, nod=nod, tilt=tilt)._settle()
        want = frame(turn, nod).T @ level(way, tilt)  # as the head itself has it
        for s in h._sides:
            place, farther = s.view._lamp(("art", s.view._on_skin))(tuple(way * (s.way, 1, 1)), True)
            own = frame(*s.view.form.view).T @ level(np.array(now([1.0 * v for v in place], "a lamp"), float), s.way * tilt)
            assert farther == 1 and np.allclose(own * (s.way, 1, 1), want, atol=1e-6), (turn, s.at)


@pytest.mark.parametrize("place", [(1.3, 1.15, 1.35), (-1.5, 1, 2.5), (.3, -2, 1.5)])
def test_a_near_lamp_lights_two_views_of_a_head_alike_where_they_change(place) -> None:
    """The way to it is measured from a drawing's plane, so without `view.FARTHER` they are .3 of the light apart."""
    from .test_turnaround import view

    h, face = P.Head(view(0), view(.8)), [(x, y) for y in (.6, .1, -.5) for x in (-.7, -.45, -.2, 0, .2, .45)]
    h.set(turn=.4)._settle()
    lights = []
    for v in h.views[:2]:
        own = np.array(now([1.0 * c for c in v._lamp(("art", v._on_skin))(place, False)[0]], "a lamp"), float)
        p = np.array(v.form.at(v.form.lifted(face)))
        n, way = np.c_[-v.form.slope(p), np.ones(len(p))], own - np.c_[p, np.zeros(len(p))]
        lights.append((n * way).sum(1) / np.linalg.norm(n, axis=1) / np.linalg.norm(way, axis=1))
    assert np.abs(lights[0] - lights[1]).max() < .16


#: A head and its lamps, a near one and a far one, put into the scene in other ways, and how much larger than of the first the reach of the near lamp is in the head.
PUT = {"as they are": (lambda s, h, near, far: s.add(near, far, h), 1), "all of it twice as large": (lambda s, h, near, far: s.add(P.Layer(near, far, h).scale(2, about_point=(0, 0, 0))), 1),
       "all of it small, turned and moved": (lambda s, h, near, far: s.add(P.Layer(near, far, h).scale(.4).rotate(.7).shift((2, 1, 0))), 1),
       "in two groups": (lambda s, h, near, far: s.add(P.Layer(P.Layer(near, far).scale(3, about_point=(0, 0, 0)), P.Layer(h).scale(3, about_point=(0, 0, 0)))), 1),
       "the far one in a group of its own": (lambda s, h, near, far: s.add(near, P.Layer(far).scale(.3), h), 1),
       "the head half as large": (lambda s, h, near, far: s.add(near, far, h.scale(.5, about_point=(0, 0, 0))), 2)}


def own_lamps(scene, pld_ir, tmp) -> list[list[tuple]]:  # noqa: F811
    """The lamps that lie under the faces of a scene, on each frame: whether it is a far one, where, how strong and how far it reaches."""
    (tmp / "s.wire").write_bytes(scene.to_wire())
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    nodes = json.loads(run("dump", str(tmp / "s.pldn")))["composition"]["nodes"]
    them = [(str(n["id"]), n["kind"]["value"]["kind"]) for n in nodes if n["type_name"] == "FormLamp" and nodes[n["parent"]]["type_name"] == "Face"]
    number = lambda p, name: [float.fromhex(v) for v in p[name]]  # noqa: E731
    frames = [json.loads(line)["nodes"] for line in run("evaluate", str(tmp / "s.pldn")).splitlines()]
    return [[(kind, number(p, "translation"), *number(p, "light_gain"), *number(p, "lamp_reach")) for k, kind in them for p in [f[k]["properties"]]] for f in frames]


def two_lamps() -> tuple:
    return P.Lamp((2, 1), front=1.5, reach=3), P.Lamp(direction=(.6, .3, .742))


@pytest.mark.parametrize("put", PUT)
def test_the_light_on_a_turned_head_is_the_same_however_large_it_and_its_lamps_are(put, pld_ir, tmp_path) -> None:  # noqa: F811
    """A far lamp is as strong as its way is long, and a near one reaches as far as its own lengths say, in the scene or in a group that is scaled."""
    from .test_turnaround import view

    def own(put) -> list:
        h, s, lamps = P.Head(view(0), view(.8), mirrored=False).set(turn=.35, nod=.1), P.Scene(fps=10), two_lamps()
        h.set_light(*lamps)
        put(s, h, *lamps)
        s.wait(.1)
        return own_lamps(s, pld_ir, tmp_path)[0]

    (add, larger), said = PUT[put], own(PUT["as they are"][0])
    there = own(add)
    assert len(there) == len(said) == 4
    for (far, a, gain, reach), (far_, b, gain_, reach_) in zip(there, said):
        assert far == far_ and gain == gain_ == 1 and reach == pytest.approx(larger * reach_)
        if far:
            assert np.linalg.norm(a) == pytest.approx(1) and np.allclose(a, b, atol=1e-6)
        else:
            assert larger != 1 or np.allclose(a, b, atol=1e-6)


@pytest.mark.parametrize("wide", [1, 2])
@pytest.mark.parametrize("turned", [0, 60, 90, 150])
def test_a_lamp_is_as_large_in_a_layer_that_stands_at_an_angle_to_its_own(turned, wide, pld_ir, tmp_path, monkeypatch) -> None:  # noqa: F811
    """Two layers of the world, laid out before the camera goes round and after it. `wide`: the face is stretched, and a length of its own the mean of both."""
    monkeypatch.setattr(P.Face, "_lamp", lambda self, how: lambda place, far: (place, 1.0))  # the lamp in the face's own space, as a head has it before it is turned
    s, (near, far), f = P.Scene(fps=10), two_lamps(), face()
    s.add(near.at_distance(20), far.at_distance(20))
    s.play(s.camera.animate(run_time=.2).orbit(math.radians(turned)))
    s.add(f.stretch(wide, 0).set_light(near, far).at_distance(20))
    s.wait(.2)
    (_, place, _, reach), (_, way, *_) = sorted(own_lamps(s, pld_ir, tmp_path)[-1])
    assert reach == pytest.approx(3 / math.sqrt(wide)) and np.isfinite(place).all()
    x, y, z = np.array(way) * (math.sqrt(wide), 1 / math.sqrt(wide), 1)
    assert math.hypot(x, y, z) == pytest.approx(1) and y == pytest.approx(.3, abs=.01)  # and as high as it was, for both stand upright


@pytest.mark.parametrize("reach", [None, 3])
def test_a_lamp_that_grows_from_nothing_reaches_nowhere_then_and_not_everywhere(reach, pld_ir, tmp_path) -> None:  # noqa: F811
    from .test_turnaround import view

    h, s, t = P.Head(view(0), view(.8), mirrored=False).set(turn=.35), P.Scene(fps=10), P.ValueTracker(0)
    lamp = P.Lamp((2, 1), reach=reach)
    s.add(P.Layer(lamp).scale(t.value, about_point=(0, 0, 0)), h.set_light(lamp))
    s.play(t.animate(run_time=.5, rate_func=P.linear).set_value(1))
    first, *_, last = own_lamps(s, pld_ir, tmp_path)
    assert [gain for *_, gain, _ in first] == [float(reach is None)] * len(first) and [gain for *_, gain, _ in last] == [1] * len(last)
    assert all(far > 0 for *_, far in last) if reach else all(far == 0 for *_, far in (*first, *last))
