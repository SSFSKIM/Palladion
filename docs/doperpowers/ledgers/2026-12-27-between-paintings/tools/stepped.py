"""As the film has it: each painting until the next. out/<shot>_asis"""
from shots import *
import shutil
for shot in SHOTS:
    k, end = keys(shot); os.makedirs(f"{ROOT}/out/{shot}_asis", exist_ok=True)
    for f, t in enumerate(np.arange(0, end, 1 / 60)):
        n = [n for s, n in k if s <= t + 1e-6][-1]; p = f"{ROOT}/out/{shot}_asis/{f:04d}.png"
        if not os.path.exists(p): os.link(f"{ROOT}/comp/{n}.png", p)
