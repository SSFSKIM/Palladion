"""exact.py SCENES [spp] [t] [WxH]: the exact pictures, and what the engine draws today beside them."""
import sys, time
import numpy as np
from study import *
names = scenes.SCENES if sys.argv[1] == 'all' else sys.argv[1].split(','); spp = int(sys.argv[2]) if len(sys.argv) > 2 else 64; t = float(sys.argv[3]) if len(sys.argv) > 3 else 1.; w, h = map(int, (sys.argv[4] if len(sys.argv) > 4 else '960x540').split('x'))
for n in names:
    T0 = time.time(); s = Study(n, w, h); s.frame(t); T1 = time.time(); s.view(); s.light(64); T2 = time.time(); s.truth(spp); T3 = time.time(); a = s.picture()
    e = s.d.create_command_encoder(); s.go(e, s.kernel('ways', 'csPlain'), (s.ns,), sOut=s.f['sB']); s.submit(e, True); b = s.picture(s.f['sB']); tag = n.replace('@', '-'); save(np.concatenate([b, a], 1), f'{tag}-today-exact.png'); d = differ(a, b); print(n, f'tris {len(s.tris)} extra {s.extra} build {T1 - T0:.1f}s light {T2 - T1:.1f} walks {T3 - T2:.1f}s today off by {d.mean():.2f}, 99th {np.percentile(d, 99):.1f}', flush=True)
