"""The pictures of a `_scene_loop` golden's reads (C3 V5, `goldens/replaced_source.json`): per
play, per read, the members Manim draws. Shared by the generator (which refuses to write a
remedy that draws otherwise than the case it stands for) and the tests (which compare the
build's frames with them). Imports only numpy, so it runs under the pinned venv and in a test.
"""

from __future__ import annotations

import base64

import numpy as np


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def reads(run: dict) -> list:
    """Per read of a play, its members' `(points, style, present)`."""
    pts = run["points"]
    if isinstance(pts, dict):  # {"per_read": ...}
        rows = [[decode(m) for m in r] for r in pts["per_read"]]
    else:
        per_member = [[decode(f) for f in p] if isinstance(p, list) else list(decode(p)) for p in pts]
        rows = [list(r) for r in zip(*per_member, strict=True)]
    style = run["style"]
    styles = [decode(s) for s in style["per_read"]] if "per_read" in style else list(decode(style))
    return [list(zip(r, s, p, strict=True)) for r, s, p in zip(rows, styles, run["present"], strict=True)]


def shows(style) -> bool:
    """Whether a member's paint draws anything: a fill with alpha, or a stroke with alpha and width."""
    return style[3] > 0 or (style[7] > 0 and style[8] > 0)


def picture(members) -> list:
    """`(points, style)` of each member on the scene whose paint shows, in a fixed order (by its
    points' centre, then its point count)."""
    shown = [(np.asarray(p, dtype=float), np.asarray(s, dtype=float)) for p, s, on in members
             if on and len(p) and shows(s)]
    return sorted(shown, key=lambda m: (*np.round(m[0].mean(axis=0), 6), len(m[0])))


def pictures(case: dict) -> list:
    """Every read's picture, play after play."""
    return [picture(r) for run in case["runs"] for r in reads(run)]


def same(a: list, b: list, tol: float = 1e-9) -> bool:
    """Whether two pictures draw the same members: points and style within `tol`."""
    return len(a) == len(b) and all(
        p.shape == q.shape and np.allclose(p, q, rtol=0, atol=tol) and np.allclose(s, t, rtol=0, atol=tol)
        for (p, s), (q, t) in zip(a, b, strict=True))
