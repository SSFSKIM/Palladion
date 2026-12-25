"""A frame's solids, lamps and camera for lens.cpp: from the clock's data (to_palladion.py's shot.json and shot.npz), or from
study 9's file of moments and a list of lamps.

    python world.py clock SHOT_DIR FRAME OUT [STEPS]
    python world.py moments FILE LAMPS.json OUT
    python world.py stage STAGE_DIR FRAME OUT [FOCUS FAR_PX [LAMP]]
    python world.py leaves OUT                    (or `lights`: scenes made up here)

The file: 16 words, then materials, lamps, camera a step, draws, matrices a step and draw, meshes; see `write`."""
import json, math, struct, sys
import numpy as np

MAGIC = 0x534E454C


def write(path, *, size, materials, lamps, sky, cameras, draws, poses, meshes, exposure):
    """materials: (base 3, metal, emission 3, roughness). lamps: (centre 3, half u 3, half v 3, radiance 3), or a sun (towards 3,
    0 0 0, radius 0 0, illuminance 3). cameras [steps]: (eye 3, right 3, up 3, ahead 3, tan of half the height's angle, focus,
    radius of the lens, near). draws: (mesh, material, flags: 1 both sides). poses [steps][draws]: 3 x 4. meshes: v [n, 6], i [m, 3]."""
    steps = len(cameras)
    with open(path, "wb") as f:
        f.write(struct.pack("<16I", MAGIC, 1, size[0], size[1], steps, len(materials), len(lamps), len(draws), len(meshes), *([0] * 7)))
        f.write(np.array([*np.ravel(sky), exposure, 0, 0], np.float32).tobytes())                       # over, horizon, ground: 9 + 3
        f.write(np.asarray(materials, np.float32).reshape(-1, 8).tobytes())
        f.write(np.asarray(lamps, np.float32).reshape(-1, 12).tobytes())
        f.write(np.asarray(cameras, np.float32).reshape(steps, 16).tobytes())
        f.write(np.asarray(draws, np.uint32).reshape(-1, 3).tobytes())
        f.write(np.asarray(poses, np.float32).reshape(steps * len(draws), 12).tobytes())
        for v, i in meshes:
            f.write(struct.pack("<2I", len(v), i.size)); f.write(v.astype(np.float32).tobytes()); f.write(i.astype(np.uint32).tobytes())


def rot(q):
    x, y, z, w = np.asarray(q, float) / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def sampled(table, at):
    """A row of samples at a place between them; quaternions (columns 3 to 6) take the short way."""
    i = min(int(at), len(table) - 2); f = at - i; a, b = table[i].copy(), table[i + 1].copy()
    if a[3:7] @ b[3:7] < 0: b[3:7] *= -1
    return a * (1 - f) + b * f


def clock(folder, frame, out, steps=33):
    J, Z = json.load(open(f"{folder}/shot.json")), np.load(f"{folder}/shot.npz")
    names = list(J["materials"]); materials = [(*J["materials"][n]["color"], J["materials"][n]["metalness"], *J["materials"][n]["emission"], J["materials"][n]["roughness"]) for n in names]
    meshes, number, draws, own, node = [], {}, [], [], []
    def mesh(key, v, n, f):
        if key not in number: number[key] = len(meshes); meshes.append((np.hstack([v, n]), f))
        return number[key]
    for p in J["parts"]:
        if J["meshes"][p["mesh"]]["deforms"] and "node.balance" not in Z: continue
        if J["meshes"][p["mesh"]]["deforms"]: continue
        k = mesh(p["mesh"], *(Z[f"{p['mesh']}.{c}"] for c in "vnf"))
        ats = Z[f"{p['name']}@{p['material']}.at"].reshape(-1, 4, 4) if "copies" in p else [np.reshape(p["at"], (4, 4))]
        if "copies" in p and len(ats) > 400:                                                            # dust: one mesh for all
            v, n, f = (Z[f"{p['mesh']}.{c}"] for c in "vnf"); V, F, o = [], [], 0
            for m in ats:
                q = n @ np.linalg.inv(m[:3, :3]); V.append(np.hstack([v @ m[:3, :3].T + m[:3, 3], q / np.linalg.norm(q, axis=1)[:, None].clip(1e-12)])); F.append(f + o); o += len(v)
            k, ats = len(meshes), [np.eye(4)]; meshes.append((np.vstack(V), np.vstack(F)))
        for m in ats: draws.append((k, names.index(p["material"]), 1)); own.append(np.asarray(m, float)); node.append(p["node"])
    def pose(name, at):
        if name is None: return np.eye(4)
        N = J["nodes"][name]; r = sampled(Z[N["table"]], at * N["per_frame"]); m = np.eye(4); m[:3, :3] = rot(r[3:7]) * r[7:10]; m[:3, 3] = r[:3]
        return pose(N["parent"], at) @ m
    ats = [frame + .5 * s / (steps - 1) for s in range(steps)]                                          # open for half the frame
    b = 2 * math.atan2(*sampled(Z["node.balance"], ats[steps // 2] * 8)[5:7])                           # the hairspring, as it stands in the middle
    turns = np.unwrap(2 * np.arctan2(Z["node.balance"][:, 5], Z["node.balance"][:, 6])); b = float(np.interp(ats[steps // 2] * 8, range(len(turns)), turns))
    u, v = np.meshgrid(np.linspace(0, 1, 1153), np.linspace(0, 2 * np.pi, 33), indexing="ij"); ALL = 18 * np.pi; a = u * ALL + (1 - u) * b
    e = np.clip(np.minimum(u, 1 - u) * 9 / .75, 0, 1); r = .75 + (4.1 * ALL / (ALL - b) - .75) * e * e * (3 - 2 * e); k = (abs(np.cos(v)) ** 6 + abs(np.sin(v)) ** 6) ** (-1 / 6); r = r + .045 * k * np.cos(v)
    P = np.stack([9.8 + r * np.cos(a), r * np.sin(a), 3.6 + 9.2 + 9.6 * u + .275 * k * np.sin(v)], -1); du, dv = np.gradient(P, axis=0), np.gradient(P, axis=1); n = np.cross(du, dv); n /= np.linalg.norm(n, axis=-1)[..., None].clip(1e-12)
    I = np.arange(u.size).reshape(u.shape); q = np.stack([I[:-1, :-1], I[1:, :-1], I[1:, 1:], I[:-1, :-1], I[1:, 1:], I[:-1, 1:]], -1).reshape(-1, 3)
    draws.append((mesh("hairspring", P.reshape(-1, 3), n.reshape(-1, 3), q), names.index("blue"), 1)); own.append(np.eye(4)); node.append(None)
    poses = []
    for at in ats:
        now = {n: pose(n, at) for n in set(node)}; poses.append([(now[node[d]] @ own[d])[:3] for d in range(len(draws))])
    cameras = []
    for at in ats:
        c = sampled(Z["camera.table"], at * J["camera"]["per_frame"]); R = rot(c[3:7])
        cameras.append((*c[:3], *R[:, 0], *R[:, 1], *-R[:, 2], math.tan(c[7] / 2), c[8], c[9], 1.))
    lamps = []
    for L in J["lamps"]:
        m = np.reshape(L["at"], (4, 4)); lamps.append((*m[:3, 3], *(m[:3, 0] * L["size"][0] / 2), *(m[:3, 1] * L["size"][1] / 2), *(np.array(L["color"]) * L["radiance"])))
    w = J["world"]; write(out, size=J["size"], materials=materials, lamps=lamps, sky=[w["over"], w["horizon"], w["ground"]], cameras=cameras, draws=draws, poses=poses, meshes=meshes, exposure=1 / 1.2)
    print(f"{len(draws)} draws, {len(meshes)} meshes, {sum(len(i) for _, i in meshes)} triangles, focus {cameras[0][13]:.2f}, lens {cameras[0][14]:.3f}, tan {cameras[0][12]:.4f}")


def moments(path, out, *, lamps=None, sky=((.05,) * 3,) * 3, focus, radius, exposure=1.):
    """From study 9's file of a frame's moments (moments.cpp; 64 steps of 65). focus: distance along the axis; radius of the lens; without `lamps` its suns are taken."""
    b = open(path, "rb").read(); h = np.frombuffer(b, np.uint32, 16); at = 64; W, H, steps, nr, nd, nm = map(int, (h[2], h[3], h[4], h[5], h[6], h[7])); nmat = int(h[10])
    def get(n, kind=np.float32):
        nonlocal at
        v = np.frombuffer(b, kind, n, at); at += 4 * n; return v
    S, C = get(steps * 88).reshape(steps, 88), get(steps * 16).reshape(steps, 16); get(steps * 2); R = get(nr * 60).reshape(nr, 60); D = get(nd * 4, np.uint32).reshape(nd, 4); M = get(nmat * 12).reshape(nmat, 12); meshes = []
    for _ in range(nm):
        n = get(2, np.uint32); bends, each = int(n[0]) >> 31, int(n[0]) & 0x7fffffff; v = get(each * (steps if bends else 1) * 6).reshape(-1, each, 6)[steps // 2 if bends else 0]; meshes.append((v.copy(), get(int(n[1]), np.uint32).reshape(-1, 3).copy()))
    keep = [d for d in D if not d[2] & 1]; materials, draws = [], []
    for d in keep:
        r = R[d[0]]; meta = r[56:60].view(np.uint32); base, emission, params = r[44:48], r[48:52], r[52:56]
        colour = R[int(meta[3])].reshape(-1, 4)[0, :3] if meta[3] else base[:3]                          # a colour by place: its first
        shown = bool(meta[0] & 2); materials.append((*((0, 0, 0) if shown else colour), params[0], *(colour if shown else emission[:3]), emission[3])); draws.append((d[1], len(materials) - 1, 1))
    poses = [[M[d[3] + (s if d[2] & 4 else 0)].reshape(3, 4) for d in keep] for s in range(steps)]; cameras = []
    for c in C:                                                                                          # origin, perspective, ahead (of the upper left pixel), width, across, height, down, pixel
        a, x, y = c[4:7], c[8:11], c[12:15]; middle = a + x * W / 2 + y * H / 2; ahead = middle / np.linalg.norm(middle); right, up = x / np.linalg.norm(x), -y / np.linalg.norm(y)
        cameras.append((*c[:3], *right, *up, *ahead, np.linalg.norm(y) * H / 2 / (middle @ ahead), focus, radius, .05))
    cameras.append(tuple(2 * np.array(cameras[-1]) - np.array(cameras[-2]))); poses.append(poses[-1])      # the closing instant, which the file leaves out
    if lamps is None: n = int(h[9]); s = S[0]; lamps = [(*s[12 + 4 * k:15 + 4 * k], 0, 0, 0, math.radians(.27), 0, 0, *(s[44 + 4 * k:47 + 4 * k])) for k in range(n)]
    write(out, size=(W, H), materials=materials, lamps=lamps, sky=sky, cameras=cameras, draws=draws, poses=poses, meshes=meshes, exposure=exposure)
    print(f"{len(draws)} draws, {sum(len(i) for _, i in meshes)} triangles, focus {focus}, lens {radius}, tan {cameras[0][12]:.4f}, eye {np.round(cameras[0][:3], 2)}, ahead {np.round(cameras[0][9:12], 3)}")


def stage(folder, frame, out, focus=0, far=0, lamp=None, mid=4, size=(960, 540)):
    """A frame of C12-film-light's stage (spikes/film-light/stage.md): its shapes, what they are made of as far as mirroring goes, its panels of light, and the camera and the poses, for a view that is there already, made at moment `mid`; or, with a lens of my own (focused at `focus`, `far` px the disc of what is endlessly far), for exact pictures here; `lamp`: a panel of 1.6 x 1.6 that shines down from there, x, y, z and its radiance."""
    m = dict(l.split(" ", 1) for l in open(f"{folder}/meta.txt").read().splitlines() if l and not l.startswith("body ")); first, M, N, L = (int(m[k]) for k in ("first", "moments", "bodies", "lamps")); at = (frame - first) * M
    P = np.fromfile(f"{folder}/poses.bin", np.float32).reshape(-1, N, 3, 4)[at:at + M]; C = np.fromfile(f"{folder}/cameras.bin", np.float32).reshape(-1, 20)[at:at + M]; cameras, poses = [], []
    for s in range(2 * M + 1):
        k = mid if s == M else min((s - 1) // 2 if s % 2 else s // 2, M - 1); c = C[k]; a, x, y = c[4:7], c[8:11], c[12:15]; ahead = a / np.linalg.norm(a)
        cameras.append((*c[:3], *(x / np.linalg.norm(x)), *(-y / np.linalg.norm(y)), *ahead, np.linalg.norm(y) / 2 / np.linalg.norm(a), focus or c[16], far * focus * np.linalg.norm(y) / np.linalg.norm(a) / size[1] if focus else c[15] / 2, c[7])); poses.append(P[k])
    shine = C[mid][11]; S = np.fromfile(f"{folder}/skies.bin", np.float32).reshape(len(np.fromfile(f"{folder}/cameras.bin", np.float32)) // 20, -1, 4)[at + mid]
    raw = np.fromfile(f"{folder}/vertices.bin", np.float32).reshape(-1, 8); two = raw[:, 3:4].copy().view(np.int16) / 32767.; n = np.stack([two[:, 0], two[:, 1], 1 - np.abs(two).sum(1)], 1); low = n[:, 2] < 0
    n[low, :2] = ((1 - np.abs(n[:, 1::-1])) * np.where(n[:, :2] >= 0, 1, -1))[low]; n /= np.linalg.norm(n, axis=1, keepdims=True); V = np.hstack([raw[:, :3], n]).astype(np.float32); I = np.fromfile(f"{folder}/indices.bin", np.uint32)
    shapes = np.fromfile(f"{folder}/shapes.bin", np.uint32).reshape(-1, 4); wears = np.fromfile(f"{folder}/wears.bin", np.uint32).reshape(-1, N)[at + mid]; body = np.fromfile(f"{folder}/bodies.bin", np.uint32).reshape(-1, 4); own = body[:, 1]
    stuff = np.fromfile(f"{folder}/materials.bin", np.float32).reshape(-1, N, 32)[frame - first]; wears = np.where((body[:, 2] & 2 == 0) & (focus > 0), 0xffffffff, wears); meshes = [(V[a:a + b], I[c:c + 3 * d]) for a, b, c, d in shapes]; meshes = [(v, i - (i.min() if len(i) and i.max() >= len(v) else 0)) for v, i in meshes]
    meshes.append((np.array([[0, 0, 0, 0, 0, 1], [1, 0, 0, 0, 0, 1], [0, 1, 0, 0, 0, 1]], np.float32) * 1e-6, np.array([0, 1, 2], np.uint32)))
    lamps = [(*l[:3], *l[4:7], *(l[8:11] * (-1 if np.cross(l[4:7], l[8:11]) @ l[16:19] > 0 else 1)), *(l[12:15] * shine)) if l[3] > 0 else (*l[:3], 0, 0, 0, max(l[7], 1e-3) / 2, 0, 0, *(l[12:15] * shine)) for l in np.fromfile(f"{folder}/lamps.bin", np.float32).reshape(-1, L, 20)[at + mid]]
    if lamp: lamps.append((*lamp[:3], .8, 0, 0, 0, .8, 0, *[lamp[3] * k for k in (1, .85, .65)]))
    write(out, size=size, materials=[(*x[:4], *(x[4:7] * shine), x[7]) for x in stuff], lamps=lamps, sky=(S[:3, :3] + S[4, :3] * .5) * shine if focus else ((0,) * 3,) * 3, cameras=cameras, draws=[(wears[b] if wears[b] != 0xffffffff else len(meshes) - 1, own[b], 1) for b in range(N)], poses=poses, meshes=meshes, exposure=1.)
    print(frame, "focus", C[mid][16], "aperture", C[mid][15], "K R", size[1] / 2 / cameras[M][12] * C[mid][15] / 2)


def panel(at, size, lumens, colour, aim):
    """A rectangle lamp as the engine has it: lumens over an even, matte emitter."""
    at, aim = np.array(at, float), np.array(aim, float); back = (at - aim) / np.linalg.norm(at - aim); x = np.cross((0, 0, 1), back); x /= np.linalg.norm(x); y = np.cross(back, x)
    c = np.array(colour, float); light = c / (c @ (.2126, .7152, .0722)) * lumens / (math.pi * size[0] * size[1]); return (*at, *(x * size[0] / 2), *(y * size[1] / 2), *light)


GEARBOX_EYE = (4.0005, -8.8725, 1.50375)                                                                  # at frame 300: the file's places count from the eye
GEARBOX = [(*(np.array(l[:3]) - GEARBOX_EYE), *l[3:]) for l in [panel((-4.8, -3., 4.8), (3.2, 3.2), 1050, (1., .9, .78), (0, 0, 0)), panel((5.2, -2.2, 1.4), (1., 5.), 310, (.62, .8, 1.), (0, 0, -.2)), panel((-6.4, -8.2, .9), (2.6, 4.2), 295, (1., .95, .88), (0, 0, 0))]]


def lights(out, steps=9):
    """Small bright lamps far behind the focus and a few before it, a lattice in focus, a blade near the eye; a wall behind the right half, nothing behind the left."""
    rng = np.random.default_rng(5); tan, focus, radius = .25, 4., .06; K = 540 / tan
    materials = [(.5, .45, .4, 0, 0, 0, 0, .6), (.05, .05, .055, 0, 0, 0, 0, .5), (.12, .3, .08, 0, 0, 0, 0, .5), (.6, .1, .06, 0, 0, 0, 0, .4)]; meshes, draws, poses = [], [], []
    t = np.linspace(0, np.pi, 9); u = np.linspace(0, 2 * np.pi, 17); T, U = np.meshgrid(t, u, indexing="ij"); s = np.stack([np.sin(T) * np.cos(U), np.sin(T) * np.sin(U), np.cos(T)], -1).reshape(-1, 3)
    I = np.arange(T.size).reshape(T.shape); f = np.stack([I[:-1, :-1], I[1:, :-1], I[1:, 1:], I[:-1, :-1], I[1:, 1:], I[:-1, 1:]], -1).reshape(-1, 3); meshes.append((np.hstack([s, s]), f))
    def box(lo, hi, m):
        lo, hi = np.array(lo, float), np.array(hi, float); v, i = [], []
        for a in range(3):
            for e in (0, 1):
                n = np.zeros(3); n[a] = 2 * e - 1; b, c = (a + 1) % 3, (a + 2) % 3; o = len(v)
                for x, y in ((0, 0), (1, 0), (1, 1), (0, 1)): q = np.zeros(3); q[a], q[b], q[c] = e, x, y; v.append((*(lo + q * (hi - lo)), *n))
                i += [(o, o + 1, o + 2), (o, o + 2, o + 3)]
        meshes.append((np.array(v), np.array(i))); draws.append((len(meshes) - 1, m, 1)); poses.append(np.eye(4)[:3])
    box((1., 30, -9), (16, 30.2, 9), 0)
    for k in range(9): x = -1.5 + .37 * k; box((x, 4., -1.2), (x + (.012 if k % 2 else .05), 4.03, 1.2), 1 if k % 3 else 3)
    box((-2, 4., .31), (2, 4.02, .33), 1)
    box((-.42, 1.1, -.5), (-.3, 1.11, .06), 2)
    for k in range(170):
        z = 1 / rng.uniform(1 / 28, 1 / 9) if k > 5 else rng.uniform(1.6, 2.2); x, y = rng.uniform(-1.7, 1.7) * tan * z, rng.uniform(-.95, .95) * tan * z; px = np.exp(rng.uniform(np.log(.35), np.log(3.)))
        c = np.array([(1, .62, .25), (1, .8, .5), (.5, .75, 1), (1, .2, .12), (.3, 1, .5)][rng.choice(5, p=(.4, .3, .15, .1, .05))]); materials.append((0, 0, 0, 0, *(c * np.exp(rng.uniform(np.log(30), np.log(3000)))), 1.)); draws.append((0, len(materials) - 1, 1)); m = np.eye(4)[:3] * px * z / K; m[:, 3] = x, z, y; poses.append(m)
    write(out, size=(1920, 1080), materials=materials, lamps=[(-1.5, 1., 2.5, .6, 0, 0, 0, .6, -.0, 14, 13, 12), (6, 20, 7, 3, 0, 0, 0, .8, -.9, 5, 6, 8)], sky=((0,) * 3,) * 3, cameras=[(0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, tan, focus, radius, .05)] * steps, draws=draws, poses=[poses] * steps, meshes=meshes, exposure=1.)


def leaves(out, steps=17):
    """Thin things in front of what is sharp: a twig's leaves, blades of grass and a lock of hair near the lens, a finely patterned board and hair in focus, a soft ground with bright spots behind; leaves and grass sway, each its own way, and the camera drifts. 960 x 540."""
    rng = np.random.default_rng(11); tan, focus, radius = .25, 3., .03; materials, meshes, draws, poses = [], [], [], [[] for _ in range(steps)]
    def stuff(c, rough=.5, metal=0., emit=(0, 0, 0)): materials.append((*c, metal, *emit, rough)); return len(materials) - 1
    def grid(P):                                                                                          # a sheet of places [a, b, 3] as triangles
        du, dv = np.gradient(P, axis=0), np.gradient(P, axis=1); n = np.cross(du, dv); n /= np.linalg.norm(n, axis=-1)[..., None].clip(1e-12); I = np.arange(P[..., 0].size).reshape(P.shape[:2])
        return np.hstack([P.reshape(-1, 3), n.reshape(-1, 3)]), np.stack([I[:-1, :-1], I[1:, :-1], I[1:, 1:], I[:-1, :-1], I[1:, 1:], I[:-1, 1:]], -1).reshape(-1, 3)
    def join(parts):
        V, F, o = [], [], 0
        for v, f in parts: V.append(v); F.append(f + o); o += len(v)
        return np.vstack(V), np.vstack(F)
    def draw(mesh, m, pose=lambda t: np.eye(4)[:3]):
        meshes.append(mesh); draws.append((len(meshes) - 1, m, 1))
        for s in range(steps): poses[s].append(pose(s / (steps - 1)))
    def turn(axis, a): axis = np.array(axis, float) / np.linalg.norm(axis); return rot((*(axis * math.sin(a / 2)), math.cos(a / 2)))
    def sway(at, axis, by):                                                                                # turns about its foot by `by` radians while the shutter is open
        def pose(t): R = turn(axis, by * (t - .5)); return np.hstack([R, (np.array(at) - R @ at)[:, None]])
        return pose
    def leaf(at, along, up, size):                                                                          # a pointed oval, folded along its middle and bent down
        along, up = np.array(along, float), np.array(up, float); along /= np.linalg.norm(along); side = np.cross(up, along); side /= np.linalg.norm(side); up = np.cross(along, side)
        u, v = np.meshgrid(np.linspace(0, 1, 13), np.linspace(-1, 1, 7), indexing="ij"); w = .32 * np.sin(np.pi * u ** .8) ** .9 * v
        return grid(np.array(at) + size * (u[..., None] * along + w[..., None] * side + (.25 * np.abs(w) - .25 * u * u)[..., None] * up))
    def strand(P, r):                                                                                      # a round thread through places [n, 3]
        d = np.gradient(P, axis=0); d /= np.linalg.norm(d, axis=1)[:, None]; a = np.cross(d, (0, 1., 0)); a /= np.linalg.norm(a, axis=1)[:, None].clip(1e-9); b = np.cross(d, a); k = np.linspace(0, 2 * np.pi, 5)
        return grid(P[:, None] + r * (np.cos(k)[None, :, None] * a[:, None] + np.sin(k)[None, :, None] * b[:, None]))
    def ball(c, r): T, U = np.meshgrid(np.linspace(0, np.pi, 13), np.linspace(0, 2 * np.pi, 25), indexing="ij"); return grid(np.array(c) + r * np.stack([np.sin(T) * np.cos(U), np.sin(T) * np.sin(U), np.cos(T)], -1))
    def flat(o, u, v): o, u, v = (np.array(x, float) for x in (o, u, v)); a, b = np.meshgrid((0, 1.), (0, 1.), indexing="ij"); return grid(o + a[..., None] * u + b[..., None] * v)
    greens = [stuff(c, r) for c, r in (((.10, .26, .04), .45), ((.16, .34, .05), .5), ((.06, .17, .03), .4), ((.3, .36, .06), .5))]; bark, red, cream, ink = stuff((.12, .07, .04), .8), stuff((.55, .05, .03), .4), stuff((.7, .64, .5), .6), stuff((.03, .035, .05), .4)
    # the eye at 0 looking along y, z up; what is in focus stands at y = 3
    board = [[], [], []]
    for i in range(46):
        for k in range(22):
            x, z = -.52 + i * .024, -.42 + k * .024
            if rng.random() < .55: board[rng.choice(3, p=(.6, .2, .2))].append(flat((x, 2.985 + .25 * x, z), (.016, .004, 0), (0, 0, .016 if k % 2 else .008)))
    draw(flat((-.6, 2.99 - .15, -.46), (1.2, .3, 0), (0, 0, .62)), cream)
    for m, b in zip((ink, red, stuff((.03, .16, .4), .3)), board): draw(join(b), m)
    hair = stuff((.16, .07, .03), .35); gold = stuff((.45, .28, .1), .3)
    def lock(n, foot, spread, long, r, m, curl):
        S = []
        for _ in range(n):
            a = np.array(foot) + rng.normal(0, 1, 3) * spread; t = np.linspace(0, 1, 28)[:, None]; q = rng.uniform(0, 6.28, 3); c = curl * rng.uniform(.3, 1.6)
            S.append(strand(a + t * (np.array(long) + rng.normal(0, .12, 3) * np.linalg.norm(long)) + c * np.stack([np.sin(5 * t[:, 0] + q[0]) * t[:, 0], np.sin(4 * t[:, 0] + q[1]) * t[:, 0], .3 * np.sin(7 * t[:, 0] + q[2])], 1), r * rng.uniform(.7, 1.3)))
        return join(S)
    for k in range(4): draw(lock(60, (.13 + .03 * k, .72 + .05 * k, .25), (.012, .015, .01), (-.03 + .02 * k, .02, -.42), .00022, hair if k % 2 else gold, .018), hair if k % 2 else gold, sway((.13 + .03 * k, .72 + .05 * k, .25), (.2, 1, 0), .02 * (k - 1.5)))
    draw(lock(140, (.62, 3., .5), (.05, .03, .02), (.05, 0, -.95), .0011, hair, .07), hair)
    twig = [(-.36, .75, .02), (-.27, .8, .07), (-.19, .86, .085), (-.1, .92, .13)]; draw(strand(np.array(twig), .0022), bark)
    for i in range(44):
        f = rng.uniform(0, 3); a = int(min(f, 2.999)); at = np.array(twig[a]) * (1 - f + a) + np.array(twig[a + 1]) * (f - a); way = rng.normal(0, 1, 3) * (1, .5, .9) + (.2, 0, .1)
        draw(leaf(at, way, rng.normal(0, .5, 3) + (0, -.6, .8), rng.uniform(.03, .065)), greens[rng.choice(4)], sway(at, rng.normal(0, 1, 3), rng.normal(0, .12)))
    for i in range(70):                                                                                     # grass from the nearest to behind what is in focus
        z = 1 / rng.uniform(1 / 5., 1 / .7); x = rng.uniform(-1.1, 1.1) * tan * 16 / 9 * z; low = -.27 * z - .02; tall = rng.uniform(.10, .22) * z ** .5; lean = rng.normal(0, .35, 2); t = np.linspace(0, 1, 12); w = .0032 * (1 - t) ** .7 + 2e-5; a = rng.uniform(0, 3.14)
        c = np.stack([x + tall * lean[0] * t * t, z + tall * lean[1] * t * t, low + tall * t], 1); side = np.array((math.cos(a), math.sin(a) * .6, 0)); draw(grid(np.stack([c - w[:, None] * side, c + w[:, None] * side], 1)), greens[rng.choice(4)], sway((x, z, low), (.3, 1, 0), rng.normal(0, .06)))
    draw(flat((-40, 1, -1.3), (80, 0, 0), (0, 80, 0)), stuff((.2, .17, .1), .9))
    for i in range(60): y = rng.uniform(7, 22); draw(ball((rng.uniform(-.6, .6) * y, y, rng.uniform(-1.2, .16 * y)), rng.uniform(.15, .7)), [*greens, bark, cream][rng.choice(6)])
    for i in range(26): y = rng.uniform(8, 25); c = np.array([(1, .75, .4), (1, .9, .7), (.6, .8, 1)][rng.choice(3)]); draw(ball((rng.uniform(-.45, .45) * y, y, rng.uniform(-.05, .22) * y), rng.uniform(.004, .03)), stuff((0, 0, 0), 1., emit=c * np.exp(rng.uniform(np.log(20), np.log(800)))))
    cameras = []
    for s in range(steps): t = s / (steps - 1) - .5; a = .004 * t; cameras.append((.004 * t, 0, 0, math.cos(a), math.sin(a), 0, 0, 0, 1, -math.sin(a), math.cos(a), 0, tan, focus, radius, .05))
    sun = np.array((-.45, -.5, .75)); sun /= np.linalg.norm(sun)
    write(out, size=(960, 540), materials=materials, lamps=[(*sun, 0, 0, 0, math.radians(.6), 0, 0, 2.6, 2.3, 1.9)], sky=((.35, .45, .6), (.5, .5, .5), (.12, .1, .07)), cameras=cameras, draws=draws, poses=poses, meshes=meshes, exposure=1.)
    print(f"{len(draws)} draws, {sum(len(i) for _, i in meshes)} triangles")


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "lights": lights(a[1])
    elif a[0] == "leaves": leaves(a[1])
    elif a[0] == "stage": stage(a[1], int(a[2]), a[3], *map(float, a[4:6]), lamp=tuple(map(float, a[6].split("/"))) if len(a) > 6 else None)
    elif a[0] == "clock": clock(a[1], int(a[2]), a[3], *map(int, a[4:]))
    elif a[0] == "gearbox": moments(a[1], a[2], lamps=GEARBOX, sky=((.12, .12, .13), (.08, .08, .085), (.03, .03, .03)), focus=float(a[3]), radius=float(a[4]))
    elif a[0] == "moments": moments(a[1], a[2], focus=float(a[3]), radius=float(a[4]))
