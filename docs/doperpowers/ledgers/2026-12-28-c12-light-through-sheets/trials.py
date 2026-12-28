"""trials.py NAME OUT.wire [spread]: the sheets' trial shots."""
import math, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

rng = np.random.default_rng(7)
def rgb(h): h = h.lstrip("#"); return np.array([int(h[i:i+2], 16) for i in (0, 2, 4)], float)

def rose(n=768, tall=1.5):
    import os
    f = os.path.join(os.path.dirname(os.path.abspath(__file__)), "roses.npz")  # as the lines below drew them, for a Python without Pillow
    if os.path.exists(f): return np.load(f)[f"rose{n}"]
    """A painted window: a rose over three lancets, lead between the panes."""
    from PIL import Image, ImageDraw
    k = 2; w, h = n*k, int(n*tall)*k
    im = Image.new("RGB", (w, h), (10, 10, 12)); d = ImageDraw.Draw(im); lead = 7*k
    cs = ["#b3122b", "#1f49b6", "#e8a81c", "#1c8a4c", "#6d2a9c", "#d9581c", "#2aa7c9", "#f1e3b2"]
    cx, cy, R = w/2, w/2, w*.46
    for ring, (r0, r1, m, off) in enumerate(((.62, 1, 16, 0), (.3, .62, 8, 3), (0, .3, 4, 5))):
        for i in range(m):
            a0, a1 = 360*i/m, 360*(i+1)/m
            c = cs[(i*(3 if ring else 1) + off) % len(cs)]
            d.pieslice([cx-R*r1, cy-R*r1, cx+R*r1, cy+R*r1], a0, a1, fill=c, outline=(10, 10, 12), width=lead)
        if r0: d.ellipse([cx-R*r0-lead, cy-R*r0-lead, cx+R*r0+lead, cy+R*r0+lead], fill=(10, 10, 12))
    d.ellipse([cx-R*.1, cy-R*.1, cx+R*.1, cy+R*.1], fill=cs[7], outline=(10, 10, 12), width=lead)
    top = w*1.0
    for col in range(3 if tall > 1.2 else 0):
        x0, x1 = w*(.04+col*.32), w*(.04+col*.32+.28)
        rows = 5
        for r in range(rows):
            y0, y1 = top + (h-top-w*.03)*r/rows, top + (h-top-w*.03)*(r+1)/rows
            for s in range(2):
                a, b = x0+(x1-x0)*s/2, x0+(x1-x0)*(s+1)/2
                d.rectangle([a+lead/2, y0+lead/2, b-lead/2, y1-lead/2], fill=cs[(col*2+r*3+s*5) % len(cs)])
    return np.dstack([np.asarray(im.resize((n, int(n*tall)), Image.LANCZOS)), np.full((int(n*tall), n), 255, np.uint8)]).astype(np.uint8)

def aim(kind, at, to, lux, **k):
    l = Light(kind=kind, casts_shadows=True, **k); l.translation = list(at)
    return P.Mobject(l.aim(to, illuminance=lux))
def sky(c, lux):
    s = Light(kind="sky", color=c); s.illuminance = lux
    return P.Mobject(s)
def sun(way, lux, color="#fff1dc", angle=None):
    l = Light(kind="directional", color=color, casts_shadows=True, **({} if angle is None else dict(angular_size=angle)))
    l.translation = [-9*c for c in way]
    return P.Mobject(l.aim((0, 0, 0), illuminance=lux))

def window(spread="stained glass", bare=False):
    s = P.Scene(fps=24, background="#000000"); wall = "#000000" if bare else "#8d857b"; stone = "#b9b2a6"
    W, H, z0, x = 2.4, 3.6, 1.1, -3.6
    s.add(P.Box(12, 12, .2, color=stone, roughness=.9).move_to((1.5, 0, -.1)))
    s.add(P.Box(.3, 12, z0, color=wall).move_to((x, 0, z0/2)), P.Box(.3, 12, 6-z0-H, color=wall).move_to((x, 0, (6+z0+H)/2)))
    for g in (-1, 1): s.add(P.Box(.3, 6-W/2, H, color=wall).move_to((x, g*(6+W/2)/2, z0+H/2)))
    if not bare: s.add(P.Box(12, .3, 6, color=wall).move_to((1.5, 5.2, 3)), P.Box(12, 12, .2, color=wall).move_to((1.5, 0, 6.1)))
    pane = P.ParametricSurface(lambda u, v: (x, W*(u-.5), z0+H*v), u_range=(0, 1), v_range=(0, 1), color=P.ImagePaint(rose()), translucent=1, translucent_spread=spread, roughness=.12)
    s.add(pane)
    s.add(P.Sphere(radius=.45, color="#d8d3ca", roughness=.6).move_to((.6, .9, .45)))
    s.add(sun((1, .12, -.72), 34, angle=.53*P.DEGREES), sky("#a9c4e8", .02 if bare else 1.4))
    s.camera.set(look_at=(-1.7, .4, 1.55), distance=8.4, azimuth=-38*P.DEGREES, elevation=11*P.DEGREES, exposure=0)
    s.wait(1); return s

def shade(spread="parchment"):
    s = P.Scene(fps=24, background="#000000")
    s.add(P.Box(9, 6, .1, color="#6b4a33", roughness=.5).move_to((0, 0, -.05)), P.Box(9, .1, 5, color="#c9bfae", roughness=.9).move_to((0, 1.1, 2.5)))
    s.add(P.Cylinder(.05, 1.0, color="#b08a4a", metalness=1, roughness=.3).move_to((0, 0, .5)), P.Cylinder(.3, .06, color="#b08a4a", metalness=1, roughness=.3).move_to((0, 0, .03)))
    s.add(P.ParametricSurface(lambda u, v: ((.62-.24*v)*X.cos(u), (.62-.24*v)*X.sin(u), .95+.8*v), u_range=(0, 2*P.PI), v_range=(0, 1), color="#f1dcb0", translucent=.75, translucent_spread=spread, roughness=.8))
    s.add(aim("ball", (0, 0, 1.3), (0, 0, 0), 9, color="#ffd3a0", radius=.06), sky("#8fa3c4", .05))
    s.add(P.Sphere(radius=.22, color="#8a2f2b", roughness=.35).move_to((1.15, -.15, .22)))
    s.camera.set(look_at=(.1, 0, 1.15), distance=5.6, azimuth=-90*P.DEGREES, elevation=12*P.DEGREES, exposure=0)
    s.wait(1); return s

def leaf_picture(n=512):
    y, x = np.mgrid[0:n, 0:n]/(n-1.0); u, v = x-.5, 1-y
    half = .43*np.sin(np.pi*np.clip(v, 0, 1)**.8)**.9*(1-.25*v)
    inside = np.abs(u) < half
    mid = np.exp(-(u/.008)**2)
    side = np.zeros_like(u)
    for k in range(9):
        a = .06+.095*k
        side = np.maximum(side, np.exp(-((v-a-.55*np.abs(u))/.006)**2)*(np.abs(u) < half*.96))
    base = np.array([58, 122, 34.])*(1+.14*np.sin(40*u+13*v)*np.sin(31*v))[..., None]
    vein = np.clip(mid+.75*side, 0, 1)[..., None]
    c = base*(1-vein)+np.array([176, 200, 110.])*vein
    return np.dstack([np.clip(c, 0, 255), np.where(inside, 255, 0)]).astype(np.uint8)
def leaf(at, turn, size, spread, paint):
    m = P.ParametricSurface(lambda u, v: (size*(u-.5), .35*size*(u-.5)**2+.12*size*(v-.5)**2, size*v), u_range=(0, 1), v_range=(0, 1), color=paint, translucent=.55, translucent_spread=spread, roughness=.45)
    return m.rotate(turn, axis=P.UP).shift(at)
def leaves(spread="leaf"):
    s = P.Scene(fps=24, background="#000000")
    paint = P.ImagePaint(leaf_picture(), alpha_cutoff=.5)
    s.add(leaf((0, 0, .2), .25, 2.2, spread, paint), leaf((-.15, .55, .35), -.75, 1.7, spread, paint), leaf((.9, 1.3, .9), 1.1, 1.6, spread, paint))
    s.add(P.Box(8, 8, .1, color="#5b4d3a", roughness=.9).move_to((0, 0, -.05)), P.Cylinder(.03, 1.2, color="#4c5b2a").move_to((0, .02, -.35)))
    s.add(sun((-.12, -1, -.62), 40), sky("#b9cfe8", 2.2))
    s.camera.set(look_at=(0, 0, 1.15), distance=4.6, azimuth=-82*P.DEGREES, elevation=4*P.DEGREES, exposure=0)
    s.wait(1); return s

def curtain(spread="voile"):
    s = P.Scene(fps=24, background="#000000")
    s.add(P.Box(16, 16, .1, color="#a98c69", roughness=.6).move_to((0, 2, -.05)))
    fold = lambda u, v: (2.6*(u-.5)*2, .11*X.sin(26*u+.6*X.sin(3*v))+.05*X.sin(61*u), 3.4*v+.02)
    s.add(P.ParametricSurface(fold, u_range=(0, 1), v_range=(0, 1), resolution=(220, 24), color="#efe9dc", translucent=.6, translucent_spread=spread, roughness=.9))
    wall = "#c4bcb0"
    s.add(P.Box(2.4, .3, 4.4, color=wall).move_to((-3.8, .45, 2.2)), P.Box(2.4, .3, 4.4, color=wall).move_to((3.8, .45, 2.2)), P.Box(10, .3, 1, color=wall).move_to((0, .45, 3.9)))
    trunk = P.Cylinder(.12, 3.4, color="#4a3524").move_to((.5, 4.2, 1.7)); s.add(trunk)
    pts, tri = [], []
    for k in range(700):
        c = np.array([.5, 4.2, 2.9])+rng.normal(size=3)*np.array([.75, .75, .6]); a = rng.normal(size=3); a /= np.linalg.norm(a); b = np.cross(a, rng.normal(size=3)); b /= np.linalg.norm(b)
        n = len(pts); pts += [c-.13*a, c+.055*b, c+.13*a, c-.055*b]; tri += [(n, n+1, n+2), (n, n+2, n+3)]
    s.add(P.Mesh(np.array(pts), np.array(tri), color="#4f7a2c", roughness=.6, double_sided=True))
    s.add(sun((-.1, -1, -.5), 36), sky("#a9c4e8", 1.6))
    s.camera.set(look_at=(0, -.6, 1.3), distance=7.2, azimuth=-72*P.DEGREES, elevation=13*P.DEGREES, exposure=0)
    s.wait(1); return s

def cloth(spread=.5, lamps=1):
    """The plain one: a painted sheet over a floor, lamps above."""
    s = P.Scene(fps=24, background="#000000")
    s.add(P.Box(10, 10, .1, color="#ffffff", roughness=1).move_to((0, 0, -.05)))
    s.add(P.ParametricSurface(lambda u, v: (3*(u-.5), 3*(v-.5), 1.0), u_range=(0, 1), v_range=(0, 1), color=P.ImagePaint(rose(512, 1.0)), translucent=1, translucent_spread=spread, roughness=1))
    for k in range(lamps):
        s.add(aim("ball", (1.2*math.cos(1.57*k+.4), 1.2*math.sin(1.57*k+.4), 4), (0, 0, 0), 24/lamps, color="#ffffff", radius=.05))
    s.camera.set(look_at=(0, -.4, .3), distance=6.5, azimuth=-90*P.DEGREES, elevation=24*P.DEGREES, exposure=0)
    s.wait(1); return s

SHOTS = dict(window=window, bare=lambda sp="stained glass": window(sp, True), shade=shade, leaves=leaves, curtain=curtain, cloth=cloth, cloth4=lambda sp=.5: cloth(sp, 4))
if __name__ == "__main__":
    name, out, *rest = sys.argv[1:]
    arg = [float(rest[0]) if rest[0].replace(".", "").isdigit() else rest[0]] if rest else []
    open(out, "wb").write(SHOTS[name](*arg).to_wire(for_build=True)); print(name, "ok")
