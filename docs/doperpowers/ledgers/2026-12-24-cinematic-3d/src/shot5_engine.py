"""Shot 5, landfall, in Palladion itself: a bay whose every surface is a painter's own formula (shot5_engine.slang).

    python3 shot5_engine.py --build --out out/b        with s5/scene.npz (shot5_engine_data.py) and s5/s5_sky2.png beside it

BAKED=0  the material works the light out alone: no shadow, no closeness    BAKED=1  what the sun and the open sky see, baked, a number a vertex
MARKS=1  the painter's strokes on the land, the ship and the sky            MIRROR, SAILS, FRONT, LIFE=0 leave a part out
WATER=1  the water as a sheet and strokes that read pictures of the bay  SOFT=1   the strokes of land, leaves and water as copies of a card with soft edges (shot5_engine_soft.py)"""
import math, os, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light, Surface                               # CORE: a lamp, a group that a table turns, a second (u, v)
from palladion.three_d.coloring import SurfaceHandle
import shot5_engine_plan as S
E = lambda k, d: float(os.environ.get(k, d)); BAKED, MARKS = E("BAKED", 1), E("MARKS", 0); BAKE = os.environ.get("BAKE", ""); WATER = E("WATER", MARKS) and not BAKE; MIRROR = E("MIRROR", 1) == 1 and not WATER and not BAKE      # BAKE=land0, land1, ship0, ship1: the bay from under the water, for the water to read
Z = np.load("s5/scene.npz"); T_END = S.N / S.FPS; t = X.time(); FILE = "shot5_engine.slang"; pose = X.floor(t * 12 + .001); twos = pose / 12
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

scene = P.Scene(fps=S.FPS, look="vivid", fill_light=0, background="#8a7fb0", camera=P.Camera(near=45. if BAKE else 2., far=9000.)); cam = scene.camera
eye, ahead = S.cam_at(t, X)
if BAKE: b = Z["bake"]; eye, ahead = tuple(b[:3]), tuple(b[3:6])
def axes(s): a = np.array(ahead if BAKE else S.cam_at(s, np)[1]); r = np.cross(a, (0, 0, 1)); r /= np.linalg.norm(r); return np.stack([r, np.cross(r, a), -a], 1)
cam.set(look_at=(0, 170, 20), distance=170, azimuth=-math.pi / 2, elevation=.1, fov=.5); cam.node.translation = eye; cam.node.rotation = turns([axes(f / S.FPS) for f in range(S.N)]); cam.node.vertical_fov = 2 * math.atan((.5 / Z["bake"][6] if BAKE else 18 / S.FOCAL) * 9 / 16); cam.node.exposure = -math.log2(1.2)
night = Light(kind="directional", casts_shadows=False, key="none"); night.illuminance = 1e-3; scene.add(P.Mobject(night))     # so that no lamp comes by itself; the materials shine alone

look = dict(t=t, eye=eye, ahead=ahead); made = {}; FORCE = float(BAKE[-1]) if BAKE else -1.; LAND = not BAKE.startswith("ship"); SHIP = not BAKE.startswith("land")
def thing(k): return made.setdefault(k, None) or made.__setitem__(k, P.ShaderMaterial(FILE, "Thing", kind=k, baked=BAKED, force=FORCE, **look)) or made[k]
def mesh(name, material, mirrored=False, tangents=None, points=None, normals=None, **kw):
    s = Surface(positions=Z[name + ".P"] if points is None else points, indices=Z[name + ".T"], normals=(Z[name + ".N"] if tangents is None else None) if normals is None else normals, uvs=Z[name + ".uv"], uvs2=Z[name + ".uv2"], tangents=tangents, double_sided=True, casts_shadows=False, type_name="Mesh", **kw); h = SurfaceHandle(s); h.material = material; return h
def under(node): "the same thing turned over in the water"; g = Group(node.copy()); g.scale = (1., 1., -1.); return g
def show(node, mirrored=True): scene.add(P.Mobject(node)); MIRROR and mirrored and scene.add(P.Mobject(under(node)))
def group(handles, name): return Group(*(h.node for h in handles), key=name)
names = sorted({n[:-2] for n in Z.files if n.endswith(".T")}); kind = lambda n: int("".join(c for c in n.split(".")[-1] if c.isdigit()))
if LAND: show(group([mesh(n, thing(kind(n))) for n in names if n.startswith("still") and kind(n) not in (15, 16)], "land")); show(group([mesh(n, thing(kind(n))) for n in names if n.startswith("plants")], "forest"))
for i in range(5 * LAND): show(rides(group([mesh(n, thing(kind(n))) for n in names if n.startswith(f"boat{i}")], f"boat{i}"), Z["boats"][:, i]))
byte = lambda a: np.dstack([np.clip(a * 255 + .5, 0, 255).astype(np.uint8)] * 3 + [np.full(a.shape, 255, np.uint8)])
parts = [mesh(n, P.ShaderMaterial(FILE, "Hull", baked=BAKED, force=FORCE, planks=np.dstack([(Z["tint"] * 255 + .5).astype(np.uint8), np.full(Z["tint"].shape[:2], 255, np.uint8)]), wide=P.ShaderSampler(wrap="repeat"), **look) if kind(n) == 9 else thing(kind(n))) for n in names if n.startswith("ship")]
if E("SAILS", 1):
    cloth = lambda k, which, a: P.ShaderMaterial(FILE, "Cloth", kind=k, which=which, baked=BAKED, force=FORCE, arrives=byte(a), wide=P.ShaderSampler(), **look)
    parts += [P.ParametricSurface(lambda u, v, k=k: S.cloth(k, 2 * u - 1, v, twos, X), u_range=(0, 1), v_range=(0, 1), resolution=(24, 20), casts_shadows=False, material=cloth(11, (i + .5) / 6, Z["arrives." + k])) for i, k in enumerate(S.NAMES)]
    parts += [P.ParametricSurface(lambda u, v, i=i: S.pennant(i, u, 2 * v - 1, twos, X), u_range=(0, 1), v_range=(0, 1), resolution=(26, 4), casts_shadows=False, material=cloth(12, (.2, .8, .5)[i], np.ones((4, 4)))) for i in range(3)]
SHIP and show(rides(group(parts, "ship"), Z["ship"]))
sky = P.ShaderMaterial(FILE, "Sky", plate="s5/s5_sky2.png", wide=P.ShaderSampler(wrap="mirror"), **look); a, b = np.meshgrid(np.linspace(0, 2 * math.pi, 97), np.linspace(-math.pi / 2, math.pi / 2, 49)); V = 6000 * np.stack([np.cos(a) * np.cos(b), np.sin(a) * np.cos(b), np.sin(b)], -1).reshape(-1, 3); i = np.arange(a.size).reshape(a.shape); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
s = Surface(positions=V, indices=np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), uvs=np.zeros((len(V), 2)), double_sided=True, casts_shadows=False, type_name="Mesh"); s = SurfaceHandle(s); s.material = sky; BAKE or scene.add(s)      # P.Sphere is not seen from inside
if E("FRONT", 1) and not BAKE:                                                               # nothing from data can bend: a book of 84 poses, each shown in its turn (the target is drawn on twos too)
    scene.add(P.Mobject(group([mesh("still15", thing(15))], "trunk"))); scene.add(P.Mobject(nearer(group([mesh("still16", thing(16))], "flowers"))))
    for i in range(84):
        g = group([mesh(n, thing(kind(n)), points=Z[n + ".P"][i], normals=Z[n + ".N"][i]) for n in names if n.startswith("front")], f"front{i}"); g.visible = X.where(X.abs(pose - i) < .5, 1., 0.); scene.add(P.Mobject(g))
import shot5_engine_marks as M
if WATER: M.water(scene, Z, look, S, SurfaceHandle, FILE, twos, marks=not E("SOFT", 0))
SOFT = E("SOFT", 0) and not BAKE
if SOFT: M.soft(scene, S, twos, bool(WATER))
if MARKS: M.add(scene, Z, look, S, rides, SurfaceHandle, FILE, SOFT, nearer)
if E("LIFE", MARKS): M.life(scene, Z, look, S, rides, SurfaceHandle, FILE)
scene.wait(T_END)
if __name__ == "__main__": P.run(scene)
