"""times.py SCENES [WxH] [WAYS] [repeats]: ms of each step on the card. Run it alone, under the measuring lock."""
import sys, time
from ways import *
names = sys.argv[1].split(','); w, h = map(int, (sys.argv[2] if len(sys.argv) > 2 else '1920x1080').split('x')); W = (sys.argv[3] if len(sys.argv) > 3 else 'fast').split(','); rep = int(sys.argv[4]) if len(sys.argv) > 4 else 40
for n in names:
    s = Ways(n, w, h); b = s.BUILD_T if s.BUILD_T >= 0 else 1.; s.frame(b); s.build(); s.frame(b); s.rows(); s.frame(1.); s.view(); s.light(16); m = s.mask(); T0 = time.time(); f = s.d.timestamp_frequency if hasattr(s.d, 'timestamp_frequency') else None
    while time.time() - T0 < (12 if n == names[0] else 3): s.way(W[0])
    for y in W:
        R = []
        for _ in range(rep): e = s.d.create_command_encoder(); s.clock = []; e.write_timestamp(s.q, 0); s.way(y, e); s.submit(e, True); R.append(np.diff(s.q.get_timestamp_results(0, len(s.clock) + 1)) * 1e3); names_ = s.clock
        s.clock = None; R = np.sort(np.array(R), 0)[:max(rep // 10, 1)].mean(0) if len(R[0]) else []; print(f'{n} {w}x{h} {y}: {sum(R):.2f} ms = ' + ', '.join(f'{a} {b:.2f}' for a, b in zip(names_, R)) + f' | {getattr(s, "used", s.LEVELS)} levels, {s.extra} further surfaces, body on {m.mean():.0%} of the picture, {s.np_[-1]} places in {len(s.K)} bodies', flush=True)
