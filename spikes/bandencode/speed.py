"""How many strips a second can NVENC encode, and what does a strip cost beyond its area?

Frames are on the GPU before the clock starts (nvceil, the encoder benchmark of 2026-12-10), so this is the encoder's
ceiling and leaves the renderer out. Strips are constrained as splice.py needs them; whole plain pictures are the
control, and should repeat that ledger's rates (1,004 and 1,965 frames a second at 1080p with one and two sessions).

    spikes/encodeceiling/nvenc/build.sh
    tools/measure --quiet-gpu python3 -u spikes/bandencode/speed.py OUT     # L4 only, timed
"""
import argparse
import json
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import time

import numpy as np

import size
import splice

ROOT = Path(__file__).resolve().parents[2]
NVCEIL = ROOT / "spikes/encodeceiling/nvenc/build/nvceil"
FRAMES, CHUNK = 120, 300
CLOCKS = ("clocks.sm", "clocks.mem", "clocks.video")
# (width, whole height): strips of a half, a quarter, an eighth and less, in whole block rows.
SIZES = {(1920, 1080): (1080, 544, 288, 128, 64), (3840, 2160): (2160, 1088, 544, 288, 128, 64)}


def arms():
    result = []
    for (width, whole), heights in SIZES.items():
        result += [dict(width=width, height=whole, sessions=n, constrained=False) for n in (1, 2)]
        for height in heights:
            result += [dict(width=width, height=height, sessions=n, constrained=True) for n in ((1, 2) if height == whole else (1, 2, 4, 8))]
    return result


def name(arm):
    return f"{arm['width']}x{arm['height']}-{'strips' if arm['constrained'] else 'plain'}-s{arm['sessions']}"


def pictures(arm, seconds):
    """About `seconds` of work by a rough guess of the rate, in equal shares for the sessions."""
    guess = min(arm["sessions"], 2) / (0.0001 + arm["width"] * arm["height"] / 2.3e9)
    share = arm["sessions"] * CHUNK
    return share * max(1, round(guess * seconds / share))


def fit(rows):
    """Seconds of one engine per picture = fixed + per pixel, from each height's best rate on two engines."""
    best = {}
    for r in rows:
        if r["constrained"] and "fps" in r:
            pixels = r["width"] * -(-r["height"] // 32) * 32
            best[pixels] = max(best.get(pixels, 0), r["fps"]["median"])
    if len(best) < 3:
        return None
    x, y = np.array(list(best)), 2 / np.array(list(best.values()))
    # Relative errors count alike, so the smallest strips weigh as much as the whole picture.
    a = np.stack([np.ones(len(x)), x], axis=1) / y[:, None]
    fixed, each = np.linalg.lstsq(a, np.ones(len(x)), rcond=None)[0]
    return dict(fixed_us=float(fixed * 1e6), whole_picture_us=float(y[np.argmax(x)] * 1e6), pixels_per_us=float(1e-6 / each),
                worst_error=float(np.max(np.abs(a @ [fixed, each] - 1))))


def clocks(proc, period=0.1):
    """The lowest of each clock while `proc` runs, and the states seen."""
    seen = []
    while proc.poll() is None:
        got = subprocess.run(["nvidia-smi", "--query-gpu=pstate," + ",".join(CLOCKS), "--format=csv,noheader,nounits"],
                             capture_output=True, text=True)
        if got.returncode == 0:
            seen.append([x.strip() for x in got.stdout.strip().split(",")])
        time.sleep(period)
    return seen


def run(arm, clip, seconds, folder, tool):
    n = pictures(arm, seconds)
    env = dict(os.environ)
    if arm["constrained"]:
        env.update(BAND_REAL_NVENC=splice.driver_library(), LD_LIBRARY_PATH=os.pathsep.join(
            filter(None, [str(splice.wrapper(folder)), env.get("LD_LIBRARY_PATH")])))
    cmd = [tool, "--input", clip, "--size", f"{arm['width']}x{arm['height']}", "--sessions", arm["sessions"], "--chunk", CHUNK,
           "--gop", 60, "--qp", 20, "--clip", n, "--loops", 1, "--warmup", 1, "--fps", 30, "--label", name(arm)]
    with (folder / "log.txt").open("a") as log:
        proc = subprocess.Popen([str(c) for c in cmd], env=env, stdout=subprocess.PIPE, stderr=log, text=True)
        seen = clocks(proc)
        got = json.loads(proc.stdout.read() or "{}")
    if proc.returncode or not got.get("ok", True) or "result" not in got:
        return dict(error=str(got.get("error", f"exit {proc.returncode}"))[:300])
    # The clocks are low while nvceil loads its frames. Its own sampler covers only the timed pass.
    busy = [s for s in seen if s[0] == "P0"] or seen
    return dict(fps=got["result"]["fps"], cpu_ms=got["result"]["cpu_ms_per_frame"], bytes=got["result"]["bytes"], pictures=n, nvml=got.get("nvml"),
                states=sorted({s[0] for s in seen}), lowest_clocks={k: min(int(s[i + 1]) for s in busy) for i, k in enumerate(CLOCKS)} if busy else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--seconds", type=float, default=1.5)
    parser.add_argument("--clip", type=Path, help="a lossless 4K video to cut the frames from, instead of rendering them")
    parser.add_argument("--nvceil", default=NVCEIL)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir()
    source = args.clip
    if not source:
        sys.path.insert(0, str(ROOT / "cpp/render/source/tests"))
        import video
        shot, source = video.build_packages(["illustration"], out)["illustration"], out / "source.mkv"
        size.keep(size.rendered(shot, FRAMES, 3840, 2160, out, 100), 3840, 2160, 60, source, args.ffmpeg)
    clips = {}
    for arm in arms():
        w, h = arm["width"], arm["height"]
        if (w, h) not in clips:
            clips[w, h] = out / f"{w}x{h}.yuv"
            top = (2160 - h) // 2 // 32 * 32
            subprocess.run([args.ffmpeg, "-v", "error", "-y", "-i", str(source), "-vf", f"crop={w}:{h}:{(3840 - w) // 2}:{top}", "-frames:v", str(FRAMES),
                            "-f", "rawvideo", "-pix_fmt", "yuv420p", str(clips[w, h])], check=True)
    rows = [dict(arm, runs=[]) for arm in arms()]
    for i in range(args.rounds):
        for row in rows if i % 2 == 0 else rows[::-1]:
            row["runs"].append(run(row, clips[row["width"], row["height"]], args.seconds, out, args.nvceil))
        print(f"round {i} done", flush=True)
        (out / "speed.json").write_text(json.dumps(rows, indent=2) + "\n")
    print(f"{'arm':26} {'pictures/s':>10} {'range':>13} {'whole/s':>8} {'CPU ms':>7}  lowest clocks (core, memory, video)")
    for row in rows:
        good = [r for r in row["runs"] if "error" not in r]
        if len(good) < len(row["runs"]):
            print(f"{name(row):26} FAILED {next(r['error'] for r in row['runs'] if 'error' in r)}")
        if not good:
            continue
        fps = [r["fps"] for r in good]
        row["fps"] = dict(median=median(fps), low=min(fps), high=max(fps))
        whole = next(h for (w, h) in SIZES if w == row["width"])
        # Whole pictures a second if every strip of each were encoded.
        row["whole_per_second"] = row["fps"]["median"] * row["height"] / whole
        low = [min(r["lowest_clocks"][k] for r in good if r["lowest_clocks"]) for k in CLOCKS] if any(r["lowest_clocks"] for r in good) else None
        print(f"{name(row):26} {row['fps']['median']:10.0f} {min(fps):6.0f}-{max(fps):<6.0f} {row['whole_per_second']:8.0f} "
              f"{median(r['cpu_ms'] for r in good):7.3f}  {low}")
    report = dict(rows=rows, fit={f"{w}x{h}": fit([r for r in rows if r["width"] == w]) for w, h in SIZES}, frames=FRAMES, chunk=CHUNK)
    (out / "speed.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report["fit"]))
    for path in [*clips.values(), out / "source.mkv"]:
        path.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
