"""Is light worked out in sRGB's primaries seen? One room, one set of paths, every way of carrying colour along them.
usage: primaries.py ROOM OUT [spp] [procs]"""
import sys, re, json, numpy as np
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from scipy.optimize import minimize, least_squares
P = Path.home()/'.local/share/c9-pbrt/pbrt-v4/src/pbrt'
W_, H_ = 480, 270
DEPTHS = (1, 2, 3, 4, 6, 20)
F = np.float32

# ---- colour
txt = (P/'util/spectrum.cpp').read_text()
def table(name, t=txt):
    b = t[t.index(name):]; b = b[b.index('{')+1:b.index('};')]
    b = re.sub(r'//.*', '', b)
    return np.array([float(x) for x in re.findall(r'-?\d+\.?\d*(?:[eE][-+]?\d+)?', b)])
cx, cy, cz = (table(f'CIE_{c}[nCIESamples] = ') for c in 'XYZ')
d65 = table('CIE_Illum_D6500[] = ').reshape(-1, 2)
fine = np.arange(360, 831.)
LAM = np.arange(385, 725, 10.)          # 34 bands of 10 nm, 380 to 720
X2R = np.array([[3.2404541621, -1.5371385128, -.4985314096], [-.9692660305, 1.8760108454, .0415560175], [.0556434310, -.2040259135, 1.0572251882]])
D = np.interp(fine, d65[:, 0], d65[:, 1])
A = X2R @ (np.stack([cx, cy, cz])*D)
band = np.stack([A[:, (fine >= l-5) & (fine < l+5)].sum(1) for l in LAM], 1)
BAND = band/band.sum(1, keepdims=True)   # colour of a spectrum given relative to daylight: 1 everywhere is white
L = len(LAM)
def dec(h): v = np.array([int(h[i:i+2], 16) for i in (1, 3, 5)])/255; return np.where(v <= .04045, v/12.92, ((v+.055)/1.055)**2.4)
def smoothest(rgb, bound):               # Burns' least slope: tanh for a paint, log for a lamp
    f = (lambda z: .5*(np.tanh(z)+1)) if bound else np.exp
    g = (lambda z: .5/np.cosh(z)**2) if bound else np.exp
    best = None
    for z0 in (0., -1., -2.):
        r = minimize(lambda z: (np.diff(z)**2).sum(), np.full(L, z0), jac=lambda z: 2*(np.r_[0, np.diff(z)]-np.r_[np.diff(z), 0]), method='SLSQP',
                     constraints={'type': 'eq', 'fun': lambda z: BAND@f(z)-rgb, 'jac': lambda z: BAND*g(z)}, options=dict(maxiter=2000, ftol=1e-10))
        e = np.abs(BAND@f(r.x)-rgb).max()
        if e < 1e-4 and (best is None or r.fun < best[0]): best = (r.fun, f(r.x))
    if best is None: raise SystemExit(f'no smooth spectrum for {rgb}')
    return best[1]
u = (LAM-LAM.mean())/170
def sig(c): x = c[0]*u*u+c[1]*u+c[2]; return .5+x/(2*np.sqrt(1+x*x))
def polynomial(rgb, bound):              # Jakob and Hanika's, as pbrt has it
    s = 1. if bound else 2*rgb.max()
    best = min((least_squares(lambda c: BAND@sig(c)-rgb/s, c0, xtol=1e-14, ftol=1e-14, gtol=1e-14, max_nfev=5000) for c0 in ([0, 0, 0], [3, 3, -1], [-3, 0, 1], [3, -3, -1], [20, 0, -5], [-20, 0, 2])), key=lambda r: r.cost)
    if np.abs(best.fun).max() > 2e-3: print('polynomial misses', rgb, best.fun)
    return s*sig(best.x)
def leds(rgb):                           # three narrow diodes that give the lamp's colour
    g = np.stack([np.exp(-.5*((LAM-m)/w)**2) for m, w in ((632, 9), (523, 15), (462, 10))])
    g = g/np.interp(LAM, fine, D)
    a = np.linalg.solve(BAND@g.T, rgb); return a@g, a.min()
def planck(T): l = LAM*1e-9; s = l**-5/(np.exp(1.4388e-2/(l*T))-1)/np.interp(LAM, fine, D); return s/(BAND@s)[1]
def metal(kind):                         # what a polished metal sends back, from its measured index
    t = (P/'util/spectrum.cpp').read_text(); e, k = (np.interp(LAM, *table(f'{kind}_{w}[] = ', t).reshape(-1, 2).T) for w in ('eta', 'k'))
    return ((e-1)**2+k*k)/((e+1)**2+k*k)
cc = [np.interp(LAM, *b.reshape(-1, 2).T) for b in
      (np.array([float(x) for x in re.findall(r'\d+\.?\d*(?:[eE][-+]?\d+)?', re.sub(r'//.*', '', part.split('}')[0]))]) for part in
       re.split(r'FromInterleaved\(\s*\{|\n\s*\{', (P/'film.cpp').read_text().split('swatchReflectances[nSwatchReflectances]{')[1].split('};')[0])[1:]) if b.size > 40]

ACES = np.array([[.6130974024, .3395231462, .0473794514], [.0701937225, .9163538791, .0134523985], [.0206155929, .1095697729, .8698146342]])
R2020 = np.array([[.6274038959, .3292830384, .0433130657], [.0690972894, .9195403951, .0113623156], [.0163914389, .0880133079, .8955952532]])

# ---- rooms: materials left, right, back, front, floor, ceiling, box 1, box 2, ball; lamps ceiling panel, wall panel
ROOMS = {
 'ordinary': (['#e9e3d8', '#1f6f78', '#e9e3d8', '#e9e3d8', '#b5824f', '#f2f0ec', '#b3202a', '#e5b21f', '#2f8f3a'], [('#ffd3a3', 18), ('#cfe0ff', 10)]),
 'strong':   (['#d01818', '#1840d0', '#e8e8e8', '#e8e8e8', '#8a2be2', '#f0c010', '#18b030', '#f07010', '#10b0c0'], [('#ffb347', 18), ('#5a78ff', 14)]),
 'stage':    (['#e0e0e0', '#e0e0e0', '#e0e0e0', '#e0e0e0', '#c8c8c8', '#e0e0e0', '#d01818', '#f0c010', '#1840d0'], [('#ff3010', 20), ('#1030ff', 40)]),
 'neon':     (['#e9e3d8', '#1f8f3f', '#e9e3d8', '#e9e3d8', '#e07818', '#e9e3d8', '#18a040', '#f08018', '#e8e8e8'], [('#ff2410', 26), ('#1c34ff', 60)]),
 'gold':     (['#e9e3d8', '#1f6f78', '#e9e3d8', '#e9e3d8', '#b5824f', '#f2f0ec', '#b3202a', '#e5b21f', 'gold'], [('#ffd3a3', 18), ('#cfe0ff', 10)]),
 'chart':    ([18, 12, 18, 18, 0, 18, 14, 15, 13], [(2900, 18), ('#ffffff', 10)]),
 'chart2':   ([14, 13, 18, 19, 16, 15, 17, 6, 9], [(2900, 18), ('#ffffff', 10)]),
}
for i in range(12):                      # the chart's measured paints at random, a lamp of 2,900 K and daylight
    g_ = np.random.default_rng(i); ROOMS[f'rnd{i}'] = ([int(x) for x in np.r_[18, g_.permutation(18)[:8]][[0, 1, 0, 0, 2, 0, 3, 4, 5]]], [(2900, 18), ('#ffffff', 10)])
    ROOMS[f'day{i}'] = (ROOMS[f'rnd{i}'][0], [('#ffffff', 18), ('#ffffff', 10)])
def models(room):
    mats, lamps = ROOMS[room]
    ps, pp, real = [], [], []
    rgbm = []
    for m in mats:
        r = cc[m] if isinstance(m, int) else metal('Au') if m == 'gold' else None
        if m == 'gold': gold = r; print('gold', BAND@r)
        c = BAND@r if r is not None else dec(m)
        rgbm.append(c); real.append(r)
        q = c if m != 'gold' else np.clip(c, 0, .985)
        ps.append(smoothest(np.clip(q, 1e-3, None), True)); pp.append(polynomial(np.clip(q, 0, None), True))
    ls, lp, lr, rgbl = [], [], [], []
    for m, k in lamps:
        s = planck(m) if isinstance(m, int) else None
        c = BAND@s if s is not None else dec(m)
        rgbl.append(k*c); ls.append(k*smoothest(np.clip(c, 1e-3, None), False)); lp.append(k*polynomial(c, False))
        q, least = leds(c); lr.append(k*(s if s is not None else smoothest(np.clip(c, 1e-3, None), False) if any(isinstance(x, int) or x == 'gold' for x in mats) else q))
        if s is None and least < 0: print('LEDs cannot make', m, least)
    rgbm, rgbl = np.array(rgbm), np.array(rgbl)
    out = [('srgb', rgbm, rgbl, np.eye(3)), ('acescg', rgbm@ACES.T, rgbl@ACES.T, np.linalg.inv(ACES)), ('rec2020', rgbm@R2020.T, rgbl@R2020.T, np.linalg.inv(R2020)),
           ('smoothest', np.array(ps), np.array(ls), BAND), ('polynomial', np.array(pp), np.array(lp), BAND)]
    if all(r is not None or not isinstance(m, int) for r, m in zip(real, mats)) and any(r is not None for r in real):
        out.append(('measured', np.array([r if r is not None else p for r, p in zip(real, ps)]), np.array(lr), BAND))
    else: out.append(('leds', np.array(ps), np.array(lr), BAND))
    return out, rgbm, rgbl

# ---- the room, 4 m wide (x), 5 deep (y), 2.7 high
lo, hi = np.array([-2, 0, 0], F), np.array([2, 5, 2.7], F)
BOX = [(np.array([-1.35, 3.1, 0], F), np.array([-.45, 4.0, 1.3], F), 6), (np.array([.35, 2.7, 0], F), np.array([1.25, 3.4, .7], F), 7)]
BALL = (np.array([.8, 3.05, 1.05], F), F(.35), 8)
LAMP = [(np.array([-.5, 2.0, 2.69], F), np.array([1, 0, 0], F), np.array([0, 1, 0], F), np.array([0, 0, -1], F)),
        (np.array([-1.99, 1.2, 1.0], F), np.array([0, 1.0, 0], F), np.array([0, 0, 1.2], F), np.array([1, 0, 0], F))]
def slabs(o, inv, a, b):
    t0, t1 = (a-o)*inv, (b-o)*inv
    n, f = np.minimum(t0, t1), np.maximum(t0, t1)
    return n.max(1), f.min(1), n.argmax(1), f.argmin(1)
def hit(o, d):
    inv = 1/np.where(np.abs(d) < 1e-9, F(1e-9), d); N = len(o); i = np.arange(N)
    _, t, _, ax = slabs(o, inv, lo, hi)
    s = d[i, ax] > 0
    mat = np.choose(ax, [np.where(s, 1, 0), np.where(s, 2, 3), np.where(s, 5, 4)])
    n = np.zeros((N, 3), F); n[i, ax] = np.where(s, -1, 1)
    for a, b, m in BOX:
        tn, tf, an, _ = slabs(o, inv, a, b)
        h = (tn < tf) & (tn > 1e-4) & (tn < t)
        t = np.where(h, tn, t); mat = np.where(h, m, mat); j = i[h]
        n[j] = 0; n[j, an[h]] = -np.sign(d[j, an[h]])
    c, r, m = BALL; oc = o-c; b = (oc*d).sum(1); q = b*b-(oc*oc).sum(1)+r*r
    tb = -b-np.sqrt(np.maximum(q, 0)); h = (q > 0) & (tb > 1e-4) & (tb < t)
    t = np.where(h, tb, t); mat = np.where(h, m, mat); n[h] = (oc+tb[:, None]*d)[h]/r
    return t, mat, n
def shut(o, d, far):
    inv = 1/np.where(np.abs(d) < 1e-9, F(1e-9), d); s = np.zeros(len(o), bool)
    for a, b, _ in BOX:
        tn, tf, _, _ = slabs(o, inv, a, b); s |= (tn < tf) & (tn > 1e-4) & (tn < far)
    c, r, _ = BALL; oc = o-c; b = (oc*d).sum(1); q = b*b-(oc*oc).sum(1)+r*r; tb = -b-np.sqrt(np.maximum(q, 0))
    return s | ((q > 0) & (tb > 1e-4) & (tb < far))
def lampseen(o, d, t, one=None):
    s = np.zeros(len(o), bool)
    for p, u_, v_, n in LAMP if one is None else LAMP[one:one+1]:
        dn = d@n; q = ((p-o)@n)/np.where(np.abs(dn) < 1e-9, F(1e-9), dn); x = o+q[:, None]*d-p
        a, b = x@u_/(u_@u_), x@v_/(v_@v_); s |= (q > 0) & (q < t) & (a > 0) & (a < 1) & (b > 0) & (b < 1) & (dn < 0)
    return s
def work(a):
    mats, lamps, seed, spp, shiny = a
    g = np.random.default_rng(seed); N = W_*H_; C = mats.shape[1]
    out = np.zeros((len(DEPTHS), N, C), np.float64)
    px, py = np.meshgrid(np.arange(W_), np.arange(H_)); px, py = px.ravel(), py.ravel()
    for _ in range(spp):
        jx, jy = g.random(N, F), g.random(N, F)
        d = np.stack([(px+jx-W_/2)/H_*1.15, np.ones(N), -(py+jy-H_/2)/H_*1.15], 1).astype(F); d /= np.linalg.norm(d, axis=1, keepdims=True)
        o = np.tile(np.array([0, .05, 1.35], F), (N, 1)); T = np.ones((N, C), F); acc = np.zeros((N, C), F); k = 0
        for depth in range(1, DEPTHS[-1]+1):
            t, m, n = hit(o, d); x = o+t[:, None]*d+n*F(1e-4)
            rho = mats[m]
            if shiny:
                gl = m == 8; j = np.flatnonzero(gl); f0 = rho[j]; rho[j] = f0+(1-f0)*((1-np.maximum(-(d[j]*n[j]).sum(1), 0))**5)[:, None]
                if depth > 1:                # a lamp that a mirrored way meets
                    for q in range(len(LAMP)):
                        jj = np.flatnonzero(was & lampseen(o, d, t+F(2e-2), q)); acc[jj] += T[jj]*lamps[q]; T[jj] = 0
                was = gl
            T *= rho
            for (p, u_, v_, ln), e in zip(LAMP, lamps):
                y = p+g.random((N, 1), F)*u_+g.random((N, 1), F)*v_-x
                r2 = (y*y).sum(1); r = np.sqrt(r2); y /= r[:, None]
                w = np.maximum((y*n).sum(1), 0)*np.maximum(-(y@ln), 0)/np.maximum(r2, 1e-4)*F(np.linalg.norm(np.cross(u_, v_))/np.pi)
                w[shut(x, y, r-F(1e-3))] = 0
                if shiny: w[gl] = 0
                acc += T*(w[:, None]*e)
            if depth == DEPTHS[k]: out[k] += acc; k += 1
            if shiny: back = d[j]-2*(d[j]*n[j]).sum(1)[:, None]*n[j]
            z = 2*g.random(N, F)-1; ph = F(2*np.pi)*g.random(N, F); q = np.sqrt(np.maximum(1-z*z, 0))
            d = n+np.stack([q*np.cos(ph), q*np.sin(ph), z], 1)*F(.9999); d /= np.linalg.norm(d, axis=1, keepdims=True); o = x
            if shiny: d[j] = back
    return out/spp

def look(rgb):
    import PyOpenColorIO as O
    c = O.Config.CreateFromFile(str(Path(__file__).parent/'colour/agx.ocio'))
    p = c.getProcessor(O.DisplayViewTransform(src='Linear Rec.709 (sRGB)', display='sRGB - Display', view='AgX film')).getDefaultCPUProcessor()
    a = np.ascontiguousarray(rgb.reshape(-1, 3).astype(F)).copy(); p.applyRGB(a); return np.clip(a, 0, 1).reshape(rgb.shape)
def lab(code):
    l = np.where(code <= .04045, code/12.92, ((code+.055)/1.055)**2.4); M = np.linalg.inv(X2R); x = l@M.T/M.sum(1)
    f = np.where(x > (6/29)**3, np.cbrt(x), x/(3*(6/29)**2)+4/29)
    return np.stack([116*f[..., 1]-16, 500*(f[..., 0]-f[..., 1]), 200*(f[..., 1]-f[..., 2])], -1)
def de00(p, q):
    L1, a1, b1 = np.moveaxis(p, -1, 0); L2, a2, b2 = np.moveaxis(q, -1, 0)
    cm = (np.hypot(a1, b1)+np.hypot(a2, b2))/2; G = .5*(1-np.sqrt(cm**7/(cm**7+25**7)))
    a1, a2 = a1*(1+G), a2*(1+G); C1, C2 = np.hypot(a1, b1), np.hypot(a2, b2)
    h1, h2 = np.degrees(np.arctan2(b1, a1)) % 360, np.degrees(np.arctan2(b2, a2)) % 360
    dh = (h2-h1+180) % 360-180; hm = (h1+dh/2) % 360; dh = np.where(C1*C2 == 0, 0, dh)
    dH = 2*np.sqrt(C1*C2)*np.sin(np.radians(dh)/2); Lm, Cm = (L1+L2)/2, (C1+C2)/2
    T = 1-.17*np.cos(np.radians(hm-30))+.24*np.cos(np.radians(2*hm))+.32*np.cos(np.radians(3*hm+6))-.2*np.cos(np.radians(4*hm-63))
    SL = 1+.015*(Lm-50)**2/np.sqrt(20+(Lm-50)**2); SC = 1+.045*Cm; SH = 1+.015*Cm*T
    RT = -2*np.sqrt(Cm**7/(Cm**7+25**7))*np.sin(np.radians(60*np.exp(-((hm-275)/25)**2)))
    return np.sqrt(((L2-L1)/SL)**2+((C2-C1)/SC)**2+(dH/SH)**2+RT*(C2-C1)/SC*dH/SH)

if __name__ == '__main__':
    room, outd = sys.argv[1], Path(sys.argv[2]); spp = int(sys.argv[3]) if len(sys.argv) > 3 else 256; procs = int(sys.argv[4]) if len(sys.argv) > 4 else 16
    outd.mkdir(parents=True, exist_ok=True)
    ms, rgbm, rgbl = models(room)
    mats = np.concatenate([m[1] for m in ms], 1).astype(F); lamps = np.concatenate([m[2] for m in ms], 1).astype(F)
    with ProcessPoolExecutor(procs) as ex: raw = sum(ex.map(work, [(mats, lamps, 100+i, -(-spp//procs), 'gold' in ROOMS[room][0]) for i in range(procs)]))/procs
    # which surface the middle of each pixel sees
    px, py = np.meshgrid(np.arange(W_), np.arange(H_)); d = np.stack([(px.ravel()+.5-W_/2)/H_*1.15, np.ones(W_*H_), -(py.ravel()+.5-H_/2)/H_*1.15], 1).astype(F); d /= np.linalg.norm(d, axis=1, keepdims=True)
    o = np.tile(np.array([0, .05, 1.35], F), (W_*H_, 1)); t, mat, _ = hit(o, d); lampy = lampseen(o, d, t+1e-2)
    lin = {}; i = 0
    for name, m, _, M in ms: lin[name] = raw[:, :, i:i+m.shape[1]]@M.T; i += m.shape[1]
    judge = [n for n in ('measured', 'smoothest') if n in lin][0]
    Y = lin[judge][-1]@np.array([.2126, .7152, .0722]); scale = .20/np.median(Y[~lampy])
    names = 'left right back front floor ceiling box1 box2 ball'.split()
    pic = {n: look(scale*v) for n, v in lin.items()}; labs = {n: lab(v) for n, v in pic.items()}
    from PIL import Image
    for n, v in pic.items(): Image.fromarray(np.rint(v[-1].reshape(H_, W_, 3)*255).astype(np.uint8)).save(outd/f'{room}-{n}.png')
    np.savez_compressed(outd/f'{room}.npz', mat=mat, lampy=lampy, **{n: (scale*v).astype(F) for n, v in lin.items()})
    res = {}
    print(f'== {room}, judged by {judge}; CIEDE2000 after AgX film: median, 95th, share over 1, over 2')
    for n in lin:
        if n == judge: continue
        for k, dep in enumerate(DEPTHS):
            e = de00(labs[n][k], labs[judge][k])[~lampy]
            print(f'{n:11s} bounces {dep:2d}: {np.median(e):5.2f} {np.percentile(e, 95):5.2f} {100*(e > 1).mean():5.1f}% {100*(e > 2).mean():5.1f}%')
        e = de00(labs[n][-1], labs[judge][-1])
        print('            by surface, median:', '  '.join(f'{names[j]} {np.median(e[(mat == j) & ~lampy]):.2f}' for j in range(9) if ((mat == j) & ~lampy).sum() > 50))
