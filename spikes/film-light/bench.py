"""bench.py OUT: a stage (stage.md) of satin beside chrome: a satin pan and lid, a chrome tap with a bend, a kettle, a mug, a varnished board on a stone top, tiles behind, a steel ball that rolls by;
a window to the left, a strip lamp under the shelf, a small warm lamp. Centimetres. GGX's alpha is rough squared: chrome .003, tiles .014, varnish .06, satin .12 to .2."""
import sys
import numpy as np
from staged import arc, bodies, body, box, lamp, lathe, line, pi, write
def tube(path, r, k=64):
    """A round bar along points, its ends closed."""
    p = np.asarray(path, float); t = np.gradient(p, axis=0); t /= np.linalg.norm(t, axis=1, keepdims=True); u = np.cross(t[0], [0, 1, 0]) if abs(t[0][1]) < .9 else np.cross(t[0], [1, 0, 0]); U = []
    for d in t: u = u-d*np.dot(u, d); u /= np.linalg.norm(u); U.append(u)
    U = np.array(U); V = np.cross(t, U); a = np.arange(k+1)/k*2*pi; n = U[:, None]*np.cos(a)[None, :, None]+V[:, None]*np.sin(a)[None, :, None]; P = (p[:, None]+r*n).reshape(-1, 3); N = n.reshape(-1, 3)
    j = np.arange(len(p)*(k+1)).reshape(len(p), k+1); I = [np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3)]
    for e, s in ((0, -1), (-1, 1)): o = len(P); P = np.concatenate([P, p[e]+r*n[e]]); N = np.concatenate([N, np.tile(s*t[e], (k+1, 1))]); I.append(o+np.stack([np.zeros(k-1, int), np.arange(1, k), np.arange(2, k+1)], -1))
    return P, N, np.concatenate(I)
def bevelled(lo, hi, r=.35):
    """A box with rounded upright edges and a rounded rim, by a lathe that is pulled apart."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float); half = (hi[:2]-lo[:2])/2-r; mid = (hi[:2]+lo[:2])/2
    p, n, i = lathe([line((0, lo[2]), (r*.6, lo[2]), 2), line((r, lo[2]), (r, hi[2]-r), 4), arc((0, hi[2]-r), r, 0, pi/2), line((0, hi[2]), (1e-4, hi[2]), 2)], 64); s = np.where(np.abs(n[:, :2]) < 1e-9, 0, np.sign(n[:, :2])); q = p.copy(); q[:, :2] += mid
    a = np.arctan2(p[:, 1], p[:, 0]); q[:, 0] += np.where(np.cos(a) >= 0, 1, -1)*half[0]; q[:, 1] += np.where(np.sin(a) >= 0, 1, -1)*half[1]; return q, n, i
at = lambda b, x, y, z=0: (b[0]+[x, y, z], b[1], b[2])
rng = np.random.default_rng(3)
body("top/stone", *box((-90, -35, -4), (90, 32, 0)), base=(.16, .165, .17), rough=.32)
body("grout/grout", *box((-90, 32, -4), (90, 34, 70)), base=(.55, .54, .5), rough=1)
for a in range(-5, 6):
    for b in range(4): body(f"tile{a}.{b}/tile", *box((a*15.2-7.4+7.6*(b % 2), 31.2, .5+b*7.7), (a*15.2+7.4+7.6*(b % 2), 32.2, 7.9+b*7.7)), base=np.array((.50, .62, .60))*rng.uniform(.88, 1.06), rough=.12)
# the board, planks of its own shades under one varnish
for k in range(6): body(f"plank{k}/varnish", *box((-27, -19+5*k, 0), (13, -14.03+5*k, 1.8)), base=np.array((.40, .20, .085))*rng.uniform(.75, 1.25), rough=.25)
# a pan: outside, over the rim, inside
R, H = 9.5, 8.5; pan = [line((0, 1.82), (R-1, 1.82)), arc((R-1, 2.82), 1, -pi/2, 0), line((R, 2.82), (R, H+1.8), 12), arc((R-.12, H+1.8), .12, 0, pi, 8), line((R-.24, H+1.8), (R-.24, 3.0), 12), arc((R-1.24, 3.0), 1, 0, -pi/2), line((R-1.24, 2.0), (0, 2.0))]
body("pan/satin", *at(lathe(pan, 384), -9, -3), base=(.73, .71, .68), metal=1, rough=.38)
body("handle/chrome", *tube([(-9+R*np.cos(a), -3+R*np.sin(a), 8.2) for a in [-.55]]+[(-9+(R+d)*np.cos(-.55), -3+(R+d)*np.sin(-.55), 8.2+1.4*np.sin(d/14*pi/2)) for d in np.linspace(1, 14, 24)], .55), base=(.78, .78, .8), metal=1, rough=.055)
# its lid, leaning on the kettle: satin of its own, a chrome knob
def turned(b, axis, angle, to):
    x = np.asarray(axis, float); x /= np.linalg.norm(x); K = np.array([[0, -x[2], x[1]], [x[2], 0, -x[0]], [-x[1], x[0], 0]]); m = np.eye(3)+np.sin(angle)*K+(1-np.cos(angle))*(K@K); return b[0]@m.T+to, b[1]@m.T, b[2]
S = 30.; t = np.arcsin(R/S); dome = np.stack([S*np.sin(np.linspace(t, 0, 80)), S*np.cos(np.linspace(t, 0, 80))-S*np.cos(t)], 1)
lid = lathe([line((0, -.12), (R, -.12)), arc((R, 0), .12, -pi/2, pi/2, 8), dome], 384); knob = lathe([line((.45, 1.4), (.45, 2.2), 4), arc((.45, 2.9), .7, -pi/2, pi/2, 32), line((.45, 3.6), (0, 3.6), 4)], 128); lean = ((1, .28, 0), 1.24, np.array([24.0, 2.6, 8.95]))
body("lid/satin2", *turned(lid, *lean), base=(.80, .77, .72), metal=1, rough=.45), body("knob/chrome", *turned(knob, *lean), base=(.78, .78, .8), metal=1, rough=.055)
# the kettle: painted, glossy, and its chrome band
body("kettle/paint", *at(lathe([line((0, .02), (8.3, .02)), arc((8.3, .5), .48, -pi/2, 0), np.stack([8.78-3.3*(np.linspace(0, 1, 60)**2.2), np.linspace(.5, 17, 60)], 1), arc((4.98, 17), .5, 0, pi/2), line((4.98, 17.5), (0, 17.5))], 256), 29, 15.5), base=(.42, .035, .03), rough=.2)
body("band/chrome", *at(lathe([line((8.7, 1.2), (8.86, 1.25), 3), line((8.86, 1.25), (8.84, 2.6), 6), line((8.84, 2.6), (8.6, 2.65), 3)], 256), 29, 15.5), base=(.78, .78, .8), metal=1, rough=.055)
# the tap: a foot, a neck, a bend, a mouth
neck = [(33, 20, h) for h in np.linspace(0, 24, 12)]+[(33-7*(1-np.cos(a)), 20-5*(1-np.cos(a)), 24+7*np.sin(a)) for a in np.linspace(0, pi, 64)[1:]]+[(19, 10, h) for h in np.linspace(23.5, 21, 5)]
body("tap/chrome", *tube([(x+16, y-6, z) for x, y, z in neck], 1.25, 96), base=(.78, .78, .8), metal=1, rough=.055)
body("foot/chrome", *at(lathe([line((2.6, 0), (2.6, 1.0), 4), arc((2.2, 1.0), .4, 0, pi/2, 12), line((2.2, 1.4), (1.2, 1.4), 4)], 128), 49, 14), base=(.78, .78, .8), metal=1, rough=.055)
# a mug, and a satin canister
body("mug/glaze", *at(lathe([line((0, .02), (3.4, .02)), arc((3.4, .62), .6, -pi/2, 0), line((4.0, .62), (4.0, 9), 12), arc((3.82, 9), .18, 0, pi), line((3.64, 9), (3.64, 1.2), 12), line((3.64, 1.2), (0, 1.0))], 192), 41, -9), base=(.78, .74, .66), rough=.16)
body("ear/glaze", *tube([(41+4.0+2.3*np.sin(a), -9, 5+2.6*np.cos(a)) for a in np.linspace(.12, pi-.12, 40)], .42), base=(.78, .74, .66), rough=.16)
body("tin/satin", *at(lathe([line((0, 0), (5.4, 0)), line((5.4, 0), (5.4, 13.2), 10), arc((5.2, 13.2), .2, 0, pi/2, 10), line((5.2, 13.4), (0, 13.4))], 256), -37, 9), base=(.75, .60, .42), metal=1, rough=.38)
body("shelf/varnish", *box((-90, 16, 36), (90, 32, 38)), base=(.33, .17, .08), rough=.25)
b = lathe([np.stack([1.6*np.sin(np.linspace(pi, 0, 96)), 1.6*np.cos(np.linspace(pi, 0, 96))], 1)], 128); body("ball/chrome", *b, base=(.78, .78, .8), metal=1, rough=.055)
def poses(name, t):  # it rolls to the right, before the board
    if name != "ball/chrome": return None
    x = -13+.75*t; a = x/1.6; c, s = np.cos(a), np.sin(a); return [[c, 0, s, x], [0, 1, 0, -23.5], [-s, 0, c, 1.6]]
write(sys.argv[1], [lamp((-85, -40, 62), (0, 0, 6), 60, 70, (4.6, 5.0, 5.6)), lamp((-4, 24, 35.6), (-4, 21, 0), 70, 1.6, (52, 41, 28)), lamp((62, -46, 70), (0, 0, 5), 9, 9, (70, 47, 27))], [.10, .11, .13, 0, .10, .10, .11, 0, .06, .05, .045, 0, .1, .1, .1, 1]+[0]*8,
      lambda t: ((14-.42*t, -72+.10*t, 27), (4, 0, 9.5), .62, .5, 71., 1.), poses)
