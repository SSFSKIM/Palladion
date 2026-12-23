"""The study's piece of 3D: a stone ring with water in it, the noon sun in the water. Traced with the camera's own lens
and shutter, in two pieces: behind the plane where the drawn ray stands, and before it."""
import math
import numpy as np
from numba import njit
from lens import SENSOR

@njit(cache=True, fastmath=True)
def _noise(x, y, z):
    ix, iy, iz = math.floor(x), math.floor(y), math.floor(z)
    fx, fy, fz = x - ix, y - iy, z - iz
    fx, fy, fz = fx*fx*(3-2*fx), fy*fy*(3-2*fy), fz*fz*(3-2*fz)
    s = 0.0
    for k in range(8):
        a, b, c = ix + (k & 1), iy + (k >> 1 & 1), iz + (k >> 2)
        h = math.sin(a * 127.1 + b * 311.7 + c * 74.7) * 43758.5453
        h -= math.floor(h)
        s += h * (fx if k & 1 else 1-fx) * (fy if k >> 1 & 1 else 1-fy) * (fz if k >> 2 else 1-fz)
    return s

@njit(cache=True, fastmath=True)
def _shade(x, y, z, part, r, rin, rout, t, base, sun, sky, water_y, cx, cz):
    if part == 3:  # water
        dx, dz = x - cx, z - cz
        w = _noise(dx*9 + t*1.3, dz*9 - t*0.9, t*1.1) + 0.5*_noise(dx*21 - t*2, dz*21, t*1.9) - 0.75
        d = math.hypot(dx + 0.10*w, dz*0.9 + 0.16*w) / (0.42*rin)
        disc = 1/(1 + math.exp((d - 1)*14))
        spark = max(0.0, _noise(dx*15 + t*2.2, dz*15 + t*1.1, t*2.7) - 0.70)*(1 if d < 1.9 else 0)*18
        L = 13.0*disc + spark
        return 0.04 + 0.35*sky[0] + L*1.0, 0.09 + 0.40*sky[1] + L*0.90, 0.10 + 0.42*sky[2] + L*0.62
    n = 0.55 + 0.45*_noise(x*7, y*9, z*7) + 0.25*(_noise(x*31, y*31, z*31) - 0.5)
    ang = math.atan2(z - cz, x - cx)*11/math.pi
    row = math.floor((y - base)/0.21)
    j = abs((ang + 0.5*(row % 2)) % 1.0 - 0.5)
    joint = 0.55 if (part != 2 and (j > 0.47 or ((y - base)/0.21) % 1.0 < 0.06)) else 1.0
    lit = 0.95 if part == 2 else 0.0               # noon: only what faces up is in the sun
    amb = 0.50 if part != 1 else 0.42 + 0.9*math.exp(-max(y - water_y, 0)/0.22)   # the inside takes light from the water
    k = n*joint
    return k*0.78*(sun[0]*lit + sky[0]*amb + (0.30 if part == 1 else 0.10)), k*0.60*(sun[1]*lit + sky[1]*amb + (0.24 if part == 1 else 0.08)), k*0.42*(sun[2]*lit + sky[2]*amb + (0.13 if part == 1 else 0.05))

@njit(cache=True, fastmath=True)
def _trace(back, front, w, h, box, cams, spp, cx, cz, base, top, water_y, rin, rout, plane_z, times, sun, sky):
    # cams[k]: x, y, z, focal, lens radius, focus
    M = len(cams)
    for py in range(box[1], box[3]):
        for px in range(box[0], box[2]):
            h0 = math.sin(px*12.9898 + py*78.233)*43758.5453; h0 -= math.floor(h0)
            h1 = math.sin(px*39.346 + py*11.135)*24634.6345; h1 -= math.floor(h1)
            for s in range(spp):
                u1 = (h0 + s*0.7548776662466927) % 1.0; u2 = (h1 + s*0.5698402909980532) % 1.0
                v1 = (h1 + s*0.8191725133961645) % 1.0; v2 = (h0 + s*0.6710436067037893) % 1.0
                q = (h0 + (s + 0.5)/spp) % 1.0
                c = cams[int(q*M) % M]; t = times[int(q*M) % M]
                f = c[3]/SENSOR*w
                dx, dy = (px + u1 - w*(0.5 + c[7]))/f, -(py + u2 - h*(0.5 - c[6]))/f
                r = c[4]*math.sqrt(v1); a = 2*math.pi*v2
                ox, oy = r*math.cos(a), r*math.sin(a)
                # through the lens point, towards the point in focus
                dx -= ox/c[5]; dy -= oy/c[5]
                ox += c[0]; oy += c[1]; oz = c[2]
                best, part = 1e9, 0
                ex, ez = ox - cx, oz - cz
                A = dx*dx + 1.0; B = ex*dx + ez
                for k in range(2):
                    R = rout if k == 0 else rin
                    D = B*B - A*(ex*ex + ez*ez - R*R)
                    if D <= 0: continue
                    T = (-B - math.sqrt(D))/A if k == 0 else (-B + math.sqrt(D))/A   # outside's near wall, inside's far wall
                    y = oy + dy*T
                    if T > 0.05 and T < best and y < top and y > (base if k == 0 else water_y): best, part = T, (4 if k == 0 else 1)
                if dy < 0:
                    T = (top - oy)/dy
                    rr = math.hypot(ex + dx*T, ez + T)
                    if T > 0.05 and T < best and rin < rr < rout: best, part = T, 2
                    T = (water_y - oy)/dy
                    rr = math.hypot(ex + dx*T, ez + T)
                    if T > 0.05 and T < best and rr <= rin: best, part = T, 3
                if part == 0: continue
                X, Y, Z = ox + dx*best, oy + dy*best, oz + best
                R_, G_, B_ = _shade(X, Y, Z, part, 0.0, rin, rout, t, base, sun, sky, water_y, cx, cz)
                g = 1.0/spp
                for o in ((back, front) if Z < plane_z else (back, back)):      # behind the plane's layer: all of it, uncut
                    o[py, px, 0] += g*R_; o[py, px, 1] += g*G_; o[py, px, 2] += g*B_; o[py, px, 3] += g
                    if Z >= plane_z: break

class Well:
    def __init__(self, x=0.0, z=14.0, base=0.0, top=0.85, water=0.66, rin=1.0, rout=1.32, sun=(3.0, 2.75, 2.2), sky=(0.55, 0.75, 1.0)):
        self.x, self.z, self.base, self.top, self.water, self.rin, self.rout = x, z, base, top, water, rin, rout
        self.sun, self.sky = np.array(sun, np.float64), np.array(sky, np.float64)

    def draw(self, cam_at, t0, t1, w, h, lens=True, blur=True, spp=64):
        ts = [t0 + (t1 - t0)*(k + .5)/16 for k in range(16)] if blur else [(t0 + t1)/2]
        cs = [cam_at(t) for t in ts]
        cams = np.array([[c.x, c.y, c.z, c.focal, c.focal/c.stop/2 if lens else 0.0, c.focus, c.rise, c.side] for c in cs])
        c = cs[len(cs)//2]; near = self.z - self.rout - c.z
        if near < 0.3: raise ValueError("the camera is in the well")
        lo, hi = [], []
        for d in (near, self.z + self.rout - c.z):
            k, m = c.focal/SENSOR*w/d, (cams[0, 4]*2*abs(d - c.focus)/(d*c.focus)*c.focal/SENSOR*w) + 24
            lo.append((w*(.5 + c.side) + (self.x - self.rout - c.x)*k - m, h*(.5 - c.rise) - (self.top - c.y)*k - m)); hi.append((w*(.5 + c.side) + (self.x + self.rout - c.x)*k + m, h*(.5 - c.rise) - (self.base - c.y)*k + m))
        box = np.array([max(0, min(p[0] for p in lo)), max(0, min(p[1] for p in lo)), min(w, max(p[0] for p in hi)), min(h, max(p[1] for p in hi))]).astype(np.int64)
        back, front = np.zeros((h, w, 4), np.float32), np.zeros((h, w, 4), np.float32)
        if box[2] > box[0] and box[3] > box[1]:
            _trace(back, front, w, h, box, cams, spp, self.x, self.z, self.base, self.top, self.water, self.rin, self.rout, self.z, np.array(ts), self.sun, self.sky)
        return back, front
