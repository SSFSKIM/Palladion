"""What the engine's version of shot 4 wears: pictures and tables beside the script (~/c1/cin3d-s4-eng/s4/). Run with venv4 on palladion-eng5."""
import os, sys, numpy as np, cv2
S = os.path.expanduser("~/cin3d/assets/s4/"); O = os.path.expanduser("~/c1/cin3d-s4-eng/s4/"); os.makedirs(O, exist_ok=True); W, H = 8192, 4096
g = cv2.resize(cv2.imread(S + "ground.jpg"), (W, H), interpolation=cv2.INTER_AREA); land = cv2.imread(S + "land.png", 0); land = cv2.resize(land, (W, H)); c = cv2.resize(cv2.imread(S + "cloud_all.png", -1).astype(np.float32) / 65535, (W, H))
n = cv2.imread(S + "cloud_near.png", -1).astype(np.float32) / 65535; x0, x1, y0, y1 = [int(round(v)) for v in ((70 / 360) * W, (210 / 360) * W, (20 / 180) * H, (110 / 180) * H)]; c[y0:y1, x0:x1] = cv2.resize(n, (x1 - x0, y1 - y0), interpolation=cv2.INTER_AREA)
a = np.clip((c - .28) / .64, 0, 1); a = a * a * (3 - 2 * a) * .99; cv2.imwrite(O + "earth.jpg", g, [cv2.IMWRITE_JPEG_QUALITY, 93]); cv2.imwrite(O + "clouds.png", np.dstack([np.broadcast_to(np.array([226, 214, 204], np.uint8), (H, W, 3)), (a * 255).astype(np.uint8)]))
Z = np.load(S + "cloud_top.npz"); km = cv2.resize(Z["all"].astype(np.float32), (W, H)); h = (np.maximum(km, .5) * (.25 + .75 * c) + 1.9 * c) * np.clip((c - .08) / .42, 0, 1) * 3 / 6371; h = cv2.GaussianBlur(h, (0, 0), 1.7)
lat = np.radians(90 - (np.arange(H) + .5) / H * 180)[:, None]; dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2 / (2 * np.pi / W * np.maximum(np.cos(lat), .05)); dy = np.gradient(h, axis=0) / (np.pi / H); nn = np.dstack([-dx, dy, np.ones_like(dx)]); nn /= np.linalg.norm(nn, axis=2, keepdims=True); cv2.imwrite(O + "cloud_normal.png", ((nn[..., ::-1] * .5 + .5) * 255 + .5).astype(np.uint8))
cv2.imwrite(O + "rough.png", np.where(land > 127, 240, 118).astype(np.uint8))
q = cv2.imread(S + "coast.png", -1).astype(np.float32) / 65535 * 8 - 4; q = cv2.resize(q, (W, H)); enc = lambda x: np.where(x <= .0031308, 12.92 * x, 1.055 * np.maximum(x, 1e-9) ** (1 / 2.4) - .055)
line = np.clip(1.6 - np.abs(q) / .09, 0, 1)[..., None]; dr = np.where(q[..., None] > 0, [.052, .029, .0165], [.027, .0125, .006]) * 1.75 * (1 - line) + line * np.array([.166, .117, .082]); np.save(O + "drawing.npy", (enc(dr)[..., ::-1] * 255 + .5).astype(np.uint8))
P = np.load(S + "paths.npz"); rng = np.random.default_rng(1); k = np.sort(rng.permutation(26000)[:11000]); k = np.concatenate([k, 26000 + np.sort(rng.permutation(len(P["born"]) - 26000)[:1500])]); st = 2          # 12 places a second are enough
np.savez(O + "paths.npz", p=P["p"][k][:, ::st], v=P["v"][k][:, ::st], top=P["top"][k][:, ::st], born=P["born"][k], life=P["life"][k], luck=P["luck"][k])
# for an engine that lays no picture on a surface: the picture in a few colours, a mesh for each
w, hh = 1200, 600; pic = lambda im: cv2.resize(im, (w, hh), interpolation=cv2.INTER_AREA).astype(np.float32); A = pic((a * 255).astype(np.uint8))[..., None] / 255; both = pic(g) * (1 - A) + np.array([226, 214, 204]) * A; D = pic((enc(dr) * 255 + .5).astype(np.uint8))
for name, im, kn in (("photo", both, 40), ("draw", D, 8)):
    _, lab, cen = cv2.kmeans(im.reshape(-1, 3).astype(np.float32), kn, None, (3, 30, .5), 1, cv2.KMEANS_PP_CENTERS); np.savez(O + f"classes_{name}.npz", lab=lab.reshape(hh, w).astype(np.uint8), rgb=cen[:, ::-1] / 255)
import shutil; [shutil.copy(S + f, O) for f in os.listdir(S) if f.startswith("Libre") or f == "stars.npz"]; print({f: os.path.getsize(O + f) // 1000 for f in os.listdir(O)})
