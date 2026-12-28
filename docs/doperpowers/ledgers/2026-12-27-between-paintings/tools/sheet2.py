"""sheet2.py out.jpg size step,step,... "title=dir" ...: close-ups under one another."""
import sys, os
from PIL import Image, ImageDraw
out, size, steps, *rows = sys.argv[1:]; size = int(size); steps = steps.split(","); o = Image.new("RGB", (len(steps) * (size + 4), len(rows) * (size + 4))); q = ImageDraw.Draw(o)
for r, l in enumerate(rows):
    t, d = l.split("=", 1)
    for c, k in enumerate(steps):
        p = f"{d}/{float(k):05.2f}.png"
        if os.path.exists(p): o.paste(Image.open(p).resize((size, size)), (c * (size + 4), r * (size + 4)))
    q.text((6, r * (size + 4) + 4), t, fill=(255, 255, 0))
o.save(out, quality=88)
