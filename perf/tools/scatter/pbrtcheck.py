"""Our walk against pbrt-v4's volumetric path tracer on the scene `check`.
pbrtcheck.py ours SPP: our picture in linear light;  pbrtcheck.py write DIR: the scene for pbrt;  pbrtcheck.py judge DIR PFM...: compares them."""
import math, os, sys
import numpy as np
W, H = 480, 270
def ply(p, V, F):
    with open(p, 'wb') as f: f.write(f'ply\nformat binary_little_endian 1.0\nelement vertex {len(V)}\nproperty float x\nproperty float y\nproperty float z\nelement face {len(F)}\nproperty list uchar int vertex_indices\nend_header\n'.encode()); f.write(V.astype('<f4').tobytes()); a = np.zeros(len(F), dtype=[('n', 'u1'), ('i', '<i4', 3)]); a['n'] = 3; a['i'] = F; f.write(a.tobytes())
def pfm(p): f = open(p, 'rb'); assert f.readline().strip() == b'PF'; w, h = map(int, f.readline().split()); f.readline(); return np.frombuffer(f.read(), '<f4').reshape(h, w, 3)[::-1]
if sys.argv[1] == 'ours':
    from study import *
    s = Study('check@one', W, H); s.frame(1.); s.view(); s.light(256); s.truth(int(sys.argv[2]), 8); np.save(f'{OUT}/check.npy', s.picture(flags=3)); a = s.f['sG'].to_numpy().view(np.uint32).reshape(-1, 4)[:s.px, 3].reshape(H, W); c = s.f['sN'].to_numpy().view(np.float32).reshape(-1, 4)[:s.px, 3].reshape(H, W); np.save(f'{OUT}/check-id.npy', np.where(c > .99, a, 9)); print('ours done')
elif sys.argv[1] == 'write':
    from scenes import Scene, albedo_of
    D = sys.argv[2]; os.makedirs(D, exist_ok=True); S = Scene('check@one');  e, r, u, z, v = S.camera(1.); [ply(f'{D}/{q.name}.ply', q.V, q.F) for q in S.things]; al = float(albedo_of(.8)); st = 1 / .0022; n = lambda x: ' '.join(repr(float(q)) for q in x); lamps = ''
    for L in S.lamps(1.): c = [L.at + L.u * a * L.half[0] + L.v * q * L.half[1] for a, q in ((-1, -1), (1, -1), (1, 1), (-1, 1))]; lamps += f'AttributeBegin\nAreaLightSource "diffuse" "rgb L" [{n(L.E)}] "bool twosided" true\nShape "trianglemesh" "integer indices" [0 1 2 0 2 3] "point3 P" [{" ".join(n(q) for q in c)}]\nAttributeEnd\n'
    open(f'{D}/s.pbrt', 'w').write(f'''Scale -1 1 1
LookAt {n(e)}  {n(e - z)}  0 0 1
Camera "perspective" "float fov" {math.degrees(v)}
Sampler "independent" "integer pixelsamples" 1024
Integrator "volpath" "integer maxdepth" 5000 "bool regularize" false
PixelFilter "box" "float xradius" .5 "float yradius" .5
Film "rgb" "integer xresolution" {W} "integer yresolution" {H} "string filename" "x.pfm" "string sensor" "cie1931" "bool savefp16" false
WorldBegin
MakeNamedMedium "m" "string type" "homogeneous" "spectrum sigma_a" [300 {st * (1 - al)} 900 {st * (1 - al)}] "spectrum sigma_s" [300 {st * al} 900 {st * al}] "float g" 0
{lamps}Material "diffuse" "spectrum reflectance" [300 .003 900 .003]
Shape "plymesh" "string filename" "table.ply"
Shape "plymesh" "string filename" "rods.ply"
AttributeBegin
Material "diffusetransmission" "spectrum reflectance" [300 0 900 0] "spectrum transmittance" [300 1 900 1]
MediumInterface "m" ""
Shape "plymesh" "string filename" "slab.ply"
AttributeEnd
''')
    x = open(f'{D}/s.pbrt').read(); open(f'{D}/scale.pbrt', 'w').write(x[:x.rindex('AttributeBegin')] + 'Material "diffuse" "spectrum reflectance" [300 0 900 0]\nShape "plymesh" "string filename" "slab.ply"\n')  # the slab black: its own light on the table would go into the scale
else:
    a = np.load(f'{sys.argv[2]}/check.npy').mean(-1); i = np.load(f'{sys.argv[2]}/check-id.npy'); t, d = i == 1, i == 0
    k = a[t].sum() / pfm(f'{sys.argv[2]}/scale.pfm').mean(-1)[t].sum()
    for p in sys.argv[3:]:
        b = pfm(p).mean(-1) * k; e = b - a; print(p, f'table (straight light) rms/mean {np.sqrt((e[t]**2).mean()) / a[t].mean():.4f}; dragon: mean ours {a[d].mean():.5f} pbrt {b[d].mean():.5f} ratio {b[d].mean() / a[d].mean():.4f}; by brightness', ' '.join(f'{b[d][q].sum() / a[d][q].sum():.3f}' for q in np.array_split(np.argsort(a[d]), 6)))
        g = lambda x: np.clip(x * 1.5 / np.percentile(a[d], 99), 0, 1)**(1 / 2.2); from PIL import Image; Image.fromarray((np.concatenate([g(a), g(b)], 1) * 255).astype(np.uint8)).save(f'{sys.argv[2]}/check.png')
