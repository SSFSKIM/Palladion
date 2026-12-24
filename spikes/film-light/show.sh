# show.sh ALIAS OUT FRAME W H NAME...: those pictures of one frame in a row, fetched, with their difference to ref eight times as large below
h=$1 o=$2 f=$3 w=$4 t=$5; shift 5
ssh $h "cd film-light && ~/.local/bin/uv run -q --with numpy --with pillow python - $o $f $w $t $*" > ~/.local/share/palladion-film-light/show.png <<'PY'
import sys, io
import numpy as np
from PIL import Image
o, f, w, h, *names = sys.argv[1:]; w, h = int(w), int(h)
read = lambda n: np.clip(np.fromfile(f"out/{o}/{n}/{f}.f32", np.float32).reshape(h, w, 3), 0, 1)
ref = read("ref"); pics = [read(n) for n in names]
top = np.concatenate(pics+[ref], 1); low = np.concatenate([np.clip(.5+8*(p-ref), 0, 1) for p in pics]+[ref*0], 1)
b = io.BytesIO(); Image.fromarray((np.concatenate([top, low], 0)*255+.5).astype(np.uint8)).save(b, "PNG"); sys.stdout.buffer.write(b.getvalue())
PY
