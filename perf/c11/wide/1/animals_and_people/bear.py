"""The bear: distance fields in numpy, made into meshes with fur, hung on joints."""
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group


# ---------------------------------------------------------------- distance fields; p is (..., 3)
def ball(p, at, r):
    r = np.broadcast_to(np.asarray(r, float), 3)
    q = (p - np.asarray(at, float)) / r
    k = np.linalg.norm(q, axis=-1)
    g = np.linalg.norm(q / r, axis=-1)
    return np.where(g > 1e-9, k * (k - 1) / np.maximum(g, 1e-9), -r.min())


def rod(p, a, b, ra, rb):
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    s = np.clip(((p - a) @ d) / (d @ d), 0, 1)
    return np.linalg.norm(p - a - s[..., None] * d, axis=-1) - (ra + (rb - ra) * s)


def melt(k, *fields):
    out = fields[0]
    for f in fields[1:]:
        h = np.clip(.5 + .5 * (f - out) / k, 0, 1)
        out = f + (out - f) * h - k * h * (1 - h)
    return out


def carve(k, a, b):
    return -melt(k, -a, b)


def skin(f, lo, hi, step):
    """The zero of `f` as (points, triangles, normals): one point in each cell that it crosses."""
    axes = [np.arange(a, b + step, step) for a, b in zip(lo, hi)]
    v = f(np.stack(np.meshgrid(*axes, indexing="ij"), -1))
    m = np.array(v.shape) - 1
    corner = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)])
    pick = lambda o: v[o[0]:m[0] + o[0], o[1]:m[1] + o[1], o[2]:m[2] + o[2]]  # noqa: E731
    total, hits = np.zeros((*m, 3)), np.zeros(tuple(m))
    for a in range(8):
        for axis in range(3):
            if corner[a][axis]:
                continue
            b = corner[a].copy()
            b[axis] = 1
            fa, fb = pick(corner[a]), pick(b)
            crossed = (fa < 0) != (fb < 0)
            s = np.where(crossed, fa / np.where(crossed, fa - fb, 1), 0)[..., None]
            total += np.where(crossed[..., None], corner[a] + s * (b - corner[a]), 0)
            hits += crossed
    inside = hits > 0
    cell = np.full(tuple(m), -1)
    cell[inside] = np.arange(inside.sum())
    points = np.asarray(lo) + step * (np.argwhere(inside) + total[inside] / hits[inside][:, None])
    faces = []
    for axis in range(3):
        u, w = (axis + 1) % 3, (axis + 2) % 3
        at = np.argwhere((np.take(v, range(m[axis]), axis) < 0) != (np.take(v, range(1, m[axis] + 1), axis) < 0))
        at = at[(at[:, u] > 0) & (at[:, w] > 0) & (at[:, u] < m[u]) & (at[:, w] < m[w])]
        du, dw = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[w]
        q = np.stack([cell[tuple((at - s).T)] for s in (du + dw, dw, 0 * du, du)], 1)
        out = v[tuple(at.T)] >= 0
        q[out] = q[out][:, ::-1]
        faces += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    e = step * .5
    n = np.stack([f(points + e * d) - f(points - e * d) for d in np.eye(3)], -1)
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    points -= n * f(points)[:, None]
    return points, np.vstack(faces), n


def shade(f, points, n):
    """How open each point is to the sky about it, 0 to 1."""
    dark = sum((d - np.clip(f(points + n * d), -d, d)) / d * w for d, w in ((.04, .2), (.1, .25), (.22, .3)))
    return np.clip(1 - dark, .15, 1)


def fur(rng, f, made, length, comb, count, lift=.55, width=.0055):
    """`count` hairs on a skin: `length(p)` long, lying along `comb(p)`. Each is a bent blade of three triangles."""
    points, faces, n = made
    a, b, c = (points[faces[:, k]] for k in range(3))
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    pick = rng.choice(len(faces), count, p=area / area.sum())
    r = np.sqrt(rng.uniform(size=count))[:, None]
    s = rng.uniform(size=count)[:, None]
    mix = np.concatenate([1 - r, r * (1 - s), r * s], 1)
    root = np.einsum("nk,nkj->nj", mix, points[faces[pick]])
    up = np.einsum("nk,nkj->nj", mix, n[faces[pick]])
    up /= np.linalg.norm(up, axis=1)[:, None]
    way = comb(root) + rng.normal(0, .22, (count, 3))
    way -= up * (way * up).sum(1)[:, None]
    way /= np.maximum(np.linalg.norm(way, axis=1), 1e-6)[:, None]
    long = (length(root) * rng.uniform(.65, 1.2, count))[:, None]
    side = np.cross(up, way) * width * rng.uniform(.7, 1.3, count)[:, None]
    middle = root + long * .5 * (up * lift + way * .8)
    tip = middle + long * .5 * (up * lift * .15 + way)
    p = np.stack([root - side, root + side, middle - side * .75, middle + side * .75, tip], 1).reshape(-1, 3)
    k = 5 * np.arange(count)[:, None]
    tri = np.concatenate([k + (0, 3, 1), k + (0, 2, 3), k + (2, 4, 3)])
    ao = shade(f, root, up)
    uv = np.stack([np.repeat(ao, 5), np.tile([0, 0, .5, .5, 1.], count)], 1)
    lean = up + .25 * way
    lean /= np.linalg.norm(lean, axis=1)[:, None]
    return p, tri, np.repeat(lean, 5, 0), uv


def furry(rng, f, lo, hi, step, length, comb, count, flat=None, **more):
    p, tri, n = skin(f, lo, hi, step)
    if flat is not None:                                  # a limb's top lies in the body: it faces sideways as the body does there
        k = np.clip((p[:, 2] - flat) / .16, 0, 1)[:, None]
        n = n * (1 - k * (0, 0, .55)) + k * np.sign(p[:, 1:2]) * (0, .10, 0)
        n /= np.linalg.norm(n, axis=1)[:, None]
    made = p, tri, n
    uv = np.stack([shade(f, p, n), np.full(len(p), .6)], 1)
    q, tq, nq, uq = fur(rng, f, made, length, comb, count, **more)
    return np.vstack([p, q]), np.vstack([tri, tq + len(p)]), np.vstack([n, nq]), np.vstack([uv, uq])


# ---------------------------------------------------------------- the parts, each about its own joint
def upright(p):
    """The same body for standing on his hind legs: the haunches go into the thighs."""
    return melt(.16, ball(p, (-.58, 0, .02), (.44, .40, .43)), ball(p, (-.05, 0, -.03), (.68, .41, .43)), ball(p, (.50, 0, .0), (.45, .37, .42)),
                ball(p, (.46, 0, .2), (.36, .27, .24)), rod(p, (.72, 0, .10), (1.04, 0, .22), .28, .215))


def torso(p):
    return melt(.16, ball(p, (-.62, 0, .05), (.50, .41, .47)), ball(p, (-.05, 0, -.03), (.68, .41, .43)), ball(p, (.50, 0, .0), (.45, .37, .42)),
                ball(p, (.46, 0, .2), (.36, .27, .24)), rod(p, (.72, 0, .10), (1.04, 0, .22), .28, .215), ball(p, (-1.10, 0, .14), (.12, .08, .09)))


def head(p, laugh=0):
    m = np.stack([p[..., 0], np.abs(p[..., 1]), p[..., 2]], -1)
    d = melt(.09, ball(p, (.02, 0, -.02), .205), ball(p, (.17, 0, .055), (.225, .205, .20)), ball(m, (.17, .105, -.03), (.15, .11, .125)),
             rod(p, (.27, 0, .02), (.50, 0, -.035), .125, .083))
    jaw = rod(p, (.19, 0, -.12), (.40, 0, -.235), .085, .055) if laugh else rod(p, (.20, 0, -.115), (.445, 0, -.128), .085, .052)
    d = melt(.022, d, jaw)
    ear = carve(.02, ball(m, (.075, .165, .215), (.045, .07, .078)), ball(m, (.125, .168, .222), (.045, .04, .05)))
    d = melt(.035, d, ear)
    return carve(.03, d, ball(m, (.35, .098, .085), .024))


def arm(p):
    return melt(.10, rod(p, (0, 0, .06), (0, 0, -.40), .20, .135), ball(p, (.02, 0, -.12), (.19, .15, .22)))


def forearm(p):
    return melt(.07, rod(p, (0, 0, 0), (0, 0, -.37), .135, .10), ball(p, (.06, 0, -.41), (.165, .13, .075)))


def thigh(p):
    return melt(.12, rod(p, (0, 0, .06), (.03, 0, -.40), .25, .145), ball(p, (.03, 0, -.10), (.27, .19, .28)))


def shin(p):
    return melt(.07, rod(p, (0, 0, 0), (-.02, 0, -.35), .14, .10), ball(p, (.075, 0, -.385), (.20, .12, .075)))


def bead(at, r, sides=20):
    a, b = np.meshgrid(np.linspace(0, np.pi, sides), np.linspace(0, 2 * np.pi, 2 * sides), indexing="ij")
    n = np.stack([np.sin(a) * np.cos(b), np.sin(a) * np.sin(b), np.cos(a)], -1).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(sides - 1), np.arange(2 * sides - 1), indexing="ij")
    k = (i * 2 * sides + j).ravel()
    tri = np.concatenate([np.stack([k, k + 2 * sides, k + 2 * sides + 1], 1), np.stack([k, k + 2 * sides + 1, k + 1], 1)])
    r = np.broadcast_to(np.asarray(r, float), 3)
    m = n / r
    return np.asarray(at) + n * r, tri, m / np.linalg.norm(m, axis=1)[:, None], np.zeros((len(n), 2))


def join(*shapes):
    p, tri, *rest = zip(*shapes)
    first = np.cumsum([0] + [len(q) for q in p])
    return np.vstack(p), np.vstack([a + b for a, b in zip(tri, first)]), *(np.vstack(r) for r in rest)


@P.cached
def parts():
    rng = np.random.default_rng(11)
    back = lambda p: np.array([-1, 0, -.25]) + p * (0, .25, 0)  # noqa: E731
    down = lambda p: np.stack([-.25 - 2.2 * np.clip(-.36 - p[:, 2], 0, .2) / .2, 0 * p[:, 0], -1 + 0 * p[:, 0]], 1)  # noqa: E731  and round the joint at its end, backwards
    made = {
        "torso": furry(rng, torso, (-1.3, -.55, -.6), (1.35, .55, .7), .03, lambda p: .075 + 0 * p[:, 0], back, 30000),
        "upright": furry(rng, upright, (-1.3, -.55, -.6), (1.35, .55, .7), .03, lambda p: .075 + 0 * p[:, 0], back, 30000),
        "head": furry(rng, head, (-.3, -.4, -.35), (.68, .4, .42), .014, lambda p: np.interp(p[:, 0], [-.1, .25, .42, .55], [.055, .032, .016, .007]), back, 15000, width=.0035, lift=.4),
        "arm": furry(rng, arm, (-.3, -.3, -.6), (.3, .3, .36), .024, lambda p: .06 + 0 * p[:, 0], down, 20000, flat=-.12),
        "forearm": furry(rng, forearm, (-.3, -.25, -.56), (.35, .25, .22), .02, lambda p: np.interp(p[:, 2], [-.45, -.3], [.025, .055]), down, 16000),
        "thigh": furry(rng, thigh, (-.36, -.34, -.64), (.42, .34, .4), .026, lambda p: .065 + 0 * p[:, 0], down, 20000, flat=-.12),
        "shin": furry(rng, shin, (-.3, -.25, -.54), (.4, .25, .22), .02, lambda p: np.interp(p[:, 2], [-.42, -.3], [.025, .055]), down, 12000),
    }
    made["laughing"] = furry(rng, lambda p: head(p, 1), (-.3, -.4, -.42), (.68, .4, .42), .014, lambda p: np.interp(p[:, 0], [-.1, .25, .42, .55], [.055, .032, .016, .007]), back, 15000, width=.0035, lift=.4)
    claws = lambda x, long, half, z: join(*(bead((x + long * np.sqrt(1 - (y / half)**2), y, z), (.034, .012, .012), 8) for y in (-.08, -.042, 0, .042, .08)))  # noqa: E731
    made["face"] = join(bead((.578, 0, -.012), (.034, .052, .036)), bead((.352, .096, .085), .029), bead((.352, -.096, .085), .029))
    lip = np.array([(.512, .040, -.080), (.50, .062, -.083), (.47, .076, -.087), (.44, .086, -.091), (.41, .094, -.094), (.38, .101, -.096), (.35, .108, -.095), (.325, .114, -.088)])
    along = np.linspace(0, len(lip) - 1, 34)
    made["lips"] = join(*(bead((x, s * y, z), (.010, .009, .0045), 7) for s in (-1, 1) for x, y, z in np.stack([np.interp(along, np.arange(len(lip)), lip[:, k]) for k in range(3)], 1)))
    made["mouth"] = join(bead((.33, 0, -.115), (.13, .062, .035), 16), bead((.27, 0, -.125), (.08, .07, .045), 14))
    made["claws"], made["toes"] = claws(.055, .165, .13, -.43), claws(.07, .20, .12, -.405)
    return {f"{name}.{k}": a for name, shape in made.items() for k, a in enumerate(shape)}


# ---------------------------------------------------------------- joints
def times(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def turn(axis, angle):
    m = X if isinstance(angle, X.Expr) else np
    s = m.sin(angle * .5)
    return (axis[0] * s, axis[1] * s, axis[2] * s, m.cos(angle * .5))


def euler(yaw=0., pitch=0., roll=0.):
    """Roll about the way ahead (x), then nose down by pitch, then yaw to the left."""
    return times(turn((0, 0, 1), yaw), times(turn((0, 1, 0), pitch), turn((1, 0, 0), roll)))


def joint(at, way, *things):
    g = Group(*things)
    g.translation, g.rotation = tuple(at), tuple(way)
    return g


def bear(coat, gloss, claw, pose, *, laughing=False):
    """`pose`: turns of the joints, each (yaw, pitch, roll) or a quaternion: head, and left (.l) and right (.r) arm, forearm, thigh, shin."""
    data = parts()

    def part(name, material):
        p, tri, n, uv = (data[f"{name}.{k}"] for k in range(4))
        return P.Mesh(p, tri, normals=n, uvs=uv, material=material).node            # one side only: a hair seen from behind would take the light of the other side

    def way(name):
        given = pose.get(name, (0., 0., 0.))
        return given if len(given) == 4 else euler(*given)
    hip = -.80 if laughing else -.66
    things = [part("upright" if laughing else "torso", coat), joint((1.08, 0, .25), way("head"), part("laughing" if laughing else "head", coat), part("face", gloss), part("mouth" if laughing else "lips", claw))]
    for hand, s in (("l", 1), ("r", -1)):
        things += [joint((.55, s * .27, -.10), way("arm." + hand), part("arm", coat),
                         joint((0, 0, -.41), way("forearm." + hand), part("forearm", coat), part("claws", claw))),
                   joint((hip, s * .24, -.10), way("thigh." + hand), part("thigh", coat),
                         joint((.03, 0, -.41), way("shin." + hand), part("shin", coat), part("toes", claw)))]
    return Group(*things)
