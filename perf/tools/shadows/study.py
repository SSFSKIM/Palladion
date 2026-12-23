"""The renderer of the study: draws a scene's frame, asks each way how much light arrives, shades, times."""
import math, os, sys
import numpy as np, slangpy as spy
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import scenes
from scenes import ROOT, Scene
HERE = os.path.dirname(os.path.abspath(__file__)); U, TU, FM = spy.BufferUsage, spy.TextureUsage, spy.Format
FG = int(os.environ.get('GROUP', 8)); REF = 8  # moments the geometry is known at; a map layer has its own beside them


def pattern(n, seed=1):
    """n points over lamp x pixel x shutter: a lattice whose every pair of axes is as evenly filled as a search finds; the first eight are spread."""
    best = None; k = np.arange(n)
    if n > 1:
        rng = np.random.default_rng(seed)
        for trial in range(400 if n <= 64 else 60):
            g = rng.integers(1, n, 4) if n > 2 else np.array([1, 1, 1, 1]); g = [x if math.gcd(int(x), n) == 1 else x + 1 for x in g]; X = np.stack([k / n] + [(k * x % n) / n for x in g], 1); s = 1e9
            for a, b, w in ((0, 1, 1.), (2, 3, 1.4), (0, 2, 1.6), (0, 3, 1.6), (1, 2, 1.6), (1, 3, 1.6), (0, 4, 1.8), (1, 4, 1.8)):
                d = X[1:, [a, b]]; d = np.minimum(d, 1 - d); s = min(s, w * np.sqrt((d**2).sum(1)).min())
            for a in np.linspace(0, math.pi, 12, False):  # straight edges at any angle: even steps
                q = np.sort(X[:, 0] * math.cos(a) + X[:, 1] * math.sin(a)); s = min(s, 1.6 / (n**.5) / max(np.diff(q).max() / (q[-1] - q[0]) * n**.5, 1e-3))
            if best is None or s > best[0]: best = (s, X)
        X = best[1]
    else: X = np.full((1, 5), .5)
    X = np.concatenate([X[:, :4], X[:, 4:]], 1) + .5 / n
    o = [0]; left = set(range(1, n))
    while left:  # farthest first
        L = np.array(sorted(left)); d = np.abs(X[L][:, None, :2] - X[o][None, :, :2]); d = np.minimum(d, 1 - d); i = int(L[np.argmax((d**2).sum(2).min(1))]); o.append(i); left.discard(i)
    return X[o] % 1


def net(n, per, seed=0):
    """n points of a scrambled Sobol sequence, in order: every aligned run of 4, 16, 64 is itself well spread. The best of a few scrambles by its runs of `per`."""
    from scipy.stats import qmc
    best = None
    for k in range(200):
        X = qmc.Sobol(5, scramble=True, seed=k + 1000 * seed).random(n); s = 0
        for m in {per, min(per * 4, n), n}:
            Y = X[:m]; d = np.abs(Y[:, None, :2] - Y[None, :, :2]); r = np.sqrt((d**2).sum(2)) + np.eye(m) * 9; e = np.sqrt(((np.abs(Y[:, None, 2:4] - Y[None, :, 2:4]))**2).sum(2)) + np.eye(m) * 9; s += r.min() * m**.5 + .5 * e.min() * m**.5
        if best is None or s > best[0]: best = (s, X)
    return best[1]


def nested(n, per, seed=0):
    """Four runs of n points each; the k-th of every run lies in the same small cell of the lamp. So one of each k is even whichever runs they come from, and all four are finer."""
    X = net(4 * n, per, seed); b = int(math.log2(n)); cx, cy = 1 << (b + 1) // 2, 1 << b // 2; cell = lambda Y: np.floor(Y[:, 0] * cx).astype(int) * cy + np.floor(Y[:, 1] * cy).astype(int); first = cell(X[:n]); out = [X[:n]]; assert len(set(first)) == n
    for r in range(1, 4): Y = X[r * n:(r + 1) * n]; at = {int(c): i for i, c in enumerate(cell(Y))}; out.append(Y[[at[int(c)] for c in first]])
    return np.concatenate(out)


def disc(u):
    o = u * 2 - 1; x, y = o[:, 0], o[:, 1]; a = np.abs(x) > np.abs(y); r = np.where(a, x, y); f = np.where(a, math.pi / 4 * y / np.where(x == 0, 1, x), math.pi / 2 - math.pi / 4 * x / np.where(y == 0, 1, y)); return np.stack([r * np.cos(f), r * np.sin(f)], 1)


def vogel(n, sun):
    k = np.arange(n); g = k * 2.399963; r = np.sqrt((k + .5) / n)
    if sun: return np.stack([r * np.cos(g), r * np.sin(g)], 1)
    return np.stack([(k + .5) / n, (k * .7548776662 + .5) % 1], 1) * 2 - 1


def blue(n=64, ch=4):
    """Blue noise by void and cluster, a channel each; kept on disk."""
    p = f'{ROOT}/blue{n}.npy'
    if os.path.exists(p): return np.load(p)
    y, x = np.mgrid[0:n, 0:n]; d = np.minimum(x, n - x)**2 + np.minimum(y, n - y)**2; K = np.fft.fft2(np.exp(-d / (2 * 1.9**2))); out = []
    for c in range(ch):
        rng = np.random.default_rng(c); b = np.zeros((n, n), bool); b.ravel()[rng.choice(n * n, n * n // 10, False)] = True; E = lambda b: np.fft.ifft2(np.fft.fft2(b) * K).real
        while True:
            e = E(b); i = np.argmax(np.where(b, e, -1)); b.ravel()[i] = False; e = E(b); j = np.argmin(np.where(b, 9e9, e)); b.ravel()[j] = True
            if i == j: break
        r = np.zeros(n * n); q = b.copy(); m = int(b.sum())
        for k in range(m - 1, -1, -1): i = np.argmax(np.where(q, E(q), -1)); q.ravel()[i] = False; r[i] = k
        q = b.copy()
        for k in range(m, n * n): i = np.argmin(np.where(q, 9e9, E(q))); q.ravel()[i] = True; r[i] = k
        out.append((r + .5) / (n * n))
    a = np.stack(out, 1).reshape(n, n, ch).astype(np.float32); np.save(p, a); return a


class Way:
    """One way to a soft shadow, by its settings."""
    def __init__(s, name, kind, **k): s.name, s.kind, s.k = name, kind, k


class Study:
    def __init__(s, scene, w=1920, h=1080, mapsize=2048, mapfmt='d16_unorm', glass=float(os.environ.get('GLASSA', 0)), lamps=None):
        s.d = spy.Device(shader_cache_path=os.environ.get('SHADERS'), module_cache_path=os.environ.get('SHADERS'), type=spy.DeviceType.metal if sys.platform == 'darwin' else spy.DeviceType.vulkan, enable_debug_layers=bool(os.environ.get('DBG')), compiler_options={'include_paths': [HERE], 'disable_warnings': ['30081', '41016']})
        s.S = S = Scene(scene); s.w, s.h, s.mapsize, s.mapfmt = w, h, mapsize, getattr(FM, mapfmt); d = s.d; sr = U.shader_resource; s.glassA = glass
        if lamps is not None: S.L = [S.L[i] for i in lamps]; S.lamps = lambda t: S.L
        s.nl = len(S.L); s.k, s.rp = {}, {}
        buf = lambda a, st, u=sr: d.create_buffer(usage=u, struct_size=st, data=np.ascontiguousarray(a))
        s.F = S.F.ravel(); s.g = dict(V=buf(S.V, 12), N=buf(S.N, 12), G=buf(S.G.astype(np.uint32), 4), F=buf(s.F, 4), M=buf(S.M.astype(np.uint32), 4), mats=buf(S.mats, 48))
        s.ib = d.create_buffer(usage=U.index_buffer, data=s.F); s.q = d.create_query_pool(spy.QueryType.timestamp, 64)
        s.fit(); s.blue = d.create_texture(format=FM.rgba32_float, width=64, height=64, usage=TU.shader_resource, data=blue())
        lin = spy.TextureFilteringMode.linear; pt = spy.TextureFilteringMode.point; cl = spy.TextureAddressingMode.clamp_to_edge
        s.cmp = d.create_sampler(min_filter=lin, mag_filter=lin, mip_filter=lin, reduction_op=spy.TextureReductionOp.comparison, comparison_func=spy.ComparisonFunc.less_equal, address_u=cl, address_v=cl, address_w=cl)
        s.pt = d.create_sampler(min_filter=pt, mag_filter=pt, mip_filter=pt, address_u=cl, address_v=cl, address_w=cl); s.lin = d.create_sampler(min_filter=lin, mag_filter=lin, mip_filter=pt, address_u=cl, address_v=cl, address_w=cl)
        s.targets(); s.ray_static(); s.maps, s.need, s.pats = {}, {}, {}

    # ---- geometry of the lamps' maps
    def fit(s):
        S = s.S; s.L0 = []; P = S.castP; ts = np.linspace(0, 5, 11) if S.lamps(0)[0].w.tolist() != S.lamps(5)[0].w.tolist() else [0.]; s.sunmoves = len(ts) > 1; hx = np.zeros((s.nl, 2)); s.zr = [[1e9, -1e9] for _ in range(s.nl)]
        ctr = (P.min(0) + P.max(0)) / 2
        for t in ts:
            for j, L in enumerate(S.lamps(t)):
                D, x = s.project(L, P, ctr); hx[j] = np.maximum(hx[j], (x[:, :2].max(0) - x[:, :2].min(0)) / 2); s.zr[j] = [min(s.zr[j][0], x[:, 2].min()), max(s.zr[j][1], x[:, 2].max())]
        s.half, s.ctr = hx.max(1) * 1.02, ctr  # square windows
    def project(s, L, P, ctr):
        q = (P - L.at) @ np.stack([L.u, L.v, L.w], 1); D = float((ctr - L.at) @ L.w); r = []
        for a in ((-1, -1), (1, -1), (-1, 1), (1, 1)):
            a = np.array(a) * L.half; r.append(q[:, :2] + a * (q[:, 2:] - D) if L.sun else q[:, :2] * D / q[:, 2:] + a * (1 - D / q[:, 2:]))
        return D, np.concatenate([np.concatenate(r), np.tile(q[:, 2:], (4, 1))], 1)
    def lampdata(s, t):
        o = []
        for j, L in enumerate(s.S.lamps(t)):
            D, x = s.project(L, s.S.castP, s.ctr); c = (x[:, :2].max(0) + x[:, :2].min(0)) / 2; tx = 2 * s.half[j] / s.mapsize * 16; c = np.round(c / tx) * tx; n, f = s.zr[j]; m = .02 * (f - n)
            o.append([*L.at, float(L.sun), *L.u, L.half[0], *L.v, L.half[1], *L.w, D, *c, s.half[j], s.half[j], *(L.E / (1.2 if L.sun else 1)), n - m, f + m, n, f, 0])
        return np.array(o, np.float32)

    # ---- textures of the picture
    def tex(s, fmt, layers=0, w=None, h=None, **k): return s.d.create_texture(format=fmt, width=w or s.w, height=h or s.h, usage=k.pop('usage', TU.unordered_access | TU.shader_resource), **({'array_length': layers, 'type': spy.TextureType.texture_2d_array} if layers else {}), **k)
    def targets(s):
        f32, f16 = FM.rgba32_float, FM.rgba16_float
        s.ids = s.d.create_texture(type=spy.TextureType.texture_2d_ms, format=FM.r32_uint, width=s.w, height=s.h, sample_count=4, usage=TU.render_target | TU.shader_resource); s.dep = s.d.create_texture(type=spy.TextureType.texture_2d_ms, format=FM.d32_float, width=s.w, height=s.h, sample_count=4, usage=TU.depth_stencil)
        s.tP, s.tG, s.tN, s.tC = s.tex(f32, 4), s.tex(f16, 4), s.tex(f16, 4), s.tex(FM.r32_uint); s.amb = s.tex(f16, 4); s.v = [s.tex(f16, 4) for _ in range(3)]; s.D = [s.tex(f16, 4) for _ in range(2)]; s.acc = s.tex(f32, 8); s.surf = dict(tP=s.tP, tG=s.tG, tN=s.tN, tC=s.tC); s.tK = s.tex(FM.rg32_uint, 4)

    # ---- running kernels
    def kernel(s, file, entry, **D):
        key = (file, entry, *sorted((a, repr(b)) for a, b in D.items()))
        if key not in s.k:
            src = '#define APPLE 1\n' * (sys.platform == 'darwin') + ''.join(f'#define {a} {b}\n' for a, b in D.items()) + f'#include "{file}.slang"\n'; m = s.d.load_module_from_source(f'm{abs(hash(key))}', src, f'{HERE}/gen_{abs(hash(key))}.slang'); s.k[key] = s.d.create_compute_pipeline(s.d.link_program([m], [m.entry_point(entry)]))
        return s.k[key]
    def go(s, e, pipe, size, P={}, **v):
        with e.begin_compute_pass() as c:
            r = spy.ShaderCursor(c.bind_pipeline(pipe)); s.bind(r, P, v); c.dispatch_compute_indirect(spy.BufferOffsetPair(size[0], size[1])) if isinstance(size[0], spy.Buffer) else c.dispatch([*size, *([1] * (3 - len(size)))])
    def bind(s, r, P, v):
        for k, x in {**s.P, **P}.items(): r.P[k] = x
        for k, x in {**s.g, **s.fr, **v}.items():
            if r.has_field(k):
                if isinstance(x, list) and (k in ('stillM', 'moversM', 'keyK', 'keyA', 'keyQ', 'tlasE') or k[-1] in 'MA' and k != 'keys'):
                    for i, y in enumerate(x): r[k][i] = y
                else: r[k] = x
    def submit(s, e): s.d.submit_command_buffer(e.finish())
    def clear(s, *t):
        e = s.d.create_command_encoder()
        for x in t: e.clear_texture_float(x, clear_value=spy.float4(0))
        s.submit(e)

    # ---- a frame's own data
    def frame(s, t, shutter=0.):
        """Moments 0 to 7 across the shutter (in seconds) that opens at t, then a moment for every layer of any map."""
        S = s.S; s.t = t; nm = REF + 128; s.nm = nm; tm = [t + shutter * (m + .5) / REF for m in range(REF)]; s.shutter = shutter
        X = lambda ts: np.stack([np.concatenate([g(x) for g in S.groups]) for x in ts]).astype(np.float32)
        s.setmoments = lambda own: s._moments(tm + [t + shutter * float(x) for x in own], X)
        s.setmoments([.5]); c = S.cam(t); f = lambda v, w=0.: [*map(float, v), float(w)]; ty = math.tan(c[4] / 2)
        s.camnow = c; bg = S.bg or (0, 0, 0)
        s.P = dict(eye=f(c[0]), rx=f(c[1], ty * s.w / s.h), ry=f(c[2], ty), rz=f(c[3]), bg=f(bg, 2**S.ev), sky=f(S.sky), fill=f(S.fill, S.reach), look=[S.look['power'], S.look['sat'], 0., 0.], size=[s.w, s.h], kind=S.kind, lamps=s.nl, n=0, spp=1, moments=nm, groups=getattr(S, 'ngroups', len(S.groups)), frame=0, moment=0, flags=0, a=[0.] * 4, b=[0.] * 4); s.P['pass'] = 0
        s.fr['lamps'] = s.d.create_buffer(usage=U.shader_resource, struct_size=112, data=s.lampdata(t))
    fr = {}
    def _moments(s, ts, X):
        s.fr = {**s.fr, 'times': s.d.create_buffer(usage=U.shader_resource, struct_size=4, data=np.array(ts, np.float32)), 'xf': s.d.create_buffer(usage=U.shader_resource, struct_size=16, data=X(ts).reshape(-1, 4))}

    # ---- drawing
    def pipe(s, vs, fs, file, **k):
        key = (vs, fs, str(k))
        if key not in s.rp: s.rp[key] = s.d.create_render_pipeline(s.d.load_program(f'{file}.slang', [vs, fs]), None, rasterizer=dict(cull_mode=spy.CullMode.none, front_face=spy.FrontFaceMode.counter_clockwise, **k.pop('raster', {})), **k)
        return s.rp[key]
    def view(s, e, moment=0, still=False):
        p = s.pipe('vsView', 'fsView', 'picture.slang'.split('.')[0], targets=[dict(format=FM.r32_uint)], depth_stencil=dict(format=FM.d32_float, depth_test_enable=True, depth_write_enable=True, depth_func=spy.ComparisonFunc.greater), multisample=dict(sample_count=4))
        with e.begin_render_pass(dict(color_attachments=[dict(view=s.ids.create_view(), load_op=spy.LoadOp.clear, store_op=spy.StoreOp.store, clear_value=[0, 0, 0, 0])], depth_stencil_attachment=dict(view=s.dep.create_view(), depth_load_op=spy.LoadOp.clear, depth_store_op=spy.StoreOp.dont_care, depth_clear_value=0.))) as r:
            s.bind(spy.ShaderCursor(r.bind_pipeline(p)), dict(moment=moment), {}); r.set_render_state(dict(viewports=[spy.Viewport.from_size(s.w, s.h)], scissor_rects=[spy.ScissorRect.from_size(s.w, s.h)], index_buffer=s.ib, index_format=spy.IndexFormat.uint32)); r.draw_indexed(dict(vertex_count=3 * sum(s.S.n[:2]) if still else len(s.F), instance_count=1))
        s.go(e, s.kernel('picture', 'csSurfaces'), (s.w, s.h), dict(moment=moment), ids=s.ids, outP=s.tP, outG=s.tG, outN=s.tN, outC=s.tC); s.go(e, s.kernel('shadow', 'csKeys'), (s.w, s.h), dict(moment=moment), outK=s.tK, **s.surf)

    def pat(s, n, lampdisc=None):
        if n not in s.pats:
            X = pattern(n); sun = s.S.L[0].sun; a = np.zeros((n, 8), np.float32); a[:, :2] = disc(X[:, :2]) if sun else X[:, :2] * 2 - 1; a[:, 2:4] = X[:, 2:4] - .5; a[:, 4] = X[:, 4]; s.pats[n] = (s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=a), a)
        return s.pats[n]
    def raypat(s, n):  # in the unit square: moved by the noise of the pixel, then put on the lamp
        if ('r', n) not in s.pats: X = pattern(n); a = np.zeros((n, 8), np.float32); a[:, :2] = X[:, :2] * 2 - 1; a[:, 2:4] = X[:, 2:4] - .5; a[:, 4] = X[:, 4]; s.pats['r', n] = (s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=a), a)
        return s.pats['r', n]
    def sharepat(s, n, per, sun, wide=False, seed=0):
        k = ('s', n, per, sun, wide, seed)
        if k not in s.pats: X = nested(n, per, seed) if wide else net(n, per); n = len(X); a = np.zeros((n, 8), np.float32); a[:, :2] = disc(X[:, :2]) if sun else X[:, :2] * 2 - 1; a[:, 2:4] = X[:, 2:4] - .5; a[:, 4] = X[:, 4]; s.pats[k] = (s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=a), a)
        return s.pats[k]
    def filterpat(s, search, taps):
        k = ('f', search, taps)
        if k not in s.pats: sun = s.S.L[0].sun; X = pattern(max(taps, 8)); a = np.zeros((search + taps, 8), np.float32); a[:search, :2] = vogel(search, sun); a[search:, :2] = vogel(taps, sun); a[search:, 2:4] = X[:taps, 2:4] - .5; s.pats[k] = (s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=a), a)
        return s.pats[k]

    def map(s, name, layers, size=None, mips=5):
        key = (name, size or s.mapsize, mips); s.need[key] = max(s.need.get(key, 0), layers)  # ways share one array of the largest length asked for
        if key in s.maps and s.maps[key].array_length < layers: del s.maps[key]
        if key not in s.maps: s.maps[key] = s.d.create_texture(type=spy.TextureType.texture_2d_array, format=s.mapfmt, width=key[1], height=key[1], array_length=s.need[key], mip_count=mips, usage=TU.depth_stencil | TU.shader_resource)
        return s.maps[key]
    def draw_map(s, e, tex, n, which, centre, pat, mips=5, layers=None):
        """which: 'still' (what casts and stands still) or 'moving'. Every level is drawn, none is filtered from another."""
        a, b, c = s.S.n; first, cnt = (a, b) if which == 'still' else (0, a + b) if which == 'all' else (a + b, c); size = tex.width; layers = layers or n * s.nl
        k = ('none', size, mips)  # slang-rhi takes the number of layers from a colour target alone: one that is never written
        if k not in s.maps or s.maps[k].array_length < layers: s.maps.pop(k, None); s.maps[k] = s.d.create_texture(type=spy.TextureType.texture_2d_array, format=FM.r8_unorm, width=size, height=size, array_length=max(layers, tex.array_length), mip_count=mips, usage=TU.render_target)
        p = s.pipe('vsMap', 'fsMap', 'maps', targets=[dict(format=FM.r8_unorm, write_mask=spy.RenderTargetWriteMask.none)], depth_stencil=dict(format=s.mapfmt, depth_test_enable=True, depth_write_enable=True, depth_func=spy.ComparisonFunc.less), raster=dict(depth_clip_enable=False))
        for m in range(mips):
            z = size >> m
            with e.begin_render_pass(dict(color_attachments=[dict(view=s.maps[k].create_view(mip=m, mip_count=1, layer=0, layer_count=layers), load_op=spy.LoadOp.dont_care, store_op=spy.StoreOp.dont_care)], depth_stencil_attachment=dict(view=tex.create_view(mip=m, mip_count=1, layer=0, layer_count=layers), depth_load_op=spy.LoadOp.clear, depth_store_op=spy.StoreOp.store, depth_clear_value=1.))) as r:
                if cnt: s.bind(spy.ShaderCursor(r.bind_pipeline(p)), dict(n=n, flags=1 if centre else 0), dict(pat=pat)); r.set_render_state(dict(viewports=[spy.Viewport.from_size(z, z)], scissor_rects=[spy.ScissorRect.from_size(z, z)], index_buffer=s.ib, index_format=spy.IndexFormat.uint32)); r.draw_indexed(dict(vertex_count=cnt * 3, instance_count=layers, start_index_location=first * 3))

    # ---- rays
    def _as(s, e, desc, kind, keep):
        z = s.d.get_acceleration_structure_sizes(desc); scratch = s.d.create_buffer(size=z.scratch_size, usage=U.unordered_access); a = s.d.create_acceleration_structure(kind=kind, size=z.acceleration_structure_size); e.build_acceleration_structure(desc=desc, dst=a, src=None, scratch_buffer=scratch); keep += [scratch, a]; s.assize = z.acceleration_structure_size; return a
    def _tri(s, vb, nv, ib, ni, fast=True, off=0, geom=spy.AccelerationStructureGeometryFlags.opaque): return spy.AccelerationStructureBuildDesc({'inputs': [spy.AccelerationStructureBuildInputTriangles({'vertex_buffers': [spy.BufferOffsetPair(vb, off)], 'vertex_format': FM.rgb32_float, 'vertex_count': nv, 'vertex_stride': 12, 'index_buffer': ib, 'index_format': spy.IndexFormat.uint32, 'index_count': ni, 'flags': geom})], 'flags': spy.AccelerationStructureBuildFlags.prefer_fast_trace if fast else spy.AccelerationStructureBuildFlags.prefer_fast_build})
    def ray_static(s):
        bi = U.shader_resource | U.acceleration_structure_build_input; a, b, c = s.S.n; f = s.S.F; s.keep = []; s.blasF = s.blasS = None
        def blas(f, V=None, flags=spy.AccelerationStructureGeometryFlags.opaque):  # with its own vertices alone: a few triangles over a large vertex buffer lose the device here
            u, inv = np.unique(f, return_inverse=True); vb = s.d.create_buffer(usage=bi, data=np.ascontiguousarray((s.S.V if V is None else V)[u]).ravel()); ib = s.d.create_buffer(usage=bi, data=inv.astype(np.uint32).ravel()); e = s.d.create_command_encoder(); r = s._as(e, s._tri(vb, len(u), ib, len(f) * 3, geom=flags), spy.AccelerationStructureKind.bottom_level, s.keep); s.submit(e); s.d.wait_for_idle(); s.keep += [vb, ib]; return r
        if a: s.blasF = blas(f[:a])
        s.assize = 0
        if b: s.blasS = blas(f[a:a + b])
        s.stillAS = s.assize
        if s.S.glass is not None and s.glassA > 0: o = s.S.glass; s.blasGlass = blas(np.asarray(o[2]), np.asarray(o[1], np.float32), spy.AccelerationStructureGeometryFlags.none)
        mt = f[a + b:]; mg = s.S.G[mt[:, 0]] if c else np.zeros(0, int); bends = (mg == 1) & (s.S.kind == 2)
        s.blasG = {int(g): blas(mt[(mg == g) & ~bends]) for g in np.unique(mg[~bends])}  # what moves as a whole: built once, placed each frame
        s.ndeform = int(bends.sum())
        if s.ndeform:
            u, inv = np.unique(mt[bends], return_inverse=True); s.moveV = s.d.create_buffer(usage=U.shader_resource, struct_size=4, data=u.astype(np.uint32)); s.nmove = len(u); s.moveIB = s.d.create_buffer(usage=bi, data=inv.astype(np.uint32).ravel()); s.movePos = s.d.create_buffer(usage=bi | U.unordered_access, size=12 * len(u) * REF, struct_size=12); s.refits = {}
    def rays(s, e, fast=True, moments=REF, bend=None, refit=False, parted=False):
        """The structure of a frame: still things and the shapes of rigid ones once, placed at each moment; what bends is built at `bend` moments. The mask tells moments apart."""
        keep = []; eye = np.eye(3, 4, dtype=np.float32); inst = lambda b, m, x=eye: {'transform': spy.float3x4(np.asarray(x, np.float32)), 'instance_id': 0, 'instance_mask': m, 'instance_contribution_to_hit_group_index': 0, 'flags': spy.AccelerationStructureInstanceFlags.triangle_facing_cull_disable, 'acceleration_structure': b.handle}; I = [inst(s.blasS, 255)] if s.blasS else []; every = lambda m, n: sum(1 << q for q in range(REF) if q * n // REF == m)
        for g, b in s.blasG.items():
            for m in range(moments): I.append(inst(b, every(m, moments), s.S.groups[g](s.t + s.shutter * (m * REF // moments + .5) / REF)))
        if s.ndeform:
            nb = bend or moments; kind = spy.AccelerationStructureKind.bottom_level
            for m in range(nb): s.go(e, s.kernel('maps', 'csPlace'), (s.nmove,), dict(n=s.nmove, moment=m * REF // nb, **{'pass': m * s.nmove}), outPos=s.movePos, moveV=s.moveV)
            for m in range(nb):
                d = s._tri(s.movePos, s.nmove, s.moveIB, s.ndeform * 3, fast, off=12 * s.nmove * m)
                if not refit: b = s._as(e, d, kind, keep)
                elif m not in s.refits: d.flags = d.flags | spy.AccelerationStructureBuildFlags.allow_update; b = s._as(e, d, kind, s.keep); s.refits[m] = (b, s.d.create_buffer(size=s.d.get_acceleration_structure_sizes(d).scratch_size, usage=U.unordered_access))
                else: b, scratch = s.refits[m]; d.flags = d.flags | spy.AccelerationStructureBuildFlags.allow_update; d.mode = spy.AccelerationStructureBuildMode.update; e.build_acceleration_structure(desc=d, dst=b, src=b, scratch_buffer=scratch)
                I.append(inst(b, every(m, nb)))
        out = []; F = [inst(s.blasF, 255)] if s.blasF else []; still = int(s.blasS is not None); movers = I[still:]
        if s.S.glass is not None and s.glassA > 0: I.append(inst(s.blasGlass, 255))
        for J in (I, [x for x in I if not (s.glassA > 0 and x is I[-1])] + F)[:1 if refit or bend or moments != REF else 2]:
            il = s.d.create_acceleration_structure_instance_list(len(J)); [il.write(k, x) for k, x in enumerate(J)]; out.append(s._as(e, spy.AccelerationStructureBuildDesc({'inputs': [il.build_input_instances()]}), spy.AccelerationStructureKind.top_level, keep)); keep.append(il)
        def top(J): il = s.d.create_acceleration_structure_instance_list(len(J)); [il.write(k, x) for k, x in enumerate(J)]; a = s._as(e, spy.AccelerationStructureBuildDesc({'inputs': [il.build_input_instances()]}), spy.AccelerationStructureKind.top_level, keep); keep.append(il); return a
        if parted: s.tlasM = top(movers) if movers else None; s.tlasS = top(I[:still] + F); s.tlasC = top(I[:still]) if still else None
        s.framekeep = keep; s.tlas, s.tlasA = out[0], out[-1]

    # ---- the answers
    def exact(s, spp=1024, per=32, out=None, first=0):
        s.clear(s.acc); k = s.kernel('shadow', 'csExact', MAPSIZE=s.mapsize, METHOD=9, GLASS=int(s.glassA > 0), GLASSALPHA=s.glassA)
        for i in range(spp // per): e = s.d.create_command_encoder(); s.go(e, k, (s.w, s.h), dict(spp=per, moment=s.vm, **{'pass': i + first}), acc=s.acc, tlas=s.tlas, **s.surf); s.submit(e)
        s.mean(out)
    def mean(s, out): e = s.d.create_command_encoder(); s.go(e, s.kernel('shadow', 'csMean', MAPSIZE=s.mapsize, METHOD=9), (s.w, s.h, 4), tAcc=s.acc, outV=out); s.submit(e); s.d.wait()
    def skydirs(s, n):
        """n directions over the whole sky, evenly, as suns of no size, each with a map of its own over all that casts."""
        i = np.arange(n) + .5; z = i / n; f = i * 2.399963; r = np.sqrt(1 - z * z); o = []; P = s.S.castP; ctr = (P.min(0) + P.max(0)) / 2; from scenes import Sun
        for d in np.stack([r * np.cos(f), r * np.sin(f), z], 1): L = Sun(d, 1e-4, 0, (0, 0, 0)); L.half = np.zeros(2); q = (P - L.at) @ np.stack([L.u, L.v, L.w], 1); a, b = q.min(0), q.max(0); h = float((b - a)[:2].max() / 2 * 1.02); m = .02 * (b - a)[2]; o.append([0, 0, 0, 1, *L.u, 0, *L.v, 0, *L.w, float((ctr) @ L.w), *((a + b) / 2)[:2], h, h, 0, 0, 0, a[2] - m, b[2] + m, a[2], b[2], 0])
        return s.d.create_buffer(usage=U.shader_resource, struct_size=112, data=np.array(o, np.float32))
    def sky(s, W):
        """The parts of a way to the sky's light: what is made once or per frame, and the pixels, which leave their answer in v[1] or v[0]."""
        k = W.k; mo = dict(moment=s.vm); z = (s.w, s.h); parts = {}
        if W.kind == 'skycoarse':
            W.pat, _ = s.sharepat(k['n'] * 16, k['n'], False, True); full = s.fastroom(); low = s.fastroom(s.w // k['coarse'], s.h // k['coarse']); s.f = full; e = s.d.create_command_encoder(); s.pack(e); s.submit(e); out = full['V']; W.rooms = low, full
            if 'nearn' in k: out = W.out = s.tex(FM.rgb10a2_unorm, 4); W.near = Way('near', 'rays', n=k['nearn'], part=1, keen=1., own=k.get('nearown', 16)); W.near.pat, _ = s.sharepat(k['nearn'] * 16, k['nearn'], False, True)
            def f(e): s.f = full; s.skycoarse(e, W, low, full)
        elif W.kind == 'skyfast':
            W.pat, _ = s.sharepat(k['n'] * 16, k['n'], False, True); room = s.fastroom(); e = s.d.create_command_encoder(); s.f = room; s.pack(e); s.submit(e); out = room['V']
            def f(e): s.f = room; s.fast(e, W, sky=True)
        elif W.kind == 'skyrays':
            pat, _ = s.sharepat(k['n'] * 16, k['n'], False, True); K = dict(METHOD=9, SHARE=4, WIDE=1, SAMPLES=k['n'], SKYWIDE=k.get('w', 1.)); out = s.v[1]
            def f(e): s.go(e, s.kernel('shadow', 'csSkyRays', **K), z, mo, tlas=s.tlasA, pat=pat, outV=s.v[1], outD=s.D[0], **s.surf); s.shares(e, s.v[1], mo, .5, pat, k.get('own', 32), 1, k.get('keen', 1.), k.get('keen', 1.), sky=1)
        elif W.kind == 'skymaps':
            n, size = k['n'], k['size']; dirs = s.skydirs(n); tex = s.map('sky', n, size, 5); lam = dict(s.fr); out = s.v[0]; pat = s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=np.zeros((1, 8), np.float32))
            def make(e): old = s.fr; s.fr = {**old, 'lamps': dirs}; s.draw_map(e, tex, 1, 'all', False, pat, 5, n); s.fr = old
            parts['still maps'] = make
            if s.S.n[2]: tm = s.map('skym', n, size, 5); 
            def moving(e): old = s.fr; s.fr = {**old, 'lamps': dirs}; s.draw_map(e, tm, 1, 'moving', False, pat, 5, n); s.fr = old
            if s.S.n[2]: parts['moving maps'] = moving
            def f(e):
                v = dict(stillM=[tex.create_view(mip=m, mip_count=1) for m in range(5)]);
                if s.S.n[2]: v['moversM'] = [tm.create_view(mip=m, mip_count=1) for m in range(5)]
                sh = k.get('share', 0)
                if sh: v['outD'] = s.D[0]
                s.go(e, s.kernel('shadow', 'csSkyMaps', METHOD=9, PLANE=1, SHARE=sh, WIDE=0, MAPSIZE=size, MOVERS=int(s.S.n[2] > 0), SKYLIFT=k.get('lift', .3)), z, {**mo, 'n': n}, dirs=dirs, outV=s.v[1 if sh else 0], pointS=s.pt, linS=s.lin, **v, **s.surf)
                if sh: s.shares(e, s.v[1], mo, wide=1); s.go(e, s.kernel('shadow', 'csRatio', METHOD=9), z, mo, inV=s.v[1], outV=s.v[0], **s.surf)
        else:
            out = s.v[0]
            def f(e): s.go(e, s.kernel('shadow', 'csSkyScreen', METHOD=9, SLICES=k['slices'], STEPS=k['steps']), z, mo, blue=s.blue, outV=s.v[0], **s.surf)
        parts['pixels'] = f; return parts, out
    def ambient(s, spp=256):
        s.clear(s.acc); k = s.kernel('shadow', 'csAmbient', MAPSIZE=s.mapsize, METHOD=9)
        for i in range(spp // 32): e = s.d.create_command_encoder(); s.go(e, k, (s.w, s.h), dict(spp=32, moment=s.vm, **{'pass': i}), acc=s.acc, tlas=s.tlasA, **s.surf); s.submit(e)
        s.mean(s.amb)

    def prepare(s, W):
        """What a way needs before any pixel: patterns and maps. Returns the parts, each a function of an encoder, by name."""
        k = W.k; n = k.get('n', 16); size = k.get('map', s.mapsize); mv = s.S.n[2] > 0; W.parts = {}; mips = k.get('mips', 5); s.ways = getattr(s, 'ways', {})
        if W.kind == 'filter':
            W.pat, a = s.filterpat(k['search'], k['taps']); W.still = s.map('A', s.nl, size, mips); W.parts['still maps'] = lambda e: s.draw_map(e, W.still, 1, 'still', True, W.pat, mips)
            if mv: ml = k.get('layers', REF); W.movers = s.map('Am', s.nl * ml, size, mips); W.parts['moving maps'] = lambda e: s.draw_map(e, W.movers, ml, 'moving', True, W.pat, mips)
        if W.kind == 'points':
            W.pat, a = s.sharepat(n, k['taps'], s.S.L[0].sun) if k.get('share') else s.pat(n); W.own = a[:, 4]; W.still = s.map('D', s.nl * n, size, mips); W.parts['still maps'] = lambda e: s.draw_map(e, W.still, n, 'still', False, W.pat, mips)
            if mv: W.movers = s.map('Dm', s.nl * n, size, mips); W.parts['moving maps'] = lambda e: s.draw_map(e, W.movers, n, 'moving', False, W.pat, mips)
            if k.get('atlas'):
                side = round(n**.5); assert side * side == n
                def cut(e, src, dst):
                    for m in range(mips): z = size >> m; s.go(e, s.kernel('shadow', 'csAtlas', ATLAS=side, LAMPSN=s.nl, METHOD=9, MAPSIZE=size), (dst[m].width, dst[m].height, s.nl), dict(n=m, a=[float(z), 0., 0., 0.]), stillM=[src.create_view(mip=q, mip_count=1) for q in range(5)], outAtlas=dst[m])
                def room(name): 
                    o = []
                    for m in range(mips):
                        key = (name, n, size, m); w = -(-(size >> m) // 126) * side * 128
                        if key not in s.maps: s.maps[key] = s.tex(FM.r16_unorm, s.nl, w, w)  # a layer a lamp: one under another they pass the 16,384 texels Metal allows
                        o.append(s.maps[key])
                    return o
                W.stillA = room('Da'); f = W.parts['still maps']; W.parts['still maps'] = lambda e, f=f: (f(e), cut(e, W.still, W.stillA))
                if mv: W.moversA = room('Dma'); g = W.parts['moving maps']; W.parts['moving maps'] = lambda e, g=g: (g(e), cut(e, W.movers, W.moversA))
        if W.kind == 'rays': W.pat, a = s.sharepat(n * k['share']**2, n, False, bool(k.get('wide'))) if k.get('share') else s.raypat(n)
    def ask(s, e, W, out, moment=0):
        """The pixels' part of a way, into out."""
        k = W.k
        if k.get('fast'): s.vm = moment; s.pack(e) if out is not None else 0; s.fast(e, W); return
        if W.kind == 'exact': s.submit(e); s.exact(k['spp'], out=out, first=777); return s.d.create_command_encoder()
        mv = int(s.S.n[2] > 0); D = dict(MAPSIZE=k.get('map', s.mapsize), MOVERS=mv, GLASS=int(s.glassA > 0), GLASSALPHA=s.glassA); size = (s.w, s.h); mo = dict(moment=moment)
        if W.kind in ('filter', 'points'):
            v = dict(still=W.still, cmp=s.cmp, pointS=s.pt, linS=s.lin, pat=W.pat, blue=s.blue, outV=out, **s.surf); 
            if mv: v['movers'] = W.movers
            if k.get('plane'):
                D['PLANE'] = 1; v['stillM'] = [W.still.create_view(mip=min(m, W.still.mip_count - 1), mip_count=1) for m in range(5)]
                if mv: v['moversM'] = [W.movers.create_view(mip=min(m, W.still.mip_count - 1), mip_count=1) for m in range(5)]
            if k.get('atlas'):
                D.update(ATLAS=round(k['n']**.5), LAMPSN=s.nl); [v.pop(q, None) for q in ('stillM', 'moversM')]; v['stillA'] = W.stillA
                if mv: v['moversA'] = W.moversA
            if s.glassA > 0: v['glassMap'] = s.glassTex
            for q in ('BIAS', 'LODBIAS', 'WIDEN'):
                if q in k: D[q] = k[q]
            if W.kind == 'filter': D.update(METHOD=0, SEARCH=k['search'], TAPS=k['taps'], TURN=int(k.get('turn', 0)), MOVELAYERS=k.get('layers', REF))
            else: D.update(METHOD=1, TAPS=k.get('taps', k['n']), POINTS=k['n'], SHARE=k.get('share', 0), SEARCH=k.get('search', 0), STEP=k.get('step', 1.5 / k['n']), EARLY=k.get('early', 0))
            if k.get('share'): v['outV'] = s.v[1]; v['outD'] = s.D[0]
            s.go(e, s.kernel('shadow', 'csMaps', **D), size, mo, **v)
            if k.get('share'): s.shares(e, out, mo, keen=k.get('keen', 1.), keenw=k.get('keen', 1.))
        else:
            f = k.get('radius', 0); D.update(METHOD=9, SAMPLES=k['n'], SHARE=k.get('share', 0), WIDE=k.get('wide', 0), FIRST=k.get('first', 0)); first = s.v[1] if f or k.get('share') else out
            if k.get('adapt'):
                s.edges(); s.go(e, s.kernel('shadow', 'csRays', SPLIT=1, **D), size, mo, tlas=s.tlas, pat=W.pat, outV=first, outD=s.D[0], **s.surf); F = dict(MAPSIZE=1, METHOD=9); tn = ((s.w + 7) // 8, (s.h + 7) // 8)
                s.go(e, s.kernel('shadow', 'csAgree', **F), (s.tw.width, s.tw.height), mo, inV=first, outB=s.tb, tC=s.tC); s.go(e, s.kernel('shadow', 'csTilesZero', **F), (1,), mo, tileArgs=s.targs); s.go(e, s.kernel('shadow', 'csTilesAgree', **F), tn, mo, inB=s.tb, tileArgs=s.targs, tileOut=s.tlist)
                if k['n'] > 1: s.go(e, s.kernel('shadow', 'csRays', SPLIT=2, TILED=1, **D), (s.targs, 0), {**mo, 'n': 0}, tlas=s.tlas, pat=W.pat, addV=first, addD=s.D[0], tileIn=s.tlist, **s.surf)
            else: s.go(e, s.kernel('shadow', 'csRays', **D), size, mo, tlas=s.tlas, pat=W.pat, blue=s.blue, outV=first, outD=s.D[0], **s.surf)
            if k.get('share'): s.shares(e, out, mo, k.get('more', 0.), W.pat, k.get('own', 16), wide=k.get('wide', 0), keen=k.get('keen', 1.), keenw=k.get('keenw', k.get('keen', 1.)), calm=k.get('calm', 0), per=k['n'], first=k.get('first', 0))
            if f:
                F = dict(MAPSIZE=1, METHOD=9, RADIUS=f, MAXR=float(k.get('maxr', 32)), WIDTHSTEP=k.get('widthstep', 3)); s.go(e, s.kernel('shadow', 'csWidth', **F), size, mo, inD=s.D[0], outD=s.D[1], **s.surf)
                ps = k.get('passes', 1); t = [s.v[1], s.v[2]]
                for i in range(2 * ps): s.go(e, s.kernel('shadow', 'csFilter', **F), size, {**mo, 'pass': i % 2}, inV=t[i % 2], inD=s.D[1], outV=out if i == 2 * ps - 1 else t[1 - i % 2], **s.surf)

    def edges(s):
        if hasattr(s, 'tw'): return
        cap = ((s.w + 7) // 8) * ((s.h + 7) // 8); s.tw = s.tex(FM.rgba16_float, w=(s.w + 3) // 4, h=(s.h + 3) // 4); s.tb = s.tex(FM.r32_uint, w=(s.w + 3) // 4, h=(s.h + 3) // 4); s.targs = s.d.create_buffer(size=32, struct_size=4, usage=U.unordered_access | U.shader_resource | U.indirect_argument | U.copy_source); s.tlist = s.d.create_buffer(size=8 * cap, struct_size=4, usage=U.unordered_access | U.shader_resource)
    def fast(s, e, W, old=None, sky=False, skypat=None, known=None):
        """The chosen way (fast.slang), its light in s.f['V']. old: another view's, whose light this one takes where it finds its surfaces there."""
        k = W.k; z = (s.w, s.h); tn = ((s.w + 7) // 8, (s.h + 7) // 8); cap = tn[0] * tn[1]; mo = dict(moment=s.vm); tlas = s.tlasA if sky else s.tlas; s.g.update(getattr(s, 'each', {}))
        if not hasattr(s, 'f'): s.f = s.fastroom()
        f = s.f; D = dict(FG=FG, **getattr(s, 'extra', {}), SAMPLES=k['n'], HORIZON=k.get('horizon', 1), ALL=k.get('all', 0), ALONG=k.get('along', 1), LEAST=k.get('least', .8), CALM=k.get('calm', 16), SHORT=k.get('short', 0), PART=k.get('part', 0), NEAREST=k.get('nearest', 1), SKY=int(sky), KEEN=k.get('keen', .5), LAMPS=2 if sky else s.nl, OWN=k.get('own', 16), GLASS=int(s.glassA > 0), GLASSALPHA=s.glassA); K = lambda n, **x: s.kernel('fast', n, **D, **x); T = lambda o: (f['args'], o); keys = dict(tK=f['K'], tS=f['S'])
        if known: D.update(KNOWN=1); keys.update(known)
        else: s.go(e, K('csZero'), (1,), args=f['args'])
        if old:
            c, m = old['cam'], old['moment']; ty = math.tan(c[4] / 2); v4 = lambda v, q=0.: [*map(float, v), float(q)]
            both = 'A' in old; x = dict(oldA=old['A'], outA=old['outA']) if both else {}
            s.go(e, K('csAgain', BOTH=int(both)), z, mo, oldK=old['K'], oldV=old['V'], was=v4(c[0]), wrx=v4(c[1], ty * s.w / s.h), wry=v4(c[2], ty), wrz=v4(c[3]), wasMoment=m, outV=f['V'], args=f['args'], own=f['own'], **x, **keys); s.go(e, K('csOwnArgs'), (1,), args=f['args']); s.go(e, K('csOwn'), T(48), mo, tlas=tlas, pat=W.pat, args=f['args'], owns=f['own'], outV=f['V'], outD=f['D'], **keys)
            if both: D['SKY'] = 1; s.go(e, K('csOwn'), T(48), mo, tlas=s.tlasA, pat=skypat, args=f['args'], owns=f['own'], outV=old['outA'], outD=f['D'], **keys)
            return
        if sky: s.go(e, K('csSkyAll'), z, mo, tlas=tlas, pat=W.pat, outV=f['V'], outW=f['W'], **keys)
        else:
            s.go(e, K('csFirst', **({'TILED': 1} if known else {})), T(0) if known else z, {**mo, 'n': 0}, tlas=tlas, pat=W.pat, outV=f['V'], outD=f['D'], outB=f['B'], outW=f['W'], **({'tiles': f['list']} if known else {}), **keys); s.go(e, K('csZero'), (1,), args=f['args']) if known else None; s.go(e, K('csNeed'), tn, mo, inB=f['B'], args=f['args'], list=f['list'])
            s.go(e, K('csRest', TILED=1), T(0), {**mo, 'n': 0}, tlas=tlas, pat=W.pat, outV=f['V'], outD=f['D'], outW=f['W'], tiles=f['list'], **keys)
        s.go(e, K('csZero'), (1,), args=f['args']); s.go(e, K('csEdges'), tn, mo, inW=f['W'], args=f['args'], list=f['list'])
        s.go(e, K('csAlone', TILED=1), T(0), {**mo, 'n': 0}, inV=f['V'], inW=f['W'], tiles=f['list'], args=f['args'], own=f['own'], **keys); s.go(e, K('csOwnArgs'), (1,), args=f['args']); s.go(e, K('csOwn'), T(48), mo, tlas=tlas, pat=getattr(W, 'ownpat', W.pat), args=f['args'], owns=f['own'], outV=f['V'], outD=f['D'], **keys)
        s.go(e, K('csGather', TILED=1), T(16), {**mo, 'pass': 0, 'n': cap}, inV=f['V'], inW=f['W'], inD=f['D'], outV=f['V2'], tiles=f['list'], **keys); s.go(e, K('csGather', TILED=1), T(0), {**mo, 'pass': 1, 'n': 0}, inV=f['V2'], inW=f['W'], inD=f['D'], outV=f['V'], tiles=f['list'], **keys)
    def skycoarse(s, e, W, low, full):
        """The sky and the fill asked at one pixel in B x B (room `low`), brought to every pixel of room `full`, whose K and S are there; the light in full['V']."""
        k = W.k; B = k['coarse']; w, h = s.w // B, s.h // B; tn = ((w + 7) // 8, (h + 7) // 8); cap = tn[0] * tn[1]; mo = dict(moment=s.vm); lo = {**mo, 'size': [w, h]}
        D = dict(FG=FG, SAMPLES=k['n'], SKY=1, SHORT=k.get('short', 0), KEEN=k.get('keen', 1.), LAMPS=2, LEAST=k.get('least', .8), OWN=k.get('own', 16), CONTACT=k.get('contact', .25), NEARPX=k.get('near', 2.)); two = 'nearn' in k; L = lambda n, **x: s.kernel('fast', n, COARSE=B, PART=2 if two else 0, **{**D, 'OWN': k.get('lowown', k.get('own', 16))}, **x); H = lambda n, **x: s.kernel('fast', n, UP=B, **{'PART': 0, **D, **x}); T = lambda r, o: (r['args'], o); keys = dict(tK=low['K'], tS=low['S']); hi = dict(tK=full['K'], tS=full['S'])
        s.go(e, L('csCoarse'), (w, h), lo, hiK=full['K'], hiS=full['S'], outK=low['K'], outS=low['S'])
        s.go(e, L('csZero'), (1,), args=low['args']); s.go(e, L('csSkyAll'), (w, h), lo, tlas=s.tlasA, pat=W.pat, outV=low['V'], outW=low['W'], **keys); s.go(e, L('csEdges'), tn, lo, inW=low['W'], args=low['args'], list=low['list'])
        if k.get('alone', 1): s.go(e, L('csAlone', TILED=1), T(low, 0), {**lo, 'n': 0}, inV=low['V'], inW=low['W'], tiles=low['list'], args=low['args'], own=low['own'], **keys); s.go(e, L('csOwnArgs'), (1,), args=low['args']); s.go(e, L('csOwn'), T(low, 48), lo, tlas=s.tlasA, pat=W.pat, args=low['args'], owns=low['own'], outV=low['V'], **keys)
        s.go(e, L('csGather', TILED=1), T(low, 16), {**lo, 'pass': 0, 'n': cap}, inV=low['V'], inW=low['W'], outV=low['V2'], tiles=low['list'], **keys); s.go(e, L('csGather', TILED=1), T(low, 0), {**lo, 'pass': 1, 'n': 0}, inV=low['V2'], inW=low['W'], outV=low['V'], tiles=low['list'], **keys)
        if two: s.fast(e, W.near, sky=True); s.go(e, H('csZero'), (1,), args=full['args']); s.go(e, H('csUp', PART=2), (s.w, s.h), mo, inV=full['V'], loK=low['K'], loV=low['V'], outV=W.out, args=full['args'], own=full['own'], **hi); s.go(e, H('csOwnArgs'), (1,), args=full['args']); s.go(e, H('csOwn'), T(full, 48), mo, tlas=s.tlasA, pat=W.pat, args=full['args'], owns=full['own'], outV=W.out, **hi); return
        s.go(e, H('csZero'), (1,), args=full['args']); s.go(e, H('csUp'), (s.w, s.h), mo, loK=low['K'], loV=low['V'], outV=full['V'], args=full['args'], own=full['own'], **hi); s.go(e, H('csOwnArgs'), (1,), args=full['args']); s.go(e, H('csOwn'), T(full, 48), mo, tlas=s.tlasA, pat=W.pat, args=full['args'], owns=full['own'], outV=full['V'], **hi)
    def fastroom(s, w=None, h=None):
        w, h = w or s.w, h or s.h; q = ((w + 3) // 4, (h + 3) // 4); cap = ((w + 7) // 8) * ((h + 7) // 8); us = U.unordered_access | U.shader_resource; b = lambda n, x=0: s.d.create_buffer(size=4 * n, struct_size=4, usage=us | x)
        return dict(K=s.tex(FM.rg32_uint, 4, w, h), S=s.tex(FM.rg32_uint, 4, w, h), V=s.tex(FM.rgb10a2_unorm, 4, w, h), V2=s.tex(FM.rgb10a2_unorm, 4, w, h), D=s.tex(FM.r11g11b10_float, 4, w, h), B=s.tex(FM.r32_uint, w=q[0], h=q[1]), W=s.tex(FM.rgba16_float, w=q[0], h=q[1]), args=b(16, U.indirect_argument), list=b(2 * cap), own=s.d.create_buffer(size=16 * w * h, struct_size=8, usage=us))
    def pack(s, e):
        if not hasattr(s, 'f'): s.f = s.fastroom()
        s.go(e, s.kernel('fast', 'csPack'), (s.w, s.h), dict(moment=s.vm), outK=s.f['K'], outS=s.f['S'], **s.surf)
    def shares(s, e, out, mo, more=0., pat=None, own=16, wide=0, keen=1., keenw=1., sky=0, calm=0, per=4, first=0):
        """Evens out the shares of the lamp's points, in place in v[1], on the tiles that hold an edge; then `out` gets a copy unless it is v[1] itself."""
        F = dict(MAPSIZE=1, METHOD=9, SHARE=4); z = (s.w, s.h); tn = ((s.w + 7) // 8, (s.h + 7) // 8); cap = tn[0] * tn[1]
        s.edges()
        s.go(e, s.kernel('shadow', 'csBlockWidth', **F), (s.tw.width, s.tw.height), mo, inV=s.v[1], inD=s.D[0], outW=s.tw, tC=s.tC)
        s.go(e, s.kernel('shadow', 'csTilesZero', **F), (1,), mo, tileArgs=s.targs); s.go(e, s.kernel('shadow', 'csTiles', **F), tn, mo, inW=s.tw, tileArgs=s.targs, tileOut=s.tlist); F.update(TILED=1, WIDE=wide, KEEN=keen, KEENW=keenw)
        if os.environ.get('TELL'): F['TELL'] = 1
        k = s.kernel('shadow', 'csGatherShares', **F)
        if more: s.go(e, s.kernel('shadow', 'csMore', LEAST=more, OWN=own, SKY=sky, CALM=calm, CALMN=per, FIRST=first, GLASS=int(s.glassA > 0), GLASSALPHA=s.glassA, **F), (s.targs, 0), {**mo, 'n': 0}, inW=s.tw, addV=s.v[1], tK=s.tK, tlas=s.tlasA if sky else s.tlas, pat=pat, tileIn=s.tlist, **s.surf)
        s.go(e, k, (s.targs, 16), {**mo, 'pass': 0, 'n': cap}, inV=s.v[1], inW=s.tw, outV=s.v[2], tK=s.tK, tileIn=s.tlist, **s.surf); s.go(e, k, (s.targs, 0), {**mo, 'pass': 1, 'n': 0}, inV=s.v[2], inW=s.tw, outV=s.v[1], tK=s.tK, tileIn=s.tlist, **s.surf)
        if out is not s.v[1]: [e.copy_texture(out, q, 0, [0, 0, 0], s.v[1], q, 0, [0, 0, 0]) for q in range(4)]
    def shade(s, e, vis, out, flags=0): s.go(e, s.kernel('picture', 'csShade'), (s.w, s.h), dict(flags=flags, moment=s.vm), tVis=vis, tAmb=s.amb, outA=out, tP=s.tP, tG=s.tG, tN=s.tN, tC=s.tC)

    def setcam(s, t):
        c = s.S.cam(t); ty = math.tan(c[4] / 2); f = lambda v, w=0.: [*map(float, v), float(w)]; s.camnow = c; s.P.update(eye=f(c[0]), rx=f(c[1], ty * s.w / s.h), ry=f(c[2], ty), rz=f(c[3]))
    def picture(s, t, ways, shutter=0., spp=1024, views=None, flags=0, amb=256, raw=False):
        """Finished frames (sRGB-encoded floats) by name: the exact one and one a way. With a shutter, eight views across it are averaged."""
        s.frame(t, shutter); vs = (views or range(REF)) if shutter else [0]; names = ['exact'] + [W.name for W in ways]
        if not hasattr(s, 'sum'): s.sum, s.fin, s.out = {}, {}, s.tex(FM.rgba16_float, 4)
        for n in names:
            if n not in s.sum: s.sum[n], s.fin[n] = s.tex(FM.rgba32_float), s.tex(FM.rgba16_float)
        s.clear(*[s.sum[n] for n in names]); e = s.d.create_command_encoder(); s.rays(e); s.submit(e); base = dict(s.fr)
        ways = sorted(ways, key=lambda W: -W.k.get('n', 0))
        for W in ways:
            s.prepare(W)
            if W.kind == 'points': s.setmoments(W.own)
            W.fr = dict(s.fr); s.fr = dict(base)
        # the maps are made way by way because they share memory
        for v in vs:
            if views: s.setcam(t + (v + .5) / REF * shutter)  # two views, each from its own place, movers' shadows from the whole shutter
            s.vm = v; e = s.d.create_command_encoder(); s.view(e, v); s.submit(e); s.ambient(amb); s.exact(spp, out=s.out); e = s.d.create_command_encoder(); s.shade(e, s.out, s.sum['exact'], flags); s.submit(e)
            for W in ways:
                s.fr = {**W.fr, 'lamps': base['lamps']}; e = s.d.create_command_encoder()
                for p in W.parts.values(): p(e)
                if views and W.k.get('fast'):
                    if not hasattr(W, 'rooms'): W.rooms = [s.fastroom(), s.fastroom()]; W.pats = [W.pat, s.sharepat(W.k['n'] * 16, W.k['n'], False, True, 1)[0]]
                    i = vs.index(v); s.f = W.rooms[i]; W.pat = W.pats[i]; s.pack(e); s.fast(e, W, old=dict(K=W.rooms[0]['K'], V=W.rooms[0]['V'], cam=W.cam, moment=vs[0]) if i and W.k.get('reuse') else None); W.cam = s.camnow
                else: e = s.ask(e, W, s.out, v) or e
                s.shade(e, s.f['V'] if W.k.get('fast') else s.out, s.sum[W.name], flags); s.submit(e); s.fr = dict(base)
            s.d.wait_for_idle()
        e = s.d.create_command_encoder(); [s.go(e, s.kernel('picture', 'csEncode'), (s.w, s.h), tA=s.sum[n], outA=s.fin[n]) for n in names]; s.submit(e); s.d.wait_for_idle()
        if raw: return
        return {n: s.fin[n].to_numpy()[..., :3].astype(np.float32) for n in names}


def save(p, a):
    from PIL import Image
    Image.fromarray(np.clip(a * 255 + .5, 0, 255).astype(np.uint8)).save(p)


WAYS = {
    'U4': Way('U4', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=4, calm=20), 'U4x': Way('U4x', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=4, calm=20, own=32), 'U4n': Way('U4n', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=4), 'U2': Way('U2', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=2, calm=16), 'U4o': Way('U4o', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=4, calm=20, own=1), 'U1': Way('U1', 'rays', share=4, more=.5, wide=1, keen=.5, first=1, adapt=1, n=1, calm=9),
    'Y1': Way('Y1', 'rays', share=4, wide=1, fast=1, n=4, least=.8), 'Y2': Way('Y2', 'rays', share=4, wide=1, fast=1, n=4, least=.8, calm=32), 'Y3': Way('Y3', 'rays', share=4, wide=1, fast=1, n=4, least=.8, calm=32, own=32), 'Y4': Way('Y4', 'rays', share=4, wide=1, fast=1, n=4, least=.5, calm=99), 'Y5': Way('Y5', 'rays', share=4, wide=1, fast=1, n=4, least=.95, calm=32, own=32), 'Z4b': Way('Z4b', 'rays', share=4, wide=1, fast=1, n=4, own=64), 'Z4m': Way('Z4m', 'rays', share=4, wide=1, fast=1, n=4, own=32), 'Z4c': Way('Z4c', 'rays', share=4, wide=1, fast=1, n=4, calm=99), 'Z2b': Way('Z2b', 'rays', share=4, wide=1, fast=1, n=2, own=32), 'H4': Way('H4', 'rays', share=4, wide=1, fast=1, n=4, horizon=0), 'H2': Way('H2', 'rays', share=4, wide=1, fast=1, n=2, horizon=0), 'V4': Way('V4', 'rays', share=4, wide=1, fast=1, n=4, along=0, least=.5), 'V2': Way('V2', 'rays', share=4, wide=1, fast=1, n=2, along=0, least=.5), 'Z4a': Way('Z4a', 'rays', share=4, wide=1, fast=1, n=4, all=1), 'Z2a': Way('Z2a', 'rays', share=4, wide=1, fast=1, n=2, all=1), 'Z4': Way('Z4', 'rays', share=4, wide=1, fast=1, n=4), 'Z4x': Way('Z4x', 'rays', share=4, wide=1, fast=1, n=4, own=32), 'Z2': Way('Z2', 'rays', share=4, wide=1, fast=1, n=2), 'Z2r': Way('Z2r', 'rays', share=4, wide=1, fast=1, n=2, reuse=1), 'Z4r': Way('Z4r', 'rays', share=4, wide=1, fast=1, n=4, reuse=1),
    **{f'skyf{n}': Way(f'skyf{n}', 'skyfast', n=n, keen=1.) for n in (1, 2, 4, 8)}, 'skyf4k': Way('skyf4k', 'skyfast', n=4, keen=.5),
    'L64s': Way('L64s', 'points', n=64, taps=4, map=1024, keen=.7, share=4, plane=1, BIAS=.3, atlas=1, ), 'L64': Way('L64', 'points', n=64, taps=4, keen=.7, share=4, plane=1, BIAS=.3, atlas=1, ), 'L16': Way('L16', 'points', n=16, taps=4, share=2, plane=1, BIAS=.3, atlas=1, keen=.7), 'L64t': Way('L64t', 'points', n=64, taps=8, map=1024, keen=.7, share=2, plane=1, BIAS=.3, atlas=1),
    'skyms64': Way('skyms64', 'skymaps', n=64, size=1024, share=4), 'skyms128': Way('skyms128', 'skymaps', n=128, size=1024, share=4),
    **{f'k{N}n{n}': Way(f'k{N}n{n}', 'skykeys', every=N, n=n) for N in (8, 12, 16, 24, 32, 64) for n in (4, 8, 16)}, **{f'kmn{n}': Way(f'kmn{n}', 'skykeys', every=0, n=n) for n in (4, 8, 16)},
    **{f'fill{n}': Way(f'fill{n}', 'skyfast', n=n, keen=1., short=1) for n in (1, 2, 4)},
    'e2': Way('e2', 'skycoarse', coarse=2, n=2, contact=2., lowown=8), 'e4': Way('e4', 'skycoarse', coarse=4, n=4, contact=2., lowown=8), 'e4w': Way('e4w', 'skycoarse', coarse=4, n=4, contact=.4, own=32, lowown=8), 'e2w': Way('e2w', 'skycoarse', coarse=2, n=2, contact=.4, own=32, lowown=8), 'e2m': Way('e2m', 'skycoarse', coarse=2, n=4, contact=2., lowown=16),
    **{f'p{b}n{n}m{m}': Way(f'p{b}n{n}m{m}', 'skycoarse', coarse=b, n=n, nearn=m) for b in (2, 4, 8) for n in (2, 4, 8) for m in (1, 2, 4)},
    **{f'c{b}n{n}{x}': Way(f'c{b}n{n}{x}', 'skycoarse', coarse=b, n=n, **o) for b in (2, 4) for n in (2, 4, 8) for x, o in (('', {}), ('s', dict(short=1)), ('c', dict(contact=.5)), ('f', dict(contact=2.)), ('w', dict(own=32)), ('d', dict(alone=0)))},
    'sky4h': Way('sky4h', 'skyrays', n=4, w=.5), 'sky4w': Way('sky4w', 'skyrays', n=4, w=2.), **{f'sky{n}': Way(f'sky{n}', 'skyrays', n=n) for n in (1, 2, 4)}, **{f'skym{n}': Way(f'skym{n}', 'skymaps', n=n, size=1024) for n in (32, 64, 128)}, 'skym64h': Way('skym64h', 'skymaps', n=64, size=2048), 'gtao': Way('gtao', 'screen', slices=32, steps=32), 'gtao2': Way('gtao2', 'screen', slices=2, steps=8),
    'again': Way('again', 'exact', spp=1024),
    'A': Way('A', 'filter', search=16, taps=32), 'Ap': Way('Ap', 'filter', search=16, taps=32, plane=1, BIAS=.3), 'Ah': Way('Ah', 'filter', search=32, taps=64, plane=1, BIAS=.3, map=4096), 'At': Way('At', 'filter', search=16, taps=32, turn=1),
    'B': Way('B', 'rays', n=1, radius=8, maxr=32, passes=1), 'C': Way('C', 'rays', n=4, radius=3, maxr=12), 'B0': Way('B0', 'rays', n=1), 'C0': Way('C0', 'rays', n=4),
    **{f'D{n}': Way(f'D{n}', 'points', n=n) for n in (4, 8, 16, 32, 64)}, **{f'P{n}': Way(f'P{n}', 'points', n=n, plane=1, BIAS=.3) for n in (8, 16, 32, 64)}, **{f'E{n}': Way(f'E{n}', 'points', n=n, plane=1, BIAS=.3, early=8) for n in (16, 32, 64)}, **{f'W{n}{x}': Way(f'W{n}{x}', 'points', n=n, plane=1, BIAS=.3, early=8, WIDEN=c / n**.5) for n in (16, 32, 64) for x, c in (('a', .5), ('b', 1.), ('c', 2.))}, **{f'X{n}': Way(f'X{n}', 'points', n=n, plane=1, BIAS=.3, early=8, WIDEN=1 / n**.5, atlas=1) for n in (16, 64)}, **{f'Y{n}': Way(f'Y{n}', 'points', n=n, plane=1, BIAS=.3, atlas=1) for n in (16, 64)}, **{f'I{n}': Way(f'I{n}', 'rays', n=n, share=4) for n in (1, 2, 4)}, 'M4': Way('M4', 'rays', n=4, share=4, more=.5), 'M4h': Way('M4h', 'rays', n=4, share=4, more=.8), 'M4b': Way('M4b', 'rays', n=4, share=4, more=.5, own=32), 'N4': Way('N4', 'rays', n=4, share=4, more=.5, wide=1), 'N2': Way('N2', 'rays', n=2, share=4, more=.5, wide=1), 'N4h': Way('N4h', 'rays', n=4, share=4, more=.8, wide=1), 'N1': Way('N1', 'rays', n=1, share=4, more=.5, wide=1), 'Q4f': Way('Q4f', 'rays', n=4, share=4, more=.5, wide=1, keen=.5, first=1), 'Q4x': Way('Q4x', 'rays', n=4, share=4, more=.5, wide=1, keen=.5, own=32), **{f'{x}{n}': Way(f'{x}{n}', 'rays', n=n, share=4, more=.5, wide=1, keen=q, keenw=r) for n in (1, 2, 4) for x, q, r in (('O', .7, .7), ('Q', .5, .5), ('R', .5, 1.), ('T', .35, .7))}, 'M2': Way('M2', 'rays', n=2, share=4, more=.5), 'M8': Way('M8', 'rays', n=4, share=4, more=.5, own=8), 'I8': Way('I8', 'rays', n=8, share=2), **{f'J{t}': Way(f'J{t}', 'points', n=16 * t, taps=t, share=4, plane=1, BIAS=.3) for t in (1, 2, 4)}, 'K1': Way('K1', 'points', n=16, taps=1, share=4, plane=1, BIAS=.3, atlas=1), 'K4': Way('K4', 'points', n=64, taps=4, share=4, plane=1, BIAS=.3, atlas=1), 'K44': Way('K44', 'points', n=16, taps=4, share=2, plane=1, BIAS=.3, atlas=1), **{f'F{n}': Way(f'F{n}', 'points', n=n, map=8192, mips=5) for n in (8, 16)}, **{f'S{n}': Way(f'S{n}', 'points', n=n, search=8) for n in (8, 16, 32, 64)},
}
if __name__ == '__main__':
    import time
    a = sys.argv; S = Study(a[1]); ways = [WAYS[k] for k in a[3].split(',')]; sh = float(a[4]) if len(a) > 4 else 0
    for t in map(float, a[2].split(',')):
        t0 = time.time(); r = S.picture(t, ways, sh); print(a[1], t, f'{time.time() - t0:.1f} s', flush=True); os.makedirs(f'{ROOT}/try', exist_ok=True)
        for n, x in r.items(): save(f'{ROOT}/try/{a[1][:2]}-{t:g}-{n}.png', x); print('  ', n, np.isnan(x).sum(), f'mean abs {np.abs(x - r["exact"]).mean() * 255:.3f} codes, 99.9% {np.quantile(np.abs(x - r["exact"]).max(2), .999) * 255:.1f}')
