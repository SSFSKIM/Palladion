import sys, os, subprocess, json
os.environ.setdefault("FF", "/opt/homebrew/bin/ffmpeg"); os.chdir(os.path.expanduser("~/.local/share/c7-repeats"))
argv = sys.argv; sys.argv = ["x"]; sys.path.insert(0, "tool"); import edit; sys.argv = argv
for name in argv[1:]:
    seq = json.load(open(f"files/{name}.json"))["seq"]; big = max(set(seq[1:-1]), key=lambda x: (seq.count(x), -x) if x != seq[0] and x != seq[-1] else (0, 0)); A = seq.index(big); B = A + seq.count(big) - 1; M = (A + B) // 2; r = {}
    if len(seq) > 600: exp_x2 = None
    for v in ("rep", "ctl"):
        p = subprocess.run(["tool/avedit", f"files/{name}.{v}.mp4", str(A), str(B), f"tmp/ave-{name}-{v}"], capture_output=True, text=True); o = {}
        for l in p.stdout.splitlines():
            k = l.split()[0]
            if l.endswith("done"): f = f"tmp/ave-{name}-{v}-{k}.mp4"; o[k] = (edit.decode(f), edit.pts(f)); os.remove(f)
            else: o[k] = l
        r[v] = o
        if p.returncode: print("rc", p.returncode, p.stderr[-300:])
    want = {"pass-start-in-run": seq[M:M + 100], "pass-end-in-run": seq[:M], "enc-start-in-run": seq[M:B + 20], "enc-join-in-run": seq[:M] + seq[B - 2:B + 20]}
    for k in r["ctl"]:
        a, b = r["rep"].get(k), r["ctl"][k]
        if k == "grabs": print("OK " if a == b else "SEE", name, k, a, "" if a == b else b); continue
        if isinstance(a, str) or isinstance(b, str): print("SEE", name, k, a, b); continue
        (ia, ea), pa = a; (ib, eb), pb = b; w = want.get(k)
        print("OK " if ia == ib and pa == pb and not ea and (w is None or ia == w) else "SEE", name, k, "frames", len(ia), len(ib), "ids differ", sum(x != y for x, y in zip(ia, ib)), "pts equal", pa == pb, "as intended" if w and ia == w else f"intended {len(w)} frames" if w else "", ea[:1], eb[:1], flush=True)
