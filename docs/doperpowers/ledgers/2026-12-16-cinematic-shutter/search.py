"""Cold search for the ordered records of many translating translucent discs."""
from math import ceil, floor, sqrt
from random import Random

from reflector import H, W, LANES


def scenes():
    rng = Random(61)
    for name, speed, radius in (("local", 1., .12), ("diagonal", 16., .12),
                                ("dense", 1., 8.)):
        discs = []
        for _ in range(128):
            x, y = rng.random()*W, rng.random()*H
            vx = speed*rng.choice((-1, 1))
            vy = speed*rng.uniform(.55, 1.2)*rng.choice((-1, 1))
            discs.append((x-vx/2, y-vy/2, vx, vy, radius))
        yield name, discs

def interval(x, y, disc):
    cx, cy, vx, vy, r = disc
    dx, dy = cx-x, cy-y
    a, b, c = vx*vx+vy*vy, vx*dx+vy*dy, dx*dx+dy*dy-r*r
    if a == 0:
        return (0., 1.) if c < 0 else None
    discr = b*b-a*c
    if discr <= 0:
        return None
    half = sqrt(discr)
    lo, hi = max(0., (-b-half)/a), min(1., (-b+half)/a)
    return (lo, hi) if lo < hi else None


def cells(left, right, p, size):
    # Loose outward guard for these bounded double-precision probes only.
    return range(max(0, ceil(min(left,right)-p-1e-10)),
                 min(size, floor(max(left,right)-p+1e-10)+1))


def visit(discs, mode):
    hits = [[] for _ in range(4*W*H)]
    rows = tests = 0
    for i, disc in enumerate(discs):
        cx, cy, vx, vy, r = disc
        for k, (px, py) in enumerate(LANES):
            ys = range(H) if mode == 'all' else cells(cy+min(vy,0)-r, cy+max(vy,0)+r, py, H)
            for y in ys:
                rows += 1
                t0, t1 = 0., 1.
                if mode == 'row' and vy:
                    mid = (y+py-cy)/vy
                    pad = r/abs(vy)
                    t0, t1 = max(0., mid-pad), min(1., mid+pad)
                a, b = cx+vx*t0, cx+vx*t1
                xs = range(W) if mode == 'all' else cells(min(a,b)-r, max(a,b)+r, px, W)
                tests += len(xs)
                for x in xs:
                    span = interval(x+px, y+py, disc)
                    if span:
                        hits[(y*W+x)*4+k].append((i, *span))
    return hits, rows, tests


def study():
    print("shot       method  rows   tests  hits  missed  cuts  peakLayers  peakCuts")
    for name, discs in scenes():
        reference = None
        for mode in ('all', 'box', 'row'):
            lanes, rows, tests = visit(discs, mode)
            if reference is None:
                reference = lanes
            assert lanes == reference
            missed = sum(0 < a and b < 1 for lane in lanes for _, a, b in lane)
            cuts = [sum((a>0)+(b<1) for _, a, b in lane) for lane in lanes]
            print(f"{name:10} {mode:5} {rows:5} {tests:7} {sum(map(len,lanes)):5}"
                  f" {missed:7} {sum(cuts):5} {max(map(len,lanes)):11} {max(cuts):9}")


if __name__ == "__main__":
    study()
