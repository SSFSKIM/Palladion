"""How far a head goes round that is one drawing.

The drawing lies on a rounded form, and what the form turns away from us folds under what is before it. Of an ear that goes behind the cheek that is right.
But where much of a face has turned away its outline crosses itself, the hair beside it comes away from it, and what is behind the head shows between them. So
there is a farthest turn and a farthest nod: nearly all of the face is still the side that we see, and the middle of each of its eyes is well on it. What a pose asks for beyond
that is taken as far as there, and said (`TurnWarning`); a value that it follows, and a gaze, go no farther either."""

from __future__ import annotations

import math
import warnings
import weakref
from bisect import bisect_left
from typing import Mapping

import numpy as np

from palladion import expr as X
from palladion.expr import call_site

from .light import covered
from .misses import ReachWarning

#: How much of what is drawn of a face may be turned away from us.
AWAY = .04
#: How far from its own edge the middle of an eye is at least, as an angle: nearer than that an eye is a crumpled line.
EYE = .12
#: The turns and nods that are tried, from where it was drawn: no neck nods farther than these. And in how many squares across the face is looked at.
TRIED, ACROSS = (np.arange(.05, 1.401, .025), np.arange(.05, .651, .025)), 64


class TurnWarning(ReachWarning):
    """A head is told to turn or to nod farther than its drawing goes."""


#: What was found, by the form of a head, which its copies share, and how many drawings lie on it.
_KNOWN: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def limits(face) -> tuple[tuple[float, float], tuple[float, float]]:
    """The least and the greatest turn, and nod, of a `Face`, from the front."""
    known = _KNOWN.setdefault(face.form, {})
    if face._laid_on not in known:
        known[face._laid_on] = _found(face)
    return known[face._laid_on]


def _found(face) -> tuple:
    how, (yaw, pitch) = face._on_skin, face.form.view
    p = _of_face(face)
    way = face._ways[how][0]
    slopes, out = way.slopes(p), []
    eyes = np.array([face._middle[n][:3] for n in face._middle if n.endswith("eye") and n in face._in_sight and not face.form.side]).reshape(-1, 3)
    for k, at in enumerate((yaw, pitch)):
        def torn(by: float, k=k, at=at) -> bool:
            c, s = math.cos(at + by + math.copysign(EYE, by)), math.sin(at + by + math.copysign(EYE, by))
            if (eyes[:, 2] * c < eyes[:, k] * s).any():
                return True
            j = np.eye(2) + slopes @ way.moved(*face._pose(how, (0.0, by, 0.0) if k else (by, 0.0, 0.0), (0.0, 0.0))[0])
            return bool((j[:, 0, 0] * j[:, 1, 1] - j[:, 0, 1] * j[:, 1, 0] < 0).mean() > AWAY)

        tried = [0.0, *TRIED[k].tolist()]
        out.append(tuple(round(at + to * tried[max(bisect_left(tried, True, key=lambda by, to=to: torn(to * by)) - 1, 0)], 3) for to in (-1.0, 1.0)))
    return out[0], out[1]


def _of_face(face) -> np.ndarray:
    """Places all over the face as it is drawn; of one with nothing drawn of it, all over its form."""
    form = face.form
    (x, y), (a, b, _) = form.centre, form.radii
    u, v = np.meshgrid(*[(np.arange(ACROSS) + .5) / ACROSS * 2 - 1] * 2)
    p = np.stack([x + 1.2 * a * u, y - 1.2 * b * v], -1).reshape(-1, 2)
    p = p[_painted(face, (x - 1.2 * a, y - 1.2 * b, x + 1.2 * a, y + 1.2 * b)) & face._is_head(p)]
    return p if len(p) > ACROSS else np.stack([x + .98 * a * u, y + .98 * b * v], -1).reshape(-1, 2)[(u ** 2 + v ** 4 < 1).ravel()]


def _painted(face, box: tuple) -> np.ndarray:
    """Which of the squares the drawing of the face itself fills, from the top row on."""
    plain = lambda h: not isinstance(o := h.node.base("fill_opacity"), X.Expr) and o > 0  # noqa: E731
    them = [(shape.verbs, shape.points) for (over, behind, _), art in face._art.items() if over == 1 and not behind for h, shape, *_ in art if plain(h)]
    return covered(them, box, (ACROSS, ACROSS)).ravel() > .5 if them else np.zeros(ACROSS * ACROSS, bool)


def kept(face, asked: Mapping[str, float]) -> dict[str, float]:
    """Of the turn and the nod that are asked for, those that go too far, each as far as it goes."""
    out = {}
    for n, (least, most) in zip(("turn", "nod"), face._goes_to()):
        if n in asked and not least - 1e-6 <= asked[n] <= most + 1e-6:
            out[n] = min(max(asked[n], least), most)
    return out


def warn(figure, face, found: list[tuple[Mapping, Mapping]]) -> None:
    """Says it of all that one act or one line asks: `found`, what was asked and where that is held, for each pose."""
    said, to = [], dict(zip(("turn", "nod"), face._goes_to()))
    for asked, held in found:
        said += [f"{n!r} to {asked[n]:.2f} stops at {v:.2f}" for n, v in held.items()]
    goes = " and ".join(f"{n!r} goes from {to[n][0]:.2f} to {to[n][1]:.2f}" for n in dict.fromkeys(n for _, held in found for n in held))
    who = repr(face) if figure is face else f"the head of {figure!r}"
    drawn = f"; it is drawn at {face.form.view[0]:.2f}" if hasattr(face, "form") else ""
    warnings.warn_explicit(TurnWarning(
        f"{who}: {'; '.join(dict.fromkeys(said))}. Past that its drawing would tear: its {goes}. Both count from the front, 0 is at us, however the head is drawn{drawn}. "
        "To turn it farther give it another drawing, from that side: `P.Head(front, quarter, side)`"), TurnWarning, *call_site())


__all__ = ["TurnWarning", "kept", "limits", "warn"]
