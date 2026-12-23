"""pixel.py SCENE TIME x,y: what the four samples of a pixel see, their triangles, the surfaces made of them and the light on each."""
from study import *

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); x, y = map(int, a[3].split(',')); r = S.picture(float(a[2]), [WAYS['Z4']]); s = S.S; print('shown', (r['exact'][y, x] * 255).round(1), 'below', (r['exact'][y + 1, x] * 255).round(1))
    k = S.d.load_module_from_source('px', '#include "surfaces.slang"\nRWStructuredBuffer<uint> o; [shader("compute")][numthreads(1,1,1)] void csPx(uint3 i : SV_DispatchThreadID) { for (uint y = 0; y < 3; ++y) for (uint x = 0; x < 3; ++x) for (uint s = 0; s < 4; ++s) o[(y * 3 + x) * 4 + s] = ids.Load(int2(P.n + x - 1, P.spp + y - 1), s); }', f'{HERE}/px.slang'); k = S.d.create_compute_pipeline(S.d.link_program([k], [k.entry_point('csPx')])); o = S.d.create_buffer(size=144, struct_size=4, usage=U.unordered_access | U.shader_resource | U.copy_source); e = S.d.create_command_encoder(); S.go(e, k, (1,), dict(n=x, spp=y), ids=S.ids, o=o); S.submit(e); S.d.wait_for_idle(); ids = o.to_numpy().view(np.uint32).reshape(3, 3, 4); print('triangles + 1 about it'); print(ids)
    for t in np.unique(ids[1, 1]):
        if t == 0: print('  a sample sees nothing: the background'); continue
        f = s.F[t - 1]; v = s.place(f, float(a[2])); n = np.cross(v[1] - v[0], v[2] - v[0]); print('  triangle', t - 1, 'of', s.objs[s.M[t - 1]][0][0], 'cross squared', (n @ n), 'sides', [float(np.linalg.norm(v[i] - v[i - 1]).round(5)) for i in range(3)], 'normals', s.N[f].round(3).tolist(), 'casts', bool(s.C[t - 1]))
    for q in range(4):
        g = S.tG.to_numpy(layer=q)[y, x]; print('  surface', q, 'covers', g[3], 'normal', g[:3].round(3), 'shading normal', S.tN.to_numpy(layer=q)[y, x][:3].round(3), 'sky, fill', S.amb.to_numpy(layer=q)[y, x][:2].round(3), 'number', S.tC.to_numpy()[y, x]) if q < max(1, S.tC.to_numpy()[y, x]) else 0
