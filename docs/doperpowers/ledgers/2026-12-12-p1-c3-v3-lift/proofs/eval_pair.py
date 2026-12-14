"""Per supported example: B' and C's runner-built packages, every frame's keys compared, and
`pld-ir evaluate` over every frame timed alternately, best of R each.
usage: eval_pair.py <bprime dir> <c dir> [R]"""
import json, os, subprocess, sys, time
E = os.environ["PALLADION_PLD_IR"]
b, c = sys.argv[1:3]
R = int(sys.argv[3]) if len(sys.argv) > 3 else 7
def keys(p):
    return [json.loads(l) for l in subprocess.run([E, "keys", p], capture_output=True, text=True, check=True).stdout.splitlines() if l.strip()]
def t(p):
    s = time.perf_counter(); subprocess.run([E, "evaluate", p], check=True, capture_output=True); return time.perf_counter() - s
for n in sorted(os.listdir(c)):
    pb, pc = f"{b}/{n}/scene.pldn", f"{c}/{n}/scene.pldn"
    if not (os.path.isfile(pb) and os.path.isfile(pc)):
        continue
    kb, kc = keys(pb), keys(pc)
    moved = sum(any(x[k] != y[k] for k in ("view", "tier1", "overlay")) for x, y in zip(kb, kc))
    tb, tc = [], []
    for _ in range(R):
        tb.append(t(pb)); tc.append(t(pc))
    print(f"{n}: frames {len(kb)}/{len(kc)}, drawn content moves in {moved}; evaluate best B' {min(tb)*1000:.1f} ms, C {min(tc)*1000:.1f} ms ({(min(tc)/min(tb)-1)*100:+.1f}%); median B' {sorted(tb)[R//2]*1000:.1f}, C {sorted(tc)[R//2]*1000:.1f}")
