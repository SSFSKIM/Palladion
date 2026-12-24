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
