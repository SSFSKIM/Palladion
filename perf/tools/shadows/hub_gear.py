"""hub_gear.py FRAME SCRIPT: the shot hub_gear (perf/c11/unseen/1/hub_gear/scene.py) at one frame, every lit part in its place, for the study's harness. The script runs with a stand-in for the library whose expressions are numbers."""
import os, sys, types, math, re, numpy as np
F = int(sys.argv[1]); t = F / 60; ALL = []
class Node:
    def __init__(s, *kids, key='', **k): s.kids = kids; s.key = key; s.translation = (0, 0, 0); s.rotation = (0, 0, 0, 1); s.scale = (1, 1, 1); s.visible = 1.; s.opacity = 1.; s.node = s if False else types.SimpleNamespace(translation=0, scale=0, opacity=1)
    def __getattr__(s, n):
        if n.startswith('__'): raise AttributeError(n)
        return lambda *a, **k: s
class Surf(Node):
    def __init__(s, point=None, positions=None, indices=None, normals=None, crease=None, key='', domain='inherit', **k): super().__init__(key=key); s.p, s.t, s.nr, s.domain = positions, indices, normals, domain; s.base_color = (1, 1, 1); s.metalness, s.roughness = 0., .5; s.emission = (0, 0, 0); s.cr = crease
    @property
    def mesh(s): return np.asarray(s.p, float), np.asarray(s.t), np.zeros((len(s.p), 3))
class Tab:
    def __init__(s, a, b, y): s.a, s.b = a, b; s.y = np.asarray(y, float); s.y = s.y[:, None] if s.y.ndim == 1 else s.y; s.dims = s.y.shape[1]
X = types.ModuleType('palladion.expr'); X.time = lambda: t; X.SampledTable = Tab; X.sampled = lambda T, f, k=0: float(np.interp((f - T.a) / (T.b - T.a) * (len(T.y) - 1), np.arange(len(T.y)), T.y[:, k])); X.sin, X.cos, X.mod = math.sin, math.cos, lambda a, b: a % b; X.minimum = min; X.maximum = max; X.where = lambda c, a, b: a if c else b
core = types.ModuleType('palladion.core'); core.Camera = core.Light = core.Group = Node; core.Surface = Surf; P = types.ModuleType('palladion'); P.expr = X; P.core = core
P.Scene = lambda **k: types.SimpleNamespace(add=lambda *a: None); P.Mobject = lambda n: n; P.Wait = P.Text = P.InWorld = P.Ellipse = Node; P.LEFT = 0; P.run = lambda s: None
sys.modules.update({'palladion': P, 'palladion.expr': X, 'palladion.core': core}); d = {'__name__': 'hub'}; exec(compile(open(sys.argv[2]).read(), 'hub', 'exec'), d)
def mat(n):
    x, y, z, w = map(float, n.rotation); q = 1 / math.sqrt(x * x + y * y + z * z + w * w); x, y, z, w = x * q, y * q, z * q, w * q
    R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]); return np.column_stack([R * np.asarray(n.scale if np.ndim(n.scale) else (n.scale,) * 3, float), np.asarray(n.translation, float)])
out = []
def walk(n, M, o):
    A = mat(n); M = np.column_stack([M[:, :3] @ A[:, :3], M[:, :3] @ A[:, 3] + M[:, 3]]); o *= float(n.opacity)
    if n.visible < .5 or o < .002: return
    if isinstance(n, Surf):
        if n.domain == 'display' or n.p is None: return
        V = np.asarray(n.p, float) @ M[:, :3].T + M[:, 3]; T = np.asarray(n.t); out.append((n.key, V, T[:, ::-1] if np.linalg.det(M[:, :3]) < 0 else T, tuple(map(float, n.base_color)), float(n.metalness), float(n.roughness), o, tuple(map(float, n.emission)) if np.ndim(n.emission) else (0, 0, 0)))
    for k in n.kids: walk(k, M, o)
I = np.eye(4)[:3]
for n in (*d['bikes'], d['hub']): walk(n, I, 1.)
G = {}  # by material
for key, V, T, *m in out: G.setdefault(tuple(m), []).append((V, T))
print(F, 'parts', len(out), 'materials', len(G), 'triangles', sum(len(o[2]) for o in out)); S = {}
for i, (m, L) in enumerate(G.items()): n = np.cumsum([0] + [len(v) for v, _ in L]); S[f'v{i}'] = np.concatenate([v for v, _ in L]).astype(np.float32); S[f't{i}'] = np.concatenate([f + k for (_, f), k in zip(L, n)]).astype(np.int32); S[f'm{i}'] = np.array([*m[0], m[1], m[2], m[3], *m[4]])
def R(n): return mat(n)
c = R(d['camera']); S['cam'] = np.array([c[:, 3], c[:, 0], c[:, 1], c[:, 2]]); S['fov'] = float(d['camera'].vertical_fov); L = [l for l in d['lamps'] if l.key != 'sky']; S['suns'] = np.array([[*R(l)[:, 2], *l.color, float(l.illuminance)] for l in L]); k = d['sky']; S['sky'] = np.array([*k.color, float(k.illuminance)])
np.savez_compressed(os.path.expanduser(os.environ.get('SHADOWS_ROOT', '.')) + f'/mesh/hub{F}.npz', **S); print(S['cam'].round(2), S['suns'].round(2), S['sky'])
