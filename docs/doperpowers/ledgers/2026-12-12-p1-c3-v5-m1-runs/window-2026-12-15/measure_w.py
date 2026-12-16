"""Untimed: bake.record on a scene, cold (first in a fresh process) then warm (again in it), per
author call; `count` mode counts the watch's CALL callbacks instead (a wrapper, so not timed)."""
import sys, time, hashlib, importlib.util
mode, path = sys.argv[1], sys.argv[2]
spec = importlib.util.spec_from_file_location("scene_mod", path); mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
from palladion.animation import bake
calls = [0]
own = hasattr(bake, "_CALLBACKS")  # W counts its own callbacks: no wrapper, whose frame would shift its reads
if mode == "count" and not own:
    mon = sys.monitoring
    real = mon.register_callback
    def reg(tool, ev, fn):
        if fn is not None and ev == mon.events.CALL:
            def counted(*a):
                calls[0] += 1
                return fn(*a)
            return real(tool, ev, counted)
        return real(tool, ev, fn)
    mon.register_callback = reg
def run():
    s = mod.make(); bake.seed_generators("scene:x")
    with bake.forced(s):
        t0 = time.perf_counter(); samples = bake.record(s); t1 = time.perf_counter()
    return t1 - t0, samples
N = int(sys.argv[3])
out = []
for k in range(2):
    c0 = bake._CALLBACKS[0] if own else calls[0]
    t, samples = run()
    out.append((t, (bake._CALLBACKS[0] if own else calls[0]) - c0))
h = hashlib.sha256("\n".join(repr(t) for t in samples.tracks).encode()).hexdigest()[:16]
if mode == "count":
    print(f"count cold {out[0][1]/N:.1f}/call warm {out[1][1]/N:.1f}/call samples {h}")
else:
    print(f"time cold {out[0][0]/N*1e6:.0f} us/call warm {out[1][0]/N*1e6:.0f} us/call samples {h}")
