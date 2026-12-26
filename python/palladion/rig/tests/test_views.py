"""What a drawing has as one view of a head, beside itself: made from the finished head, thrown away with it, and never written into the drawing (`rig.view`)."""

from __future__ import annotations

import hashlib
import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.parts import outlines
from palladion.rig.reads import now

from .test_builds import HAIR, SWAY, build, bust, painted
from .test_figure import values
from .test_meets import apart, head, outline, ring, seen, within
from .test_turnaround import view

# -- one drawing -----------------------------------------------------------------------------------------------------------------------------------------------------------

#: Heads of one drawing, as an author makes them, in a text of its own: a package says at which line each thing was made.
ONE = '''
import math
import numpy as np
import palladion as P

EYES = {"right": ((-.35, .1), (.36, .3)), "left": ((.35, .1), (.36, .3))}
BROWS = {s: [(k * x, y) for x, y in ((-.62, .36), (-.48, .46), (-.32, .5), (-.22, .48), (-.14, .44))] for s, k in (("right", 1), ("left", -1))}
skull = lambda **kw: P.Ellipse(width=2, height=2.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0, **kw)
cap = lambda: P.Polygon(*((r * w * math.cos(a), r * h * math.sin(a), 0) for r, w, h, s in ((1, 1.2, 1.5, 1), (1, .84, .96, -1)) for a in np.linspace(.1, math.pi - .1, 24)[::s]), fill_color="#5a3020", fill_opacity=1, stroke_width=0)
lined = lambda: P.VMobject(fill_color="#eab38a", fill_opacity=1, stroke_width=3).set_points_smoothly([(math.cos(a) * (1.12 if abs(a) < .2 else 1), 1.3 * math.sin(a), 0) for a in np.linspace(0, 2 * math.pi, 41)])
front = lambda *more, art=skull, **kw: P.Face(art(), *more, eyes=EYES, brows=BROWS, mouth=[(-.2, -.45), (0, -.48), (.2, -.45)], view=0, **kw)
side = lambda: P.Face(lined(), eyes={"right": ((.72, .1), (.09, .3))}, brows={"right": [(.56, .36), (.62, .46), (.70, .5), (.76, .48), (.80, .44)]}, mouth=[(.62, -.45), (.70, -.48), (.80, -.46)], view=1.57)
coat = lambda: P.Polygon((-.3, -.7, 0), (-.3, -1.6, 0), (-1.6, -2, 0), (-1.6, -2.8, 0), (1.6, -2.8, 0), (1.6, -2, 0), (.3, -1.6, 0), (.3, -.7, 0), fill_color="#c08058", fill_opacity=1, stroke_width=0)


def quarter():
    f = front()  # its places as they are seen from before, and it drawn from there
    return P.Face(skull(), eyes={s: ((x + .3, y), (w * .9, h)) for s, ((x, y), (w, h)) in EYES.items()}, brows={s: [(x + .3, y) for x, y in b] for s, b in BROWS.items()}, mouth=[(.1, -.45), (.3, -.48), (.48, -.45)], view=.4)


HEADS = {"front": front, "quarter": quarter, "side": side, "hair": lambda: front().add(cap(), over=1.3, loose=P.Spring(2.4, .3)), "coat": lambda: front(coat(), collar=(0, -1.45)),
         "alight": lambda: front().set_light(P.Lamp((3, 2)), P.Lamp(direction=(-1, 1, .5), strength=.4)),
         "behind": lambda: P.Face(skull(), round=((0, 0), 2, 2.6), view=3.14)}


def film(kind, of_views):
    f, s = HEADS[kind](), P.Scene(fps=20)
    h = P.Head(f, mirrored=False) if of_views else f
    s.add(h)
    s.play(h.animate(run_time=.3).set("happy", turn=h.get_pose()["face", ("number", "turn")] + .2, mouth={"oh": .6}))
    return s, h
'''

#: Of each the bytes it had before a drawing was anything beside itself (46bbd6e9cd), as a `Face` and as a `Head` of that alone: how many, and what they say (`told`).
BYTES = {}


def film(kind: str, of_views: bool) -> tuple:
    names = {"__name__": "film"}
    exec(compile(ONE, "film.py", "exec"), names)
    return names["film"](kind, of_views)


def told(top) -> str:
    """What draws it, to a millionth: a last digit is another on another machine."""
    out, stack = hashlib.md5(), [top.node]
    number = lambda v: out.update((np.round(np.asarray(v, float), 6) + 0.0).tobytes())  # noqa: E731
    while stack:
        n = stack.pop()
        stack += n.children
        out.update(f"{type(n).__name__} {len(n.children)}".encode())
        if terms := n.__dict__.get("terms"):
            out.update(np.asarray(n.verbs, np.uint8).tobytes() + np.asarray(n.pieces, np.uint32).tobytes())
            for m, by in terms:
                number(m)
                number(now([1.0 * v for v in by], "a head"))
    return out.hexdigest()


@pytest.mark.parametrize("of_views", [False, True])
@pytest.mark.parametrize("kind", ["front", "quarter", "side", "hair", "coat", "alight", "behind"])
def test_one_drawing_keeps_its_bytes(kind, of_views) -> None:
    s, h = film(kind, of_views)
    assert (len(s.to_wire()), told(h)) == BYTES[kind, of_views]
