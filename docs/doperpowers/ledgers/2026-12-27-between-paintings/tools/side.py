"""Films side by side at 60 a second: side.py out.mp4 x0,y0,x1,y1 cols width loops "title=dir" ... ; a shot shorter than the others stands at its end."""
import sys, os, subprocess, numpy as np
from PIL import Image, ImageDraw, ImageFont
import imageio_ffmpeg
out, box, cols, w, loops, *items = sys.argv[1:]; box = tuple(map(int, box.split(","))); cols, w, loops = int(cols), int(w), int(loops); h = round(w * (box[3] - box[1]) / (box[2] - box[0])) // 2 * 2; bar = 34
items = [i.split("=", 1) for i in items]; n = max(len([f for f in os.listdir(d) if f[:4].isdigit()]) for _, d in items); rows = -(-len(items) // cols); W, H = cols * w, rows * (h + bar)
try: font = ImageFont.load_default(20)
except TypeError: font = ImageFont.load_default()
p = subprocess.Popen([imageio_ffmpeg.get_ffmpeg_exe(), "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", "60", "-i", "-", "-c:v", "libx264", "-crf", "15", "-preset", "medium", "-threads", "4", "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], stdin=subprocess.PIPE)
frames = []
for f in range(n):
    V = Image.new("RGB", (W, H), (14, 14, 16)); d = ImageDraw.Draw(V)
    for i, (t, q) in enumerate(items):
        k = f
        while k > 0 and not os.path.exists(f"{q}/{k:04d}.png"): k -= 1
        V.paste(Image.open(f"{q}/{k:04d}.png").convert("RGB").crop(box).resize((w, h), Image.LANCZOS), (i % cols * w, i // cols * (h + bar) + bar)); d.text((i % cols * w + 10, i // cols * (h + bar) + 5), t, fill=(235, 230, 220), font=font)
    frames.append(np.asarray(V).tobytes())
rest = [frames[-1]] * 24
for _ in range(loops):
    for b in frames + rest: p.stdin.write(b)
p.stdin.close(); print(out, p.wait(), n)
