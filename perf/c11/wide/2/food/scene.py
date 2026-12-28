"""Eight seconds on a kitchen counter: five days go by in the light of one window. Everything on it ripens, and one thing does not."""

import math

import numpy as np

import palladion as P
from palladion import expr as X

LOOK = "fruit.slang"
TAU = math.tau


# ================================================================ shapes, as arrays of points
def smooth_line(points, count):
    """`count` even places along a smooth curve through `points`."""
    p = np.asarray(points, float)
    q = np.vstack([2*p[0] - p[1], p, 2*p[-1] - p[-2]])
    out = []
    for k in range(1, len(q) - 2):
        a, b, c, d = q[k - 1:k + 3]
        t = np.linspace(0, 1, 60, endpoint=False)[:, None]
        out.append(.5*(2*b + (c - a)*t + (2*a - 5*b + 4*c - d)*t**2 + (3*b - a - 3*c + d)*t**3))
    out = np.vstack([*out, p[-1:]])
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(out, axis=0), axis=1))]
    at = np.linspace(0, s[-1], count)
    return np.stack([np.interp(at, s, out[:, i]) for i in range(p.shape[1])], 1)


def sheet(rows, cols, around=True):
    """The triangles of a grid of points, rows by cols, closed round its columns or not."""
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(cols if around else cols - 1), indexing="ij")
    a, b = i*cols + j, i*cols + (j + 1) % cols
    c, d = a + cols, b + cols
    return np.concatenate([np.stack([a, c, b], -1).reshape(-1, 3), np.stack([b, c, d], -1).reshape(-1, 3)])


def outward(p, f):
    """The triangles `f` of a closed skin, turned so that they face out."""
    a, b, c = (p[f[:, k]] - p.mean(0) for k in range(3))
    return f if np.einsum("ij,ij->", a, np.cross(b, c)) > 0 else f[:, ::-1]


def join(*parts):
    """Several (points, faces, data) as one."""
    at, p, f, c = 0, [], [], []
    for points, faces, data in parts:
        p.append(points), f.append(faces + at), c.append(data)
        at += len(points)
    return np.vstack(p), np.vstack(f), np.vstack(c)


def turned(points, x=0, y=0, z=0, at=(0, 0, 0)):
    """Turned about x, then y, then z, in degrees, and set down at a place."""
    for a, (i, j) in ((x, (1, 2)), (y, (2, 0)), (z, (0, 1))):
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        points = points.copy()
        points[..., i], points[..., j] = c*points[..., i] - s*points[..., j], s*points[..., i] + c*points[..., j]
    return points + np.asarray(at)


def frames(line):
    """Along a curve in space: its direction and two more square to it that do not twist."""
    t = np.gradient(line, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    u = np.cross(t[0], (0, 0, 1.) if abs(t[0][2]) < .9 else (0, 1., 0))
    us = []
    for d in t:
        u = u - d*(u@d)
        u /= np.linalg.norm(u)
        us.append(u)
    us = np.array(us)
    return t, us, np.cross(t, us)


def tube(line, radius, cols=20, v=2.5):
    """A stalk along a curve; `radius` a number a row. Its data are uv, `v` for x."""
    line = np.asarray(line)
    _, u, w = frames(line)
    a = np.linspace(0, TAU, cols, endpoint=False)
    p = line[:, None] + np.asarray(radius)[:, None, None]*(np.cos(a)[None, :, None]*u[:, None] + np.sin(a)[None, :, None]*w[:, None])
    uv = np.stack(np.broadcast_arrays(v, np.linspace(0, 1, len(line))[:, None]*np.ones(cols)), -1).reshape(-1, 2)
    rows = len(line)
    ends = np.vstack([line[:1], line[-1:]])
    faces = sheet(rows, cols)
    n, j = rows*cols, np.arange(cols)
    caps = np.concatenate([np.stack([np.full(cols, n), j, (j + 1) % cols], -1),
                           np.stack([np.full(cols, n + 1), (rows - 1)*cols + (j + 1) % cols, (rows - 1)*cols + j], -1)])
    p = np.vstack([p.reshape(-1, 3), ends])
    return p, outward(p, np.vstack([faces, caps])), np.vstack([uv, [[v, 0], [v, 1]]])


def leaf(length, width, rise, curl, turn, start=(0, 0, 0), rows=22, cols=9, cup=.25, twist=0., wave=0., phase=0.):
    """A pointed leaf that goes out from `start` towards `turn` (radians). `rise` is the angle it sets out at and `curl` how far that turns by its tip."""
    t = np.linspace(0, 1, rows)
    angle = rise + curl*t**1.3
    step = length/(rows - 1)
    r = np.r_[0, np.cumsum(np.cos(angle[:-1])*step)]
    z = np.r_[0, np.cumsum(np.sin(angle[:-1])*step)]
    half = .5*width*(np.sin(np.pi*np.clip(t, 0, 1)**.72)**.8*(1 - .25*t) + .22*(1 - t)**3)
    half[-1] = 0
    s = np.linspace(-1, 1, cols)
    side = half[:, None]*s
    lift = cup*half[:, None]*s**2 + side*np.sin(twist*t)[:, None] + wave*width*np.sin(9*t + phase)[:, None]*s
    rr = r[:, None] - lift*np.sin(angle)[:, None]
    zz = z[:, None] + lift*np.cos(angle)[:, None]
    c, d = math.cos(turn), math.sin(turn)
    p = np.stack([rr*c - side*d, rr*d + side*c, zz], -1) + np.asarray(start)
    uv = np.stack(np.broadcast_arrays((s + 1)/2, t[:, None]), -1)
    return p.reshape(-1, 3), sheet(rows, cols, around=False), uv.reshape(-1, 2)


def turned_shape(profile, rows, cols):
    """(radius, height) from the top down, turned about z: grids of the angle, the radius and the height."""
    line = smooth_line(profile, rows)
    a = np.linspace(0, TAU, cols, endpoint=False)
    return np.meshgrid(line[:, 0].clip(0), a, indexing="ij"), np.repeat(line[:, 1:2], cols, 1)


BERRY = [(0, -.05), (.05, -.034), (.11, -.004), (.175, 0), (.23, -.034), (.258, -.1), (.254, -.185), (.226, -.285), (.178, -.385), (.12, -.475),
         (.064, -.54), (.024, -.565), (0, -.57)]              # its outline, from between its leaves to its tip: how wide, how high


@P.cached
def strawberry():
    """Its body, 5.6 cm long, its leaves' end at the origin and its tip down; then its seeds. Data: a seed or not, how deep in a pit, how far along."""
    rng = np.random.default_rng(11)
    rows, cols = 330, 560
    line = smooth_line(BERRY, rows)
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]

    def body(a, along):
        r, z = np.interp(along, s, line[:, 0]), np.interp(along, s, line[:, 1])
        k = r/.245
        lump = 1 + .035*np.sin(2*a + .6)*k + .022*np.sin(3*a + 2.1 + 5*z) + .012*np.sin(5*a + 9*z)
        x, y = r*lump*np.cos(a), .93*r*lump*np.sin(a)
        return np.stack([x + .03*np.sin(3.2*z)*1.2, y, z + .012*np.cos(a - 1)*k], -1)

    # the seeds: as a sunflower has them, closer together towards the tip
    first = int(np.argmax(line[:, 0] > .2))
    dens = np.r_[0, np.cumsum(np.maximum(line[1:, 0], .012)*np.diff(s)*(1 + 1.1*np.linspace(0, 1, rows - 1)**2))]
    dens -= dens[first]
    count = 196
    along = np.interp((np.arange(count) + .5)/count*dens[-1]*.995, dens[first:], s[first:])
    around = np.arange(count)*math.pi*(3 - math.sqrt(5)) + rng.uniform(-.05, .05, count)
    along += rng.uniform(-.004, .004, count)
    mid = body(around, along)
    a, b = body(around + .02, along) - mid, body(around, along + .004) - mid
    normal = np.cross(b, a)
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    down = b/np.linalg.norm(b, axis=1, keepdims=True)
    across = np.cross(down, normal)

    A = np.linspace(0, TAU, cols, endpoint=False)[None, :]*np.ones((rows, 1))
    p = body(A, s[:, None]*np.ones(cols)).reshape(-1, 3)
    near, second = np.empty(len(p)), np.empty(len(p))
    pit = np.empty(len(p))
    for k in range(0, len(p), 20000):
        d = p[k:k + 20000, None] - mid[None]
        x, y = np.einsum("ijk,jk->ij", d, across), np.einsum("ijk,jk->ij", d, down)
        z = np.einsum("ijk,jk->ij", d, normal)
        e = np.sqrt((x/.0118)**2 + (y/.0165)**2 + (z/.03)**2)
        full = np.sort(np.linalg.norm(d, axis=2), axis=1)[:, :2]
        near[k:k + 20000], second[k:k + 20000], pit[k:k + 20000] = full[:, 0], full[:, 1], e.min(1)
    grid = p.reshape(rows, cols, 3)
    n = np.cross(np.gradient(grid, axis=0), np.roll(grid, -1, 1) - np.roll(grid, 1, 1)).reshape(-1, 3)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    n[n[:, 2] == 0] = (0, 0, 1)
    hole = np.exp(-(pit/1.05)**2.4)
    swell = .0062*np.clip(near/.034, 0, 1)**1.4
    fade = np.clip((s[:, None]*np.ones(cols)).reshape(-1)/.2, 0, 1)**2
    p = p + n*(fade*(swell - .0068*hole))[:, None]
    zz = np.clip(-p[:, 2]/.55, 0, 1)
    data = np.stack([np.zeros(len(p)), hole*fade, zz], 1)
    skin = p, sheet(rows, cols), data

    # one seed: a drop, its point towards the leaves
    u, v = np.linspace(0, np.pi, 11), np.linspace(0, TAU, 12, endpoint=False)
    U, V = np.meshgrid(u, v, indexing="ij")
    thin = np.sin(U)*(1 - .28*np.cos(U))
    drop = np.stack([.0076*thin*np.cos(V), -.0135*np.cos(U), .0058*thin*np.sin(V)], -1).reshape(-1, 3)
    size = rng.uniform(.86, 1.1, count)
    at = mid + normal*(-.0022)
    place = at[:, None] + size[:, None, None]*(drop[None, :, :1]*across[:, None] + drop[None, :, 1:2]*down[:, None] + drop[None, :, 2:]*normal[:, None])
    one = outward(drop, sheet(11, 12))
    faces = (one[None] + (np.arange(count)*len(drop))[:, None, None]).reshape(-1, 3)
    seeds = place.reshape(-1, 3), faces, np.tile([1., 0, .5], (count*len(drop), 1))
    return join(skin, seeds)


POSE = dict(x=0, y=-60, z=-194)                            # it lies on its side, its leaves up and to the right


@P.cached
def crown(wilt, flop):
    """The leaves and the stalk of the strawberry as they are when they have wilted so far and the stalk has sunk so far, 0 to 1."""
    r = np.random.default_rng(8)
    skin = smooth_line(BERRY, 200)
    wide = int(np.argmax(skin[:, 0]))
    rows, cols, parts = 40, 15, []
    for ring, (count, base) in enumerate(((8, .2), (6, .55))):
        for k in range(count):
            turn = base + TAU*k/count + r.uniform(-.16, .16)
            long, broad = r.uniform(.3, .39)*(1 if ring == 0 else .68), r.uniform(.14, .175)*(1 if ring == 0 else .8)
            rise, curl = r.uniform(.02, .2) + .3*ring, r.uniform(.25, 1.)
            late = np.clip(1.7*wilt - .7*r.uniform(), 0, 1)
            late = late*late*(3 - 2*late)
            fresh_tw, dry_tw, ph = r.uniform(-.3, .3), r.uniform(-.8, .8), r.uniform(0, 6)
            sag, hook = r.uniform(-.35, .1), r.uniform(-.5, 1.5)
            p, f, uv = leaf(long*(1 - .07*late), broad*(1 - .3*late), rise + (sag - rise)*late, curl + (hook - curl)*late, turn + .1*late,
                            start=(.012*math.cos(turn), .012*math.sin(turn), .012 + .008*ring), cup=.14 + .7*late, twist=fresh_tw + (dry_tw - fresh_tw)*late,
                            wave=.03 + .07*late, phase=ph, rows=rows, cols=cols)
            # it lies on the fruit and never goes into it
            grid = p.reshape(rows, cols, 3)
            for again in range(4):
                far, a = np.hypot(grid[..., 0], grid[..., 1]), np.arctan2(grid[..., 1], grid[..., 0])
                over = np.interp(far, skin[:wide, 0], skin[:wide, 1]) + (.026 + .008*ring)*np.clip(far/.08, 0, 1)
                z = np.where(far < skin[wide, 0], np.maximum(grid[..., 2], over), grid[..., 2])
                beside = np.interp(-z, -skin[wide:, 1], skin[wide:, 0]) + .024
                far = np.where(z < skin[wide, 1] + .02, np.maximum(far, beside), far)
                grid = np.stack([far*np.cos(a), far*np.sin(a), z], -1)
                if again < 3:
                    grid[1:-1] = .25*grid[:-2] + .5*grid[1:-1] + .25*grid[2:]
            parts.append((grid.reshape(-1, 3), f, uv))
    up = turned(np.eye(3), **POSE)[:, 2]                                             # which way is up, for the fruit
    pull = (2.1 - .5*wilt)*(1 - flop) - 2.6*flop
    u = np.linspace(0, 1, 48)
    way = np.array((0, 0, 1.)) + (pull*np.clip(u - .12, 0, 1)**1.1)[:, None]*up + np.stack([.18*np.sin(4*u), .1*u, 0*u], -1)
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    line = np.array((0, 0, -.03)) + np.vstack([np.zeros(3), np.cumsum(.34/47*way[:-1], axis=0)])
    parts.append(tube(line, np.interp(u, [0, .1, .3, .9, 1], [.036, .023, .0165, .018, .021])*(1 - .15*wilt)))
    return join(*parts)


def tomato(size, seed):
    r = np.random.default_rng(seed)
    rows, cols = 120, 180
    (rad, a), z = turned_shape([(0, .19), (.05, .195), (.12, .235), (.2, .262), (.29, .225), (.348, .12), (.362, -.01), (.335, -.13), (.26, -.225), (.15, -.272), (.06, -.282),
                                (0, -.28)], rows, cols)
    high = (z + .282)/.545
    n, ph = r.integers(4, 7), r.uniform(0, TAU)
    lobes = 1 + .03*np.cos(n*a + ph)*np.clip(high*1.5 - .3, 0, 1) + .025*np.sin(2*a + ph) + .012*np.sin(3*a - ph)
    p = np.stack([rad*lobes*np.cos(a), rad*lobes*np.sin(a), z*(1 + .02*np.sin(a + ph))], -1).reshape(-1, 3)*size
    data = np.stack([np.zeros(p.shape[0]), np.zeros(p.shape[0]), high.reshape(-1).clip(0, 1)], 1)
    green = []
    m = 5 + seed % 2
    for k in range(m):
        green.append(leaf(r.uniform(.24, .33), .06, r.uniform(-.05, .35), r.uniform(.4, 1.6), TAU*k/m + r.uniform(-.15, .15), start=(0, 0, .2), cup=.5,
                          twist=r.uniform(-1, 1), wave=.05, phase=r.uniform(0, 6)))
    way = r.uniform(0, TAU)
    line = smooth_line([(0, 0, .18), (.004, 0, .24), (.02*math.cos(way), .02*math.sin(way), .3), (.07*math.cos(way), .07*math.sin(way), .37)], 20)
    green.append(tube(line, np.interp(np.linspace(0, 1, 20), [0, .15, .4, .55, .65, 1], [.045, .026, .02, .03, .022, .024])))
    q, f, c = join(*green)
    return (p, sheet(rows, cols), data), (q*size, f, c)


def bananas(count=5):
    """A hand of them, the place where they join at the origin, going out along +x and down."""
    r = np.random.default_rng(3)
    rows, cols, parts = 170, 60, []
    for k in range(count):
        s = k - (count - 1)/2
        t = np.linspace(0, 1, rows)
        long = 2.02 - .035*s*s + r.uniform(-.05, .05)
        pitch = np.radians(np.interp(t, [0, .12, .3, 1], [2, -2, -6, -88 + r.uniform(-7, 7)]) + r.uniform(-2, 2))
        pitch = np.convolve(np.pad(pitch, 12, mode="edge"), np.ones(25)/25, "valid")
        step = long/(rows - 1)
        x, z = np.r_[0, np.cumsum(np.cos(pitch[:-1])*step)], np.r_[0, np.cumsum(np.sin(pitch[:-1])*step)]
        out = math.radians(13.2*s + r.uniform(-1.2, 1.2))
        aside = .088*s + .05*np.sin(np.pi*t)*s*.25
        line = np.stack([x*math.cos(out) - aside*math.sin(out), x*math.sin(out) + aside*math.cos(out), z - .03*abs(s)], -1)
        rad = np.interp(t, [0, .06, .13, .2, .3, .45, .7, .84, .92, .958, .975, 1], [.062, .055, .06, .094, .146, .166, .162, .135, .088, .052, .046, .043])
        rad = np.convolve(np.pad(rad, 5, mode="edge"), np.ones(11)/11, "valid")
        d = np.gradient(line, axis=0)
        d /= np.linalg.norm(d, axis=1, keepdims=True)
        u = np.cross(d, (0, 0, 1.))
        u = np.stack([np.full(rows, -math.sin(out)), np.full(rows, math.cos(out)), np.zeros(rows)], -1)
        w = np.cross(d, u)
        a = np.linspace(0, TAU, cols, endpoint=False)
        ph = .35 + .25*s
        corner = np.cos(((a - ph + np.pi/5) % (TAU/5)) - np.pi/5)        # 1 at the flats' middles, less at the corners' sides
        flat = np.cos(np.pi/5)/np.cos(((a - ph) % (TAU/5)) - np.pi/5)       # a five-sided outline
        keen = np.interp(t, [0, .2, .4, .8, 1], [.6, .55, .5, .55, .2])[:, None]
        shape = 1 + keen*.62*(flat[None] - flat.mean())
        ring = rad[:, None]*shape
        p = line[:, None] + ring[..., None]*(np.cos(a)[None, :, None]*u[:, None] + np.sin(a)[None, :, None]*w[:, None])
        ridge = np.clip((flat - .93)/.07, 0, 1)[None]*np.ones((rows, 1))
        data = np.stack([t[:, None]*np.ones(cols), ridge, np.full((rows, cols), (k*.37) % 1)], -1).reshape(-1, 3)
        q = np.vstack([p.reshape(-1, 3), line[-1:]])
        j = np.arange(cols)
        cap = np.stack([np.full(cols, rows*cols), (rows - 1)*cols + (j + 1) % cols, (rows - 1)*cols + j], -1)
        parts.append((q, outward(q, np.vstack([sheet(rows, cols), cap])), np.vstack([data, [[1, 0, 0]]])))
    # where they were cut from the plant
    (rad, a), z = turned_shape([(0, .17), (.05, .168), (.085, .15), (.1, .08), (.105, 0), (.095, -.08), (.05, -.12), (0, -.125)], 40, 60)
    p = np.stack([rad*np.cos(a)*(1 + .1*np.cos(3*a)), rad*np.sin(a)*2.35, z], -1).reshape(-1, 3)
    p = turned(p, y=-52, at=(-.03, 0, 0))
    parts.append((p, outward(p, sheet(40, 60)), np.tile([.005, 0, .5], (len(p), 1))))
    return join(*parts)


def pear(size, seed):
    r = np.random.default_rng(seed)
    rows, cols = 170, 120
    (rad, a), z = turned_shape([(0, 1.0), (.03, 1.012), (.075, 1.0), (.115, .955), (.142, .88), (.172, .78), (.225, .67), (.3, .53), (.362, .385), (.372, .25), (.32, .11), (.22, .03),
                                (.12, .0), (.06, .018), (.03, .045), (0, .05)], rows, cols)
    ph = r.uniform(0, TAU)
    lump = 1 + .025*np.sin(2*a + ph) + .018*np.sin(3*a + 2*ph + 4*z) + .012*np.sin(5*a)
    lean = .09*np.clip(z - .4, 0, 1)**1.6
    p = np.stack([rad*lump*np.cos(a) + lean*2, rad*lump*np.sin(a), z], -1).reshape(-1, 3)*size
    data = np.stack([0*z, 0*z, z/1.01], -1).reshape(-1, 3).clip(0, 1)
    x = .18*.6**1.6
    line = smooth_line([(x - .01, 0, .98), (x, 0, 1.06), (x + .03, .01, 1.16), (x + .1, .02, 1.27)], 22)
    q, f, c = tube(line, np.interp(np.linspace(0, 1, 22), [0, .2, .8, .93, 1], [.034, .02, .019, .03, .029]))
    return (p, sheet(rows, cols), data), (q*size, f, c)


def avocado():
    rows, cols = 150, 120
    (rad, a), z = turned_shape([(0, 1.02), (.05, 1.012), (.11, .97), (.165, .88), (.215, .75), (.285, .57), (.335, .4), (.335, .25), (.27, .1), (.15, .015), (.05, -.002), (0, -.003)], rows, cols)
    p = np.stack([rad*np.cos(a), .97*rad*np.sin(a), z - .4], -1).reshape(-1, 3)
    data = np.stack([0*z, 0*z, z/1.02], -1).reshape(-1, 3).clip(0, 1)
    line = np.array([(0, 0, .6), (0, 0, .625), (0, 0, .645)])
    return (p, sheet(rows, cols), data), tube(line, [.034, .036, .028])


def made(shape, material, **more):
    p, f, c = shape
    return P.Mesh(p, f, normals="smooth", crease=60*P.DEGREES, vertex_colors=c, material=material, **more)


def green(shape, material):
    p, f, uv = shape
    return P.Mesh(p, f, normals="smooth", crease=70*P.DEGREES, uvs=uv, material=material, double_sided=True)


def down(p, rest=0):
    """How far to lift points so that the lowest stands on the counter."""
    return rest - p[:, 2].min()


def balls_in(p, count, axis):
    """Balls in a row that fill the skin `p` along a direction: x, y, z and a radius each."""
    axis = np.asarray(axis, float)/np.linalg.norm(axis)
    h = p@axis
    out = []
    for a, b in zip(np.linspace(h.min(), h.max(), count + 1)[:-1], np.linspace(h.min(), h.max(), count + 1)[1:]):
        q = p[(h >= a) & (h <= b)]
        if len(q):
            m = q.mean(0)
            r = np.linalg.norm((q - m) - ((q - m)@axis)[:, None]*axis, axis=1).mean()
            out.append((*m, r))
    return out


# ================================================================ the shot
T0, T1, RATE = 0., 8.4, 20                                 # the moments that are worked out before: 20 a second
MOMENTS = np.linspace(T0, T1, round((T1 - T0)*RATE) + 1)
FOV, HALF = 26*P.DEGREES, math.tan(13*P.DEGREES)
TARGET, OUT = (.2, -.6, .4), (-10.6, -5.4, 6.4)            # the middle of what the window lights, and the way from there to it
WIDE, HIGH, BAR = 5.6, 5.4, .3                             # the window and its bars


def through(stops, t):
    """Smoothly through values at given seconds, never past one (Fritsch and Carlson)."""
    x, y = np.array(list(stops), float), np.array(list(stops.values()), float)
    h, d = np.diff(x), np.diff(y)/np.diff(x)
    m = np.r_[d[0], [0 if a*b <= 0 else 3*(p + q)/((2*q + p)/a + (q + 2*p)/b) for a, b, p, q in zip(d[:-1], d[1:], h[:-1], h[1:])], d[-1]]
    k = np.clip(np.searchsorted(x, t, "right") - 1, 0, len(h) - 1)
    u = (np.asarray(t) - x[k])/h[k]
    return (y[k]*(1 + 2*u)*(1 - u)**2 + m[k]*h[k]*u*(1 - u)**2 + y[k + 1]*u*u*(3 - 2*u) + m[k + 1]*h[k]*u*u*(u - 1))


def over_time(values):
    """What was worked out at MOMENTS, as a value of the scene."""
    v = np.asarray(values, float)
    if v.ndim == 1:
        return X.sampled(X.SampledTable(T0, T1, v.tolist()), X.time())
    return tuple(over_time(v[:, k]) for k in range(v.shape[1]))


def swell(a, b, x):
    return X.smoothstep(a, b, x)


def window():
    """A wall with a window of six panes in it, which only the sun sees: out of the picture, on the left."""
    way = np.array(OUT)/np.linalg.norm(OUT)
    side = np.cross((0, 0, 1.), way)
    side /= np.linalg.norm(side)
    up = np.cross(way, side)
    at = np.array(TARGET) + np.array(OUT)

    def slab(x0, x1, y0, y1, thick=.3):
        c = np.array([(x, y, z) for z in (-thick/2, thick/2) for y in (y0, y1) for x in (x0, x1)])
        p = at + c[:, :1]*side + c[:, 1:2]*up + c[:, 2:]*way
        f = np.array([(0, 2, 1), (1, 2, 3), (4, 5, 6), (5, 7, 6), (0, 1, 4), (1, 5, 4), (2, 6, 3), (3, 6, 7), (0, 4, 2), (2, 4, 6), (1, 3, 5), (3, 7, 5)])
        return p, outward(p, f), np.zeros((8, 3))

    big, w, h, b = 26, WIDE/2, HIGH/2, BAR/2
    p, f, _ = join(slab(-big, -w, -big, big), slab(w, big, -big, big), slab(-w, w, h, big), slab(-w, w, -big, -h),
                   slab(-b, b, -h, h), *(slab(-w, w, y - b, y + b) for y in (-h/3, h/3)))
    panes = [(at + x*side + y*up - .6*way, (w - BAR, HIGH/3 - BAR)) for x in (-w/2, w/2) for y in (-HIGH/3, 0, HIGH/3)]
    return P.Mesh(p, f, normals="flat", color="#2a2a2c"), panes, (way, side, up, at)


def build():
    # THE SHOT: how many days have gone by at each second. Four go in a rush; the fifth slows down as its light finds the one that is as it was.
    days = through({-1: .28, 0: .44, 1.45: 1.0, 2.75: 2.0, 3.9: 3.0, 4.9: 4.0, 5.45: 4.235, 6.3: 4.335, 8: 4.48, 9: 4.55}, MOMENTS)
    wilt = .7*np.clip((days - 1.3)/3, 0, 1)**1.3 + .3*through({0: 0, 6.65: 0, 7.6: 1, 9: 1}, MOMENTS)
    flop = through({0: 0, 6.7: 0, 7.2: 1.1, 7.5: .95, 7.8: 1, 9: 1}, MOMENTS)
    eye = np.stack([through({-1: .1, 0: .14, 6.6: .92, 9: 1.0}, MOMENTS), through({-1: -6.7, 0: -6.5, 6.6: -4.05, 9: -3.85}, MOMENTS), through({-1: 1.62, 0: 1.58, 6.6: .98, 9: .94}, MOMENTS)], 1)
    look = np.stack([through({-1: .2, 0: .21, 6.6: .4, 9: .41}, MOMENTS), np.full(len(MOMENTS), -.9), through({-1: .5, 0: .5, 6.6: .43, 9: .43}, MOMENTS)], 1)

    day = over_time(days)
    hour = day - X.floor(day)                                                       # 0 midnight, .5 noon
    ripe = lambda a, b: swell(a, b, day)  # noqa: E731
    noon = X.clip((hour - .1)/.8, 0, 1)                                             # the sun's way across the window
    round_ = math.atan2(OUT[1], OUT[0]) + (34 - 68*noon)*P.DEGREES
    high = (22 + 9*X.sin(math.pi*noon))*P.DEGREES
    light = swell(.06, .2, hour)*(1 - swell(.8, .94, hour))                        # how much of a day it is
    to_sun = (X.cos(high)*X.cos(round_), X.cos(high)*X.sin(round_), X.sin(high))

    s = P.Scene(fps=60, background="#0b1214", fill_light=1)
    LEAF = dict(fresh="#4c7a2c", light="#93b45a", dry="#80643a")
    leafy = P.ShaderMaterial(LOOK, "Leaf", old=.6*ripe(1.5, 4.4), **LEAF)
    frame, panes, (way, side, up, at_window) = window()
    pane = dict(sun=to_sun, way=tuple(way), side=tuple(side), up=tuple(up), middle=tuple(at_window), pane=(WIDE/2, HIGH/2))
    solid, balls = [], []

    # the strawberry lies on its side, its leaves' end up and back
    p, f, c = strawberry()
    q = turned(p, **POSE)
    lift = np.array((.3, -1.45, down(q)))
    fruit_skin = q + lift
    berry = P.ShaderMaterial(LOOK, "Berry", pale="#e6cfa8", green="#cdc88c", blush="#d4473c", seed="#b99a45", seedOld="#8a5a2a", under="#ffb98c", old=.25, light=2.4, **pane)
    solid.append(made((fruit_skin, f, c), berry))
    crowns = [crown(float(w), float(k)) for w, k in zip(wilt, flop)]
    f, c = crowns[0][1:]
    top = np.stack([turned(p + (0, 0, -.012), **POSE) + lift for p, _, _ in crowns])
    solid.append(P.Mesh.from_samples(RATE, top, f, uvs=c, double_sided=True,
                                     material=P.ShaderMaterial(LOOK, "Crown", old=over_time(.1 + .6*wilt), shine=3.6, shade=balls_in(fruit_skin, 6, turned(np.eye(3), **POSE)[2]), **pane, fresh=LEAF["fresh"], bright=LEAF["light"], dry=LEAF["dry"])))

    for (x, y, size, seed, tx, tz, a, b) in ((-.72, -.18, 1.0, 1, 14, 20, 1.3, 3.2), (-1.55, -.02, 1.08, 2, -10, 70, 1.8, 3.7), (-1.05, .72, 1.0, 4, 8, 0, 1.2, 3.5)):
        (p, f, c), g = tomato(size, seed)
        p = turned(p, x=tx, z=tz)
        at = np.array((x, y, down(p)))
        skin = P.ShaderMaterial(LOOK, "Tomato", green="#7f9a45", turning="#c9b562", orange="#cf6128", red="#8e1a12", ripe=ripe(a, b))
        solid += [made((p + at, f, c), skin), green((turned(g[0], x=tx, z=tz) + at, *g[1:]), leafy)]
        balls += [(x + .085*size*math.cos(k*TAU/9), y + .085*size*math.sin(k*TAU/9), at[2] - .01, .27*size) for k in range(9)]
        balls += [(*(turned(np.array([[.12*math.cos(k*TAU/5), .12*math.sin(k*TAU/5), .26]])*size, x=tx, z=tz)[0] + at), .06) for k in range(5)]

    p, f, c = bananas()
    p = turned(p, z=-16)
    p = p + (-1.05, 1.35, down(p))
    solid.append(made((p, f, c), P.ShaderMaterial(LOOK, "Banana", green="#5f8a2e", lime="#a9b548", yellow="#e9b52c", deep="#e6a324", brown="#4a2a14", tip="#33241a", ripe=ripe(.9, 2.8), old=ripe(2.5, 4.1))))
    for k in range(5):
        q = p[k*(170*60 + 1):][:170*60].reshape(170, 60, 3)
        m = q.mean(1)
        r = np.linalg.norm(q - m[:, None], axis=2).mean(1)
        balls += [(*m[i], r[i]) for i in range(4, 170, 11)]
    balls.append((*(p[-1:]*0 + (-1.05, 1.35, p[:, 2].max() - .2))[0], .15))

    for (x, y, size, seed, tx, ty, tz, a, b) in ((1.72, .02, 1.0, 1, 0, 3, 200, 1.6, 3.6), (2.45, .72, 1.08, 2, 0, -4, 20, 2, 4)):
        (p, f, c), g = pear(size, seed)
        p = turned(p, tx, ty, tz)
        at = np.array((x, y, down(p)))
        skin = P.ShaderMaterial(LOOK, "Pear", green="#7d9a3e", lime="#b9bd55", gold="#d9a233", blush="#b8542a", russet="#7a5228", ripe=ripe(a, b), warm=(-.7, -.5, .4))
        twig = P.ShaderMaterial(LOOK, "Leaf", fresh="#5b4a25", light="#83683a", dry="#5a3f25", old=.4)
        stalk = turned(g[0], tx, ty, tz) + at
        solid += [made((p + at, f, c), skin), green((stalk, *g[1:]), twig)]
        balls += balls_in(p + at, 24, (0, 0, 1)) + balls_in(stalk, 7, (0, 0, 1))

    (p, f, c), g = avocado()
    p = turned(p, 0, 78, 165)
    at = np.array((.82, .36, down(p)))
    stone = P.ShaderMaterial(LOOK, "Avocado", green="#3f5a24", light="#7d9440", purple="#35202c", black="#1c1315", ripe=ripe(1.4, 3.4), **pane)
    solid += [made((p + at, f, c), stone), green((turned(g[0], 0, 78, 165) + at, *g[1:]), leafy)]
    balls += balls_in(p + at, 14, (math.cos(math.radians(165)), math.sin(math.radians(165)), .2))

    wall = P.Box(24, .2, 14, material=P.ShaderMaterial(LOOK, "Tiles", glaze="#265556", deep="#183a3e", light="#54857e", grout="#2a4244", size=.72, gap=.012, soft=.012)).move_to((0, 3.1, 5))
    top_ = P.Box(24, 9, .4, material=P.ShaderMaterial(LOOK, "Boards", light="#b08a62", dark="#6b462f", line="#3c2314", board=1.15)).move_to((0, -1.4, -.2))

    dusk = X.sin(math.pi*noon)
    sun = P.Lamp(direction=to_sun, illuminance=12.5, strength=swell(.1, .18, hour)*(1 - swell(.82, .9, hour)), color=P.interpolate_color("#ff9a4a", "#ffdcae", dusk), angular_size=.012)
    sky = [P.Lamp(tuple(p), size=size, aim=TARGET, illuminance=.42, strength=.75 + .25*light, color=P.interpolate_color("#8b9cf0", "#dbe4f6", light), casts_shadows=k in (1, 4)) for k, (p, size) in enumerate(panes)]
    s.camera.set(at=over_time(eye), look_at=over_time(look), fov=FOV)
    s.camera.finish = "film"
    s.camera.add_effects(lens(eye, look, fruit_skin, top, balls))
    s.add(wall, top_, *solid, frame, sun, *sky)
    s.wait(8)
    return s


def lens(eye, look, body, crowns, balls):
    """The lens, with what it has to know: where the camera is, how far off things are, and the strawberry's outline at each moment."""
    ahead = look - eye
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    right = np.cross(ahead, (0, 0, 1.))
    right /= np.linalg.norm(right, axis=1, keepdims=True)
    up = np.cross(right, ahead)

    def seen(p, k):
        d = p - eye[k]
        z = d@ahead[k]
        return np.stack([d@right[k], d@up[k]], -1)*(4/HALF)/z[..., None]

    middle = body.mean(0)
    far = [float((middle - eye[k])@ahead[k]) for k in range(len(eye))]
    outline, leaves, boxes, middles = [], [], [], []
    rows, cols, count = 40, 15, 14                                                  # of a leaf; how many leaves
    i, j = np.meshgrid([0, 5, 10, 15, 19, 23, 27, 30, 33, 35, 37, 39], [0, 7, 14], indexing="ij")
    n = (i*cols + j)
    quads = [(n[a, b], n[a + 1, b], n[a, b + 1], n[a, b + 1], n[a + 1, b], n[a + 1, b + 1]) for a in range(11) for b in range(2)]
    corners = np.concatenate([np.array(quads).reshape(-1) + m*rows*cols for m in range(count)])
    i, j = np.meshgrid([0, 9, 18, 27, 37, 47], np.arange(0, 20, 5), indexing="ij")
    n = count*rows*cols + i*20 + j
    corners = np.r_[corners, np.array([(n[a, b], n[a + 1, b], n[a, (b + 1) % 4], n[a, (b + 1) % 4], n[a + 1, b], n[a + 1, (b + 1) % 4]) for a in range(5) for b in range(4)]).reshape(-1)]
    for k in range(len(eye)):
        c = seen(middle, k)
        d = seen(body[::2], k) - c
        reach, slot = np.zeros(256), np.round(np.arctan2(d[:, 1], d[:, 0])/TAU*256).astype(int) % 256
        np.maximum.at(reach, slot, np.hypot(d[:, 0], d[:, 1]))
        outline.append(reach), middles.append(c)
        q = seen(crowns[k][corners], k)
        leaves.append(q), boxes.append((*(q.min(0) - .05), *(q.max(0) + .05)))
    pad = np.zeros((len(eye), 1))
    view = np.stack([np.hstack([v, pad]) for v in (eye, right, up, ahead)] + [np.array(boxes)], 1).astype(np.float32)
    middles = np.array(middles)
    focus = over_time(far)
    aperture = .075
    most = X.clip(.5*aperture*X.maximum((9.8 - focus)/9.8, 0)*4/(focus*HALF), .02, .45)
    balls = np.array(balls, float)
    table = np.zeros((260, 4))
    table[:len(balls)] = balls[:260]
    return P.ShaderEffect(LOOK, "Lens", eye=view, outline=np.array(outline, np.float32)[..., None], leaves=np.array(leaves, np.float32), balls=table.tolist(), count=len(balls),
                          corners=len(corners), moments=len(eye), moment=(X.time() - T0)*RATE, middle=(over_time(middles[:, 0]), over_time(middles[:, 1])),
                          aperture=aperture, focus=focus, half=HALF, wall=3.0, most=most)


if __name__ == "__main__":
    P.run(build())
