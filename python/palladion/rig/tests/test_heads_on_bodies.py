"""A head on a neck of its own, on a body that goes with its limbs: what each of the two holds for itself (`test_builds`, `test_bodies`) holds of the
figure they are together, as it walks, turns its shoulders and stands in the light."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import light as L
from palladion.core import nodes as N
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir import schema_fb as fb
from palladion.rig.chain import Chain
from palladion.rig.figure import Rig
from palladion.rig.light import covered
from palladion.rig.parts import outlines
from palladion.rig.walk import Walk

from .test_bodies import BODY, FRONT, LIMBS, SIDE_ON
from .test_builds import HAIR, SWAY, _view_of, build, flat, insides, painted, ring
from .test_lit import as_written
from .test_turnaround import NECK, skull

#: The size of the head on these figures, and its neck's foot and cut end in the head's own drawing.
SIZE, FOOT, CUT = .36, (0, NECK[1] - .5), NECK[1] - 1.1
STANDS = ("given", "added", "one", "group")


def neck():
    """From behind the jaw down into the coat, where it is cut off."""
    return P.Polygon((-.3, NECK[1] + .3, 0), (-.3, CUT, 0), (.3, CUT, 0), (.3, NECK[1] + .3, 0), fill_color="#c08058", fill_opacity=1, stroke_width=0, key="neck")


def together():
    """The skull and the neck as one outline."""
    a = np.linspace(-.40 * np.pi, 1.40 * np.pi, 60)
    return P.Polygon(*((x, y, 0) for x, y in [*np.c_[np.cos(a), 1.3 * np.sin(a)], (-.3, CUT), (.3, CUT)]), fill_color="#eab38a", fill_opacity=1, stroke_width=0, key="neck")


def figure(faces: str | None = "right", by: str = "drawn", stands: str = "given", hair: str | None = "bob") -> tuple[Rig, P.Face]:
    """A figure in a coat, whose collar the neck comes out of, with an arm before it and one behind."""
    k, given = (4, SIDE_ON) if faces else (2, FRONT)
    joints = {n: (k * x, k * y) for n, (x, y) in given.items()}
    paint = {"drawn": lambda m: m, "painted": painted}[by]
    g = Rig(joints=joints, chains=BODY | LIMBS, sides=("arm", "leg"), profile=faces)
    hx, hy = joints["head"]
    art = {"given": lambda: [paint(neck()), paint(skull())], "added": lambda: [paint(skull())], "one": lambda: [paint(together())],
           "group": lambda: [P.VGroup(paint(neck()), paint(skull()))]}[stands]()
    f = _view_of({"right": 1.57, "left": -1.57, None: 0.0}[faces], art, collar=FOOT)
    if stands == "added":
        f.add(paint(neck()), behind=True)
    if hair is not None:
        f.add(paint(HAIR[hair]()), over=1.3, loose=SWAY)
    f.scale(SIZE, about_point=P.ORIGIN).shift((hx, hy - SIZE * NECK[1], 0))
    collar = hy + SIZE * (FOOT[1] - NECK[1])
    wide, low = (.36, .5) if faces else (.55, .5), joints["hips"][1] - .3

    x = joints["neck"][0]
    coat = P.VMobject(fill_color="#7a3b52", fill_opacity=1, stroke_width=0, key="coat").set_points_smoothly(
        [(x - .17, collar + .02, 0), (x - wide[0], collar - .35, 0), (x - wide[0], (collar + low) / 2, 0), (x - wide[1], low, 0), (x, low - .05, 0), (x + wide[1], low, 0),
         (x + wide[0], (collar + low) / 2, 0), (x + wide[0], collar - .35, 0), (x + .17, collar + .02, 0), (x, collar - .03, 0), (x - .17, collar + .02, 0)])
    thick = {"arm": .3, "leg": .36}

    def drawn(side, chain, names, colour):
        way = Chain([g[f"{side} {n}"].get_center()[:2] for n in names])
        s = np.linspace(0, way.start[-1], 13)
        p, on, _, _ = way.middle(s)
        across = np.c_[-on[:, 1], on[:, 0]] * (.5 * thick[chain])
        ring = np.concatenate([p + across, (p - across)[::-1]])
        return P.VMobject(fill_color=colour, fill_opacity=1, stroke_width=0, key=f"{side} {chain}").set_points_smoothly([(*q, 0) for q in (*ring, ring[0])])

    ways = {"arm": ("shoulder", "elbow", "hand"), "leg": ("hip", "knee", "foot")}
    if faces:
        g.add(drawn("left", "arm", ways["arm"], "#5f2f42"), on="left arm")
    g.add(drawn("left", "leg", ways["leg"], "#2f3550"), on="left leg").add(drawn("right", "leg", ways["leg"], "#3d4568"), on="right leg")
    g.add(f, on="head").add(coat, on="body")
    if not faces:
        g.add(drawn("left", "arm", ways["arm"], "#8d4863"), on="left arm")
    return g.add(drawn("right", "arm", ways["arm"], "#8d4863"), on="right arm"), f


def path(m, key: str):
    return next(h for h in m.get_family() if h.node is not None and h.node.key == key)


def where(h) -> np.ndarray:
    return h.get_all_points()[:, :2]


def held(h) -> tuple[np.ndarray, np.ndarray]:
    """Which squares a path holds, a hundredth wide, rows from below, and where the first of them lies."""
    t = np.linspace(0, 1, 5)[:4, None]
    ring = np.einsum("tk,nkd->ntd", np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3]), where(h).reshape(-1, 4, 2)).reshape(-1, 2)
    low = ring.min(0) - .5
    cells = tuple(np.ceil((np.ptp(ring, axis=0)[::-1] + 1) * 100).astype(int).tolist())
    verbs = [0, *[1] * (len(ring) - 1), 4]
    return covered([(verbs, ring)], (*low, low[0] + cells[1] / 100, low[1] + cells[0] / 100), cells)[::-1] > .5, low


def out_of(coat, points) -> float:
    """How far the farthest of some places is out of the coat, 0 where all are in it."""
    from scipy import ndimage

    there, low = held(coat)
    i = np.clip(((points - low) * 100).astype(int), 0, np.array(there.shape[::-1]) - 1)
    return float(ndimage.distance_transform_edt(~there)[i[:, 1], i[:, 0]].max()) / 100


def walked(g: Rig, mood: str, n: int = 12):
    """Has the figure's body be as in a walk, moment by moment."""
    s = g.skeleton
    walk = Walk(s, 3.0 * (s.profile or 1), mood)
    for q in np.linspace(.8, walk.steps - .8, n):
        m = walk.moves(q, np)
        g.set_pose({j: {"turn": float(m.turn.get(j, 0.0))} | ({"twist": float(m.twist.get(j, 0.0))} if j in s.carriers else {}) for j in ("hips", "chest", "neck", "head")})
        yield q


def lowest(h) -> np.ndarray:
    """Which of a neck's places are at its cut end, as it is drawn."""
    y = where(h)[:, 1]
    return y < y.min() + .02


@pytest.mark.parametrize("mood", ["old", "sneaky", "stomp", "run"])
@pytest.mark.parametrize("stands", STANDS)
def test_the_cut_end_of_a_neck_stays_in_the_coat(stands, mood) -> None:
    for faces in ("right", "left"):
        g, f = figure(faces, stands=stands, hair=None)
        neck_, coat = path(f, "neck"), path(g, "coat")
        end = lowest(neck_)
        assert max(out_of(coat, where(neck_)[end]) for _ in walked(g, mood)) == 0, faces


@pytest.mark.parametrize("stands", STANDS)
def test_what_turns_away_of_a_head_lies_behind_what_is_nearer(stands) -> None:
    _, f = figure(None, "drawn", stands)
    a = np.linspace(.1 * np.pi, .9 * np.pi, 9)
    rim, near = (f.form.centre + k * f.form.radii[:2] * np.c_[np.cos(a), np.sin(a)] for k in (.95, .5))
    neck = f.form.centre * (1, 0) + np.array([(0, FOOT[1]), (0, CUT)])
    orders = [f._sheet(how).over for how in f._ways if how != "body"]
    assert orders and all((over(near) > over(rim)).all() for over in orders)
    held = [over for (way, *_), over in zip((f._ways[how] for how in f._ways if how != "body"), orders) if hasattr(way, "over")]
    assert held and all(over(rim).min() > over(neck).max() for over in held)


def test_a_neck_that_is_carried_whole_with_its_head_comes_out_of_the_coat() -> None:
    """So the test above would see one that did."""
    g, _ = figure()
    whole = P.VGroup(neck(), skull()).scale(SIZE, about_point=P.ORIGIN).shift((*(np.array(g.skeleton.rest["head"]) - (0, SIZE * NECK[1])), 0))
    g.add(whole, on="head")
    end = lowest(whole[0])
    assert max(out_of(path(g, "coat"), where(whole[0])[end]) for _ in walked(g, "old")) > .05


@pytest.mark.parametrize("faces", ["right", None])
def test_shoulders_that_turn_leave_the_neck_where_it_is(faces) -> None:
    g, f = figure(faces)
    neck_, coat = path(f, "neck"), path(g, "coat")
    foot = lambda: g["neck"].get_center()[:2]  # noqa: E731
    was, sleeve, cloth = where(neck_) - foot(), where(path(g, "right arm")), where(coat)
    g.set_pose({"chest": {"twist": .7}, "hips": {"twist": -.4}})
    assert np.abs(where(neck_) - foot() - was).max() < 1e-6
    assert np.abs(where(path(g, "right arm")) - sleeve).max() > .03 and np.abs(where(coat) - cloth).max() > .03


def casters(g, f) -> dict:
    """What takes the lamp from each part, by names: of a head its own is "head", hair and all, and "inside" that of its hair. What throws the
    outline of all of a head is "head", of one layer on it "hair", and what throws its jaw by itself "jaw". The lips shade
    what is in a mouth besides."""
    views = getattr(f, "views", [f])
    others = {id(h.node) for m in g.get_family() if isinstance(m, P.Face) and not any(m is v for v in views) for h in m.get_family()}  # beside it
    names = {id(m.node): m.node.key for m in g.get_family() if m.node is not None and m.node.key and id(m.node) not in others}
    for i, v in enumerate(views):
        of = f" {i}" if len(views) > 1 else ""
        own = {id(h.node) for h in insides(v)}
        art = [h for them in v._art.values() for h, *_ in them]
        names |= {id(h.node): "body" + of for h in outlines(v._under)} | {id(h.node): ("inside" if id(h.node) in own else "more" if h.node.key == "more" else "neck" if h.node.key == "neck" and len(outlines(v._skin)) + len(outlines(v._behind)) - len(own) > 1 else "head") + of for h in art}

    def name(c) -> str:
        if id(c.node) in names:
            return names[id(c.node)]
        i, v = next((i, v) for i, v in enumerate(views) if v.node is (c.node if c.picture is None else c.node.parent))
        return ("jaw" if c.picture is None else "head" if c.height == v._overhang() else "hair") + (f" {i}" if len(views) > 1 else "")

    def look() -> dict:
        out: dict = {}
        for m in g.get_family():
            if m.node is not None and id(m.node) in names and isinstance(paint := getattr(m.node.fill_paint, "node", None), N.FormPaint):
                out.setdefault(names[id(m.node)], set()).update(name(c) for c in paint.casters if not c.inverse)
        return out

    return as_written(look, g)


@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("stands", STANDS)
def test_a_lit_head_shades_its_neck_and_the_coat_and_the_inside_of_its_hair_nothing(stands, by) -> None:
    g, f = figure(by=by, stands=stands)
    named(f, g.skeleton.rest["head"][1] - .2)
    got = casters(g.set_light(P.Lamp((3, 6), front=2)), f)
    assert not any("inside" in by_ for by_ in got.values())
    assert {"head", "right arm"} <= got["coat"] | {"head"} and "right arm" in got["coat"] and "head" in got["inside"]
    if stands in ("given", "added"):
        assert "head" in got["neck"] and "coat" in got["neck"] and "neck" not in got["head"]
    else:
        assert "coat" in got["head"] and "head" not in got["head"]
    skin = {"head"} | ({"neck"} if stands == "group" else set())  # as one body
    for name, on in {"hair": skin, "jaw": skin if stands in ("one", "group") else set()}.items():
        assert {of for of, by_ in got.items() if name in by_} == {n for n in on if n in got}


@pytest.mark.parametrize("by", ["drawn", "painted"])
def test_what_is_laid_on_a_head_shades_what_lies_under_it_from_as_high_as_it_is_laid(by) -> None:
    f = build("side", by, "body", "bob")
    lock = P.Polygon((-.2, .9, 0), (.9, .8, 0), (.7, .3, 0), (.1, .5, 0), fill_color="#403020", fill_opacity=1, stroke_width=0)
    f.add(painted(lock) if by == "painted" else lock, over=1.5)
    art = [h for them in f._art.values() for h, *_ in them]
    parts = {name: {id(h.node) for h in art if (on := f._layer(h)) is not None and round(on[1] / f.form.radii[2], 6) == over}
             for name, over in {"skin": 0, "hair": .3, "lock": .5}.items()}
    assert all(parts.values())

    def thrown() -> dict:
        out: dict = {name: set() for name in parts}
        for name, them in parts.items():
            for h in art:
                if id(h.node) in them:
                    out[name] |= {(round(c.height / f.form.radii[2], 6), round(c.far / c.height, 6), c.lies) for c in h.node.fill_paint.node.casters if c.picture is not None}
        return out

    got = as_written(thrown, f.set_light(P.Lamp((3, 6), front=2)))
    high = lambda over: (round(L.LAYER_LIES * over, 6), L.LAYER_FAR, True)  # noqa: E731
    assert got == {"skin": {high(.3), high(.5)}, "hair": {high(.2)}, "lock": set()}


#: What a head may be drawn with besides, and be put in.
HOOD = [(-1.5, NECK[1] - .4), (-1.5, .2), *ring((1.5, 1.9), (0, 0), 1, 0)[:60], (1.5, .2), (1.5, NECK[1] - .4)]
LOCKS = [(-.55, .3), (-.55, -1.75), (.55, -1.75), (.55, .3)]
BUILDS = {"something behind": lambda f, paint: f.add(paint(P.Circle(1.7, fill_color="#30406a", fill_opacity=1, stroke_width=0)), behind=True),
          "a hood": lambda f, paint: f.add(paint(flat(HOOD, "#445566")), behind=True), "locks before the neck": lambda f, paint: f.add(paint(flat(LOCKS)), over=1.2),
          "a loose beard on the skin": lambda f, paint: f.add(paint(flat(LOCKS)), loose=SWAY),
          "a clip": lambda f, paint: f.set_clip(P.Circle(4)), "what fades by itself": lambda f, paint: f._skin.node.__setattr__("opacity", .5)}


LONGER = "locks before the neck", "a loose beard on the skin"  # which are part of what the head throws


def named(f, neck: float) -> None:
    """Gives what is drawn on a head and has no name yet one, by whether it goes down as far as a neck."""
    for h in outlines(f._skin) + outlines(f._behind):
        if h.node.key is None and not any(h is s for s in insides(f)):
            h.node.key = "neck" if where(h)[:, 1].min() < neck else "skull"


def pictures(f) -> dict:
    """The pictures that the shadows of what is lit on a head are read from, each by where it is thrown and how high from; but the lips'."""
    return {(id(m), c.height): c.picture for m in f.get_family() if isinstance(paint := getattr(getattr(m.node, "fill_paint", None), "node", None), N.FormPaint)
            for c in paint.casters if c.picture is not None and not c.inverse}


def held_by(node) -> list:
    return [node, *(n for c in node.children for n in held_by(c))]


@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("stands", ["body", "given", "added", "one", "group"])
@pytest.mark.parametrize("how", BUILDS)
def test_whatever_a_head_is_drawn_with_it_throws_as_a_head_does(how, stands, by) -> None:
    got, wide = [], []
    for more in (lambda f, paint: None, BUILDS[how]):
        f = build("front", by, stands, "bob")
        named(f, -2 if stands != "one" else -9)
        was = {id(h) for h in outlines(f)}
        more(f, painted if by == "painted" else lambda m: m)
        for h in outlines(f):
            if id(h) not in was:
                h.node.key = "more"
        got.append({of: by_ for of, by_ in casters(f.set_light(P.Lamp((3, 6), front=2)), f).items() if of != "more"})
        under = f._under if stands == "body" else f._skin
        wide.append(as_written(lambda under=under: [h.node.fill_paint.node.shadow for h in outlines(under) if h.node.key != "more" and h.node.fill_paint.node.casters], f))
    assert got[0] == got[1]
    assert got[1]["head"] == {"hair"} | ({"jaw"} if stands in ("one", "group") else {"neck"} if stands == "added" else set())  # which is painted over it
    assert "neck" not in got[1] or stands == "group" or got[1]["neck"] == {"head"}
    assert stands != "body" or got[1]["body"] == {"head"}
    assert how in LONGER or np.allclose(*wide)


@pytest.mark.parametrize("how", BUILDS)
def test_a_shadow_is_drawn_from_what_a_head_shows_of_itself(how) -> None:
    f = build("front", "drawn", "body", "bob")
    was = {id(h.node) for h in outlines(f)}
    BUILDS[how](f, lambda m: m)
    more = [h for h in outlines(f) if id(h.node) not in was]

    def look() -> tuple:
        them = held_by(next(p.source for (_, high), p in pictures(f).items() if high == f._overhang()))
        points = np.vstack([np.asarray(n.terms[0][0] if isinstance(n, N.LinearPath) else n.points, float).reshape(-1, 2) for n in them if isinstance(n, N._Path2D) and n.group_part == fb.Part.Content])
        return points.min(0), points.max(0), [n.group_part for n in them].count(fb.Part.Clip), [n.base("opacity") for n in them].count(.5)

    low, high, clips, fades = as_written(look, f.set_light(P.Lamp((3, 6), front=2)))
    assert clips == (how == "a clip") and fades == (how == "what fades by itself")
    assert (high[1] == pytest.approx(1.6, abs=.02)) and (low[1] < -1.7) == (how in LONGER) and (len(more) == 1) == (how not in ("a clip", "what fades by itself"))


@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("stands", ["given", "one", "group"])
def test_a_copy_of_a_lit_head_throws_its_own_shadows(stands, by) -> None:
    f = build("front", by, stands, "bob").set_light(P.Lamp((3, 6), front=2))
    twin = f.copy().shift(4 * P.RIGHT)
    both = P.VGroup(f, twin)
    for v in both:
        named(v, -2 if stands != "one" else -9)

    def foreign() -> list:
        """What the one throws on the other."""
        return [c for v in both for own in [{id(n) for n in held_by(v.node)}] for h in outlines(v) if isinstance(paint := getattr(h.node.fill_paint, "node", None), N.FormPaint)
                for c in paint.casters if id(c.node) not in own]

    assert as_written(foreign, both) == []
    one, other = (casters(both, v) for v in both)
    assert one == other and any("hair" in by_ for by_ in one.values()) and any("jaw" in by_ for by_ in one.values()) == (stands != "given")


@pytest.mark.parametrize("stands", STANDS)
def test_what_an_author_says_throws_is_all_that_does(stands) -> None:
    def thrown(**casts) -> dict:
        g, f = figure(stands=stands)
        return casters(g.set_light(P.Lamp((3, 6), front=2), **{k: v(g, f) for k, v in casts.items()}), f)

    skin = {"head"} | ({"neck"} if stands == "group" else set())  # as one body
    whole, under = thrown(), "neck" if stands in ("given", "added") else "inside"
    assert not any(thrown(casts=lambda g, f: []).values())
    assert set().union(*thrown(casts=lambda g, f: [path(g, "right arm")]).values()) == {"right arm"}
    assert {of: by for of, by in thrown(casts=lambda g, f: [f]).items()} == {of: by & {"head", "neck", "hair", "jaw"} for of, by in whole.items()}
    hair = thrown(casts=lambda g, f: [f._front])
    assert "head" in hair[under] and all("hair" in hair[n] for n in skin if n in hair) and not any("jaw" in by for by in hair.values())
    if stands != "one":
        head = thrown(casts=lambda g, f: [next(h for h in outlines(f) if h.node.key == "skull" or h is outlines(f._skin)[-1])])
        assert "head" in head[under] and not any("hair" in by for by in head.values()) and any("jaw" in by for by in head.values()) == (stands == "group")


def test_what_is_named_of_a_head_beside_throws_its_own_outline() -> None:
    """A coat is lit, and the hair of one who stands before it is said to throw on it."""
    f, wall = build("front", "drawn", "body", "bob"), P.Rectangle(width=6, height=6, fill_color="#7a3b52", fill_opacity=1, stroke_width=0, key="wall")
    highest = {}
    for name, what in {"hair": f._front, "head": f}.items():
        wall.set_light(P.Lamp((3, 6), front=2), casts=[what])

        def look() -> np.ndarray:
            c, = [c for c in wall.node.fill_paint.node.casters if c.picture is not None]
            return np.vstack([np.asarray(n.terms[0][0], float) for n in held_by(c.picture.source) if isinstance(n, N.LinearPath)]).min(0)

        highest[name] = as_written(look, wall, f)
    assert highest["hair"][1] == pytest.approx(-.75, abs=.02) and highest["head"][1] == pytest.approx(-1.3, abs=.02)


def test_each_layer_is_blurred_by_how_high_it_lies_over_what_it_shades() -> None:
    f = build("side", "drawn", "body", "bob")
    f.add(lock := P.Polygon((-.2, .9, 0), (.9, .8, 0), (.7, .3, 0), (.1, .5, 0), fill_color="#403020", fill_opacity=1, stroke_width=0), over=1.5)
    f.set_light(P.Lamp((3, 6), front=2))

    def look() -> dict:
        return {(round(high / f.form.radii[2], 6), p.blur_sigma[0] / high) for (_, high), p in pictures(f).items()}, len({id(p.source) for p in pictures(f).values()})

    sigmas, sources = as_written(look, f)
    assert {h for h, _ in sigmas} >= {round(L.LAYER_LIES * v, 6) for v in (.5, .3, .2)} and all(s == pytest.approx(L.LAYER_BLUR) for _, s in sigmas)
    assert sources == 3 and lock.node is not None  # the hair, the lock, and the head as one


def test_a_lamp_far_away_has_a_head_throw_nothing() -> None:
    g, f = figure()
    assert not any(casters(g.set_light(P.Lamp(direction=(.5, .8, .3))), f).values())


#: Colours of a head, of its neck as somebody draws it, and of a collar that stands up round that.
SKINS = {"a shade darker": ("#eab38a", "#c08058", "#e8dcc4"), "the same": ("#eab38a", "#eab38a", "#e8dcc4"), "dark": ("#6b4430", "#4a2c1e", "#8a5a3c"), "pale": ("#f7e0d0", "#d9a892", "#f4f1ea"),
         "of no man": ("#5078c8", "#38549a", "#7088b8")}


@pytest.mark.parametrize("skin", SKINS)
@pytest.mark.parametrize("by", ["drawn", "painted"])
@pytest.mark.parametrize("stands", [*STANDS, "body", "views"])
def test_a_neck_is_skin_however_it_is_painted_and_its_collar_is_not(stands, by, skin) -> None:
    from palladion import light

    from .test_builds import bust

    head, own, cloth = SKINS[skin]
    paint = {"drawn": lambda m: m, "painted": painted}[by]
    shade = P.Rectangle(width=.5, height=.2, fill_color=P.interpolate_color(own, P.BLACK, .15), fill_opacity=1, stroke_width=0).move_to((0, NECK[1] - .1, 0))  # the chin's, on the neck
    collar = P.Polygon((-.45, FOOT[1] - .4, 0), (-.4, NECK[1] - .08, 0), (.4, NECK[1] - .08, 0), (.45, FOOT[1] - .4, 0), fill_color=cloth, fill_opacity=1, stroke_width=0)
    coat = P.Rectangle(width=3, height=1, fill_color=cloth, fill_opacity=1, stroke_width=0).move_to((0, FOOT[1] - .8, 0))
    parts = {k: paint(m) for k, m in {"skull": skull().set_fill(head), "neck": neck().set_fill(own), "whole": together().set_fill(head), "bust": bust().set_fill(own), "shade": shade, "collar": collar, "coat": coat}.items()}
    if stands in ("body", "views"):
        body = P.VGroup(*(parts[k] for k in (("neck", "shade", "coat", "collar") if stands == "body" else ("bust", "shade"))))
        f = _view_of(0.0, [parts["skull"]], **({"collar": FOOT, "body": body} if stands == "body" else {}))
        f = f if stands == "body" else P.Head(f, _view_of(.6, [paint(skull().set_fill(head))]), collar=FOOT, body=body)
    else:
        f = _view_of(0.0, {"given": lambda: [parts["neck"], parts["skull"]], "added": lambda: [parts["skull"]], "one": lambda: [parts["whole"]],
                           "group": lambda: [P.VGroup(parts["neck"], parts["skull"])]}[stands](), collar=FOOT)
        if stands == "added":
            f.add(parts["neck"], behind=True)
        for k in ("coat", "collar"):
            f.add(parts[k])
    f.set_light(P.Lamp((2, 2)))
    stuffs = {k: {h.node.lit.stuff for h in outlines(m)} for k, m in parts.items() if any(h is x for h in outlines(m)[:1] for x in f.get_family())}
    skins = {k for k, them in stuffs.items() if them == {light.STUFFS["skin"]}}
    assert {"coat", "collar"} & set(stuffs) == set(stuffs) - skins and skins >= {"skull", "neck", "whole", "bust", "shade"} & set(stuffs)


def test_a_view_of_a_head_that_is_not_seen_shades_none() -> None:
    from .test_builds import FOOT as DOWN
    from .test_builds import bust

    h = P.Head(build("side", "drawn", "none", "bob"), build("front", "drawn", "none", "bob"), body=bust(), collar=DOWN)
    got = casters(h.set_light(P.Lamp((3, 3), front=2)), h)
    assert len(h.views) == 3 and all(name.split()[-1] == other.split()[-1] for name, by_ in got.items() for other in by_)
    assert all(f"head {i}" in got[f"inside {i}"] for i in range(3))


@pytest.mark.parametrize("a", [60, 100, 125])
def test_what_throws_the_shadow_of_a_drawn_arm_lies_in_it_round_its_elbow(a) -> None:
    from palladion.rig.reads import now

    g, _ = figure(hair=None)
    arm, coat = path(g, "right arm"), path(g, "coat")
    g.set_light(P.Lamp((3, 6), front=2)).set_pose({"right elbow": np.radians(a)})

    def marks() -> np.ndarray:
        c = next(c for c in coat.node.fill_paint.node.casters if c.node is arm.node)
        return now([v for v in c.form.components], "a mark").reshape(-1, 4)[np.array([p.ends for p in c.form.pieces])]

    ends = as_written(marks, g)
    there, low = held(arm)
    y, x = np.mgrid[:there.shape[0], :there.shape[1]] / 100 + .005
    at, thrown = np.stack([x, y], -1) + low, np.zeros(there.shape, bool)
    for (p0, p1) in ends:
        way = p1[:2] - p0[:2]
        u = np.clip((at - p0[:2]) @ way / max(way @ way, 1e-12), 0, 1)
        thrown |= np.hypot(*np.moveaxis(at - p0[:2] - u[..., None] * way, -1, 0)) < p0[3] + u * (p1[3] - p0[3])
    assert (thrown & ~there).sum() < .06 * there.sum() and (thrown & there).sum() > .8 * there.sum()


@pytest.mark.parametrize("mood", ["old", "sneaky"])
def test_one_frame_of_a_lit_walk_is_the_films(mood, pld_ir, tmp_path) -> None:  # noqa: F811
    from fractions import Fraction

    from .test_lit import evaluated

    g, _ = figure(by="painted" if mood == "old" else "drawn")
    s = P.Scene(fps=10)
    s.add(g.set_light(P.Lamp((3, 6), front=2)))
    s.play(P.Walk(g, by=1.2, mood=mood), run_time=1.5)
    for k in (0, 7):
        whole, one = evaluated(s, k, pld_ir, tmp_path), evaluated(s, k, pld_ir, tmp_path, at=Fraction(k, 10))
        assert len(one) > 30 and all(n["geometry"] == whole[i]["geometry"] and n["world"] == whole[i]["world"] for i, n in one.items())
