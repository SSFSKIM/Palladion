"""Shot 3: inside the clock. A detent escapement, 1 unit = 1 mm. Escape wheel at the origin (15 teeth, turning
counter-clockwise), balance axis at (D, 0). All motion follows the balance's angle b (degrees, 0 with the discharging jewel
on the detent's line), and that follows the time of the clock, which the shot slows down.

One swing in the falling sense: the jewel meets the passing spring (0), lifts the detent; the stone lets the tooth go (-16);
a tooth meets the impulse pallet (-22) and drives the balance to -67; the next tooth but one falls on the stone (-73).
In the rising sense the jewel only bends the gold passing spring, and the wheel stays locked."""
import math, random, numpy as np
from kit import *
import kit
N, FPS = 168, 24
RENDER = dict(samples=256, bounces=10)
VARIANTS = {
    "target": {}, "planned": {"light": "planned", "mirrors": 2, "end": .25, "off": ["sss", "refraction", "aniso", "hdri"]}, "today": {"light": "today", "off": ["mblur", "dof", "soft", "shadow", "mirror", "bounce", "refraction", "aniso", "hdri", "dust", "texture", "coat"]},
    "no-mirror": {"off": ["mirror"]}, "no-bounce": {"off": ["bounce"]}, "no-dof": {"off": ["dof"]}, "no-bevel": {"off": ["bevel"]}, "no-texture": {"off": ["texture", "dust"]}, "no-dust": {"off": ["dust"]}, "plain": {"off": ["texture", "dust", "aniso", "hdri"]},
    "no-aniso": {"off": ["aniso"]}, "no-refraction": {"off": ["refraction"]}, "no-timing": {"off": ["timing"]}, "no-mblur": {"off": ["mblur"]}, "no-soft": {"off": ["soft"]}, "no-dof-no-mblur": {"off": ["dof", "mblur"]}, "no-camera": {"off": ["camera"]}, "no-detail": {"off": ["detail"]}, "mirror-1": {"mirrors": 1}, "mirror-2": {"mirrors": 2}, "mirror-3": {"mirrors": 3}, "mirror-1f": {"mirrors": 1, "end": 1}, "mirror-2f": {"mirrors": 2, "end": 1}, "mirror-3f": {"mirrors": 3, "end": 1}, "mirror-1w": {"mirrors": 1, "end": .25}, "mirror-2w": {"mirrors": 2, "end": .25},
}
R = 7.; D = 9.8; RI = 3.15; RJ = 1.2; AMP = 222.; TB = .5     # tip radius, centre distance, impulse roller, jewel's path, swing, period in s
L = A([R * math.cos(math.radians(36)), R * math.sin(math.radians(36))]); B = A([D, 0.]); U = (L - B) / np.linalg.norm(L - B); PERP = A([-U[1], U[0]])  # U: from the balance to the detent's foot
FOOT = L + U * 11.2; ARM = np.linalg.norm(FOOT - B) - RJ * .9
ZB = 3.6; BP = -9.                                                       # the lower plate's face

# -- the clock's time and what follows from it
def rate(t, timing=True):
    "seconds of the clock for a second of the picture"
    if t < 2.35: return 0.
    if not timing: return .1
    k = [(2.35, .0), (2.65, .25), (3.25, .25), (3.75, .042), (4.55, .042), (4.95, .22), (5.5, .36), (6.05, .8), (6.4, 1.), (8., 1.)]
    i = max(j for j in range(len(k)) if k[j][0] <= t); (a, p), (b, q) = k[i], k[min(i + 1, len(k) - 1)]; u = smooth(a, b, t) if b > a else 0.; return p + (q - p) * u if min(p, q) == 0 else p * (q / p) ** u
_T = {}
def clock(t, timing=True):
    if timing not in _T: x = np.arange(0, 9.001, 1 / 480); r = [rate(v, timing) for v in x]; _T[timing] = (x, np.concatenate([[0], np.cumsum((A(r[1:]) + A(r[:-1])) / 2) / 480]))
    x, y = _T[timing]; return float(np.interp(t, x, y))
def balance(c): return AMP * math.sin(2 * math.pi * c / TB) * smooth(0, .02, c)
SPEED = AMP * 2 * math.pi / TB                                 # degrees a second through the middle
def swing(c):
    "(whole periods done, degrees past the middle in the falling sense counted as if the balance never slowed, same for the rising sense)"
    n = math.floor(c / TB); u = c / TB - n; return n, (u - .5) * TB * SPEED, (u - (0 if u < .5 else 1)) * TB * SPEED
def tip_angle(phi): p = R * np.exp(1j * phi) - D; return np.angle(p) % (2 * math.pi)
_PH = np.radians(np.linspace(-9.9, 9.9, 200)); _PS = np.degrees(tip_angle(_PH))    # falling from 202 to 157
def wheel(c):
    "the escape wheel's angle in degrees, 24 a period"
    n, x, _ = swing(c); base = 24. * n
    if x < 16: return base
    if x < 22: return base + 2.1 * ((x - 16) / 6) ** 2
    if x < 67: return base + 12 + math.degrees(np.interp(202.4 - (x - 22), _PS[::-1], _PH[::-1]))
    q = x - 67
    if q < 3: return base + 21.9 + 2.1 * q / 3
    return base + 24 - .5 * math.exp(-(q - 3) / 9) * abs(math.sin((q - 3) / 7))
def detent(c):
    "lift of the detent at the jewel, mm"
    _, x, _ = swing(c)
    if x < 0: return 0.
    if x < 26: return RJ * math.sin(math.radians(x))
    return .52 * math.exp(-(x - 26) / 7) * math.cos((x - 26) / 6)
def passing(c):
    "how far the gold spring is bent away from the detent, mm"
    _, _, x = swing(c)
    if c <= 0 or x < 0: return 0.
    if x < 26: return RJ * math.sin(math.radians(x))
    return .52 * math.exp(-(x - 26) / 22) * math.cos((x - 26) / 6)

# -- outlines
def gear(n, r, addendum, dedendum, fill=.46, m=5):
    out = []; p = 2 * math.pi / n
    for i in range(n):
        a = i * p; h = p * fill / 2; out += [(r - dedendum, a - p / 2 + .02 * p), (r - dedendum, a - h * 1.02), (r, a - h)]
        out += [(r + addendum * math.sin(k / m * math.pi / 2), a - h * math.cos(k / m * math.pi / 2)) for k in range(1, m)] + [(r + addendum, a)]
        out += [(r + addendum * math.cos(k / m * math.pi / 2), a + h * math.sin(k / m * math.pi / 2)) for k in range(1, m)] + [(r, a + h), (r - dedendum, a + h * 1.02)]
    return [(q * math.cos(a), q * math.sin(a)) for q, a in out]
def crossing(n, r0, r1, w0, w1, k=14, start=0., round_=.8):
    "openings between n spokes that taper from w0 to w1"
    loops = []
    for i in range(n):
        a0, a1 = start + 2 * math.pi * i / n, start + 2 * math.pi * (i + 1) / n; e = []
        for r, w in ((r1, w1), (r0, w0)): e.append((a0 + math.asin(w / 2 / r), a1 - math.asin(w / 2 / r)))
        o = [(r1 * math.cos(a), r1 * math.sin(a)) for a in np.linspace(*e[0], k)] + [(r0 * math.cos(a), r0 * math.sin(a)) for a in np.linspace(*e[1][::-1], k // 2)]
        c = o + o[:2]; q = round_corners(o, round_); loops.append(q)
    return loops
def round_corners(o, r):
    P = [A(p, float) for p in o]; out = []; n = len(P)
    for i in range(n):
        a, b, c = P[i - 1], P[i], P[(i + 1) % n]; u, w = a - b, c - b; lu, lw = np.linalg.norm(u), np.linalg.norm(w); co = (u @ w) / (lu * lw + 1e-12)
        if co > -.8:                                           # a real corner: walk back r along both sides
            def walk(step):
                d, j, p = r, i, P[i]
                while True:
                    q = P[(j + step) % n]; s = np.linalg.norm(q - p)
                    if s >= d: return p + (q - p) * d / s, (j + step) % n
                    d -= s; p = q; j += step
            p, _ = walk(-1); q, _ = walk(1); out.append(("arc", p, b, q))
        else: out.append(("pt", b))
    res = []; arcs = [x for x in out if x[0] == "arc"]
    for x in out:
        if x[0] == "arc": res += [tuple((1 - t) ** 2 * x[1] + 2 * t * (1 - t) * x[2] + t * t * x[3]) for t in np.linspace(0, 1, 8)]
        elif all(np.linalg.norm(x[1] - a[2]) > r for a in arcs): res.append(tuple(x[1]))
    return res
def escape_outline():
    out = []; p = 2 * math.pi / 15                             # counter-clockwise; the driving face is undercut, the back rises slowly to the next tip
    for i in range(15):
        a = i * p; out += [(R, a), (R * .985, a - .004), (R * .90, a - .030), (R * .82, a - .046), (R * .785, a - .034), (R * .765, a - .005), (R * .757, a + .035), (R * .760, a + .085)]
        out += [(R * q, a + x) for q, x in ((.785, .160), (.830, .235), (.885, .300), (.940, .352), (.985, .392), (1., p - .016))]
    return [(q * math.cos(a), q * math.sin(a)) for q, a in out]
def offset_bar(P, w):
    "outline of a bar along points P with half widths w"
    P = A(P, float); T = np.gradient(P, axis=0); T /= np.linalg.norm(T, axis=1)[:, None]; N_ = np.stack([-T[:, 1], T[:, 0]], 1); w = A(w)[:, None]; return [tuple(p) for p in np.concatenate([P + N_ * w, (P - N_ * w)[::-1]])]


def materials(v):
    tex, an = v.on("texture"), v.on("aniso"); M = {}
    def metal(name, color, rough, grain=0., kind=None, scale=1., spots=0.):
        m = Mat(name, color=color, metallic=1, rough=rough); 
        if not tex: return m
        o = m.coord("Object", (scale,) * 3); n = m.noise(.55, 5, .6, o); fine = m.noise(9, 3, .6, o); r = m.math("ADD", m.range(n, .3, .7, rough * .85, rough * 1.25), m.range(fine, .35, .75, -.02, .035)); m.set(rough=m.math("MAXIMUM", r, .03))
        c2 = tuple(x * y for x, y in zip(color, (.80, .66, .52))); m.set(color=m.mix(m.range(m.noise(.12, 4, .6, o, .6), .5, .85, 0, .22), color, c2))
        if kind == "radial":                                   # turned: circles about the part's own axis
            sp = m.node("SeparateXYZ"); m.link(o, sp.inputs[0]); rr = m.math("SQRT", m.math("ADD", m.math("MULTIPLY", sp.outputs[0], sp.outputs[0]), m.math("MULTIPLY", sp.outputs[1], sp.outputs[1])))
            cb = m.node("CombineXYZ"); m.link(m.math("MULTIPLY", rr, 14.), cb.inputs[0]); m.bump(m.noise(3., 4, .7, cb.outputs[0]), grain, .02)
        elif kind == "straight": m.bump(m.noise(3., 4, .7, m.coord("Object", (1.5 * scale, 60 * scale, 60 * scale))), grain, .02)
        elif kind == "frost": m.bump(m.voronoi(16 * scale, o, "SMOOTH_F1"), grain, .03)
        if an and kind in ("radial", "straight"):
            m.set(aniso=.75); t = m.node("Tangent", direction_type="RADIAL", axis="Z") if kind == "radial" else None
            if t is not None: m.link(t.outputs[0], m.b.inputs["Tangent"])
        return m
    M["gilt"] = metal("gilt", (.93, .66, .30), .34, .5, "frost"); M["brass"] = metal("brass", (.90, .67, .33), .20, .35, "radial"); M["brass_line"] = metal("brass_line", (.90, .67, .33), .2, .35, "straight"); M["polish"] = metal("polish", (.95, .72, .38), .07)
    M["steel"] = metal("steel", (.60, .60, .62), .10, .15, "straight"); M["mirror"] = metal("mirror", (.66, .66, .68), .045); M["blue"] = metal("blue", (.022, .050, .22), .09); M["gold"] = metal("gold", (1., .74, .34), .12)
    if v.on("refraction"):
        m = Mat("ruby", color=(1, 1, 1), trans=1, ior=1.77, rough=.02); m.absorb((.95, .02, .07), 2.2); M["ruby"] = m
    else: M["ruby"] = Mat("ruby", color=(.55, .01, .05), rough=.05, ior=1.77, alpha=.85)
    m = Mat("walnut", color=(.10, .045, .02), rough=.35, coat=.6 if v.on("coat") else 0, coat_rough=.08)
    if tex: g = m.noise(1., 8, .65, m.coord("Object", (.012, .16, .16)), 1.5); m.set(color=m.ramp(g, [(.3, (.035, .014, .007)), (.55, (.14, .062, .028)), (.75, (.22, .10, .045))])); m.bump(g, .15, .4)
    M["walnut"] = m; M["dust"] = Mat("dust", color=(.72, .70, .66), rough=.9, sss=.3, sss_radius=(.05, .05, .05))
    M["perlage"] = m = metal("perlage", (.92, .67, .33), .17)
    if tex:
        d = kit.os.path.join(ASSETS, "s3"); m.bump(m.image(kit.os.path.join(d, "perlage.png"), m.coord("Object", (1 / 12.,) * 3), True).outputs[0], 1., .035)
        for nm, sc in (("gilt", 1 / 26.),):                    # cut lines hold old dark wax
            m = M[nm]; e = m.image(kit.os.path.join(d, "engrave.png"), m.coord("Object", (sc,) * 3), True).outputs[0]; ge = m.node("NewGeometry"); sp = m.node("SeparateXYZ"); m.link(ge.outputs["True Normal"], sp.inputs[0]); up = m.math("GREATER_THAN", sp.outputs[2], .98)
            k = m.math("MULTIPLY", m.math("SUBTRACT", 1., e), up); hh = m.math("MULTIPLY", k, -1.); fr_ = m.node("Bump"); fr_.inputs["Strength"].default_value = .25; fr_.inputs["Distance"].default_value = .02; m.link(m.voronoi(16, m.coord("Object"), "SMOOTH_F1"), fr_.inputs["Height"]); m.bump(hh, 1., .11, fr_.outputs[0])
            old = m.b.inputs["Base Color"].links[0].from_socket; m.set(color=m.mix(m.math("MULTIPLY", k, .75), old, (.10, .045, .015)))
    return M


def screw(name, r, at, M, h=.55, parent=None, turn=0., mat="blue"):
    o = lathe(name, fillet([(0, 0), (r, 0), (r, h * .7), (r * .86, h), (0, h * 1.02)], r * .14, 3), 48, M[mat], parent, at, 25)
    cut = r * .13; b = bpy.data.meshes.new(name + "-slot"); bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1); bm.to_mesh(b); bm.free(); c = bpy.data.objects.new(name + "-slot", b); kit.link(c, o); c.scale = (r * 2.4, cut * 2, h * .9); c.location = (0, 0, h * 1.02); c.hide_render = True; c.display_type = "WIRE"
    m = o.modifiers.new("slot", "BOOLEAN"); m.object = c; m.solver = "EXACT"; o.rotation_euler = (0, 0, turn); return o

def jewel(name, r, at, M, parent=None, screws=3, turn=0.):
    "a ruby in a gold ring in the plate, with three blue screws"
    lathe(name + "-ring", fillet([(r * 1.02, 0), (r * 1.02, .22), (r * 1.18, .30), (r * 1.55, .30), (r * 1.72, .16), (r * 1.72, -.1)], .05, 3), 64, M["gold"], parent, at)
    lathe(name + "-stone", [(0, -.35), (r * .9, -.35), (r * 1.03, -.2), (r * 1.03, .05)] + [(r * 1.03 * math.cos(a), .05 + r * .42 * math.sin(a)) for a in np.linspace(.12, math.pi / 2, 14)], 64, M["ruby"], parent, at, 50)
    for i in range(screws): a = turn + 2 * math.pi * i / screws; screw(f"{name}-s{i}", r * .36, (at[0] + r * 2.02 * math.cos(a), at[1] + r * 2.02 * math.sin(a), at[2] - .02), M, .28, parent, a * 3.1)

def bridge(name, pts, widths, z0, z1, M, holes=(), ends=1.):
    "a finger bridge: a rounded bar with polished slopes"
    P = A(pts, float); s = np.linspace(0, 1, 60); k = np.linspace(0, 1, len(P)); C = np.stack([np.interp(s, k, P[:, i]) for i in range(2)], 1)
    for _ in range(60): C[1:-1] = (C[:-2] + C[1:-1] * 2 + C[2:]) / 4
    w = np.interp(s, np.linspace(0, 1, len(widths)), widths); o = offset_bar(C, w); a = o[:60]; b = o[60:]
    def cap(p, q, c, w): u = A(q) - A(p); m = (A(p) + A(q)) / 2; n = A([u[1], -u[0]]); n = n / np.linalg.norm(n); n = n if n @ (m - c) > 0 else -n; u = u / 2; return [tuple(m - u * math.cos(t) + n * np.linalg.norm(u) * math.sin(t)) for t in np.linspace(0, math.pi, 18)[1:-1]]
    out = a + cap(a[-1], b[0], C[-2], w[-1]) + b + cap(b[-1], a[0], C[1], w[0])
    return plate(name, [out] + [circle(r, 48, (x, y)) for x, y, r in holes], z0, z1, .28, M["gilt"], res=1, smooth_angle=20)


def build(v, frames):
    global _V; _V = v; s = bpy.context.scene; M = materials(v); random.seed(3); bev = .05 if v.on("bevel") else .0005; det = v.on("detail"); tm = v.on("timing"); ck = lambda f: clock(f / FPS, tm)
    fr = [min(frames) - 1, max(frames) + 1]; spin = lambda o, fn: animate(o, lambda f: {"rot": (0, 0, math.radians(fn(f)))}, fr, .125 if max(fr) > 55 else 1)
    # escape wheel, its arbor and pinion
    E = empty("escape"); plate("escape-wheel", [escape_outline(), circle(.55, 40)] + crossing(4, 1.55, R * .66, .62, .5, start=.3, round_=.45), 1.2, 1.85, bev, M["brass"], E, res=3)
    lathe("escape-hub", fillet([(0, .9), (1.25, .9), (1.25, 2.1), (.75, 2.45), (0, 2.45)], .1), 64, M["polish"], E); lathe("escape-arbor", [(0, BP), (.12, BP), (.12, BP + 1), (.42, BP + 1.3), (.42, 3.0), (.16, 3.2), (.13, 4.6), (0, 4.6)], 40, M["mirror"], E)
    plate("escape-pinion", [gear(10, 1.35, .32, .45, .42)], -3.3, -.6, bev, M["mirror"], E); spin(E, lambda f: wheel(ck(f)))
    # the train behind: each wheel drives the pinion before it
    train = [((-10.3, -5.3), 10.1, 80, -2.3, 5, 1., -10 / 80), ((-19.6, 7.5), 10.6, 72, -5.0, 5, .9, 10 / 80 * 10 / 72 * 1), ((3.5, -17.5), 7.6, 60, -4.4, 5, .8, .11)]
    for i, ((x, y), r, n, z, sp, sw, k) in enumerate(train):
        W_ = empty(f"train{i}", (x, y, 0)); plate(f"train{i}-wheel", [gear(n, r, .42, .5), circle(.5, 32)] + crossing(sp, 2.0, r - 2.0, .95, .72, start=i, round_=.8), z, z + .75, bev, M["brass"], W_, res=2)
        lathe(f"train{i}-hub", fillet([(0, z - .4), (1.7, z - .4), (1.7, z + 1.2), (1.0, z + 1.6), (0, z + 1.6)], .12), 64, M["polish"], W_); lathe(f"train{i}-arbor", [(0, BP), (.16, BP), (.16, BP + .8), (.55, BP + 1.1), (.55, 2.6), (.2, 2.8), (.16, 4.4), (0, 4.4)], 40, M["mirror"], W_)
        plate(f"train{i}-pinion", [gear(12, 1.7, .4, .55, .42)], z - 3.6 if i != 1 else z + 1.9, z - .9 if i != 1 else z + 4.4, bev, M["mirror"], W_); spin(W_, lambda f, k=k, i=i: k * wheel(ck(f)) + 7 * i)
    # balance: staff, rollers, arms, two-metal rim cut twice, weights and screws
    Q = empty("balance", (D, 0, 0)); j0 = math.degrees(math.atan2(U[1], U[0])); p0 = 224.4                          # angles at b = 0 of the jewel and of the impulse pallet
    lathe("staff", fillet([(0, BP), (.14, BP), (.14, BP + .9), (.7, BP + 1.4), (.7, 1.0), (.95, 1.0), (.95, 2.3), (.75, 2.45), (.75, 5.9 + ZB), (1.5, 5.9 + ZB), (1.5, 6.5 + ZB), (.8, 6.6 + ZB), (.8, 9.0 + ZB), (.45, 9.4 + ZB), (.45, 20.0 + ZB), (.14, 20.3 + ZB), (.14, 21.4 + ZB), (0, 21.4 + ZB)], .06), 64, M["mirror"], Q)
    a0 = math.radians(p0); notch = [(RI, a0 + .02), (RI * .78, a0 + .02), (RI * .72, a0 + .2), (RI * .78, a0 + .5), (RI, a0 + .62)]
    ring = [(RI * math.cos(a), RI * math.sin(a)) for a in np.linspace(a0 + .62, a0 + .02 + 2 * math.pi, 90)] + [(r * math.cos(a), r * math.sin(a)) for r, a in notch[1:-1]]
    plate("impulse-roller", [ring, circle(.6, 32)], 1.1, 1.95, bev, M["mirror"], Q)
    pw = .30; e, g = A([math.cos(a0), math.sin(a0)]), A([math.sin(a0), -math.cos(a0)]); plate("impulse-pallet", [[tuple(e * x + g * y) for x, y in ((RI * .72, 0), (RI + .04, 0), (RI + .0, pw), (RI * .72, pw))]], 1.0, 2.05, .02, M["ruby"], Q)
    lathe("small-roller", fillet([(0, 2.45), (.98, 2.45), (.98, 3.15), (0, 3.15)], .05), 64, M["mirror"], Q); a1 = math.radians(j0); e, g = A([math.cos(a1), math.sin(a1)]), A([-math.sin(a1), math.cos(a1)])
    plate("discharge-jewel", [[tuple(e * x + g * y) for x, y in ((.7, 0), (RJ, 0), (RJ - .02, .2), (.7, .26))]], 2.4, 3.2, .015, M["ruby"], Q)
    Q0 = Q; Q = empty("balance-high", (0, 0, ZB), Q0)
    arm = offset_bar([(x, 0) for x in np.linspace(-12.9, 12.9, 41)], [.75 + .5 * math.exp(-(x / 2.2) ** 2) + .25 * smooth(8, 12.9, abs(x)) for x in np.linspace(-12.9, 12.9, 41)]); plate("balance-arm", [arm, circle(.8, 40)], 6.5, 7.3, .1 if v.on("bevel") else .001, M["steel"], Q)
    for i in range(2):
        for nm, r0, r1, mt in (("in", 12.35, 13.0, "steel"), ("out", 13.0, 14.1, "brass")):
            c = lathe(f"rim-{nm}{i}", fillet([(r0, 6.1), (r1, 6.1), (r1, 7.95), (r0, 7.95), (r0, 6.1)], .06, 2), 90, M[mt], Q, turn=math.radians(171)); c.rotation_euler = (0, 0, math.pi * i - .05)
            bm = bmesh.new(); bm.from_mesh(c.data); bmesh.ops.holes_fill(bm, edges=[e_ for e_ in bm.edges if e_.is_boundary]); bm.to_mesh(c.data); bm.free()
        t = empty(f"arm-end{i}", (0, 0, 0), Q); t.rotation_euler = (0, 0, math.pi * i); w = lathe(f"mass{i}", fillet([(0, 0), (1.35, 0), (1.35, 1.3), (1.0, 1.7), (.55, 1.7), (.55, 2.3), (0, 2.3)], .08), 64, M["brass"], t, (14.0, 0, 7.0)); w.rotation_euler = (0, math.pi / 2, 0)
        t2 = empty(f"weight-at{i}", (0, 0, 0), Q); t2.rotation_euler = (0, 0, math.pi * i + 1.9); q = plate(f"weight{i}", [[(r_ * math.cos(a), r_ * math.sin(a)) for r_, a in [(11.9, x) for x in np.linspace(-.10, .10, 8)] + [(15.0, x) for x in np.linspace(.13, -.13, 10)]]], 5.75, 8.3, .35 if v.on("bevel") else .001, M["brass_line"], t2); sc = screw(f"weight-screw{i}", .62, (15.0, 0, 7.0), M, .5, t2); sc.rotation_euler = (0, math.pi / 2, 0)
        for k_, an in enumerate((.55, 1.0, 1.35, 2.5)):
            t3 = empty(f"tim{i}{k_}", (0, 0, 0), Q); t3.rotation_euler = (0, 0, math.pi * i + an); q = lathe(f"tim-s{i}{k_}", fillet([(0, 0), (.32, 0), (.32, .35), (.62, .35), (.62, 1.1), (0, 1.1)], .05), 40, M["gold" if k_ % 2 else "blue"], t3, (14.0, 0, 7.0)); q.rotation_euler = (0, math.pi / 2, 0)
    Q = Q0; spin(Q, lambda f: balance(ck(f)))
    hairspring(M, Q, ck, fr)
    # detent: turns about its foot; the horn stops short of the jewel, the gold spring reaches it
    F = empty("detent", (*FOOT, 0)); d = -U; n_ = A([-d[1], d[0]]); ln = ARM; q = lambda x, y=0.: tuple(d * x + n_ * y)
    xs = np.linspace(0, ln - .35, 50); wd = [.5 * math.exp(-(x / 1.6) ** 2) + .34 + .30 * math.exp(-((x - 11.2) / 1.0) ** 2) - .16 * smooth(6, ln, x) for x in xs]; bar = offset_bar([q(x) for x in xs], wd)
    plate("detent-arm", [bar], 2.5, 2.95, .07 if v.on("bevel") else .001, M["steel"], F); lathe("detent-hub", fillet([(0, 2.1), (1.35, 2.1), (1.35, 3.2), (.8, 3.5), (0, 3.5)], .1), 64, M["mirror"], F); lathe("detent-post", [(0, BP), (.6, BP), (.6, 1.9), (.25, 2.0), (.25, 4.0), (.75, 4.0), (.75, 4.35), (0, 4.5)], 48, M["polish"], None, (*FOOT, 0))
    t_ = math.radians(126.); fa, fb = A([math.cos(t_), math.sin(t_)]), A([math.cos(math.radians(36)), math.sin(math.radians(36))]); c0 = d * 11.2 + fb * .12 + fa * .01                 # the stone: half a pin, its flat to the tooth
    plate("locking-stone", [[tuple(c0 - fb * .42), *[tuple(c0 + fa * .42 * math.sin(a) - fb * .42 * math.cos(a)) for a in np.linspace(.1, math.pi - .1, 20)], tuple(c0 + fb * .42)]], 1.0, 3.1, .03, M["ruby"], F)
    lathe("stone-sleeve", fillet([(.46, 2.05), (.72, 2.05), (.72, 3.0), (.46, 3.0)], .05), 48, M["mirror"], F, (*(c0 + fa * .1), 0))
    G = empty("passing", (*q(7.2, -.42), 0), F); x = np.linspace(0, ln + .02 + .0 - 7.2 + .10, 30); C = np.stack([[*(d * a + n_ * (.0 + .27 * smooth(0, 5, a))), 2.78] for a in x]); ribbon("passing-spring", C, np.tile([0, 0, 1.], (30, 1)), .42, .05, M["gold"], G)
    screw("passing-screw", .34, (*q(7.9, .0), 2.95), M, .3, F, .7)
    sp = [(math.cos(a) * (1.5 + a * .11), math.sin(a) * (1.5 + a * .11), 3.0) for a in np.linspace(0, 6.5 * math.pi, 220)]; ribbon("detent-spiral", sp, np.tile([0, 0, 1.], (220, 1)), .4, .05, M["blue"], None).location = (*FOOT, 0)
    animate(F, lambda f: {"rot": (0, 0, detent(ck(f)) / ARM)}, fr, .125 if max(fr) > 55 else 1); animate(G, lambda f: {"rot": (0, 0, -passing(ck(f)) / 7.0)}, fr, .125 if max(fr) > 55 else 1)
    # plates, pillars, bridges, jewels, screws
    lathe("plate-low", fillet([(0, BP - 3), (46, BP - 3), (46, BP - .5), (45.5, BP), (0, BP)], .3), 256, M["perlage"]); lathe("box", [(47, BP - 8), (47, 11), (47.6, 12), (60, 12)], 128, M["walnut"], smooth_angle=30); lathe("box-floor", [(0, BP - 8), (47, BP - 8)], 64, M["walnut"])
    for i, (x, y) in enumerate(((-27, -14), (17, -27), (31, 14), (-22, 24), (-36, 3))):
        lathe(f"pillar{i}", fillet([(0, BP), (3.4, BP), (3.4, BP + 1.2), (2.2, BP + 2.0), (1.75, BP + 3.2), (1.75, 5), (2.3, 6.3), (3.2, 7.0), (3.2, 8.2), (0, 8.2)], .3), 72, M["polish"], None, (x, y, 0)); screw(f"pillar-screw{i}", 1.9, (x, y, 9.7), M, .9, None, i * 1.3)
    lathe("ring-plate", fillet([(26.5, 8.2), (44, 8.2), (44, 9.7), (26.5, 9.7), (26.5, 8.2)], .35, 1), 200, M["gilt"], None, turn=math.radians(236)).rotation_euler = (0, 0, math.radians(117))
    bridge("escape-bridge", [(-3.2, -27.5), (-2.6, -15), (0, 0)], [2.6, 1.9, 1.25], 4.2, 5.4, M, [(0, 0, .85)]); jewel("j-escape", .72, (0, 0, 5.35), M, None, 0); bridge("t0-bridge", [(-28, -13), (-19, -11.5), (-10.3, -5.3)], [2.6, 2.0, 1.4], 4.0, 5.2, M, [(-10.3, -5.3, .85)]); jewel("j-t0", .8, (-10.3, -5.3, 5.15), M, None, 0)
    bridge("t1-bridge", [(-35, 5), (-28, 9), (-19.6, 7.5)], [2.6, 2.0, 1.5], 4.0, 5.2, M, [(-19.6, 7.5, .85)]); jewel("j-t1", .85, (-19.6, 7.5, 5.15), M, None, 0); bridge("t2-bridge", [(15, -28), (10, -24), (3.5, -17.5)], [2.6, 2.0, 1.5], 4.0, 5.2, M, [(3.5, -17.5, .85)]); jewel("j-t2", .85, (3.5, -17.5, 5.15), M, None, 0)
    bridge("balance-cock", [(34, 13), (24, 7), (D, 0)], [4.2, 3.2, 2.6], 20.6 + ZB, 22.2 + ZB, M, [(D, 0, 1.25)]); jewel("j-balance", 1.2, (D, 0, 22.1 + ZB), M, None, 3, .5); lathe("cock-post", fillet([(0, BP), (3.6, BP), (3.6, BP + 1.5), (2.6, BP + 2.5), (2.6, 18 + ZB), (3.6, 19 + ZB), (3.6, 20.6 + ZB), (0, 20.6 + ZB)], .3), 72, M["polish"], None, (33, 12.5, 0)); screw("cock-screw", 2.2, (33, 12.5, 22.2 + ZB), M, 1.0, None, .9)
    for i, (x, y) in enumerate(((D, 0), (0, 0), (-10.3, -5.3), (-19.6, 7.5), (3.5, -17.5), tuple(FOOT))): jewel(f"low{i}", 1.1, (x, y, BP + .02), M, None, 3, i)
    for i in range(16): a = 2 * math.pi * (i + .3) / 16; screw(f"rim-screw{i}", 1.0, (41 * math.cos(a), 41 * math.sin(a), BP), M, .5, None, i * 2.1)
    lathe("barrel", fillet([(0, BP + .4), (9.5, BP + .4), (9.5, BP + 1.6), (8.8, BP + 1.6), (8.8, 3), (9.4, 3), (9.4, 4.2), (0, 4.2)], .15), 160, M["brass"], None, (-29, -30, 0)).location = (24, -8.5, -1.5)
    if det: chain(M)
    lights(v)
    if v.on("dust"): dust(v, M)
    cam(v, fr)

def hairspring(M, Q, ck, fr):
    "nine turns of blue steel about the staff; the lower end goes with the balance, the upper one is held: the turns share the twist"
    turns, n, r0, z0, z1 = 9, 9 * 64, 4.1, 9.2, 18.8; s_ = np.linspace(0, 1, n); g = bpy.data.objects
    def pts(b):
        a = s_ * turns * 2 * math.pi + (1 - s_) * math.radians(b); r = r0 * (turns * 2 * math.pi) / (turns * 2 * math.pi - math.radians(b)); e = np.minimum(s_, 1 - s_) * turns; k = np.clip(e / .75, 0, 1); k = k * k * (3 - 2 * k); r = .75 + (r - .75) * k
        z = z0 + (z1 - z0) * s_; return np.stack([r * np.cos(a), r * np.sin(a), z], 1)
    o = ribbon("hairspring", pts(0), np.tile([0, 0, 1.], (n, 1)), .55, .09, M["blue"]); o.location = (D, 0, ZB); base = A([x.co[:] for x in o.data.vertices])
    o.shape_key_add(name="Basis"); bs = (-240, -160, -80, 80, 160, 240)
    for b in bs:
        k = o.shape_key_add(name=f"b{b}"); q = ribbon("tmp", pts(b), np.tile([0, 0, 1.], (n, 1)), .55, .09); co = np.empty(len(q.data.vertices) * 3, np.float32); q.data.vertices.foreach_get("co", co); k.data.foreach_set("co", co); bpy.data.objects.remove(q)
    knots = [-240, -160, -80, 0, 80, 160, 240]; ks = o.data.shape_keys; fs = np.arange(fr[0], fr[1] + 1, .125 if fr[1] > 55 else 1); W_ = np.zeros((len(fs), 7))
    for i, f in enumerate(fs): b = clamp(balance(ck(f)), -239.9, 239.9); j = int((b + 240) // 80); t = (b - knots[j]) / 80; W_[i, j] = 1 - t; W_[i, j + 1] = t
    for j, b in enumerate(knots):
        if b: curve_of(ks, f'key_blocks["b{b}"].value', 0, fs, W_[:, j])
    for kb in ks.key_blocks: kb.slider_max = 1.

def chain(M):
    "the fusee chain, a hundred steel links between barrel and fusee, out of focus behind"
    P = np.linspace([15.2, -10.5, -4.0], [-3, -31, -4.6], 46); d = (P[1] - P[0]); ln = np.linalg.norm(d); a = math.atan2(d[1], d[0]); base = None
    for i, p in enumerate(P):
        for k in ((-.28, .28) if i % 2 else (0.,)):
            if base is None: base = plate("link", [offset_bar([(x, 0) for x in np.linspace(-ln * .72, ln * .72, 15)], [.30 + .16 * (abs(x) / ln / .72) ** 2 for x in np.linspace(-ln * .72, ln * .72, 15)])], -.11, .11, .03, M["steel"]); o = base
            else: o = copy(base)
            o.rotation_euler = (math.pi / 2, 0, a); o.location = (p[0] + k * -math.sin(a), p[1] + k * math.cos(a), p[2])
        r = lathe(f"rivet{i}", fillet([(0, -.45), (.17, -.45), (.17, .45), (0, .45)], .04), 20, M["mirror"], None, tuple(p)) if i == 0 else copy(bpy.data.objects["rivet0"]); r.location = tuple(p); r.rotation_euler = (math.pi / 2, 0, a)

def lights(v):
    pl = v.light
    world_color((.012, .014, .02), 1.)
    if v.light == "planned": kit.sky3((.05, .06, .09), (.035, .03, .03), (.02, .012, .006))
    if v.on("hdri"): world_hdri(kit.os.path.join(ASSETS, "ph", HDRI, HDRI + ".hdr"), .05, 2.2)
    # a cold window of twelve panes beyond the clock, where every polished flat mirrors it; a warm flame near on the right; a thin cold edge from the left
    c = Vector((-14, -92, 62)); q = Quaternion(look(c, (3, 2, 2)))
    for ix in range(3):
        for iy in range(4): area(f"pane{ix}{iy}", tuple(c + q @ Vector(((ix - 1) * 17.5, (iy - 1.5) * 15.5, 0))), tuple(c + q @ Vector(((ix - 1) * 17.5, (iy - 1.5) * 15.5, 0)) + q @ Vector((0, 0, -10))), (14.5, 12.5), 5200, (.50, .70, 1.))
    area("candle", (-46, 40, 22), (3, 2, 2), (9, 16), 52000, (1., .58, .25)); area("edge", (70, 12, 34), (6, 2, 3), (10, 46), 26000, (.62, .78, 1.))
HDRI = "vintage_measuring_lab"

def dust(v, M):
    "specks and short fibres lying where light grazes; nothing says so much about size"
    s = bpy.context.scene; s.frame_set(0); dg = bpy.context.evaluated_depsgraph_get(); base = []
    for i in range(4): bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=1, radius=1); [setattr(x, "co", x.co * random.uniform(.6, 1.3)) for x in bm.verts]; me = bpy.data.meshes.new(f"speck{i}"); bm.to_mesh(me); bm.free(); me.materials.append(M["dust"].m); base.append(me)
    for i in range(5):
        P = [Vector((0, 0, 0))]; h = random.uniform(0, 6.28)
        for k in range(14): h += random.gauss(0, .35); P.append(P[-1] + Vector((math.cos(h), math.sin(h), random.gauss(.02, .12))) * .1)
        o = tube(f"fibre{i}", [tuple(p) for p in P], .008, M["dust"], res=2); base.append(o.data); bpy.data.objects.remove(o)
    still = ("staff", "impulse", "small", "discharge", "hairspring", "passing", "locking", "stone", "detent-spiral")
    for i in range(6000):
        x, y = random.gauss(4, 11), random.gauss(2, 11); hit, p, n, _, ob, _ = s.ray_cast(dg, Vector((x, y, 6.05 if random.random() < .8 else 30)), Vector((0, 0, -1)))
        if not hit or n.z < .7 or (ob.name.startswith(still) and random.random() < .45): continue
        fib = random.random() < .025; me = random.choice(base[4:] if fib else base[:4]); o = bpy.data.objects.new("d", me); link(o); r = random.uniform(.35, .9) if fib else min(.05, .0095 * math.exp(random.gauss(0, .6))); o.scale = (r,) * 3; o.location = p + n * (0 if fib else r * .5); o.rotation_euler = (0, 0, random.uniform(0, 6.28))
        if ob.parent is not None and ob.parent.name in MOVE: o.parent = ob.parent; o.matrix_parent_inverse = ob.parent.matrix_world.inverted()
FILL = (.15, .10, .08)
MOVE = {"escape", "train0", "train1", "train2", "balance", "balance-high", "detent"}

def cam(v, fr):
    look_ = v.on("camera")
    def c(f):
        t = f / FPS if look_ else 4.0
        at = path([(-.5, (31, 50, 36)), (0., (30, 51, 35)), (1.6, (20, 52, 25)), (2.7, (13, 49, 21.5)), (4.0, (9.4, 42.5, 16.5)), (4.8, (8.6, 41.5, 16.)), (6.3, (3.2, 47, 24)), (7.0, (2.0, 47.5, 24.8))], t); to = path([(-.5, (9.8, 0, 17.0)), (0., (9.8, 0, 16.6)), (1.6, (7.8, 0, 8.6)), (2.7, (5.6, 1.5, 3.6)), (4.0, (6.5, 2.6, 2.3)), (4.8, (6.4, 2.6, 2.3)), (6.3, (4.6, .3, 5.2)), (7.0, (4.4, .2, 5.4))], t)
        fo = path([(0., (9.8, 4, 17.)), (1.4, (9.5, 8, 9.)), (2.5, (L[0], L[1], 2.2)), (4.9, (L[0], L[1], 2.2)), (6.3, (6.0, 1.5, 3.0))], t); return dict(at=at, to=to, focal=float(path([(0, 62), (2.7, 82), (4.0, 122), (4.8, 126), (6.3, 66), (7, 64)], t)), focus_at=tuple(fo), aperture=float(path([(0, .7), (2.7, .75), (4., .6), (4.8, .6), (6.3, .6), (7, .6)], t)))
    camera(c, fr)

def after(v):
    c = bpy.context.scene.cycles
    if v.light == "planned" or not v.on("bounce"): kit.planned(.55, 14.)
    if v.light != "planned" and not v.on("bounce"): c.glossy_bounces, c.max_bounces, c.transmission_bounces = 8, 10, 8
    if "mirrors" in v.spec: c.glossy_bounces = v.spec["mirrors"]
    if "end" in v.spec: lum = .2126 * FILL[0] + .7152 * FILL[1] + .0722 * FILL[2]; kit.end_fill(v.spec["mirrors"], tuple(lum + (c_ - lum) * v.spec["end"] for c_ in FILL), 14.)
