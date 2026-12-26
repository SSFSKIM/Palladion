"""Where a lamp stands to be seen in a thing as in a mirror (`Lamp.mirror_in`): the light that leaves it meets the thing at a
point and goes on to the camera. A flat face has its middle and the way it faces; any other thing is asked for at a point."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import Camera, Surface, lighting
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import at_line
from palladion.mobject.frame import add, mul
from palladion.mobject.handle import Mobject
from palladion.mobject.values import as_point, is_expr, point
from palladion.rig import reads


def _dot(a, b):
    return add(add(mul(a[0], b[0]), mul(a[1], b[1])), mul(a[2], b[2]))


def _unit(v) -> list:
    size = _dot(v, v)
    size = X.sqrt(size) if is_expr(size) else size ** .5
    return [c / size for c in v]


class _Now(lighting._Start):
    """What a node's properties are at this line of the script, after the plays before it."""

    def __init__(self, what: str):
        super().__init__()
        self.what = what

    def component(self, node, prop: int, k: int) -> np.float64:
        v = node.base(node.property_names()[prop])
        try:
            return np.float64(reads.now(v[k] if isinstance(v, tuple) else v, self.what))
        except NotImplementedError as e:
            raise _unknown(str(e)) from None


def _unknown(why: str) -> DiagnosticError:
    """What only the film knows: for a lamp on the scene it is then taken from there (`at_line`)."""
    return DiagnosticError("PLAY_READ_UNKNOWN", f"mirror_in: {why}", *X.call_site(),
                           fix="`lamp.always.mirror_in(...)` puts the lamp there, and keeps it there.")


def _numbers(what: str, node) -> np.ndarray:
    """Where a node stands at this line: 4 x 4 numbers."""
    now, m = lighting._Start() if at_line.script() is None else _Now(what), np.eye(4)
    try:
        while node is not None:
            m, node = now.placed(node) @ m, node.parent
        return m
    except (lighting._Unknown, RecursionError):
        raise ValueError(f"mirror_in: {what} follows a value, and the lamp is put there once: `lamp.always.mirror_in(...)` keeps it "
                         "there") from None


def camera_node(camera) -> Camera:
    """The camera it is to be seen by: the one given, or that of the scene made last."""
    from palladion.three_d.camera import Camera as Handle
    from palladion.timeline import scene as scenes

    if camera is None:
        scene = next((s for ref in reversed(scenes._made) if (s := ref()) is not None), None)
        if scene is None:
            raise ValueError("mirror_in: a lamp is seen in a thing by a camera, and there is no scene yet: make it before, or give camera=")
        stated = next((n for n, _ in lighting.preorder(scene.core.root) if isinstance(n, Camera)), None)
        if stated is not None and scene.__dict__.get("_camera_handle") is None:
            return stated
        camera = scene.camera
    if not isinstance(camera, Handle):
        raise TypeError(f"mirror_in: camera= is a `P.Camera`, as `scene.camera`, not {camera!r}")
    camera._posed = True  # what it is asked for is a place in the world
    return camera.node


def _eye(node, how: str) -> list:
    if how != "numbers":
        return [node.read_world(k, captured=how == "captured") for k in (12, 13, 14)]
    handle = node.__dict__.get("_palladion_camera")
    try:
        at = _numbers("the camera", node)[:3, 3]
        return [float(v) for v in (at if handle is None else handle._before(at))]
    except (DiagnosticError, lighting._Unknown):  # a play has moved it, or it goes by a moment of the script
        raise _unknown("where the camera is at this line, only the film knows.") from None


def _stood(thing):
    """`thing` as it stands at this line."""
    state = at_line.script()
    return thing if state is None else state.copy_for(thing, "mirror_in")


def _its_node(thing, now, node):
    """The node of `thing` that `node` is in `now`, which stands for it."""
    return node if now is thing else next(real for (real, *_), (shown, *_) in zip(_faces(thing), _faces(now), strict=True) if shown is node)


def _faces(thing) -> list:
    """The meshes of what `thing` draws, each with its node, in that node's own coordinates: points, triangles, normals."""
    out = []
    for m in thing.get_family():
        stack = [m.node] if m.node is not None else []
        while stack:
            n = stack.pop()
            stack.extend(n.children)
            if not isinstance(n, Surface) or any(n is x[0] for x in out):
                continue
            if n.mesh is not None:
                points, sides = (np.asarray(a).reshape(-1, 3) for a in n.mesh[:2])
                normals = np.asarray(n.mesh[2]).reshape(-1, 3) if len(n.mesh) > 2 and n.mesh[2] is not None and n.mesh[2].size else None
            else:
                try:
                    points, sides = lighting._grid(n, 48)
                except (lighting._Unknown, RecursionError):
                    raise NotImplementedError(f"mirror_in: the shape of {thing!r} follows a value, so where it faces is known only as the film "
                                              "plays") from None
                normals = None
            out.append((n, points.astype(float), sides.astype(int), normals))
    if not out:
        raise TypeError(f"mirror_in: a lamp is seen in a solid, and {thing!r} has no surface")
    return out


def _flat(thing) -> tuple | None:
    """The node of a thing that is one flat face, its middle and the way it faces."""
    faces = _faces(thing)
    if len(faces) > 1:
        return None
    (node, p, sides, _), = faces
    a, b, c = (p[sides[:, k]] for k in range(3))
    cross = np.cross(b - a, c - a)
    area = np.linalg.norm(cross, axis=1)
    big = cross[area.argmax()] / area.max()
    if np.abs((p - p.mean(0)) @ big).max() > 1e-4 * np.abs(p - p.mean(0)).max():
        return None
    return node, ((a + b + c) / 3 * area[:, None]).sum(0) / area.sum(), big


def _where(thing, now, at) -> tuple:
    """The node of `now`, `thing` as it stands, that the way from its middle through the point `at` leaves last, where, and which
    way it faces there."""
    middle = np.asarray(thing.get_center(), float)
    way = np.asarray(as_point(at, "mirror_in: at="), float) - middle
    if not np.linalg.norm(way) > 0:
        raise ValueError(f"mirror_in: at= is a point of the scene on {thing!r}, as `at=ball.get_zenith()`, and not its middle")
    best = None
    for n, p, sides, normals in _faces(now):
        W = _numbers(repr(thing), n)
        q = p @ W[:3, :3].T + W[:3, 3]
        a, b, c = (q[sides[:, k]] for k in range(3))
        u, v = b - a, c - a  # Moeller and Trumbore
        h = np.cross(way, v)
        det = (u * h).sum(1)
        with np.errstate(all="ignore"):
            s = middle - a
            x = (s * h).sum(1) / det
            k = np.cross(s, u)
            y = (k @ way) / det
            t = (v * k).sum(1) / det
            hit = np.flatnonzero((np.abs(det) > 1e-14) & (x >= -1e-9) & (y >= -1e-9) & (x + y <= 1 + 1e-9) & (t > 1e-9))
        if not len(hit):
            continue
        i = hit[t[hit].argmax()]
        if best is None or t[i] > best[0]:
            share = np.array((1 - x[i] - y[i], x[i], y[i]))
            of = p[sides[i]]
            facing = np.cross(of[1] - of[0], of[2] - of[0]) if normals is None else share @ normals[sides[i]]
            best = t[i], n, share @ of, facing / np.linalg.norm(facing)
    if best is None:
        raise ValueError(f"mirror_in: the way from the middle of {thing!r} through at={tuple(np.round(np.asarray(at, float), 3))} meets none of it")
    return best[1:]


def seen_in(thing: Mobject, at, camera, how: str) -> tuple[list, list]:
    """The point of `thing` that a lamp is seen in, and the way from there to the lamp. `how`: in "numbers", as it stands at this
    line; "live", at every moment; "captured", as a play begins."""
    thing, camera = (None if x is None else vars(x).get("_real", x) if isinstance(x, Mobject) else x for x in (thing, camera))
    if not isinstance(thing, Mobject):
        raise TypeError(f"mirror_in: a lamp is seen in a solid, `lamp.mirror_in(box, at=box.get_zenith())`, not in {thing!r}")
    node = camera_node(camera)
    now = thing if at is None and how != "numbers" else _stood(thing)
    found = _where(thing, now, at) if at is not None else _flat(now)
    if found is None:
        raise ValueError(f"mirror_in: {thing!r} is no flat face, and shows a lamp elsewhere at each of its points: say which, "
                         "`lamp.mirror_in(ball, at=ball.get_zenith())`. A polyhedron has its faces by number, `body.faces[3]`")
    n, p, facing = found
    if how == "numbers":
        w = [float(v) for v in _numbers(repr(thing), n).T.ravel()]
    else:
        n = _its_node(thing, now, n)
        w = [n.read_world(k, captured=how == "captured") for k in range(16)]
    p, facing = [float(v) for v in p], [float(v) for v in facing]
    turned = lambda v: [_dot(v, (w[k], w[4 + k], w[8 + k])) for k in range(3)]  # noqa: E731
    spot = [add(v, w[12 + k]) for k, v in enumerate(turned(p))]
    out = _unit(turned(facing))
    to_eye = _unit([add(e, mul(-1.0, s)) for e, s in zip(_eye(node, how), spot, strict=True)])
    faces = _dot(out, to_eye)
    if not is_expr(faces) and faces < 1e-3 and not (n.double_sided and at is None):
        raise ValueError(f"mirror_in: the camera does not see that side of {thing!r}: say another point of it, at=")
    twice = mul(2.0, faces)
    return point(spot), [add(mul(twice, a), mul(-1.0, b)) for a, b in zip(out, to_eye, strict=True)]
