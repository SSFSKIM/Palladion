"""Compare NVDEC's per-frame MD5s and timestamps with ffmpeg's software decode of the same file."""
import sys, os, check
for f in sys.argv[1:]:
    ref, pts, err = check.md5s(f); n = os.path.basename(f); out = []
    for k in ("cuda", "cuvid"):
        rows = [l.split(",") for l in open(f"nvdec/{n}.{k}.md5") if l.strip() and l[0] != "#"]; got = [r[-1].strip() for r in rows]; p = [int(r[2]) for r in rows]
        tb = next(l.split()[2] for l in open(f"nvdec/{n}.{k}.md5") if l.startswith("#tb 0")).split("/"); p = [x * int(tb[0]) * 60 / int(tb[1]) for x in p]
        e = open(f"nvdec/{n}.{k}.err").read().strip()
        d = sum(a != b for a, b in zip(ref, got)) + abs(len(ref) - len(got)); out.append(f"{k}: {'ok' if not d and p == pts else 'BAD diff=%d frames=%d pts=%s' % (d, len(got), p == pts)}{' STDERR ' + e[:150] if e else ''}")
    print(n, len(ref), "; ".join(out), flush=True)
