"""Shot 5, landfall, in Palladion itself, the second time: painted surfaces that ask the scene's own lamp, and strokes that are copies with a light at their own place (shot5_placed.slang).

    python3 shot5_placed.py --build --out out/f        with s5/scene.npz (shot5_engine_data.py), s5/placed-rows.npz (shot5_placed_rows.py) and s5/s5_sky2.png beside it

BAKED=1  what the lamp gives is the number a vertex and a stroke that was baked before; 0, the default: the engine's own shadow    STROKES=0 none    SAILS, FRONT, LIFE=0 leave a part out    SWING=240 the lamp goes that many metres to the left and back"""
import math, os, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light, Surface                               # CORE: a lamp, a group that a table turns, a second (u, v)
from palladion.three_d.coloring import SurfaceHandle
import shot5_engine_plan as S
E = lambda k, d: float(os.environ.get(k, d)); BAKED, STROKES = E("BAKED", 0), E("STROKES", 1); 
Z = np.load("s5/scene.npz"); T_END = S.N / S.FPS; t = X.time(); FILE = "shot5_placed.slang"; pose = X.floor(t * 12 + .001); twos = pose / 12
def table(rows):
    "rows, one a frame, as values of the time"
    tb = X.SampledTable(0, (len(rows) - 1) / S.FPS, np.asarray(rows, float)); return [X.sampled(tb, t, i) for i in range(np.shape(rows)[1])]
def quat(m):
    w = [1 + m[0, 0] - m[1, 1] - m[2, 2], 1 - m[0, 0] + m[1, 1] - m[2, 2], 1 - m[0, 0] - m[1, 1] + m[2, 2], 1 + m[0, 0] + m[1, 1] + m[2, 2]]; i = int(np.argmax(w)); s = 2 * math.sqrt(w[i])
    if i == 3: return np.array([m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], s * s / 4]) / s
    j, k = (i + 1) % 3, (i + 2) % 3; q = np.zeros(4); q[i] = s / 4; q[j] = (m[i, j] + m[j, i]) / s; q[k] = (m[i, k] + m[k, i]) / s; q[3] = (m[k, j] - m[j, k]) / s; return q
def turns(ms):
    v = [quat(m) for m in ms]
    for i in range(1, len(v)): v[i] = v[i] if v[i] @ v[i - 1] > 0 else -v[i]
    return tuple(table(v))
def nearer(node): g = Group(node); g.scale = (S.NEARER,) * 3; g.translation = tuple((1 - S.NEARER) * e for e in eye); return g      # the same picture from the eye, a little closer
def rides(group, ms): group.translation = tuple(table(ms[:, :, 3])); group.rotation = turns(ms[:, :, :3]); return group

scene = P.Scene(fps=S.FPS, look="vivid", fill_light=0, background="#8a7fb0", camera=P.Camera(near=2., far=9000.)); cam = scene.camera
eye, ahead = S.cam_at(t, X)
def axes(s): a = np.array(S.cam_at(s, np)[1]); r = np.cross(a, (0, 0, 1)); r /= np.linalg.norm(r); return np.stack([r, np.cross(r, a), -a], 1)
cam.set(look_at=(0, 170, 20), distance=170, azimuth=-math.pi / 2, elevation=.1, fov=.5); cam.node.translation = eye; cam.node.rotation = turns([axes(f / S.FPS) for f in range(S.N)]); cam.node.vertical_fov = 2 * math.atan((18 / S.FOCAL) * 9 / 16); cam.node.exposure = -math.log2(1.2)
sun = Light(kind="ball", radius=7, casts_shadows=True, key="sun"); sun.translation = tuple(E("SWING", 0) * w * X.sin(math.pi * t / T_END) + c if w else c for c, w in zip(S.SUN, (-1, 0, .25))); sun.power = 5e6; scene.add(P.Mobject(sun))      # CORE: the painter's lamp, inside the bay and not at infinity

look = dict(t=t, eye=eye, ahead=ahead); made = {}
def thing(k): return made.setdefault(k, None) or made.__setitem__(k, P.ShaderMaterial(FILE, "Thing", kind=k, baked=BAKED, force=-1., lamps=sun, **look)) or made[k]
def mesh(name, material, mirrored=False, tangents=None, points=None, normals=None, **kw):
    s = Surface(positions=Z[name + ".P"] if points is None else points, indices=Z[name + ".T"], normals=(Z[name + ".N"] if tangents is None else None) if normals is None else normals, uvs=Z[name + ".uv"], uvs2=Z[name + ".uv2"], tangents=tangents, double_sided=True, casts_shadows=True, type_name="Mesh", **kw); h = SurfaceHandle(s); h.material = material; return h
def show(node): scene.add(P.Mobject(node))
def group(handles, name): return Group(*(h.node for h in handles), key=name)
names = sorted({n[:-2] for n in Z.files if n.endswith(".T")}); kind = lambda n: int("".join(c for c in n.split(".")[-1] if c.isdigit()))
show(group([mesh(n, thing(kind(n))) for n in names if n.startswith("still") and kind(n) not in (15, 16)], "land")); show(group([mesh(n, thing(kind(n))) for n in names if n.startswith("plants")], "forest"))
for i in range(5): show(rides(group([mesh(n, thing(kind(n))) for n in names if n.startswith(f"boat{i}")], f"boat{i}"), Z["boats"][:, i]))
byte = lambda a: np.dstack([np.clip(a * 255 + .5, 0, 255).astype(np.uint8)] * 3 + [np.full(a.shape, 255, np.uint8)])
parts = [mesh(n, P.ShaderMaterial(FILE, "Hull", baked=BAKED, force=-1., lamps=sun, planks=np.dstack([(Z["tint"] * 255 + .5).astype(np.uint8), np.full(Z["tint"].shape[:2], 255, np.uint8)]), wide=P.ShaderSampler(wrap="repeat"), **look) if kind(n) == 9 else thing(kind(n))) for n in names if n.startswith("ship")]
if E("SAILS", 1):
    cloth = lambda k, which, a: P.ShaderMaterial(FILE, "Cloth", kind=k, which=which, baked=BAKED, force=-1., lamps=sun, arrives=byte(a), wide=P.ShaderSampler(), **look)
    parts += [P.ParametricSurface(lambda u, v, k=k: S.cloth(k, 2 * u - 1, v, twos, X), u_range=(0, 1), v_range=(0, 1), resolution=(24, 20), casts_shadows=True, material=cloth(11, (i + .5) / 6, Z["arrives." + k])) for i, k in enumerate(S.NAMES)]
    parts += [P.ParametricSurface(lambda u, v, i=i: S.pennant(i, u, 2 * v - 1, twos, X), u_range=(0, 1), v_range=(0, 1), resolution=(26, 4), casts_shadows=True, material=cloth(12, (.2, .8, .5)[i], np.ones((4, 4)))) for i in range(3)]
show(rides(group(parts, "ship"), Z["ship"]))
sky = P.ShaderMaterial(FILE, "Sky", plate="s5/s5_sky2.png", wide=P.ShaderSampler(wrap="mirror"), **look); a, b = np.meshgrid(np.linspace(0, 2 * math.pi, 97), np.linspace(-math.pi / 2, math.pi / 2, 49)); V = 6000 * np.stack([np.cos(a) * np.cos(b), np.sin(a) * np.cos(b), np.sin(b)], -1).reshape(-1, 3); i = np.arange(a.size).reshape(a.shape); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
s = Surface(positions=V, indices=np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), uvs=np.zeros((len(V), 2)), double_sided=True, casts_shadows=False, type_name="Mesh"); s = SurfaceHandle(s); s.material = sky; scene.add(s)      # P.Sphere is not seen from inside
if E("FRONT", 1):                                                               # nothing from data can bend: a book of 84 poses, each shown in its turn (the target is drawn on twos too)
    scene.add(P.Mobject(group([mesh("still15", thing(15))], "trunk"))); scene.add(P.Mobject(nearer(group([mesh("still16", thing(16))], "flowers"))))
    for i in range(84):
        g = group([mesh(n, thing(kind(n)), points=Z[n + ".P"][i], normals=Z[n + ".N"][i]) for n in names if n.startswith("front")], f"front{i}"); g.visible = X.where(X.abs(pose - i) < .5, 1., 0.); scene.add(P.Mobject(g))
import shot5_engine_marks as M
R = np.load("s5/placed-rows.npz"); wide = P.ShaderSampler(); near = P.ShaderSampler(smooth=False); mirror = P.ShaderSampler(wrap="mirror"); PLATE = "s5/s5_sky2.png"
def table4(ms): tb = X.SampledTable(0, (len(ms) - 1) / S.FPS, np.asarray(ms).reshape(len(ms), 12)); v = [X.sampled(tb, t, i) for i in range(12)]; return tuple(tuple(v[4 * r:4 * r + 4]) for r in range(3))
four = lambda m: np.vstack([m, [0, 0, 0, 1]]); pic = lambda n: np.load(f"s5/bake-{n}.npy"); b = Z["bake"]
bay = dict(slide=.16 * (twos - 3.5), lens=b[6], bakeEye=tuple(b[:3]), bakeAhead=tuple(b[3:6]), toBake=table4([(four(Z["ship"][84]) @ np.linalg.inv(four(m)))[:3] for m in Z["ship"]]), dark=pic("land0"), lit=pic("land1"), deep=Z["deep.land"], shipDark=pic("ship0"), shipLit=pic("ship1"), shipDeep=Z["deep.ship"], plate=PLATE, wide=mirror, near=near, **look)
x, y = np.meshgrid([-6000, -1500, -300, 0, 300, 1500, 6000], [2, 20, 60, 150, 300, 700, 2000, 6000]); V = np.stack([x, y, 0 * x], -1).reshape(-1, 3).astype(float); i = np.arange(x.size).reshape(x.shape); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4)
scene.add(P.Mesh(V, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), double_sided=True, casts_shadows=False, material=P.ShaderMaterial(FILE, "Pool", **bay)))
def strokes(key, material, moved=(), **more):
    "copies of a card for each of the 24 pictures of a stroke; `material(row, picture)`"
    cols = {n[len(key) + 1:]: R[n] for n in R.files if n.startswith(key + ".")} | more; gone = {n: cols.pop(n) for n in moved}
    rows = P.Rows.from_samples(24, gone, **cols) if moved else P.Rows(**cols)
    card = lambda r, k: P.Mesh([(-.5, 0, -.5), (.5, 0, -.5), (.5, 0, .5), (-.5, 0, .5)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], casts_shadows=False, material=material(r, R["cards"][k]))
    scene.add(P.Copies(lambda r: [card(r, k) for k in range(24)], rows))
def onto(r, picture): return P.ShaderMaterial(FILE, "Stroke", lamps=sun, baked=BAKED, brush=picture, cuts=R["cuts"], near=near, wide=wide, **{n: getattr(r, n) for n in "kind P N on face dat group lot open arrives ink area clear relief cover jitter kept".split()}, **look)
if STROKES:
    strokes("land", onto); strokes("moves", onto, moved=("place", "turn", "P", "N", "on"))
    strokes("sky", lambda r, picture: P.ShaderMaterial(FILE, "SkyStroke", where=r.where, jitter=r.jitter, relief=r.relief, cover=r.cover, brush=picture, plate=PLATE, near=wide, wide=mirror, **look))
    strokes("pool", lambda r, picture: P.ShaderMaterial(FILE, "PoolStroke", where=(r.at[0], r.at[1]), lot=r.lot, l2=r.l2, chance=r.chance, jitter=S.HAND[30][5], relief=r.relief, cover=r.cover, brush=picture, **bay), place=lambda r: (r.at[0] + .16 * (twos - 3.5), r.at[1], r.at[2]))
if E("LIFE", STROKES): M.life(scene, Z, look, S, rides, SurfaceHandle, FILE)
scene.wait(T_END)
if __name__ == "__main__": P.run(scene)
