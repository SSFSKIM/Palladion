"""The pictures of shot 2's library things as the engine's shaders read them: <name>_look.png (colour, sRGB), <name>_orm.png (red rough, green metal), <name>_bent.png (normals).
    venv/bin/python shot2_engine_tex.py <assets/ph> <out>"""
import os, sys, numpy as np, cv2, OpenEXR
A, O = sys.argv[1:3]; os.makedirs(O, exist_ok=True); cv2.setNumThreads(2)
def read(p):
    if p.endswith(".exr"): c = OpenEXR.File(p).channels(); a = np.array(c[next(iter(c))].pixels).astype(np.float32); a = a if a.ndim == 3 else a[..., None]; return a[..., :3] if a.shape[2] >= 3 else np.repeat(a[..., :1], 3, 2)
    a = cv2.imread(p, cv2.IMREAD_UNCHANGED); m = 65535. if a.dtype == np.uint16 else 255.; a = a.astype(np.float32) / m; return a[..., 2::-1] if a.ndim == 3 else np.repeat(a[..., None], 3, 2)
def find(d, *keys): return next((os.path.join(d, f) for k in keys for f in sorted(os.listdir(d)) if k in f and f.endswith((".png", ".jpg", ".exr"))), None)
def put(n, a, s): a = cv2.resize(a, (s, s), interpolation=cv2.INTER_AREA) if a.shape[0] != s else a; cv2.imwrite(os.path.join(O, n), (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)[..., ::-1])
def one(name, d, pre="", s=1024, bump=0.):
    k = lambda *q: find(d, *[pre + x for x in q]); c, r, m, n, h = k("_diff_", "_albedo"), k("_rough_"), k("_metal_"), k("_nor_gl_"), k("_disp_"); C = read(c); put(name + "_look.png", C, s); z = np.zeros(C.shape, np.float32); R = read(r) if r else z + .6; M = read(m) if m else z; q = np.stack([cv2.resize(R[..., 0], (s, s), interpolation=cv2.INTER_AREA), cv2.resize(M[..., 0], (s, s), interpolation=cv2.INTER_AREA), np.zeros((s, s), np.float32)], -1); put(name + "_orm.png", q, s)
    if bump and h: H = cv2.resize(read(h)[..., 0], (s, s), interpolation=cv2.INTER_AREA); gx = (np.roll(H, -1, 1) - np.roll(H, 1, 1)) * bump; gy = (np.roll(H, -1, 0) - np.roll(H, 1, 0)) * bump; N = np.stack([-gx, gy, np.ones_like(H)], -1); N /= np.linalg.norm(N, axis=-1, keepdims=True); put(name + "_bent.png", N * .5 + .5, s)      # rows go down, the picture's green up
    elif n: put(name + "_bent.png", read(n), s)
    print(name, [os.path.basename(x) if x else None for x in (c, r, m, n, h)], flush=True)
for n in ("mantel_clock_01", "brass_pot_01", "vintage_grandfather_clock_01", "brass_vase_02", "ceramic_vase_01", "wicker_basket_01", "round_spectacles", "seadogs_compass"): one(n, os.path.join(A, n, "textures") if os.path.isdir(os.path.join(A, n, "textures")) else os.path.join(A, n))
for i in ("01", "02", "03"): one("brass_goblets_" + i, os.path.join(A, "brass_goblets", "textures"), "brass_goblet_" + i)
for n, b in (("wood_table_worn", 3.), ("worn_plaster_wall", 3.), ("dark_wooden_planks", 3.), ("rough_linen", 4.), ("brown_leather", 4.)): one(n, os.path.join(A, n), s=2048 if n == "wood_table_worn" else 1024, bump=b)
