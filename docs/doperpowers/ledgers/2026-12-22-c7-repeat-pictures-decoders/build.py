"""Build the test set: for each encoder, a repeat-picture file ('rep') and a control ('ctl', every frame encoded)."""
import sys, os, subprocess, json, hashlib
import mmap, glob, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hevc, av1, seqs
FF = os.environ.get("FF", "/opt/homebrew/bin/ffmpeg")
R = os.environ.get("C7", os.path.expanduser("~/.local/share/c7-repeats")); T = R + "/tmp"; F = R + "/files"
VUI = "hevc_metadata=colour_primaries=1:transfer_characteristics=13:matrix_coefficients=1:video_full_range_flag=0"
ENC = {
 "vt":  ("hevc", ["-c:v", "hevc_videotoolbox", "-q:v", "65", "-bf", "0", "-g", "100000", "-profile:v", "main"]),
 "x265":("hevc", ["-c:v", "libx265", "-preset", "medium", "-crf", "20", "-x265-params", "bframes=0:keyint=100000:ref=1:no-open-gop=1:pools=4:log-level=error"]),
 "nvhevc": ("hevc", "nvceil"), "nvav1": ("av1", "nvceil"),
 "svt": ("av1",  ["-c:v", "libsvtav1", "-preset", "8", "-crf", "24", "-g", "100000", "-svtav1-params", "pred-struct=1:lp=4"]),
}
def run(c, **k):
    p = subprocess.run(c, capture_output=True, **k)
    if p.returncode: raise RuntimeError(" ".join(map(str, c)) + "\n" + p.stderr.decode()[-1500:])
    return p.stdout
_U = None
def unique(i):
    """I420 of frame i, from the lossless file of all unique frames (ids 0-192, 500-560)."""
    global _U
    if _U is None:
        raw = R + "/src/unique.yuv"
        if not os.path.exists(raw): run([FF, "-v", "error", "-i", R + "/src/unique.mkv", "-f", "rawvideo", "-pix_fmt", "yuv420p", raw])
        _U = mmap.mmap(os.open(raw, os.O_RDONLY), 0, prot=mmap.PROT_READ)
    n = 1920 * 1080 * 3 // 2; k = i if i < 193 else i - 307
    return _U[k * n:(k + 1) * n]
def encode(enc, ids, out):
    kind, args = ENC[enc]
    if args == "nvceil":  # the spike's NVENC harness: P1, constant QP, no B-frames, one reference
        y, d = out + ".yuv", out + ".d"
        with open(y, "wb") as f:
            for i in ids: f.write(unique(i))
        os.makedirs(d, exist_ok=True)
        run([os.environ["NVCEIL"], "--codec", kind, "--input", y, "--size", "1920x1080", "--chunk", str(len(ids)), "--refs", "1" if kind == "hevc" else "preset", "--warmup", "0", "--out", d] + (["--input-ring", "16"] if len(ids) > 300 else []))
        data = open(glob.glob(d + "/chunk_0000.*")[0], "rb").read()
        if kind == "av1":  # as IVF, so that both AV1 routes share the rest of the path
            import struct
            tus = av1.read_obu_stream(data)
            data = av1.write_ivf(b"DKIF" + struct.pack("<HH4sHHIIII", 0, 32, b"AV01", 1920, 1080, 60, 1, len(tus), 0), [(n, t) for n, (_, t) in enumerate(tus)])
        open(out, "wb").write(data); os.remove(y); shutil.rmtree(d); return
    p = subprocess.Popen([FF, "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "1920x1080", "-r", "60", "-i", "-",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-color_range", "tv"]
        + args + ["-f", "hevc" if kind == "hevc" else "ivf", out], stdin=subprocess.PIPE)
    last = None
    for i in ids:
        if last is None or last[0] != i: last = (i, unique(i))
        p.stdin.write(last[1])
    p.stdin.close()
    if p.wait(): raise RuntimeError("encode failed " + out)
def chunks(seq, size):
    """Cut a (id, copies) sequence into chunks of `size` output frames; None = one chunk."""
    if not size: return [seq]
    out, cur, n = [], [], 0
    for i, c in seq:
        while c:
            k = min(c, size - n); cur.append((i, k)); c -= k; n += k
            if n == size: out.append(cur); cur, n = [], 0
    if cur: out.append(cur)
    return out
def feed(chunk, kind):
    """What the encoder is fed and the repeats per coded frame. AV1: a key frame's first repeat is encoded."""
    ids, reps = [], []
    for j, (i, c) in enumerate(chunk):
        if kind == "av1" and j == 0 and c > 1: ids += [i, i]; reps += [0, c - 2]
        else: ids.append(i); reps.append(c - 1)
    return ids, reps
def mux(kind, src, out, audio=None):
    if kind == "hevc":
        a = ["-f", "hevc", "-r", "60", "-i", src]; b = ["-bsf:v", "setts=pts=DTS," + VUI, "-tag:v", "hvc1"]
    else:
        a = ["-r", "60", "-i", src]; b = []
    aud = ["-f", "lavfi", "-t", str(audio), "-i", "sine=440:sample_rate=48000"] if audio else []
    run([FF, "-v", "error", "-y"] + a + aud + ["-c:v", "copy"] + b + (["-c:a", "aac", "-b:a", "128k"] if audio else []) +
        ["-video_track_timescale", "60", "-movflags", "+faststart", out])
def build(name, enc, seq, size, audio=False):
    kind = ENC[enc][0]; ext = "hevc" if kind == "hevc" else "ivf"
    parts = {"rep": [], "ctl": []}; info = []
    for n, ch in enumerate(chunks(seq, size)):
        ids, reps = feed(ch, kind); full = [i for i, c in ch for _ in range(c)]
        u, o, c = (f"{T}/{name}-{n}.{x}.{ext}" for x in ("u", "rep", "ctl"))
        encode(enc, ids, u); encode(enc, full, c)
        data = open(u, "rb").read(); inf = {}
        if kind == "hevc": st = hevc.Stats(); res = hevc.insert_repeats(data, reps, st, info=inf)
        else: st = av1.Stats(); res = av1.insert_repeats(data, reps, st)
        open(o, "wb").write(res); info.append(dict(coded=len(ids), inserted=st.inserted, **inf))
        parts["rep"].append(o); parts["ctl"].append(c)
    for v, ps in parts.items():
        out = f"{F}/{name}.{v}.mp4"; total = sum(c for _, c in seq)
        if len(ps) == 1: mux(kind, ps[0], out, total / 60 if audio else None)
        else:  # each chunk becomes its own MP4; the join is a stream copy through the concat demuxer
            ms = []
            for p in ps: mux(kind, p, p + ".mp4"); ms.append(p + ".mp4")
            open(f"{T}/list.txt", "w").write("".join(f"file '{m}'\n" for m in ms))
            aud = ["-f", "lavfi", "-t", str(total / 60), "-i", "sine=440:sample_rate=48000"] if audio else []
            run([FF, "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", f"{T}/list.txt"] + aud + ["-c:v", "copy"] + (["-c:a", "aac"] if audio else []) +
                (["-tag:v", "hvc1"] if kind == "hevc" else []) + ["-video_track_timescale", "60", "-movflags", "+faststart", out])
    json.dump({"kind": kind, "seq": [i for i, c in seq for _ in range(c)], "chunk": size, "info": info}, open(f"{F}/{name}.json", "w"))
    print(name, info[:2], {v: os.path.getsize(f"{F}/{name}.{v}.mp4") for v in parts}, flush=True)
if __name__ == "__main__":
    for enc in sys.argv[1:]:
        if os.path.exists(f"{F}/{enc}-longkey.rep.mp4"): continue
        build(f"{enc}-mixed", enc, seqs.mixed(), 120, audio=True)
        build(f"{enc}-long1gop", enc, seqs.long(), None)
        build(f"{enc}-longkey", enc, seqs.long(), 120)
