"""A shot that to_palladion.py wrote (shot.json, shot.npz), drawn by Palladion.

    SHOT=<folder> UNIT=.1 LIGHTS=full tools/env python3 engine_shot.py --at 4.2 --preset master-1080p --out <dir>

UNIT: metres of the scene for one unit of the shot. LIGHTS: "full" (panels, sky, fill) or "none" (no lamp stated).
Words: P.* where the SDK has one; `palladion.core` for what it has not (lamps, a body turned by samples, exposure, opacity); each is
marked CORE below and is a line of notes/engine.md."""
import json, math, os, sys
from collections import defaultdict
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light                                      # CORE: neither has a P. name

E = os.environ.get
D, U, LIGHTS = E("SHOT", "shot3"), float(E("UNIT", ".1")), E("LIGHTS", "full")
J = json.load(open(f"{D}/shot.json")); Z = np.load(f"{D}/shot.npz"); FPS = J["fps"]; FIRST, LAST = J["frames"]; LENGTH = (LAST - FIRST + 1) / FPS
IMAGES = E("IMAGES", "0") == "1" and hasattr(P, "ImagePaint")
COPIES = E("COPIES", "0") == "1" and hasattr(P, "Copies")
t = X.time()


# ---------------------------------------------------------------- what the shot's data says, in the scene's words
def srgb(c):
    c = np.clip(np.asarray(c, float), 0, 1); return tuple(np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055))

def follow(values, per_frame):
    "a column of samples as values of the time"
    table = X.SampledTable(0, (len(values) - 1) / (per_frame * FPS), values); return [X.sampled(table, t, i) for i in range(table.dims)]

def at(m, v, n):
    "points and normals through a matrix, in scene units"
    m = np.asarray(m).reshape(4, 4); q = v @ m[:3, :3].T + m[:3, 3]; k = n @ np.linalg.inv(m[:3, :3]); return q * U, k / np.linalg.norm(k, axis=1)[:, None].clip(1e-12)

def turn(m):
    "the quaternion of a matrix"
    r = np.asarray(m).reshape(4, 4)[:3, :3]; r = r / np.linalg.norm(r, axis=0); w = [r[0, 0] - r[1, 1] - r[2, 2], r[1, 1] - r[0, 0] - r[2, 2], r[2, 2] - r[0, 0] - r[1, 1], np.trace(r)]; i = int(np.argmax(w)); s = 2 * math.sqrt(1 + w[i])
    if i == 3: return ((r[2, 1] - r[1, 2]) / s, (r[0, 2] - r[2, 0]) / s, (r[1, 0] - r[0, 1]) / s, s / 4)
    j, k = (i + 1) % 3, (i + 2) % 3; q = [0.] * 4; q[i] = s / 4; q[j] = (r[i, j] + r[j, i]) / s; q[k] = (r[i, k] + r[k, i]) / s; q[3] = (r[k, j] - r[j, k]) / s; return tuple(q)


# ---------------------------------------------------------------- the parts
MAPS = {k: {w: P.ImagePaint(f"{D}/maps/{k}_{w}.png", spread="repeat") for w in ("normal", "color") if os.path.exists(f"{D}/maps/{k}_{w}.png")} for k in J["materials"]} if IMAGES else {}
def surface(name, material, v, n, f, uv=None):
    m = J["materials"][material]; maps = dict(MAPS.get(material, {})) if uv is not None else {}
    mesh = P.Mesh(v, f, normals=n, color=maps.pop("color", srgb(m["color"])), metalness=m["metalness"], roughness=m["roughness"], double_sided=m["opacity"] < 1, key=name, **(dict(uvs=uv, **maps) if uv is not None else {}))
    if m["opacity"] < 1: mesh.node.opacity = m["opacity"]                    # CORE: P.Mesh has no opacity=
    return mesh

parts, small = defaultdict(list), defaultdict(list)                         # by the thing they move with
for p in J["parts"]:
    v, n, f = (Z[f"{p['mesh']}.{k}"] for k in "vnf")
    if J["meshes"][p["mesh"]]["deforms"]: continue
    if "copies" in p and COPIES:
        A = Z[f"{p['name']}@{p['material']}.at"].reshape(-1, 4, 4); size = np.linalg.norm(A[:, :3, :3], axis=1)
        parts[p["node"]].append(P.Copies(surface(p["name"] + ".one", p["material"], v * U, n, f), P.Rows(place=A[:, :3, 3] * U, size=size, turn=np.array([turn(a) for a in A]))))
    elif "copies" in p:                                                       # no word for many of one thing here: all in one mesh
        for m in Z[f"{p['name']}@{p['material']}.at"]: small[p["node"], p["material"]].append((*at(m, v, n), f))
    elif MAPS.get(p["material"]):                                           # its flat top carries the picture, laid over it from above by its own x and y
        top = (n[f][:, :, 2] > .98).all(1); scale = J["materials"][p["material"]]["images"][0]["scale"][0]
        for word, k in (("", top), (".sides", ~top)):
            if k.any(): use, g = np.unique(f[k], return_inverse=True); parts[p["node"]].append(surface(p["name"].replace("/", "_") + word, p["material"], *at(p["at"], v[use], n[use]), g.reshape(-1, 3), v[use][:, :2] * scale if not word else None))
    else: parts[p["node"]].append(surface(p["name"].replace("/", "_"), p["material"], *at(p["at"], v, n), f))
for (node, material), L in small.items():
    first = np.cumsum([0] + [len(v) for v, _, _ in L]); parts[node].append(surface(f"small.{node}.{material}", material, np.vstack([v for v, _, _ in L]), np.vstack([n for _, n, _ in L]), np.vstack([f + o for (_, _, f), o in zip(L, first)])))

scene = P.Scene(fps=FPS, background="#000000", camera=P.Camera(near=1 * U, far=500 * U))
groups = {}
def body(name):
    "a thing that moves: a group whose place and turn follow the samples"
    if name in groups: return groups[name]
    N = J["nodes"][name]; g = groups[name] = Group(*(m.node for m in parts[name]), key=f"body.{name}")            # CORE: a P.Group can't be turned by a value
    q = follow(Z[N["table"]], N["per_frame"]) if N["table"] else N["still"]
    g.translation, g.rotation, g.scale = tuple(U * c for c in q[:3]), tuple(q[3:7]), tuple(q[7:10])
    if N["parent"]: parent = body(N["parent"]); parent.add(g) if hasattr(parent, "add") else parent.children.append(g)
    else: scene.add(P.Mobject(g))
    return g
for name in J["nodes"]: body(name)
scene.add(*parts[None])


# ---------------------------------------------------------------- what bends: the balance spring, said as a formula, since no mesh from data can bend
def hairspring():
    q = Z["node.balance"]; per = J["nodes"]["balance"]["per_frame"]; b = np.unwrap(2 * np.arctan2(q[:, 5], q[:, 6]) * 1.0)
    turned = P.ValueTracker(0); turned.set_value(follow(b[:, None], per)[0]); b = turned.value
    TURNS, R0, Z0, Z1, W, T = 9, 4.1, 9.2, 18.8, .55, .09; ALL = TURNS * 2 * math.pi
    def spring(u, v):                                                       # u along the steel, v round its edge
        a = u * ALL + (1 - u) * b; r = R0 * ALL / (ALL - b); e = X.minimum(X.minimum(u, 1 - u) * TURNS / .75, 1); r = .75 + (r - .75) * (e * e * (3 - 2 * e))
        c, s = X.cos(v), X.sin(v); k = (abs(c) ** 6 + abs(s) ** 6) ** (-1 / 6)                       # a rounded rectangle
        r = r + T / 2 * k * c; return (U * (9.8 + r * X.cos(a)), U * r * X.sin(a), U * (3.6 + Z0 + (Z1 - Z0) * u + W / 2 * k * s))
    m = J["materials"]["blue"]; return P.ParametricSurface(spring, u_range=(0, 1), v_range=(0, 2 * math.pi), resolution=(int(E("SPRING", "576")), 24), color=srgb(m["color"]), metalness=m["metalness"], roughness=m["roughness"], key="hairspring")
if "node.balance" in Z and E("SPRING", "576") != "0": scene.add(hairspring())


# ---------------------------------------------------------------- the camera, from where it stood at each sample
def camera():
    c = Z["camera.table"]; per = J["camera"]["per_frame"]; q = c[:, 3:7]; x, y, z, w = q.T; back = np.stack([2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)], 1); far = c[:, 8]
    look = (c[:, :3] - back * far[:, None]) * U; azimuth = np.unwrap(np.arctan2(back[:, 1], back[:, 0])); elevation = np.arcsin(back[:, 2])
    k = follow(np.column_stack([look, far * U, azimuth, elevation, c[:, 7]]), per); scene.camera.set(look_at=tuple(k[:3]), distance=k[3], azimuth=k[4], elevation=k[5], fov=k[6])
    scene.camera.node.exposure = -math.log2(1.2) - float(E("STOPS", "0"))                                       # CORE: no word for exposure
camera()


# ---------------------------------------------------------------- the lamps
def lamp(L):
    if L["kind"] not in ("rectangle", "disc"): raise SystemExit(f"{L['name']}: no {L['kind']} lamp here yet")
    s = Light(kind="rectangle", size=tuple(a * U for a in L["size"]), color=tuple(L["color"]), casts_shadows=True, key=L["name"]); m = np.reshape(L["at"], (4, 4)); s.translation, s.rotation, s.power = tuple(m[:3, 3] * U), turn(m), L["lumens"] * U * U; return s
def panes(lamps, most):
    "the engine holds 9 lamps that cast a shadow: rows of one window's panes are joined, two by two, until they fit"
    while len(lamps) > most:
        by = defaultdict(list)
        for L in lamps: by[L["name"].rstrip("0123456789")].append(L)
        k = max(by, key=lambda n: len(by[n])); m = np.reshape(by[k][0]["at"], (4, 4)); xy = [(round(float((np.reshape(L["at"], (4, 4))[:3, 3] - m[:3, 3]) @ m[:3, 0]), 3), round(float((np.reshape(L["at"], (4, 4))[:3, 3] - m[:3, 3]) @ m[:3, 1]), 3)) for L in by[k]]
        ys = sorted({y for _, y in xy}); cols = defaultdict(dict); out = [L for n, q in by.items() if n != k for L in q]
        if len(ys) < 2: raise SystemExit(f"{len(lamps)} lamps, and no rows to join")
        for (x, y), L in zip(xy, by[k]): cols[x][ys.index(y)] = L
        for x, col in cols.items():
            for i in range(0, len(ys), 2):
                a, b = col[i], col.get(i + 1); ma = np.reshape(a["at"], (4, 4)).copy()
                if b is None: out.append(a); continue
                mb = np.reshape(b["at"], (4, 4)); gap = np.linalg.norm(mb[:3, 3] - ma[:3, 3]); ma[:3, 3] = (ma[:3, 3] + mb[:3, 3]) / 2; out.append(dict(a, at=ma.ravel().tolist(), size=[a["size"][0], gap + (a["size"][1] + b["size"][1]) / 2], lumens=a["lumens"] + b["lumens"]))
        print(f"{len(lamps)} lamps -> {len(out)}"); lamps = out
    return lamps
if LIGHTS == "full":
    lights = [lamp(L) for L in panes(J["lamps"], int(E("LAMPS", "9")))]; w = J["world"]; sky = Light(kind="sky", color=tuple(w["over"]), horizon=tuple(w["horizon"]), ground=tuple(w["ground"]), key="sky"); sky.illuminance = math.pi      # a radiance of `color`
    if E("SKY", "1") == "1": lights.append(sky)
    if E("FILL", "1") == "1": lights.append(Light(kind="fill", key="fill"))
    elif E("FILL") != "0": r, g, b, i = map(float, E("FILL").split(",")); f = Light(kind="fill", color=(r, g, b), key="fill"); f.illuminance = i; lights.append(f)
    scene.add(*(P.Mobject(l) for l in lights))
if LIGHTS == "suns":                                                        # an engine without panels: a sun for each, as bright where the camera looks; the window's panes are one
    here = (Z["camera.table"][:, :3] - np.stack([2 * (q[0] * q[2] + q[3] * q[1]) for q in [Z["camera.table"][:, 3:7].T]] + [2 * (q[1] * q[2] - q[3] * q[0]) for q in [Z["camera.table"][:, 3:7].T]] + [1 - 2 * (q[0] ** 2 + q[1] ** 2) for q in [Z["camera.table"][:, 3:7].T]], 1) * Z["camera.table"][:, 8:9]).mean(0); suns = defaultdict(list)
    for L in J["lamps"]:
        m = np.reshape(L["at"], (4, 4)); d = here - m[:3, 3]; r = np.linalg.norm(d); d = d / r; suns["".join(c for c in L["name"] if not c.isdigit())].append((L["radiance"] * L["size"][0] * L["size"][1] * max(-m[:3, 2] @ d, 0) / r ** 2, d, L["color"]))
    for name, k in suns.items():
        lux = sum(e for e, _, _ in k); d = sum(e * d for e, d, _ in k); s = Light(kind="directional", color=tuple(k[0][2]), casts_shadows=True, key=name); s.illuminance = lux; scene.add(P.Mobject(s.aim(tuple(d / np.linalg.norm(d))))); print(name, "sun", round(lux, 2), "lux")
    w = J["world"]; c = np.mean([w["over"], w["horizon"], w["ground"]], 0); s = Light(kind="environment", color=tuple(c / c.max()), key="around"); s.illuminance = math.pi * c.max() * float(E("AROUND", "1")); scene.add(*[P.Mobject(s)] * (E("AROUND") != "0"))
scene.wait(LENGTH)
if __name__ == "__main__":
    print(f"{sum(len(v) for v in parts.values())} meshes, {len(J['nodes'])} moving bodies, {LENGTH:.2f} s"); P.run(scene)
