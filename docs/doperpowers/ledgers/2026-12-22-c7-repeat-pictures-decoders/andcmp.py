"""Compare Dec.java's per-frame MD5s and times with ffmpeg's software decode."""
import sys, os, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
FF = "/opt/homebrew/bin/ffmpeg"; cache = {}
def ref(f):
    if f not in cache:
        o = subprocess.run([FF, "-v", "error", "-threads", "2", "-i", f"files/{f}", "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "yuv420p", "-f", "framemd5", "-"], capture_output=True, text=True).stdout
        cache[f] = [l.split(",")[-1].strip() for l in o.splitlines() if l and l[0] != "#"]
    return cache[f]
cur = None; runs = []
for l in open(sys.argv[1]):
    w = l.split()
    if not w: continue
    if w[0] == "CODEC": print(l.strip())
    elif w[0] == "RUN": cur = dict(codec=w[1], file=w[2], fr=[], note=""); runs.append(cur)
    elif w[0] == "F": cur["fr"].append((int(w[2]), w[3]))
    elif w[0] in ("FAIL", "STUCK"): cur["note"] = l.strip()
for r in runs:
    want = ref(r["file"]); got = r["fr"]; d = sum(a[1] != b for a, b in zip(got, want)); t = sum(round(a[0] * 60 / 1e6) != i for i, a in enumerate(got))
    print("OK " if not d and not t and len(got) == len(want) and not r["note"] else "SEE", r["codec"], r["file"], f"frames {len(got)}/{len(want)} differ {d} wrong times {t}", r["note"])
