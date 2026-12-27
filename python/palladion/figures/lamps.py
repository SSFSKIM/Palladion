"""A lamp placed from where a face looks (`Figure.lamp`).

What makes a face read is how light goes over it, and that hangs on the way it looks more than on where the camera stands. With a lamp some 45 degrees
to one side of its front and above it, both eyes are lit, the nose throws a small shadow and the further cheek goes darker; on the camera's side of
that front, the lit cheek is the one that is seen. So a lamp is said by the face, and stands there by numbers that a script needn't look for."""

from __future__ import annotations

import math

import numpy as np

from palladion.core.nodes import Light

from .turns import unit
from .words import Goal

SIDE, ABOVE = math.pi / 4, math.radians(35)
SIDES = {"left": 1.0, "right": -1.0}


def lamp(figure, view, illuminance, side, above, away, size, color, looks_at, of, casts_shadows):
    from palladion.mobject.handle import Mobject

    middle, way, tall = face(figure, of)
    if looks_at is not None:
        way = _place(looks_at) - middle
    front = _round(way)
    if front is None:  # it looks straight up or down: its body has a front
        front = _round(figure._stands_at()[0] @ (0.0, -1.0, 0.0)) or 0.0
    if isinstance(view, str):
        if view not in SIDES:
            raise ValueError(f"lamp: {view!r} is no side of a face: its own left or right, or the camera, `girl.lamp(scene.camera)`, or a place or a thing of the scene, a window")
        to = SIDES[view]
    else:
        seen = _round(_place(view) - middle)
        off = 0.0 if seen is None else math.remainder(seen - front, 2 * math.pi)
        to = SIDES["left"] if off > 1e-3 else SIDES["right"]  # who looks into the camera is lit from the picture's left, as pictures mostly are
    a, up = front + to * float(side), float(above)
    away = tall if away is None else float(away)
    size = (.42 * tall, .42 * tall) if size is None else (float(size),) * 2 if np.ndim(size) == 0 else tuple(map(float, size))
    light = Light(kind="rectangle", size=size, color=color, casts_shadows=casts_shadows)
    light.translation = tuple(float(v) for v in middle + away * np.array([math.cos(up) * math.cos(a), math.cos(up) * math.sin(a), math.sin(up)]))
    return Mobject(light.aim(tuple(map(float, middle)), illuminance=illuminance))


def face(figure, of: str = "head") -> tuple:
    """The middle of a figure's face, or of a part, the way it looks, and how tall the figure is as it stands at rest, in the scene at this line."""
    F, (A, b) = figure.plain, figure._stands_at()
    bone, M = figure._goes_with(of)
    S = figure._state_now()
    M = (S.matrix(bone) @ M)[0]
    middle = sum(F.eye(S, s) for s in SIDES)[0] / 2 if of == "head" and F.sees else M[:3, 3]
    low, high = F.size
    return A @ middle + b, unit(A @ M[:3, :3] @ (0.0, -1.0, 0.0)), float(np.linalg.norm(A[:, 2]) * max(np.asarray(high, float) - low))


def _place(at) -> np.ndarray:
    """Where a camera, a thing or a point is at this line of the script."""
    from palladion.rig.reads import now
    from palladion.three_d.camera import Camera

    from .stage import goal_now

    return np.asarray(now(at.at, "where the camera stands") if isinstance(at, Camera) else goal_now(Goal(at)), float)


def _round(way) -> float | None:
    """Which way that is, seen from above, or None for one that goes up or down."""
    x, y, z = map(float, way)
    return math.atan2(y, x) if math.hypot(x, y) > .15 * math.hypot(x, y, z) else None
