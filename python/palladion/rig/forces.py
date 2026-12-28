"""What a pose says of how hard a hand works where it is put: `{"right hand": {"at": crate, "pushes": .8}}`, `pulls` and `lifts`; and how much of what a body does for its hands and feet
by itself there is, `"answers"` (`answering`)."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Callable

import numpy as np

from .skeleton import Skeleton

ANSWERS = "answers"
MUCH = ANSWERS, "much"
#: How hard a hand works: away from the body where it is, below 0 towards it; and by ways in the figure's own picture.
WORKS = "works", "works x", "works y"
#: The words for it, and what each says of the first of those.
FORCES = {"pushes": 1.0, "pulls": -1.0, "lifts": 0.0}
#: That what it works against gives way at the pose, by how much.
GIVES = "gives"
#: That a pose leaves a part of the body to that, `{"hips": None}`: it is at rest where nothing else moves it, and not told to be there.
LEFT = "left"


def is_said(c) -> bool:
    """Whether a control of this name is an author's word and not what comes of it."""
    return c[0] == ANSWERS and (c[1] == "much" or c[1][0] == "stands" or c[1][1] in (*WORKS, GIVES, LEFT))


def is_answer(c) -> bool:
    return c[0] == ANSWERS and not is_said(c)


def amount(v) -> float:
    """How much of its answers there is, where a figure or an act says it."""
    if isinstance(v, bool) or not isinstance(v, (int, float, np.integer, np.floating)) or not 0 <= v < float("inf"):
        raise TypeError(f"answers=: how much a body does by itself for its hands and feet is a number, 0 nothing, 1 as people do, not {v!r}")
    return float(v)


def works(name: str, says: dict, s: Skeleton, number: Callable) -> dict:
    """The controls of how hard a hand works, taken out of what a pose says of it."""
    out = dict.fromkeys(((ANSWERS, (name, w)) for w in WORKS), 0.0) if any(w in says for w in FORCES) else {}
    if GIVES in says:
        v = says.pop(GIVES)
        out[ANSWERS, (name, GIVES)] = float(v) if isinstance(v, bool) else number(name, v)
    for word, way in FORCES.items():
        if word not in says:
            continue
        v = says.pop(word)
        if v is None or isinstance(v, bool):
            v = float(bool(v))
        if isinstance(v, (int, float, np.integer, np.floating)):
            if word == "lifts":
                out[ANSWERS, (name, "works y")] += number(name, v)
            else:
                out[ANSWERS, (name, "works")] += way * number(name, v)
            continue
        ways = {"up": (0.0, 1.0), "down": (0.0, -1.0)} | ({"forward": (float(s.profile), 0.0), "back": (-float(s.profile), 0.0)} if s.profile else {"out": (float(s.side[name]), 0.0), "in": (-float(s.side[name]), 0.0)})
        if isinstance(v, str):
            v = {v: 1.0}
        if isinstance(v, Mapping):
            if odd := [k for k in v if k not in ways]:
                raise ValueError(f"{name!r}: `{word}` is how hard it works there, 1 as hard as it can, or one of {', '.join(map(repr, ways))}, several with how much of each, or (x, y), not {odd[0]!r}")
            v = [sum(number(name, m) * ways[k][i] for k, m in v.items()) for i in (0, 1)]
        if not isinstance(v, (list, tuple, np.ndarray)) or np.shape(v) not in ((2,), (3,)):
            raise ValueError(f"{name!r}: `{word}`={v!r} is neither how hard it works there, 1 as hard as it can, nor a way in the picture, (x, y), as long as it is hard")
        for k, x in zip(("works x", "works y"), v):
            out[ANSWERS, (name, k)] += number(name, x)
    return out


__all__ = ["ANSWERS", "FORCES", "GIVES", "LEFT", "MUCH", "WORKS", "amount", "is_answer", "is_said", "works"]
