"""crops.py SHEET X,Y,W,H ZOOM FRAME REF NAME...: a part of a film's frame in REF, in each NAME and (below it) what is different, eight times over. Run in ~/film-light on l40s."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image
sys.path.insert(0, "src"); import develop
sheet, box, zoom, frame, *names = sys.argv[1:]; x, y, w, h = map(int, box.split(",")); zoom = int(zoom)
def read(n):
    c = np.fromfile(f"out/one/{n}/{frame}.f32", np.float32).reshape(540, 960, 3); return (develop.enc(develop.film(c)) if "+walk" in n else c)[y:y+h, x:x+w]*255
a = read(names[0]); rows = []
for n in names[1:]: b = read(n); rows += [np.concatenate([a, b, np.clip(128+4*(b-a), 0, 255)], 1)]
Image.fromarray(np.uint8(np.clip(np.concatenate(rows, 0), 0, 255)+.5)).resize((3*w*zoom, len(rows)*h*zoom), 0).save(sheet, quality=94)
