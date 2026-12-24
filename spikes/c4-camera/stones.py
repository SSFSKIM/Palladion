"""The well of shot 3: a real ring in the camera's space, with the drawing's stones laid on it, its edges inked at the width
of a pen on the screen, and the sun thrown up its inside by the water. Traced with the camera's own lens and shutter."""
import math
import numpy as np
from numba import njit
from lens import SENSOR

@njit(cache=True, fastmath=True)
def _tex(p, a, v, o):
    h, w, _ = p.shape
    x = ((a/(2*math.pi) + .5) % 1.0)*w - .5; y = min(max(v*h - .5, 0.0), h - 1.001)
    i = math.floor(x); j = int(y); fx, fy = x - i, y - j; i0, i1 = int(i) % w, int(i + 1) % w
    for c in range(3): o[c] = (1 - fy)*((1 - fx)*p[j, i0, c] + fx*p[j, i1, c]) + fy*((1 - fx)*p[j + 1, i0, c] + fx*p[j + 1, i1, c])

@njit(cache=True, fastmath=True)
def _smooth(a, b, x):
    x = min(max((x - a)/(b - a), 0.0), 1.0); return x*x*(3 - 2*x)

@njit(cache=True, fastmath=True)
def _pen(e, R, X, Z, dx, dy, T, f, wide, seed):
    """Is this ray within a pen's width of the level circle it passes at e metres? The width breathes as a hand's does."""
    r = math.hypot(X, Z); nx, nz = X/r, Z/r
    d = abs(e)*abs(dy)/math.sqrt(dy*dy + (nz + dx*nx)**2)
    a = math.atan2(X, -Z); w = wide*(1 + .28*math.sin(3*a + seed) + .20*math.sin(7.3*a + 2.1*seed) + .12*math.sin(17*a + 3.7*seed))
    return d < .5*w*T/f

@njit(cache=True, fastmath=True)
def _trace(back, front, w, h, box, cams, spp, C, wall, top, inner, sunlit, tick, seed):
    # C: centre x, z, inner radius, outer radius, rim height; cams[k]: x, y, z, focal, lens radius, focus, rise, side
    cx, cz, rin, rout, rim = C; M = len(cams); col = np.zeros(3); S = w/1920
    for py in range(box[1], box[3]):
        for px in range(box[0], box[2]):
            h0 = math.sin(px*12.9898 + py*78.233)*43758.5453; h0 -= math.floor(h0)
            h1 = math.sin(px*39.346 + py*11.135)*24634.6345; h1 -= math.floor(h1)
            for s in range(spp):
                u1 = (h0 + s*0.7548776662466927) % 1.0; u2 = (h1 + s*0.5698402909980532) % 1.0
                v1 = (h1 + s*0.8191725133961645) % 1.0; v2 = (h0 + s*0.6710436067037893) % 1.0
                c = cams[int(((h0 + (s + 0.5)/spp) % 1.0)*M) % M]
                f = c[3]/SENSOR*w
                dx, dy = (px + u1 - w*(0.5 + c[7]))/f, -(py + u2 - h*(0.5 - c[6]))/f
                r = c[4]*math.sqrt(v1); a = 2*math.pi*v2
                ox, oy = r*math.cos(a), r*math.sin(a)
                dx -= ox/c[5]; dy -= oy/c[5]
                ox += c[0] - cx; oy += c[1]; oz = c[2] - cz
                A = dx*dx + 1.0; B = ox*dx + oz; Q = ox*ox + oz*oz
                best, part = 1e9, 0
                D = B*B - A*(Q - rout*rout)
                if D > 0:
                    T = (-B - math.sqrt(D))/A; y = oy + dy*T
                    if T > .05 and 0 < y < rim: best, part = T, 1
                if dy < 0:
                    T = (rim - oy)/dy; X, Z = ox + dx*T, oz + T; rr = math.hypot(X, Z)
                    if .05 < T < best:
                        if rin < rr < rout: best, part = T, 2
                        elif rr <= rin:
                            D = B*B - A*(Q - rin*rin); best, part = (-B + math.sqrt(max(D, 0.0)))/A, 3
                ink = False
                if dy < 0:                                    # the pen's lines lie a little outside the stone too
                    T = (rim - oy)/dy; X, Z = ox + dx*T, oz + T; rr = math.hypot(X, Z)
                    if _pen(rr - rout, rout, X, Z, dx, dy, T, f, 2.7*S, seed) or _pen(rr - rin, rin, X, Z, dx, dy, T, f, 2.7*S, seed + 2): ink = True; best = T
                    if not ink and part != 2 and part != 3:
                        T = (.015 - oy)/dy; X, Z = ox + dx*T, oz + T; rr = math.hypot(X, Z)
                        if Z < 0 and _pen(rr - rout, rout, X, Z, dx, dy, T, f, 2.8*S, seed + 4): ink = True; best = T
                    if not ink:
                        T = -B/A; X, Z = ox + dx*T, oz + T; y = oy + dy*T; e = abs(math.hypot(X, Z) - rout)
                        if 0 < y < rim and e < 1.25*S*T/f and part != 2: ink = True; best = T
                if part == 0 and not ink: continue
                X, Y, Z = ox + dx*best, oy + dy*best, oz + best
                if ink: col[0], col[1], col[2] = .022, .010, .006
                else:
                    a = math.atan2(X, -Z)
                    if part == 1: _tex(wall, a, (rim - Y)/rim, col)
                    elif part == 2: _tex(top, a, (rout - math.hypot(X, Z))/(rout - rin), col)
                    else:
                        d = min(max((rim - Y)/2.2, 0.0), 1.0); _tex(inner, a, d, col)
                        k = 1 - .55*_smooth(0, .6, d)
                        q = (math.sin(a*16 + d*40 + tick*.21) + math.sin(a*23 - d*34 - tick*.17 + 1) + math.sin(a*9 + d*66 + tick*.13 + 2))/3      # the draughtsman's pattern
                        rp = min(max(1 - abs(q)*1.7, 0.0), 1.0)**1.25; g = min(_smooth(.05, .42, d)**1.1*.52 + _smooth(.03, .24, d)*.52*rp, 1.0)
                        col[0] = col[0]*k*(1 - .6*g) + g*sunlit*1.06; col[1] = col[1]*k*(1 - .6*g) + g*sunlit*.95; col[2] = col[2]*k*(1 - .6*g) + g*sunlit*.72
                g = 1.0/spp; o = front if Z < 0 and part != 3 else back
                for c_ in range(3): o[py, px, c_] += g*col[c_]
                o[py, px, 3] += g
                if o is front and False: pass

class Stones:
    def __init__(self, folder, sunlit=2.2):
        self.wall, self.top, self.inner = (np.ascontiguousarray(np.load(folder/f"{n}.npy")[..., :3].astype(np.float32)) for n in ("wall", "top", "inner"))
        self.x, self.z, self.rin, self.rout, self.rim, self.sunlit = .2, 17.0, 1.01, 1.35, .68, sunlit

    def draw(self, cams, n, w, h, lens=True, spp=64):
        """The whole ring, seen over `cams` (the camera at even instants of the shutter): what lies behind its axis, what lies before it."""
        C = np.array([[c.x, c.y, c.z, c.focal, c.focal/c.stop/2 if lens else 0.0, c.focus, c.rise, c.side] for c in cams])
        lo, hi = [], []
        for c in cams:
            for d in (self.z - self.rout - c.z, self.z + self.rout - c.z):
                k = c.focal/SENSOR*w/d; m = (c.focal/c.stop*abs(d - c.focus)/(d*c.focus)*c.focal/SENSOR*w if lens else 0) + 6; u, v = w*(.5 + c.side), h*(.5 - c.rise)
                lo.append((u + (self.x - self.rout - c.x)*k - m, v - (self.rim - c.y)*k - m)); hi.append((u + (self.x + self.rout - c.x)*k + m, v + c.y*k + m))
        lo, hi = np.min(lo, 0), np.max(hi, 0)
        box = np.array([max(0, lo[0]), max(0, lo[1]), min(w, hi[0]), min(h, hi[1])]).astype(np.int64)
        back, front = np.zeros((h, w, 4), np.float32), np.zeros((h, w, 4), np.float32)
        if box[2] > box[0] and box[3] > box[1]:
            _trace(back, front, w, h, box, C, spp, (self.x, self.z, self.rin, self.rout, self.rim), self.wall, self.top, self.inner, self.sunlit, float(n//2*2), float(n//4 % 12))
        return back, front
