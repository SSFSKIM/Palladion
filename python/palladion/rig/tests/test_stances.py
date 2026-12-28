"""A figure drawn in several stances and from several sides (`rig.stances`, `rig.staging`, `rig.passing`, `rig.views`)."""

from __future__ import annotations

import math
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401
from palladion.rig.pose import Pose
from palladion.rig.reads import now
from palladion.rig.stances import AROUND, own_stance, stance

from .test_figure import place, values, watched

STANDS = {"hips": (0, 1.5), "chest": (0, 2.4), "neck": (0, 2.8), "head": (.05, 3.0), "right hip": (0, 1.45), "right knee": (.03, .8), "right foot": (0, .15), "right toe": (.3, 0)}
CHAINS = {"back": "hips chest neck head", "leg": "hips hip knee foot toe"}
#: Seated on a low chair: the thighs lie, the shins stand.
SEATED = {"hips": (-.5, .8), "chest": (-.45, 1.7), "neck": (-.4, 2.1), "head": (-.33, 2.3), "knee": (.15, .82), "foot": (.12, .15), "toe": (.42, 0)}
#: And between the two, well forward.
BENDS = {"hips": (-.28, 1.18), "chest": (-.05, 2.04), "neck": (.05, 2.42), "head": (.15, 2.6), "knee": (.12, .81), "foot": (.05, .15), "toe": (.35, 0)}
COATS = {"stand": [(-.3, .7), (.3, .7), (.25, 2.7), (-.25, 2.7)], "sit": [(-.8, .7), (.3, .6), (.3, 1.05), (-.15, 2.0), (-.65, 2.0)], "bend": [(-.55, .7), (.25, .65), (.3, 1.6), (.2, 2.35), (-.3, 2.35)]}


def sitter(*stances: str, coats=None, on="back", good=None, alive=0.0, **more) -> P.Rig:
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=alive)
    for name in stances:
        g.drawn(name, {"sit": SEATED, "bend": BENDS}[name], good=good, **more)
    coats = coats or {n: P.Polygon(*((x, y, 0) for x, y in COATS[n]), color=P.WHITE, fill_opacity=1, stroke_width=0, key=n) for n in ("stand", *stances)}
    if stances:
        g.add(P.Drawings(coats), on=on, name="coat")
        for n, one in g._staged["coat"].part._ones.items():
            one.node.key = f"{n} there"
    return g


def seen(frame: dict, g: P.Rig, part="coat") -> dict[str, float]:
    """How much of each of its drawings is there."""
    out = {}
    for n in g._staged[part].part._ones:
        node = frame[f"{n} there"]
        out[n] = float.fromhex(node["properties"]["layer_opacity"][0]) if node["visible"] else 0.0
    return out


def outline(frame: dict, h) -> np.ndarray:
    return np.array([float.fromhex(v) for v in frame[h[0].node.key if len(h) else h.node.key]["geometry"]["points"]]).reshape(-1, 2)


def dense(p: np.ndarray) -> np.ndarray:
    """An outline's places, and those between each and the next."""
    return np.concatenate([np.linspace(u, v, 40) for u, v in zip(p, np.roll(p, -1, 0))])


def far(p: np.ndarray, q: np.ndarray) -> float:
    """How far at most places of `p` are from any of `q`."""
    return max(np.linalg.norm(q - x, axis=1).min() for x in p[::3])


def played(scene, g, tmp, pld, *joints) -> tuple[list[dict], dict[str, np.ndarray]]:
    dots = watched(scene, *(g[j] for j in joints))
    frames = values(scene, tmp, pld)
    return frames, {j: np.array([place(f, k) for f in frames]) for j, k in zip(joints, dots)}


JOINTS = ("hips", "chest", "head", "right knee", "left foot", "right toe")


@pytest.mark.parametrize("on", ["back", "head chest hips right knee", ("chest", "hips", "right knee", "head")])
def test_in_its_own_stance_a_drawing_is_as_it_was_drawn(pld_ir, tmp_path, on) -> None:  # noqa: F811
    g = sitter("sit", on=on)
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {.8: "sit"}))
    s.wait(1)
    frames, at = played(s, g, tmp_path, pld_ir, *JOINTS)
    for j in JOINTS:
        assert np.allclose(at[j][-1], SEATED.get(j.split()[-1], SEATED.get(j)), atol=1e-6), j
    coat = g._staged["coat"].part._ones
    assert seen(frames[0], g) == {"stand": 1.0, "sit": 0.0} and seen(frames[-1], g) == {"stand": 0.0, "sit": 1.0}
    for f, n in ((frames[0], "stand"), (frames[-1], "sit")):
        p = outline(f, coat[n])
        for corner in COATS[n]:
            assert np.linalg.norm(p - corner, axis=1).min() < 2e-4, (n, corner)


@pytest.mark.parametrize("on, hangs", [("back", 0), ("back", 1), ("head chest hips right knee", None), (("chest", "hips", "right hip", "pocket", "belt", "head"), None)])
def test_a_limb_that_is_elsewhere_on_the_body_in_a_stance_bends_nothing_there(pld_ir, tmp_path, on, hangs) -> None:  # noqa: F811
    """The drawings of it show the hips where they are; and from there the body goes with them as ever. What is told of it is where it is told."""
    s, says = P.Scene(fps=24), {"right hip": {"shift": (.1, .05)}, "back": .1}
    g = P.Rig(joints={**STANDS, "tie": (-.12, 1.6), "end": (-.2, 1.3)}, chains=CHAINS | {"sash": "hips tie end"}, sides=("leg",), profile="right", alive=0)
    g.mark({"pocket": (-.1, 1.4), "belt": (.1, 1.55)}, on="hips")
    told = {**SEATED, "right hip": (-.75, .7), "left hip": (-.3, .75), "tie": (-.7, .95), "end": (-.9, .7), "pocket": (-.7, .72)}
    g.drawn("sit", told)
    line = [(x, y) for x, y in zip(np.linspace(-1.2, .3, 40), np.linspace(.75, .85, 40))]  # across the hips
    corners = {"stand": COATS["stand"], "sit": [*line, (-.15, 2.0), (-.65, 2.0)]}
    g.add(P.Drawings({n: P.Polygon(*((*c, 0) for c in cs), color=P.WHITE, fill_opacity=1, stroke_width=0) for n, cs in corners.items()}), on=on, name="coat",
          **{} if hangs is None else {"hangs": hangs})
    s.add(g)
    s.play(P.Act(g, {.5: "sit"}))
    s.wait(1.5)
    s.play(P.Act(g, {.5: g.pose("sit", says)}))
    s.wait(1.5)
    coat = g._staged["coat"].part._ones["sit"]
    (h := coat[0] if len(coat) else coat).node.key = "seated"
    names = ["right hip", "left hip", "tie", "end", "pocket", "belt"]
    frames, at = played(s, g, tmp_path, pld_ir, *names)
    k = round(1.9 * 24)
    for n in ("right hip", "left hip", "tie", "end", "pocket"):
        assert np.allclose(at[n][k], told[n], atol=1e-5), n
    assert np.allclose(at["belt"][k], g._stances["sit"].rest["belt"], atol=1e-5)
    p, q = (np.array([float.fromhex(v) for v in f["seated"]["geometry"]["points"]]).reshape(-1, 2) for f in (frames[k], frames[-1]))
    assert max(np.linalg.norm(p - c, axis=1).min() for c in corners["sit"]) < 1e-4
    near = np.argmin(np.linalg.norm(p - told["right hip"], axis=1))
    assert np.linalg.norm(q[near] - p[near]) > .04


def test_both_drawings_are_one_shape_where_they_change_places(pld_ir, tmp_path) -> None:  # noqa: F811
    g = sitter("sit")
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1.5: "sit"}))
    frames, _ = played(s, g, tmp_path, pld_ir)
    one, two = (g._staged["coat"].part._ones[n] for n in ("stand", "sit"))
    change = next(i for i, f in enumerate(frames) if seen(f, g)["sit"] > 0)
    a, b = outline(frames[change], one), outline(frames[change], two)
    assert far(a, dense(b)) < .1 and far(b, dense(a)) < .1, "of a coat 2 high, whose skirt hangs"


#: Coats that reach far below the hips, by how the two are drawn: each its own path, or both of the same points, which are mixed.
LONG = {"apart": {"stand": [(-.35, .5), (.35, .5), (.25, 2.7), (-.25, 2.7)], "sit": [(-.85, .3), (.1, .25), (.3, 1.05), (-.15, 2.0), (-.65, 2.0)]},
        "mixed": {"stand": [(-.35, .5), (.35, .5), (.25, 2.7), (-.25, 2.7)], "sit": [(-.85, .3), (.1, .25), (-.15, 2.0), (-.65, 2.0)]}}


@pytest.mark.parametrize("drawn", LONG)
def test_each_drawing_hangs_by_its_own_rest(pld_ir, tmp_path, drawn) -> None:  # noqa: F811
    """What hangs of the coat of somebody who sits is what hangs of it on a figure that was made sitting and knows no other drawing, whatever its other drawing has there; and so with who stands.
    A copy that sits while the figure stands has threads of its own."""
    def alone(places: dict, corners) -> P.Rig:
        g = P.Rig(joints={n: places[n] for n in STANDS}, chains=CHAINS, sides=("leg",), profile="right", alive=0)
        return g.add(shape(corners), on="back", hangs=1)

    def shape(corners) -> P.Polygon:
        return P.Polygon(*((x, y, 0) for x, y in corners), color=P.WHITE, fill_opacity=1, stroke_width=0)

    coats = LONG[drawn]
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=0).drawn("sit", SEATED, made_for="left knee")  # which doesn't move
    g.add(P.Drawings({n: shape(c) for n, c in coats.items()}), on="back", name="coat", hangs=1)
    assert (g._staged["coat"].part.apart is None) == (drawn == "mixed")
    sits = g.copy()
    sits.set_pose(sits.pose("sit"))
    ones = {None: alone(STANDS, coats["stand"]), "sit": alone(g._stances["sit"].rest, coats["sit"])}
    s, says = P.Scene(fps=24), {"right hip": .9, "back": -.2}
    s.add(g, sits, *ones.values())

    def key(f: P.Rig, name: str) -> str:
        it = f._staged.get("coat")
        h = f._bending[-1] if it is None or it.part.apart is None else it.part._ones[name]
        h = h[0] if len(h) else h
        h.node.key = f"{name} of {id(f)}"
        return h.node.key

    keys = [(key(g, "stand"), key(ones[None], "stand")), (key(sits, "sit"), key(ones["sit"], "sit"))]
    s.play(P.Act(g, {.3: says}), P.Act(sits, {.3: sits.pose("sit", says)}), P.Act(ones[None], {.3: says}), P.Act(ones["sit"], {.3: says}))
    s.wait(1)
    frames = values(s, tmp_path, pld_ir)
    points = lambda f, k: np.array([float.fromhex(v) for v in f[k]["geometry"]["points"]]).reshape(-1, 2)  # noqa: E731
    for of_two, of_one in keys:
        for i, f in enumerate(frames):
            p, q = points(f, of_two), points(f, of_one)
            assert max(far(p, dense(q)), far(q, dense(p))) < .01, (of_two, i)
        assert np.abs(points(frames[-1], of_one) - points(frames[0], of_one)).max() > .1, "and it does hang"


#: A coat with a tab folded in at its side, which opens as she sits: points that lie close together in the one are far apart in the other.
TAB = {"stand": [(-.35, .5), (.35, .5), (.35, 1.2), (.2, 1.25), (.35, 1.3), (.25, 2.7), (-.25, 2.7)],
       "sit": [(-.85, .3), (.1, .25), (.53, .7), (.5, .8), (.1, .9), (-.15, 2.0), (-.65, 2.0)]}


@pytest.mark.parametrize("coats, says", [(LONG["mixed"], {"right hip": 1.5, "back": -1.0}), (LONG["apart"], {"right hip": 1.5, "back": -1.0}), (TAB, "sit"), (None, {"right hip": 1.5, "back": -1.0})])
def test_a_script_reads_a_coat_where_the_film_has_it(pld_ir, tmp_path, coats, says) -> None:  # noqa: F811
    """What hangs bends much between the ends of its long sides, and of drawings that are mixed each point is its own in both."""
    shape = lambda cs: P.Polygon(*((x, y, 0) for x, y in cs), color=P.WHITE, fill_opacity=1, stroke_width=0)  # noqa: E731
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=0).drawn("sit", SEATED, made_for="left knee")
    g.add(shape(LONG["mixed"]["stand"]) if coats is None else P.Drawings({n: shape(c) for n, c in coats.items()}), on="back", name="coat", hangs=1)
    g.set_pose(g.pose(says))
    h = g._bending[-1] if coats is None or g._staged["coat"].part.apart is None else next(o for o in g._staged["coat"].part._ones["stand"].get_family() if getattr(o, "_bent", None) is not None)
    h.node.key = "coat"
    edges = [(P.LEFT, 0), (P.DOWN, 1), (P.RIGHT, 0), (P.UP, 1)]
    s, box = P.Scene(fps=24), [P.ValueTracker(0) for _ in edges]
    for i, (v, (to, k)) in enumerate(zip(box, edges)):
        v.set_value(h.live.get_critical_point(to)[k])
        v.node.key = f"edge {i}"
    s.add(g, *box)
    s.wait(.1)
    f = values(s, tmp_path, pld_ir)[-1]
    number = float.fromhex
    assert np.allclose([h.get_critical_point(to)[k] for to, k in edges], [number(f[f"edge {i}"]["properties"]["value"][0]) for i in range(4)], atol=1e-6)
    p = np.array([number(v) for v in f["coat"]["geometry"]["points"]]).reshape(-1, 2)
    corners = h.get_all_points()[::4, :2]
    assert max(np.linalg.norm(p - c, axis=1).min() for c in corners) < 1e-6
    if says == "sit":
        assert max(np.linalg.norm(corners - c, axis=1).min() for c in coats["sit"]) < 1e-5


def test_a_copy_of_a_figure_in_stances_takes_more_drawings() -> None:
    g = sitter("sit")
    other = g.copy()
    hat = {n: P.Dot((x, y, 0), radius=.1) for n, (x, y) in {"stand": (0, 3.3), "sit": (-.4, 2.6)}.items()}
    other.add(P.Drawings(hat), on="back", name="hat")
    other.set_pose(other.pose("sit"))
    one, two = (f.farthest({0: f.rest, 1: "sit"}) for f in (g, other))
    assert [(f.time, f.nearest) for f in one] == [(f.time, f.nearest) for f in two] and np.allclose([f.far for f in one], [f.far for f in two])


def test_what_is_seen_changes_once_and_does_not_hover(pld_ir, tmp_path) -> None:  # noqa: F811
    """Down past the middle and half back, slowly, then all the way up: down it changes past the middle, and it waits until the figure is as far past it the other way."""
    g = sitter("sit")
    s = P.Scene(fps=24)
    s.add(g)
    half = {k: v * .52 if k[1] != "stretch" else 1 + (v - 1) * .52 for k, v in g.pose("sit").items() if k[1] in ("turn", "swing", "stretch", "x", "y")}
    s.play(P.Act(g, {1: "sit", 3: Pose({**dict(g.pose("sit")), **half}, g._controls, g), 5: g.rest}))
    frames, _ = played(s, g, tmp_path, pld_ir)
    sits = np.array([seen(f, g)["sit"] for f in frames])
    stands = np.array([seen(f, g)["stand"] for f in frames])
    assert np.all(np.maximum(sits, stands) == 1.0), "one of the two is always whole, so nothing is seen through"
    on = sits >= stands
    assert np.count_nonzero(np.diff(on.astype(int))) == 2
    both = (sits > 0) & (stands > 0)
    assert both.sum() <= 2 * math.ceil(.25 * 24)


def test_three_stances_go_from_each_to_the_next(pld_ir, tmp_path) -> None:  # noqa: F811
    g = sitter("sit", "bend")
    c = g._choosers["coat"]
    named = {frozenset((c.names[i], c.names[k])) for i, k in c.pairs}
    assert named == {frozenset((None, "bend")), frozenset(("bend", "sit"))}, "the third lies between the two"
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1: "bend", 2: "sit"}))
    frames, _ = played(s, g, tmp_path, pld_ir)
    order = [max(seen(f, g), key=seen(f, g).get) for f in frames]
    assert list(dict.fromkeys(order)) == ["stand", "bend", "sit"] and np.count_nonzero(np.array(order[1:]) != np.array(order[:-1])) == 2


def test_the_authors_word_wins_and_moves_no_joint(pld_ir, tmp_path) -> None:  # noqa: F811
    said, joints = {}, {}
    for word in (None, "sit", "stand"):
        g = sitter("sit")
        s = P.Scene(fps=24)
        s.add(g)
        s.play(P.Act(g, {.05: {"coat": word}, 1.2: "sit"} if word else {1.2: "sit"}))
        frames, at = played(s, g, tmp_path, pld_ir, *JOINTS)
        said[word], joints[word] = [max(seen(f, g), key=seen(f, g).get) for f in frames], at
    assert set(said["stand"]) == {"stand"} and set(said["sit"][8:]) == {"sit"} and len(set(said[None])) == 2
    for j in JOINTS:
        assert np.array_equal(joints[None][j], joints["stand"][j]) and np.array_equal(joints[None][j], joints["sit"][j]), j


def test_what_is_said_beside_a_stance_is_from_there() -> None:
    g = sitter("sit")
    sit, more = g.pose("sit"), g.pose("sit", {"chest": .3, "back": {"stretch": .8}, "head": -.2})
    assert more["chest", "turn"] == pytest.approx(sit["chest", "turn"] + .3) and more["chest", "stretch"] == pytest.approx(.8 * sit["chest", "stretch"])
    assert (sit | {"chest": .3})["chest", "turn"] == .3
    with pytest.raises(TypeError, match="for a stance"):
        g.pose({"chest": .1}, {"head": .2})


def test_a_dict_goes_before_a_pose_as_well_as_after_it() -> None:
    g = sitter("sit")
    sit, said = g.pose("sit"), {"chest": .3, "head": -.2}
    first = said | sit
    assert dict(first) == dict(g.pose(said) | sit) and first["chest", "turn"] == sit["chest", "turn"] and (sit | said)["chest", "turn"] == .3
    with pytest.raises(TypeError):
        3 | sit


def test_a_drawing_made_for_a_pose() -> None:
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right")
    g.drawn("nods", made_for={"chest": -.6})
    st = g._stances["nods"]
    assert st.by == ("chest",) and np.allclose(st.rest["neck"], (.4 * math.sin(.6), 2.4 + .4 * math.cos(.6))) and np.allclose(st.rest["hips"], STANDS["hips"])
    assert g.pose("nods")["chest", "turn"] == pytest.approx(-.6)
    g.drawn("sit", SEATED, made_for="right knee")
    assert g._stances["sit"].by == ("right knee",)
    for wrong, text in ((dict(made_for={"hips": {"shift": (0, -.4)}}), "the feet stay where they stand"), ({}, "say where the joints are")):
        with pytest.raises(ValueError, match=text):
            g.drawn("x", **wrong)


@pytest.mark.parametrize("good, at", [(None, .5), (.3, .3)])
def test_how_far_a_stance_holds(good, at) -> None:
    g = sitter("sit")
    c = g._choosers["coat"]
    c.stances[1] = stance("sit", g.skeleton, {n: p for n, p in SEATED.items() if n in g.skeleton.rest}, {}, None, good)
    assert c.changes_at(1, 0) == pytest.approx(at) and c.changes_at(0, 1) == pytest.approx(1 - at)


def test_drawings_with_the_same_points_are_mixed(pld_ir, tmp_path) -> None:  # noqa: F811
    """A round belly that presses out as she sits: no exchange, each point is so much of each."""
    round_ = lambda wide: P.Ellipse(width=wide, height=1.2, color=P.WHITE, fill_opacity=1, stroke_width=0, key="belly")  # noqa: E731
    g = sitter("sit", coats={"stand": round_(.6).move_to((0, 2, 0)), "sit": round_(.9).move_to((-.45, 1.3, 0))})
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1.0: "sit"}))
    frames, _ = played(s, g, tmp_path, pld_ir)
    path = g._bending[-1]
    assert path.node.key == "belly"
    wide = np.array([np.ptp(outline(f, path)[:, 0]) for f in frames])
    assert wide[0] == pytest.approx(.6, abs=.01) and wide[-1] == pytest.approx(.9, abs=.01)
    assert np.abs(np.diff(wide)).max() < .06, "it goes from the one to the other and never jumps"


def test_the_build_says_which_drawing_is_missing() -> None:
    star = P.Star(n=5, outer_radius=1.2, inner_radius=.3, color=P.WHITE, fill_opacity=1, stroke_width=0).move_to((-.3, 1.4, 0))
    bar = P.Rectangle(width=.15, height=1.4, color=P.WHITE, fill_opacity=1, stroke_width=0).move_to((0, 2, 0))
    with pytest.warns(UserWarning, match=r"'stand' and 'sit' of its 'coat' are too far .* One is missing between them, .*`drawn\("):
        sitter("sit", coats={"stand": bar, "sit": star})
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        sitter("sit")


def test_where_an_act_is_farthest_from_any_drawing() -> None:
    g = sitter("sit")
    first, *_ = g.farthest({1: "sit"}, count=1)
    assert .3 < first.time < .75 and first.places["right knee"][0] > .1 and first.far > .05
    g.drawn("bend", first.places)
    assert g.farthest({1: "sit"}, count=1)[0].far < .6 * first.far


# -- seen from several sides --------------------------------------------------------------------------

ASIDE = {"right hip": .2, "right knee": .22, "right foot": .22, "right toe": .24}


def side(j: str, turn: float) -> tuple[float, float]:
    x, y = STANDS.get(j) or STANDS[j.replace("left", "right")]
    out = ASIDE.get(j, 0.0) or -ASIDE.get(j.replace("left", "right"), 0.0)
    return x * math.sin(turn) - out * math.cos(turn), y


def turner() -> P.Rig:
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=0)
    for name, turn in (("quarter", .8), ("front", 0.0)):
        g.drawn(name, {j: side(j, turn) for j in (*STANDS, *(j.replace("right", "left") for j in ASIDE))}, turn=turn)
    box = lambda wide, x, y, high, col: P.Rectangle(width=wide, height=high, color=col, fill_opacity=1, stroke_width=0).move_to((x, y, 0))  # noqa: E731
    for which in ("left", "right"):
        g.add(P.Drawings({n: box(.2 - .02 * i, side(f"{which} knee", turn)[0], .8, 1.4, P.BLUE) for i, (n, turn) in enumerate((("side", math.pi / 2), ("quarter", .8), ("front", 0)))}),
              on=f"{which} leg", name=f"{which} boot")
    return g


def test_a_figure_that_turns_is_seen_as_it_was_drawn_from_there(pld_ir, tmp_path) -> None:  # noqa: F811
    g = turner()
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1: {"turn": .8}, 2: {"turn": 0}}))
    joints = ("hips", "head", "left knee", "right knee", "right toe")
    frames, at = played(s, g, tmp_path, pld_ir, *joints)
    for frame, turn in ((0, math.pi / 2), (24, .8), (48, 0.0)):
        for j in joints:
            assert np.allclose(at[j][min(frame, len(frames) - 1)], side(j, turn), atol=4e-3), (j, turn)
    assert np.ptp(at["hips"], axis=0).max() < 1e-6, "it turns about what carries it"


@pytest.mark.parametrize("group", [P.VGroup, P.Layer])
def test_a_leg_of_several_drawings_goes_behind_the_other_as_one(group) -> None:
    """A `VGroup` is nothing that is drawn, so its parts take the other leg's place."""
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=0)
    g.drawn("other", {j: side(j, -math.pi / 2) for j in (*STANDS, *(j.replace("right", "left") for j in ASIDE))}, turn=-math.pi / 2)
    parts = {which: [P.Rectangle(width=.2, height=high, color=P.BLUE, fill_opacity=1, stroke_width=0).move_to((side(f"{which} knee", math.pi / 2)[0], .8, 0)) for high in (1.4, .3)]
             for which in ("left", "right")}
    for which, them in parts.items():
        g.add(leg := group(*them), on=f"{which} leg")
        parts[which] = them if leg.node is None else [leg]
    order = lambda: now([h.node.base("paint_order") for them in parts.values() for h in them], "their order")  # noqa: E731
    s = P.Scene(fps=10)
    s.add(g)
    assert not order().any()
    s.play(P.Act(g, {.5: {"turn": -math.pi / 2}}))
    g._settle()
    assert order().all()
    s.to_wire()


#: One with arms.
TURNS = STANDS | {"right shoulder": (-.02, 2.5), "right elbow": (-.05, 1.9), "right hand": (0, 1.4)}
OUT = ASIDE | {"right shoulder": .3, "right elbow": .36, "right hand": .4}
ARMED = CHAINS | {"arm": "chest shoulder elbow hand"}


def turned_to(j: str, turn: float) -> tuple[float, float]:
    x, y = TURNS.get(j) or TURNS[j.replace("left", "right")]
    return x * math.sin(turn) - (OUT.get(j, 0.0) or -OUT.get(j.replace("left", "right"), 0.0)) * math.cos(turn), y


def test_a_part_turns_by_itself(pld_ir, tmp_path) -> None:  # noqa: F811
    """The chest first: its shoulders go round and its coat changes, and the hips, the legs and the belt stay. Then all of the figure, and the foot that is held back by as much stands where
    it stood, while the other goes."""
    seen_at = turned_to
    g = P.Rig(joints=TURNS, chains=ARMED, sides=("leg", "arm"), profile="right", alive=0)
    g.drawn("front", {j: seen_at(j, 0) for j in (*TURNS, *(j.replace("right", "left") for j in OUT))}, turn=0)
    box = lambda w, y, h, *more: P.Polygon((-w, y - h, 0), (w, y - h, 0), *more, (w, y + h, 0), (-w, y + h, 0), color=P.BLUE, fill_opacity=1, stroke_width=0)  # noqa: E731
    for name, on, y, high in (("belt", "hips", 1.5, .1), ("coat", "back", 2.3, .4)):
        g.add(P.Drawings({"side": box(.15, y, high), "front": box(.35, y, high, (.36, y, 0))}), on=on, name=name)
        for n, one in g._staged[name].part._ones.items():
            one.node.key = f"{name} {n}"
    s = P.Scene(fps=24)
    s.add(g)
    back, quarter = math.pi / 2, .5
    s.play(P.Act(g, {1: {"chest turn": quarter - back}, 1.4: {"chest turn": quarter - back}, 2: {"turn": quarter, "chest turn": 0, "right foot turn": back - quarter}, 3: {"right foot turn": 0}}))
    joints = ("hips", "neck", "right shoulder", "left hand", "right hip", "right knee", "right foot", "left foot", "right toe")
    frames, at = played(s, g, tmp_path, pld_ir, *joints)
    for frame, turned in ((24, {"neck": quarter, "right shoulder": quarter, "left hand": quarter}), (48, dict.fromkeys(joints, quarter) | {"right foot": back, "right toe": back}), (72, dict.fromkeys(joints, quarter))):
        for j in joints:
            if frame != 48 or j != "right knee":
                assert np.allclose(at[j][min(frame, len(frames) - 1)], seen_at(j, turned.get(j, back)), atol=4e-3), (j, frame)
    assert np.ptp(at["right foot"][:48], axis=0).max() < 5e-3, "it stands until it steps"
    much = lambda frame, name: {n: float.fromhex(node["properties"]["layer_opacity"][0]) if (node := frames[frame][f"{name} {n}"])["visible"] else 0.0 for n in ("side", "front")}  # noqa: E731
    assert much(33, "coat") == {"side": 0, "front": 1} and much(33, "belt") == {"side": 1, "front": 0} == much(0, "coat")
    assert much(60, "belt") == {"side": 0, "front": 1}
    assert repr(g.pose({"chest turn": .5, "chest": .5})) == "<Pose chest turn 28.65 deg, chest 28.65 deg>"


def test_it_walks_to_where_it_is_turned(pld_ir, tmp_path) -> None:  # noqa: F811
    g = turner()
    s = P.Scene(fps=24)
    s.add(g)
    walk = P.Walk(g, by=4)
    s.play(walk, P.Act(g, {(.45 * walk.seconds, .55 * walk.seconds): {"turn": -math.pi / 2}}))
    frames, at = played(s, g, tmp_path, pld_ir, "hips", "right foot")
    x = at["hips"][:, 0]
    n = len(x)
    assert x[int(.4 * n)] > 1 and x[-1] < x[int(.5 * n)] - 1, "to the right, and back"
    feet = np.abs(np.diff(at["right foot"][: int(.4 * n)], axis=0)).max(1)
    assert np.count_nonzero(feet < 2e-3) > .3 * len(feet), "a foot on the ground stays where it is"


def test_a_turn_is_made_of_the_side() -> None:
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right")
    g.drawn("front", {"hips": (0, 1.5), "knee": (.2, .8)}, turn=0)
    box = lambda wide: P.Rectangle(width=wide, height=1.4, color=P.WHITE, fill_opacity=1, stroke_width=0).move_to((0, 2.1, 0))  # noqa: E731
    g.add(P.Drawings({"side": box(.5), "front": box(.7)}), on="back", name="coat")
    with pytest.raises(ValueError, match="say them before"):
        g.drawn("quarter", {"hips": (0, 1.5)}, turn=.8)
    with pytest.raises(ValueError, match="made of its drawing from the side"):
        P.Rig(joints={n: p for n, p in STANDS.items() if "right" not in n}, chains={"back": CHAINS["back"]}).drawn("front", {"hips": (0, 1.5)}, turn=0)


def test_a_turn_counts_as_much_as_a_figure_is_wide() -> None:
    g = turner()
    c = g._among(True)
    b = c.between[next(iter(c.between))]
    assert 0 < AROUND < 1 and b.view != 0
    assert own_stance(g.skeleton, {}).stands["hips"] == STANDS["hips"]


@pytest.mark.parametrize("far", [True, False])
def test_a_lamp_stays_where_it_is_and_the_paint_goes_round_under_it(far) -> None:
    """A row of buttons on the edge from the side and in the middle from the front. In its own view each drawing has the lamp where it is; where they change places it is farther round
    for the one than for the other by as much as the buttons are, so both are lit alike."""
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right", alive=0)
    rows = [1.0, 1.5, 2.0, 2.5]
    g.mark({f"b{i}": (.25, y) for i, y in enumerate(rows)}, on="chest")
    g.drawn("front", {**{j: side(j, 0) for j in ("hips", "chest", "neck", "head")}, **{f"b{i}": (0, y) for i, y in enumerate(rows)}}, turn=0)
    coat = [(-.4, .7), (.4, .7), (.4, 2.7), (-.4, 2.7)]
    g.add(P.Drawings({n: P.Polygon(*((x, y, 0) for x, y in at), fill_opacity=1, stroke_width=0) for n, at in (("side", coat), ("front", [*coat, (-.4, 1.5)]))}), on="back", name="coat")
    turned = g._found["coat", None, "front"].round
    assert .25 < turned < math.asin(.25 / .4) + .1
    at, ones = (2.0, 1.4, .9), g._staged["coat"].part._ones
    where = lambda n: np.array(now([1.0 * v for v in g._lamp(ones[n][0]._bent.how)(at, far)[0]], "a lamp"), float)  # noqa: E731
    for turn, its in ((math.pi / 2, "side"), (0.0, "front")):
        g.set_pose({"turn": turn})._settle()
        assert np.allclose(where(its), at), its
    g.set_pose({"turn": math.pi / 4})._settle()
    gone = float(now([g._choosers["coat"].share_of(1)], "how far")[0])
    round_ = {n: math.atan2(*(where(n)[[0, 2]] - ([0, 0] if far else [now([g._places[j].node.read("translation", 0) for j in ("hips", "chest", "neck", "head")], "it").mean(), 0]))) for n in ones}
    assert gone == pytest.approx(.5, abs=.01) and round_["side"] - round_["front"] == pytest.approx(turned, abs=1e-3)


def test_what_is_painted_beside_another_throws_its_shadow_from_there() -> None:
    from palladion.core import Group
    from palladion.light import _painted

    root, a, b, c = (Group() for _ in range(4))
    root.add(a, b, c)
    of = lambda: [n for n in sorted((a, b, c), key=lambda n: _painted(root)[id(n)])]  # noqa: E731
    assert of() == [a, b, c]
    a.paint_order = a.beside(b)
    assert of() == [b, a, c]
    c.paint_order = c.beside(a, behind=True)
    assert of() == [b, c, a]


@pytest.mark.parametrize("behind", [False, True])
@pytest.mark.parametrize("said, order", [({}, "abc"), ({"a": (1, 0), "b": (2, 0)}, "cab"), ({"a": (0, 2), "b": (0, 1)}, "cba"), ({"b": (-1, 9)}, "bac")])
def test_those_beside_one_are_among_themselves_as_siblings_are(behind, said, order) -> None:
    from palladion.core import Group
    from palladion.light import _painted

    root, host, holds, *them = (Group() for _ in range(6))
    named = dict(zip("abc", them))
    root.add(host, holds)
    holds.add(named["a"], named["b"])
    root.add(named["c"])
    for n, node in named.items():
        node.paint_order = node.beside(host, behind=behind)
        node.z_index, node.paint_rank = said.get(n, (0, 0))
    at = _painted(root)
    assert "".join(sorted(named, key=lambda n: at[id(named[n])])) == order and all((at[id(n)] < at[id(host)]) is behind for n in them)


def test_a_foot_steps_and_never_goes_into_the_ground(pld_ir, tmp_path) -> None:  # noqa: F811
    g = sitter("sit")
    far = {n: (x + 1.2 * (n in ("knee", "foot", "toe")), y) for n, (x, y) in SEATED.items()}
    g.drawn("far", {**far, "hips": (.4, .8), "chest": (.45, 1.7), "neck": (.5, 2.1), "head": (.57, 2.3)})
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1.0: "far"}, push=0))
    s.play(P.Act(g, {1.0: g.rest}, push=0))
    s.wait(1)
    frames, at = played(s, g, tmp_path, pld_ir, "left foot", "right foot", "left toe", "right toe")
    assert min(at[f"{a} toe"][:, 1].min() for a in ("left", "right")) > -1e-3
    first, second = at["left foot"][:24], at["right foot"][:24]
    assert first[:, 1].max() > .17 and second[:, 1].max() > .17, "each lifts"
    moves = np.abs(np.diff(first[:, 0])) > 5e-3, np.abs(np.diff(second[:, 0])) > 5e-3
    assert np.count_nonzero(moves[0] & moves[1]) < .4 * np.count_nonzero(moves[0] | moves[1]), "one after the other"
    assert np.allclose(at["left foot"][-1], STANDS["right foot"], atol=1e-6)


def test_what_one_stance_says_the_others_say_too() -> None:
    g = sitter("sit", "bend")
    sit, bend = g.pose("sit"), g.pose("bend")
    says = {c for c in sit if isinstance(c[1], str) and c[1] != "soft"}
    assert says == {c for c in bend if isinstance(c[1], str) and c[1] != "soft"} and ("right foot", "reach") in says
    assert g._stances["sit"].rest["right foot"] == SEATED["foot"]


def test_a_foot_is_told_by_its_toes_and_a_knee_by_its_foot() -> None:
    g = P.Rig(joints=STANDS, chains=CHAINS, sides=("leg",), profile="right")
    g.drawn("sit", {"hips": (-.5, .8), "chest": (-.45, 1.7), "toe": (.42, 0)})
    st = g._stances["sit"]
    assert np.allclose(st.rest["right foot"], (.12, .15))
    hip, knee, foot = (np.array(st.rest[f"right {n}"]) for n in ("hip", "knee", "foot"))
    assert np.linalg.norm(knee - hip) == pytest.approx(math.dist(STANDS["right hip"], STANDS["right knee"])) and knee[0] > .5 * (hip + foot)[0]


def test_a_copy_shows_the_drawing_of_how_it_stands_itself(pld_ir, tmp_path) -> None:  # noqa: F811
    g = sitter("sit")
    other = g.copy().shift((3, 0, 0))
    for n, one in other._staged["coat"].part._ones.items():
        one.node.key = f"copy: {n} there"
    s = P.Scene(fps=24)
    s.add(g, other)
    s.play(P.Act(other, {.8: "sit"}), P.Act(g, {.8: {"head": .2}}))
    s.wait(.2)
    last = values(s, tmp_path, pld_ir)[-1]
    assert seen(last, g) == {"stand": 1.0, "sit": 0.0}
    assert last["copy: sit there"]["visible"] and not last["copy: stand there"]["visible"]


# -- the other half that nobody drew --------------------------------------------------------------------------


def both_halves(**patch) -> P.Rig:
    """A figure drawn from the side, its near arm a little behind the far one, and from before; and all that it has on it."""
    g = P.Rig(joints=TURNS | {"left shoulder": (.08, 2.5), "left elbow": (.05, 1.9), "left hand": (.1, 1.4)}, chains=ARMED, sides=("leg", "arm"), profile="right", alive=0)
    g.drawn("front", {j: turned_to(j, 0) for j in (*TURNS, *(j.replace("right", "left") for j in OUT))}, turn=0)
    shape = lambda key, *p: P.Polygon(*((x, y, 0) for x, y in p), color=P.BLUE, fill_opacity=1, stroke_width=0, key=key)  # noqa: E731
    coat = P.Drawings({"side": shape("coat side", (-.2, 1.5), (.25, 1.5), (.3, 2.1), (.1, 2.7), (-.15, 2.7)), "front": shape("coat front", (-.3, 1.5), (.3, 1.5), (.25, 2.7), (-.25, 2.7))})
    g.add(coat, on="back", name="coat")
    coat._given["mirrored"].node.key = "coat mirrored"
    g.add(shape("scarf", (-.1, 2.6), (.4, 2.5), (.1, 2.8)), on="back", name="scarf")
    g.add(shape("hand", (-.05, 1.2), (.15, 1.25), (0, 1.45)), on="right hand", name="glove")
    g.add(shape("patch", (0, 1.6), (.1, 1.6), (.1, 1.7)), on="hips", name="patch", **patch)
    return g


def test_a_figure_has_its_other_half_by_itself(pld_ir, tmp_path) -> None:  # noqa: F811
    """What nobody drew is the picture of the side across: the coat turned over, the near arm, which is the other one now, a little behind, and a hand where the figure has it."""
    g = both_halves(alike=False)
    s = P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {1: {"turn": -math.pi / 2}, 1.5: {"turn": -math.pi / 2}}))
    joints = ("left shoulder", "right shoulder", "left hand", "right hand", "right foot")
    frames, at = played(s, g, tmp_path, pld_ir, *joints)
    first, last = frames[0], frames[-1]
    assert np.allclose(at["left shoulder"][-1], (.02, 2.5), atol=2e-3) and np.allclose(at["right shoulder"][-1], (-.08, 2.5), atol=2e-3)
    for hand in ("left hand", "right hand", "right foot"):
        assert np.allclose(at[hand][-1], at[hand][0] * (-1, 1), atol=2e-3), hand
    drawn = g["coat"]._given
    assert [*drawn] == ["side", "front", "mirrored"]
    assert far(outline(first, drawn["side"]) * (-1, 1), dense(outline(last, drawn["mirrored"]))) < .02
    assert first["patch"]["visible"] and not last["patch"]["visible"]


def stripe(key: str, up: float = 0.0, **kw) -> P.Polygon:
    return P.Polygon((-.1, 1.6 + up, 0), (.2, 1.6 + up, 0), (.1, 1.75 + up, 0), color=P.BLUE, fill_opacity=1, stroke_width=0, key=key, **kw)


@pytest.mark.filterwarnings("ignore:.*too far from each other")
def test_any_number_of_parts_without_a_name_lie_on_the_back_and_go_from_it_again() -> None:
    """The second had the first one's name; and what was taken off stayed on."""
    g, (a, b, c) = both_halves(), (stripe(k, .3 * i) for i, k in enumerate("abc"))
    n = len(g.submobjects)
    g.add(a, on="back").add(b, c, on="back")
    assert len(g.submobjects) == n + 3 and all(any(m is part for m in g.get_family()) for part in (a, b, c))
    other = g.copy()
    g.remove(b)
    assert len(g.submobjects) == n + 2 and not any(m is b for m in g.get_family())
    other.remove(other._from_one[-3][0])  # its own of `a`
    assert len(other.submobjects) == n + 2


CHANGES = {"painted": lambda s, g, m: m.set_color(P.RED), "painted in a play": lambda s, g, m: s.play(m.animate(run_time=.2).set_color(P.RED)),
           "painted after all was": lambda s, g, m: s.play(P.Sequential(g.animate(run_time=.1).set_color(P.GREEN), m.animate(run_time=.1).set_color(P.RED))),
           "hidden": lambda s, g, m: setattr(m, "visible", False), "faded": lambda s, g, m: s.play(P.FadeOut(m, run_time=.2))}


@pytest.mark.filterwarnings("ignore:.*too far from each other")
@pytest.mark.parametrize("how", CHANGES)
def test_what_is_done_to_a_part_later_is_done_to_its_other_half(how, pld_ir, tmp_path) -> None:  # noqa: F811
    """A scarf that was red from the one side was blue again from the other."""
    g, scarf, red, s = both_halves(), stripe("a"), stripe("red").set_color(P.RED), P.Scene(fps=10)
    s.add(g.add(scarf, on="back"), red)
    g._from_one[-1][1]._given["mirrored"].node.key = "a mirrored"
    CHANGES[how](s, g, scarf)
    s.play(P.Act(g, {.3: {"turn": -math.pi / 2}}))
    last = values(s, tmp_path, pld_ir)[-1]
    colours = [np.array([float.fromhex(v) for v in last[k]["properties"]["fill_color"]]) for k in ("a mirrored", "red")]
    assert last["a mirrored"]["visible"] == ("painted" in how) and np.allclose(*colours, atol=1e-6) == ("painted" in how)


@pytest.mark.parametrize("turn", (1.57, -1.57, 0.0))
def test_a_shoe_stays_flat_from_whichever_side_it_is_seen(turn) -> None:
    """The shin leans over it as he goes down; how short a foot is past the ankle, against the shin, doesn't count."""
    leg = {"hips": (0, 2.6), "chest": (0, 3.6), "hip": (0, 2.5), "knee": (.03, 1.4), "foot": (0, .24), "toe": (.38, .07)}
    g = P.Rig(joints=leg, chains={"back": "hips chest", "leg": "hips hip knee foot toe"}, sides=("leg",), profile="right")
    sides = {f"{a} {n}": leg[n] for a in ("left", "right") for n in ("hip", "knee", "foot", "toe")} | {n: leg[n] for n in ("hips", "chest")}
    g.drawn("front", {n: ((.15 if "left" in n else -.15) if n not in ("hips", "chest") else 0, y) for n, (_, y) in sides.items()}, turn=0)
    g.drawn("other", {n: (-x, y) for n, (x, y) in sides.items()}, turn=-1.57)
    for a in ("right", "left"):
        shoe = lambda way, at=0: P.Polygon(*((at + way * x, y, 0) for x, y in ((-.1, .3), (.08, .3), (.5, .06), (.5, 0), (-.1, 0))), fill_opacity=1, stroke_width=0)  # noqa: E731
        front = P.Polygon(*(((.15 if a == "left" else -.15) + x, y, 0) for x, y in ((-.08, .3), (.08, .3), (.12, 0), (-.12, 0))), fill_opacity=1, stroke_width=0)
        g.add(P.Drawings({"side": shoe(1), "front": front, "other": shoe(-1)}), on=f"{a} leg", name=f"{a} shoe")
    g.set_pose({"turn": turn, "hips": {"shift": (0, -.8)}})
    seen = {0.0: "front", 1.57: "side", -1.57: "other"}[turn]
    for a in ("right", "left"):
        points = np.asarray(g[f"{a} shoe"].part._ones[seen].get_all_points() if hasattr(g[f"{a} shoe"], "part") else g._staged[f"{a} shoe"].part._ones[seen].get_all_points())[:, :2]
        assert abs(points[:, 1].min()) < .02 and np.sum(points[:, 1] < .02) >= 3, points
