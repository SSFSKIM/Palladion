"""See-through things that move apart: what each form shows, against 256 true moments. A pixel has 4x4 places (exact), a view 4x4 too.
Layers go front to back. Each is a function of a place: its opacity and colour; it slides (dx, dy) over the shutter and may grow."""
import numpy as np, sys, os
from PIL import Image, ImageDraw
W, H = 256, 160
S = 4
gy, gx = np.meshgrid((np.arange(H*S)+.5)/S, (np.arange(W*S)+.5)/S, indexing='ij')
down = lambda a: a.reshape(H, S, W, S, -1).mean((1, 3))
def ball(cx, cy, r, col, op, soft=3):
    def f(x, y):
        d = np.hypot(x-cx, y-cy); a = op*np.clip((r-d)/soft, 0, 1); k = (1-.55*(np.minimum(d, r)/r)**2)[..., None]
        return a, np.array(col)*k
    return f
def wave(y0, amp, L, thick, col, op=.95, ph=0.):
    def f(x, y):
        u = 2*np.pi*x/L+ph; slope = amp*2*np.pi/L*np.cos(u); d = np.abs(y-(y0+amp*np.sin(u)))/np.sqrt(1+slope**2)
        a = op*np.exp(-(d/thick)**2)+.25*np.exp(-d/(2.5*thick)); return np.clip(a, 0, 1), np.broadcast_to(np.array(col), a.shape+(3,))
    return f
def layer_at(L, t):  # opacity, premultiplied colour, at the fine places
    f, (dx, dy) = L; a, c = f(gx-dx*(t-.5), gy-dy*(t-.5)); return a, c*a[..., None]
def over(Ls):
    col = np.zeros(gx.shape+(3,)); thr = np.ones(gx.shape)
    for a, c in Ls: col = col+thr[..., None]*c; thr = thr*(1-a)
    return col, thr
BG = np.array([.02, .02, .025])
def finish(col, thr): return col+thr[..., None]*BG
def exact(scene, n=128): return sum(down(finish(*over([layer_at(L, (i+.5)/n) for L in scene]))) for i in range(n))/n
class View:
    """What a view keeps at pixels: each layer's opacity and colour (the lists), at the instant t0."""
    def __init__(s, scene, t0):
        s.t0 = t0; s.v = [np.array(L[1], float) for L in scene]; s.a = []; s.c = []
        for L in scene:
            a, c = layer_at(L, t0); s.a.append(down(a[..., None])[..., 0]); s.c.append(down(c))
        s.n = len(scene); s.sees = np.stack([a > 1/512 for a in s.a])
def sample(img, x, y):  # between four pixels
    x = np.clip(x-.5, 0, W-1.001); y = np.clip(y-.5, 0, H-1.001); i, j = x.astype(int), y.astype(int); u, v = x-i, y-j
    if img.ndim == 3: u, v = u[..., None], v[..., None]
    return (img[j, i]*(1-u)+img[j, i+1]*u)*(1-v)+(img[j+1, i]*(1-u)+img[j+1, i+1]*u)*v
py, px = np.meshgrid(np.arange(H)+.5, np.arange(W)+.5, indexing='ij')
def nearestpix(m, x, y): return m[np.clip(y.astype(int), 0, H-1), np.clip(x.astype(int), 0, W-1)]
def peel(view, first):
    """The surfaces of each pixel from its `first`-th on as one layer: colour, what it lets through, and the nearest one's number (-1 none)."""
    col = np.zeros((H, W, 3)); thr = np.ones((H, W)); who = -np.ones((H, W), int); k = np.zeros((H, W), int)
    for l in range(view.n):
        on = view.sees[l]; take = on & (k >= first); k = k+on
        col = np.where(take[..., None], col+thr[..., None]*view.c[l], col); thr = np.where(take, thr*(1-view.a[l]), thr)
        who = np.where(take & (who < 0), l, who)
    return col, thr, who
def only(view, k0):  # the k0-th surface of each pixel alone
    col = np.zeros((H, W, 3)); thr = np.ones((H, W)); who = -np.ones((H, W), int); k = np.zeros((H, W), int)
    for l in range(view.n):
        on = view.sees[l]; t = on & (k == k0); k = k+on
        col = np.where(t[..., None], view.c[l], col); thr = np.where(t, 1-view.a[l], thr); who = np.where(t, l, who)
    return col, thr, who
def seek(view, slabs, t, x=px, y=py):
    """At the moment t: every slab's surface that by its own motion is at the pixel then, the nearest first, each slab's as a whole."""
    col = np.zeros((H, W, 3)); thr = np.ones((H, W)); had = np.zeros((H, W), bool)
    for l in range(view.n):
        dx, dy = view.v[l]; f = t-view.t0; qx, qy = x-dx*f, y-dy*f
        for s, (c, th, who) in enumerate(slabs):
            here = nearestpix(who, qx, qy) == l
            if s and len(slabs) > 1 and slabs[s] is slabs[-1] and False: pass
            cc, tt = sample(c, qx, qy), sample(th, qx, qy); use = here & ~had if len(slabs) == 1 else here
            col = np.where(use[..., None], col+thr[..., None]*cc, col); thr = np.where(use, thr*tt, thr); had |= use
            if len(slabs) > 1: pass
    return col, thr
def film(scene, form, n=32):
    vs = [View(scene, .25), View(scene, .75)]; r = 0
    if form == 'today': sl = [[peel(v, 0)] for v in vs]
    if form == 'two': sl = [[only(v, 0), peel(v, 1)] for v in vs]
    if form == 'lists':
        sl = [[(v.c[l], 1-v.a[l], np.where(v.sees[l], l, -1)) for l in range(v.n)] for v in vs]
    for i in range(n):
        t = (i+.5)/n; k = int(t > .5); r = r+finish(*seek(vs[k], sl[k], t))
    return r/n
def moments(scene, m, inside=1):
    """m true moments; `inside`: each stands for its part of the shutter by `inside` looks along the nearest surface's motion, as today over half a shutter."""
    r = 0
    for i in range(m):
        t0 = (i+.5)/m; v = View(scene, t0)
        if inside == 1: r = r+finish(*[(c, th) for c, th, w in [peel(v, 0)]][0]); continue
        sl = [peel(v, 0)]
        for j in range(inside): r = r+finish(*seek(v, sl, t0+((j+.5)/inside-.5)/m))/inside
    return r/m
enc = lambda c: (np.clip(np.where(c <= .0031308, 12.92*c, 1.055*np.maximum(c, 1e-9)**(1/2.4)-.055), 0, 1)*255).round()
PINK, GREEN, BLUE, GOLD = (1, .35, .38), (.12, .5, .22), (.2, .32, .4), (.9, .55, .15)
SC = {'fast thin wave behind still glass': [(ball(120, 80, 40, GREEN, .6), (0, 0)), (wave(80, 30, 130, 1.6, PINK), (10, 48))],
      'fast hard balls apart': [(ball(105, 70, 20, GREEN, .6, .7), (64, 22)), (ball(150, 95, 22, GOLD, .6, .7), (-52, 18)), (wave(80, 45, 130, 2.5, PINK), (2, 0))],
      'ball before a still wave': [(ball(120, 80, 36, GREEN, .7), (30, -14)), (wave(80, 45, 130, 4, PINK), (0, 0))],
      'two balls apart, a wave': [(ball(105, 70, 34, GREEN, .6), (28, 12)), (ball(150, 90, 38, BLUE, .6), (-24, 8)), (wave(80, 45, 130, 4, PINK), (2, 0))],
      'four deep, each its way': [(ball(100, 70, 30, GREEN, .5), (28, 12)), (ball(140, 90, 36, BLUE, .5), (-24, 8)), (ball(125, 60, 30, GOLD, .5), (4, -30)), (wave(80, 45, 130, 4, PINK), (2, 0))],
      'all as one': [(ball(120, 80, 36, GREEN, .7), (30, -14)), (wave(80, 45, 130, 4, PINK), (30, -14))]}
F = {'today': lambda s: film(s, 'today'), 'two layers': lambda s: film(s, 'two'), '4 moments': lambda s: moments(s, 4), '8 moments': lambda s: moments(s, 8), '16 moments': lambda s: moments(s, 16),
     '4 moments, along': lambda s: moments(s, 4, 6), '8 moments, along': lambda s: moments(s, 8, 4), 'each by its own': lambda s: film(s, 'lists')}
for n, s in SC.items():
    e = enc(exact(s)); row = [e]; print(n)
    for k, f in F.items():
        a = enc(f(s)); d = a-e; row.append(a); print('  %-18s rms %6.3f  worst %3d  far (>8) %5d' % (k, (d**2).mean()**.5, abs(d).max(), (abs(d).max(-1) > 8).sum()))
    T = []
    for k, a in zip(['exact']+list(F), row):
        p = Image.fromarray(a.astype('uint8')).resize((512, 320), 0); ImageDraw.Draw(p).text((6, 4), k, fill=(255, 255, 0)); T.append(np.asarray(p))
    Image.fromarray(np.concatenate([np.concatenate(T[i:i+3], 1) for i in (0, 3, 6)], 0)).save(n.replace(' ', '-').replace(',', '')+'.png')
