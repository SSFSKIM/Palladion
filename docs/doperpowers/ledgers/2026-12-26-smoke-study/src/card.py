"""The card, from Python: buffers by address, kernels by name, one call for a run of dispatches."""
import ctypes, os, struct, subprocess, hashlib
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); CACHE = os.path.expanduser(os.environ.get('P3_CACHE', '~/p3/cache')); os.makedirs(CACHE, exist_ok=True)
DEPS = os.environ.get('PALLADION_INSTALL', ''); SLANGC = os.environ.get('SLANGC', 'slangc')
EACH = os.environ.get('P3_EACH')       # every dispatch by itself, and how long each kernel held the card at most
CMD = np.dtype([('pipe', 'u4'), ('x', 'u4'), ('y', 'u4'), ('z', 'u4'), ('indirect', 'u4'), ('barrier', 'u4'), ('off', 'u8'), ('push', 'u1', 128)])


class Buffer:
    def __init__(s, card, id, size, dtype, shape): s.card, s.id, s.size, s.dtype, s.shape = card, id, size, np.dtype(dtype), shape; s.at = card.vk.vk_address(id)
    def free(s): s.card.vk.vk_free(s.id)
    def put(s, a, first=0):
        a = np.ascontiguousarray(a, s.dtype); assert first * (s.size // s.shape[0]) + a.nbytes <= s.size, f'{a.nbytes} bytes into {s.size}'; s.card.vk.vk_copy(s.id, a.ctypes.data, first * (s.size // s.shape[0]), a.nbytes, 1); return s
    def get(s, n=None):
        n = s.shape[0] if n is None else n; a = np.empty((n, *s.shape[1:]), s.dtype)
        if n: s.card.vk.vk_copy(s.id, a.ctypes.data, 0, a.nbytes, 0)
        return a


class Card:
    def __init__(s, want=os.environ.get('P3_CARD', 'NVIDIA')):
        so = f'{HERE}/vk.so'; s.vk = ctypes.CDLL(so); v = s.vk; v.vk_address.restype = ctypes.c_uint64; v.vk_run.restype = ctypes.c_double; v.vk_buffer.argtypes = [ctypes.c_uint64, ctypes.c_int]; v.vk_run.argtypes = [ctypes.c_void_p, ctypes.c_uint64]; v.vk_copy.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint64, ctypes.c_uint64, ctypes.c_int]; v.vk_pipeline.argtypes = [ctypes.c_char_p, ctypes.c_uint64, ctypes.c_char_p]
        n = ctypes.create_string_buffer(256)
        if v.vk_open(want.encode(), n, 256): raise SystemExit(f'no card named {want}')
        s.name = n.value.decode(); s.kernels = {}; s.longest = {}; s.list = []; s.seconds = 0.
    def buffer(s, a=None, n=None, dtype=None, width=()):
        if a is not None: a = np.ascontiguousarray(a); b = Buffer(s, s.vk.vk_buffer(max(a.nbytes, 16), 0), a.nbytes, a.dtype, a.shape); return b.put(a) if a.nbytes else b
        shape = (int(n), *width); size = int(np.prod(shape)) * np.dtype(dtype).itemsize; b = Buffer(s, s.vk.vk_buffer(max(size, 16), 0), size, dtype, shape); s.fill(b); s.go(); return b
    def kernel(s, file, entry, **D):
        k = (file, entry, *sorted(D.items()))
        if k not in s.kernels:
            text = ''.join(open(f'{HERE}/{f}').read() for f in sorted(os.listdir(HERE)) if f.endswith('.slang')); h = hashlib.sha256((repr(k) + text).encode()).hexdigest()[:20]; out = f'{CACHE}/{h}.spv'
            if not os.path.exists(out):
                r = subprocess.run([SLANGC, f'{HERE}/{file}.slang', '-entry', entry, '-stage', 'compute', '-target', 'spirv', '-profile', 'spirv_1_6', '-fvk-use-scalar-layout', '-fp-mode', 'precise', '-O3', '-I', HERE, *(f'-D{a}={b}' for a, b in D.items()), '-o', out + f'.{os.getpid()}'], capture_output=True, text=True)
                if r.returncode: raise SystemExit(r.stderr)
                pin(out + f'.{os.getpid()}'); os.replace(out + f'.{os.getpid()}', out)
            b = open(out, 'rb').read(); s.kernels[k] = s.vk.vk_pipeline(b, len(b), b'main')
        return s.kernels[k]
    def fill(s, b, word=0): c = np.zeros(1, CMD); c['pipe'] = 0xffffffff; c['x'] = b.id; c['y'] = word; c['indirect'] = 0xffffffff; c['barrier'] = 1; s.list.append(c)
    def run(s, kernel, groups, push, indirect=None, barrier=True):
        c = np.zeros(1, CMD); c['pipe'] = kernel; c['x'], c['y'], c['z'] = (*groups, 1, 1)[:3]; c['indirect'] = 0xffffffff if indirect is None else indirect[0].id; c['off'] = 0 if indirect is None else indirect[1]; c['barrier'] = barrier; assert len(push) <= 128, len(push); c['push'][0, :len(push)] = np.frombuffer(push, np.uint8); s.list.append(c); return c
    def go(s):
        if not s.list: return 0.
        c = np.concatenate(s.list); s.list = []; t = 0.       # short submissions, so that the card can turn to others between them
        n = 1 if EACH else 192
        for i in range(0, len(c), n):
            q = c[i:i + n]; d = s.vk.vk_run(q.ctypes.data, len(q)); t += d
            if EACH: k = int(q['pipe'][0]); s.longest[k] = max(s.longest.get(k, 0.), d)
        s.seconds += t; return t


def held(card): n = {v: k[1] for k, v in card.kernels.items()}; return 'held the card at most, ms: ' + ', '.join(f'{n.get(k, "fill")} {t * 1e3:.2f}' for k, t in sorted(card.longest.items(), key=lambda x: -x[1]))
def pin(path):
    """Marks every float operation NoContraction, as the engine's NO_CONTRACT does, so a driver may not fuse two of them."""
    w = np.fromfile(path, np.uint32); ops = {126, 127, 129, 131, 133, 136, 140, 141, 142, 143, 144, 145, 146, 147, 148}; i = 5; ids, have, first = [], set(), None
    while i < len(w):
        n, op = int(w[i]) >> 16, int(w[i]) & 0xffff
        if op in (71, 72) and first is None: first = i
        if op == 71 and n == 3 and int(w[i + 2]) == 42: have.add(int(w[i + 1]))
        if op in ops: ids.append(int(w[i + 2]))
        i += n
    add = np.array([[3 << 16 | 71, j, 42] for j in ids if j not in have], np.uint32).ravel()
    if first is None: raise SystemExit('no decoration to stand beside')
    np.concatenate([w[:first], add, w[first:]]).tofile(path)
def push(fmt, *v): return struct.pack('<' + fmt, *v)
