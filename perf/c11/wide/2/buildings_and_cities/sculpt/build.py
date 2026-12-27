"""Everything of the statue that is carved or bolted together, worked out once and kept in `statue.npz`.

    python3 sculpt/build.py [where to keep it] [only these parts: copper head arm hand rest]
"""
from pathlib import Path
import subprocess
import sys

import numpy as np
from scipy.interpolate import RegularGridInterpolator
from scipy.ndimage import gaussian_filter

sys.path.insert(0, str(Path(__file__).resolve().parent))

import arms as A  # noqa: E402
import head as H  # noqa: E402
from robe import D, robe  # noqa: E402
from solid import chain, ball, melt, net  # noqa: E402

HERE = Path(__file__).resolve().parent
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE/"statue.npz"
ONLY = sys.argv[2:]
if not ONLY:                                             # all of it: three at a time, then put together
    shares = [["copper"], ["head"], ["arm", "hand", "rest"]]
    files = [OUT.with_name(f"part{k}.npz") for k in range(len(shares))]
    if any([p.wait() for p in [subprocess.Popen([sys.executable, __file__, str(f), *w]) for f, w in zip(files, shares)]]):
        sys.exit("a part of the statue failed")
    np.savez_compressed(OUT, **{k: v for f in files for k, v in np.load(f).items()})
    for f in files:
        f.unlink()
    sys.exit()
COARSE = 1.
wanted = lambda part: not ONLY or part in ONLY
THICK = .075                                             # of the copper as it is drawn; the real sheet has 2.4 mm
rng = np.random.default_rng(3)

# The sheets: rows of equal height, each row's seams shifted against the next. What opens is a part of each row.
ROW, FIRST, ROWS, WIDE = 2.05, .35, 12, 18.
SHIFT = np.round(rng.uniform(0, 1, 16), 3)
CAMERA = -14.                                            # the side that the film looks from, degrees


def seams(row):
    return (np.arange(-12, 13) + SHIFT[row])*WIDE


def opening(row):
    """The first and last seam of what comes off in a row."""
    z = FIRST + (row + .5)*ROW
    left = np.interp(z, [0, 4, 17, 22, 26], [-78, -80, -78, -68, -48])
    right = np.interp(z, [0, 8, 14, 17.5, 22, 26], [58, 58, 54, 40, 36, 14])
    s = seams(row)
    return s[np.argmin(abs(s - left))], s[np.argmin(abs(s - right))]


def surface(phi, z):
    """Points and outward normals of the robe over a grid of even steps. Its sharpest edges are rounded over about 6 cm, or they
    would run in steps along the grid."""
    dp, dz, more = phi[1] - phi[0], z[1] - z[0], 6
    wide = lambda x, d: np.r_[x[0] - d*np.arange(more, 0, -1), x, x[-1] + d*np.arange(1, more + 1)]
    P, Z = np.meshgrid(wide(phi, dp), wide(z, dz))
    r = gaussian_filter(robe(P, Z), (.055/dz, .055/(4.8*dp)))
    cut = np.s_[more - 1:-more + 1, more - 1:-more + 1]
    P, Z, r = P[cut], Z[cut], r[cut]
    rp, rz = (r[1:-1, 2:] - r[1:-1, :-2])/(2*dp), (r[2:, 1:-1] - r[:-2, 1:-1])/(2*dz)
    P, Z, r = P[1:-1, 1:-1], Z[1:-1, 1:-1], r[1:-1, 1:-1]
    s, c = np.sin(P), -np.cos(P)
    out, round_ = np.stack([s, c, 0*s], -1), np.stack([-c, s, 0*s], -1)
    n = out - (rp/r)[..., None]*round_ - rz[..., None]*np.array((0, 0, 1.))
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    # How deep a place lies in the folds: its distance to the mean of what stands round it, asked at every fourth place.
    w = .32
    a, b = np.linspace(phi[0], phi[-1], max(len(phi)//4, 2)), np.linspace(z[0], z[-1], max(len(z)//4, 2))
    A_, B_ = np.meshgrid(a, b)
    mean = sum(robe(A_ + i*w/5, B_ + j*w) for i, j in ((1, 0), (-1, 0), (0, 1), (0, -1), (2, 0), (-2, 0)))/6
    mean = RegularGridInterpolator((b, a), mean)((np.clip(Z, b[0], b[-1]), np.clip(P, a[0], a[-1])))
    return r[..., None]*out + Z[..., None]*np.array((0, 0, 1.)), n, np.clip(.5 + 1.6*(r - mean), 0, 1), P, Z


def sheet(phi, z, closed=True):
    """A piece of copper with a thickness: its outside, its inside and its rim. value: 0 outside, 1 inside, .5 the rim."""
    p, n, fold, P, Z = surface(phi, z)
    h, w = P.shape
    uv = np.stack([P/D/360 + .5, Z/50], -1)
    q = p - THICK*n
    vs, fs, ns, cs, us = [], [], [], [], []
    k = 0

    def put(p, n, side, fold, uv, turn):
        nonlocal k
        a, f = A.grid(p)
        vs.append(a); fs.append((f if turn else f[:, ::-1]) + k); ns.append(n.reshape(-1, 3)); us.append(uv.reshape(-1, 2))
        cs.append(np.stack([np.full(len(a), side), fold.ravel()], -1)); k += len(a)

    put(p, n, 0., fold, uv, True)
    put(q, -n, 1., fold, uv, False)
    if closed:
        t = np.array((0, 0, 1.))
        for sl, turn, d in ((np.s_[0, :], False, -t), (np.s_[-1, :], True, t)):
            put(np.stack([p[sl], q[sl]]), np.broadcast_to(d, (2, w, 3)), .5, np.stack([fold[sl]]*2), np.stack([uv[sl]]*2), turn)
        for sl, turn, s in ((np.s_[:, 0], True, -1), (np.s_[:, -1], False, 1)):
            a = P[sl]; d = s*np.stack([np.cos(a), np.sin(a), 0*a], -1)
            put(np.stack([p[sl], q[sl]]), np.stack([d, d]), .5, np.stack([fold[sl]]*2), np.stack([uv[sl]]*2), turn)
    return [np.concatenate(x) for x in (vs, fs, ns, cs, us)]


def outward(v, f, n):
    """Triangles turned the way their normals point."""
    a = v[f]; g = np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0])
    back = np.einsum("ij,ij->i", g, n[f].sum(1)) < 0
    f = f.copy(); f[back] = f[back][:, ::-1]
    return f


def join(parts):
    k, out = 0, []
    for p in parts:
        out.append([p[0], p[1] + k, *p[2:]]); k += len(p[0])
    return [np.concatenate(x) for x in zip(*out)]


store = dict(np.load(OUT)) if ONLY and OUT.exists() else {}


def small(name, a):
    """Kept in few bytes: whole numbers over the range that is used, .8 mm for a statue's height."""
    a = np.asarray(a)
    if a.dtype.kind != "f":
        store[name] = a.astype("i4"); return
    lo, hi = a.min(0), a.max(0)
    store[name] = np.round((a - lo)/np.maximum(hi - lo, 1e-9)*65535).astype("u2"); store[name + "_range"] = np.stack([lo, hi])


def keep(name, v, f, n, c=None, uv=None):
    f = outward(v, f, n)
    c = np.zeros((len(v), 2)) + (0, .5) if c is None else c
    uv = np.zeros((len(v), 2)) - 1 if uv is None else uv
    for part, a in dict(v=v, f=f, n=n, c=c, u=uv).items():
        small(f"{name}_{part}", a)
    print(name, len(v), len(f), flush=True)


def copper():
    # ---- the copper
    step = .038*COARSE
    skins, sheets, about = [], [], []
    for row in range(-1, ROWS + 2):
        z0 = -.4 if row < 0 else FIRST + row*ROW
        z1 = FIRST if row < 0 else min(z0 + ROW, 28.4)
        if z0 > 27.8:
            break
        high = max(int((z1 - z0)/step), 3)
        if 0 <= row < ROWS:
            a, b = opening(row)
            cuts = [s for s in seams(row) if a - .1 < s < b + .1]
            for c, d in zip(cuts, cuts[1:]):
                w = max(int((d - c)*D*4.8/step), 8)
                gap = .02
                m = sheet(np.linspace(c*D + gap/5, d*D - gap/5, w), np.linspace(z0 + gap, z1 - gap, high))
                pivot = m[0].mean(0)
                m[0] = m[0] - pivot
                sheets.append(m); about.append((*pivot, .5*(c + d), .5*(z0 + z1), row))
            rest = np.linspace(b*D, (a + 360)*D, int((a + 360 - b)*D*4.8/step))
        else:
            rest = np.linspace(-np.pi, np.pi, int(2*np.pi*4.8/step))
        skins.append(sheet(rest, np.linspace(z0 - .015, z1 + .015, high)))
    keep("skin", *join(skins))
    for k, m in enumerate(sheets):
        m[1] = outward(m[0], m[1], m[2])
    store["sheets_about"] = np.array(about)
    store["sheets_sizes"] = np.array([(len(m[0]), len(m[1])) for m in sheets])
    for i, x in enumerate("vfncu"):
        small("sheets_" + x, np.concatenate([m[i] for m in sheets]))
    print("sheets", len(sheets), len(store["sheets_v"]), flush=True)


def outside(v, f, *rest, deep=.35):
    """Without what lies inside the robe."""
    phi, r = np.arctan2(v[:, 0], -v[:, 1]), np.hypot(v[:, 0], v[:, 1])
    hid = (v[:, 2] < 27.6) & (v[:, 2] > 0) & (r < robe(phi, np.clip(v[:, 2], -.4, 28)) - deep)
    f = f[~hid[f].all(1)]
    used = np.unique(f); new = np.full(len(v), -1); new[used] = np.arange(len(used))
    return (v[used], new[f], *(x[used] for x in rest))


if wanted("copper"):
    copper()


def carved(name, sdf, lo, hi, s, move=(0, 0, 0)):
    if not wanted(name):
        return
    v, f, n = net(sdf, lo, hi, s*COARSE)
    d = np.clip(.5 + 1.2*(sdf(v + .22*n) - .22*.55)/.22, 0, 1)                    # open, or in a groove
    v = v + np.array(move, float)
    v, f, n, d = outside(v, f, n, d)
    keep(name, v, f, n, np.stack([0*d, d], -1))


carved("head", H.head, *H.BOX, .032, A.HEAD)
carved("arm", A.right_arm, (-7.6, -3, 16.8), (-1, 2.9, 39.5), .055)
carved("hand", A.left_hand, (1.5, -7, 15.5), (9, 2, 21), .06)
if not wanted("rest"):
    np.savez_compressed(OUT, **store); sys.exit()
v, f = A.tablet(.028*COARSE)
a = v[f]; g = np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]); n = np.zeros_like(v)
for i in range(3):
    np.add.at(n, f[:, i], g)
n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
keep("tablet", v, f, n)
for name, (v, f) in dict(torch=A.lathe(A.HANDLE, A.TORCH), flame=A.flame(), rays=A.rays()).items():
    small(name + "_v", v); small(name + "_f", f)

# ---- the iron
beams = []


def bar(a, b, w, h=None, up=(0, 0, 1)):
    beams.append((np.asarray(a, float), np.asarray(b, float), w, h or w, np.asarray(up, float)))


def boxes(beams):
    a, b = np.array([x[0] for x in beams]), np.array([x[1] for x in beams])
    w, h = (np.array([x[k] for x in beams])[:, None]/2 for k in (2, 3))
    up = np.array([x[4] for x in beams])
    d = b - a; d /= np.linalg.norm(d, axis=1, keepdims=True)
    up = np.where(np.abs((d*up).sum(1, keepdims=True)) > .98, np.array((1., 0, 0)), up)
    s = np.cross(d, up); s /= np.linalg.norm(s, axis=1, keepdims=True); u = np.cross(s, d)
    c = [e + i*w*s + j*h*u for e in (a, b) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    v = np.stack(c, 1)
    q = np.array([(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (0, 3, 2, 1), (4, 5, 6, 7)])
    # Corners of their own for each face, so that each is flat.
    v = v[:, q.ravel()].reshape(-1, 3)
    k = 4*np.arange(len(v)//4)[:, None]
    return v, facing_out(v, np.concatenate([k + (0, 1, 2), k + (0, 2, 3)]), 24)


def facing_out(v, f, many):
    """Triangles of small closed things, `many` points each, turned to face away from the middle of their thing."""
    mid = np.repeat(v.reshape(-1, many, 3).mean(1), many, 0)
    a = v[f]
    back = np.einsum("ij,ij->i", np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]), a[:, 0] - mid[f[:, 0]]) < 0
    f = f.copy(); f[back] = f[back][:, ::-1]
    return f


def sweep(points, wide, high):
    """A flat bar bent along level points: `wide` across, `high` upright."""
    p = np.asarray(points, float)
    t = np.gradient(p, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True)
    up = np.array((0, 0, 1.))
    if abs(t[len(t)//2] @ up) > .7:
        up = p[len(p)//2]*(1, 1, 0); up = up/np.linalg.norm(up)
    s = np.cross(t, up); s /= np.linalg.norm(s, axis=1, keepdims=True); u = np.cross(s, t)
    c = [p + i*wide/2*s + j*high/2*u for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    vs, fs, k = [], [], 0
    for i in range(4):
        a, f = A.grid(np.stack([c[i], c[(i + 1) % 4]]))
        g = np.cross(a[1] - a[0], a[len(p)] - a[0]); mid = p[0]
        if g @ (c[i][0] - mid) < 0:
            f = f[:, ::-1]
        vs.append(a); fs.append(f + k); k += len(a)
    return np.concatenate(vs), np.concatenate(fs)


TOP = 24.6
half = lambda z: np.interp(z, [0, TOP], [2.62, 1.80])
LEVELS = np.linspace(-.4, TOP, 10)
corner = lambda i, z: np.array(((1, 1, -1, -1)[i]*half(z), (1, -1, -1, 1)[i]*half(z), z))
for i in range(4):
    # A leg: four angle irons laced together.
    sx, sy = np.sign(corner(i, 0)[:2])
    leg = lambda z, a, b: corner(i, z) - np.array((sx*a*.40, sy*b*.40, 0))
    for a, b in ((0, 0), (1, 0), (1, 1), (0, 1)):
        bar(leg(-.4, a, b), leg(TOP, a, b), .12)
    zs = np.arange(-.4, TOP - .4, .62)
    for m, z in enumerate(zs):
        for (a, b), (c, d) in (((0, 0), (1, 0)), ((1, 0), (1, 1)), ((1, 1), (0, 1)), ((0, 1), (0, 0))):
            p, q = ((a, b), (c, d)) if m % 2 else ((c, d), (a, b))
            bar(leg(z, *p), leg(z + .62, *q), .04)
    j = (i + 1) % 4
    for m, z in enumerate(LEVELS):
        a, b = corner(i, z), corner(j, z)
        for dz in (0, .5):
            bar(a + (0, 0, dz), b + (0, 0, dz), .11)
        n = 8
        for k in range(n):
            bar(a + (b - a)*k/n + (0, 0, .5*(k % 2)), a + (b - a)*(k + 1)/n + (0, 0, .5*((k + 1) % 2)), .05)
        if m + 1 < len(LEVELS):
            up = LEVELS[m + 1]
            c, d = corner(i, up), corner(j, up)
            if i != 1:                                                        # the side that we look in by is left open
                bar(a + (0, 0, .5), d, .13, .04, (b - a)); bar(b + (0, 0, .5), c, .13, .04, (b - a))

# From the pylon light struts go to the skin, which they carry like springs.
for m, z in enumerate(LEVELS[:-1] + .25):
    if z < .2:
        continue
    for a in np.arange(-180, 180, 24) + 12*(m % 2):
        front = -86 < a < 58
        r = float(robe(a*D, z)) - .3
        to = np.array((r*np.sin(a*D), -r*np.cos(a*D), z))
        i = np.argmin([np.linalg.norm(corner(i, z) - to) for i in range(4)])
        side = max(abs(to[0]), abs(to[1]))
        on = np.array((to[0]*half(z)/side, to[1]*half(z)/side, z))
        if front:
            continue
        bar(on, to, .075)
        low = on + (0, 0, -2.2)
        bar(low, to, .06)
        for t in (.33, .66):
            bar(on + t*(to - on), low + t*(to - low), .045)
static = boxes(beams)
small("iron_v", static[0]); small("iron_f", static[1])

# The bars that the sheets are riveted to follow every fold.
ribs, cage = [], []
for row in range(0, 26):
    z = FIRST + ROW*row/2
    if z > 25.9:
        break
    k = min(max(int((z - FIRST + .01)//ROW), 0), ROWS - 1)
    a, b = opening(k)
    if row % 2 == 0 and k > 0:
        a1, b1 = opening(k - 1); a, b = max(a, a1), min(b, b1)
    phi = np.linspace(b*D, (a + 360)*D, 170)
    r = robe(phi, z) - .21
    ribs.append(sweep(np.stack([r*np.sin(phi), -r*np.cos(phi), z + 0*r], -1), .05, .12))
    if row % 2 == 0 and row > 0:
        phi = np.linspace(a*D, b*D, 130)
        r = robe(phi, z) - .16
        cage.append(sweep(np.stack([r*np.sin(phi), -r*np.cos(phi), z + 0*r], -1), .06, .09))
for a in np.arange(-180, 180, 10.):
    inside = -84 < a < 52
    z = np.linspace(-.3, 25.6, 110)
    r = robe(a*D + 0*z, z) - .24
    if not inside:
        ribs.append(sweep(np.stack([r*np.sin(a*D), -r*np.cos(a*D), z], -1), .05, .10))
for name, parts in (("ribs", ribs), ("cage", cage)):
    v, f = join(parts)
    small(name + "_v", v); small(name + "_f", f)

# Two stairs wind round one post, one to go up and one to come down.
beams = []
RISE, TURN, R0, R1 = .2, 2*np.pi/16, .14, 1.50
bar((0, 0, -.6), (0, 0, 27), .2)
treads, rails = [], []
for h in range(2):
    n = int(25.4/RISE)
    for k in range(n):
        a, z = h*np.pi + k*TURN, -.4 + k*RISE
        e = np.array((np.cos(a), np.sin(a), 0)); s = np.array((-np.sin(a), np.cos(a), 0))
        top = [e*R0 + s*.05 + (0, 0, z), e*R1 + s*.29 + (0, 0, z), e*R1 - s*.29 + (0, 0, z), e*R0 - s*.05 + (0, 0, z)]
        low = [q - (0, 0, .045) for q in top]
        vs = []
        for q in ((0, 1, 2, 3),):
            vs += [top[i] for i in q[::-1]] + [low[i] for i in q]
        for i in range(4):
            j = (i + 1) % 4; vs += [top[i], top[j], low[j], low[i]]
        vs = np.array(vs); m = 4*np.arange(6)[:, None]
        treads.append([vs, facing_out(vs, np.concatenate([m + (0, 1, 2), m + (0, 2, 3)]), 24)])
        if k % 2:
            bar(e*R1 + (0, 0, z), e*R1 + (0, 0, z + .92), .024)
    a = h*np.pi + np.linspace(0, n - 1, 5*n)*TURN; z = -.4 + np.linspace(0, n - 1, 5*n)*RISE
    for dz, w, tall in ((.92, .05, .05), (-.02, .035, .22)):
        rails.append(sweep(np.stack([(R1 + .02)*np.cos(a), (R1 + .02)*np.sin(a), z + dz], -1), w, tall))
v, f = join(treads); small("treads_v", v); small("treads_f", f)
v, f = join([list(boxes(beams)), *map(list, rails)]); small("rails_v", v); small("rails_f", f)
store["stair"] = np.array((RISE, TURN, R1))


# ---- somebody who climbs: 1.75 m, who looks along +x; the legs go by themselves
def torso(p):
    d = chain(p, [(0, 0, .92), (.02, 0, 1.2), (.03, 0, 1.42)], [.15, .165, .15], .05)
    q = p.copy(); q[..., 1] = np.abs(q[..., 1])
    d = melt(d, chain(q, [(.02, .17, 1.42), (.0, .24, 1.17), (.16, .22, 1.02)], [.065, .05, .042]), .04)
    d = melt(d, ball(p, (-.13, 0, 1.24), (.12, .15, .22)), .03)                  # a small rucksack
    return melt(d, ball(p, (.06, 0, 1.64), (.105, .088, .125)), .05)


def leg(p):
    return chain(p, [(0, 0, 0), (.03, 0, -.44), (-.02, 0, -.86), (.12, 0, -.90)], [.085, .062, .05, .045], .03)


for name, sdf, lo, hi in (("torso", torso, (-.4, -.4, .6), (.4, .4, 1.9)), ("leg", leg, (-.25, -.2, -1), (.3, .2, .2))):
    v, f, n = net(sdf, lo, hi, .03)
    small(name + "_v", v); small(name + "_f", outward(v, f, n)); small(name + "_n", n)

# ---- the windows of the crown, twenty-five of them
panes = []
for a in np.linspace(-84, 84, 25)*D:
    e, s_ = np.array((np.sin(a), -np.cos(a), 0)), np.array((np.cos(a), np.sin(a), 0))
    r = 2.02 + .16*(1.72 - 1.3) + .10
    mid = A.HEAD + (0, .3, 1.72) + e*r; mid[2] -= .16*(mid[1] - A.HEAD[1])
    panes.append((mid - s_*.085, mid + s_*.085, .05, .42, np.array((0, 0, 1.))))
v, f = boxes(panes); small("panes_v", v); small("panes_f", f)

store["seams"] = np.array([ROW, FIRST, WIDE, ROWS]); store["shift"] = SHIFT; store["camera"] = np.array(CAMERA)
np.savez_compressed(OUT, **store)
print("kept", OUT, sum(x.nbytes for x in store.values())//10**6, "MB")
