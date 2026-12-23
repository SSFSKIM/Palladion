"""Manim's 3D camera calls in the author's own numbers: what `scene.set_camera_orientation(phi=75*DEGREES)` is told to write
instead (`missing.py` has the same without numbers, for a call that cannot be converted)."""

from __future__ import annotations

import math

_KEPT = ("phi", "theta", "gamma", "zoom", "focal_distance", "frame_center")


def _angle(v: float) -> str:
    return f"{round(math.degrees(v), 6):g}*DEGREES"


def _view(phi=None, theta=None, gamma=None, zoom=None, focal_distance=None, frame_center=None) -> tuple[str, str]:
    """The keywords of `scene.camera.set(...)` for a view of Manim's, and what it leaves out."""
    out = []
    if frame_center is not None:
        out.append("look_at=(" + ", ".join(f"{float(c):g}" for c in frame_center) + ")")
    if zoom is not None:  # as large in the picture: nearer
        out.append(f"distance={20 / float(zoom):.4g}")
    if theta is not None:
        out.append(f"azimuth={_angle(float(theta))}")
    if phi is not None:
        out.append(f"elevation={_angle(math.pi / 2 - float(phi))}")
    left = [n for n, v in (("gamma", gamma), ("focal_distance", focal_distance)) if v]
    return ", ".join(out), (f" ({' and '.join(left)} has no counterpart: the camera stands upright, and `fov=` says how strong "
                            "its perspective is)" if left else "")


def set_camera_orientation(scene, *args, **kwargs) -> str:
    given = {**dict(zip(_KEPT, args)), **kwargs}
    held = scene.__dict__.get("_camera_handle")
    if held is None or not held._posed:  # Manim's camera looks straight down until it is told
        given = {"phi": 0.0, "theta": -math.pi / 2, **{k: v for k, v in given.items() if v is not None}}
    view, left = _view(**given)
    return f"write `scene.camera.set({view})`{left}"


def move_camera(scene, *args, added_anims=(), run_time=None, rate_func=None, **kwargs) -> str:
    said = ([] if run_time is None else [f"run_time={float(run_time):g}"]) + (
        [] if rate_func is None else [f"rate_func={rate_func.__name__}"])
    timing = f"({', '.join(said)})" if said else ""
    view, left = _view(**dict(zip(_KEPT, args)), **kwargs)
    more = ", and the added animations beside it in the same play" if added_anims else ""
    return f"write `scene.play(scene.camera.animate{timing}.set({view}))`{more}{left}"


def begin_ambient_camera_rotation(scene, rate=0.02, about="theta") -> str:
    if about not in ("theta", "phi"):
        raise ValueError
    turn = "orbit({})" if about == "theta" else "orbit(elevation={})"
    rate = float(rate) * (1 if about == "theta" else -1)
    return (f"write `scene.play(scene.camera.animate(run_time=5, rate_func=linear).{turn.format(f'{5 * rate:g}')})` in place of a "
            f"`wait(5)`, which turns it by {rate:g} a second; other animations go in the same play")


CONVERTED = {f.__name__: f for f in (set_camera_orientation, move_camera, begin_ambient_camera_rotation)}


def form(scene, name: str, args: tuple, kwargs: dict) -> str | None:
    """What to write instead of `scene.<name>(*args, **kwargs)`, or None where the call cannot be converted."""
    try:
        return CONVERTED[name](scene, *args, **kwargs)
    except Exception:  # noqa: BLE001 -- a value that changes, or a call Manim would refuse too: the plain words serve
        return None


__all__ = ["CONVERTED", "form"]
