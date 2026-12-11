#!/usr/bin/env python3
"""Objective quality of an encoded clip against its raw I420 source: VMAF (vmaf_v0.6.1 below 4K,
vmaf_4k_v0.6.1 at 4K), PSNR Y/U/V (mean of per-frame values, and the worst frame's Y), and the bitrate.
Decoded frames are converted to 8-bit yuv420p before comparison (ProRes decodes to 4:2:2/4:4:4 10-bit).
One JSON line per encoded file, on stdout.

    measure.py --ffmpeg FF --src clip.yuv --size 3840x2160 [--fps 60] [--tag k=v ...] enc1.mp4 enc2.hevc ...
"""
import argparse, json, os, subprocess, sys, tempfile


def packets_bytes(ffprobe, path):
    p = subprocess.run([ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=size",
                        "-of", "csv=p=0", path], capture_output=True, text=True, check=True)
    sizes = [int(x) for x in p.stdout.split() if x.strip().isdigit()]
    return sum(sizes), len(sizes)


def measure(a, enc):
    w, h = map(int, a.size.split("x"))
    model = "vmaf_4k_v0.6.1" if h >= 2160 else "vmaf_v0.6.1"
    with tempfile.TemporaryDirectory(prefix="encceil-q-", dir=a.tmp) as td:
        log = os.path.join(td, "vmaf.json")
        # Decode to raw first (passthrough: one output frame per coded picture), then compare two raw inputs by
        # index. Feeding the container straight into libvmaf let ffmpeg's timestamp handling pair neighbouring frames.
        dec = os.path.join(td, "dec.yuv")
        subprocess.run([a.ffmpeg, "-v", "error", "-i", enc, "-fps_mode", "passthrough", "-f", "rawvideo",
                        "-pix_fmt", "yuv420p", "-y", dec], check=True)
        lavfi = (f"[0:v][1:v]libvmaf=model=version={model}:feature=name=psnr:log_fmt=json:log_path={log}"
                 f":n_threads={a.threads}:shortest=1")
        raw = ["-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", a.size, "-r", str(a.fps)]
        subprocess.run([a.ffmpeg, "-v", "error"] + raw + ["-i", dec] + raw + ["-i", a.src, "-lavfi", lavfi,
                        "-f", "null", "-"], check=True)
        d = json.load(open(log))
    frames = d["frames"]
    n = len(frames)
    py = [f["metrics"]["psnr_y"] for f in frames]
    pu = [f["metrics"]["psnr_cb"] for f in frames]
    pv = [f["metrics"]["psnr_cr"] for f in frames]
    vm = [f["metrics"]["vmaf"] for f in frames]
    ffprobe = os.path.join(os.path.dirname(a.ffmpeg), "ffprobe")
    nbytes, npk = packets_bytes(ffprobe, enc)
    src_frames = os.path.getsize(a.src) // (w * h * 3 // 2)
    row = {"file": os.path.basename(enc), "size": a.size, "frames_compared": n, "src_frames": src_frames,
           "packets": npk, "vmaf_model": model, "vmaf_mean": round(sum(vm) / n, 3), "vmaf_min": round(min(vm), 3),
           "psnr_y": round(sum(py) / n, 3), "psnr_u": round(sum(pu) / n, 3), "psnr_v": round(sum(pv) / n, 3),
           "psnr_y_min": round(min(py), 3), "bytes": nbytes,
           "kbps_at_fps": round(nbytes * 8 / (npk / a.fps) / 1000, 1) if npk else None}
    for t in a.tag:
        k, v = t.split("=", 1)
        row[k] = v
    return row


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ffmpeg", default="ffmpeg")
    ap.add_argument("--src", required=True)
    ap.add_argument("--size", required=True)
    ap.add_argument("--fps", type=float, default=60)
    ap.add_argument("--threads", type=int, default=8)
    ap.add_argument("--tmp", default=None, help="scratch directory for the decoded clip")
    ap.add_argument("--tag", action="append", default=[])
    ap.add_argument("encoded", nargs="+")
    a = ap.parse_args()
    for e in a.encoded:
        try:
            print(json.dumps(measure(a, e)), flush=True)
        except subprocess.CalledProcessError as ex:
            print(json.dumps({"file": os.path.basename(e), "error": str(ex)}), flush=True)


if __name__ == "__main__":
    main()
