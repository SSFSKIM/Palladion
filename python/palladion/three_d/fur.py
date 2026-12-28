"""`Fur`: strands that are grown on a surface by a few words: a coat, a head of hair, grass, moss, the pile of a carpet, the down
of a peach (C5; `three_d/strands.py` has what they are)."""

from __future__ import annotations

import inspect
import math

import numpy as np

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import stepping
from palladion.mobject.values import fold, is_expr
from palladion.paint.images import ImagePaint
from palladion.paint.videos import VideoPaint
from palladion.theme.colors import color as _color

from .images import _place
from .strands import MOST, Strands, _across, _surfaces

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())


def _refuse(message: str, fix: str):
    raise DiagnosticError("LINES_INVALID", message, *call_site(), fix=fix)


class Fur(Strands):
    """What grows on a surface: `P.Fur(fox, many=300_000, length=.02, lean=65*P.DEGREES, comb=(0, 1, -.3))` a coat, `P.Fur(ground,
    many=400_000, length=.25, radius=.0012, bend=40*P.DEGREES, uneven=.5)` a meadow. `on` is a mesh, a solid, a surface or a group of
    them, as it stands now; the strands are then a thing of their own, `P.Group(fox, coat)` moves both.

    How it grows is said by numbers, lengths in units of the scene:

    - `many` strands, evenly over the surface, where `where` lets them: a share from 0 to 1 of how densely they stand.
    - `length`; `uneven`, from 0 to 1, by how much shorter some of them are than others.
    - `radius`, half of how thick each is at its root; it thins to its tip. `blunt=True`: it doesn't, as what is cut or shorn.
    - `lean`, the angle from straight up at the root, 0, to lying along the surface, 90*P.DEGREES; `bend`, by how much more it has
      gone over at the tip; `droop`, how much its own weight pulls it down: 0 a bristle, 1 long hair.
    - `comb`, which way it leans along the surface: a way of the scene, as (0, 0, -1) for down. None: each its own way.
      `messy`, from 0 to 1, by how much each goes its own way beside that.
    - `clump`, from 0 to 1, how far the strands of a tuft go together towards its tip, and `tufts`, how many of these there are.
    - `curls`, how often each goes round on its way, and `curl`, how wide that is.
    - `color`, at the root, and `tip_color`; `varied`, from 0 to 1, by how much they are darker and paler one by one.

    `where`, `length`, `lean`, `comb`, `color` and `tip_color` may each differ from place to place: a function of the roots, n by 3,
    that gives n numbers, ways or colours; on one `Mesh` also an array with one for each vertex, or, laid by the mesh's `uvs`, a
    `P.ImagePaint`: the colour of a painted skin becomes that of its coat so, and a grey picture says where and how long.

    `points`: how many each strand is made of, as many as its bends need unless said. `seed` makes another of its kind. The
    rest is `P.Strands`': `roughness`, `specular`, `scale_tilt`, `opacity`, `motion_blur`, `casts_shadows`."""

    def __init__(self, on, many: int = 100_000, length=.02, radius: float = .00004, *, where=None, uneven: float = .25, blunt: bool = False,
                 lean=0.0, bend: float = 0.0, droop: float = 0.0, comb=None, messy: float = .15, clump: float = 0.0, tufts: int | None = None,
                 curls: float = 0.0, curl: float | None = None, color=None, tip_color=None, varied: float = .1, points: int | None = None,
                 seed: int = 0, **of_strands):
        if isinstance(many, bool) or not isinstance(many, (int, np.integer)) or many < 1:
            _refuse(f"Fur(many={many!r}): how many strands, a whole number from 1", "A carpet of a square metre has about 200,000 that show.")
        shares = dict(uneven=uneven, messy=messy, clump=clump, varied=varied, droop=droop)
        for name, v in {**shares, "bend": bend, "curls": curls, "radius": radius, **({} if curl is None else {"curl": curl})}.items():
            if isinstance(v, bool) or is_expr(v) or not isinstance(v, (int, float, np.number)) or not math.isfinite(v) or name in shares and not 0 <= v <= 1:
                _refuse(f"Fur({name}={v!r}): {'a number from 0 to 1' if name in shares else 'a number'}, the same for all of them",
                        "length, lean, comb, where and the colours may differ from place to place.")
        turned = abs(bend) + 1.2 * droop + 2 * math.pi * abs(curls)
        k = int(points) if points is not None else int(np.clip(math.ceil(turned / .35) + 3, 4, 24))
        if k < 2 or many * k > MOST:
            _refuse(f"Fur(many={many}): of {k} points each that is {many * k}, and at most {MOST} can be", "Have fewer and thicker ones: from afar "
                    "nobody tells, and near by a picture shows a part of them; or state points=, 4 for what hardly bends.")
        rng = np.random.default_rng(seed)
        skin = _Skin(on)
        root, normal, told = skin.places(int(many), None if where is None else lambda t: _told(where, "where", t, 1), rng)
        n = len(root)
        size = _told(length, "length", told, 1) * (1 - uneven * rng.random(n) ** 1.5)
        if not size.max() > 0 or size.min() < 0:
            _refuse(f"Fur(length=...): it goes from {size.min():g} to {size.max():g}", "It is above 0 in units of the scene, and 0 where none is to be seen.")
        over = _told(lean, "lean", told, 1)
        # Along the surface: the way that it is combed, and each its own.
        own = rng.normal(size=(n, 3))
        side = _along(own, normal)
        if comb is not None:
            way = _along(_told(comb, "comb", told, 3), normal, side)
            side = _along(way + messy * 1.5 * side, normal, way)
        over = over + messy * .35 * rng.normal(size=n)
        t = np.linspace(0, 1, k)
        step = size / (k - 1)
        at = np.empty((n, k, 3))
        at[:, 0] = root
        for i in range(1, k):
            s = (i - .5) / (k - 1)
            a = np.clip(over + bend * s, -1.5, 1.5)[:, None]
            way = np.cos(a) * normal + np.sin(a) * side
            if droop:
                way = way + (3 * droop * s) * np.array([0, 0, -1.0])
                way += normal * np.maximum(.04 * np.linalg.norm(way, axis=1) - (way * normal).sum(1), 0)[:, None]  # not into what it grows on
                long = np.linalg.norm(way, axis=1, keepdims=True)
                way = np.where(long > 1e-6, way / long.clip(1e-6), normal)  # where the two undo each other
            at[:, i] = at[:, i - 1] + way * step[:, None]
        if clump:
            from scipy.spatial import cKDTree

            lead = rng.choice(n, min(n, int(tufts or max(n // 40, 1))), replace=False)
            of = lead[cKDTree(root[lead]).query(root)[1]]
            pull = (clump * t ** 1.2)[None, :, None]
            shape = at - root[:, None]
            at = root[:, None] + shape * (1 - pull) + (at[of] - root[:, None]) * pull * (size / size[of].clip(1e-12))[:, None, None].clip(max=1.0)
        if curls:
            wide = (.06 * size if curl is None else np.full(n, float(curl))) * (.7 + .6 * rng.random(n))
            axis = at[:, -1] - at[:, 0]
            u = _along(own, axis / np.linalg.norm(axis, axis=1, keepdims=True).clip(1e-12))
            v = np.cross(axis, u)
            v /= np.linalg.norm(v, axis=1, keepdims=True).clip(1e-12)
            phase = 2 * math.pi * (curls * t[None] * (.9 + .2 * rng.random((n, 1))) + rng.random((n, 1)))
            grown = (wide[:, None] * np.minimum(3 * t, 1)[None])[..., None]
            at[:, 1:] += (grown * (np.cos(phase)[..., None] * u[:, None] + np.sin(phase)[..., None] * v[:, None]))[:, 1:]
        thin = np.ones(k) if blunt else np.maximum(1 - t ** 2, .06)
        base, tip = (None if c is None else _told(c, name, told, 3) for c, name in ((color, "color"), (tip_color, "tip_color")))
        if varied and base is not None:
            by = np.exp(varied * rng.normal(size=(n, 1)))
            base, tip = (None if c is None else np.clip(c * by, 0, 1) for c in (base, tip))
        super().__init__(at, float(radius) * np.broadcast_to(thin, (n, k)), color if base is None else base, tip_color=tip, ground=on, shuffled=True, **of_strands)


class _Skin:
    """What they grow on: its triangles, and of one mesh what its vertices say."""

    def __init__(self, on):
        held = _surfaces(on)
        if not held:
            _refuse(f"Fur({on!r}): it holds no mesh, no solid and no surface", "Give what they are to grow on.")
        self.tris = np.concatenate([at[corners] for _, at, corners, _ in held])
        self.node, _, corners, _ = held[0]
        self.corners = corners if len(held) == 1 and self.node.mesh is not None else None
        self.tris[~np.isfinite(self.tris).all((1, 2))] = 0
        across = _across(self.tris)
        self.area = np.linalg.norm(across, axis=1)
        if not self.area.sum() > 0:
            _refuse(f"Fur({on!r}): it has no area", "Give what they grow on as it is when they are made.")
        self.normals = across / self.area.clip(1e-300)[:, None]

    def places(self, many: int, share, rng) -> tuple:
        """So many places on it, in no order and evenly spread, by `share` of how densely: where, the normals there, and what tells the rest (`_told`)."""
        roots, normals, whose, inside, when = [], [], [], [], []
        need, tries = many, 0
        while need > 0:
            # Evenly: one on each of as many equal pieces of a way that goes through all of it and is nowhere twice.
            n = max(need, 64) if share is None else max(2 * need, 4096)
            u = (np.arange(n) + rng.random(n)) / n
            tri, b = self._along(u, rng)
            at = np.einsum("nk,nkx->nx", b, self.tris[tri])
            if share is not None:
                held = rng.random(len(at)) < share(_Told(self, at, tri, b))
                at, tri, b, u = at[held], tri[held], b[held], u[held]
            roots.append(at), normals.append(self.normals[tri]), whose.append(tri), inside.append(b), when.append(u)
            need, tries = need - len(at), tries + 1
            if tries > 200:
                _refuse("Fur(where=...): it lets nearly none of them grow", "It is a share from 0 to 1 at each place, 1 where they stand densest.")
        # The first of them are far from one another on that way, whatever part of all they are: its places by their number read backwards.
        order = np.argsort(np.concatenate(when), kind="stable")
        order = order[np.argsort(_backwards(len(order)), kind="stable")][:many]
        at, normal, tri, b = (np.concatenate(a)[order] for a in (roots, normals, whose, inside))
        return at, normal, _Told(self, at, tri, b)

    def _along(self, u: np.ndarray, rng) -> tuple:
        """Places on it by how far they are, 0 to 1 of its area, along a way through it: near one another there, they are near on it. Their triangles, and where
        in them they lie by their corners. From triangle to triangle it goes by the bits of where their middles are, and in each by its halves and theirs."""
        mid, whole = self.tris.mean(1), self.area.sum()
        low = mid.min(0)
        cell = ((mid - low) / max((mid - low).max(), 1e-300) * 1023).astype(np.int64)
        code = sum((cell[:, k] >> bit & 1) << 3 * bit + k for k in range(3) for bit in range(10))
        along = np.argsort(code, kind="stable")
        upto = np.cumsum(self.area[along]) / whole
        place = np.searchsorted(upto, u, side="right").clip(max=len(along) - 1)
        tri = along[place]
        share = self.area[tri] / whole
        left = ((u - np.where(place > 0, upto[place - 1], 0)) / np.maximum(share, 1e-300)).clip(0, 1 - 1e-12)
        across = np.stack([np.linalg.norm(self.tris[:, (k + 1) % 3] - self.tris[:, (k + 2) % 3], axis=1) for k in range(3)], 1)
        top = across.argmax(1)[tri]  # the corner that its longest side lies across from
        corner = np.eye(3)
        a, m, b = corner[(top + 1) % 3], corner[top], corner[(top + 2) % 3]
        for _ in range(max(math.ceil(math.log2(4 * len(u) * float(self.area.max() / whole) + 1)), 0)):
            late = left >= .5
            a, m, b = np.where(late[:, None], m, a), (a + b) / 2, np.where(late[:, None], b, m)
            left = 2 * left - late
        r, w = np.sqrt(rng.random(len(u)))[:, None], rng.random(len(u))[:, None]
        return tri, (1 - r) * a + r * (1 - w) * m + r * w * b


def _backwards(n: int) -> np.ndarray:
    """The numbers from 0 to n - 1, each by its bits from the last to the first."""
    i, out = np.arange(n, dtype=np.int64), np.zeros(n, np.int64)
    for _ in range(max(n - 1, 1).bit_length()):
        out, i = out << 1 | i & 1, i >> 1
    return out


class _Told:
    def __init__(self, skin: _Skin, at, tri, inside):
        self.skin, self.at, self.tri, self.inside = skin, at, tri, inside

    def of_vertices(self, a: np.ndarray) -> np.ndarray:
        return np.einsum("nk,nkx->nx", self.inside, a.reshape(len(a), -1)[self.skin.corners[self.tri]])

    def vertices(self) -> int:
        return 0 if self.skin.corners is None else self.skin.node.mesh[0].size // 3


def _told(value, name: str, told: _Told, wide: int) -> np.ndarray:
    """What `value` says at each root: n numbers, or n by 3."""
    n = len(told.at)
    kind = {1: "a number", 3: "a way, three numbers" if name == "comb" else "a colour"}[wide]
    takes = f"{kind}, a function of the roots' places (n by 3) that gives one for each, one for each vertex of the mesh they grow on, or a P.ImagePaint on its uvs"
    if isinstance(value, ImagePaint):
        node = told.skin.node
        if not told.vertices() or getattr(node, "uvs", None) is None:
            _refuse(f"Fur({name}={value!r}): a picture lies by the uvs of one mesh, and what they grow on has none", "Give a P.Mesh(..., uvs=...), or a function of the places.")
        uv = told.of_vertices(np.asarray(node.uvs, float).reshape(-1, 2))
        out = _seen(value, name, uv)
        return out[:, :3] if wide == 3 else out[:, :3] @ np.array([.2126, .7152, .0722])
    if callable(value):
        try:
            inspect.signature(value).bind(told.at)
        except TypeError:
            _refuse(f"Fur({name}={value!r}): a function of the places alone", "It is given all of them at once, n by 3, and gives n of what it says.")
        a = np.asarray(value(told.at.copy()), float)
        if a.shape not in ((n,) if wide == 1 else (n, wide), () if wide == 1 else (wide,)):
            _refuse(f"Fur({name}=...): the function gives {' by '.join(map(str, a.shape)) or 'one number'} for {n} places", f"It gives {n}" + (" by 3." if wide == 3 else " numbers."))
    else:
        if wide == 3 and name != "comb" and not isinstance(value, np.ndarray):
            c = np.array(_color(value), object)[:3]
            if any(map(is_expr, c)):
                _refuse(f"Fur({name}={value!r}): it follows a value", "Give a colour, and animate it: coat.animate.set_color(...).")
            return np.broadcast_to(c.astype(float), (n, 3))
        v = fold(value)
        try:
            if is_expr(v) or isinstance(v, bool):
                raise TypeError
            a = np.asarray(v, float)
        except (TypeError, ValueError):
            _refuse(f"Fur({name}={value!r}): what it is at each place", f"Give {takes}.")
        many = told.vertices()
        if many and a.shape == ((many,) if wide == 1 else (many, wide)):
            a = told.of_vertices(a)
            a = a[:, 0] if wide == 1 else a
    if a.shape not in ((), (n,)) if wide == 1 else a.shape not in ((3,), (n, 3)):
        _refuse(f"Fur({name}=<{' by '.join(map(str, a.shape))}>): {takes}", "One for all of them, or as many as said.")
    if not np.isfinite(a).all():
        _refuse(f"Fur({name}=...): a value of it is no finite number", f"Give {takes}.")
    if wide == 3 and name != "comb" and (a.min() < 0 or a.max() > 1):
        _refuse(f"Fur({name}=...): it goes from {a.min():g} to {a.max():g}, and a colour's numbers are from 0 to 1", "A picture's bytes are divided by 255.")
    return np.broadcast_to(a, (n,) if wide == 1 else (n, 3))


def _seen(image: ImagePaint, name: str, uv: np.ndarray) -> np.ndarray:
    """What a picture has at places u and v of what wears it, from 0 to 1 as it is written: laid there as a surface has it (`images._node`)."""
    flat = {"width= or height=": image.sized == "units", "at=": image.at is not None, "across=": image.across is not None, "color=": image.color is not None}
    scale, offset, angle, spread, pixelated = _place(image)
    moves = isinstance(image, VideoPaint) or any(map(is_expr, map(fold, (*scale, *offset, angle))))
    if moves or any(flat.values()):
        _refuse(f"Fur({name}={image!r}): " + ("it changes as the scene plays" if moves else f"it has {' and '.join(k for k, v in flat.items() if v)}, which is for a flat shape"),
                "What they grow by is a picture that stands still, laid by the mesh's uvs, by repeat=, offset= and angle= where it has them.")
    n, o, turn = np.array(scale, float), np.array(offset, float), float(angle)
    at = uv
    if turn:  # about the middle
        c, s = math.cos(turn), math.sin(turn)
        at = (uv - .5) @ np.array([[c, -s], [s, c]]) + .5
    at = at / n - o
    a = image.pixels.astype(float) / (255 if image.pixels.dtype == np.uint8 else 65535 if image.pixels.dtype == np.uint16 else 1)
    a = a.reshape(*a.shape[:2], -1)
    high, wide = a.shape[:2]
    how = [s or ("repeat" if turn or m != 1 or by else "pad") for s, m, by in zip(spread, n, o, strict=True)]

    def on(i, many, how):
        if how == "pad":
            return i.clip(0, many - 1)
        i = i % (2 * many if how == "reflect" else many)
        return np.minimum(i, 2 * many - 1 - i) if how == "reflect" else i

    x, y = at[:, 0] * wide - .5, (1 - at[:, 1]) * high - .5
    if pixelated:
        x, y = np.round(x), np.round(y)
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    f, g = (x - i)[:, None], (y - j)[:, None]
    at = lambda q, p: a[on(q, high, how[1]), on(p, wide, how[0])]  # noqa: E731
    return np.clip((at(j, i) * (1 - f) + at(j, i + 1) * f) * (1 - g) + (at(j + 1, i) * (1 - f) + at(j + 1, i + 1) * f) * g, 0, 1)


def _along(way: np.ndarray, normal: np.ndarray, other: np.ndarray | None = None) -> np.ndarray:
    """The part of `way` along the surface, of unit length; where that is nothing `other`, or any."""
    way = np.broadcast_to(way, normal.shape)
    out = way - normal * (way * normal).sum(1, keepdims=True)
    long = np.linalg.norm(out, axis=1, keepdims=True)
    if other is None:
        some = np.where(np.abs(normal[:, :1]) < .8, [[1.0, 0, 0]], [[0, 1.0, 0]])
        other = np.cross(normal, some)
        other /= np.linalg.norm(other, axis=1, keepdims=True)
    return np.where(long > 1e-9 * np.linalg.norm(way, axis=1, keepdims=True).clip(1e-12), out / long.clip(1e-300), other)


__all__ = ["Fur"]
