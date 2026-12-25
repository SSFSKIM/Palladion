import os, subprocess
import numpy as np
from card import push
nz = lambda v: np.asarray(v, float) / np.linalg.norm(v)
def normals(V, F):
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); m = np.stack([sum(np.bincount(F[:, k], n[:, c], len(V)) for k in range(3)) for c in range(3)], 1); return m / np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-20)


class View:
    """Pictures of one cloth and its bodies: view.frame(cloth points, [body points]) gives h x w x 3 bytes, twice as fine inside."""
    def __init__(s, card, F, uv, bodies=(), eye=(2, -5, 2), at=(1.5, 0, 1), fov=35, size=(960, 540), sun=(-.5, -.6, .8), color=(.75, .16, .12), other=(.62, .58, .52), line=.1, reach=3., middle=None):
        s.c, s.n, s.size = card, len(uv), size; w, h = size[0] * 2, size[1] * 2; s.w, s.h = w, h; s.Fs = [np.asarray(F)]; o = s.n
        for V, f in bodies: s.Fs.append(np.asarray(f)); o += len(V)
        off = np.cumsum([0, s.n] + [len(V) for V, _ in bodies]); f = np.concatenate([a + b for a, b in zip(s.Fs, off)]).astype(np.uint32); s.N = off[-1]; B = card.buffer; s.uv = np.zeros((s.N, 2), np.float32); s.uv[:s.n] = uv; s.f = B(f); s.v = B(None, s.N, 'f4', (8,)); s.depth, s.id, s.rgb = (B(None, w * h, 'u4') for _ in range(3)); R = 2048; s.sd = B(None, R * R, 'u4'); s.g = B(None, 256, 'u1'); s.nt = len(f)
        z = nz(np.asarray(at, float) - eye); x = nz(np.cross(z, (0, 0, 1))); y = np.cross(x, z); t = np.tan(np.radians(fov) / 2); S = nz(sun); u = nz(np.cross((0, 0, 1), S)); v = np.cross(S, u); mid = np.asarray(at if middle is None else middle, float)
        s.g.put(np.frombuffer(push('32f4I3ff3fI', *eye, 0, *x, t * w / h, *y, t, *z, 0, *S, 0, *(u / reach), 0, *(v / reach), 0, *mid, .5 / reach / 1.8, w, h, len(f), len(F), *color, line, *other, R), np.uint8)); s.k = [card.kernel('view', e) for e in ('raster', 'shade')]
    def frame(s, X, bodies=()):
        V = [np.asarray(X)] + [np.asarray(b) for b in bodies]; N = np.concatenate([normals(v, f) for v, f in zip(V, s.Fs)]); s.v.put(np.concatenate([np.concatenate(V), N, s.uv], 1).astype(np.float32)); c = s.c
        for b in (s.depth, s.id, s.sd): c.fill(b, 0xffffffff)
        p = lambda k: push('8QI', s.g.at, s.v.at, s.f.at, s.depth.at, s.id.at, s.sd.at, s.rgb.at, 0, 0)[:56] + push('I', k)
        for k in (0, 1, 2): c.run(s.k[0], ((s.nt + 63) // 64,), p(k))
        c.run(s.k[1], ((s.w + 7) // 8, (s.h + 7) // 8), p(3)); c.go(); a = s.rgb.get().view(np.uint8).reshape(s.h, s.w, 4)[..., :3].astype(np.uint16); return ((a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2] + 2) // 4).astype(np.uint8)
def film(path, frames, fps):
    h, w = frames[0].shape[:2]; p = subprocess.Popen([os.environ['FFMPEG'], '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{w}x{h}', '-r', str(fps), '-i', '-', *(('-c:v', 'h264_nvenc', '-cq', '18', '-preset', 'p5') if 'NVIDIA' in os.environ.get('P3_CARD', 'NVIDIA') else ('-c:v', 'mpeg4', '-q:v', '3')), '-pix_fmt', 'yuv420p', path], stdin=subprocess.PIPE); [p.stdin.write(f.tobytes()) for f in frames]; p.stdin.close(); p.wait()
def sheet(path, frames, cols=4):
    from PIL import Image
    h, w = frames[0].shape[:2]; r = (len(frames) + cols - 1) // cols; a = np.zeros((h * r, w * cols, 3), np.uint8)
    for i, f in enumerate(frames): a[i // cols * h:i // cols * h + h, i % cols * w:i % cols * w + w] = f
    Image.fromarray(a).save(path, quality=88)
