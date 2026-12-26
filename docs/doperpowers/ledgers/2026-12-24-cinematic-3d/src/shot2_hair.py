"""Hair as strands, grown on the resting head and carried by the head bone: combed back into a loose knot, with curls that
fall and lag. Everything is numpy over two facts of the rig: the head's mesh and the hair the artist modelled on it (whose
footprint is the hairline)."""
from kit import *
from mathutils.bvhtree import BVHTree
from shot2_skin import coords
C0 = A([0, -.018, 1.490]); G = A([.010, .040, 1.638]); KNOT = A([.012, .050, 1.668])       # middle of the skull, where the hair gathers, middle of the knot
def hair_object(name, P, r0, r1, mat, parent=None, taper=1.):
    "P (strands, points, 3)"
    n, k, _ = P.shape; h = bpy.data.hair_curves.new(name); h.add_curves([k] * n); h.attributes["position"].data.foreach_set("vector", P.astype(np.float32).ravel())
    t = np.linspace(0, 1, k); r = np.tile(r0 + (r1 - r0) * t ** taper, (n, 1)); a = h.attributes.get("radius") or h.attributes.new("radius", "FLOAT", "POINT"); a.data.foreach_set("value", r.astype(np.float32).ravel())
    o = bpy.data.objects.new(name, h); link(o, parent); h.materials.append(getattr(mat, "m", mat)); return o
def hair_mat(v, name="hair", melanin=.80, red=.45, rough=.26):
    m = Mat(name); b = m.node("BsdfHairPrincipled"); b.parametrization = "MELANIN"; I = b.inputs
    for k, x in (("Melanin", melanin), ("Melanin Redness", red), ("Roughness", rough), ("Radial Roughness", .38), ("Coat", .0), ("IOR", 1.55), ("Offset", math.radians(2.5)), ("Random Color", .35), ("Random Roughness", .25)):
        if k in I: I[k].default_value = x
    if "Random" in I: m.link(m.node("HairInfo").outputs["Random"], I["Random"])
    m.link(b.outputs[0], m.out.inputs[0]); m.nt.nodes.remove(m.b); return m
def sm(x, a, b): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def unit(x): return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1e-9)
def wob(rng, n, t, k, amp):
    "smooth random waves along t for n strands, (n, len t, 3)"
    out = np.zeros((n, len(t), 3))
    for j in range(1, k + 1): out += rng.normal(0, 1, (n, 1, 3)) / j ** .7 * np.sin(2 * math.pi * (j * .55 * t[None, :, None] + rng.uniform(0, 1, (n, 1, 3))))
    return out * amp

def groom(R, density=1., seed=3):
    rng = np.random.default_rng(seed); head, cap = R.g["head"].data, R.g["hair_main"].data; V = coords(R.g["head"]); head.calc_loop_triangles(); T = A([t.vertices[:] for t in head.loop_triangles]); U = coords(R.g["hair_main"]); polys = [tuple(p.vertices) for p in cap.polygons]; bv = BVHTree.FromPolygons([tuple(p) for p in U], polys)
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]; N_ = np.cross(b - a, c - a); area = np.linalg.norm(N_, axis=1) / 2; N_ = unit(N_); mid = (a + b + c) / 3; ok = (mid[:, 2] > 1.40)
    N_[((mid - C0) * N_).sum(1) < 0] *= -1; cov = np.zeros(len(T), bool)
    for i in np.nonzero(ok)[0]:
        q = Vector(mid[i] + N_[i] * .0005); hit = bv.ray_cast(q, Vector(N_[i]), .06); near = bv.find_nearest(q, .006); cov[i] = (hit[0] is not None) or (near[0] is not None)
    ear = (np.abs(mid[:, 0]) > .098) & (mid[:, 2] < 1.50); cov &= ~ear
    bare = mid[ok & ~cov]; edge = np.ones(len(T)); I = np.nonzero(cov)[0]; edge[I] = [np.sqrt(((bare - mid[i]) ** 2).sum(1).min()) for i in I]; edge = sm(edge, .003, .016) * .92 + .08      # thin towards the hairline
    n = int(30000 * density); w = area * cov * edge; pick = rng.choice(len(T), n, p=w / w.sum()); u = rng.uniform(0, 1, (n, 2)); fl = u.sum(1) > 1; u[fl] = 1 - u[fl]; root = a[pick] + (b[pick] - a[pick]) * u[:, :1] + (c[pick] - a[pick]) * u[:, 1:]
    skull = BVHTree.FromPolygons([tuple(p) for p in V], [tuple(t) for t in T[ok]]); return rng, root, skull
def radius(skull, D):
    out = np.empty(len(D))
    for i, d in enumerate(D): h = skull.ray_cast(Vector(C0 + d * .3), Vector(-d), .3); out[i] = np.linalg.norm(A(h[0]) - C0) if h[0] is not None else .11
    return out
def combed(R, density=1., k=26):
    rng, root, skull = groom(R, density); n = len(root); nc = 340; ctr = root[rng.choice(n, nc, replace=False)]; cl = np.empty(n, int)
    for s in range(0, n, 4000): cl[s:s + 4000] = ((root[s:s + 4000, None] - ctr[None]) ** 2).sum(-1).argmin(1)
    def paths(p, lift, side):
        m = len(p); d0 = unit(p - C0); r0 = np.linalg.norm(p - C0, axis=1); d1 = unit(np.tile(G - C0, (m, 1)) + side); t = np.linspace(0, 1, k); om = np.arccos(np.clip((d0 * d1).sum(1), -1, .9999))[:, None]
        D = (np.sin((1 - t) * om) / np.sin(om))[..., None] * d0[:, None] + (np.sin(t * om) / np.sin(om))[..., None] * d1[:, None]; D = unit(D); rs = radius(skull, D.reshape(-1, 3)).reshape(m, k)
        for _ in range(2): rs[:, 1:-1] = (rs[:, :-2] + 2 * rs[:, 1:-1] + rs[:, 2:]) / 4
        up = lift[:, None] * np.sin(math.pi * np.clip(t, 0, 1) ** .55) ** .75 + .003 * sm(t, 0, .10); r = rs + up; r[:, 0] = r0 - .001; return C0 + D * r[..., None]
    t = np.linspace(0, 1, k); front = sm(-ctr[:, 1], .02, .10); lift = (.016 + .024 * front) * rng.uniform(.60, 1.50, nc); sd = rng.normal(0, .016, (nc, 3)); guide = paths(ctr, lift, sd) + wob(rng, nc, t, 5, .0036) * sm(t, .05, .35)[None, :, None]
    P = paths(root, lift[cl] * rng.uniform(.80, 1.08, n), sd[cl] + rng.normal(0, .010, (n, 3))); off = root - ctr[cl]; ln = np.linalg.norm(off, axis=1)
    pull = (.78 * sm(t, .06, .42) * (1 - .25 * sm(t, .8, 1.)))[None, :, None]; tgt = guide[cl] + off[:, None] * .22 + rng.normal(0, .0011, (n, 1, 3)); P = P * (1 - pull) + tgt * pull; P += wob(rng, n, t, 5, .00045) * sm(t, .03, .3)[None, :, None]
    # one in thirty goes its own way
    st = rng.uniform(0, 1, n) < .05; P[st] += (wob(rng, st.sum(), t, 5, .0030) + unit(P[st] - C0) * rng.uniform(.0, .010, (st.sum(), 1, 1))) * sm(t, .1, .6)[None, :, None]
    return P
def knot(density=1., k=44, seed=8):
    "ropes of hair wound about a ball, no two the same way, some ends out"
    rng = np.random.default_rng(seed); out = []; t = np.linspace(0, 1, k)
    for i in range(26):
        ax = unit(A([0, .30, 1.]) + rng.normal(0, .55, 3)); e = unit(np.cross(ax, [1, .2, 0])); g = np.cross(ax, e); R0 = rng.uniform(.027, .040); turns = rng.uniform(.75, 1.35); ph = rng.uniform(0, 6.28); th = ph + t * turns * 2 * math.pi; tilt = rng.uniform(-.55, .75)
        rr = R0 * np.sqrt(np.clip(1 - tilt ** 2 * .55, .2, 1)) * (1 - .30 * sm(t, .75, 1)) * (1 - .25 * sm(t, .15, 0)); ctr = KNOT + ax * (R0 * tilt * .8) + ax * (.006 * np.sin(th * 1.3))[:, None]; C_ = ctr + (np.cos(th)[:, None] * e + np.sin(th)[:, None] * g) * rr[:, None]
        m = int(420 * density); a = rng.uniform(0, 2 * math.pi, m); q = np.sqrt(rng.uniform(0, 1, m)) * rng.uniform(.0060, .0100); n1 = unit(C_ - KNOT); T_ = unit(np.gradient(C_, axis=0)); n2 = np.cross(T_, n1); tw = a[:, None] + t[None] * rng.uniform(2., 6.); prof = .45 + .55 * np.sin(math.pi * np.clip(t * .94 + .03, 0, 1)) ** .5
        P = C_[None] + (np.cos(tw)[..., None] * n1[None] * .75 + np.sin(tw)[..., None] * n2[None] * 1.15) * (q[:, None] * prof[None])[..., None] + wob(rng, m, t, 5, .0006); s = rng.uniform(0, 1, m) < .05; P[s] += unit(P[s] - KNOT) * (rng.uniform(.002, .016, (s.sum(), 1)) * sm(t, .45, 1.)[None])[..., None] + wob(rng, s.sum(), t, 4, .0022) * sm(t, .4, 1)[None, :, None]; out.append(P)
    return np.concatenate(out)
# loose curls: root on the resting head, length, curl radius, how many hairs, which way it first leaves
LOCKS = [((.070, -.112, 1.560), .150, .0095, 130, (.7, -.6, .2)), ((.086, -.085, 1.530), .165, .0085, 120, (.9, -.35, .0)), ((.092, -.060, 1.495), .120, .0070, 80, (.9, -.3, 0)), ((-.066, -.115, 1.560), .165, .0100, 130, (-.7, -.6, .2)), ((-.088, -.080, 1.525), .140, .0080, 110, (-.9, -.35, 0)), ((-.094, -.050, 1.49), .125, .0070, 80, (-.9, -.2, 0)),
         ((.028, -.140, 1.592), .115, .0105, 90, (.45, -.9, .5)), ((-.012, -.142, 1.595), .070, .0090, 50, (-.4, -.9, .6)), ((.090, .005, 1.435), .130, .0080, 90, (.8, .5, -.1)), ((-.090, .005, 1.435), .130, .0080, 90, (-.8, .5, -.1)), ((.055, .060, 1.43), .120, .0080, 80, (.4, .9, 0)), ((-.055, .060, 1.43), .120, .0080, 80, (-.4, .9, 0))]
def lock(L_, down, i, k=56, density=1.):
    p, ln, rad, m, d0 = L_; rng = np.random.default_rng(100 + i); m = int(m * density); t = np.linspace(0, 1, k); g = unit(A(down)); d0 = unit(A(d0, float)); X = np.zeros((k, 3)); d = d0.copy(); ds = ln / (k - 1)
    for j in range(1, k): d = unit(d + g * (.085 + .10 * t[j])); X[j] = X[j - 1] + d * ds
    T_ = unit(np.gradient(X, axis=0)); u = unit(np.cross(T_, unit(np.cross(d0, g) + 1e-3))); w = np.cross(T_, u); hand = 1 if p[0] > 0 else -1; turns = ln / rng.uniform(.040, .052); th = hand * 2 * math.pi * turns * t ** 1.12 + rng.uniform(0, 6.28); r = rad * sm(t, .0, .30) * (1 - .25 * t); C_ = X + (np.cos(th) - math.cos(th[0]))[:, None] * u * r[:, None] + (np.sin(th) - math.sin(th[0]))[:, None] * w * r[:, None]
    n_ = max(3, m // 26); sub = rng.normal(0, 1, (n_, 3)) * .0022; s = rng.integers(0, n_, m); a = rng.normal(0, .0011, (m, 3)) + sub[s]; spread = (2.6 * (1 - sm(t, 0, .22)) + .45 + .9 * t + .8 * sm(t, .8, 1.) * rng.uniform(.0, 1.6, (m, 1)))[..., None]; P = C_[None] + a[:, None] * spread + wob(rng, m, t, 4, .0007) * t[None, :, None]
    P += wob(rng, n_, t, 3, .0016)[s] * t[None, :, None]; cut = rng.uniform(.80, 1., m); tt = np.minimum(t[None] / 1, 1) * cut[:, None]; idx = tt * (k - 1); lo = np.clip(idx.astype(int), 0, k - 2); f = (idx - lo)[..., None]; P = np.take_along_axis(P, lo[..., None], 1) * (1 - f) + np.take_along_axis(P, lo[..., None] + 1, 1) * f; return P - P[:, :1].mean(0)
def baby(R, density=1.):
    "short fine hairs all along the hairline, the thing that catches the light"
    rng, root, skull = groom(R, .30 * density, 11); f = (root[:, 1] < -.03); root = root[f]; k = 10; t = np.linspace(0, 1, k); n = len(root); d = unit(root - C0); back = unit(G - root); s = rng.uniform(.010, .030, (n, 1, 1)); P = root[:, None] + (d[:, None] * (.35 * np.sin(t * 2.2))[None, :, None] + back[:, None] * (t ** 1.2)[None, :, None] * .9) * s + wob(rng, n, t, 3, .0011) * t[None, :, None]; return P

def sway_group():
    g = bpy.data.node_groups.new("sway", "GeometryNodeTree"); g.interface.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry"); g.interface.new_socket("Sway", in_out="INPUT", socket_type="NodeSocketVector"); g.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
    N_ = g.nodes.new; i, o = N_("NodeGroupInput"), N_("NodeGroupOutput"); sp = N_("GeometryNodeSplineParameter"); po = N_("GeometryNodeInputPosition"); sc = N_("ShaderNodeVectorMath"); sc.operation = "SCALE"; ro = N_("ShaderNodeVectorRotate"); ro.rotation_type = "EULER_XYZ"; se = N_("GeometryNodeSetPosition"); mr = N_("ShaderNodeMapRange"); mr.inputs[3].default_value = .15; mr.inputs[4].default_value = 1.35
    L = g.links.new; L(sp.outputs["Factor"], mr.inputs[0]); L(i.outputs["Sway"], sc.inputs[0]); L(mr.outputs[0], sc.inputs["Scale"]); L(po.outputs[0], ro.inputs["Vector"]); L(sc.outputs[0], ro.inputs["Rotation"]); L(ro.outputs[0], se.inputs["Position"]); L(i.outputs["Geometry"], se.inputs["Geometry"]); L(se.outputs[0], o.inputs[0]); return g

def carry(R, name="head-space"):
    "an empty that goes with the head; its children speak the resting head's coordinates"
    e = empty(name); e.parent = R.rig; e.parent_type = "BONE"; e.parent_bone = "DEF-Head"; b = R.rig.data.bones["DEF-Head"]; m = (b.matrix_local @ Matrix.Translation((0, b.length, 0))).inverted(); e.matrix_parent_inverse = Matrix(); e.matrix_basis = m; return e
def head_path(R, frames):
    "the head bone's matrix in the world on every half frame, from before the shot"
    s = bpy.context.scene; out = {}; W_ = R.rig.matrix_world
    for f in np.arange(min(frames) - 1, max(frames) + 1.01, .5): s.frame_set(int(math.floor(f)), subframe=float(f - math.floor(f))); out[float(f)] = A(W_ @ R.p["DEF-Head"].matrix @ R.rest["DEF-Head"].inverted())
    return out
def pendulum(M, p, ref, w, z):
    "small angles of a hanging lock in the head's own axes: it wants to hang down, lags and overshoots"
    fs = sorted(M); h = .5 / 24; g = lambda f: M[f][:3, :3].T @ A([0, 0, -1.]); pos = {f: M[f][:3, :3] @ p + M[f][:3, 3] for f in fs}; th = np.cross(ref, g(fs[0])); om = np.zeros(3); out = {}
    for i, f in enumerate(fs):
        a = A([0, 0, 0.]) if i in (0, len(fs) - 1) else (pos[fs[i + 1]] - 2 * pos[f] + pos[fs[i - 1]]) / h ** 2; pull = M[f][:3, :3].T @ (A([0, 0, -9.81]) - a); goal = np.cross(ref, pull / 9.81)
        for _ in range(8): om += (w * w * (goal - th) - 2 * z * w * om) * h / 8; th = th + om * h / 8
        out[f] = th.copy()
    return out
def inside(P, p):
    "the hair root nearest to p that has hair about it"
    r = P[:, 0]; d = np.sqrt(((r - A(p)) ** 2).sum(1)); I = np.argsort(d)[:900]; I = I[d[I] < d[I[0]] + .022]; back = r[I].mean(0); return r[I[((r[I] - (back * .75 + r[I[0]] * .25)) ** 2).sum(1).argmin()]]
def grow(R, v, frames, density=1.):
    if not v.on("hair"): return
    for n in ("hair_main", "hair_ponytail", "hairband"):
        if n in R.g: R.g[n].hide_render = True
    e = carry(R); m = hair_mat(v); PC = combed(R, density); hair_object("combed", PC, .000085, .000045, m, e, 2.); hair_object("knot", knot(density), .000080, .000045, m, e, 2.); hair_object("baby", baby(R, density), .000042, .000014, m, e)
    lo, hi = min(frames), max(frames); M = head_path(R, range(max(0, lo - 60) if len(frames) > 1 else lo, hi + 1)); ref = A(M[float(lo)][:3, :3]).T @ A([0, 0, -1.]) if False else REF; g = sway_group()
    for i, L_ in enumerate(LOCKS):
        L_ = (tuple(inside(PC, L_[0])),) + L_[1:]
        o = hair_object(f"lock{i}", lock(L_, ref, i, density=density), .000085, .000032, m, e, 2.); o.location = L_[0]; md = o.modifiers.new("sway", "NODES"); md.node_group = g; key = next(s.identifier for s in g.interface.items_tree if s.name == "Sway")
        th = pendulum(M, A(L_[0]), ref, 2 * math.pi * (1.75 - 3.2 * (L_[1] - .12)), .20); fs = sorted(th); 
        for c in range(3): curve_of(o, f'modifiers["sway"]["{key}"]', c, fs, [th[f][c] for f in fs])
REF = unit(A([.10, -.10, -1.]))
