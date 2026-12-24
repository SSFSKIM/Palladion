"""Enlarged crops side by side: strip.py OUT.png PREFIX FRAME W H form,form,... x,y,w,h[;x,y,w,h...] [SCALE] [diff]

CROPS may be `auto`: the two windows of 64 x 36 pixels where the second form is furthest from the first, and the one where the last is.

A column a form, a row a crop, from the .rgb files that pld-edges wrote with --raw. With `diff` every form but the first is
followed by eight times its distance from the first."""
import sys
import numpy as np
from PIL import Image, ImageDraw
out, prefix, frame, W, H, forms, crops = sys.argv[1:8]
W, H, k = int(W), int(H), int(sys.argv[8]) if len(sys.argv) > 8 else 8
diff = "diff" in sys.argv
forms = forms.split(",")
pic = {f: np.fromfile(f"{prefix}.{f}.{frame}.rgb", np.uint8).reshape(H, W, 3) for f in forms}
if crops == "auto":
    def worst(f, n, taken):
        d = ((pic[f].astype(int) - pic[forms[0]]) ** 2).sum(-1)
        s = np.pad(d.cumsum(0).cumsum(1), ((1, 0), (1, 0)))
        s = (s[36:, 64:] - s[:-36, 64:] - s[36:, :-64] + s[:-36, :-64]).astype(float)
        for _ in range(n):
            for x, y in taken: s[max(y - 36, 0):y + 36, max(x - 64, 0):x + 64] = -1
            y, x = np.unravel_index(s.argmax(), s.shape)
            taken.append((int(x), int(y)))
        return taken
    crops = ";".join(f"{x},{y},64,36" for x, y in worst(forms[-1], 1, worst(forms[1], 2, [])))
    print(prefix, crops)
rows = []
for c in crops.split(";"):
    x, y, w, h = map(int, c.split(","))
    row = []
    for f in forms:
        a = pic[f][y:y+h, x:x+w]
        for t, b in ((f, a),) + (((f + " x8 off", np.clip(128 + 8 * (a.astype(int) - pic[forms[0]][y:y+h, x:x+w]), 0, 255).astype(np.uint8)),) if diff and f != forms[0] else ()):
            im = Image.fromarray(np.kron(b, np.ones((k, k, 1), np.uint8)))
            ImageDraw.Draw(im).text((4, 4), t, fill=(255, 0, 255))
            row.append(np.pad(np.asarray(im), ((0, 6), (0, 6), (0, 0)), constant_values=255))
    rows.append(np.concatenate(row, 1))
n = max(r.shape[1] for r in rows)
Image.fromarray(np.concatenate([np.pad(r, ((0, 0), (0, n - r.shape[1]), (0, 0)), constant_values=255) for r in rows])).save(out)
