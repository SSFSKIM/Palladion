"""An editor's operations with ffmpeg on each repeat file and its control: picture ids, timestamps and decoder messages must match."""
import sys, os, subprocess, json
FF = os.environ["FF"]; FP = FF.replace("ffmpeg", "ffprobe")
W, H = 1920, 1080
X = ["-c:v", "libx264", "-preset", "ultrafast", "-crf", "18", "-an"]
def decode(f):
    p = subprocess.Popen([FF, "-v", "warning", "-i", f, "-map", "0:v:0", "-fps_mode", "passthrough", "-vf", "crop=1920:4:0:1038", "-pix_fmt", "gray", "-f", "rawvideo", "-"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    o, e = p.communicate(); n = W * 4; ids = []
    for k in range(len(o) // n):
        b = o[k * n + W: k * n + 2 * W]; v = 0
        for c in range(2, 14): v = v * 2 + (b[40 + 64 * c] > 128)
        ids.append(v if b[40] > 128 and b[104] < 128 else -1)
    return ids, [l for l in e.decode().strip().splitlines() if "stream metadata" not in l]
def pts(f):
    o = subprocess.run([FP, "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time", "-of", "csv=p=0", f], capture_output=True, text=True).stdout
    return [round(float(x.strip(",")) * 60, 2) for x in o.split() if x.strip(",") not in ("", "N/A")]
def ops(name, seq):
    # the longest run, and a time inside it / its ends; mid-frame times so that rounding cannot matter
    runs, i = [], 0
    while i < len(seq):
        j = i
        while j + 1 < len(seq) and seq[j + 1] == seq[i]: j += 1
        runs.append((i, j)); i = j + 1
    a, b = max((r for r in runs if r[0] > 0), key=lambda r: r[1] - r[0]); m = (a + b) // 2; t = lambda n: "%.6f" % ((n - 0.5) / 60)
    hv = "av1" not in name and "svt" not in name; f = "{f}"
    return {
        "copy: start inside the run": (["-ss", t(m), "-i", f, "-c", "copy"], "mp4"),
        "copy: end inside the run": (["-i", f, "-t", t(m), "-c", "copy"], "mp4"),
        "copy: both ends inside the run": (["-ss", t(a + 5), "-i", f, "-t", t(b - a - 9), "-c", "copy"], "mp4"),
        "copy: start on the run's first frame": (["-ss", t(a), "-i", f, "-c", "copy"], "mp4"),
        "copy: start on the run's last frame": (["-ss", t(b), "-i", f, "-c", "copy"], "mp4"),
        "copy to MOV": (["-i", f, "-c", "copy"], "mov"),
        "copy to Matroska": (["-i", f, "-c", "copy"], "mkv"),
        **({"copy to MPEG-TS": (["-i", f, "-c", "copy"], "ts")} if hv else {}),
        "segments of 1 s, copied and rejoined": None,
        "re-encode: cut inside the run": (["-ss", t(m), "-i", f, "-t", "1.5", *X], "mp4"),
        "re-encode: cut out of the run backwards": (["-ss", t(a - 10), "-i", f, "-t", "1", *X], "mp4"),
        "re-encode: trim filter": (["-i", f, "-vf", f"trim=start_frame={a + 3}:end_frame={b + 20},setpts=PTS-STARTPTS", *X], "mp4"),
        "speed x2 (60 fps)": (["-i", f, "-vf", "setpts=PTS/2,fps=60", *X], "mp4"),
        "speed x0.5 (60 fps)": (["-i", f, "-vf", "setpts=PTS*2,fps=60", *X], "mp4"),
        "speed x0.5 by stream copy": (["-itsscale", "2", "-i", f, "-c", "copy", "-an"], "mp4"),
        "convert to 30 fps": (["-i", f, "-r", "30", *X], "mp4"),
        "convert to 24 fps": (["-i", f, "-r", "24", *X], "mp4"),
        "reverse": (["-i", f, "-t", "4", "-vf", "scale=1920:1080,reverse", *X], "mp4"),
    }
for name in sys.argv[1:]:
    seq = json.load(open(f"files/{name}.json"))["seq"]
    for op, spec in ops(name, seq).items():
        r = {}
        for v in ("rep", "ctl"):
            src = f"files/{name}.{v}.mp4"; o = f"tmp/ed-{name}-{v}"
            if spec is None:
                for x in os.listdir("tmp"):
                    if x.startswith("seg-"): os.remove("tmp/" + x)
                subprocess.run([FF, "-v", "error", "-y", "-i", src, "-map", "0:v:0", "-c", "copy", "-f", "segment", "-segment_time", "1", "-segment_list", "tmp/seg-l.csv", "-segment_list_type", "ffconcat", "tmp/seg-%03d.mp4"], capture_output=True)
                o += ".mp4"; p = subprocess.run([FF, "-v", "warning", "-y", "-f", "concat", "-safe", "0", "-i", "tmp/seg-l.csv", "-c", "copy", o], capture_output=True, text=True)
            else:
                a, ext = spec; o += "." + ext
                p = subprocess.run([FF, "-v", "warning", "-y", *[x.replace("{f}", src) for x in a], o], capture_output=True, text=True)
            ids, err = decode(o); r[v] = (ids, pts(o), [l for l in p.stderr.splitlines() + err if l][:2], p.returncode); os.remove(o)
        a, b = r["rep"], r["ctl"]; same = a[0] == b[0] and a[1] == b[1] and a[3] == b[3] == 0
        d = f"frames {len(a[0])}/{len(b[0])} ids differ {sum(x != y for x, y in zip(a[0], b[0]))} pts differ {sum(x != y for x, y in zip(a[1], b[1]))}"
        print("OK " if same and not a[2] and -1 not in a[0] else "SEE", name, "|", op, "|", d, "" if a[2] == b[2] == [] else f"rep says {a[2]} ctl says {b[2]}", flush=True)
