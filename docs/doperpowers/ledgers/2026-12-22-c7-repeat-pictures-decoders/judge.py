"""Judge a browser's results against ffmpeg's software decode. judge.py results/x.jsonl"""
import sys, json, os, subprocess, hashlib
R = os.path.expanduser("~/.local/share/c7-repeats"); FF = "/opt/homebrew/bin/ffmpeg"
LY = bytes(min(255, max(0, int((v - 16) * 1.1643 + 20.5) - 20)) for v in range(256)); LC = bytes(min(255, max(0, int((v - 128) * 255 / 224 + 144.485) - 16)) for v in range(256))
def ref(f, fmt, full=False):
    """SHA-1 of every frame of ffmpeg's decode; full: after the limited-to-full range step WebKit's decoder output has"""
    c = f"{R}/tmp/ref-{f}.{fmt}{"-full" if full else ""}.json"
    if os.path.exists(c): return json.load(open(c))
    p = subprocess.Popen([FF, "-v", "error", "-threads", "4", "-i", f"{R}/files/{f}", "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", fmt, "-f", "rawvideo", "-"], stdout=subprocess.PIPE)
    n = 1920 * 1080 * 3 // 2; out = []
    while len(b := p.stdout.read(n)) == n: out.append(hashlib.sha1(b[:1920 * 1080].translate(LY) + b[1920 * 1080:].translate(LC) if full else b).hexdigest())
    json.dump(out, open(c, "w")); return out
def runs_ok(seq, vals, kind, chunk):
    """Within one chunk all pictures of a run must be one picture (AV1: from the second on in a chunk's first run)."""
    bad = 0; first = {}
    for i, h in vals:
        a = i
        while a and seq[a - 1] == seq[i] and a % chunk: a -= 1
        if kind == "av1" and a % chunk == 0 and i > a: a += 1
        bad += first.setdefault(a, h) != h
    return bad
for line in open(sys.argv[1]):
    j = json.loads(line)
    if j.get("done"): continue
    f, t, r = j["file"], j["test"], j["r"]; m = json.load(open(f"{R}/files/{f.rsplit('.', 2)[0]}.json")); seq = m["seq"]; ch = m["chunk"] or len(seq)
    if "unsupported" in r or "exception" in r: print(f"{f:26s} {t:20s} {'UNSUPPORTED ' + r['unsupported'] if 'unsupported' in r else 'EXC ' + r['exception'][:200]}"); continue
    if t.startswith("wc"):
        fr = r["frames"]; exact = "n/a"
        if r["format"] in ("NV12", "I420"):
            want = ref(f, "nv12" if r["format"] == "NV12" else "yuv420p", "AppleWebKit" in j["ua"] and "Chrome" not in j["ua"]); exact = sum(a[1] != b for a, b in zip(fr, want)) + abs(len(fr) - len(want))
        ts = sum(round(a[0] * 60 / 1e6) != i for i, a in enumerate(fr)); ids = sum(a[2] != s for a, s in zip(fr, seq))
        ok = not r["err"] and len(fr) == len(seq) and not ts and not ids and exact in (0, "n/a")
        print(f"{f:26s} {t:20s} {'OK ' if ok else 'BAD'} frames {len(fr)}/{len(seq)} {r['format']} not-bit-exact {exact} wrong-pts {ts} wrong-picture {ids} run-differs {runs_ok(seq, [(i, a[1]) for i, a in enumerate(fr[:len(seq)])], m['kind'], ch) if '.rep.' in f else '-'} err {r['err']}")
    elif t == "seek":
        s = r["seeks"]; bad = [(n, c, seq[n]) for n, c, h, *_ in s if c != seq[n]]
        rd = runs_ok(seq, [(n, h) for n, c, h, *_ in s if c >= 0], m["kind"], ch) if ".rep." in f else "-"
        print(f"{f:26s} {t:20s} {'OK ' if not bad and not rd or (rd == '-' and not bad) else 'BAD'} seeks {len(s)} wrong {len(bad)} {bad[:6]} run-differs {rd} duration {r['duration']}")
    else:
        # the canvas may already show a neighbouring frame when the callback runs, so the distance from the named frame is what counts
        fr = r["frames"]; pos = {}; dist = []
        for i, x in enumerate(seq): pos.setdefault(x, []).append(i)
        for mt, c, _ in fr: dist.append(min((abs(i - round(mt * 60)) for i in pos.get(c, [])), default=9999))
        codes = [c for _, c, _ in fr]; order = all(b >= a for a, b in zip(codes, codes[1:])); hist = {d: dist.count(d) for d in sorted(set(dist))}
        ok = max(dist, default=9999) <= 1 and order and not r["err"]
        print(f"{f:26s} {t:20s} {'OK ' if ok else 'SEE'} callbacks {len(fr)} distinct pictures {len(set(codes))}/{len(set(seq))} in order {order} distance {hist} total {r.get('total')} dropped {r.get('dropped')} end {r['end']:.3f} wall {r['wall']/1000:.1f}s err {r['err']}")
