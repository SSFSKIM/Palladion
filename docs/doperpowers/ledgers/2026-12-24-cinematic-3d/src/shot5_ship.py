"""The storm's ship, as a painter takes it: the same model (Poly Haven dutch_ship_large_01) and the same ride over the same sea (shot1_sea calm), wrapped, nothing of theirs edited.
Changed for the painting: every rope of the model is taken out (978 pieces, one pixel wide at this distance, a grey fuzz) and about 60 lines are drawn instead;
the two reefed sails and the furled ones give way to six full ones with a designed belly, patched where the storm tore them; the hull is cut at the water."""
import math, os
import numpy as np
import bpy, kit
import shot1_ship as SH, shot1_sea as S1
from shot5_world import raw, give, two
F = np.float32; A = np.asarray; WL = SH.WL
START, COURSE, SPEED = (34.4, 160.8), math.radians(-36), 3.6
BRACE = math.radians(20)

SAILS = dict(main=(1.6, 12.8, 6.7, 7.9, 9.2, 1.9), maintop=(1.6, 22.7, 13.8, 5.4, 7.6, 1.6), fore=(-9.9, 9.35, 4.9, 6.9, 7.6, 1.5), foretop=(-9.9, 19.0, 10.4, 5.2, 6.6, 1.4))
def brace(P, y0, a): c, s = math.cos(a), math.sin(a); x, y = P[..., 0] + 0, P[..., 1] - y0; return np.stack([c * x - s * y, s * x + c * y + y0, P[..., 2]], -1)
def sail(k, t, moving=True, n=(25, 21)):
    "a square sail: head, foot, width, belly; the wind is aft, so it swells toward the bow (-y); the foot is arched, the leeches hollow; it breathes"
    y0, z1, z0, w1, w0, b = SAILS[k]; U, V = np.meshgrid(np.linspace(-1, 1, n[0]), np.linspace(0, 1, n[1])); br = 1 + (.07 * math.sin(t * 1.1 + z1) + .03 * math.sin(t * 2.3 + 2 * z1) if moving else 0); w = (w1 + (w0 - w1) * V - .5 * np.sin(np.pi * V)) / 2
    bel = b * br * np.sin(np.pi * np.clip(.06 + .80 * V, 0, 1)) ** .8 * (1 - .75 * U * U * (1 - .3 * V)); lift = .85 * (1 - U * U) * V ** 6 * (z1 - z0) * .16; P = np.stack([U * w, y0 - .35 - bel, z1 + (z0 - z1) * V + lift], -1); return brace(P, y0, BRACE), U, V
def lateen(t, moving=True, n=17):
    "the mizzen's three-cornered sail under its long yard"
    a, b, c = A([-.35, 5.0, 10.3]), A([-.2, 12.7, 20.7]), A([-.9, 14.2, 11.2]); U, V = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, n)); P = (a + (b - a) * U[..., None]) * (1 - V[..., None]) + V[..., None] * (c + (a - c) * .0 + (1 - U[..., None]) * 0); br = 1 + (.1 * math.sin(t * .9 + 2) if moving else 0)
    P[..., 0] -= 1.0 * br * np.sin(np.pi * U) * np.sin(np.pi * np.clip(V * .9 + .05, 0, 1)) * (1 - V * .3); return P, U * 2 - 1, V

class PaintShip:
    def __init__(s, v, M, frames):
        s.v, s.moving = v, v.on("life"); SH.BRACE = BRACE; sea = S1.Sea(calm=True); s.ride = SH.Ride(sea, start=START, course=COURSE, speed=SPEED, heel=.012, seconds=8.); s.photo = v.spec.get("photo"); s.root = kit.empty("ship"); s.hull = kit.empty("ship-frame", (0, 0, -WL), s.root)
        kit.animate(s.root, lambda f: s.pose(f), frames); _, obs = kit.library("dutch_ship_large_01", parent=s.hull); s.obs = {}
        for o in obs:
            k = "hull" if "hull" in o.name else "sails" if "sails" in o.name else "rig"; s.obs[k] = o; me = o.data
            if k == "sails": bpy.data.objects.remove(o); continue
            co = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", co); P = co.reshape(-1, 3)
            if k == "rig": s._no_ropes(o); me = o.data; co = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", co); P = SH.braced(co.reshape(-1, 3)); me.vertices.foreach_set("co", P.astype(F).ravel()); me.update()
            else: s._cut(o, WL - .35)
            if not s.photo:
                me = o.data; im = next(n.image for m in me.materials for n in m.node_tree.nodes if n.type == "TEX_IMAGE" and n.outputs[0].links and "diff" in n.image.name.lower()); me.materials.clear()
                import shot5; me.materials.append(shot5.Plain(k, {"hull": 9, "rig": 10}[k], False, im).m); n = len(me.vertices); fl = np.tile(A([.05, 1., 0]), (n, 1)) if k == "hull" else np.tile(A([.02, .02, 1.]), (n, 1)); give(me, fl, np.zeros((n, 3)))
        s.sail = {}
        for i, k in enumerate(list(SAILS) + ["mizzen"]):
            P, U, V = s._P(k, 0.); r, c, _ = P.shape; j = np.arange(r * c).reshape(r, c); q = np.stack([j[:-1, :-1], j[:-1, 1:], j[1:, 1:], j[1:, :-1]], -1).reshape(-1, 4); dn = np.gradient(P, axis=0); dn /= np.linalg.norm(dn, axis=-1, keepdims=True) + 1e-9; s.sail[k] = raw("sail-" + k, P.reshape(-1, 3), q, M["sail"], dn.reshape(-1, 3), np.stack([U, V, U * 0 + (i + .5) / 6], -1).reshape(-1, 3), True, s.hull)
        U, V = np.meshgrid(np.linspace(0, 1, 26), np.linspace(-1, 1, 5)); s.pU, s.pV = U, V; s.pen = []
        for i, (at, L, h) in enumerate([((0, 1.0, 29.7), 6.2, .75), ((0, 13.9, 14.3), 3.4, .95), ((0, -10.4, 24.4), 3.2, .4)]): P = s._pen(0., at, L, h); j = np.arange(U.size).reshape(U.shape); q = np.stack([j[:-1, :-1], j[:-1, 1:], j[1:, 1:], j[1:, :-1]], -1).reshape(-1, 4); s.pen.append((raw(f"pennant{i}", P.reshape(-1, 3), q, M["pennant"], np.tile(A([0, -1., 0]), (U.size, 1)), np.stack([U, V, U * 0 + (.2, .8, .5)[i]], -1).reshape(-1, 3), True, s.hull), at, L, h))
        P, Q, D = [], [], []                                                     # lit windows of the stern cabin, port and starboard
        for sd in (-1, 1):
            for y in (8.2, 9.5, 10.8): n = len(P); x = sd * 3.05; P += [(x, y, 5.6), (x, y + .75, 5.7), (x, y + .75, 6.6), (x, y, 6.5)]; D += [(0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]; Q.append((n, n + 1, n + 2, n + 3))
        raw("cabin", P, Q, M["window"], [(0, 0, 1)] * len(P), D, False, s.hull); s._crew(M)
    def pose(s, f): t = two(s.v, f); c, e = s.ride.pose(t); return {"loc": tuple(c), "quat": s.ride.quat(t)}
    def matrix(s, f):
        "ship's frame to the world, 3 x 4"
        c, R = s.ride.matrix(two(s.v, f)); return np.concatenate([R, (c - R @ A([0, 0, WL]))[:, None]], 1)
    def _P(s, k, t): return lateen(t, s.moving) if k == "mizzen" else sail(k, t, s.moving)
    def _pen(s, t, at, L, h):
        U, V = s.pU, s.pV; ph = U * L / 1.6 * 6.283 - t * 5.2; off = (.05 + .30 * U) * np.sin(ph) * .8; return A(at, float) + np.stack([off - 1.2 * U * L * .35, -U * L * .86, V * h / 2 * (1 - .75 * U) - .10 * U * U * L + .12 * np.sin(ph * .7 + 1) * U], -1)
    def at_frame(s, f):
        t = two(s.v, f)
        for k, o in s.sail.items(): P, _, _ = s._P(k, t); o.data.vertices.foreach_set("co", P.astype(F).ravel()); o.data.update()
        for o, at, L, h in s.pen: o.data.vertices.foreach_set("co", s._pen(t if s.moving else .4, at, L, h).astype(F).ravel()); o.data.update()
    def _pieces(s, me):
        e = np.empty(len(me.edges) * 2, np.int32); me.edges.foreach_get("vertices", e); e = e.reshape(-1, 2); lab = np.arange(len(me.vertices))
        while True:
            a = np.minimum(lab[e[:, 0]], lab[e[:, 1]]); n = lab.copy(); np.minimum.at(n, e[:, 0], a); np.minimum.at(n, e[:, 1], a); n = n[n]
            if (n == lab).all(): return lab
            lab = n
    def _no_ropes(s, o):
        "keep what is as thick as a spar, drop ropes, ratlines and blocks: decided by the pieces' own measure (volume over length)"
        import bmesh; me = o.data; lab = s._pieces(me); P = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", P); P = P.reshape(-1, 3).astype(float); drop = np.zeros(len(P), bool); order = np.argsort(lab, kind="stable"); cutp = np.flatnonzero(np.diff(lab[order])) + 1
        for g in np.split(order, cutp):
            q = P[g] - P[g].mean(0); _, sv, W = np.linalg.svd(q, full_matrices=False) if len(g) < 3000 else (0, [9, 9, 9], 0); L = np.ptp(q @ W[0]) if len(g) < 3000 else 9
            across = np.hypot(np.ptp(q @ W[1]), np.ptp(q @ W[2])) if len(g) < 3000 else 9
            if P[g, 1].mean() < -18.5 or across < .13 or L < 1.7 or (across > .9 and len(g) in (522, 246, 267, 116, 62)): drop[g] = True
            if len(g) in (522, 246, 267, 116, 62, 4): drop[g] = True
        if s.photo: return
        bm = bmesh.new(); bm.from_mesh(me); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[bm.verts[i] for i in np.flatnonzero(drop)], context="VERTS"); bm.to_mesh(me); bm.free(); print("rig: kept", int((~drop).sum()), "of", len(drop))
    def _cut(s, o, z):
        import bmesh; bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=(0, 0, z), plane_no=(0, 0, 1), clear_inner=True); bm.to_mesh(o.data); bm.free()
    def _crew(s, M):
        "six people in one brush mark each: a body, a head; one at the bow points"
        for i, (x, y, z, h) in enumerate([(.4, -11.6, 5.9, 1.75), (-1.1, -10.6, 5.7, 1.7), (-1.6, -1.5, 5.0, 1.7), (.9, 6.4, 7.3, 1.7), (-.8, 11.0, 9.1, 1.75), (.9, 11.6, 9.2, 1.7)]):
            kit.lathe(f"man{i}", [(0, 0), (.24, 0), (.27, .9), (.30, 1.25), (.16, 1.42), (.13, 1.5), (.17, 1.62), (.12, h), (0, h + .04)], 8, M["crew"], s.hull, (x, y, z))
        kit.tube("point", [(.4, -11.6, 7.25), (-.2, -12.4, 7.55)], .07, M["crew"], s.hull, 1)
    def lines(s):
        "the drawn rigging, ship's frame: shrouds as fans, stays, sheets, braces. (n, 6) ends and widths in metres"
        L = []; add = lambda a, b, w=.07: L.append((*a, *b, w)); B = lambda p, y0: tuple(brace(A([p], float), y0, BRACE)[0])
        for y, z, top, xs in ((1.2, 5.6, 16.3, 3.3), (-9.9, 5.2, 13.0, 2.9), (8.6, 8.8, 17.2, 2.0)):
            for sd in (-1, 1):
                for j in range(5): add((sd * xs, y + .4 + j * .75, z), (sd * .12, y, top - .1 * j), .06)
                if y < 8:
                    for q in (.22, .40, .58, .74): add((sd * (xs + (.12 - xs) * q), y + .4 * (1 - q), z + (top - z) * q), (sd * (xs + (.12 - xs) * q), y + 3.4 * (1 - q), z + (top - z) * q), .035)
        for a, b in (((0, 1., 29.), (0, -10.2, 20.2)), ((0, .9, 24.6), (0, -9.9, 13.2)), ((0, .6, 16.5), (0, -9.7, 7.2)), ((0, -10.4, 24.), (0, -20.2, 8.0)), ((0, -10.3, 19.4), (0, -17.5, 7.2)), ((0, 8.4, 20.8), (0, 1.3, 15.5)), ((-.2, 12.7, 20.7), (0, 13.6, 11.0))): add(a, b, .07)
        for y0, z1, z2, x1, x2 in ((1.6, 13., 22.9, 4.1, 3.0), (-9.9, 9.4, 19.2, 3.6, 3.)):
            for sd in (-1, 1):
                add(B((sd * x1, y0, z1), y0), (0, y0, z1 + 3.2), .045); add(B((sd * x2, y0, z2), y0), (0, y0, z2 + 1.4), .045); add(B((sd * x1, y0, z1), y0), (sd * 2.6, y0 + 7.5, z1 - 5.), .045); add(B((sd * x2, y0, z2), y0), (0, y0 + 8.6, z1 + 4.), .045)
        return {"seg": A(L, F)}
