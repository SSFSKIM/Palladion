"""Shot 4's plan: every number that the picture and the engine's version share, as functions of the time in seconds. numpy alone.
Lengths in Earth radii. The frame is the Earth's: x to longitude 0, y to 90 E, z to the North Pole; longitudes in degrees, east +.

    0.0  close over the Atlantic: wind, cloud, the day's edge; the ship leaves the Channel          3.3  she is in Jamaica
    2.5  the camera rises; from London westwards the hour lines stand up, one after another; noon is the gold one
    3.6  cloud goes, then wind, then colour, from the Pole outwards; the line of the coasts is left
    5.6  above the Pole. Noon is at London: 12. It leaves a hand there and goes on to the ship, an hour a slice
    7.9  noon is with the ship: 76.8 degrees, 5 h 7 min. Hold"""
import math, numpy as np
A = np.asarray
N, FPS = 216, 24
KINGSTON, DECL, HOUR = -76.79, -20.3, 15.          # degrees east; the sun's height on 19 January (mean noon: no equation of time); degrees an hour
GST0 = 19.88                                       # sidereal hours at Greenwich, mean noon of 19 January
def clamp(x, a=0., b=1.): return np.minimum(np.maximum(x, a), b)
def smooth(a, b, x): t = clamp((x - a) / (b - a)); return t * t * (3 - 2 * t)
def smoother(a, b, x): t = clamp((x - a) / (b - a)); return t * t * t * (t * (6 * t - 15) + 10)
def geo(lon, lat, r=1.):
    lo, la = np.radians(lon), np.radians(lat); return np.stack(np.broadcast_arrays(np.cos(la) * np.cos(lo) * r, np.cos(la) * np.sin(lo) * r, np.sin(la) * r), -1)
def unit(v): v = A(v, float); return v / np.linalg.norm(v, axis=-1, keepdims=True)
def hermite(t, a, b, p, q, m, n):
    "from p with speed m at a to q with speed n at b, no jolt at either end (quintic)"
    h = b - a; u = clamp((t - a) / h); u3 = u ** 3; return p + (q - p) * u3 * (10 - 15 * u + 6 * u * u) + m * h * u * (1 - u) ** 3 * (1 + 3 * u) - n * h * (1 - u) * u3 * (1 + 3 * (1 - u))

CUT, EVEN = None, False                            # for the variants: a cut to the diagram at this second; everything at once and at an even speed
def at_cut(t): return t if CUT is None or t >= CUT else 0.
# -- the sun and the hand ----------------------------------------------------------------------
LEAVE, REACH = 5.9, 8.15                           # noon leaves London, noon reaches the ship
BEAT = .8                                          # the hand waits a little at each hour: how much of its speed it gives up there
def _beat(q): return q - BEAT * HOUR / (2 * math.pi) * np.sin(2 * math.pi * q / HOUR)
_q = np.linspace(0, 90, 9001); _qe = float(np.interp(-KINGSTON, _beat(_q), _q))
def noon(t):
    "the longitude where it is noon"
    if EVEN: return KINGSTON * clamp((t - LEAVE) / (REACH - LEAVE))
    v = -.8; return np.where(t < LEAVE, v * (np.minimum(t, LEAVE) - LEAVE), -_beat(hermite(t, LEAVE, REACH, 0., _qe, -v / (1 - BEAT), 0.)))
def sun(t): return geo(noon(t), DECL)
def gmt(t): return 12 - noon(t) / HOUR

# -- the voyage: Portsmouth, the Channel, Madeira, the trade winds, Port Royal (HMS Deptford, 18 November 1761 to 19 January 1762) -----
ROUTE = A([(-1.1, 50.7), (-3.2, 49.9), (-6.2, 48.6), (-10., 45.2), (-13.2, 40.6), (-15.6, 36.2), (-16.9, 32.6), (-19.6, 28.6), (-24.6, 24.2), (-31., 20.2), (-39., 17.4), (-47.5, 15.7), (-55., 15.0), (-61.1, 15.05), (-66.5, 15.7), (-72., 16.7), (KINGSTON, 17.9)])
def _spline(P, m):
    P = np.concatenate([2 * P[:1] - P[1:2], P, 2 * P[-1:] - P[-2:-1]]); out = []
    for i in range(1, len(P) - 2):
        u = np.linspace(0, 1, m, endpoint=False)[:, None]; a, b, c, d = P[i - 1:i + 3]; out.append(.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u ** 2 + (3 * b - a - 3 * c + d) * u ** 3))
    return np.concatenate(out + [P[-2:-1]])
TRACK = geo(*_spline(ROUTE, 24).T); _s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(TRACK, axis=0), axis=1))]); _s /= _s[-1]
def track(x): x = clamp(A(x, float)); return unit(np.stack([np.interp(x, _s, TRACK[:, i]) for i in range(3)], -1))
def sailed(t): return .05 + .95 * smooth(-1.6, 5.6, t) ** 1.25

# -- the camera --------------------------------------------------------------------------------
def _curve(keys, t):
    "a smooth curve through [(time, values)], at rest at both ends (C1; slopes by the neighbours)"
    xs = A([k[0] for k in keys], float); vs = A([k[1] for k in keys], float); vs = vs[:, None] if vs.ndim == 1 else vs
    if t <= xs[0]: return vs[0]
    if t >= xs[-1]: return vs[-1]
    i = int(np.searchsorted(xs, t, "right") - 1); s = np.zeros_like(vs); h = np.diff(xs)[:, None]; d = np.diff(vs, axis=0) / h
    s[1:-1] = (d[:-1] * h[1:] + d[1:] * h[:-1]) / (h[1:] + h[:-1]); s[0] = DRIFT * d[0]; s[-1] = DRIFT * d[-1] if vs.shape[1] == 1 else 0
    if vs.shape[1] == 1: s[1:-1] = np.where(d[:-1] * d[1:] <= 0, 0, np.sign(d[1:]) * np.minimum(np.abs(s[1:-1]), 3 * np.minimum(np.abs(d[:-1]), np.abs(d[1:]))))      # one number: never past its keys
    u = (t - xs[i]) / h[i, 0]; H = h[i, 0]; return (2 * u ** 3 - 3 * u ** 2 + 1) * vs[i] + (u ** 3 - 2 * u ** 2 + u) * H * s[i] + (3 * u ** 2 - 2 * u ** 3) * vs[i + 1] + (u ** 3 - u ** 2) * H * s[i + 1]
DRIFT = 1.
#        time, (eye lon, lat, log height), look-at (lon, lat, share of the radius), up as a longitude at the horizon mixed by the last number
EYE = [(0., geo(-55., 25.)), (2.2, geo(-54., 31.)), (3.7, geo(-66., 55.)), (4.8, geo(-95., 78.)), (5.9, (0., 0., 1.))]
HIGH = [(0., math.log(.52)), (2.2, math.log(.68)), (3.7, math.log(1.9)), (4.8, math.log(4.7)), (6.0, math.log(7.36)), (9., math.log(7.24))]
AIM = [(0., geo(-51., 38.)), (2.2, geo(-42., 41.)), (3.7, geo(-36., 58., .80)), (4.8, geo(-24., 74., .38)), (5.9, (.075, -.36, 0))]
UP = [(0., geo(-52., 25.)), (2.2, geo(-44, 32)), (3.7, geo(-10., 32.)), (4.8, geo(0., 10.)), (5.9, (1., 0, 0))]
FOCAL = [(0., 27.), (2.2, 28.), (4.9, 57.), (6.0, 66.), (9., 66.)]
def _pose(s):
    e = unit(_curve(EYE, s)) * (1 + math.exp(_curve(HIGH, s)[0])); return e, _curve(AIM, s), unit(_curve(UP, s)), float(_curve(FOCAL, s)[0])
# The keys give the way, not the pace: along it the picture itself is made to move as `PACE` says, in shares of its fastest
def PACE(t):
    if EVEN: return np.ones_like(np.asarray(t, float))
    return (.19 + .81 * smooth(2.2, 4.2, t)) * (1 - smooth(4.7, ARRIVE, t)) + 1e-4
ARRIVE = 6.55; END = 6.0; _way = None
def _paced(t):
    global _way
    if _way is None or _way[2] != EVEN:
        import os; f_ = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shot4_pace.npz'); key = repr((EYE, HIGH, AIM, UP, FOCAL, PACE(np.linspace(0, ARRIVE, 50)).round(9).tolist()))
        if os.path.exists(f_):
            z = np.load(f_)
            if str(z['key']) == key: _way = (z['T'], z['s'], EVEN); return _paced(t)
        d = unit(np.random.default_rng(0).normal(size=(4000, 3))); s = np.linspace(0, END, 481); q = []
        for x in s:
            e, a, u, f = _pose(x); z = unit(e - a); r = unit(np.cross(u, z)); R = np.stack([r, np.cross(z, r), z], 1); p = (d - e) @ R; k = f / 36 * 1920; xy = np.stack([-p[:, 0] / p[:, 2] * k, p[:, 1] / p[:, 2] * k], -1); q.append((xy, (d @ e > 1) & (np.abs(xy[:, 0]) < 960) & (np.abs(xy[:, 1]) < 540)))
        go = np.array([0.] + [np.median(np.linalg.norm(b[0] - a[0], axis=1)[a[1] & b[1]]) for a, b in zip(q, q[1:])]).cumsum(); T = np.linspace(0, ARRIVE, 721); w = PACE(T); w = np.concatenate([[0], np.cumsum((w[1:] + w[:-1]) / 2)]); _way = (T, np.interp(w / w[-1] * go[-1], go, s), EVEN)
        try: np.savez(f_, key=key, T=_way[0], s=_way[1])
        except OSError: pass
    return float(np.interp(t, *_way[:2])) if t < ARRIVE else END + (t - ARRIVE)
def camera(t):
    "eye, aim, up, focal length (mm on 36)"
    return _pose(_paced(t if CUT is None else t if t < CUT else max(t, ARRIVE)))
def axes(t):
    e, a, u, f = camera(t); z = unit(e - a); x = unit(np.cross(u, z)); return e, np.stack([x, np.cross(z, x), z], 1), f          # columns: right, up, back
def project(p, t, w=1920, h=1080):
    "pixels and the distance along the view"
    e, R, f = axes(t); q = (A(p) - e) @ R; k = f / 36 * w; return np.stack([w / 2 - q[..., 0] / q[..., 2] * k, h / 2 + q[..., 1] / q[..., 2] * k], -1), -q[..., 2]

# -- the words, in the plane of the equator: x to the right, y up (London) -----
RIM = 1.105                                                           # the measure's circle
LONDON, SHIP, COUNT, DEGREES = (0, 1.135, .088), (1.155, RIM * math.cos(math.radians(KINGSTON)) - .030, .088), (1.150, .700, .27), (1.160, .535, .115)     # x, y of the line they stand on, size

# -- what goes and what comes ------------------------------------------------------------------
def gone(t, a, b): return (float(t >= CUT) if CUT is not None else clamp((t - 2.6) / 3.7)) if CUT is not None or EVEN else smooth(a, b, t)
def cloud(t): return 1 - .45 * gone(t, 3.9, 5.2)                   # how much cloud there is: the thin goes first
def veil(t): return 1 - .91 * gone(t, 4.1, 5.5)                    # and how much of it one sees; a whisper stays, so that it is still the Earth
KEPT = .13                                                            # so much of the photograph stays under the drawing
def wind(t): return 1 - gone(t, 4.5, 5.75)
D0, D1, D2 = 3.95, 1.2, .8
def drawn(t, colat): return smooth(0, 1, (t - D0 - colat / 90 * D1) / D2)      # 0 photograph, 1 drawing; from the Pole outwards
def flat(t): return gone(t, 4.9, 6.3)                                 # how far the lines have become the diagram
def air(t): return 1 - .5 * gone(t, 4.7, 6.1)
def begins(lon):
    "when the hour line at this longitude begins to stand up: London first, then westwards"
    k = ((-lon) % 360) / 15; return 2.15 if EVEN else 2.15 + .062 * abs(k - 24 if k > 17 else k)
def stands(t, lon, u):
    "how high (0 to 1, a little over on the way) an hour line stands at the share u of its length from the equator"
    if CUT is not None: return float(t >= CUT) + 0 * u
    if EVEN: return clamp((t - 2.15) / 3) + 0 * u
    x = clamp((t - begins(lon) - .30 * u) / .75); return 1 - (1 - x) ** 3 + .10 * np.sin(np.pi * x) * (1 - x) * 2
def comes(t, lon, u):
    if CUT is not None: return float(t >= CUT) + 0 * u
    return smooth(0, .4, t - begins(lon) - (0 if EVEN else .30) * u)
_nt = np.linspace(LEAVE, REACH, 400); _nl = noon(_nt)
def when(lon): return float(np.interp(-lon, -_nl, _nt))             # when noon is there, after London

def rush(t): return smooth(3.9, 4.4, t) * (1 - smooth(5.1, 5.9, t))  # while the camera flies the blurred lines near it are held back
def reading(t):
    "what the words say at this moment: the line the hand has passed, in hours and in degrees, so that each pair is true (15 degrees an hour); then the exact end"
    d = int(math.floor(-float(noon(t)) + .5)); return ("5 h 7 min", "76.8\u00b0") if d >= 77 else (f"{d // 15} h", f"{d // 15 * 15}\u00b0") if d >= 15 else ("", "")
