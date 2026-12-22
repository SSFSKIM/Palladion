"""On Linux: decode each file with Android's software decoders (libhevc, libgav1), HM and aomdec-free references; compare frames with ffmpeg's."""
import sys, os, subprocess, hashlib, json
C = os.environ["C7"]; FF = os.environ["FF"]; N = 1920 * 1080 * 3 // 2
def frames(path):
    out = []
    with open(path, "rb") as f:
        while len(b := f.read(N)) == N: out.append(hashlib.md5(b).hexdigest())
    return out
def sh(c):
    p = subprocess.run(c, capture_output=True, text=True); return p.returncode, (p.stdout + p.stderr)
for f in sys.argv[1:]:
    n = os.path.basename(f); hv = json.load(open(f.rsplit(".", 2)[0] + ".json"))["kind"] == "hevc"; t = f"{C}/tmp/{n}"; res = {}
    es = t + (".hevc" if hv else ".ivf"); sh([FF, "-v", "error", "-y", "-i", f, "-map", "0:v:0", "-c", "copy"] + (["-bsf:v", "hevc_mp4toannexb"] if hv else []) + [es])
    sh([FF, "-v", "error", "-y", "-i", f, "-map", "0:v:0", "-fps_mode", "passthrough", "-pix_fmt", "yuv420p", "-f", "rawvideo", t + ".ref.yuv"]); ref = frames(t + ".ref.yuv"); os.remove(t + ".ref.yuv")
    runs = {}
    if hv:
        for cores in (1, 4):
            cfg = f"{t}.{cores}.cfg"; o = f"{t}.lh{cores}.yuv"
            open(cfg, "w").write(f"--input {es}\n--save_output 1\n--num_frames -1\n--output {o}\n--chroma_format YUV_420P\n--share_display_buf 0\n--max_wd 1920\n--max_ht 1088\n--max_level 51\n--num_cores {cores}\n--loopback 0\n--display 0\n--arch X86_GENERIC\n--soc GENERIC\n")
            runs[f"libhevc-{cores}core"] = ([f"{C}/dec/bh/hevcdec", cfg], o)
        runs["HM"] = ([f"{C}/dec/TAppDecoder", "-b", es, "-o", t + ".hm.yuv", "-d", "8"], t + ".hm.yuv")
    else:
        runs["libgav1"] = ([f"{C}/dec/bg/gav1_decode", "--threads", "4", es, "-o", t + ".g.yuv"], t + ".g.yuv")
        runs["libgav1-frame-parallel"] = ([f"{C}/dec/bg/gav1_decode", "--threads", "4", "--frame_parallel", es, "-o", t + ".gf.yuv"], t + ".gf.yuv")
    for name, (cmd, o) in runs.items():
        rc, log = sh(cmd); got = frames(o) if os.path.exists(o) else []
        d = sum(a != b for a, b in zip(ref, got)) + abs(len(ref) - len(got))
        res[name] = "ok" if d == 0 and rc == 0 else f"BAD rc={rc} frames={len(got)}/{len(ref)} diff={d} {log[-300:]}"
        if name == "HM": open(f"{C}/hmlog-{n}.txt", "w").write(log)
        if os.path.exists(o): os.remove(o)
    print(n, json.dumps(res), flush=True)
