"""beside.py out.mp4 "label=clip" "label=clip" ...: clips side by side with a small label each"""
import sys, subprocess, tempfile, os
from PIL import Image, ImageDraw, ImageFont
out, items = sys.argv[1], [a.split("=", 1) for a in sys.argv[2:]]; d = tempfile.mkdtemp(); n = len(items); W, H = 1920, 1080
im = Image.new("RGBA", (W * n, H), (0, 0, 0, 0)); dr = ImageDraw.Draw(im); f = ImageFont.truetype("/System/Library/Fonts/HelveticaNeue.ttc", 40)
for i, (l, _) in enumerate(items): dr.text((W * i + 43, H - 77), l, font=f, fill=(0, 0, 0, 160)); dr.text((W * i + 40, H - 80), l, font=f, fill=(255, 255, 255, 230))
im.save(d + "/l.png"); a = []
for _, c in items: a += ["-i", c]
subprocess.run(["ffmpeg", "-y", "-loglevel", "error", *a, "-i", d + "/l.png", "-filter_complex", "".join(f"[{i}:v]" for i in range(n)) + f"hstack=inputs={n}:shortest=1[a];[a][{n}:v]overlay=0:0", "-c:v", "libx264", "-crf", "16", "-preset", "veryfast", "-threads", "6", "-pix_fmt", "yuv420p", "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-movflags", "+faststart", out], check=True)
