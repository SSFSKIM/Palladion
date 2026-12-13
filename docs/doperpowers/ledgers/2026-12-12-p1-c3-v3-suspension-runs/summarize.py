"""Compresses shapes.out: per run, the stretches of identical rows."""
import sys
cur, rows, out = None, [], []
for line in open(sys.argv[1]):
    if not line.startswith("  t "):
        if cur: out.append((cur, rows))
        cur, rows = line.strip(), []
    else:
        t, r = line.strip()[2:].split(": ", 1); rows.append((float(t), r))
if cur: out.append((cur, rows))
for title, rows in out:
    segs = []
    for t, r in rows:
        if segs and segs[-1][2] == r: segs[-1][1] = t
        else: segs.append([t, t, r])
    print(title); print("   " + "; ".join(f"{a:.1f}-{b:.1f}: {r}" for a, b, r in segs))
