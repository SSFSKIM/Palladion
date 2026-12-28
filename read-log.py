"""read-log.py DIR: per film and arm, from arms-log: cost up to frame 40, steady rate, fetched and live driver memory, sizes that go round."""
import sys
from pathlib import Path
from collections import Counter, defaultdict
D = Path(sys.argv[1]); G = 2**30
for p in sorted(D.glob("*.log")):
    ev = [tuple(map(int, l.split())) for l in p.read_text().splitlines()]
    fr, used, lim, t0 = [], [], 0, 0
    for l in Path(str(p) + ".frames").read_text().splitlines():
        k, *v = l.split()
        if k == "limit": lim = int(v[0])
        elif k == "begun": t0 = int(v[0])
        elif k == "frame": fr.append(float(v[0]))
        else: used.append((int(v[0]), int(v[1])))
    live = peak = before = 0; per = defaultdict(int); frees = defaultdict(int); made = Counter(); gone = Counter()
    for ns, b, _ in ev:
        live += b
        at = (ns - t0) / 1e6
        if at < 0: before += max(b, 0); continue
        if at > fr[-1]: break
        peak = max(peak, live)
        i = next((i for i, x in enumerate(fr) if x >= at), len(fr)) // 40
        if b > 0: per[i] += b; made[b] += 1
        else: frees[i] -= b; gone[-b] += 1
    n = len(fr); half = n // 2
    big = [u for ns, u in used if (ns - t0) / 1e6 > fr[half]]
    print(f"\n{p.stem}: {n} frames; limit {lim/1e9:.1f} GB; fetched before (12 warm-up frames) {before/G:.1f} GiB")
    print(f"  first 40: {fr[39]:.0f} ms, {per[0]/G:.2f} GiB; second half: {(fr[-1]-fr[half])/(n-1-half):.2f} ms a frame, {sum(v for k,v in per.items() if k*40>=half)/G:.2f} GiB; live most {peak/1e9:.1f} GB; charged most in it {max(big or [0])/1e9:.1f}")
    print("  GiB by 40 frames:", " ".join(f"{per[i]/G:.1f}/{frees[i]/G:.1f}" for i in range((n + 39) // 40)))
    print("  round:", ", ".join(f"{b/2**20:.0f} MiB x{c} made, {gone[b]} freed" for b, c in sorted(made.items(), key=lambda x: -x[0] * x[1])[:8]))
