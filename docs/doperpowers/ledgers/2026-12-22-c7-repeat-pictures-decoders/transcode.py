"""A video site's transcode with ffmpeg as the stand-in: each repeat file and its control to H.264, VP9 and AV1 at 720p and 360p."""
import sys, os, subprocess, json, re
FF = os.environ["FF"]; C = os.environ["C7"]
ENC = {"h264": (["-c:v", "libx264", "-preset", "fast", "-crf", "23"], "mp4"), "vp9": (["-c:v", "libvpx-vp9", "-b:v", "0", "-crf", "33", "-deadline", "realtime", "-cpu-used", "6", "-row-mt", "1"], "webm"),
       "av1": (["-c:v", "libsvtav1", "-preset", "10", "-crf", "35", "-svtav1-params", "lp=4"], "mp4")}
def ids(f, h):
    w = h * 16 // 9; s = h / 1080; p = subprocess.Popen([FF, "-v", "error", "-i", f, "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "gray", "-f", "rawvideo", "-"], stdout=subprocess.PIPE)
    out = []; y = int(1040 * s)
    while len(b := p.stdout.read(w * h)) == w * h:
        bit = [b[y * w + int((40 + 64 * c) * s)] > 128 for c in range(14)]; out.append(sum(v << (13 - i) for i, v in enumerate(bit)) - (1 << 13))
    return out
def pts(f):
    o = subprocess.run([FF.replace("ffmpeg", "ffprobe"), "-v", "error", "-select_streams", "v", "-show_entries", "packet=pts_time", "-of", "csv=p=0", f], capture_output=True, text=True).stdout
    return sorted(round(float(x.strip(",")) * 60, 1) for x in o.split())
def aud(f):
    o = subprocess.run([FF.replace("ffmpeg", "ffprobe"), "-v", "error", "-select_streams", "a", "-show_entries", "stream=duration", "-of", "csv=p=0", f], capture_output=True, text=True).stdout
    return o.strip()
for name in sys.argv[1:]:
    seq = json.load(open(f"files/{name}.json"))["seq"]
    for c, (args, ext) in ENC.items():
        for h in (720, 360):
            r = {}; o = {}
            for v in ("rep", "ctl"):
                o[v] = f"tmp/tc-{name}-{v}-{c}-{h}.{ext}"
                p = subprocess.run([FF, "-v", "warning", "-y", "-i", f"files/{name}.{v}.mp4", "-vf", f"scale=-2:{h}", *args, *(["-c:a", "aac"] if ext == "mp4" else ["-an"]), o[v]], capture_output=True, text=True)
                err = [l for l in p.stderr.splitlines() if "Svt" not in l]
                i = ids(o[v], h); t = pts(o[v]); off = [abs(a - b) for a, b in zip(t, range(len(seq)))]
                r[v] = dict(rc=p.returncode, frames=len(i), wrong=sum(a != b for a, b in zip(i, seq)) + abs(len(i) - len(seq)), ptsmax=max(off, default=-1), audio=aud(o[v]), kb=os.path.getsize(o[v]) // 1024, err=err[:2])
            q = subprocess.run([FF, "-v", "info", "-i", o["rep"], "-i", o["ctl"], "-lavfi", "[0:v][1:v]psnr", "-f", "null", "-"], capture_output=True, text=True).stderr
            m = re.search(r"PSNR y:(\S+).*?min:(\S+)", q)
            ok = all(r[v]["rc"] == 0 and r[v]["wrong"] == 0 and r[v]["ptsmax"] < 0.1 and r[v]["frames"] == len(seq) for v in r)
            print("OK " if ok else "SEE", name, c, h, "psnr rep~ctl y %s min %s" % (m[1], m[2]) if m else "psnr ?", json.dumps(r) if not ok else {v: (r[v]["frames"], r[v]["kb"], r[v]["audio"]) for v in r}, flush=True)
            for v in o.values(): os.remove(v)
