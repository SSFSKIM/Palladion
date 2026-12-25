"""Materials for things made by script alone: wood, worn paint and brass as pictures worked out with numpy."""
import numpy as np

import palladion as P


def noise(high, wide, cells, seed, octaves=5):
    """Clouds between 0 and 1 that repeat across, `cells` (up, across) to the picture."""
    rng, out, total = np.random.default_rng(seed), np.zeros((high, wide)), 0
    for k in range(octaves):
        m, n = cells[0] * 2**k, cells[1] * 2**k
        g = rng.random((m + 1, n))
        y, x = np.linspace(0, m, high, endpoint=False), np.linspace(0, n, wide, endpoint=False)
        i, j = y.astype(int), x.astype(int)
        f, t = (y - i)[:, None], (x - j)[None]
        f, t = f * f * (3 - 2 * f), t * t * (3 - 2 * t)
        a, b = g[i][:, j % n], g[i][:, (j + 1) % n]
        c, d = g[i + 1][:, j % n], g[i + 1][:, (j + 1) % n]
        out += .5**k * ((a * (1 - t) + b * t) * (1 - f) + (c * (1 - t) + d * t) * f)
        total += .5**k
    return out / total


def picture(rgb):
    return np.dstack([np.clip(rgb, 0, 1) * 255, np.full(rgb.shape[:2], 255)]).astype(np.uint8)


def mixed(t, *colours):
    """A colour for each number between 0 and 1, along a row of colours."""
    c = np.array([[int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)] for h in colours])
    at = np.linspace(0, 1, len(c))
    return np.dstack([np.interp(t, at, c[:, k]) for k in range(3)])


def wood(seed=0, colours=("#4a2c17", "#8a5a30", "#b98650"), rings=9, worn=0.0, high=256, wide=1024):
    """Grain along u."""
    v = np.linspace(0, 1, high)[:, None]
    bend = noise(high, wide, (2, 2), seed, 3)
    ring = .5 + .5 * np.sin(2 * np.pi * rings * (v + .35 * bend))
    fibre = noise(high, wide, (60, 4), seed + 1, 3)
    t = .55 * ring**1.5 + .45 * fibre
    rgb = mixed(t, *colours) * (.82 + .3 * noise(high, wide, (3, 5), seed + 2))[..., None]
    if worn:
        dirt = np.clip((noise(high, wide, (6, 10), seed + 3) - .5) * 4, 0, 1)[..., None]
        rgb = rgb * (1 - worn * dirt) + worn * dirt * np.array([.23, .21, .18])
    return picture(rgb)


def worn_paint(paint, under=("#5b4b3c", "#93836e"), seed=0, worn=.45, high=512, wide=1024):
    """Paint with chips where the wood shows, more of them along the edges of each plank (v at 0 and 1)."""
    v = np.linspace(0, 1, high)[:, None]
    edge = np.abs(2 * v - 1) ** 5 * noise(high, wide, (1, 30), seed + 4, 3)
    chips = .7 * noise(high, wide, (5, 60), seed) + .3 * noise(high, wide, (20, 240), seed + 5, 3) + .42 * edge
    chip = np.clip((chips - (.76 - .3 * worn)) * 26, 0, 1)[..., None]
    shade = (.72 + .5 * noise(high, wide, (3, 24), seed + 1))[..., None]
    streak = (.93 + .14 * noise(high, wide, (70, 5), seed + 2, 3))[..., None]
    bare = mixed(noise(high, wide, (50, 5), seed + 3, 3), *under)
    return picture((mixed(np.full((high, wide), 0.), paint, paint) * shade * streak) * (1 - chip) + bare * chip)


def brass(seed=0, high=256, wide=512):
    """Even metal with a few clouds of tarnish."""
    t = .5 + .9 * (noise(high, wide, (4, 5), seed) - .5) + .35 * (noise(high, wide, (16, 20), seed + 2) - .5)
    return picture(mixed(t, "#8a6a2a", "#c29a45", "#dcb865"))


def rod(a, b, radius, **look):
    """A round rod between two places."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    return P.Cylinder(radius=radius, height=float(np.linalg.norm(b - a)), direction=tuple(b - a), **look).move_to(tuple((a + b) / 2))


def board(sections, uvs_along, **look):
    """A closed board through rows of four corners each (n x 4 x 3), its picture along it."""
    s = np.asarray(sections, float)
    n = len(s)
    points, faces, uv = [], [], []
    for side in range(4):  # each of the long sides has points of its own, so that its edges are sharp
        a, b = s[:, side], s[:, (side + 1) % 4]
        at = len(points)
        for k in range(n):
            points += [a[k], b[k]]
            uv += [(uvs_along[k], .05 if side % 2 else 0), (uvs_along[k], .95 if side % 2 else 1)]
        for k in range(n - 1):
            i = at + 2 * k
            faces += [(i, i + 1, i + 3), (i, i + 3, i + 2)]
    for k, turn in ((0, 1), (n - 1, -1)):
        at = len(points)
        points += list(s[k])
        uv += [(0, 0), (.1, 0), (.1, 1), (0, 1)]
        faces += [(at, at + 2, at + 1)[::turn], (at, at + 3, at + 2)[::turn]]
    p = np.array(points)
    f = np.array(faces)
    # Its corners may run either way round: the outside is where the volume comes out above nothing.
    if np.einsum("ij,ij->", p[f[:, 0]] - p.mean(0), np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])) < 0:
        f = f[:, ::-1]
    return P.Mesh(p, f, normals="smooth", uvs=np.array(uv), **look)


def block(width, depth, height, bevel=.003, **look):
    """A box with its edges broken, its picture along its longest side: `P.Box(bevel=)` takes no picture."""
    size = np.array([width, depth, height], float) / 2
    long = int(np.argmax(size))
    points, faces, uv, of = [], [], [], {}

    def corner(sign, axis):
        """The corner of the face across `axis` next to a corner of the box."""
        key = (sign, axis)
        if key not in of:
            p = np.array(sign) * (size - bevel)
            p[axis] = sign[axis] * size[axis]
            of[key] = len(points)
            points.append(p)
            across = [a for a in range(3) if a not in (long, axis)][-1] if axis != long else (long + 1) % 3
            uv.append((.5 + p[long] / (2 * size[long]) if axis != long else .5 + p[(long + 2) % 3] / (4 * size.max()), .5 + p[across] / (2 * size[across])))
        return of[key]

    def face(ring):
        p = np.array([points[i] for i in ring])
        n = np.cross(p[1] - p[0], p[2] - p[0])
        ring = ring if n @ p.mean(0) > 0 else ring[::-1]
        faces.extend((ring[0], ring[k], ring[k + 1]) for k in range(1, len(ring) - 1))

    for axis in range(3):
        a, b = (axis + 1) % 3, (axis + 2) % 3
        for s in (-1, 1):
            at = lambda i, j: tuple({axis: s, a: i, b: j}[k] for k in range(3))  # noqa: E731,B023
            face([corner(at(i, j), axis) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        for i in (-1, 1):
            for j in (-1, 1):  # the edge along `axis`
                at = lambda s: tuple({axis: s, a: i, b: j}[k] for k in range(3))  # noqa: E731,B023
                face([corner(at(-1), a), corner(at(1), a), corner(at(1), b), corner(at(-1), b)])
    for x in (-1, 1):
        for y in (-1, 1):
            for z in (-1, 1):
                face([corner((x, y, z), k) for k in range(3)])
    return P.Mesh(np.array(points), np.array(faces), normals="smooth", crease=50 * P.DEGREES, uvs=np.array(uv), **look)


def lathe(outline, sides=72, crease=30, turns=1, **look):
    """An outline of (distance from z, height) turned about z, with a picture round it: `P.SolidOfRevolution` takes none."""
    r, z = np.array(outline, float).T
    a = np.linspace(0, 2 * np.pi, sides + 1)
    p = np.stack([np.outer(np.cos(a), r), np.outer(np.sin(a), r), np.tile(z, (sides + 1, 1))], -1)
    along = np.concatenate([[0], np.cumsum(np.hypot(np.diff(r), np.diff(z)))])
    uv = np.stack([np.tile(along / along[-1], (sides + 1, 1)), np.tile(a[:, None] / (2 * np.pi) * turns, (1, len(r)))], -1)
    n = len(r)
    i, j = (g.ravel() for g in np.meshgrid(np.arange(sides), np.arange(n - 1), indexing="ij"))
    q = np.stack([i * n + j, (i + 1) * n + j, (i + 1) * n + j + 1, i * n + j + 1], 1)
    f = np.concatenate([q[:, :3], q[:, [0, 2, 3]]])
    p = p.reshape(-1, 3)
    f = f[np.linalg.norm(np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]), axis=1) > 1e-12]
    return P.Mesh(p, f, normals="smooth", crease=crease * P.DEGREES, uvs=uv.reshape(-1, 2), **look)
