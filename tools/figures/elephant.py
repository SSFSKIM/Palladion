"""Writes the library's elephant as a .glb: a creature with bones and weights, from formulas alone (surfaces, colours, eyes, lids, hair).

    uv run --python 3.12 --with numpy,scipy,scikit-image,pillow python tools/figures/elephant.py elephant.glb
    palladion figure elephant.glb elephant --height 1.0      # then its card, set by looking at its sheets: P.Figure("elephant") has it

A pattern for a creature of one's own: bones as places, a body as distances joined softly (`parts`, `body`), each part naming the bones it
goes with (`give`). In the figure's own ways: x its left, -y forward, z up, metres."""
import json, struct, sys, numpy as np
from skimage.measure import marching_cubes
from scipy.ndimage import gaussian_filter
A = lambda *v: np.array(v, np.float32)
H = .0080

# ---------- bones -------------------------------------------------------
B = {}                                                    # name: (parent, place)
def bone(n, parent, *at): B[n] = (parent, A(*at))
bone("root", None, 0, .12, 0)
bone("hips", "root", 0, .30, .56); bone("spine", "hips", 0, .10, .58); bone("chest", "spine", 0, -.06, .58)
bone("neck", "chest", 0, -.20, .64); bone("head", "neck", 0, -.28, .70)
bone("jaw", "head", 0, -.33, .60)
TR = [A(0,-.47,.665), A(0,-.545,.60), A(0,-.585,.52), A(0,-.605,.435), A(0,-.612,.35), A(0,-.612,.27), A(0,-.61,.195), A(0,-.615,.13), A(0,-.645,.08), A(0,-.69,.065)]
for i in range(9): bone(f"trunk{i+1}", f"trunk{i}" if i else "head", *TR[i])
TA = [A(0,.445,.62), A(0,.50,.53), A(0,.515,.44), A(0,.515,.35), A(0,.52,.25)]
for i in range(4): bone(f"tail{i+1}", f"tail{i}" if i else "hips", *TA[i])
HA = [A(0,-.33,.90), A(.0,-.35,.955), A(0,-.39,1.0)]
for i in range(2): bone(f"tuft{i+1}", f"tuft{i}" if i else "head", *HA[i])
EO = A(.86,.51,0); EN = A(.51,-.86,0)                     # an ear's way out and its front, on the left
EA = A(.135,-.25,.76)
for s, n in ((1,"L"), (-1,"R")):
    m = A(s,1,1)
    bone(f"thigh.{n}", "hips", *(m*A(.12,.31,.50))); bone(f"shin.{n}", f"thigh.{n}", *(m*A(.125,.285,.27))); bone(f"hindfoot.{n}", f"shin.{n}", *(m*A(.125,.315,.075)))
    bone(f"arm.{n}", "chest", *(m*A(.12,-.10,.50))); bone(f"forearm.{n}", f"arm.{n}", *(m*A(.125,-.085,.27))); bone(f"forefoot.{n}", f"forearm.{n}", *(m*A(.125,-.10,.075)))
    bone(f"ear1.{n}", "head", *(m*EA)); bone(f"ear2.{n}", f"ear1.{n}", *(m*(EA+.11*EO)))
    bone(f"eye.{n}", "head", *(m*A(.098,-.468,.745))); bone(f"lid.{n}", "head", *(m*A(.098,-.468,.745))); bone(f"lowlid.{n}", "head", *(m*A(.098,-.468,.745)))
NAMES = list(B); ID = {n: i for i, n in enumerate(NAMES)}

# ---------- shapes ------------------------------------------------------
def ell(p, c, r, rot=None):
    q = p - c
    if rot is not None: q = q @ rot
    k0 = np.linalg.norm(q/A(*r), axis=-1); k1 = np.linalg.norm(q/A(*r)**2, axis=-1)
    return k0*(k0-1)/np.maximum(k1, 1e-6)
def chain(p, pts, rad, ripple=0, period=.03):
    """distance to a chain of round cones, and how far along it (in segments)"""
    best = None
    lens = np.cumsum([0]+[np.linalg.norm(b-a) for a, b in zip(pts, pts[1:])])
    for i, (a, b) in enumerate(zip(pts, pts[1:])):
        ab = b-a; t = np.clip(((p-a)@ab)/(ab@ab), 0, 1)
        r = rad[i]+(rad[i+1]-rad[i])*t
        if ripple: r = r + ripple*np.abs(np.sin(np.pi*(lens[i]+t*(lens[i+1]-lens[i]))/period))**.7*np.clip((i+t)/1.5,0,1)
        d = np.linalg.norm(p-(a+t[...,None]*ab), axis=-1)-r
        if best is None: best, along = d, i+t
        else:
            m = d < best; best = np.where(m, d, best); along = np.where(m, i+t, along)
    return best, along
def smin(a, b, k):
    h = np.maximum(k-np.abs(a-b), 0)/k
    return np.minimum(a, b)-h*h*k/4
def smax(a, b, k): return -smin(-a, -b, k)
def ear(p):                                               # the left one
    q = p-EA; o = q@EO; z = q[...,2]; n = q@EN
    n = n + 1.1*np.maximum(o-.02,0)**2 - .06*np.sin(o*30)*np.clip(o/.2,0,1)*np.clip(-z/.1,0,1)*.4      # its hollow, a soft fold
    c = lambda x, y, r: np.hypot(o-x, z-y)-r
    f = smin(smin(c(.125,.055,.135), c(.11,-.075,.10), .10), c(.0,.0,.055), .10)
    t = .0165-.004*np.clip(o/.25,0,1)
    return smax(f, np.abs(n)-t, .034)
LEGR = [.098,.088,.078,.082,.086]
def leg(p, hind):
    pts = [A(.115,.30,.50),A(.125,.285,.28),A(.125,.315,.09),A(.125,.318,.0)] if hind else [A(.11,-.09,.50),A(.125,-.085,.28),A(.125,-.10,.09),A(.125,-.103,.0)]
    return chain(p, pts, [.115 if hind else .10,.080,.072,.080])
def nails(p, hind):
    y0 = .318 if hind else -.103; d = None
    for a in (-38, 0, 38):
        a = np.radians(a); c = A(.125+.070*np.sin(a), y0-.070*np.cos(a), .020)
        e = np.linalg.norm((p-c)/A(1,1,1.25), axis=-1)-.017; d = e if d is None else np.minimum(d, e)
    return d

def parts(p):
    """each part: its distance and the bones it goes with, as (distance, {bone: weight})"""
    P = {}; q = p*A(1,1,1); a = np.abs(p[...,0]); s = np.stack([a, p[...,1], p[...,2]], -1)
    y = p[...,1]
    P["rump"] = ell(p, A(0,.27,.565), (.195,.20,.205))
    P["belly"] = ell(p, A(0,.09,.535), (.205,.27,.205))
    P["chest"] = ell(p, A(0,-.09,.565), (.18,.17,.19))
    P["neck"] = chain(p, [A(0,-.12,.62), A(0,-.29,.70)], [.14,.135])[0]
    P["skull"] = ell(p, A(0,-.335,.735), (.178,.170,.175))
    P["domes"] = ell(s, A(.055,-.345,.835), (.095,.105,.085))
    P["cheeks"] = ell(s, A(.085,-.41,.655), (.082,.085,.075))
    P["jaw"] = ell(p, A(0,-.415,.568), (.078,.105,.040))
    P["ear"] = ear(s)
    P["hind"], P["hindAlong"] = leg(s, True); P["fore"], P["foreAlong"] = leg(s, False)
    P["hindnail"], P["forenail"] = nails(s, True), nails(s, False)
    P["trunk"], P["trunkAlong"] = chain(p, [A(0,-.40,.70)]+TR, [.10,.088,.076,.066,.058,.051,.046,.042,.038,.034,.029], ripple=.0032, period=.027)
    P["tail"], P["tailAlong"] = chain(p, TA[:-1]+[A(0,.517,.30)], [.030,.020,.015,.012,.011])
    P["slit"] = ell(p-np.stack([0*a, 0*a, 2.6*np.maximum(a-.03,0)**2*3], -1), A(0,-.43,.600), (.115,.115,.0095))
    return P
def body(P):
    b = smin(smin(P["rump"], P["belly"], .10), P["chest"], .10)
    b = smin(b, P["hind"], .055); b = smin(b, P["fore"], .055)
    b = smin(b, P["tail"], .03)
    h = smin(smin(P["skull"], P["domes"], .06), P["cheeks"], .06)
    h = smin(h, P["neck"], .07); h = smin(h, P["jaw"], .02)
    h = smax(h, -P["slit"], .008)
    h = smin(h, P["trunk"], .05); h = smin(h, P["ear"], .03)
    b = smin(b, h, .06)
    return smin(smin(b, P["hindnail"], .006), P["forenail"], .006)

lo, hi = A(-.46,-.78,-.04), A(.46,.60,1.0)
axes = [np.arange(l, h, H, np.float32) for l, h in zip(lo, hi)]
half = [axes[0][axes[0] > -.03], axes[1], axes[2]]        # one half, then its mirror
n = (int(round(hi[0]/H))+4)
xs = np.arange(-4, n)*H                                   # so that a plane of the grid lies in the middle
G = np.stack(np.meshgrid(xs, axes[1], axes[2], indexing="ij"), -1).astype(np.float32)
F = np.empty(G.shape[:3], np.float32)
for i in range(G.shape[0]): F[i] = body(parts(G[i]))
F = np.concatenate([F[4:][::-1][:-1], F[4:]], 0)
F = gaussian_filter(F, .6)
F = np.maximum(F, -(axes[2][None,None,:]-.0))             # flat soles
V, T, _, _ = marching_cubes(F, 0, spacing=(H,H,H))
V = V + A(-(n-1)*H, axes[1][0], axes[2][0]); V = V.astype(np.float32)
def field(p): return body(parts(p))
def normals(p):
    e = .003; g = np.stack([field(p+e*A(*(np.arange(3)==k)))-field(p-e*A(*(np.arange(3)==k))) for k in range(3)], -1)
    g /= np.maximum(np.linalg.norm(g, axis=-1, keepdims=True), 1e-9)
    g[p[:,2] < .002] = A(0,0,-1); return g
for _ in range(4):                                        # onto the shape itself, which the grid only steps along
    n_ = normals(V); d_ = np.clip(field(V), -.004, .004); up = V[:,2] > .004; V[up] -= .8*(d_[:,None]*n_)[up]
N = normals(V)
fn = np.cross(V[T[:,1]]-V[T[:,0]], V[T[:,2]]-V[T[:,0]])
if (fn*N[T[:,0]]).sum() < 0: T = T[:, ::-1]

# ---------- weights -----------------------------------------------------
P_ = parts(V); W = np.zeros((len(V), len(B)), np.float32)
def share(*ds, k=.012): return np.exp(-np.maximum(np.min(ds, 0), -.012)/k)
def step(x, a, b): t = np.clip((x-a)/(b-a), 0, 1); return t*t*(3-2*t)
L = V[:,0] > 0; y = V[:,1]
def give(w, names, along, mids, soft):
    """a share w, handed along a chain: from one bone to the next round `mids`"""
    left = w.copy()
    for i, nm in enumerate(names):
        nxt = step(along, mids[i]-soft, mids[i]+soft) if i < len(mids) else np.zeros_like(w)
        W[:, ID[nm]] += left*(1-nxt); left = left*nxt
give(share(P_["rump"], P_["belly"], P_["chest"], k=.02), ["hips","spine","chest"], -y, [-.18,.0], .13)
nk = share(P_["neck"], k=.02); give(nk, ["chest","neck","head"], -y, [.16,.27], .05)
W[:, ID["head"]] += share(P_["skull"], P_["domes"], P_["cheeks"], k=.012)*1.5
jw = share(P_["jaw"], k=.007)*np.where((V[:,2] < .603) & (y < -.33), 3, .0); W[:, ID["jaw"]] += jw
low = (V[:,2] < .603) & (y < -.36) & (P_["trunk"] > .012) & (P_["jaw"] < .01)
W[low, ID["head"]] *= .05
up = (V[:,2] >= .603); W[up, ID["jaw"]] = 0
for s, nm in ((True,"L"), (False,"R")):
    side = np.where(L == s, 1., 0.).astype(np.float32)
    give(side*share(P_["hind"], P_["hindnail"], k=.018), [f"thigh.{nm}", f"shin.{nm}", f"hindfoot.{nm}"], P_["hindAlong"], [1, 2], .32)
    give(side*share(P_["fore"], P_["forenail"], k=.018), [f"arm.{nm}", f"forearm.{nm}", f"forefoot.{nm}"], P_["foreAlong"], [1, 2], .32)
    o = (np.stack([np.abs(V[:,0]), y, V[:,2]], -1)-EA)@EO
    e = side*share(P_["ear"], k=.007)*step(o, -.01, .06)*4
    give(e, [f"ear1.{nm}", f"ear2.{nm}"], o, [.13], .09)
tk = share(P_["trunk"], k=.014)*2.0
give(tk, ["head"]+[f"trunk{i+1}" for i in range(9)], P_["trunkAlong"], [1.0+i for i in range(9)], .75)
give(share(P_["tail"], k=.008)*2*(y > .43), ["hips"]+[f"tail{i+1}" for i in range(4)], P_["tailAlong"]+1, [1.0,2,3,4], .6)
W[np.arange(len(V)), np.argmax(W, 1)] += 1e-6

# ---------- colours (linear light) --------------------------------------
def lin(h): c = np.array([int(h[i:i+2],16) for i in (1,3,5)])/255; return np.where(c<=.04045, c/12.92, ((c+.055)/1.055)**2.4).astype(np.float32)
SKIN, DEEP, PALE, PINK, NAIL, MOUTH = map(lin, ("#7d82a8","#5b5d86","#a7a1b8","#d98d90","#efe3cf","#8c2f3a"))
C = np.tile(SKIN, (len(V),1))
def mix(C, c, t): return C*(1-t[:,None])+c*t[:,None]
C = mix(C, PALE, .7*step(-N[:,2], .1, .9)*step(V[:,2], .3, .4))
C = mix(C, DEEP, .55*step(N[:,2], .2, 1)*step(V[:,2], .6, .9)); C = mix(C, DEEP, .6*step(-V[:,2], -.14, -.02))
s = np.stack([np.abs(V[:,0]), y, V[:,2]], -1); ns = np.stack([N[:,0]*np.sign(V[:,0]), N[:,1], N[:,2]], -1); o = (s-EA)@EO
inside = step(-P_["ear"], -.012, -.0)*step(o, .03, .09)*step(ns@EN, .2, .7); rim = step(-(np.hypot(o-.12, V[:,2]-EA[2]-.0)-.16), -.0, .05)
C = mix(C, PINK, inside*(.35+.6*rim))
C = mix(C, PINK, .75*step(P_["trunkAlong"], 9.2, 10)*(P_["trunk"] < .01)); C = mix(C, PINK, .35*step(-P_["cheeks"], -.004, .002)*step(-N[:,1], .1,.8)*(P_["trunk"]>.02))
C = mix(C, NAIL, step(-np.minimum(P_["hindnail"], P_["forenail"]), -.003, .0005))
C = mix(C, MOUTH, step(-P_["slit"], -.0045, -.001)*(P_["trunk"] > .008)*(np.abs(V[:,0]) < .092))
ring = np.abs(np.sin(np.pi*P_["trunkAlong"]*.085/.027)); 
rng = np.random.default_rng(3); C *= (1+.05*np.sin(V[:,:1]*41+np.sin(V[:,1:2]*37)*2)*np.sin(V[:,2:]*43+1))
C = C.clip(0,1)

# ---------- eyes, lids, hair: parts of their own -------------------------
def ball(c, axis, r, bands):
    """a ball with its pole along axis; bands: (up to degrees, colour)"""
    axis = axis/np.linalg.norm(axis); u = np.cross(axis, A(0,0,1)); u /= np.linalg.norm(u); w = np.cross(u, axis)
    v, nn, col, t = [], [], [], []; a0 = 0
    for a1, cc in bands:
        k = max(2, int((a1-a0)/6)+1); base = len(v)
        for a in np.radians(np.linspace(a0, a1, k)):
            for b in np.linspace(0, 2*np.pi, 40, endpoint=False):
                d = np.cos(a)*axis+np.sin(a)*(np.cos(b)*u+np.sin(b)*w); v.append(c+r*d); nn.append(d); col.append(cc)
        for i in range(k-1):
            for j in range(40):
                a_, b_ = base+i*40+j, base+i*40+(j+1)%40; t += [(a_, a_+40, b_), (b_, a_+40, b_+40)]
        a0 = a1
    return orient(A(*v), A(*nn), A(*col), np.array(t))
def orient(v, nn, col, t):
    f = np.cross(v[t[:,1]]-v[t[:,0]], v[t[:,2]]-v[t[:,0]]); bad = (f*nn[t[:,0]]).sum(1) < 0; t[bad] = t[bad][:, ::-1]; return v, nn, col, t
def lid(c, face, r0, r1, a0, a1, colour):
    """a shell from angle a0 to a1 above the way the eye looks, round the hinge that lies across it"""
    face = face/np.linalg.norm(face); h = np.cross(face, A(0,0,1)); h /= np.linalg.norm(h); up = np.cross(h, face)
    prof = [(r1, a) for a in np.linspace(a0, a1, 22)]; prof = [(r0, a0), ((r0*.7+r1*.3), a0-3.5*np.sign(a1-a0)), ((r0*.3+r1*.7), a0-3.5*np.sign(a1-a0))]+prof
    v, nn, t = [], [], []; m = 25
    for r, a in prof:
        for b in np.linspace(-np.pi/2, np.pi/2, m):
            d = np.sin(b)*h+np.cos(b)*(np.cos(np.radians(a))*face+np.sin(np.radians(a))*up); v.append(c+r*d); nn.append(d)
    for i in range(len(prof)-1):
        for j in range(m-1): k = i*m+j; t += [(k, k+m, k+1), (k+1, k+m, k+m+1)]
    return orient(A(*v), A(*nn), np.tile(colour, (len(v),1)), np.array(t))
WHITE, IRIS, IRIS2, BLACK = map(lin, ("#f7f1ea","#7a4a24","#4a2a14","#0b0808")); LID = lin("#6a6d96"); HAIR = lin("#4a3b46")
groups = {"skin": [(V, N, C, T, W)], "eye": [], "hair": []}
def rigid(g, m, b): w = np.zeros((len(m[0]), len(B)), np.float32); w[:, ID[b]] = 1; groups[g].append((*m, w))
ER = .047
for s, nm in ((1,"L"), (-1,"R")):
    c = B[f"eye.{nm}"][1]; f = A(s*.42,-.9,.02)
    rigid("eye", ball(c, f, ER, [(21, BLACK), (36, IRIS), (41, IRIS2), (180, WHITE)]), f"eye.{nm}")
    rigid("skin", lid(c, f, ER+.0008, ER+.0050, 42, 185, LID), f"lid.{nm}")
    rigid("skin", lid(c, f, ER+.0006, ER+.0040, -44, -185, LID), f"lowlid.{nm}")
def strand(pts, rad, bones_, mids, soft):
    v, nn, t = [], [], []; m = 7; pts = np.array(pts)
    for i, p in enumerate(pts):
        d = pts[min(i+1,len(pts)-1)]-pts[max(i-1,0)]; d /= np.linalg.norm(d); u = np.cross(d, A(1,.2,.1)); u /= np.linalg.norm(u); w = np.cross(d, u); r = rad*(1-(i/(len(pts)-1))**2*.85)
        for b in np.linspace(0, 2*np.pi, m, endpoint=False): e = np.cos(b)*u+np.sin(b)*w; v.append(p+r*e); nn.append(e)
    for i in range(len(pts)-1):
        for j in range(m): a, b = i*m+j, i*m+(j+1)%m; t += [(a, a+m, b), (b, a+m, b+m)]
    v, nn, c, t = orient(A(*v), A(*nn), np.tile(HAIR, (len(v),1)), np.array(t))
    al = np.repeat(np.linspace(0, len(bones_), len(pts)), m); w = np.zeros((len(v), len(B)), np.float32); left = np.ones(len(v))
    for i, b in enumerate(bones_):
        nx = step(al, mids[i]-soft, mids[i]+soft) if i < len(mids) else np.zeros(len(v)); w[:, ID[b]] += left*(1-nx); left = left*nx
    groups["hair"].append((v, nn, c, t, w))
for k in range(16):                                       # the tuft on its head
    a = rng.uniform(0, 2*np.pi); r = .026*np.sqrt(rng.uniform()); o_ = A(np.cos(a)*r, np.sin(a)*r, 0); q = rng.uniform(.7, 1.15)
    s = np.linspace(0, 1, 9)[:,None]
    strand(A(0,-.335,.895)+o_+q*(s*A(o_[0]*1.6,.0,.115)+s**2*A(o_[0]*2,-.075,-.035)), .0042, ["tuft1","tuft2"], [1.], .6)
for k in range(22):                                       # and of its tail
    a = rng.uniform(0, 2*np.pi); o_ = A(np.cos(a), np.sin(a), 0)*.009; s = np.linspace(0, 1, 9)[:,None]; q = rng.uniform(.75, 1.1)
    strand(A(0,.517,.325)+o_*.7+q*(s*A(0,0,-.12)+np.sin(s*2.6)*o_*2.2), .0040, ["tail4"], [], 1)

# ---------- glTF --------------------------------------------------------
g = lambda v: np.stack([v[...,0], v[...,2], -v[...,1]], -1).astype(np.float32)       # y up, looks to +z
blob = bytearray(); views, acc = [], []
def put(a, comp, typ, target=None, mm=False, norm=False):
    while len(blob) % 4: blob.append(0)
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": a.nbytes, **({"target": target} if target else {})}); blob.extend(a.tobytes())
    x = {"bufferView": len(views)-1, "componentType": comp, "count": len(a), "type": typ}
    if mm: x["min"], x["max"] = a.min(0).tolist(), a.max(0).tolist()
    acc.append(x); return len(acc)-1
MAT = {"skin": .62, "eye": .08, "hair": .5}; prims = []
def srgb(c): c = np.clip(c,0,1); return np.where(c<=.0031308, c*12.92, 1.055*c**(1/2.4)-.055)
data = []; count = 0
for gi, (nm, ms) in enumerate(groups.items()):
    for v, nn, c, t, w in (ms if nm != 'eye' else []): data.append((gi, v[t].reshape(-1,3), nn[t].reshape(-1,3), c[t], w[t].reshape(-1, len(B)) if len(t) < 9000 else None, w, t)); count += len(t)
side = int(np.ceil(np.sqrt(count))); tex = np.zeros((side*4, side*4, 3), np.float32); k0 = 0     # each triangle has 4 by 4 texels of its own
yy, xx = np.mgrid[0:4,0:4]/3.; q_ = np.maximum(xx+yy, 1); xx, yy = xx/q_, yy/q_
for gi in range(len(groups)):
    vs, ns_, uv, ws, js_ = [], [], [], [], []
    for g_, v, nn, c, _, w, t in data:
        if g_ != gi: continue
        k = np.arange(k0, k0+len(t)); k0 += len(t); r, q = k//side, k%side
        block = c[:,0][:,None,None]*(1-xx-yy)[None,...,None]+c[:,1][:,None,None]*xx[None,...,None]+c[:,2][:,None,None]*yy[None,...,None]
        for i in range(4):
            for j in range(4): tex[r*4+i, q*4+j] = block[:,i,j]
        uv.append((np.stack([np.stack([q*4+.5, r*4+.5],-1), np.stack([q*4+3.5, r*4+.5],-1), np.stack([q*4+.5, r*4+3.5],-1)], 1)/(side*4)).reshape(-1,2))
        j = np.argsort(-w, 1)[:, :4]; w = np.take_along_axis(w, j, 1); w = w/w.sum(1, keepdims=True); j = np.where(w > 0, j, 0)
        vs.append(v); ns_.append(nn); ws.append(w[t].reshape(-1,4)); js_.append(j[t].reshape(-1,4))
    if gi == 1:                                           # an eye has a picture of its own: what it shows from its pole to its back
        for v, nn, c, t, w in groups["eye"]:
            f = nn[0]; ang = np.arccos(np.clip(nn@f, -1, 1))/np.pi; uv.append(np.stack([0*ang+.5, ang], -1)[t].reshape(-1,2)); vs.append(v[t].reshape(-1,3)); ns_.append(nn[t].reshape(-1,3))
            j = np.argsort(-w, 1)[:, :4]; w = np.take_along_axis(w, j, 1); j = np.where(w > 0, j, 0); ws.append(w[t].reshape(-1,4)); js_.append(j[t].reshape(-1,4))
    v, nn, uv, w, j = map(np.concatenate, (vs, ns_, uv, ws, js_)); nn = nn/np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-9)
    prims.append({"attributes": {"POSITION": put(g(v), 5126, "VEC3", 34962, True), "NORMAL": put(g(nn), 5126, "VEC3", 34962), "TEXCOORD_0": put(uv.astype(np.float32), 5126, "VEC2", 34962),
        "JOINTS_0": put(j.astype(np.uint8), 5121, "VEC4", 34962), "WEIGHTS_0": put(w.astype(np.float32), 5126, "VEC4", 34962)}, "indices": put(np.arange(len(v), dtype=np.uint32), 5125, "SCALAR", 34963), "material": gi})
    print(list(groups)[gi], len(v)//3, "faces", v.min(0), v.max(0))
import io; from PIL import Image
d_ = (np.arange(1024)+.5)/1024*180; e_ = np.zeros((1024,3), np.float32)
e_[:] = lin("#fbf4ea"); st = lambda a, b: np.clip((d_-a)/(b-a), 0, 1)[:,None]
e_ = lin("#2a140c")*(1-st(47,50))+e_*st(47,50); e_ = (lin("#8a4a1e")*(1-st(26,44))+lin("#4a2412")*st(26,44))*(1-st(42,46))+e_*st(42,46); e_ = lin("#070404")*(1-st(26,29))+e_*st(26,29)
f2 = io.BytesIO(); Image.fromarray(np.repeat((srgb(e_)*255+.5).astype(np.uint8)[:,None], 8, 1)).save(f2, "PNG"); 
while len(blob) % 4: blob.append(0)
views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(f2.getvalue())}); blob.extend(f2.getvalue())
f_ = io.BytesIO(); Image.fromarray((srgb(tex)*255+.5).astype(np.uint8)).save(f_, "PNG")
while len(blob) % 4: blob.append(0)
views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(f_.getvalue())}); blob.extend(f_.getvalue()); image = len(views)-1
ibm = np.tile(np.eye(4, dtype=np.float32), (len(B),1,1))
for i, n_ in enumerate(NAMES): ibm[i,3,:3] = -g(B[n_][1])
nodes = []
for n_ in NAMES:
    par, at = B[n_]; rel = g(at)-(g(B[par][1]) if par else 0); kids = [ID[k] for k in NAMES if B[k][0] == n_]
    nodes.append({"name": n_, "translation": [float(x) for x in rel], **({"children": kids} if kids else {})})
nodes.append({"name": "elephant", "mesh": 0, "skin": 0})
doc = {"asset": {"version": "2.0", "generator": "elephant.py"}, "scene": 0, "scenes": [{"nodes": [0, len(nodes)-1]}], "nodes": nodes, "meshes": [{"name": "elephant", "primitives": prims}],
       "skins": [{"joints": list(range(len(B))), "skeleton": 0, "inverseBindMatrices": put(ibm, 5126, "MAT4")}],
       "materials": [{"name": n_, "pbrMetallicRoughness": {"baseColorTexture": {"index": 1 if n_ == "eye" else 0}, "metallicFactor": 0, "roughnessFactor": r}, **({"doubleSided": True} if n_ == "skin" else {})} for n_, r in MAT.items()],
       "images": [{"bufferView": image, "mimeType": "image/png"}, {"bufferView": image-1, "mimeType": "image/png"}], "textures": [{"source": 0}, {"source": 1}], "accessors": acc, "bufferViews": views}
while len(blob) % 4: blob.append(0)
doc["buffers"] = [{"byteLength": len(blob)}]
js = json.dumps(doc).encode(); js += b" "*(-len(js) % 4)
open(sys.argv[1], "wb").write(struct.pack("<III", 0x46546C67, 2, 28+len(js)+len(blob))+struct.pack("<II", len(js), 0x4E4F534A)+js+struct.pack("<II", len(blob), 0x004E4942)+bytes(blob))
