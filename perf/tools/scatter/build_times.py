"""build_times.py SCENES: how many walks a second the card does for a body's shares, and what the corners' factors take, without the way of the numbers through Python. Run it alone, under the measuring lock."""
import sys, time
from ways import *
for n in sys.argv[1].split(','):
    s = Ways(n, 960, 540); s.frame(0.); s.build(); s.frame(0.); k = s.K[0]; B, W = 256, 2048; acc = s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=B * k.n * 12); lost = s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=4); e = s.d.create_command_encoder(); e.clear_buffer(acc); e.clear_buffer(lost); s.submit(e, True); done = 0; T0 = None
    for z in range(0, 100000):
        e = s.d.create_command_encoder(); b = (z * 977) % max(k.n - B, 1); s.go(e, s.kernel('kept', 'csRows', BUILD=1), (B * 64,), {'a': [100., float(b), float(k.n), float(B)], 'b': [k.side, float(k.m), float(s.S_), float(k.i)], 'n': W // 64, 'pass': z * W, 'seed': z + 5}, acc=acc, lost=lost); s.submit(e, True)
        if T0 is None and z == 400: T0 = time.time()  # the clock is up by then
        elif T0: done += B * W
        if T0 and time.time() - T0 > 5: break
    r = done / (time.time() - T0); print(f'{n} {s.S.things[k.i].name}: {r / 1e6:.1f} million walks a second: 384 million in {384e6 / r:.1f} s, {k.n} places, {len(s.S.things[k.i].F)} triangles', flush=True)
