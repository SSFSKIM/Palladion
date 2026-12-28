"""The inside of one half of a nose, in numbers: x from the septum to the side wall, y from the throat to the nostril, z up.

Every slice across y is one closed curve: roof, middle turbinate, the inferior turbinate that is swollen, floor, septum. `s` says
how far each slice has shrunk. From the slices follow the mesh, the daylight that comes through the air (`daylight`) and what of it
soaks through the flesh.
"""

import math

import numpy as np
from scipy import ndimage

Y0, Y1 = -8.5, 8.3                      # throat, nostril
FRONT, BACK = 4.7, -3.7                 # the ends of the swollen turbinate
NOSTRIL = (.95, 8.3, 1.35)              # the middle of the opening
OPEN = (.82, 1.2)                       # its half width and half height
ENTRY = np.array([1.95, -1.5, 1.62])    # the deepest place of the needle's tip
WAY = np.array(NOSTRIL) - ENTRY
WAY = WAY / np.linalg.norm(WAY)


def ease(a, b, x):
    u = np.clip((x - a)/(b - a), 0, 1)
    return u*u*(3 - 2*u)


def soft_above(x, low, k):
    """x, held softly above `low`."""
    d = (x - low)/k
    return low + k*np.logaddexp(0, d)


# ---- time

TIP = ((1.9, 0), (2.6, .5), (4.9, 5.3), (5.5, 6.5), (6.1, 7.1), (6.9, 9.6), (7.7, 15))   # seconds, and how far the needle is drawn back


def tip_way(t):
    """How far the needle has been drawn back at t: through the points, smoothly."""
    a = np.array(TIP)
    from scipy.interpolate import PchipInterpolator
    t = np.asarray(t, float)
    return PchipInterpolator(np.r_[-2, 0, a[:, 0], 8.2, 9], np.r_[0, 0, a[:, 1], 17, 17])(np.clip(t, -2, 9))


def shrunk(y, t):
    """0 swollen, 1 drawn in. It goes from the throat's end to the nostril's behind the tip, first fast, then slowly, and rings a little."""
    late = t - (1.85 + .345*(np.clip(y, BACK, FRONT) - BACK))
    u = np.clip(late/2.3, 0, 1)
    body = 1 - (1 - u)**2.6*(1 + 1.2*u)
    since = np.maximum(late - 1.2, 0)
    return np.clip(body, 0, 1) + .03*np.exp(-since*1.6)*np.sin(7.5*since)


def beat(t):
    """The heart, 64 a minute: a quick swell that sinks."""
    u = np.mod(np.asarray(t) + .28, .94)/.94
    return np.exp(-((u - .16)/.09)**2) + .4*np.exp(-((u - .42)/.12)**2)


# ---- shape

WALL_IN, BULB_M, BULB_I = 0, 8, 11


def waves(seed, count, low, high):
    r = np.random.default_rng(seed)
    k = r.normal(size=(count, 3))
    k /= np.linalg.norm(k, axis=1)[:, None]
    f = np.exp(r.uniform(math.log(low), math.log(high), count))
    return k*(2*math.pi/f)[:, None], r.uniform(0, 2*math.pi, count), (f/f.max())**.8


WAVES = [waves(3, 22, 1.2, 2.8), waves(5, 40, .26, .62), waves(9, 34, .75, 1.35)]


def rough(p, which):
    k, ph, a = WAVES[which]
    out = np.zeros(p.shape[:-1])
    for kk, pp, aa in zip(k, ph, a):
        out += aa*np.sin(p @ kk + pp)
    return out/np.sqrt((a**2).sum()/2)


def septum(y, z):
    return .10*np.sin(.55*y + .8)*np.sin(.75*z + .2) + .03*np.sin(1.7*y + 1.3*z)


def floor(x, y):
    return .05*np.sin(.9*y) + .10*((x - 1.4)/1.4)**2


def controls(y, s, pulse=0.0):
    """The control points of the slices: len(y) x count x 2, and which of them are the inferior turbinate's."""
    n = len(y)
    out = []
    o = np.ones(n)

    def put(x, z):
        out.append(np.stack([x*o, z*o], -1))

    # how much each turbinate is there
    e = np.where(y < -1.6, np.sqrt(np.clip(1 - ((y + 1.6)/(BACK + 1.6))**2, 0, 1)), np.where(y > 2.7, np.sqrt(np.clip(1 - ((y - 2.7)/(FRONT - 2.7))**2, 0, 1)), 1))
    m = np.where(y < -1.4, np.sqrt(np.clip(1 - ((y + 1.4)/1.7)**2, 0, 1)), np.where(y > 1.8, np.sqrt(np.clip(1 - ((y - 1.8)/2.0)**2, 0, 1)), 1))
    put(.42, 6.0); put(.95, 5.75); put(1.45, 5.2)
    # middle turbinate
    cx, cz, rx, rz = 1.22 + .06*s, 3.98 + .10*s, .56 - .06*s, .72 - .08*s
    wall = [(1.75, 4.85), (1.9, 4.6), (2.05, 4.4), (2.15, 4.2), (2.25, 4.05), (2.33, 3.95), (2.42, 3.85), (2.5, 3.75)]
    for (wx, wz), a in zip(wall, np.radians([78, 118, 158, 198, 238, 278, 318, 352])):
        put(wx + m*(cx + rx*np.cos(a) - wx), wz + m*(cz + rz*np.sin(a) - wz))
    put(2.35 + .15*(1 - m), 4.0 - .35*(1 - m)); put(2.72, 3.55); put(2.95, 3.2)
    # inferior turbinate
    first = len(out)
    grow = 1 + .022*pulse
    cx, cz = 1.50 + .72*s, 1.56 + .20*s
    rx, rz = (1.66 - .96*s)*grow, (1.60 - .96*s)*grow
    wall = [(3.02, 2.9), (3.05, 2.7), (3.07, 2.5), (3.08, 2.3), (3.08, 2.1), (3.08, 1.9), (3.07, 1.7), (3.05, 1.5), (3.02, 1.35)]
    lean = np.array([58, 90, 124, 158, 192, 226, 260, 296, 332])
    for (wx, wz), a in zip(wall, np.radians(lean)):
        flat = 1 - .10*s*np.cos(a - 3.6)                       # it curls a little under itself as it shrinks
        put(wx + e*(cx + flat*rx*np.cos(a) - wx), wz + e*(cz + rz*np.sin(a) - wz))
    last = len(out)
    under = e*(1 - s)
    put(3.0 - .15*e + .12*under, 1.75 - .53*(1 - e) - .3*under); put(3.02 + .14*e, 1.35 - .3*under - .3*(1 - e)); put(3.0 + .12*e, .75 - .15*under); put(2.85, .28); put(2.3, .06)
    put(1.6, 0.0); put(.95, .02); put(.4, .06); put(.08, .22)
    left = len(out)
    for z in (.7, 1.3, 1.9, 2.5, 3.1, 3.7, 4.3, 4.9, 5.4):
        put(0, z)
    put(.12, 5.85)
    c = np.stack(out, 1)
    # towards the nostril it becomes a round way out
    count = c.shape[1]
    a = math.pi/2 - 2*math.pi*(np.arange(count) - 1)/count
    ring = np.stack([NOSTRIL[0] + 1.06*OPEN[0]*np.cos(a), NOSTRIL[2] + 1.06*OPEN[1]*np.sin(a)], -1)
    wide = 1 + .30*np.exp(-((y - 6.3)/.8)**2)
    ring = np.array([NOSTRIL[0], NOSTRIL[2]]) + (ring - np.array([NOSTRIL[0], NOSTRIL[2]]))*wide[:, None, None]
    w = ease(4.2, 7.0, y)[:, None, None]
    c = c*(1 - w) + ring*w
    # towards the throat it widens
    w = np.clip((-4.2 - y)/4, 0, 1)[:, None, None]**2
    mid = np.array([1.5, 2.6])
    c = mid + (c - mid)*(1 + .35*w)
    return c, (first, last, left)


def spline(count, per):
    """Weights of a closed cubic B-spline: count*per points by count controls."""
    B = np.zeros((count*per, count))
    for i in range(count):
        for j in range(per):
            t = j/per
            w = np.array([(1 - t)**3, 3*t**3 - 6*t*t + 4, -3*t**3 + 3*t*t + 3*t + 1, t**3])/6
            for q in range(4):
                B[i*per + j, (i + q - 1) % count] += w[q]
    return B


COUNT = controls(np.zeros(1), np.zeros(1))[0].shape[1]
SPANS = controls(np.zeros(1), np.zeros(1))[1]


def slices(y, t, per, rest=None):
    """Points of the slices at second t: len(y) x N x 3. `rest` is the shape at rest, by which the unevenness is fixed to it."""
    s = shrunk(y, t)
    c, (first, last, left) = controls(y, s, beat(t))
    B = spline(COUNT, per)
    p = np.einsum("ni,yic->ync", B, c)
    own = np.concatenate([p[..., :1], np.broadcast_to(y[:, None, None], p.shape[:2] + (1,)), p[..., 1:]], -1)
    rest = own if rest is None else rest
    d = np.roll(p, -1, 1) - np.roll(p, 1, 1)
    nrm = np.stack([-d[..., 1], d[..., 0]], -1)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True) + 1e-9          # clockwise in x and z: this points out of the flesh, or into it
    param = np.arange(COUNT*per)/per
    bulb = ease(first - 1, first + 1, param)*(1 - ease(last - 1.5, last + .5, param))
    fades = 1 - .6*ease(4.5, 7, y)[:, None]
    big, small = rough(rest, 0), rough(rest, 1)
    S = np.clip(s, 0, 1)[:, None]
    amount = fades*((.018 + .055*bulb*(1 - .85*S))*big + (.003 + bulb*(.008 - .006*S))*small)
    # swollen, it is in lobes, like a mulberry, with furrows between them
    lobes = np.sqrt(rough(rest, 2)**2 + .05) - .85
    amount = amount - bulb*(ease(BACK - .1, BACK + 1, y)*(1 - ease(FRONT - 1.4, FRONT, y)))[:, None]*(.085 - .068*S)*lobes
    p = p + nrm*amount[..., None]
    # what touches is pressed flat
    side = 1 - ease(last - .5, last + 1.5, param)
    hold = 1 - ease(4.3, 5.2, y)[:, None]
    x1, x2 = soft_above(p[..., 0], septum(y[:, None], p[..., 1]) + .035, .045), p[..., 0] + septum(y[:, None], p[..., 1])*ease(left - 1.5, left + .5, param)*(1 - ease(COUNT - 2, COUNT, param))
    x = side*x1 + (1 - side)*x2
    z1, z2 = soft_above(p[..., 1], floor(p[..., 0], y[:, None]) + .03, .04), p[..., 1] + floor(p[..., 0], y[:, None])*ease(last + 1, last + 4, param)*(1 - ease(left - 1, left + 1, param))
    z = side*z1 + (1 - side)*z2
    p = np.stack([p[..., 0] + hold*(x - p[..., 0]), p[..., 1] + hold*(z - p[..., 1])], -1)
    return np.concatenate([p[..., :1], np.broadcast_to(y[:, None, None], p.shape[:2] + (1,)), p[..., 1:]], -1)


def furrows(rest, per):
    """How deep each point of the mesh lies between two lobes, 0 to 1."""
    first, last, _ = SPANS
    param = np.arange(COUNT*per)/per
    bulb = ease(first - 1, first + 1, param)*(1 - ease(last - 1.5, last + .5, param))
    y = rest[..., 1]
    return bulb*ease(BACK - .1, BACK + 1, y)*(1 - ease(FRONT - 1.4, FRONT, y))*np.exp(-(rough(rest, 2)/.30)**2)


def rows(count):
    """Where the mesh has its slices: closer where the turbinate is."""
    u = np.linspace(Y0, Y1, 4000)
    dense = 1 + 1.6*np.exp(-((u + .5)/3.6)**4)
    c = np.cumsum(dense)
    return np.interp(np.linspace(c[0], c[-1], count), c, u)


def faces(ny, n):
    """The closed tube with its seam open, so that a picture on it has one."""
    i, j = np.meshgrid(np.arange(ny - 1), np.arange(n), indexing="ij")
    a, b, c, d = i*(n + 1) + j, i*(n + 1) + j + 1, (i + 1)*(n + 1) + j + 1, (i + 1)*(n + 1) + j
    return np.concatenate([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([a, c, d], -1).reshape(-1, 3)])


# ---- light

GX, GZ, GY = np.linspace(-.35, 3.45, 77), np.linspace(-.3, 6.2, 131), np.linspace(-7.2, Y1, 110)


def air(t, per=10):
    """Where there is air: y by z by x, 1 or 0."""
    p = slices(GY, t, per)
    x, z = p[..., 0], p[..., 2]
    x2, z2 = np.roll(x, -1, 1), np.roll(z, -1, 1)
    flip = np.zeros((len(GY), len(GZ), len(GX) + 1), np.int32)
    dx = GX[1] - GX[0]
    for j, h in enumerate(GZ):
        cross = (z <= h) != (z2 <= h)
        k, e = np.nonzero(cross)
        at = x[k, e] + (h - z[k, e])/(z2[k, e] - z[k, e])*(x2[k, e] - x[k, e])
        np.add.at(flip, (k, j, np.clip(np.ceil((at - GX[0])/dx).astype(int), 0, len(GX))), 1)
    return (np.cumsum(flip, -1)[..., :-1] % 2).astype(np.float32)


def daylight(open_):
    """The light of the nostril at each place of the air: each point of the opening sends its light from slice to slice."""
    r = np.random.default_rng(1)
    out = np.zeros_like(open_)
    dx, dz = GX[1] - GX[0], GZ[1] - GZ[0]
    zi, xi = np.meshgrid(np.arange(len(GZ)), np.arange(len(GX)), indexing="ij")
    spots = 16
    for k in range(spots):
        a, q = k*2.399963, math.sqrt((k + .5)/spots)
        lx, lz = NOSTRIL[0] + .9*OPEN[0]*q*math.cos(a), NOSTRIL[2] + .9*OPEN[1]*q*math.sin(a)
        ly = Y1 + .25
        through = np.ones(open_.shape[1:], np.float32)
        for i in range(len(GY) - 1, -1, -1):
            if i < len(GY) - 1:
                f = (ly - GY[i + 1])/(ly - GY[i])                  # where the way to the light goes through the slice before
                X = lx + (GX[xi] - lx)*f
                Z = lz + (GZ[zi] - lz)*f
                through = ndimage.map_coordinates(through, [(Z - GZ[0])/dz, (X - GX[0])/dx], order=1, mode="constant")
            through = through*open_[i]
            far2 = (GX[xi] - lx)**2 + (GZ[zi] - lz)**2 + (ly - GY[i])**2
            out[i] += through*(ly - GY[i])**2/far2**2
    return out/spots


def soaked(open_, light, steps=60, deep=.5):
    """What of it soaks through the flesh, as light spreads in it."""
    hx, hz, hy = GX[1] - GX[0], GZ[1] - GZ[0], GY[1] - GY[0]
    wx, wz, wy = 1/hx**2, 1/hz**2, 1/hy**2
    total = 2*(wx + wz + wy) + 1/deep**2
    light = light + .55*open_*ndimage.gaussian_filter(light, (1.1/hy, 1.1/hz, 1.1/hx))       # what the walls throw on
    f = light.copy()
    flesh = open_ < .5
    for _ in range(steps):
        g = np.pad(f, 1, mode="edge")
        n = (wy*(g[2:, 1:-1, 1:-1] + g[:-2, 1:-1, 1:-1]) + wz*(g[1:-1, 2:, 1:-1] + g[1:-1, :-2, 1:-1]) + wx*(g[1:-1, 1:-1, 2:] + g[1:-1, 1:-1, :-2]))/total
        f = np.where(flesh, n, light)
    return f


def spread(open_, light):
    """The light of the air carried a little way into the flesh, so that a table read between its places is whole at the surface."""
    out, there = light*open_, open_.astype(np.float32)
    for _ in range(3):
        a, b = ndimage.gaussian_filter(out*there, .9), ndimage.gaussian_filter(there, .9)
        new = (there < .5) & (b > .04)
        out = np.where(new, a/np.maximum(b, 1e-6), out)
        there = np.where(new, 1, there).astype(np.float32)
    return ndimage.gaussian_filter(out*there, .7)/np.maximum(ndimage.gaussian_filter(there, .7), .25)


def read(volume, p, order=1):
    """A volume (y by z by x) at points x, y, z."""
    at = [(p[..., 1] - GY[0])/(GY[1] - GY[0]), (p[..., 2] - GZ[0])/(GZ[1] - GZ[0]), (p[..., 0] - GX[0])/(GX[1] - GX[0])]
    return ndimage.map_coordinates(volume, at, order=order, mode="nearest")


# ---- the skin's picture

LONG = 25.0                             # how long a slice is, for the picture's proportions


def noise(shape, size, low, high, seed, slope=1.0):
    """Even noise that repeats at its edges, of waves from `low` to `high` long; `size` is what it covers."""
    r = np.random.default_rng(seed)
    f = np.fft.rfft2(r.normal(size=shape).astype(np.float32))
    ky, kx = np.fft.fftfreq(shape[0], size[0]/shape[0])[:, None], np.fft.rfftfreq(shape[1], size[1]/shape[1])[None]
    k = np.hypot(kx, ky) + 1e-9
    band = k**-slope*np.exp(-(k*low)**4)*(1 - np.exp(-(k*high)**4))
    out = np.fft.irfft2(f*band, shape).astype(np.float32)
    return out/out.std()


def vessels(seed=11, trunks=230):
    """Trees of vessels on the unrolled skin: rows of across, along, radius."""
    r = np.random.default_rng(seed)
    along = Y1 - Y0
    todo = [((k + r.uniform(0, 1))*LONG/trunks*13 % LONG, (k*.618 % 1)*along, r.choice([-1, 1])*math.pi/2 + r.normal(0, .35), r.uniform(.006, .022)*(1.5 if k % 9 == 0 else 1), 0) for k in range(trunks)]
    pts, step = [], .012
    while todo:
        x, y, a, w, gen = todo.pop()
        n = int(r.uniform(.6, 1.5)*(150*w/.02 if gen else 420))
        bend, ahead = 0.0, a
        for i in range(n):
            bend = .93*bend + r.normal(0, .035 if gen < 2 else .055)
            a += bend*.30 - .035*(a - ahead)
            x, y = x + step*math.cos(a), y + step*math.sin(a)
            w *= 1 - .0012 - .0009*gen
            pts.append((x, y, w*(1 + .12*math.sin(i*.21 + a))))
            if w < .0032:
                break
            if r.random() < .016 + .006*gen and gen < 5:
                side = r.choice([-1, 1])
                todo.append((x, y, a + side*r.uniform(.45, 1.25), w*r.uniform(.45, .8), gen + 1))
                a -= side*.12
    return np.array(pts)


def skin(high=4096, wide=4096):
    """Two pictures of the unrolled skin, rows along y and columns round the slice: blood and vessels, and the way it faces."""
    along = Y1 - Y0
    size = (along, LONG)
    v = vessels()
    px = np.array([wide/LONG, high/along])
    fine, deep = np.zeros((high, wide), np.float32), np.zeros((high, wide), np.float32)
    for a, b in ((0, .0045), (.0045, .007), (.007, .011), (.011, .018), (.018, .03), (.03, .06)):
        take = v[(v[:, 2] >= a) & (v[:, 2] < b)]
        if not len(take):
            continue
        mask = np.ones((high, wide), bool)
        i, j = np.floor(take[:, 1]*px[1]).astype(int), np.floor(take[:, 0]*px[0]).astype(int) % wide
        ok = (i >= 0) & (i < high)
        mask[i[ok], j[ok]] = False
        d = ndimage.distance_transform_edt(mask, sampling=(1/px[1], 1/px[0])).astype(np.float32)
        w = .5*(a + b)
        line = np.clip(1.15 - d/(w + .0045), 0, 1)
        fine = np.maximum(fine, line*(.45 + .55*min(w/.02, 1)))
        if w > .009:
            deep = np.maximum(deep, np.exp(-(d/(1.6*w + .012))**2)*min(w/.02, 1))
    fine, deep = (ndimage.gaussian_filter(a, (1.7, 1.2), mode="wrap") for a in (fine, deep))
    near = ndimage.gaussian_filter(fine, 26, mode="wrap")
    blood = .5 + .16*noise((high, wide), size, .5, 3.0, 21, 1.4) + .07*noise((high, wide), size, .07, .4, 22, 1.2) + 1.0*(near - near.mean())
    h = .0115*noise((high, wide), size, .14, .60, 31, 1.6) + .0007*noise((high, wide), size, .03, .12, 32, 1.2) + .006*ndimage.gaussian_filter(deep, 2, mode="wrap")
    gu, gv = (np.roll(h, -1, 1) - np.roll(h, 1, 1))*px[0]/2, np.gradient(h, axis=0)*px[1]
    n = np.stack([-gu, -gv, np.ones_like(h)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    rgba = lambda *c: (np.clip(np.stack([*c, np.ones_like(h)], -1), 0, 1)*255 + .5).astype(np.uint8)[::-1]
    return rgba(blood, fine, deep), rgba(*(.5 + .5*n[..., i] for i in range(3)))


def pores(n=1024, size=1.0):
    """A small piece of the wet film's unevenness, to be laid many times over."""
    h = .0022*noise((n, n), (size, size), .018, .085, 41, 1.0) + .00045*noise((n, n), (size, size), .006, .018, 42, .8)
    g = [(np.roll(h, -1, a) - np.roll(h, 1, a))*n/size/2 for a in (1, 0)]
    v = np.stack([-g[0], -g[1], np.ones_like(h)], -1)
    v /= np.linalg.norm(v, axis=-1, keepdims=True)
    return (np.clip(np.concatenate([.5 + .5*v, np.ones((n, n, 1))], -1), 0, 1)*255 + .5).astype(np.uint8)[::-1]


# ---- what moves in the air

def breath(t):
    """How fast the air comes in, and how far it has come: nothing goes by till the way is open."""
    t = np.asarray(t, float)
    return .10 + 7.4*ease(4.85, 5.85, t) - 4.4*ease(6.0, 7.9, t)


def widths(open_):
    """For y by z: where the air begins beside the septum, and how wide it is from there."""
    first = np.argmax(open_ > 0, -1)
    k = np.arange(open_.shape[-1])
    shut = (open_ == 0) & (k[None, None] > first[..., None])
    last = np.where(shut.any(-1), np.argmax(shut, -1), open_.shape[-1])
    none = ~(open_ > 0).any(-1)
    x0, w = GX[0] + (first - .5)*(GX[1] - GX[0]), (last - first)*(GX[1] - GX[0])
    w = np.where(none, 0, w)
    return ndimage.gaussian_filter(x0, (4, 2)), ndimage.gaussian_filter(w, (4, 2))


def plane(m, y, z):
    return ndimage.map_coordinates(m, [(y - GY[0])/(GY[1] - GY[0]), (z - GZ[0])/(GZ[1] - GZ[0])], order=1, mode="nearest")


def motes(count, fps, end, lights, times):
    """Dust in the air: moments by motes, their places, sizes and the light on them, and whether they are there."""
    r = np.random.default_rng(17)
    T = np.arange(int(end*fps) + 2)/fps
    fine = np.linspace(-2, end + 1, 4000)
    gone = np.cumsum(breath(fine))*(fine[1] - fine[0])
    gone = np.interp(T, fine, gone)
    long = 14.2
    start, a, b = r.uniform(0, long, count), r.uniform(.04, .96, count), r.uniform(0, 1, count)
    size = np.exp(r.normal(math.log(.0052), .40, count)).clip(.0026, .013)
    pace = r.uniform(.82, 1.18, count)
    ph, fr = r.uniform(0, 6.28, (6, count)), r.uniform(.25, .9, (6, count))
    maps = [widths(o) for o, _ in lights]
    place, lit, there, streak = [], [], [], []
    before = None
    for k, t in enumerate(T):
        i = int(np.clip(np.searchsorted(times, t, side="right") - 1, 0, len(times) - 2))
        f = float(np.clip((t - times[i])/(times[i + 1] - times[i]), 0, 1))
        d = np.mod(start + gone[k]*pace, long)
        y = 8.1 - d
        go = ease(5.0, 6.0, t)
        wob = lambda q: np.sin(ph[q] + (fr[q]*t + 1.3*fr[q]*d*go)*2*math.pi*.5)
        z = .18 + 2.75*b + .10*wob(0) + .05*wob(1)
        near = ease(4.4, 7.4, y)
        z = z + near*(NOSTRIL[2] + (z - 1.5)*.72 - z)
        x0 = (1 - f)*plane(maps[i][0], y, z) + f*plane(maps[i + 1][0], y, z)
        w = (1 - f)*plane(maps[i][1], y, z) + f*plane(maps[i + 1][1], y, z)
        x = x0 + .07 + np.clip(a + .07*wob(2) + .03*wob(3), .02, .98)*np.maximum(w - .14, 0)
        p = np.stack([x, y, z], -1)
        c = (1 - f)*read(lights[i][1], p) + f*read(lights[i + 1][1], p)
        ok = (w > .2) & (y > -6.6)
        if before is not None:
            ok &= np.abs(y - before) < 2
        before = y
        place.append(p); lit.append(c); there.append(ok); streak.append(1 + 1.9*breath(t)*pace)     # as long as it is fast
    place = np.array(place)
    for axis in (0, 2):                                                    # no way of the air has corners
        place[..., axis] = ndimage.gaussian_filter1d(place[..., axis], 3.0, axis=0, mode="nearest")
    return place.astype(np.float32), size, np.array(lit, np.float32), np.array(there), np.array(streak, np.float32)


def tube(points, radius, sides=8):
    """The skin of a thread through `points` (n x 3), as thick as `radius` says at each."""
    d = np.gradient(points, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True) + 1e-9
    up = np.array([0, 0, 1.0]) if abs(d[:, 2]).max() < .95 else np.array([0, 1.0, 0])
    a = np.cross(d, up)
    a /= np.linalg.norm(a, axis=1, keepdims=True) + 1e-9
    b = np.cross(d, a)
    q = np.arange(sides)*2*math.pi/sides
    return points[:, None] + radius[:, None, None]*(np.cos(q)[None, :, None]*a[:, None] + np.sin(q)[None, :, None]*b[:, None])


def tube_faces(n, sides=8):
    i, j = np.meshgrid(np.arange(n - 1), np.arange(sides), indexing="ij")
    a, b, c, d = i*sides + j, i*sides + (j + 1) % sides, (i + 1)*sides + (j + 1) % sides, (i + 1)*sides + j
    return np.concatenate([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([a, c, d], -1).reshape(-1, 3)])


THREADS = ((-.7, 1.75, 1.0, .022), (-.2, 1.05, .9, .016), (.5, 1.9, 1.15, .024), (.8, 1.3, 1.25, .030), (1.1, 2.1, 1.0, .018), (1.7, 1.5, 1.15, .026), (2.3, 1.0, 1.2, .028),
           (2.75, 2.0, 1.0, .022), (3.2, 1.5, 1.2, .028))   # y, z, how far one stretches before it breaks, how thick


def threads(fps, end, per=13, n=40, sides=8):
    """Slime that sticks to both sides as they part: it draws out, beads and breaks. Moments by points by 3."""
    T = np.arange(int(end*fps) + 2)/fps
    ys = np.array([a[0] for a in THREADS])
    rest = slices(ys, 0.0, per)
    left = SPANS[2]*per
    ends = []
    for k, (y, z, _, _) in enumerate(THREADS):
        on = np.arange((SPANS[0])*per, (SPANS[1])*per)
        i = on[np.argmin(np.hypot(rest[k, on, 2] - z, 1.5*(rest[k, on, 0])))]
        off = np.arange(left, left + 9*per)
        j = off[np.argmin(np.abs(rest[k, off, 2] - z + .05))]
        ends.append((i, j))
    out, feet, snap = [], [], [None]*len(THREADS)
    u = np.linspace(0, 1, n)
    for t in T:
        p = slices(ys, t, per, rest)
        moment, foot = [], []
        for k, (y, z, far, thick) in enumerate(THREADS):
            thick = 1.35*thick
            b, a = p[k, ends[k][0]], p[k, ends[k][1]]
            w = np.linalg.norm(b - a)
            if snap[k] is None and (w > far or t > 5.1 + .07*k):
                snap[k] = t
            since = 0 if snap[k] is None else t - snap[k]
            left_ = 1.0 if snap[k] is None else math.exp(-since/.075)
            grown = ease(.16, .34, w)
            a, b = a - .06*(b - a)/max(w, .1), b + .06*(b - a)/max(w, .1)          # rooted in the flesh
            for half in (0, 1):
                s = (u*.5 if half == 0 else 1 - u*.5)
                s = s*left_ if half == 0 else 1 - (1 - s)*left_
                q = a + (b - a)*s[:, None]
                sag = .11*w*(4*s*(1 - s))
                q[:, 2] -= sag*(1 + 1.5*(1 - left_)) + (1 - left_)*.10*u*min(since*2, 1)
                q[:, 1] -= .10*breath(t)*(1 - left_)*u*.15
                thin = 1/math.sqrt(1 + 2.5*w)
                out_ = np.maximum(u*.5*np.linalg.norm(b - a) - .06, 0)             # how far from the skin: there it spreads into a foot
                r = thick*(.36*thin + 1.5*np.exp(-out_/.030) + .55*np.exp(-out_/.12))
                bead = ease(.55*far, far, w)
                r = r*(1 + 1.1*bead*np.maximum(np.sin((s + .13*k)*w*46), 0)**4)
                if snap[k] is not None:                       # what is left draws together into a drop
                    r = r + thick*.9*(1 - left_)*np.exp(-((u - .93)/.12)**2)*math.exp(-since/1.2) + thick*.5*(1 - left_)
                    grown = grown*math.exp(-(since/.20)**2)
                r = r*grown*np.where(u > .985, .05 if snap[k] is not None else 1, 1)
                moment.append(tube(q, np.maximum(r, 1e-5), sides).reshape(-1, 3))
                foot.append(np.repeat(np.exp(-out_/.028), sides))
        out.append(np.concatenate(moment))
        feet.append(np.concatenate(foot))
    f = tube_faces(n, sides)
    return np.array(out, np.float32), np.array(feet, np.float32), np.concatenate([f + k*n*sides for k in range(2*len(THREADS))])


def hairs(fps, end, count=90, n=12, sides=6):
    """The hairs behind the nostril, that lean in as the air goes by."""
    r = np.random.default_rng(23)
    y = 7.8 - 2.3*r.uniform(0, 1, count)**1.4
    ring = slices(y, 0.0, 6)
    low = r.uniform(0, 1, count) < .62                                    # most stand on the floor and the outer side
    j = (np.where(low, .28 + .42*r.uniform(0, 1, count), r.uniform(0, 1, count))*ring.shape[1]).astype(int) % ring.shape[1]
    root = ring[np.arange(count), j]
    mid = np.stack([np.full(count, NOSTRIL[0]), y, np.full(count, NOSTRIL[2])], -1)
    into = mid - root
    into /= np.linalg.norm(into, axis=1, keepdims=True)
    side = np.cross(into, [0, 1.0, 0])
    long, thick = .22 + .75*r.uniform(0, 1, count)**1.5, r.uniform(.006, .015, count)
    lean, curl, phase = r.uniform(-.2, 1.3, count), r.normal(0, 1.0, count), r.uniform(0, 6.28, (2, count))
    u = np.linspace(0, 1, n)
    T = np.arange(int(end*fps) + 2)/fps
    out = []
    for t in T:
        v = float(breath(t - .1))
        push = .115*v + .012*v*np.sin(phase[0] + 17*t) + .012*np.sin(phase[1] + 1.4*t)
        moment = []
        for k in range(count):
            way = into[k] + np.outer(u, side[k]*curl[k]) + np.outer(u**1.0, [0, lean[k] - 1.6*push[k], 0])
            way /= np.linalg.norm(way, axis=1, keepdims=True)
            pts = root[k] - .03*into[k] + np.concatenate([np.zeros((1, 3)), np.cumsum(way[:-1]*long[k]/(n - 1), 0)])
            moment.append(tube(pts, thick[k]*(1 - .85*u), sides).reshape(-1, 3))
        out.append(np.concatenate(moment))
    f = tube_faces(n, sides)
    return np.array(out, np.float32), np.concatenate([f + k*n*sides for k in range(count)])
