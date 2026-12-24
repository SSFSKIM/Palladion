"""tiles.py FRAME WIDTH HEIGHT: the tiles that need both views, from the engine's painted kinds, as pld-rays' TILES."""
import sys, numpy as np
from look import kinds, ROOT
f, w, h = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]); k = kinds(f, w, h)[8::16, 8::16]
if h % 16 > 8 or h % 16 == 0: pass
y, x = np.nonzero(k == 2); (x | y << 16).astype(np.uint32).tofile(f'{ROOT}/out/{f}.{w}.tiles'); print(f, w, len(x), 'tiles of', k.size)
