"""A line after a play, said of what is drawn as one picture and of what it casts: a layer, a shadow, a glow, a blur, a
shader, a part that waits. What it says holds from there on, as the same said before the film holds from its start."""

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP, Do
from palladion.animation.tests.golden import Evaluated, _hex, paint_key

SHADOW = P.Shadow(blur=.3, offset=(.1, -.2))


def seen(ev, frame) -> list:
    """What `frame` draws, from the back to the front: where, its paint, the blur of the picture it is painted with, and
    how much of all that the pictures it is in let through."""
    at, kids, out = ev.frames[frame], {}, []
    for k, n in enumerate(ev.nodes):
        kids.setdefault(n["parent"], []).append((k, n))

    def walk(parent, through):
        shown = [(k, n, at[str(n["id"])]) for k, n in kids.get(parent, ()) if at.get(str(n["id"]), {}).get("visible")]
        for k, n, e in sorted(shown, key=lambda x: paint_key(x[2])):
            p = {key: _hex(v) for key, v in e["properties"].items()}
            own = through * float(p["layer_opacity"][0])
            if n["kind"]["type"] == "Path2D":
                alpha = own * float.fromhex(e["opacity"])
                fill, stroke = alpha * p["fill_opacity"][0], alpha * p["stroke_opacity"][0] * (p["stroke_width"][0] > 0)
                soft = next((c for _, c in kids.get(k, ()) if c["type_name"] == "SoftPicture"), None)
                blur = (0, 0)
                if soft is not None:  # which says it in the coordinates of what it is a picture of
                    of = _hex(at[str(ev.nodes[soft["kind"]["value"]["source"]]["id"])]["world"])
                    sizes = np.linalg.norm(of[:2]), np.linalg.norm(of[4:6])
                    blur = _hex(at[str(soft["id"])]["properties"]["blur_sigma"]) * sizes
                points = ev.points_of(e) if e.get("geometry", {}).get("kind") in ("Path", "PathResource") else np.zeros((0, 3))
                box = (*points[:, :2].min(0), *points[:, :2].max(0)) if len(points) else _hex(e["world"])[[0, 1, 4, 5]]
                if fill > 1e-9 or stroke > 1e-9:
                    if n["type_name"] == "Morph":  # a shape drawn anew, whose paint is its ends'
                        fill, stroke, p["fill_color"] = 0, 0, np.zeros(3)
                    out.append((n["type_name"] == "Cast", *box, fill, stroke, *(p["fill_color"] * (fill > 1e-9)), *blur, n["blend"]))
                continue
            walk(k, own)

    walk(0, 1.0)
    return out


def same(one, other) -> None:
    assert [x[0] for x in one] == [x[0] for x in other]
    for x, y in zip(one, other):
        n = slice(1, None) if x[5] or x[6] else slice(1, 5)
        np.testing.assert_allclose(x[n], y[n], atol=1e-6)


def card(**kw):
    return P.RoundedRectangle(corner_radius=.2, width=2, height=1, fill_color="#1c2740", fill_opacity=1, stroke_width=0, **kw)


KINDS = {
    "card": card, "with a shadow": lambda: card(shadow=SHADOW), "with a glow": lambda: card(glow=P.Glow(white=.5)),
    "blurred": lambda: card().set_blur(.2),
    "layer": lambda: P.Layer(P.Square(1, fill_opacity=1), P.Circle(.5, fill_opacity=1).shift(.4 * RIGHT)),
    "layer with all": lambda: P.Layer(P.Square(1, fill_opacity=1), card().shift(UP), opacity=.8, shadow=True, glow=P.BLUE),
}
EDITS = {
    "a shadow": ("set_shadow",), "another shadow": ("set_shadow", dict(strength=.5, offset=(-.2, -.1))),
    "no shadow": ("set_shadow", False), "a glow": ("set_glow", P.RED), "less glow": ("set_glow", dict(strength=.4)),
    "no glow": ("set_glow", False), "a blur": ("set_blur", .3), "no blur": ("set_blur", 0),
    "opacity": ("set_opacity", .4), "fade": ("fade", .5), "shift": ("shift", UP), "rotate": ("rotate", .7),
    "scale": ("scale", 2), "stretch": ("stretch", 2, 0), "color": ("set_color", P.GREEN), "behind": ("set_order", "back"),
    "in front": ("set_order", "front"), "z_index": ("set_z_index", 3), "another outline": (
        "set_points_as_corners", [LEFT, RIGHT, UP, LEFT]),
}


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("edit", EDITS)
def test_an_edit_of_a_picture_at_a_line_is_what_it_is_before_the_film(kind, edit, pld_ir, tmp_path):
    if edit == "another outline" and kind.startswith("layer"):
        pytest.skip("it has none")
    films, (name, *args) = [], EDITS[edit]
    kwargs = args.pop() if args and isinstance(args[-1], dict) else {}
    for when in ("before", "line", "play"):
        s = P.Scene(fps=10)
        s.add(P.Square(3, key="under", fill_opacity=1), x := KINDS[kind](), over := P.Square(.3, key="over", fill_opacity=1))
        if when == "before":
            getattr(x, name)(*args, **kwargs)
        s.wait(.2)
        if when == "line":
            getattr(x, name)(*args, **kwargs)
        down = over.animate(run_time=.1).shift(DOWN)
        s.play(P.Sequential(Do(getattr(x, name), *args, **kwargs), down) if when == "play" else down)
        s.wait(.1)
        films.append(Evaluated(pld_ir.exe, s, tmp_path, when))
    before, *late = films
    for film in late:
        for f in (2, 3):
            same(seen(film, f), seen(before, f))


def film(pld_ir, tmp_path, s, name="film"):
    return Evaluated(pld_ir.exe, s, tmp_path, name)


def names(ev, frame) -> list:
    """What `frame` draws from the back to the front, by key; a shadow, a glow or a blur by its object's in brackets."""
    at, kids, out = ev.frames[frame], {}, []
    for k, n in enumerate(ev.nodes):
        kids.setdefault(n["parent"], []).append((k, n))

    def key(n):
        return n.get("key") or n["type_name"]

    def walk(parent):
        shown = [(k, n, at[str(n["id"])]) for k, n in kids.get(parent, ()) if at.get(str(n["id"]), {}).get("visible")]
        for k, n, e in sorted(shown, key=lambda x: paint_key(x[2])):
            soft = next((c for _, c in kids.get(k, ()) if c["type_name"] == "SoftPicture"), None)
            if soft is not None:
                out.append(f"({key(ev.nodes[soft['kind']['value']['source']])})")
            elif n["kind"]["type"] == "Path2D":
                out.append(key(n))
            walk(k)

    walk(0)
    return out


def test_what_a_layer_is_cut_by_and_what_throws_a_shadow_hold_for_the_whole_film(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    layer, shape, ball = P.Layer(P.Square(fill_opacity=1), clip=P.Circle()), P.Circle(.2), P.Sphere()
    s.add(layer, ball)
    s.wait(.1)
    marks = P.VGroup(P.Square(), P.Dot())
    for line in (lambda: layer.set_clip(shape), lambda: layer.set_mask(marks), lambda: layer.set_clip(None),
                 lambda: s.play(Do(layer.set_mask, shape)), lambda: layer.animate.set_clip(shape)):
        with pytest.raises(NotImplementedError, match="its (clip|mask) does not change to another object"):
            line()
    with pytest.raises(NotImplementedError, match="throws a shadow holds for the whole film"):
        ball.casts_shadows = False
    assert ball.casts_shadows and layer.clip is not shape and layer.mask is None
    s.add(shape, marks)  # they are nobody's clip or mask
    s.wait(.1)
    assert {"Circle", "Square", "Dot"} <= set(names(film(pld_ir, tmp_path, s), 1))


def test_a_number_of_a_shadow_follows_a_value_from_its_line_on(pld_ir, tmp_path):
    films = []
    for late in (False, True):
        s, t = P.Scene(fps=10), P.ValueTracker(.1)
        s.add(x := P.Square(key="x", fill_opacity=1, shadow=[SHADOW]), t)
        for _ in range(late):
            s.wait(.1)
        x.set_shadow(blur=t.value)
        for _ in range(not late):
            s.wait(.1)
        s.play(t.animate(run_time=.2, rate_func=P.linear).set_value(.5), x.animate(run_time=.2).shift(UP))
        s.wait(.1)
        films.append(film(pld_ir, tmp_path, s, f"film{late}"))
    before, line = films
    assert [seen(line, f)[0][10] for f in range(1, 4)] == pytest.approx([.1, .3, .5])
    for f in (1, 2, 3):
        same(seen(line, f), seen(before, f))


def test_a_shadowed_object_with_an_order_of_its_own_turns_into_another(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    card = P.Square(key="card", fill_opacity=1).set_shadow().set_z_index(5)
    s.add(card, P.Dot(key="dot").set_z_index(3))
    s.play(P.Transform(card, P.Circle(fill_opacity=1), run_time=.2))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert [[n in ("dot", "(dot)") for n in names(ev, f)] for f in range(3)] == [[True, *[False] * (len(names(ev, f)) - 1)]
                                                                                  for f in range(3)]


def test_a_group_of_shadowed_objects_takes_an_order_after_it_turned_into_another(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    g = P.VGroup(P.Square(fill_opacity=1).set_shadow(), P.Circle(fill_opacity=1, glow=True))
    s.add(g, P.Dot(key="dot"))
    s.play(P.Transform(g, P.VGroup(P.Circle(), P.Square()).shift(RIGHT), run_time=.1))
    g.set_z_index(1)
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert names(ev, 0)[-1] == "dot" and names(ev, 1)[0] == "dot"


def test_nothing_lies_between_shadowed_members_that_turn_into_another(pld_ir, tmp_path, recwarn):
    s = P.Scene(fps=10)
    g = P.VGroup(P.Square(fill_opacity=1).set_shadow(), P.Circle(fill_opacity=1).set_shadow())
    s.add(g)
    s.play(P.ReplacementTransform(g, P.VGroup(P.Circle(), P.Square()), run_time=.1))
    s.wait(.1)
    film(pld_ir, tmp_path, s)
    assert not [str(w.message) for w in recwarn if "Order" in type(w.message).__name__ or "Apart" in type(w.message).__name__]


def test_a_layers_own_shadow_is_not_outside_it(recwarn):
    s = P.Scene()
    s.add(P.Layer(P.Square().set_z_index(-1), P.Dot(), shadow=True))
    s.wait(1)
    s.to_wire()
    assert not [str(w.message) for w in recwarn if "Order" in type(w.message).__name__]


def test_what_comes_on_behind_brings_its_shadow_behind_too(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    s.add(P.Square(key="wall", fill_opacity=1))
    card = P.Square(key="card", fill_opacity=1).set_order("back").set_shadow()
    s.play(P.FadeIn(card, run_time=.2))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert names(ev, 1) == names(ev, 2) == ["(card)", "(card)", "card", "wall"]
