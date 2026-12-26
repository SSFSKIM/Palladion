"""Shot 5 in the engine: what lies over the surfaces. Strokes as plain triangles (a material cuts no holes and is refused on copies), each vertex with its stroke's anchor, normal and 24 bits more."""
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Surface
def strokes(Z, name, material, handle, pick=None, tangents=True):
    T, k = Z[name + ".T"], None; g = lambda s: Z[f"{name}.{s}"]
    if pick is not None: k = pick[T[:, 0]]; T = T[k]; use, T = np.unique(T, return_inverse=True); T = T.reshape(-1, 3); h = g; g = lambda s: h(s)[use]
    s = Surface(positions=g("P"), indices=T, uvs=g("uv"), uvs2=g("uv2"), tangents=np.column_stack([g("N"), np.ones(len(g("N")))]) if tangents else None, double_sided=True, casts_shadows=False, type_name="Mesh"); h2 = handle(s); h2.material = material; return h2.node
def add(scene, Z, look, S, rides, handle, FILE, soft=False, nearer=None):
    eye = ((1., 0., 0., 0.), (0., 1., 0., 0.), (0., 0., 1., 0.))
    def rows():
        "the ship's place, as three rows that turn an anchor of hers into the scene's"
        tb = X.SampledTable(0, (len(Z["ship"]) - 1) / S.FPS, Z["ship"].reshape(-1, 12)); v = [X.sampled(tb, X.time(), i) for i in range(12)]; return tuple(tuple(v[4 * r:4 * r + 4]) for r in range(3))
    for key in ("land", "ship"):
        kinds = Z[f"marks.{key}.k"]; nodes = [strokes(Z, f"marks.{key}", P.ShaderMaterial(FILE, "Mark", kind=int(k), brush=.35 * S.HAND[int(k)][1], jitter=S.HAND[int(k)][5], relief=S.HAND[int(k)][4], toScene=rows() if key == "ship" else eye, **look), handle, kinds == k) for k in np.unique(kinds) if k != 16 and not (soft and key == "land" and k in (1, 2, 17, 15, 14))]
        if key == "land" and not soft: scene.add(P.Mobject(nearer(Group(strokes(Z, "marks.land", P.ShaderMaterial(FILE, "Mark", kind=16, brush=.35 * S.HAND[16][1], jitter=S.HAND[16][5], relief=S.HAND[16][4], toScene=eye, **look), handle, kinds == 16), key="marks-flowers"))))
        g = Group(*nodes, key=f"marks-{key}"); scene.add(P.Mobject(rides(g, Z["ship"]) if key == "ship" else g))
    for j in range(len(Z["leaves"])):                                                                # a leaf in front turns stiffly under its strokes, on twos
        if f"marks.leaf{j}.T" not in Z.files: continue
        q = int(Z[f"marks.leaf{j}.k"][0])
        if soft and q == 14: continue
        g = Group(strokes(Z, f"marks.leaf{j}", P.ShaderMaterial(FILE, "Mark", kind=q, brush=.35 * S.HAND[q][1], jitter=S.HAND[q][5], relief=S.HAND[q][4], toScene=eye, **look), handle), key=f"strokes-{j}"); scene.add(P.Mobject(rides(g, np.repeat(Z["leaves"][j], 2, 0))))
    scene.add(P.Mobject(strokes(Z, "marks.sky", P.ShaderMaterial(FILE, "SkyMark", jitter=S.HAND[0][5], relief=S.HAND[0][4], plate="s5/s5_sky2.png", wide=P.ShaderSampler(wrap="mirror"), **look), handle)))
def life(scene, Z, look, S, rides, handle, FILE, ship=True):
    ink = P.ShaderMaterial(FILE, "Ink", **look); pose = X.floor(X.time() * 12 + .001); scene.add(P.Mobject(rides(Group(strokes(Z, "lines", ink, handle, tangents=False), key="lines"), Z["ship"])))
    for i in range(84): g = Group(strokes(Z, f"life{i}", ink, handle, tangents=False), key=f"life{i}"); g.visible = X.where(X.abs(pose - i) < .5, 1., 0.); scene.add(P.Mobject(g))
def water(scene, Z, look, S, handle, FILE, twos, marks=True):
    "a sheet, and the marks that lie on it; both read the pictures of the bay (s5/bake-*.npy)"
    M84 = np.vstack([Z["ship"][84], [0, 0, 0, 1]]); rows = np.stack([(M84 @ np.linalg.inv(np.vstack([m, [0, 0, 0, 1]])))[:3].reshape(-1) for m in Z["ship"]]); tb = X.SampledTable(0, (len(rows) - 1) / S.FPS, rows); v = [X.sampled(tb, X.time(), i) for i in range(12)]; b = Z["bake"]; pic = lambda n: np.load(f"s5/bake-{n}.npy")
    def pool(stroke): return P.ShaderMaterial(FILE, "Pool", stroke=stroke, jitter=S.HAND[30][5], relief=S.HAND[30][4], slide=.16 * (twos - 3.5), lens=b[6], bakeEye=tuple(b[:3]), bakeAhead=tuple(b[3:6]), toBake=tuple(tuple(v[4 * r:4 * r + 4]) for r in range(3)), dark=pic("land0"), lit=pic("land1"), deep=Z["deep.land"], shipDark=pic("ship0"), shipLit=pic("ship1"), shipDeep=Z["deep.ship"], plate="s5/s5_sky2.png", wide=P.ShaderSampler(wrap="mirror"), near=P.ShaderSampler(smooth=False), **look)
    x, y = np.meshgrid([-6000, -1500, -300, 0, 300, 1500, 6000], [2, 20, 60, 150, 300, 700, 2000, 6000]); V = np.stack([x, y, 0 * x], -1).reshape(-1, 3).astype(float); i = np.arange(x.size).reshape(x.shape); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); z = np.zeros((len(V), 2))
    s = handle(Surface(positions=V, indices=np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), uvs=z, uvs2=z, double_sided=True, casts_shadows=False, type_name="Mesh")); s.material = pool(0.); scene.add(s)
    if not marks: return
    g = Group(strokes(Z, "pool", pool(1.), handle, tangents=False), key="pool"); g.translation = (.16 * (twos - 3.5), 0., 0.); scene.add(P.Mobject(g))
def soft(scene, S, twos, water=True):
    "strokes as copies of a card that wears a stroke's picture; where, how turned and how bright each is comes as samples, one a frame"
    import dataclasses
    R = np.load("s5/soft-rows.npz")
    def card(b):
        def one(r):
            c = P.Mesh([(-.5, 0, -.5), (.5, 0, -.5), (.5, 0, .5), (-.5, 0, .5)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(R["cards"][b]), roughness=1., casts_shadows=False)
            c.node.maps += tuple(dataclasses.replace(m, kind="emission", alpha=False) for m in c.node.maps if m.kind == "color"); c.node.base_color = (0., 0., 0.); c.node.emission = tuple(g * 1.18 for g in r.glow); return c      # CORE: a picture as light, no word in P
        return one
    for key in ("land.", "leaf.", "pool.")[:3 if water else 2]:
        cols = {n: R[key + n] for n in ("place", "glow", "turn", "size", "which")}; moved = {n: a for n, a in cols.items() if a.ndim == 3}; rows = P.Rows.from_samples(24, moved, **{n: a for n, a in cols.items() if n not in moved}); scene.add(P.Copies(lambda r: [card(b)(r) for b in range(24)], rows))
