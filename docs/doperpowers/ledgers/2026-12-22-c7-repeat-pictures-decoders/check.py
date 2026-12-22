"""Decode files with several ffmpeg decoders and compare each frame's MD5 (nv12) and timestamp with the software decode;
check every repeat equals the frame it repeats. check.py LABEL=ffmpeg-input-args ... -- files"""
import sys, subprocess, json, os
FF = os.environ.get("FF", "/opt/homebrew/bin/ffmpeg")
def md5s(f, pre=(), vf="format=nv12"):
    p = subprocess.run([FF, "-v", "error", *pre, "-i", f, "-map", "0:v:0", "-fps_mode", "passthrough", "-vf", vf, "-pix_fmt", "nv12", "-f", "framemd5", "-"], capture_output=True, text=True)
    rows = [l.split(",") for l in p.stdout.splitlines() if l and l[0] != "#"]
    tb = next((l.split()[2] for l in p.stdout.splitlines() if l.startswith("#tb 0")), "0/1").split("/")
    return [r[-1].strip() for r in rows], [int(r[2]) * int(tb[0]) * 60 / max(1, int(tb[1])) for r in rows], p.stderr.strip()
if __name__ == "__main__":
    k = sys.argv.index("--"); decs = dict(a.split("=", 1) for a in sys.argv[1:k])
    for f in sys.argv[k + 1:]:
        meta = json.load(open(f.rsplit(".", 2)[0] + ".json")); seq = meta["seq"]; n = len(seq)
        ref, pts, err = md5s(f)
        res = {"sw": "frames %d/%d pts %s%s" % (len(ref), n, "ok" if pts == list(range(n)) else "BAD", " STDERR " + err[:200] if err else "")}
        if ".rep." in f:
            # inside one chunk, a repeat must equal the picture before it, except AV1's one encoded repeat after a key frame
            c = meta["chunk"] or n
            bad = sum(1 for i in range(1, n) if seq[i] == seq[i-1] and i % c and not (meta["kind"] == "av1" and i % c == 1) and ref[i] != ref[i-1])
            res["repeats_equal"] = "ok" if not bad else "BAD %d" % bad
        for name, pre in decs.items():
            got, p2, err = md5s(f, pre.split(), "hwdownload,format=nv12" if "output_format" in pre else "format=nv12")
            d = sum(a != b for a, b in zip(ref, got)) + abs(len(got) - n)
            res[name] = ("ok" if d == 0 and p2 == pts else "BAD diff=%d frames=%d pts=%s" % (d, len(got), p2 == pts)) + (" STDERR " + err[:200] if err else "")
        print(os.path.basename(f), json.dumps(res), flush=True)
