"""Compare two raw RGBA runs, with tile swings measured on the same window as study 16."""
from pathlib import Path
import sys

import numpy as np


def prove(ref, result, start, frames, w=1920, h=1080):
    side = h // 45  # at 60 fps a window of 24 frames is .4 seconds
    assert w % side == h % side == 0 and frames >= 24
    err = np.zeros((frames, h // side, w // side), np.float64)
    worst = changed = 0
    total = border = inside = 0.
    yy, xx = np.ogrid[:h, :w]
    seam = (yy % 8 == 0) | (yy % 8 == 7) | (xx % 8 == 0) | (xx % 8 == 7)
    for i in range(frames):
        pair = [(d / f"{start+i}.rgba").read_bytes() for d in (ref, result)]
        assert all(len(x) == 4*w*h for x in pair)
        if pair[0] == pair[1]:
            continue
        a, b = (np.frombuffer(x, np.uint8).reshape(h, w, 4) for x in pair)
        assert np.array_equal(a[..., 3], b[..., 3])
        delta = b[..., :3].astype(np.float32) - a[..., :3]
        da = np.abs(delta)
        worst = max(worst, da.max())
        changed += np.any(da > 0, axis=2).sum()
        total += np.square(delta).sum(dtype=np.float64)
        border += da[seam].sum(dtype=np.float64)
        inside += da[~seam].sum(dtype=np.float64)
        err[i] = delta.reshape(h//side, side, w//side, side, 3).mean((1, 3)) @ [.2126, .7152, .0722]
    rms = max(np.std(err[j:j+24], axis=0).max() for j in range(frames-23))
    print(f"{result.parent.name} {start}..{start+frames-1} pixels changed {changed}/{frames*h*w}, "
          f"RGB rms {(total/(frames*h*w*3))**.5:.6f} max {worst} "
          f"mean edge/interior {border/(frames*3*seam.sum()):.7f}/{inside/(frames*3*(~seam).sum()):.7f}, "
          f"worst tile swing {rms:.7f}")


if __name__ == "__main__":
    prove(Path(sys.argv[1]), Path(sys.argv[2]), *map(int, sys.argv[3:]))
