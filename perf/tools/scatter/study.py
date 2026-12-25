"""Runs the scatter study's kernels: a scene's frame, its light, the exact answer by random walks, and the ways to be compared."""
import math, os, sys, time
import numpy as np, slangpy as spy
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scenes
from scenes import ROOT, Scene, smooth
HERE = os.path.dirname(os.path.abspath(__file__)); U, TU, FM = spy.BufferUsage, spy.TextureUsage, spy.Format; OUT = os.environ.get('OUT', f'{ROOT}/out'); os.makedirs(OUT, exist_ok=True)
bits = lambda x: np.array(x, np.uint32).view(np.float32)


class Study:
    def __init__(s, scene, w=1920, h=1080):
        s.S = S = Scene(scene); s.w, s.h = w, h; s.px = w * h
        s.d = d = spy.Device(type=spy.DeviceType.vulkan, compiler_options={'include_paths': [HERE], 'disable_warnings': ['30081', '41016', '39001'], 'floating_point_mode': spy.SlangFloatingPointMode.precise}); s.k = {}; s.q = d.create_query_pool(spy.QueryType.timestamp, 512)
        s.sr, s.rw = U.shader_resource, U.shader_resource | U.unordered_access; bi = s.sr | U.acceleration_structure_build_input
        s.g = {}; T = S.things; s.nv = np.cumsum([0] + [len(t.V) for t in T]); s.nf = np.cumsum([0] + [len(t.F) for t in T]); s.rest = np.concatenate([t.V for t in T]).astype(np.float32); s.tris = np.concatenate([t.F + o for t, o in zip(T, s.nv)]).astype(np.uint32)
        s.g['F'] = s.buf(s.tris, 12); s.g['R'] = s.buf(s.rest, 12); s.g['UV'] = s.buf(np.concatenate([t.uv if t.uv is not None else np.zeros((len(t.V), 2)) for t in T]).astype(np.float32), 8)
        s.ibs = [s.buf(t.F.astype(np.uint32).ravel(), 4, bi) for t in T]; s.blas = [None] * len(T); s.bi = bi; s.lin = d.create_sampler(min_filter=spy.TextureFilteringMode.linear, mag_filter=spy.TextureFilteringMode.linear)
        srgb = lambda a: np.where((a / 255) <= .04045, a / 255 / 12.92, ((a / 255 + .055) / 1.055)**2.4); s.pics = []
        for t in S.tex: a = srgb(t.astype(np.float32)); a = np.dstack([a, np.ones(a.shape[:2])]).astype(np.float32); s.pics.append(d.create_texture(format=FM.rgba32_float, width=a.shape[1], height=a.shape[0], usage=TU.shader_resource, data=np.ascontiguousarray(a)))
        s.objs = np.zeros((len(T), 8, 4), np.float32); names = [t.name for t in T]
        for i, t in enumerate(T):
            inner = names.index(t.inner) if t.inner else -1; s.objs[i] = [[*t.color, t.rough], [*(t.mfp or (1, 1, 1)), t.g], [t.spec, 1 if t.mfp else 2 if t.sheet else 0, (t.tex + 1) if t.tex is not None else 0, s.nf[i]], [*(t.sheet or (0, 0, 0)), bits((1 << min(i, 6)) | ((1 << min(inner, 6)) if inner >= 0 else 0))], [*(T[inner].color if inner >= 0 else (0, 0, 0)), inner + 1], [0, 0, 0, 0], [*t.color, 0], [0, 0, 0, 0]]
        s.media = [i for i, t in enumerate(T) if t.mfp]; s.o32 = None; s.targets()

    def buf(s, a, st, u=None): return s.d.create_buffer(usage=u or s.sr, struct_size=st, data=np.ascontiguousarray(a) if np.asarray(a).dtype.names is None else np.ascontiguousarray(a).view(np.uint8))
    def new(s, n, st=16): return s.d.create_buffer(usage=s.rw, struct_size=st, size=int(n) * st)
    def targets(s):
        n = s.px * 2; s.f = {k: s.new(n) for k in ('sP', 'sN', 'sG', 'sR', 'sC', 'sE', 'sBack', 'sS', 'sB', 'sT')}; s.f['more'] = s.new(s.px, 4); s.count = s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=16); s.out = s.d.create_texture(format=FM.rgba32_float, width=s.w, height=s.h, usage=TU.unordered_access | TU.shader_resource)
    def kernel(s, file, entry, **D):
        key = (file, entry, *sorted(D.items()))
        if key not in s.k: src = ''.join(f'#define {a} {b}\n' for a, b in D.items()) + f'#include "{file}.slang"\n'; m = s.d.load_module_from_source(f'm{abs(hash(key))}', src, f'{HERE}/gen_{abs(hash(key))}.slang'); s.k[key] = s.d.create_compute_pipeline(s.d.link_program([m], [m.entry_point(entry)]))
        return s.k[key]
    def go(s, e, pipe, size, P={}, **v):
        with e.begin_compute_pass() as c:
            r = spy.ShaderCursor(c.bind_pipeline(pipe))
            for k, x in {**s.P, **P}.items(): r.P[k] = x
            for k, x in {**s.g, **s.f, 'lamps': s.lamps, 'objs': s.objb, 'tlas': s.tlas, 'lin': s.lin, **v}.items():
                if r.has_field(k): r[k] = x
            if r.has_field('pictures'):
                for i in range(4): r['pictures'][i] = s.pics[i] if i < len(s.pics) else s.out
            c.dispatch([*size, *([1] * (3 - len(size)))])
    def submit(s, e, wait=False): s.d.submit_command_buffer(e.finish()); wait and s.d.wait_for_idle()
    def _as(s, e, desc, kind, keep): z = s.d.get_acceleration_structure_sizes(desc); scratch = s.d.create_buffer(size=z.scratch_size, usage=U.unordered_access); a = s.d.create_acceleration_structure(kind=kind, size=z.acceleration_structure_size); e.build_acceleration_structure(desc=desc, dst=a, src=None, scratch_buffer=scratch); keep += [scratch, a]; return a

    def frame(s, t):
        """Everything of time t: points, normals, structures, lamps, camera."""
        S = s.S; s.t = t; V = s.rest.copy() if not hasattr(s, 'now') else s.now; N = s.nrm if hasattr(s, 'nrm') else np.concatenate([q.N for q in S.things]).astype(np.float32); e = s.d.create_command_encoder(); s.keep = []
        for i, q in enumerate(S.things):
            if q.at is None and s.blas[i] is not None: continue
            if q.at is not None: v = q.at(t); V[s.nv[i]:s.nv[i + 1]] = v; N[s.nv[i]:s.nv[i + 1]] = smooth_like(q, v)
            vb = s.buf(V[s.nv[i]:s.nv[i + 1]].ravel(), 12, s.bi); s.keep.append(vb)
            b = spy.AccelerationStructureBuildDesc({'inputs': [spy.AccelerationStructureBuildInputTriangles({'vertex_buffers': [spy.BufferOffsetPair(vb, 0)], 'vertex_format': FM.rgb32_float, 'vertex_count': len(q.V), 'vertex_stride': 12, 'index_buffer': s.ibs[i], 'index_format': spy.IndexFormat.uint32, 'index_count': len(q.F) * 3, 'flags': spy.AccelerationStructureGeometryFlags.opaque})], 'flags': spy.AccelerationStructureBuildFlags.prefer_fast_trace}); s.blas[i] = s._as(e, b, spy.AccelerationStructureKind.bottom_level, s.keep)
        il = s.d.create_acceleration_structure_instance_list(len(S.things)); s.keep.append(il)
        for i in range(len(S.things)): il.write(i, {'transform': spy.float3x4(np.eye(3, 4, dtype=np.float32)), 'instance_id': i, 'instance_mask': 128 | 1 << min(i, 6), 'instance_contribution_to_hit_group_index': 0, 'flags': spy.AccelerationStructureInstanceFlags.triangle_facing_cull_disable, 'acceleration_structure': s.blas[i].handle})
        s.tlas = s._as(e, spy.AccelerationStructureBuildDesc({'inputs': [il.build_input_instances()]}), spy.AccelerationStructureKind.top_level, s.keep); s.submit(e, True); s.now, s.nrm = V, N; s.g['V'], s.g['N'] = s.buf(V, 12), s.buf(N, 12)
        L = S.lamps(t); s.lamps = s.buf(np.array([l.row() for l in L], np.float32), 80); s.objb = s.buf(s.objs, 128); c = S.camera(t); f = lambda v, w=0.: [*map(float, v), float(w)]; ty = math.tan(c[4] / 2)
        s.P = dict(eye=f(c[0]), rx=f(c[1], ty * s.w / s.h), ry=f(c[2], ty), rz=f(c[3]), bg=f(S.bg, 2**S.ev), skyUp=f(S.sky[0]), skyDown=f(S.sky[1]), size=[s.w, s.h], lamps=len(L), n=0, seed=0, flags=0, objs=len(S.things), a=[0.] * 4, b=[0.] * 4); s.P['pass'] = 0
    def view(s):
        e = s.d.create_command_encoder(); e.clear_buffer(s.count); s.go(e, s.kernel('frame', 'csView', VIEW=1), (s.w, s.h), count=s.count); s.submit(e, True); s.extra = int(s.count.to_numpy().view(np.uint32)[0]); s.ns = s.px + s.extra; s.P['a'] = [float(s.ns), 0., 0., 0.]
    def over(s, pipe, chunk, P={}, **v):  # over all surfaces, in dispatches short enough for a shared card
        for o in range(0, s.ns, chunk * 64): e = s.d.create_command_encoder(); s.go(e, pipe, (min(chunk * 64, s.ns - o),), {**P, 'pass': o}, **v); s.submit(e)
        s.d.wait_for_idle()
    def light(s, n=64, seed=0): s.over(s.kernel('frame', 'csLight'), 4096, dict(n=n, seed=seed))
    def truth(s, spp, per=2, seed=1, chunk=4096):
        e = s.d.create_command_encoder(); e.clear_buffer(s.f['sT']); s.submit(e, True)
        for k in range(-(-spp // per)): s.over(s.kernel('frame', 'csWalk'), chunk, dict(n=per, seed=seed + k))
    def picture(s, B=None, flags=0): e = s.d.create_command_encoder(); s.go(e, s.kernel('frame', 'csShade'), (s.w, s.h), dict(flags=flags), outA=s.out, sB=B or s.f['sT']); s.submit(e, True); return s.out.to_numpy()[..., :3].copy()


def smooth_like(q, v):
    """Normals of moved points: by the triangles, with the corners split as at rest."""
    if not hasattr(q, '_w'):
        k = np.unique(np.concatenate([np.round(q.V, 9), np.round(q.N, 3)], 1), axis=0, return_inverse=True)[1].reshape(-1); from scipy.sparse import csr_matrix
        f = k[q.F].ravel(); q._w = csr_matrix((np.ones(len(f)), (f, np.repeat(np.arange(len(q.F)), 3))), shape=(k.max() + 1, len(q.F))); q._k = k
    n = np.cross(v[q.F[:, 1]] - v[q.F[:, 0]], v[q.F[:, 2]] - v[q.F[:, 0]]); m = q._w @ n; m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-30); return m[q._k]
def save(a, name): from PIL import Image; Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)).save(f'{OUT}/{name}'); return f'{OUT}/{name}'
def oklab(e):
    c = np.where(e <= .04045, e / 12.92, ((e + .055) / 1.055)**2.4); l = np.cbrt(c @ np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]]).T); return l @ np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]]).T
def differ(a, b): return np.linalg.norm(oklab(a) - oklab(b), axis=-1) * 100
