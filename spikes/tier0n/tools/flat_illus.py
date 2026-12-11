"""W-illus -> W-illus-flat: what production Tier 0 renders today (solid paints, one isolation group).

Gradient paints become one solid colour (the mean of their stops); layers are dropped, their draws kept
unclipped and unfiltered, a layer's own opacity folded into the draws it holds. The geometry, draw order
and per-frame group animation are W-illus's own, so the rasterisation load is the real one; what is lost
is the compositor's work (filters, clips, isolated layers), which the findings treat separately.

  python3 flat_illus.py W-illus.pdl W-illus-flat.pdl
"""
import sys

import pdl


def main(src, dst):
    dl = pdl.read(src)
    for p in dl.paints:
        if p.kind != 0:
            n = max(1, len(p.stops))
            mean = [round(sum(c[i] for _, c in p.stops) / n) for i in range(4)] if p.stops else [0, 0, 0, 255]
            p.kind, p.rgba, p.stops = 0, tuple(mean), []
    nodes, stack = [], []
    for n in dl.nodes:
        if n.type == pdl.PUSH:
            stack.append(n.layer_opacity)
        elif n.type == pdl.POP:
            stack.pop()
        else:
            for o in stack:
                n.opacity *= o
            nodes.append(n)
    dl.nodes = nodes
    pdl.write(dl, dst)
    print(f"{dst}: {len(dl.paths)} paths, {len(nodes)} draws, {len(dl.paints)} paints, {dl.frame_count} frames")


if __name__ == "__main__":
    main(*sys.argv[1:3])
