"""debris.py CASE [lamps]: shadows with thousands of moving rocks (perf/workloads/debris/scene.py, a copy of it in the data's debris/). Counts, times on the GPU, memory, error.
CASE: copies:16000,moving=0.1 and the like. One sun, or with `lamps` three large lamps."""
import types
import study
from study import *
from scenes import Rect, Sun
from timing import clock

SHUTTER = 1 / 60  # half of a thirtieth


def workload():
    for n in ('palladion', 'palladion.expr', 'palladion.core'): sys.modules.setdefault(n, types.ModuleType(n))
    sys.modules['palladion'].expr = sys.modules['palladion.expr']; [setattr(sys.modules['palladion.core'], n, None) for n in ('Camera', 'Light', 'Scene', 'Surface')]
    import importlib.util
    sp = importlib.util.spec_from_file_location('debris_scene', f'{ROOT}/debris/scene.py'); m = importlib.util.module_from_spec(sp); sys.modules['debris_scene'] = m; sp.loader.exec_module(m); return m


class Debris:
    def __init__(s, name):
        W = workload(); name, _, how = name.partition('@'); s.name = 'debris'; s.spec = spec = W.spec_of(name); s.kind = 0; s.bg = (.012, .016, .03); s.look = dict(power=1.2, sat=1.18); s.glass = None; s.ev = 0.; s.sky = np.array((.55, .7, 1.)) * .3; s.fill = np.zeros(3); s.reach = 1.; at = W.scatter(spec.count); n = spec.count
        v, f = W.ball(spec.cuts); v = W.rock(v, 0); nn = np.zeros_like(v); c = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]]); out = np.sign((c * v[f].mean(1)).sum()); [np.add.at(nn, f[:, q], c * out) for q in range(3)]; nn /= np.linalg.norm(nn, axis=1, keepdims=True); s.rockV, s.rockF = v.astype(np.float32), f.astype(np.uint32); s.radius = at['radius']
        s.moving = np.array([spec.is_moving(i) for i in range(n)]); s.place, s.axis, s.phase, s.rate, s.way = at['place'], at['axis'], at['phase'], at['rate'], at['way']; order = np.r_[np.flatnonzero(~s.moving), np.flatnonzero(s.moving)]; s.order = order; k = len(v)
        V = (v[None] * at['radius'][order, None, None]).reshape(-1, 3); N = np.tile(nn, (n, 1)); F = (f[None] + np.arange(n)[:, None, None] * k).reshape(-1, 3); G = np.repeat(order + 1, k); M = np.repeat(at['tint'][order], len(f)); body = np.zeros((0, 3), int); s.bodyV = None
        if spec.body: b, bf = W.ball(round(math.sqrt(spec.body / 20))); b = W.rock(b, 10**6, rough=9) * 6.5 + (3.5, 34., -1.); bn = np.zeros_like(b); c = np.cross(b[bf[:, 1]] - b[bf[:, 0]], b[bf[:, 2]] - b[bf[:, 0]]); out = np.sign((c * (b[bf].mean(1) - (3.5, 34., -1.))).sum()); [np.add.at(bn, bf[:, q], c * out) for q in range(3)]; bn /= np.linalg.norm(bn, axis=1, keepdims=True); s.bodyV, s.bodyF = b.astype(np.float32), bf.astype(np.uint32); F = np.r_[bf + len(V), F]; M = np.r_[np.full(len(bf), 5), M]; V, N, G = np.r_[V, b], np.r_[N, bn], np.r_[G, np.zeros(len(b), int)]
        s.V, s.N, s.F, s.G, s.M = V.astype(np.float32), N.astype(np.float32), F.astype(np.uint32), G.astype(np.uint32), M.astype(np.uint32); nm = int(s.moving.sum()) * len(f); s.n = [0, len(F) - nm, nm]
        s.mats = np.array([[*c, 0., 0, 0, 0, .72, 0, 0, 0, 0] for c in [*W.COLOURS.tolist(), (.3, .27, .25)]], np.float32); s.groups = [s.poses]; s.ngroups = n + 1; back = np.array((0, -1., 0)); s.cam = lambda t: (np.zeros(3), np.array((1., 0, 0)), np.array((0, 0, 1.)), back, W.FOV)
        s.L = [Rect(p, (0, 38, 0), (16, 12), 60000, (1., .93, .82)) for p in ((-60, 15, 40), (60, 15, 40), (0, -40, 50))] if how == 'lamps' else [Sun((.719, -.514, .467), 1., 4.2, (1., .93, .82))]; s.lamps = lambda t: s.L
        r = at['radius'][:, None] * 1.6; s.castP = np.concatenate([at['place'] + r * d for d in np.array([(a, b, c) for a in (-1, 1) for b in (-1, 1) for c in (-1, 1)])] + ([s.bodyV[::97]] if s.bodyV is not None else []))
    def poses(s, t, scaled=False):
        """3 x 4 of every group: the still scene's, then the rocks'."""
        h = np.where(s.moving, s.phase / 2 + s.rate / 2 * t, s.phase / 2); x, y, z = (s.axis * np.sin(h)[:, None]).T; w = np.cos(h); k = s.radius if scaled else 1.
        R = np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3) * np.reshape(k, (-1, 1, 1)); p = s.place + s.way * (t * s.moving)[:, None]
        o = np.concatenate([R, p[:, :, None]], 2); return np.concatenate([np.eye(3, 4)[None], o]).reshape(-1, 4)


class Field(Study):
    def ray_static(s):
        bi = U.shader_resource | U.acceleration_structure_build_input; s.keep = []; s.ndeform = 0; s.blasF = None; s.blasG = {}
        def blas(v, f): vb = s.d.create_buffer(usage=bi, data=np.ascontiguousarray(v).ravel()); ib = s.d.create_buffer(usage=bi, data=np.ascontiguousarray(f).ravel()); e = s.d.create_command_encoder(); r = s._as(e, s._tri(vb, len(v), ib, f.size), spy.AccelerationStructureKind.bottom_level, s.keep); s.submit(e); s.d.wait_for_idle(); s.keep += [vb, ib]; return r
        s.rock = blas(s.S.rockV, s.S.rockF); s.mem = {'rock': s.assize}; s.body = None
        if s.S.bodyV is not None: s.body = blas(s.S.bodyV, s.S.bodyF); s.mem['body'] = s.assize
        s.lists = {}
    def instances(s, moments, only=None):
        """All objects, the moving ones once a moment, told apart by the mask; or, with `only`, all objects at one moment."""
        key = moments, only
        if key in s.lists: return s.lists[key]
        S = s.S; I = []; add = lambda b, m, x: I.append({'transform': spy.float3x4(np.asarray(x, np.float32)), 'instance_id': 0, 'instance_mask': m, 'instance_contribution_to_hit_group_index': 0, 'flags': spy.AccelerationStructureInstanceFlags.triangle_facing_cull_disable, 'acceleration_structure': b.handle})
        if s.body: add(s.body, 255, np.eye(3, 4))
        at = lambda m: S.poses(s.t + s.shutter * (m + .5) / REF, True).reshape(-1, 3, 4)[1:]
        X = at(0 if only is None else only)
        for i in np.flatnonzero(~S.moving) if only is None else range(len(X)): add(s.rock, 255, X[i])
        if only is None:
            for q in range(moments):
                X = at(q * REF // moments + (REF // moments) // 2 if moments < REF else q); mask = sum(1 << p for p in range(REF) if p * moments // REF == q)
                for i in np.flatnonzero(S.moving): add(s.rock, mask, X[i])
        il = s.d.create_acceleration_structure_instance_list(len(I)); [il.write(k, x) for k, x in enumerate(I)]; s.lists[key] = il, len(I); return s.lists[key]
    def top(s, e, moments, only=None, fast=True, keep=None):
        il, n = s.instances(moments, only); d = spy.AccelerationStructureBuildDesc({'inputs': [il.build_input_instances()], 'flags': spy.AccelerationStructureBuildFlags.prefer_fast_trace if fast else spy.AccelerationStructureBuildFlags.prefer_fast_build}); s.framekeep = keep if keep is not None else []; a = s._as(e, d, spy.AccelerationStructureKind.top_level, s.framekeep); return a
    def rays(s, e, *a, **k): s.tlas = s.tlasA = s.top(e, 8)


if __name__ == '__main__':
    a = sys.argv; how = '@lamps' if 'lamps' in a[2:] else ''; study.Scene = Debris; S = Field(a[1] + how, 1920, 1080, mapsize=1024 if how else 2048); S.extra = dict(MANY=1); t = 2.; S.frame(t, SHUTTER); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.pack(e); S.submit(e); S.d.wait_for_idle(); hit = S.tC.to_numpy(); gb = lambda b: f'{b / 2**20:.1f} MiB'; D = S.S; label = a[1] + how; ms = lambda r: '  '.join(f'{k} {v[0]:.2f}/{v[1]:.2f}' for k, v in r.items())
    print(label, f'| {D.spec.count} rocks of {len(D.rockF)} triangles, {int(D.moving.sum())} moving, triangles still {D.n[1]} moving {D.n[2]} | picture covered {(hit > 0).mean() * 100:.0f} %, surfaces a covered pixel {hit[hit > 0].mean():.2f} | bottom structures', *[f'{k} {v / 1024:.0f} KiB' for k, v in S.mem.items()], flush=True)
    W = WAYS['Z2']; S.prepare(W); exact = S.tex(FM.rgba16_float, 4); light = lambda x: np.stack([(lambda y: np.stack([(lambda q: (q & 1023, q >> 10 & 1023, q >> 20 & 1023))(np.ascontiguousarray(y).view(np.uint32).reshape(S.h, S.w))[c] for c in range(3)], 2) / 1023. if y.dtype == np.uint8 else y[..., :3].astype(np.float32))(x.to_numpy(layer=q)) for q in range(2)])
    def use(kind):
        """The structure of a kind, in place for the rays."""
        e = S.d.create_command_encoder(); S.each = {}; S.extra = dict(MANY=1)
        if kind == 'each': S.hold = []; S.each = {'tlasE': [S.top(e, 8, m, keep=S.hold) for m in range(8)]}; S.extra = dict(MANY=1, EACH=1); size = S.assize * 8
        else: S.tlas = S.tlasA = S.top(e, kind); S.hold = S.framekeep; size = S.assize
        S.submit(e); S.d.wait_for_idle(); return size
    use(8); S.exact(1024, out=exact); R = light(exact); face = np.stack([hit > q for q in range(2)]); V0 = None
    S.exact(1024, out=exact, first=777); A = light(exact); err = lambda X: (lambda d: f'{d.mean() * 100:.2f} % mean, {np.quantile(d[::3], .99) * 100:.0f} % 99th')(np.abs(X - R)[..., :S.nl][face]); print('   error of 1,024 other rays', err(A), flush=True)
    for kind in (8, 2, 'each', 1):
        size = use(kind); g = lambda e: S.fast(e, W); e = S.d.create_command_encoder(); g(e); S.submit(e); S.d.wait_for_idle(); X = light(S.f['V']); n = S.instances(8, 0)[1] * 8 if kind == 'each' else S.instances(kind)[1]
        hold = []; P = {'build': (lambda e: [S.top(e, 8, m, keep=hold) for m in range(8)]) if kind == 'each' else (lambda e: S.top(e, kind))}
        if kind != 'each': P['build, made quickly'] = lambda e: S.top(e, kind, fast=False)
        keepT = S.tlas; r = clock(S, P, 12, 4 if kind == 'each' else 16); hold.clear(); S.tlas = S.tlasA = keepT; q = clock(S, {'trace and filter': g}, 40)
        print(f'   rays, {"one structure at 8 moments" if kind == 8 else f"{kind} moment(s)" if kind != "each" else "a structure for each of 8 moments"}: {n} instances, {gb(size)} | {ms(r)} | {ms(q)} | error {err(X)}', flush=True)
    L = WAYS['L64s' if how else 'L16']; S.prepare(L); S.setmoments(L.own); n = L.k['n']; lay = n * S.nl; S.each = {}; size = L.k.get('map', S.mapsize); part = {'still maps, once': L.parts['still maps']}
    e = S.d.create_command_encoder(); [p(e) for p in L.parts.values()]; S.submit(e); S.d.wait_for_idle(); out = S.tex(FM.rgba16_float, 4); own = S.v[1]
    r = clock(S, {**L.parts, 'moving, the first level alone': lambda e: S.draw_map(e, L.movers, n, 'moving', False, L.pat, 1)} if D.n[2] else L.parts, 6, 4); q = clock(S, {'read and filter': lambda e: S.ask(e, L, out)}, 24); e = S.d.create_command_encoder(); S.ask(e, L, out); S.submit(e); S.d.wait_for_idle(); X = light(out)
    print(f'   maps: {lay} of {size}, {lay * D.n[2] / 1e6:.1f} M moving triangles a level, five levels, {gb(lay * size**2 * 2 * 1.332)} a set, two sets and their copies | {ms(r)} | {ms(q)} | error {err(X)}', flush=True)
    # one draw a rock, the first level
    k = len(D.rockF) * 3; first = (D.n[0] + D.n[1]) * 3; tex = S.map('one', lay, size, 1); p = S.pipe('vsMap', 'fsMap', 'maps', targets=[dict(format=FM.r8_unorm, write_mask=spy.RenderTargetWriteMask.none)], depth_stencil=dict(format=S.mapfmt, depth_test_enable=True, depth_write_enable=True, depth_func=spy.ComparisonFunc.less), raster=dict(depth_clip_enable=False)); S.draw_map(S.d.create_command_encoder(), tex, n, 'moving', False, L.pat, 1); col = S.maps[('none', size, 1)]
    def draws(e):
        with e.begin_render_pass(dict(color_attachments=[dict(view=col.create_view(mip=0, mip_count=1, layer=0, layer_count=lay), load_op=spy.LoadOp.dont_care, store_op=spy.StoreOp.dont_care)], depth_stencil_attachment=dict(view=tex.create_view(mip=0, mip_count=1, layer=0, layer_count=lay), depth_load_op=spy.LoadOp.clear, depth_store_op=spy.StoreOp.store, depth_clear_value=1.))) as r:
            S.bind(spy.ShaderCursor(r.bind_pipeline(p)), dict(n=n, flags=0), dict(pat=L.pat)); r.set_render_state(dict(viewports=[spy.Viewport.from_size(size, size)], scissor_rects=[spy.ScissorRect.from_size(size, size)], index_buffer=S.ib, index_format=spy.IndexFormat.uint32))
            for i in range(int(D.moving.sum())): r.draw_indexed(dict(vertex_count=k, instance_count=lay, start_index_location=first + i * k))
    if D.n[2]: r = clock(S, {f'the first level, {int(D.moving.sum())} draws': draws}, 4, 4); print('  ', ms(r), flush=True)
