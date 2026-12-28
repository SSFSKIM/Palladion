"""The light in a figure's eyes: on each a small bright spot, where its lamps mirror themselves in the clear front of the eye.

Of a real lamp that mirror image is often under a lid, on the white or nowhere, and then a face looks asleep. So film lights the eyes apart, and a
drawn figure has its spot painted. Here it is a disc on the eye's front, put where the lamps before the figure would show themselves to the camera
(halfway between the two, each lamp counted by the light it gives there), and held inside the iris, lower as the lids come down. It is a white
thing on which the lamps shine, times `Figure.eye_light`, so it is dark where they don't reach, in the shade of a wall as well; a small part of it is there
wherever they are, for the lid's own shade. Everything here is an expression of
where eyes, camera and lamps are: worked out when the scene is compiled, true at every moment."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import Surface, lighting
from palladion.core.nodes import Camera, Light, Node
from palladion.ir import schema_fb as fb

WITHIN = .235  # the sine of how far from the middle of the iris it goes, where a card says nothing of that (`glint_out` of its [eyes])
SOFT = (.78, 1.0), (.92, .24), (1.07, .09), (1.25, .03)  # it is discs in each other, how large and how solid: a hard edge reads as paint
STRONG = .45  # how bright it is by itself, for a white thing on which all the lamps shine


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _unit(a):
    size = X.sqrt(_dot(a, a) + 1e-12)
    return [v / size for v in a]


def _disc() -> tuple:
    n = 28
    a = np.arange(n) / n * 2 * np.pi
    P = np.concatenate([[[0, 0, 0]], np.stack([np.cos(a), np.sin(a), 0 * a], 1)])
    i = np.arange(n)
    return P.reshape(-1), np.stack([0 * i, 1 + i, 1 + (i + 1) % n], 1).reshape(-1).astype(np.uint32), np.zeros(0)


def _given(lamp: Light, at) -> tuple:
    """The lux that a lamp gives a thing at a place which faces it, and the way to it; of light from all round no way."""
    color = [lamp.read("color", k) for k in range(3)]
    bright = .2126 * color[0] + .7152 * color[1] + .0722 * color[2]
    if lamp.light_kind in (fb.LightKind.Directional, fb.LightKind.Rectangle):
        z = _unit([lamp.read_world(i) for i in (8, 9, 10)])
        if lamp.light_kind == fb.LightKind.Directional:
            return bright * lamp.read("illuminance", 0), z
        to = [lamp.read_world(12 + k) - at[k] for k in range(3)]
        far, way = _dot(to, to) + 1e-6, _unit(to)
        return bright * lamp.read("power", 0) * X.maximum(_dot(z, way), 0.0) / (np.pi * far), way
    return bright * lamp.read("illuminance", 0), None


def settle(core) -> None:
    """Puts them on the eyes of the figures of a scene, for one compile."""
    order = lighting.preorder(core.root)
    figures = [f for n, _ in order if n.KIND == fb.NodeKind.Rig and (f := getattr(n, "_figure", lambda: None)()) is not None and f._glinting()]
    if not figures:
        return
    among: list[Node] = [*(n for n, _ in order), *core.lamps_beside(order)]
    camera = next((n for n in among if isinstance(n, Camera)), None)
    lamps = [n for n in among if isinstance(n, Light) and n.light_kind != fb.LightKind.Fill]
    if camera is None or not lamps:
        return
    for f in figures:
        bone, front, size = f.plain.card.eyes["glint"]
        within = float(f.plain.card.eyes.get("glint_out", WITHIN))
        if (told := f.eye_light.node).parent is None:
            core.enroll(told)
            core.root.add(told)
        up = [f._part("head").node.read_world(i) for i in (8, 9, 10)]
        for side in ("left", "right"):
            eye = f._part(f.plain.card.side(bone, side)).node
            at, axes = [eye.read_world(i) for i in (12, 13, 14)], [_unit([eye.read_world(4 * a + i) for i in range(3)]) for a in range(3)]
            v = _unit([camera.read_world(12 + k) - at[k] for k in range(3)])
            lux, light, way = 0.0, [0.0] * 3, [1e-4 * x for x in v]
            for lamp in lamps:
                E, to = _given(lamp, at)
                lux = lux + E
                light = [a + E * lamp.read("color", k) for k, a in enumerate(light)]
                if to is not None:  # one behind the figure shows nothing of itself here
                    way = [a + E * X.maximum(_dot(to, v) + .25, 0.0) * b for a, b in zip(way, to)]
            half = _unit([a + b for a, b in zip(v, _unit(way))])
            x, z = _dot(half, axes[0]), _dot(half, axes[2])  # what of it lies across the gaze, which goes along -y
            held = within / X.sqrt(within * within + x * x + z * z + 1e-9)
            low = X.minimum(X.maximum(-_dot(_unit(up), axes[1]), -.55), 0.0)  # how far down it looks from its head
            x, z = x * held, z * held * (1 + 1.3 * low) + .32 * low
            y = -X.sqrt(X.maximum(1 - x * x - z * z, .1))
            w = X.sqrt(2 * (1 + z) + 1e-9)  # from +z to where it lies
            for n, (large, solid) in enumerate(SOFT):
                spot = Surface(mesh=_disc(), double_sided=True, casts_shadows=False, key="glint" if not n else f"glint/{n}")
                spot.translation = tuple(front * (1 - .002 * n) * c for c in (x, y, z))
                spot.rotation = -y / w, x / w, 0.0, w / 2
                spot.scale, spot.opacity = (size * large,) * 3, solid
                spot.base_color, spot.roughness = (X.minimum(told.read("value", 0), 1.0),) * 3, 1.0
                spot.emission = tuple(STRONG / np.pi * told.read("value", 0) * (.5 * lux + .5 * c) for c in light)  # as warm as they are, by half
                eye.add(spot)


__all__ = ["settle"]
