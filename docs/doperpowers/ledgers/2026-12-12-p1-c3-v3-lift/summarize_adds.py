"""Compress release_adds.json: per shape, runs of frames with the same drawn list (names in paint
order, opacity shown where under 1)."""
import json, sys
d = json.load(open(sys.argv[1]))
for name, frames in d.items():
    rows, prev, start = [], None, 0
    def fmt(dr): return " ".join(n if o >= 0.999 else f"{n}({o})" for n, o in dr)
    def key(dr): return " ".join(n for n, _ in dr)
    out = []
    for i, (k, dr) in enumerate(frames):
        kk = (k, key(dr))
        if kk != prev:
            out.append([k, i, i, dr, dr]); prev = kk
        else:
            out[-1][2] = i; out[-1][4] = dr
    print(name)
    for k, i, j, a, b in out:
        print(f"   play {k} frames {i}-{j}: {fmt(a)}" + (f"  ...  {fmt(b)}" if j > i else ""))
