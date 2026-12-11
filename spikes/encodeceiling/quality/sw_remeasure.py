#!/usr/bin/env python3
"""Re-measure the software sweep's files (sw/<clip>.<encoder>.q<Q>.mp4) with measure.py, appending to OUT."""
import os, re, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
base = os.path.expanduser("~/.local/share/palladion-encodeceiling")
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(base, "results/sw-quality.jsonl")
for f in sorted(os.listdir(os.path.join(base, "sw"))):
    m = re.match(r"(.+-(1080p|2160p))\.(.+)\.q(\d+)\.mp4$", f)
    if not m:
        continue
    clip, res, enc, q = m.group(1), m.group(2), m.group(3), m.group(4)
    size = "1920x1080" if res == "1080p" else "3840x2160"
    p = subprocess.run([sys.executable, os.path.join(here, "measure.py"), "--ffmpeg",
                        os.path.join(base, "linux-tools/bin/ffmpeg"), "--src", os.path.join(base, "src/raw", clip + ".yuv"),
                        "--size", size, "--threads", "24", "--tmp", os.path.join(base, "tmpq"), "--tag", f"encoder={enc}",
                        "--tag", f"q={q}", "--tag", f"clip={clip}", os.path.join(base, "sw", f)], capture_output=True, text=True)
    open(out, "a").write(p.stdout)
