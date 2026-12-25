# show.sh ALIAS OUT FRAME W H [@X,Y,w,h[,times]] NAME...: those pictures of one frame (or a crop, enlarged) in a row, fetched, with their difference to ref (or AGAINST) eight times as large below
h=$1; shift; REACH=1 . "$(dirname "$0")/away.sh"; reached $h true || exit
ssh $h "cd film-light && AGAINST=$AGAINST ~/.local/bin/uv run -q --with numpy --with pillow python - $*" > ~/.local/share/palladion-film-light/show.png <<'PY'
import os, sys, io
import numpy as np
from PIL import Image
o, f, w, h, *names = sys.argv[1:]; w, h = int(w), int(h)
X, Y, cw, ch, k = 0, 0, w, h, 1
if names[0][0] == "@": v = [int(x) for x in names.pop(0)[1:].split(",")]; X, Y, cw, ch, k = (v+[1])[:5]
read = lambda n: np.clip(np.fromfile(f"out/{o}/{n}/{f}.f32", np.float32).reshape(h, w, 3), 0, 1)[Y:Y+ch, X:X+cw].repeat(k, 0).repeat(k, 1)
ref = read(os.environ.get("AGAINST") or "ref"); pics = [read(n) for n in names]
top = np.concatenate(pics+[ref], 1); low = np.concatenate([np.clip(.5+8*(p-ref), 0, 1) for p in pics]+[ref*0], 1)
b = io.BytesIO(); Image.fromarray((np.concatenate([top, low], 0)*255+.5).astype(np.uint8)).save(b, "PNG"); sys.stdout.buffer.write(b.getvalue())
PY
