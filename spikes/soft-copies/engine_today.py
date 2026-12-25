"""The test scenes as an author would write them today: P.Copies of cards that wear a picture as opacity, lit by a colour of their own.   CASE=cases/snow-1920.case FRAMES=24 [COPIES=0] python engine_today.py --build --out o
Every frame shows the case's one shutter over again (the camera drifts by 2 cm a second, so that nothing can be kept from frame to frame). What today's words can't say is left out and named: an opacity by row
(smoke: all of a picture's copies have the mean one), light that is alone (sparks cover what is behind them). The solids stand as they do in the middle of the shutter and are one colour each."""
import os, struct, numpy as np, palladion as P
from palladion import expr as X
from palladion.core import Light
raw = np.fromfile(os.environ["CASE"], np.uint8); h = struct.unpack("<8i8f", raw[:64].tobytes()); _, W, H, K, N, ns, npic, side = h[:8]; f = h[8]; at = 64; FPS = 24; FRAMES = int(os.environ.get("FRAMES", 24))
def take(*s): global at; k = int(np.prod(s)); a = np.frombuffer(raw[at:at + 4 * k].tobytes(), "<f4").reshape(s).astype(float); at += 4 * k; return a
keys, own, sk, s2, pics = take(K, N, 12), take(N, 4), take(K, ns, 12), take(ns, 8), take(npic, side, side, 4)
to = lambda v: np.stack([v[..., 0], v[..., 2], -v[..., 1]], -1)            # the camera's space (right, down, ahead) into the world's (x, y ahead, z up): the camera stands at the origin and looks along y
a, b, c = to(keys[..., 0:3]), to(keys[..., 3:6]), to(keys[..., 6:9]); la, lb = np.linalg.norm(a, axis=-1), np.linalg.norm(b, axis=-1); x = a / la[..., None]; y = b - (b * x).sum(-1, keepdims=True) * x; y /= np.linalg.norm(y, axis=-1, keepdims=True); m = np.stack([x, y, np.cross(x, y)], -1)
def quat(m):
    t = np.stack([1 + m[..., 0, 0] - m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] + m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] - m[..., 1, 1] + m[..., 2, 2], 1 + m[..., 0, 0] + m[..., 1, 1] + m[..., 2, 2]], -1); i = np.argmax(t, -1); r = np.sqrt(np.maximum(np.take_along_axis(t, i[..., None], -1)[..., 0], 1e-12))
    A, B, C, D, E, F = m[..., 2, 1] - m[..., 1, 2], m[..., 0, 2] - m[..., 2, 0], m[..., 1, 0] - m[..., 0, 1], m[..., 0, 1] + m[..., 1, 0], m[..., 0, 2] + m[..., 2, 0], m[..., 1, 2] + m[..., 2, 1]
    q = np.stack([np.choose(i, [r * r, D, E, A]), np.choose(i, [D, r * r, F, B]), np.choose(i, [E, F, r * r, C]), np.choose(i, [A, B, C, r * r])], -1) / (2 * r[..., None]); return q / np.linalg.norm(q, axis=-1, keepdims=True)
place, turn, n = c + .5 * a + .5 * b, quat(m), 2 * (K - 1)                     # 32 samples a frame: the shutter's 17, then held
order = np.minimum(np.arange(n), K - 1); mid = keys[K // 2, :, 9:12]
enc = lambda q: np.where(q <= .0031308, 12.92 * q, 1.055 * np.maximum(q, 1e-9) ** (1 / 2.4) - .055)
scene = P.Scene(fps=FPS, look="film", fill_light=0, background="#%02x%02x%02x" % tuple(int(v * 255 + .5) for v in enc(np.clip(np.array(h[11:14]), 0, 1))), camera=P.Camera(near=.02, far=9000.)); cam = scene.camera
cam.set(look_at=(0, 10, 0), distance=10, azimuth=-P.PI / 2, elevation=0, fov=2 * float(np.arctan(H / 2 / f))); cam.node.translation = (float(os.environ.get('DRIFT', .02)) * X.time(), 0, 0)
l = Light(kind="directional", casts_shadows=False); l.illuminance = 1e-3; scene.add(P.Mobject(l))
def quad(p, a, b, col, **kw): q = P.Mesh([tuple(p), tuple(p + a), tuple(p + a + b), tuple(p + b)], [(0, 1, 2), (0, 2, 3)], color="#000000", double_sided=True, casts_shadows=False, **kw); q.node.base_color = (0, 0, 0); q.node.emission = tuple(float(v) for v in col); return q
for i in range(ns): s = sk[K // 2, i]; scene.add(quad(to(s[6:9]), to(s[0:3]), to(s[3:6]), .5 * (s[9:12] + s2[i, :3])))
if int(os.environ.get("COPIES", 1)):
    op = np.array([own[own[:, 1] == k, 0].mean() if (own[:, 1] == k).any() else 1 for k in range(npic)]); al = pics[..., 3:]; rgb = enc(np.clip(np.where(al > 0, pics[..., :3] / np.maximum(al, 1e-6), 0), 0, 1)); cards = (np.concatenate([rgb, al * op[:, None, None, None]], -1) * 255 + .5).astype(np.uint8); which = own[:, 1].astype(int)
    import dataclasses
    def card(k):
        def one(r):
            q = P.Mesh([(-.5, -.5, 0), (.5, -.5, 0), (.5, .5, 0), (-.5, .5, 0)], [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(cards[k]), double_sided=True, casts_shadows=False); nd = q.node
            nd.maps += tuple(dataclasses.replace(m, kind="emission", alpha=False) for m in nd.maps if m.kind == "color"); nd.base_color = (0., 0., 0.); nd.emission = tuple(r.glow); return q
        return one
    rows = P.Rows.from_samples(FPS * n, dict(place=place[order].astype(np.float32), turn=turn[order].astype(np.float32)), size=np.stack([la[K // 2], lb[K // 2], np.ones(N)], 1), which=which, glow=mid, time=X.time() - X.floor(X.time() * FPS + 1e-6) / FPS)
    scene.add(P.Copies(lambda r: [card(k)(r) for k in range(npic)], rows))
scene.wait(FRAMES / FPS); P.run(scene)
