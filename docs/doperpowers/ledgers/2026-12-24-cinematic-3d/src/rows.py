"""rows.py out.jpg width clip:first:f,f,f ...: one row a clip; f counts in frames of the shot, first is the shot's frame at which the clip begins"""
import sys, subprocess, numpy as np
from PIL import Image, ImageDraw
out, w = sys.argv[1], int(sys.argv[2]); h = round(w * 9 / 16); rows = []
for a in sys.argv[3:]:
    p, o, fs = a.split(":"); at = [int(f) - int(o) for f in fs.split(",")]; sel = "+".join(f"eq(n\\,{i})" for i in at)
    r = subprocess.run(["ffmpeg", "-loglevel", "error", "-threads", "3", "-i", p, "-vf", f"select='{sel}',scale={w}:{h}:flags=area", "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True, check=True).stdout
    r = np.frombuffer(r, np.uint8).reshape(-1, h, w, 3); im = Image.new("RGB", ((w + 4) * len(at), h + 16), (20, 20, 20)); d = ImageDraw.Draw(im)
    for i, x in enumerate(r): im.paste(Image.fromarray(x), (i * (w + 4), 14)); d.text((i * (w + 4) + 2, 1), f"{p.split('/')[-1][:-4]}  {fs.split(',')[i]}", fill=(230, 230, 230))
    rows.append(im)
S = Image.new("RGB", (max(i.width for i in rows), sum(i.height for i in rows)), (20, 20, 20)); y = 0
for i in rows: S.paste(i, (0, y)); y += i.height
S.save(out, quality=86); print(out, S.size)
