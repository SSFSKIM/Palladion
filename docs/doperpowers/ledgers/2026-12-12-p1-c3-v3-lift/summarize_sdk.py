"""Compress sdk_adds.json as summarize_adds.py does release_adds.json."""
import json, sys
d = json.load(open(sys.argv[1]))
def fmt(dr): return " ".join(n if o >= 0.999 else f"{n}({o})" for n, o in dr)
for k, v in d.items():
    if isinstance(v, str):
        print(k, "|", v); continue
    out, prev = [], None
    for i, dr in enumerate(v):
        kk = " ".join(n for n, _ in dr)
        if kk != prev: out.append([i, i, dr, dr]); prev = kk
        else: out[-1][1] = i; out[-1][3] = dr
    print(k + ":", "; ".join(f"{i}-{j}: {fmt(a)}" + (f" .. {fmt(b)}" if j > i else "") for i, j, a, b in out))
