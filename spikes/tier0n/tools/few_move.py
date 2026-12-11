"""A few shapes move among many still ones (design 4.7 lever 2 restated: on the owner's scenes 87% of draws stand
still and the usual change is a few shapes moving). Every frame keeps frame F's transforms, opacities and visible
set, except about a tenth of the groups that are visible there (group 0 aside), which translate by a few pixels a
frame. The draws of the other groups, and their coverage in every strip row and tile no moving draw touches before or
after its move, are unchanged from frame to frame.

  python3 few_move.py SRC.pdl F OUT.pdl [N] [FRACTION]
"""
import sys

import pdl


def main(src, f, out, n=16, frac=0.1):
    dl = pdl.read(src)
    base = dl.groups[f]
    used = {}
    for nd in dl.nodes:
        if nd.type == pdl.DRAW:
            used[nd.group] = used.get(nd.group, 0) + 1
    vis = [g for g, (m, op) in enumerate(base) if g and op > 0 and g in used]
    k = max(1, round(frac * len(vis)))
    step = max(1, len(vis) // k)
    moving = set(vis[::step][:k])
    frames = []
    for t in range(n):
        fr = []
        for g, (m, op) in enumerate(base):
            if g in moving:
                a, b, c, d, e, f2 = m
                fr.append(((a, b, c, d, e + 1.37 * t * (1 + g % 3), f2 + 0.61 * t * (1 + g % 2)), op))
            else:
                fr.append((m, op))
        frames.append(fr)
    dl.groups, dl.frame_count = frames, n
    pdl.write(dl, out)
    nd_moving = sum(used[g] for g in moving)
    nd_vis = sum(used[g] for g in vis)
    print(f"{out}: frame {f} of {src}, {n} frames; {len(moving)} of {len(vis)} visible groups move "
          f"({nd_moving} of {nd_vis} draws in them)")


if __name__ == "__main__":
    a = sys.argv[1:]
    main(a[0], int(a[1]), a[2], *(int(x) for x in a[3:4]), *(float(x) for x in a[4:5]))
