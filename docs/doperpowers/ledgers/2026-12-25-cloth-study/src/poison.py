"""poison.py SCENE SPACING FRAMES: the same run with new memory as the driver gives it, all ones, and three times random words. A kernel or a copy that reads what nobody wrote gives another cloth, another picture, or hangs."""
import sys, time, hashlib, numpy as np
from card import Card
name, s, n = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]); word = [None]; g = np.random.default_rng(5); real = Card.buffer
def buffer(c, a=None, n=None, dtype=None, width=()):
    """As Card.buffer, but the memory is filled first, and written after that as always."""
    make = c.vk.vk_buffer; size = []
    class Vk:
        def __getattr__(_, k): return getattr(vk, k)
        def vk_buffer(_, bytes, host):
            id = vk.vk_buffer(bytes, host); w = word[0]
            if w is not None: q = np.full(bytes // 4 + 1, w, np.uint32) if w != 'random' else g.integers(0, 1 << 32, bytes // 4 + 1, np.uint32); vk.vk_copy(id, q.ctypes.data, 0, bytes, 1)
            return id
    vk = c.vk; c.vk = Vk()
    try: return real(c, a, n, dtype, width)
    finally: c.vk = vk
Card.buffer = buffer
from sim import Run
from scenes import scene
from view import View
P, F, X, r, v = scene(name, s); C = None; first = None; bad = 0
for w in (None, 0xffffffff, 'random', 'random', 'random'):
    word[0] = w; t = time.time(); R = Run(P, F, X, card=C, verbose=C is None, **r); C = R.c; B = r.get('bodies', []); V = View(C, F, P if len(P) == len(X) else P[r['pattern_of']], [(b[0], b[1]) for b in B], size=(640, 360), **v); [R.step() for _ in range(n)]
    x, q = R.read(); p = V.frame(x, [b[2](R.t) for b in B]); h = [hashlib.sha256(np.ascontiguousarray(a).tobytes()).hexdigest()[:12] for a in (x, q, p)]; first = first or h; bad += h != first; print('as given' if w is None else 'random' if w == 'random' else 'all ones', 'places, speeds, picture', *h, 'the same' if h == first else 'OTHER', f'fastest {np.linalg.norm(q, axis=1).max():.2f} pairs {R.lastcount[1]}, {time.time() - t:.1f} s', flush=True)
    for b in [*R.b.values(), R.scene, *(x for x in (R.pinbuf,) if x is not None), V.uv, V.f, V.v, V.depth, V.id, V.rgb, V.sd, V.g]: 
        if hasattr(b, 'free'): b.free()
raise SystemExit(bad)
