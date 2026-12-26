import bpy, sys, os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit
kit.reset(1, 24); _, obs = kit.library("dutch_ship_large_01")
for o in obs:
    me = o.data; M = np.array(o.matrix_basis); co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", co); P = co.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]
    print("OBJ", o.name, len(me.polygons), P.min(0).round(1), P.max(0).round(1), [m.name for m in me.materials])
    # connected pieces
    e = np.empty(len(me.edges) * 2, np.int32); me.edges.foreach_get("vertices", e); e = e.reshape(-1, 2); lab = np.arange(len(P))
    while True:
        a = np.minimum(lab[e[:, 0]], lab[e[:, 1]]); n = lab.copy(); np.minimum.at(n, e[:, 0], a); np.minimum.at(n, e[:, 1], a); n = n[n]
        if (n == lab).all(): break
        lab = n
    u, inv, cnt = np.unique(lab, return_inverse=True, return_counts=True); print("PIECES", len(u))
    lo = np.full((len(u), 3), 1e9); hi = -lo; np.minimum.at(lo, inv, P); np.maximum.at(hi, inv, P); s = hi - lo
    if "hull" in o.name: continue
    for i in np.argsort(-s.max(1))[:70 if "sails" not in o.name else 40]: print(cnt[i], lo[i].round(2), hi[i].round(2))
