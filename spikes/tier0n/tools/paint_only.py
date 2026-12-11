"""A paint-only animation from one frame of a list: every frame keeps frame F's transforms and visible set,
and each group that is visible there has its opacity scaled by a factor in [0.4, 1] that changes every frame.
Production folds opacity into the paints table only, so every frame of the result has the same strips as
frame F and different paints (the "paint only" frame class; "nothing changed" is frame F repeated).

  python3 paint_only.py SRC.pdl F OUT.pdl [N] [--zero K]

With --zero K, the first group visible in frame F (group 0 aside) has opacity exactly 0 in frame K only: its
draws leave the visible set there, every later draw's paint index shifts, and a correct coverage cache must
rebuild at K and at K + 1 (the "shows" bit of the geometry part; design v3, 4.7).
"""
import math
import sys

import pdl


def main(src, f, out, n=16, zero=None):
    dl = pdl.read(src)
    base = dl.groups[f]
    used = {nd.group for nd in dl.nodes if nd.type == pdl.DRAW}
    zg = next((g for g, (m, op) in enumerate(base) if g and op > 0 and g in used), None)
    frames = []
    for k in range(n):
        fr = []
        for g, (m, op) in enumerate(base):
            if g == 0 or op <= 0:
                fr.append((m, op))
            else:
                s = 0.7 + 0.3 * math.sin(0.9 * k + 1.7 * g)
                fr.append((m, 0.0 if (zero is not None and k == zero and g == zg) else op * s))
        frames.append(fr)
    dl.groups, dl.frame_count = frames, n
    pdl.write(dl, out)
    print(f"{out}: frame {f} of {src}, {n} paint-only frames" + (f", group {zg} at opacity 0 in frame {zero}" if zero is not None else ""))


if __name__ == "__main__":
    a = sys.argv[1:]
    z = None
    if "--zero" in a:
        i = a.index("--zero")
        z = int(a[i + 1])
        del a[i:i + 2]
    main(a[0], int(a[1]), a[2], *(int(x) for x in a[3:4]), zero=z)
