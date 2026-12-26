"""python levels.py SCENE CELL SECONDS NAME [key=value ...]: a scene of smoke on bricks that come and go; CELL is the stuff's."""
import hashlib, os, sys, time
import numpy as np
from card import Card, held, push
from smoke import SCENES, Look, G
from view import film, sheet
NONE = 0xffffffff; ALL27 = np.array([(x, y, z) for z in (-1, 0, 1) for y in (-1, 0, 1) for x in (-1, 0, 1)])
BRICK = np.dtype([('at', 'i4', 3), ('level', 'u4'), ('up', 'u4'), ('nb', 'u4', 27)])
key = lambda a, level: (a[..., 0].astype('i8') + (1 << 18)) | (a[..., 1].astype('i8') + (1 << 18)) << 20 | (a[..., 2].astype('i8') + (1 << 18)) << 40 | np.int64(level) << 60
def places(k): return np.stack([(k >> i & (1 << 20) - 1) - (1 << 18) for i in (0, 20, 40)], -1)


class Levels:
    def __init__(s, card, q, cell, pool=9000, levels=4, fine=0, lat=.22, les=.1, noise=.25, nu=1.5e-5, eps=.004, each=0, rough=.03):
        s.c, s.q, s.cell = card, q, cell; s.pool, s.first, s.top = int(pool), int(fine), int(fine) + int(levels) - 1; B = lambda n, k='f4': card.buffer(None, n, k); n = s.pool * 512
        s.m, s.s = [B(10 * n), B(10 * n)], [B(2 * n), B(2 * n)]; s.flow, s.bricks, s.list, s.most, s.count, s.rec = B(3 * n), B(s.pool * 128, 'u1'), B(s.pool * 4, 'u4'), B(9 * s.pool, 'u4'), B(8, 'u4'), B(512, 'u1')
        for b in [*s.m, *s.s, s.flow, s.bricks, s.list] if os.environ.get('P3_FILLED') else []: card.fill(b, 0x7fc0dead)
        s.k = {e: card.kernel('levels', e) for e in ('flow', 'means', 'born', 'carry', 'spread')}; s.lat, s.eps, s.noise, s.les, s.nu, s.pull, s.rough = lat, eps, q.get('noise', noise), les, nu, int(each), rough
        s.keys = np.zeros(0, 'i8'); s.slots = np.zeros(0, 'u4'); s.flip = [0] * (s.top + 1); s.b = 0; s.t = 0.; s.done = 0; s.fast = np.linalg.norm(q['v']); s.dt = 0.; s.h = cell * 2 ** s.first; s.cycle = 1 << (s.top - s.first); s.pace(); s.write(); s.turn()
    def pace(s):
        """The step for the next frame, by what is the fastest now; the speeds of before go over into it."""
        q = s.q; on = s.t < q['until']; need = max(s.fast * 1.2, np.linalg.norm(q['wind']) * 1.3, np.linalg.norm(q['v']) * 1.6 if on else 0, .05 * s.h * 24); n = int(np.ceil(need / (s.lat * s.h * 24) / s.cycle)) * s.cycle
        if s.dt and .7 < 1 / 24 / n / s.dt <= 1.001: n = round(1 / 24 / s.dt)
        s.rate = 1 / 24 / n / s.dt if s.dt else 1.; s.steps, s.dt = n, 1 / 24 / n; s.each = s.pull or max(1, int(1.5 / 2 ** s.first / max(need * s.dt / s.h, .02))); s.each = min(s.each, 12)
    def write(s):
        q, h = s.q, s.h; v = lambda a: np.asarray(a, float) * s.dt / h; on = 1. if s.t < q['until'] else 0.; ball = q.get('ball') or (0, 0, 0, 0)
        s.rec.put(np.frombuffer(push('9Q4I4f3ff4f4f4f4f4f4f4f', s.m[0].at, s.m[1].at, s.s[0].at, s.s[1].at, s.flow.at, s.bricks.at, s.list.at, s.most.at, s.count.at, s.pool, s.first, int(q['ground']), 0, s.cell, G / 300 * s.dt ** 2 / h, 0, s.noise, *v(q['wind']), s.t * 10 * .55 / q['r'] * (1 if q['r'] > .1 else .05),
            *q['src'], q['r'], *v(q['v']), on, 1., q['heat'], 1. if q['disc'] else 0., q['disc'], *ball, 0, 0, 0, 0, q.get('cool', .8) ** (s.dt * s.each), 1., s.les, s.rate, s.nu * s.dt / h ** 2, 0, 0, 0), np.uint8))
    def run(s, k, start, n, flip=0, old=0, mix=0, b=0, c=0, two=False):
        n = n * 2 if two else n
        if n: assert n < 65536; s.c.run(s.k[k], (n,), push('Q6I', s.rec.at, start, flip, old, mix, b, c))
    def turn(s):
        """Which bricks there are from now on: about the stuff a brick wider, each level about the finer a brick wider."""
        q = s.q; s.c.go(); lev = s.keys >> 60; e = 8 * s.cell; low, high = np.floor(np.array(q['low']) / e), np.ceil((np.array(q['low']) + q['size']) / e); lists = []; P = np.zeros((0, 3), int)
        m = s.most.get().view('f4').reshape(-1, 9)[s.slots] if len(s.keys) else np.zeros((0, 9)); m[~np.isfinite(m)] = 1e9; at = places(s.keys); inbox = ((at << lev[:, None] < high) & (at + 1 << lev[:, None] > low)).all(1); full = (m[:, 0] > s.eps) & inbox; half = ALL27[ALL27.min(1) >= 0]; coarsest = max(s.top - 1, 0)
        if s.t < q['until']:
            r = np.array([q['r'], q['r'], q['disc'] or q['r']]); a, b = np.floor((np.array(q['src']) - r) / e).astype(int), np.floor((np.array(q['src']) + r) / e).astype(int); P = np.stack(np.meshgrid(*(np.arange(i, j + 1) for i, j in zip(a, b)), indexing='ij'), -1).reshape(-1, 3)
        for l in range(s.top + 1):  # what is there and too rough for the next level; what the next level finds too rough for itself; what the finer one lies in
            mine = at[(lev == l) & full & ((m[:, 1:].max(1) > s.rough) | (l == coarsest))]; up = (lev == l + 1) & full; i, c = np.nonzero(m[up, 1:] > 5 * s.rough) if l < coarsest else ([], []); P = np.concatenate([P, mine, at[up][i] * 2 + half[c]])
            k = np.unique(key((P[:, None] + ALL27).reshape(-1, 3), l)); P = places(k)
            if q['ground']: k = k[P[:, 2] >= 0]; P = places(k)
            lists.append(k); P = np.unique(P >> 1, axis=0) if len(P) else P
        now = np.concatenate(lists); assert len(now) < s.pool, f'{len(now)} bricks'; i = np.searchsorted(s.keys, now); i = np.minimum(i, max(len(s.keys) - 1, 0)); known = s.keys[i] == now if len(s.keys) else np.zeros(len(now), bool)
        slots = np.zeros(len(now), 'u4'); slots[known] = s.slots[i[known]] if len(s.keys) else 0; free = np.ones(s.pool, bool); free[slots[known]] = False; slots[~known] = np.flatnonzero(free)[:(~known).sum()]
        def find(k): j = np.minimum(np.searchsorted(now, k), len(now) - 1); return np.where(now[j] == k, slots[j], NONE)
        lev = now >> 60; at = places(now); r = np.zeros(s.pool, BRICK); r['at'][slots] = at; r['level'][slots] = lev; r['up'][slots] = np.where(lev < s.top, find(key(at >> 1, 0) | np.minimum(lev + 1, s.top) << 60), NONE); r['nb'][slots] = find(key(at[:, None] + ALL27, 0) | lev[:, None] << 60)
        s.bricks.put(r.view('u1')); s.n = [len(k) for k in lists]; s.starts = np.cumsum([0, *s.n])[:-1].tolist(); new = [slots[(lev == l) & ~known] for l in range(s.top + 1)]; s.list.put(np.concatenate([slots, *new]).astype('u4')); at0 = len(slots)
        for l in reversed(range(s.top + 1)): s.run('born', at0 + sum(len(a) for a in new[:l]), len(new[l]), s.flip[l], s.flip[min(l + 1, s.top)], b=s.b, c=(1 if l >= s.first else 0) | 2)
        s.c.fill(s.most); s.keys, s.slots = now, slots; s.c.go()
    def pull_stuff(s):
        f = s.first
        for l in range(s.top + 1):
            k = max(l, f); s.run('carry', s.starts[l], s.n[l], s.flip[k], 0, int(np.float32(s.since / 2 ** (k - f)).view('u4')) if l > f else 0, s.b, c=int(l > f), two=True)
        s.b ^= 1
        for l in range(s.top): s.run('means', s.starts[l], s.n[l], b=s.b, c=1)
        s.run('born', s.starts[f], s.n[f], c=8); s.since = 0
    def step(s, l, mix=0):
        up = min(l + 1, s.top); s.run('flow', s.starts[l], s.n[l], s.flip[l], s.flip[up] ^ 1, mix, s.b, two=True); s.flip[l] ^= 1
        if l == s.first:
            s.done += 1; s.since += 1
            if s.since >= s.each: s.pull_stuff()
        else:
            s.step(l - 1, 0); s.step(l - 1, 1); s.run('means', s.starts[l - 1], s.n[l - 1], s.flip[l - 1], s.flip[l])
    def frame(s):
        s.pace(); s.write(); s.c.fill(s.count); t = 0.; s.since = 0; s.cells = 0; turns = max(s.cycle, int(6 / 2 ** s.first / (1.2 * s.lat)) // s.cycle * s.cycle)
        if abs(s.rate - 1) > 1e-6:
            for l in range(s.first, s.top + 1): s.run('born', s.starts[l], s.n[l], s.flip[l], c=4)
        for i in range(0, s.steps, s.cycle):
            s.step(s.top); s.cells += sum(n * 512 * (s.cycle >> max(l - s.first, 0)) for l, n in enumerate(s.n) if l >= s.first)
            if (i + s.cycle) % turns == 0 or i + s.cycle == s.steps:
                if s.since: s.pull_stuff()
                t += s.c.go(); s.turn()
        c = s.count.get(); s.fast = c[0] / 1e6 * s.h / s.dt; s.t += 1 / 24; return t, s.fast, int(c[1])
    def box(s, dense, n, seen=0):
        s.c.fill(dense); low = np.floor(np.array(s.q['low']) / (s.cell * 2 ** seen) + .5).astype(int)
        for l in reversed(range(seen, s.top + 1)): s.c.run(s.k['spread'], (s.n[l], 8 ** (l - seen)), push('2Q3iI5I', s.rec.at, dense.at, *low, s.starts[l], *n, s.b, l - seen))
        s.c.go()


if __name__ == '__main__':
    name, cell, seconds, out = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), os.path.expanduser('~/p3/out/' + sys.argv[4]); o = {k: float(v) for k, v in (a.split('=') for a in sys.argv[5:])}
    q = dict(SCENES[name]); seen = int(o.pop('seen', 0)); far = o.pop('far', 0); card = Card(); q.update(dict(size=(20 + far, 16, 24), low=(-4, -8, 0), eye=(8 + far / 4, -30 - far * .8, 6), at=(8 + far / 2, 0, 9)) if far else {}); q.update({k: o.pop(k) for k in list(o) if k in q}); s = Levels(card, q, cell, **o); fine = cell * 2 ** seen; n = [int(np.ceil(a / fine / 8)) * 8 for a in q['size']]; dense = card.buffer(None, int(np.prod(n)) * 2, 'f4'); v = Look(card, q, fine, n)
    print(f'{name}: a box of {np.prod(n) / 1e6:.1f} M cells, flow cells of {s.h * 100:.3g} cm, on {card.name}', flush=True); shots, spent, began, bad = [], 0., time.time(), 0
    for f in range(int(seconds * 24)):
        w = time.time(); t, fast, bad = s.frame(); wall = time.time() - w; spent += t; s.box(dense, n, seen); shots.append(v.frame(dense))
        if f % (12 if seconds < 7 else 48) == 11 or f < 2: print(f'{(f + 1) / 24:5.2f} s: fastest {fast:.2f} m/s, {s.steps} steps, carried every {s.each}, bricks {s.n}, {s.cells / 1e6:.0f} M cell steps, {t * 1e3:.0f} ms of card ({wall * 1e3:.0f} by the clock), none {bad}', flush=True)
        if bad or time.time() - began > float(os.environ.get('P3_MOST', 95)): break
    print(held(card) if os.environ.get('P3_EACH') else '', f'{spent / len(shots) * 24:.2f} s of card a second of film; the last moment {hashlib.sha256(dense.get().tobytes()).hexdigest()[:12]}'); film(out + '.mp4', shots, 24); sheet(out + '.jpg', [shots[int(i)] for i in np.linspace(len(shots) / 12, len(shots) - 1, 9)], 3)
