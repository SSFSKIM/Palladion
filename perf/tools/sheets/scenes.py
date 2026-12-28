"""Thin sheets that light goes through, each a scene to judge them by: `python scenes.py NAME... OUT_DIR` writes the packages.
With THROUGH=0 the same without light going through."""
import os, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

ON = float(os.environ.get("THROUGH", 1))
DIST, SPIN = float(os.environ.get("DIST", 1)), float(os.environ.get("SPIN", 1))
def lamp(kind, at, aim=None, lux=None, **kw):
    power = kw.pop("power", None)
    l = Light(kind=kind, casts_shadows=kw.pop("casts_shadows", True), **kw)
    if power is not None: l.power = power
    l.translation = at
    return P.Mobject(l.aim(aim, illuminance=lux)) if aim is not None else P.Mobject(l)
def sky(lux, color="#a9c4ea", **kw):
    l = Light(kind="sky", color=color, casts_shadows=True, **kw); l.illuminance = lux
    return P.Mobject(l)

def leaf_mesh(n=6, bend=.35):
    """A blade of one face, 1 long along x, its tip bent down, folded a little along its rib."""
    u, v = np.meshgrid(np.linspace(0, 1, 2*n+1), np.linspace(-1, 1, n+1), indexing="ij")
    w = .28*np.sin(np.pi*u**.75)*(1-.25*u)
    p = np.stack([u, v*w, -bend*u*u + .25*np.abs(v)*w], -1).reshape(-1, 3)
    i = np.arange(2*n*n).reshape(2*n, n); a = (i//n)*(n+1)+i%n
    f = np.stack([a, a+n+1, a+n+2, a, a+n+2, a+1], -1).reshape(-1, 3)
    return p, f, np.stack([u, v*.5+.5], -1).reshape(-1, 2)

def tree():
    s = P.Scene(fps=24, background="#c9dcf2")
    rng = np.random.default_rng(3)
    tips, twigs = [], []
    def grow(at, way, length, thick, level):
        end = at + way*length
        twigs.append((at, end, thick))
        if level == 0:
            tips.append((end, way)); return
        for k in range(3 if level > 1 else 4):
            side = rng.normal(size=3); side -= way*side.dot(way); side /= np.linalg.norm(side)
            to = way*.8 + side*rng.uniform(.45, .85) + np.array([0, 0, .12]); to /= np.linalg.norm(to)
            grow(end - way*length*rng.uniform(0, .35), to, length*rng.uniform(.62, .8), thick*.62, level-1)
    grow(np.array([0., 0, 0]), np.array([.05, 0, 1.]), 2.2, .16, 5)
    places, turns, size, tint = [], [], [], []
    for end, way in tips:
        for k in range(11):
            f = way + rng.normal(size=3)*.8 + np.array([0, 0, -.25]); f /= np.linalg.norm(f)
            side = np.cross([0, 0, 1.], f); side /= np.linalg.norm(side); up = np.cross(f, side)
            a = rng.normal()*.5; side, up = side*np.cos(a)+up*np.sin(a), up*np.cos(a)-side*np.sin(a)
            m = np.stack([f, side, up], 1); w = np.sqrt(max(1+np.trace(m), 1e-9))/2
            q = np.array([m[2,1]-m[1,2], m[0,2]-m[2,0], m[1,0]-m[0,1]])/(4*w)
            places.append(end - way*rng.uniform(0, .5)); turns.append((*q, w)); size.append(rng.uniform(.13, .24)); tint.append(rng.integers(0, 3))
    p, f, uv = leaf_mesh()
    leaves = [P.Mesh(p, f, normals="smooth", color=c, roughness=.5, double_sided=True, translucent=.5*ON, translucent_color=None if not ON else t)
              for c, t in (("#4f7a2c", "#a3c43a"), ("#5d8a33", "#b6cf48"), ("#456f2a", "#93b52f"))]
    print(len(places), "leaves,", len(places)*len(f), "triangles")
    s.add(P.Copies(leaves, P.Rows(place=np.array(places), turn=np.array(turns), size=np.array(size), which=np.array(tint))))
    for a, b, t in twigs: s.add(P.Line3D(a, b, thickness=t*.5, color="#5b4632"))
    s.add(P.Box(60, 60, .1, color="#7d9a58").shift(.05*P.IN))
    s.add(sun((-.35, -1, -.55), 7, "#fff0d8"), sky(1.3))
    s.camera.set(look_at=(0, 0, 4.4), distance=5.2*DIST, azimuth=-90*P.DEGREES, elevation=-12*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*8*P.DEGREES), run_time=2, rate_func=P.linear)
    return s
def sun(way, lux, color="#fff4e0"):
    l = Light(kind="directional", color=color, casts_shadows=True)
    w = np.array(way, float); l.translation = -w*10
    return P.Mobject(l.aim((0, 0, 0), illuminance=lux))

def shade():
    """A lampshade on a table, a lamp in it; and a paper lantern that hangs."""
    s = P.Scene(fps=24, background="#101318")
    s.add(P.Box(12, 12, .1, color="#6b5441").shift(.05*P.IN), P.Box(12, .1, 7, color="#8c8f96").move_to((0, 2.4, 3.5)))
    paper = dict(color="#f3e6cd", translucent=.5*ON, roughness=.9)
    s.add(cone(-1.3, paper))
    s.add(P.Cylinder(.05, 1.3, color="#3a3230").move_to((-1.3, 0, .65)), P.Cylinder(.45, .06, color="#3a3230").move_to((-1.3, 0, .03)))
    s.add(P.Sphere((-1.3, 0, 1.45), .1, color=P.WHITE, glow=P.Glow(white=1, size=.4), casts_shadows=False))
    s.add(lamp("ball", (-1.3, 0, 1.45), radius=.1, power=420, color="#ffd9a0"))
    n, m = 240, 160  # a paper globe: thin wire hoops under the paper, which sags a little between them
    a, b = np.meshgrid(np.linspace(0, 2*np.pi, n+1), np.linspace(.12, np.pi-.12, m+1), indexing="ij")
    r = .75*(1-.03*np.abs(np.cos(8*b))**6*0-.025*(1-np.abs(np.sin(9*b))**.6)*0+.02*np.abs(np.sin(9*b)))
    p = np.stack([1.35+r*np.sin(b)*np.cos(a), .1+r*np.sin(b)*np.sin(a), 2.0+r*np.cos(b)*.92], -1).reshape(-1, 3)
    i = np.arange(n*m); k = (i//m)*(m+1)+i % m; f = np.stack([k, k+1, k+m+2, k, k+m+2, k+m+1], -1).reshape(-1, 3)
    s.add(P.Mesh(p, f, normals="smooth", color="#e9503a", translucent=.45*ON, roughness=.9, double_sided=True))
    for q in np.arange(1, 9)*np.pi/9:
        if .12 < q < np.pi-.12: s.add(P.Torus(.75*np.sin(q)-.006, .006, color="#3a2418").move_to((1.35, .1, 2.0+.75*.92*np.cos(q))))
    s.add(lamp("ball", (1.35, .1, 1.95), radius=.12, power=420, color="#ffcf90"))
    s.add(P.Box(.5, .5, .5, color="#5a86b0", bevel=.04).move_to((.2, -.9, .25)))
    s.camera.set(look_at=(0, 0, 1.35), distance=7*DIST, azimuth=-90*P.DEGREES, elevation=10*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*20*P.DEGREES), run_time=2)
    return s
def cone(x, paper, n=96):
    a = np.linspace(0, 2*np.pi, n, endpoint=False); r = [(1.0, .95), (.55, 2.0)]
    p = np.concatenate([np.stack([x+q*np.cos(a), q*np.sin(a), np.full(n, z)], 1) for q, z in r]); i = np.arange(n); j = (i+1) % n
    f = np.concatenate([np.stack([i, j, n+j], 1), np.stack([i, n+j, n+i], 1)])
    return P.Mesh(p, f, normals="smooth", crease=60*P.DEGREES, double_sided=True, **paper)

def curtain():
    """Linen folds before a window at noon, in a room."""
    s = P.Scene(fps=24, background="#dfe9f5")
    wall = "#a9a39a"
    for x, z, w, h in ((-3.4, 1.7, 3.2, 3.6), (3.4, 1.7, 3.2, 3.6), (0, 3.2, 3.6, .6), (0, .2, 3.6, .6)): s.add(P.Box(w, .2, h, color=wall).move_to((x, 1.6, z)))
    s.add(P.Box(10, 8, .1, color="#7a5c43").move_to((0, -2.3, -.05)), P.Box(10, 8, .1, color="#d8d5cf").move_to((0, -2.3, 3.55)))
    s.add(P.Box(.1, 8, 3.7, color=wall).move_to((-5, -2.3, 1.75)), P.Box(.1, 8, 3.7, color=wall).move_to((5, -2.3, 1.75)))
    s.add(P.Box(40, 40, .1, color="#8f9a78").move_to((0, 22, -.2)))
    fold = lambda u, v: (-2.1+2.0*u + .02*X.sin(40*u+3*v), 1.36+.09*X.sin(62*u)*(1-.35*v), .12+3.1*v)
    fold2 = lambda u, v: (.55+1.6*u, 1.36+.09*X.sin(50*u+1)*(1-.35*v), .12+3.1*v)
    for f in (fold, fold2): s.add(P.ParametricSurface(f, resolution=(220, 12), color="#e8dfcf", roughness=.95, translucent=.45*ON))
    s.add(P.Cylinder(.12, .9, color="#b5533c").move_to((1.9, .2, .45)), P.Sphere((-1.6, -.2, .35), .35, color="#5f7f9a"))
    s.add(sun((-.35, -1, -.9), 9*float(os.environ.get("SUN", 1))), sky(2.2))
    s.camera.set(look_at=(0, 1, 1.6), distance=5.6*DIST, azimuth=-90*P.DEGREES, elevation=2*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*10*P.DEGREES), run_time=2)
    return s

def card():
    """A printed card held against a lamp: the print's shadow in the light that comes through, and what stands behind it."""
    s = P.Scene(fps=24, background="#14161a")
    n = 512; y, x = np.mgrid[0:n, 0:n]/n
    img = np.full((n, n, 4), 255, np.uint8); img[..., :3] = (238, 228, 205)
    ring = np.abs(np.hypot(x-.5, y-.45)-.27) < .035; bars = (y > .82) & (y < .87) & (x > .2) & (x < .8); star = np.hypot(x-.5, y-.45) < .12
    img[ring | bars, :3] = (30, 40, 90); img[star, :3] = (190, 40, 30)
    pic = P.ImagePaint(img)
    s.add(P.ParametricSurface(lambda u, v: (-1.2+2.4*u, 0, .3+2.4*v), resolution=(30, 30), color=pic, roughness=.8, translucent=.5*ON))
    s.add(P.Cylinder(.08, 2.2, color="#404040").move_to((.75, .35, 1.1)), P.Sphere((-.7, .7, .9), .3, color="#888888"))
    s.add(P.Box(9, 9, .1, color="#55504a").shift(.05*P.IN))
    s.add(lamp("ball", (.3, 2.2, 2.1), radius=.15, power=900, color="#ffe2b8"), lamp("rectangle", (-3, -3, 3), (0, 0, 1.2), .35, size=(1.5, 1.5), color="#9fc0ff"))
    s.camera.set(look_at=(0, 0, 1.45), distance=6.2*DIST, azimuth=-90*P.DEGREES, elevation=6*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*20*P.DEGREES), run_time=2)
    return s

def petals():
    """Two flowers against the light, near."""
    s = P.Scene(fps=24, background="#2a3324")
    n = 24; u, v = np.meshgrid(np.linspace(0, 1, n+1), np.linspace(-1, 1, n+1), indexing="ij")
    def flower(at, count, rgb, up, tilt, scale):
        w = .42*np.sin(np.pi*np.clip(u, 0, 1)**.6)**.8 + .02
        i = np.arange(n*n).reshape(n, n); a = (i//n)*(n+1)+i%n
        f = np.stack([a, a+n+1, a+n+2, a, a+n+2, a+1], -1).reshape(-1, 3)
        t = np.empty((64, 64, 4), np.uint8); yy, xx = np.mgrid[0:64, 0:64]/63
        vein = .86+.14*np.cos(xx*0+yy*np.pi*22*(.4+.6*xx)); base = np.array(rgb)*(.55+.45*xx[..., None]**.6)*vein[..., None]
        t[..., :3] = np.clip(base, 0, 255); t[..., 3] = 255
        out = []
        for k in range(count):
            c = 2*np.pi*k/count; lift = up + .1*np.sin(3*c)
            r = u*np.cos(lift*(1-.8*u)); z = u*np.sin(lift*(1-.6*u)) + .12*v*v*w*2 + .02*np.sin(9*v+4*u)*u
            x, y = r, v*w
            p = np.stack([x*np.cos(c)-y*np.sin(c), x*np.sin(c)+y*np.cos(c), z+.004*k], -1).reshape(-1, 3)*scale
            ct, st = np.cos(tilt), np.sin(tilt); p = np.stack([p[:, 0], p[:, 1]*ct-p[:, 2]*st, p[:, 1]*st+p[:, 2]*ct], -1)
            out.append(P.Mesh(p+at, f, normals="smooth", uvs=np.stack([u, v*.5+.5], -1).reshape(-1, 2), color=P.ImagePaint(t), roughness=.55, double_sided=True, translucent=.55*ON))
        return out
    for at, c, rgb, up, tilt, sc in ((np.array([-.75, 0, 1.2]), 8, (232, 90, 140), .7, 1.0, 1.0), (np.array([.95, .5, 1.7]), 6, (245, 190, 60), .9, 1.25, .8)):
        s.add(*flower(at, c, rgb, up, tilt, sc), P.Sphere(at+np.array([0, -.05, .05]), .13, color="#5a4a18"), P.Line3D(at, at*np.array([.8, 1, 0]), thickness=.03, color="#4f7a2c"))
    s.add(sun((.3, -1, -.75), 6, "#fff0d8"), sky(1.2), P.Box(30, 30, .1, color="#4a5a35").shift(.05*P.IN))
    s.camera.set(look_at=(0, 0, 1.45), distance=4.2*DIST, azimuth=-90*P.DEGREES, elevation=4*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*20*P.DEGREES), run_time=2)
    return s

def front():
    """The card and its lamp seen from the lamp's side: an ordinary surface's shadow of the same rod, to hold the other against."""
    s = P.Scene(fps=24, background="#14161a")
    s.add(P.ParametricSurface(lambda u, v: (-1.2+2.4*u, 0, .3+2.4*v), resolution=(30, 30), color="#eee4cd", roughness=.8, translucent=.5*ON))
    s.add(P.Cylinder(.08, 2.2, color="#404040").move_to((-.2, -.35, 1.1)), P.Box(9, 9, .1, color="#55504a").shift(.05*P.IN))
    s.add(lamp("ball", (-2.2, -2.2, 2.1), radius=.15, power=900, color="#ffe2b8"))
    s.camera.set(look_at=(0, 0, 1.45), distance=6.2*DIST, azimuth=-90*P.DEGREES, elevation=6*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*20*P.DEGREES), run_time=2)
    return s

def mirror():
    """Leaves over a polished floor: the picture sees their lit side, the floor the other, and the other way about."""
    s = P.Scene(fps=24, background="#c9dcf2")
    p, f, uv = leaf_mesh()
    for k, (x, turn) in enumerate(((-1.6, 0), (0, 60), (1.5, 180))):
        a = turn*np.pi/180; q = (p-np.array([.5, 0, 0]))*2.0; q = np.stack([q[:, 0], q[:, 1]*np.cos(a)-q[:, 2]*np.sin(a), q[:, 1]*np.sin(a)+q[:, 2]*np.cos(a)], -1)
        s.add(P.Mesh(q+np.array([x, 0, 1.1]), f, normals="smooth", color="#5d8a33", roughness=.6, double_sided=True, translucent=.5*ON, translucent_color=None if not ON else "#b6cf48"))
    s.add(P.Box(20, 20, .1, color="#d8d8d8", metalness=1.0, roughness=.02).shift(.05*P.IN), P.Box(.2, .2, 2, color="#b5533c").move_to((0, .8, 1)))
    s.add(sun((-.3, .5, -1.0), 7, "#fff0d8"), sky(1.6))
    s.camera.set(look_at=(0, 0, .1), distance=7.5*DIST, azimuth=-90*P.DEGREES, elevation=14*P.DEGREES)
    s.play(s.camera.animate.orbit(SPIN*20*P.DEGREES), run_time=2)
    return s

def fade():
    """Sheets that fade, beside one that doesn't: nothing may jump where the last of it goes."""
    s = P.Scene(fps=24, background="#dfe9f5")
    out = []
    for k, x in enumerate((-2.2, 0, 2.2)):
        q = P.ParametricSurface(lambda u, v, x=x: (x-.95+1.9*u, .12*X.sin(12*u), .3+2.2*v), resolution=(60, 6), color="#e8dfcf", roughness=.95, translucent=.5*ON)
        s.add(q); out.append(q)
    s.add(P.Box(.5, .3, 1.2, color="#5f7f9a").move_to((-1.2, .9, .6)), P.Box(.5, .3, 1.2, color="#5f7f9a").move_to((1.1, .9, .6)), P.Box(20, 20, .1, color="#8f9a78").shift(.05*P.IN))
    s.add(sun((-.25, -1, -.8), 7), sky(1.8))
    s.camera.set(look_at=(0, 0, 1.4), distance=6.5*DIST, azimuth=-90*P.DEGREES, elevation=8*P.DEGREES)
    s.wait(4/24); s.play(out[1].animate.set_opacity(.0), out[2].animate.set_opacity(.5), run_time=1)
    return s

def linen():
    """Washing before a low sun: a cloth whose hems lie double 2.2 mm apart, a red one, one who stands 30 cm behind it, one before it, a yard."""
    s = P.Scene(fps=24, background="#000000", sky="#8fb0d8"); s.sky.strength = .16
    def cloth(x0, x1, foot, off=0, hem=(0, 1, 0, 1), **look):
        u0, u1, v0, v1 = hem
        def at(u, v):
            u, v = u0+(u1-u0)*u, v0+(v1-v0)*v; x = x0+(x1-x0)*u
            return x, off + .030*(.25+.75*v)*X.sin(17*x+1.4*X.sin(2.6*v)) + .012*(1-v)*X.sin(41*x), 1.98-(1.98-foot)*v-.008*X.cos(17*x)
        return P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 1), lines=False, double_sided=True, roughness=.95, translucent=.5*ON, **look)
    s.add(cloth(-1.02, .98, .3, color="#e6d9c0", resolution=(180, 110)))
    for h in ((0, 1, 0, .035), (0, 1, .965, 1), (0, .016, 0, 1), (.984, 1, 0, 1)):
        s.add(cloth(-1.02, .98, .3, off=.0022, hem=h, color="#e6d9c0", resolution=(180, 6) if h[1]-h[0] > .5 else (4, 110)))
    s.add(cloth(1.12, 1.86, .92, color="#b5432f", resolution=(80, 60)), cloth(-1.98, -1.16, .72, color="#3d6a8f", resolution=(80, 60)))
    s.add(P.Box(40, 40, .2, color="#8c7a63", roughness=.95).move_to((0, 6, -.1)), P.Box(16, .4, 2.3, color="#cdb996", roughness=.95).move_to((0, 7.2, 1.15)))
    s.add(P.Cylinder(.17, .62, color="#7d8f5a").move_to((.05, .40, 1.05)), P.Sphere((.05, .40, 1.5), .115, color="#b98a68"), P.Cone(.30, .95, color="#5f6f8a").move_to((.05, .40, .5)))
    s.add(P.Cylinder(.12, .45, color="#c99a3a").move_to((.42, -.45, .85)), P.Sphere((.42, -.45, 1.2), .11, color="#4a3626"))
    s.add(P.Lamp(direction=(.30, 1, .34), color="#ffd6a0", illuminance=17, angular_size=.6*P.DEGREES))
    s.camera.set(at=(-.6, -3.3, 1.12), look_at=(.03, 0, 1.13), fov=27*P.DEGREES)
    s.camera.finish = None
    s.wait(1)
    return s

if __name__ == "__main__":
    *names, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    for n in names or ():
        globals()[n]().write_wire(f"{out}/{n}.pldn"); print(n)
