"""look.py OUT FRAME WxH [@X,Y,W,H[,TIMES]] NAME...: those pictures of a frame (or a part of it, enlarged) in a row, as PNG on standard output; below, for all but the first, eight times the difference to the first."""
import io, sys
import numpy as np
from PIL import Image
o, f, size, *names = sys.argv[1:]; w, h = map(int, size.split("x")); X, Y, cw, ch, k = 0, 0, w, h, 1
if names[0][0] == "@": v = [int(x) for x in names.pop(0)[1:].split(",")]; X, Y, cw, ch, k = (v+[1])[:5]
read = lambda n: np.clip(np.fromfile(f"{o}/{n}/{f}.f32", np.float32).reshape(h, w, 3), 0, 1)[Y:Y+ch, X:X+cw].repeat(k, 0).repeat(k, 1)
p = [read(n) for n in names]; rows = [np.concatenate(p, 1)]
if len(p) > 1: rows.append(np.concatenate([p[0]*0]+[np.clip(.5+8*(q-p[0]), 0, 1) for q in p[1:]], 1))
b = io.BytesIO(); Image.fromarray((np.concatenate(rows, 0)*255+.5).astype(np.uint8)).save(b, "PNG"); sys.stdout.buffer.write(b.getvalue())
