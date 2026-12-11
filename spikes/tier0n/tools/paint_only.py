"""A paint-only animation from one frame of a list: every frame keeps frame F's transforms and visible set,
and each group that is visible there has its opacity scaled by a factor in [0.4, 1] that changes every frame.
Production folds opacity into the paints table only, so every frame of the result has the same strips as
frame F and different paints (the "paint only" frame class; "nothing changed" is frame F repeated).

  python3 paint_only.py SRC.pdl F OUT.pdl [N]
"""
import math
import sys

import pdl


def main(src, f, out, n=16):
    dl = pdl.read(src)
    base = dl.groups[f]
    frames = []
    for k in range(n):
        fr = []
        for g, (m, op) in enumerate(base):
            if g == 0 or op <= 0:
                fr.append((m, op))
            else:
                s = 0.7 + 0.3 * math.sin(0.9 * k + 1.7 * g)
                fr.append((m, op * s))
        frames.append(fr)
    dl.groups, dl.frame_count = frames, n
    pdl.write(dl, out)
    print(f"{out}: frame {f} of {src}, {n} paint-only frames")


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]), sys.argv[3], *(int(a) for a in sys.argv[4:5]))
