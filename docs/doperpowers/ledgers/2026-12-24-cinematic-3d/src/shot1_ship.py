"""The ship of shots 1 and 5: Poly Haven's dutch_ship_large_01 (34 m, bow along -Y in its own frame, waterline z = WL), its yards braced round to the
wind, two reefed sails that are cloth (a small simulation of our own, cached in sim/), pennant, crew, stern lantern; and how a hull rides a sea.

    ride = Ride(sea, start=(x, y), course=psi, speed=1.)   # the motion: heave, pitch, roll as heavy springs behind the water under the keel
      seas = ((time, strength 0..1), ...): lesser seas the bow drives into: it dips, throws water and is thrown back
    ride.pose(t) -> loc, (roll, pitch, yaw) ; ride.quat(t) ; ride.point(p, t) -> a point of the hull in the world
    sea.ship = ride.water                                  # bow wave, white water along the side and the wake, as part of the sea
    ship = Ship(v, frames, ride)                           # builds it under one empty, keyed; call ship.at_frame(f) for sails, masts and pennant
    options: sails="storm" | "calm" (full, softly drawing), lantern=power, crew=True, wind=(x, y, z) in the world
course: 0 heads along -X (into the storm's waves), positive turns the bow toward +Y."""
import os, math
import numpy as np
from shot1_sea import SIM, sstep, vnoise, fnoise
WL = .9; MAIN, FORE = 1.75, -9.35; BRACE = math.radians(-33)
F = np.float32

def kept(name, key, make):
    "an array computed once for these numbers and this text of the sea, then read from sim/"
    import hashlib; h = hashlib.sha1((repr(key) + open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "shot1_sea.py")).read().split("# -- foam")[0]).encode()).hexdigest()[:12]; p = os.path.join(SIM, f"{name}-{h}.npy")
    if not os.path.exists(p): os.makedirs(SIM, exist_ok=True); np.save(p, make())
    return np.load(p)

def euler(roll, pitch, yaw):
    "columns: the ship's x (port), y (aft), z in the world. pitch > 0: bow up; roll > 0: heels to starboard (away from port)"
    cy, sy = np.cos(yaw), np.sin(yaw); Z = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1.]]); a = -pitch; X = np.array([[1, 0, 0], [0, np.cos(a), -np.sin(a)], [0, np.sin(a), np.cos(a)]]); b = -roll; Y = np.array([[np.cos(b), 0, np.sin(b)], [0, 1, 0], [-np.sin(b), 0, np.cos(b)]]); return Z @ X @ Y


class Ride:
    def __init__(s, sea, start=(0., 0.), course=0., speed=1., heel=.16, glued=False, seconds=9., seas=()):
        s.sea, s.start, s.course, s.speed = sea, start, course, speed; s.h = np.array([-math.cos(course), math.sin(course)]); s.p = np.array([s.h[1] * -1, s.h[0]]); s.p = np.array([-s.h[1], s.h[0]])   # ahead, port
        s.yaw0 = math.atan2(s.h[0], -s.h[1]); dt = 1 / 48; s.t0 = -4.; T = np.arange(s.t0, seconds + .5, dt); s.T = T
        u, v = np.meshgrid(np.linspace(-15, 15, 9), np.linspace(-3.4, 3.4, 5)); hold, sea.ship = sea.ship, None; tgt = []
        T1 = np.arange(s.t0, seconds + .7, 1 / 12)
        def targets():
          for t in T1:
            c = s.mat(t); P = sea.at(c[0] + s.h[0] * u + s.p[0] * v, c[1] + s.h[1] * u + s.p[1] * v, t, 1).astype(float); C = P.mean((0, 1)); D = P - C
            du = (D * u[..., None]).sum((0, 1)) / (u * u).sum(); dv = (D * v[..., None]).sum((0, 1)) / (v * v).sum(); bow = P[:, -1, 2].mean()
            tgt.append((*C, math.atan2(du[2], math.hypot(du[0], du[1])), -math.atan2(dv[2], math.hypot(dv[0], dv[1])), math.atan2(du[0], -du[1]) - s.yaw0, bow))
          return np.array(tgt)
        G1 = kept("ride", (start, course, speed, sea.fine, sea.giant and sea.giant.even), targets); sea.ship = hold; G = np.stack([np.interp(T, T1, G1[:, j]) for j in range(G1.shape[1])], 1); s.G = G; out = np.zeros((len(T), 6)); x = G[0, :6].copy(); x[4] += heel; vel = np.gradient(G, dt, axis=0)[0, :6]
        gust = .5 + .5 * vnoise(T * .45, T * 0, 31); w = np.array([3., 3., 2.3, 1.55, 1.25, .9]); z = np.array([1., 1., .62, .42, .22, .8])
        for i in range(len(T)):
            g = G[i, :6].copy(); g[4] = g[4] * .8 + heel * (.6 + .8 * gust[i]); g[5] = .5 * g[5] + .05 * math.sin(T[i] * .7); g[3] -= sum(.15 * a * math.exp(-((T[i] - k + .10) / .26) ** 2) for k, a in seas); g[4] += sum(.10 * a * math.exp(-((T[i] - k - .1) / .4) ** 2) for k, a in seas)
            if glued: x = g
            else: vg = (G[min(i + 1, len(T) - 1), :6] - G[max(i - 1, 0), :6]) / (2 * dt); vel += dt * (w * w * (g - x) - 2 * z * w * (vel - vg * np.array([1, 1, 1, .35, .2, .2]))); x = x + dt * vel
            out[i] = x
        s.X = out; bowz = out[:, 2] + 15 * np.sin(out[:, 3]); s.dip = G[:, 6] - bowz; s.slam = np.clip(np.gradient(s.dip, dt), 0, None); s.slam = s.slam / max(s.slam.max(), 1e-6) * sstep(-1.5, 1.5, s.dip) * (.25 if seas else 1); s.slam = np.maximum(s.slam, sum(a * np.where(T < k, np.exp(-((T - k) / .10) ** 2), np.exp(-(T - k) / .38)) for k, a in seas)) if seas else s.slam
    def mat(s, t): return np.array(s.start) + s.h * s.speed * t
    def get(s, A, t): i = np.clip((t - s.t0) * 48, 0, len(s.T) - 1.001); j = int(i); f = i - j; return A[j] * (1 - f) + A[j + 1] * f
    def pose(s, t): x = s.get(s.X, t); return x[:3], (x[4], x[3], s.yaw0 + x[5])
    def matrix(s, t): c, e = s.pose(t); return c, euler(*e)
    def quat(s, t): from mathutils import Matrix; return tuple(Matrix(s.matrix(t)[1].tolist()).to_quaternion())
    def point(s, p, t): c, R = s.matrix(t); return c + R @ (np.asarray(p, float) - (0, 0, WL))
    def water(s, ax, ay, t, z=None):
        "what the hull does to the sea: (rise, white)"
        c, (_, pitch, yaw) = s.pose(t); dx, dy = ax - c[0], ay - c[1]; near = (np.abs(dx) < 95) & (np.abs(dy) < 95); rise, white = np.zeros(ax.shape, F), np.zeros(ax.shape, F)
        if not near.any(): return rise, white
        x, y = dx[near], dy[near]; hx, hy = math.sin(yaw), -math.cos(yaw); far = np.zeros_like(x) if z is None else np.maximum(np.abs(z[near] - c[2] - (x * hx + y * hy) * math.tan(pitch)) - 7, 0); u, v = (x * hx + y * hy) / math.cos(pitch), np.abs(-x * hy + y * hx) + far; hw = 4.1 * np.sqrt(np.clip(1 - (np.abs(u + 1) / 17.5) ** 2.6, 0, 1)); d = v - hw; k = float(s.get(s.slam, t)); n = fnoise(ax[near] / 2.6, ay[near] / 2.6 + t * .8, 81, 3)
        front = np.exp(-((u - 15.5) / 5.5) ** 2); rise[near] = (front * (.7 + 1.9 * k) * np.exp(-np.maximum(d, 0) / 2.2) * (1 + .5 * n) + .45 * np.exp(-(d / 1.8) ** 2) * sstep(-22, -5, u) * (u < 17) * (1 + n)).astype(F)
        rise[near] -= (7 * sstep(-.25, -1.3, d) * (np.abs(u) < 17)).astype(F)               # no sea inside the hull
        aft = np.maximum(-u - 14, 0); wake = np.exp(-(v / (4.2 + .16 * aft)) ** 2) * sstep(-13, -18, u) * np.exp(-aft / 42)
        white[near] = (1.3 * np.exp(-np.maximum(d, 0) / (1.5 + 3.5 * front * (.4 + k))) * (np.abs(u) < 19) * (.55 + .6 * front) * (1 + .7 * n) + .85 * wake * (1 + .6 * n) + .9 * front * k * np.exp(-np.maximum(d - 1, 0) / 6)).astype(F); return rise, white


# -- cloth -----------------------------------------------------------------------------------------
SAILS = dict(main=dict(axis=MAIN - .15, y=1.45, z=12.75, w=8.1, h=5.6, foot=8.9, n=(57, 41), loose=None, seed=1), fore=dict(axis=FORE, y=-9.55, z=9.35, w=6.8, h=3.9, foot=7.4, n=(49, 29), loose=0, seed=2))
def cloth(k, wind, frames=230, pre=36, seed=0, gust=1., tag=""):
    """a sail by position-based dynamics: head laced to the yard, clews on their sheets (`loose`: one has parted). Ship's own frame, one state a frame.
    wind: where the air goes, m/s, ship's frame"""
    p = os.path.join(SIM, f"sail-{k}{tag}.npy")
    if os.path.exists(p): return np.load(p)
    q = SAILS[k]; nu, nv = q["n"]; U, V = np.meshgrid(np.linspace(-.5, .5, nu), np.linspace(0, 1, nv)); wd = q["w"] + (q["foot"] - q["w"]) * V; P = np.stack([U * wd, np.zeros_like(U) + .35 * np.sin(np.pi * V) * -1, -V * q["h"]], -1)
    c, s_ = math.cos(BRACE), math.sin(BRACE); R = np.array([[c, -s_, 0], [s_, c, 0], [0, 0, 1.]]); o = np.array([0, q["y"] - q["axis"], 0]); P = (P * np.array([1.0, 1, 1]) + o) @ R.T + np.array([0, q["axis"], q["z"]])
    head = P[0].copy(); clew = [P[-1, 0] + R @ np.array([.4, -1.3, -.1]), P[-1, -1] + R @ np.array([-.4, -1.3, -.1])]; X = P.copy(); Vv = np.zeros_like(X); du, dv = q["w"] / (nu - 1), q["h"] / (nv - 1)
    pairs = []                                                                   # structural, shear and bending springs, coloured so that each sweep is independent
    for (a, b, L, st) in ((0, 1, None, 1.), (1, 0, None, 1.), (1, 1, None, .4), (1, -1, None, .4), (0, 2, None, .12), (2, 0, None, .12)):
        for col in range(max(2 * max(a, abs(b)), 2)):
            I, J = np.mgrid[0:nv, 0:nu]; ok = (I + a < nv) & (J + b < nu) & (J + b >= 0) & ((((I // max(a, 1)) % 2) if a else ((J // max(b, 1)) % 2)) == col % 2) & (((I if a else J) % max(a, abs(b))) == col // 2 % max(a, abs(b), 1))
            i, j = I[ok], J[ok]; A_, B_ = i * nu + j, (i + a) * nu + j + b
            if len(A_): L0 = np.linalg.norm(P.reshape(-1, 3)[A_] - P.reshape(-1, 3)[B_], axis=1) * (1.012 if b == 0 or a == 0 else 1.0); pairs.append((A_, B_, L0, st))
    im = np.ones(nu * nv); im[:nu] = 0; sub = 8; dt = 1 / 24 / sub; out = []; g = np.array([0, 0, -9.8]); wind = np.array(wind, float); W0 = np.linalg.norm(wind); e = wind / W0; side = np.cross(e, [0, 0, 1.])
    for f in range(-pre, frames):
        for k_ in range(sub):
            t = f / 24 + k_ * dt; Y = X.reshape(-1, 3); Tu, Tv = np.gradient(X, axis=1), np.gradient(X, axis=0); N = np.cross(Tu, Tv); N /= np.linalg.norm(N, axis=-1, keepdims=True) + 1e-9
            gs = 1 + gust * (.32 * vnoise(np.array([t * 1.1 + seed]), np.zeros(1), 91)[0] + .16 * vnoise(np.array([t * 3.3 + seed]), np.zeros(1), 92)[0]); ph = X @ e / 3.2 - t * 5.5; tw = .55 * vnoise(ph + 7 * U, V * 2.2 + t * .7, 93) + .28 * vnoise(ph * 2.3, V * 5 + U * 4 + t, 94)
            Wn = wind * gs + side * (W0 * gust * tw)[..., None] + np.array([0, 0, 1.]) * (W0 * .25 * gust * tw)[..., None]; rel = Wn - Vv; pn = (rel * N).sum(-1, keepdims=True); acc = g + N * pn * np.abs(pn) * .62 / 1.0 + .10 * rel     # 1 kg/m2 of wet canvas
            Vv = (Vv + dt * acc) * (1 - .35 * dt); Q = (X + dt * Vv).reshape(-1, 3)
            for it in range(9):
                for A_, B_, L0, st in pairs:
                    D = Q[B_] - Q[A_]; l = np.sqrt((D * D).sum(1)) + 1e-9; w = im[A_] + im[B_]; m = np.where(w > 0, st * (l - L0) / l / np.maximum(w, 1e-9), 0)
                    if st < .2: m = np.where(l < L0 * .82, m, 0)
                    D = D * m[:, None]; Q[A_] += D * im[A_][:, None]; Q[B_] -= D * im[B_][:, None]
                Q[:nu] = head
                for z_, c_ in ((nu * (nv - 1), 0), (nu * nv - 1, 1)):
                    slack = 3.1 if q["loose"] == c_ else .25; d = Q[z_] - clew[c_]; l = np.linalg.norm(d)
                    if l > slack: Q[z_] = clew[c_] + d * slack / l
            Q = Q.reshape(X.shape); Vv = (Q - X) / dt; sp = np.linalg.norm(Vv, axis=-1, keepdims=True); Vv = Vv * np.minimum(1, 30 / np.maximum(sp, 1e-6)); X = Q
        if f >= -1: out.append(X.astype(F))
    os.makedirs(SIM, exist_ok=True); r = np.array(out); np.save(p, r); return r                 # index f + 1

def braced(P):
    "yards, furled sails and their lines turned about the masts, what is made fast to the hull stays"
    P = np.array(P, float); w1, w2 = sstep(6.0, 3.6, np.abs(P[:, 1] - MAIN)), sstep(6.0, 3.6, np.abs(P[:, 1] - FORE)); up = sstep(5.2, 7.6, P[:, 2]); far = sstep(5.4, 6.4, np.abs(P[:, 0]) * 0)
    for w, y0 in ((w1, MAIN - .15), (w2, FORE)): a = BRACE * w * up; c, s = np.cos(a), np.sin(a); x, y = P[:, 0].copy(), P[:, 1] - y0; P[:, 0], P[:, 1] = c * x - s * y, s * x + c * y + y0
    return P


class Ship:
    def __init__(s, v, frames, ride, sails="storm", lantern=1., crew=True, wind=(24., 9., 0.), pace=1., pennant=True, motion=None):
        import bpy, kit; s.kit, s.bpy, s.ride, s.v = kit, bpy, ride, v; s.moving = v.on("cloth"); s.root = kit.empty("ship"); s.pace = pace
        kit.animate(s.root, lambda f: {"loc": tuple(ride.pose(f / 24)[0]), "quat": ride.quat(f / 24)}, frames); s.hull = kit.empty("ship-frame", (0, 0, -WL), s.root)
        _, obs = kit.library("dutch_ship_large_01", parent=s.hull); s.obs = {}
        for o in obs:
            k = "hull" if "hull" in o.name else "sails" if "sails" in o.name else "rig"; s.obs[k] = o; me = o.data; co = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", co); M = np.array(o.matrix_world if o.parent is None else o.matrix_basis); P = co.reshape(-1, 3)
            if k == "sails": s._drop_set_sails(o); me = o.data; co = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", co); P = co.reshape(-1, 3)
            if k != "hull": P = braced(P); me.vertices.foreach_set("co", P.astype(F).ravel()); me.update()
            if k == "rig": s.rig = P
            if k == "sails": s.furled = P
            for m in me.materials: s._wet(m, k)
        yaw = -(ride.yaw0); c, q = math.cos(yaw), math.sin(yaw); s.wind = np.array([c * wind[0] - q * wind[1], q * wind[0] + c * wind[1], wind[2]])       # the wind in the ship's frame
        s.canvas = s._canvas(); s.cloth = {}
        for k in SAILS: s.cloth[k] = cloth(k, s.wind if sails == "storm" else s.wind * .35, gust=1. if sails == "storm" else .15, seed=SAILS[k]["seed"], tag="" if sails == "storm" else "-calm")
        s.sail = {k: s._sail(k, C[0], sails) for k, C in s.cloth.items()}; s._ropes()
        if pennant: s._pennant()
        s._lantern(lantern, frames)
        if crew: s._crew()
        s.at_frame(frames[0])
    def _wet(s, m, k):
        "soaked wood: darker, with a sheen"
        n = next((x for x in m.node_tree.nodes if x.type == "BSDF_PRINCIPLED"), None); nt = m.node_tree
        if n is None: return
        i = n.inputs["Base Color"]
        if i.links:
            src = i.links[0].from_socket; mx = nt.nodes.new("ShaderNodeMix"); mx.data_type = "RGBA"; mx.blend_type = "MULTIPLY"; mx.inputs[0].default_value = 1.; g = (.75, .78, .82, 1) if k != "sails" else (.5, .52, .52, 1); mx.inputs[7].default_value = g; nt.links.new(src, mx.inputs[6]); nt.links.new(mx.outputs[2], i)
        r = n.inputs["Roughness"]
        if r.links: src = r.links[0].from_socket; mr = nt.nodes.new("ShaderNodeMath"); mr.operation = "MULTIPLY"; mr.inputs[1].default_value = .55; nt.links.new(src, mr.inputs[0]); nt.links.new(mr.outputs[0], r)
    def _drop_set_sails(s, o):
        import bmesh; bm = bmesh.new(); bm.from_mesh(o.data); seen = set(); kill = []
        for v0 in bm.verts:
            if v0.index in seen: continue
            st, c = [v0], []; seen.add(v0.index)
            while st:
                a = st.pop(); c.append(a)
                for e in a.link_edges:
                    b = e.other_vert(a)
                    if b.index not in seen: seen.add(b.index); st.append(b)
            z = [a.co.z for a in c]
            if max(z) < 13.5: kill += c
        bmesh.ops.delete(bm, geom=kill, context="VERTS"); bm.to_mesh(o.data); bm.free()
    def _canvas(s):
        "wet flax: thin enough that the light behind it comes through, cloths sewn every 0.75 m, a reef band, stains, rips"
        k = s.kit; m = k.Mat("canvas", rough=.75, spec=.3); uv = m.node("TexCoord").outputs["UV"]; sp = m.node("SeparateXYZ"); m.link(uv, sp.inputs[0]); x, y = sp.outputs[0], sp.outputs[1]
        seam = m.range(m.math("PINGPONG", m.math("MULTIPLY", x, 11.), .5), 0, .07, .55, 1.); reef = m.range(m.math("ABSOLUTE", m.math("SUBTRACT", y, .22)), .012, .02, .6, 1.); at = m.node("Mapping"); m.link(uv, at.inputs[0]); at.inputs["Scale"].default_value = (5, 1.6, 1); st = m.noise(2.2, 6, .6, at.outputs[0])
        c = m.mix(m.range(st, .3, .7, 0, 1), (.20, .185, .16), (.52, .49, .43)); f = m.math("MULTIPLY", seam, reef); col = m.mix(1., c, f, "MULTIPLY"); m.set(color=col)
        tr = m.node("BsdfTranslucent"); m.link(m.mix(1., col, (1.5, 1.5, 1.45), "MULTIPLY"), tr.inputs[0]); mx = m.node("MixShader"); mx.inputs[0].default_value = .45; m.link(m.b.outputs[0], mx.inputs[1]); m.link(tr.outputs[0], mx.inputs[2])
        a = m.node("Attribute", attribute_name="torn"); tp = m.node("BsdfTransparent"); m2 = m.node("MixShader"); m.link(m.math("GREATER_THAN", a.outputs["Fac"], .5), m2.inputs[0]); m.link(mx.outputs[0], m2.inputs[1]); m.link(tp.outputs[0], m2.inputs[2]); m.link(m2.outputs[0], m.out.inputs[0]); m.bump(m.noise(3, 5, .6, at.outputs[0]), .25, .05); return m
    @staticmethod
    def _up(C, k=3):
        "the coarse cloth, smoothed onto a finer grid (cubic in both ways)"
        def one(A):
            n = len(A); x = np.linspace(0, n - 1, (n - 1) * k + 1); i = np.minimum(x.astype(int), n - 2); f = (x - i)[(...,) + (None,) * (A.ndim - 1)]; p = A[np.maximum(i - 1, 0)], A[i], A[i + 1], A[np.minimum(i + 2, n - 1)]
            return p[1] + .5 * f * (p[2] - p[0] + f * (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3] + f * (3 * (p[1] - p[2]) + p[3] - p[0])))
        return one(one(C).transpose(1, 0, 2)).transpose(1, 0, 2)
    def _sail(s, k, C, how):
        P = s._up(C); r, c, _ = P.shape; V, U = np.mgrid[0:r, 0:c]; U, V = U / (c - 1), V / (r - 1); sd = SAILS[k]["seed"]; o = s.kit.grid_mesh(f"sail-{k}", P, s.canvas, s.hull, uv=np.stack([U, V], -1))
        if how == "storm":                                                       # a ragged foot, two rips along the seams, holes
            n = fnoise(U * 14 + sd * 9, V * 5, 33 + sd, 4); foot = (V > .93 + .10 * fnoise(U * 9 + sd, U * 0, 35, 4)).astype(F); rip = 0
            for u0, v0, w in (((.27, .52, .035), (.64, .38, .05)) if k == "main" else ((.72, .45, .06),)): rip = np.maximum(rip, (np.abs(U - u0 - .02 * n) < w * sstep(v0, 1.05, V) * (1 + .8 * n)).astype(F))
            hole = (fnoise(U * 7 + 4 * sd, V * 6, 44 + sd, 3) > .56).astype(F); T = np.maximum(np.maximum(foot, rip), hole)
        else: T = np.zeros(U.shape)
        a = o.data.attributes.new("torn", "FLOAT", "POINT"); a.data.foreach_set("value", T.astype(F).ravel()); return o
    def _clew(s, k, i, side): C = s.cloth[k][i]; return C[-1, 0 if side == 0 else -1]
    def _ropes(s):
        s.rope = []; m = s.kit.Mat("rope", color=(.05, .045, .035), rough=.8)
        for k, side, to in (("main", 0, (-3.9, 1.0, 5.4)), ("main", 1, (3.9, 1.0, 5.4)), ("fore", 1, (3.1, -11., 5.2)), ("main", 0, (-3.6, 7.0, 5.6)), ("main", 1, (3.6, 7.0, 5.6)), ("fore", 1, (3.6, -3.5, 5.))):
            o = s.kit.tube(f"sheet-{k}{side}", [(0, 0, i / 12) for i in range(13)], .035, m, s.hull, 2); co = np.empty(len(o.data.vertices) * 3, F); o.data.vertices.foreach_get("co", co); s.rope.append((o, co.reshape(-1, 3), k, side, np.array(to)))
    def _pennant(s):
        U, V = np.meshgrid(np.linspace(0, 1, 90), np.linspace(-.5, .5, 5)); s.pU, s.pV = U, V; m = s.kit.Mat("pennant", color=(.16, .03, .025), rough=.8); tr = m.node("BsdfTranslucent"); tr.inputs[0].default_value = (.3, .05, .04, 1); mx = m.node("MixShader"); mx.inputs[0].default_value = .5; m.link(m.b.outputs[0], mx.inputs[1]); m.link(tr.outputs[0], mx.inputs[2]); m.link(mx.outputs[0], m.out.inputs[0])
        s.pen = s.kit.grid_mesh("pennant", s._pen(0.), m, s.hull)
    def _pen(s, t, L=6.5):
        U, V = s.pU, s.pV; e = s.wind / np.linalg.norm(s.wind); side = np.cross(e, [0, 0, 1.]); ph = U * L / 1.5 * 2 * math.pi - t * 13; a = (.05 + .42 * U ** .8); off = a * (np.sin(ph) + .4 * np.sin(1.7 * ph + 2)); dn = -.16 * U * L * (1 + .4 * np.sin(1.3 * t + 2 * U)) + .25 * U * np.sin(.6 * ph + 1)
        P = np.array([0, MAIN + .1, 29.7]) + (U * L)[..., None] * e * .93 + off[..., None] * side; P[..., 2] += dn + V * .62 * (1 - .85 * U); return P
    def _lantern(s, power, frames):
        k = s.kit; at = (0, 13.55, 11.0); L = s.lamp_at = np.array(at); iron = k.Mat("lantern-iron", color=(.02, .018, .015), rough=.5, metallic=.6); g = k.empty("lantern", at, s.hull)
        k.lathe("lan-top", [(0, .62), (.05, .60), (.10, .50), (.30, .36), (.33, .32), (.28, .30), (0, .30)], 8, iron, g); k.lathe("lan-low", [(0, -.42), (.18, -.40), (.26, -.32), (.26, -.28), (0, -.28)], 8, iron, g); k.tube("lan-arm", [(0, -.5, -.75), (0, -.2, -.6), (0, 0, -.4)], .04, iron, g)
        for i in range(8): a = i * math.pi / 4; k.tube(f"lan-bar{i}", [(.25 * math.cos(a), .25 * math.sin(a), -.3), (.29 * math.cos(a), .29 * math.sin(a), .32)], .014, iron, g, 2)
        s.flame = k.Mat("lantern-light", color=(0, 0, 0), emit=(1., .36, .085), emit_power=1.); k.lathe("lan-glass", [(0, -.27), (.225, -.27), (.262, .30), (0, .30)], 16, s.flame, g).visible_shadow = False
        flick = lambda f: 1 + .10 * k.noise1(f / 3.1, 3) + .06 * k.noise1(f / 1.3, 4); em = s.flame.b.inputs["Emission Strength"]; fs = np.arange(min(frames) - 1, max(frames) + 2)
        s.lamp = k.lamp("lantern", at, .28, 1., (1., .42, .13)); s.lamp.parent = s.hull; s.lamp.visible_glossy = False; s.power = power
        if power <= 0: em.default_value = 0; s.lamp.data.energy = 0; return
        k.curve_of(s.lamp.data, "energy", 0, fs, [2600 * power * flick(f) for f in fs]); k.curve_of(s.flame.nt, f'nodes["{s.flame.b.name}"].inputs[{[i for i, x in enumerate(s.flame.b.inputs) if x.name == "Emission Strength"][0]}].default_value', 0, fs, [30 * power * flick(f) for f in fs])
    def _crew(s):
        "a few people, 1.7 m, bent against the wind: nothing tells the size of a ship so well"
        import bpy; from mathutils import Vector; k = s.kit; coat = k.Mat("coat", color=(.012, .014, .018), rough=.7); skin = k.Mat("skin", color=(.12, .08, .06), rough=.6); dg = bpy.context.evaluated_depsgraph_get(); o = s.obs["hull"]; M = o.matrix_world.inverted() if o.parent is None else o.matrix_basis.inverted()
        rng = np.random.default_rng(3); s.men = []
        for i, (x, y, top, lean, turn) in enumerate(((1.0, 11.6, 14, .15, 0.), (-.9, 10.4, 14, .28, .8), (2.1, 8.3, 14, .3, -.5), (2.7, 4.4, 9.5, .45, .3), (2.9, 3.2, 9.5, .35, 1.), (-1.2, -1.2, 9.5, .4, 0.), (2.0, -9.0, 9, .5, .2), (.6, -10.6, 9, .35, -.4))):
            hit, p, n, _ = o.ray_cast(M @ Vector((x, y, top)), Vector((0, 0, -1)))
            if not hit: continue
            g = k.empty(f"man{i}", tuple(o.matrix_basis @ p), s.hull); g.rotation_euler = (lean, 0, turn); f = lambda *q: [tuple(a) for a in q]
            k.tube("leg1", f((.13, 0, 0), (.11, -.06, .45), (.07, 0, .88)), .085, coat, g, 3); k.tube("leg2", f((-.15, .22, 0), (-.12, .05, .45), (-.07, 0, .88)), .085, coat, g, 3); k.lathe("body", [(0, .70), (.24, .70), (.19, 1.0), (.23, 1.38), (.12, 1.48), (0, 1.5)], 10, coat, g)
            k.tube("arm1", f((.21, 0, 1.38), (.34, -.16, 1.18), (.30, -.42, 1.12)), .055, coat, g, 3); k.tube("arm2", f((-.21, 0, 1.38), (-.33, -.12, 1.15), (-.22, -.42, 1.06)), .055, coat, g, 3); k.lathe("head", [(0, 1.46), (.09, 1.50), (.105, 1.6), (.08, 1.7), (0, 1.73)], 10, skin, g); k.lathe("hat", [(0, 1.68), (.25, 1.67), (.24, 1.70), (.11, 1.71), (.10, 1.80), (0, 1.82)], 10, coat, g)
    def whip(s, P, t):
        "masts bend late behind the hull's roll and pitch, most at the top"
        if not s.v.on("weight"): return P
        g = s.ride.get; d = .28; R = lambda j: float(g(s.ride.X, t - d)[j] - g(s.ride.X, t)[j]); h = np.clip((P[..., 2] - 7) / 22, 0, 1) ** 1.8 * 22; Q = np.array(P); Q[..., 0] -= h * R(4) * 1.2; Q[..., 1] += h * R(3) * 1.2; return Q
    def at_frame(s, f):
        t = f / 24; put = lambda o, P: (o.data.vertices.foreach_set("co", P.astype(F).ravel()), o.data.update())
        put(s.obs["rig"], s.whip(s.rig, t)); put(s.obs["sails"], s.whip(s.furled, t)); i = min(max(int(round(f * s.pace)) + 1, 0), len(s.cloth["main"]) - 2) if s.moving else 40
        for k, o in s.sail.items():
            C = s.cloth[k]; P = s._up(C[i]); put(o, s.whip(P, t)); V = (s._up(C[i + 1]) - P) * 24 * s.pace * (1 if s.moving else 0); a = o.data.attributes.get("velocity") or o.data.attributes.new("velocity", "FLOAT_VECTOR", "POINT"); a.data.foreach_set("vector", V.astype(F).ravel())
        for o, co, k, side, to in s.rope: a = s.whip(s._clew(k, i, side)[None], t)[0]; h = co[:, 2:3]; sag = np.array([0, .0, -.25]) * 4 * h * (1 - h); put(o, np.concatenate([co[:, :2], 0 * h], 1) + a + (to - a) * h + sag)
        if hasattr(s, "pen"): tt = t if s.moving else 1.; P = s._pen(tt); put(s.pen, s.whip(P, t)); V = (s._pen(tt + .02) - P) / .02 * (1 if s.moving else 0); a = s.pen.data.attributes.get("velocity") or s.pen.data.attributes.new("velocity", "FLOAT_VECTOR", "POINT"); a.data.foreach_set("vector", V.astype(F).ravel())

if __name__ == "__main__":
    import sys, time; t = time.time(); C = cloth("main", (12., 18., 0), frames=48, tag="-test"); print(C.shape, time.time() - t, C[-1][-1, ::8].round(1), np.abs(np.diff(C, axis=0)).max())
