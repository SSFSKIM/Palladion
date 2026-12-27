"""Pictures side by side: sheet.py out.jpg x0,y0,x1,y1 cols width file..."""
import sys
from PIL import Image
out, box, cols, w, *fs = sys.argv[1:]; box, cols, w = tuple(map(int, box.split(","))), int(cols), int(w); h = round(w * (box[3] - box[1]) / (box[2] - box[0])); W = Image.new("RGB", (w * cols, h * -(-len(fs) // cols)))
for i, f in enumerate(fs): W.paste(Image.open(f).convert("RGB").crop(box).resize((w, h), Image.LANCZOS), (i % cols * w, i // cols * h))
W.save(out, quality=88)
