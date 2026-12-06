#!/usr/bin/env python3
"""Writes smoke.pdl: every PDL feature the harnesses implement, in 4 animated frames.
Usage: make_smoke.py OUT.pdl"""
import math, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'common'))
import pdl
from pdl import Path, Paint, Node, DisplayList, MOVE, LINE, QUAD, CUBIC, CLOSE, DRAW, PUSH, POP

dl = DisplayList(frame_count=4, background=(20, 24, 32, 255))

def rect(x, y, w, h):
    return Path([MOVE, LINE, LINE, LINE, CLOSE], [(x, y), (x + w, y), (x + w, y + h), (x, y + h)])

def circle(cx, cy, r):
    k = 0.5522847498 * r
    return Path([MOVE, CUBIC, CUBIC, CUBIC, CUBIC, CLOSE],
                [(cx + r, cy), (cx + r, cy + k), (cx + k, cy + r), (cx, cy + r), (cx - k, cy + r), (cx - r, cy + k),
                 (cx - r, cy), (cx - r, cy - k), (cx - k, cy - r), (cx, cy - r), (cx + k, cy - r), (cx + r, cy - k), (cx + r, cy)])

def star(cx, cy, r):  # self-intersecting pentagram, open (implicitly closed)
    pts = [(cx + r * math.cos(-math.pi / 2 + i * 4 * math.pi / 5), cy + r * math.sin(-math.pi / 2 + i * 4 * math.pi / 5)) for i in range(5)]
    return Path([MOVE] + [LINE] * 4, pts)

def path(p):
    dl.paths.append(p); return len(dl.paths) - 1

def paint(pt):
    dl.paints.append(pt); return len(dl.paints) - 1

def draw(pa, pt, rule=0, group=0, local=pdl.IDENT, opacity=1.0):
    dl.nodes.append(Node(DRAW, path=pa, paint=pt, fill_rule=rule, group=group, local=local, opacity=opacity))

solid = lambda *c: paint(Paint(0, c))
white, red, green, blue = solid(255, 255, 255, 255), solid(230, 40, 50, 255), solid(40, 200, 90, 255), solid(50, 90, 230, 200)

# abutting flat shapes: two rect halves (axis-aligned, fractional edge) and a rotated pair (group 1)
draw(path(rect(100, 100, 150.3, 200)), white)
draw(path(rect(250.3, 100, 149.7, 200)), white)
dl.n_groups = 4
draw(path(rect(-100, -100, 100, 200)), red, group=1)
draw(path(rect(0, -100, 100, 200)), green, group=1)
# fills: nonzero vs even-odd star, quad curve
s = path(star(0, 0, 120))
draw(s, blue, rule=0, local=(1, 0, 0, 1, 700, 220))
draw(s, blue, rule=1, local=(1, 0, 0, 1, 980, 220))
draw(path(Path([MOVE, QUAD, QUAD, CLOSE], [(1150, 300), (1250, 80), (1350, 300), (1250, 360), (1150, 300)])), red, opacity=0.6)
# gradients
lin = lambda spread: paint(Paint(1, geom=(0, 0, 60, 0, 0, 0), xform=(1, 0, 0, 1, 0, 0), spread=spread,
                                 stops=[(0.0, (255, 200, 0, 255)), (0.5, (255, 0, 120, 128)), (1.0, (0, 120, 255, 255))]))
for i, sp in enumerate([0, 1, 2]):
    draw(path(rect(0, 0, 300, 120)), lin(sp), local=(1, 0, 0, 1, 100 + 330 * i, 450))
rad = lambda spread: paint(Paint(2, geom=(50, 50, 50, 30, 40, 5), xform=(1, 0, 0, 1, 0, 0), spread=spread,
                                 stops=[(0.0, (255, 255, 255, 255)), (1.0, (20, 60, 200, 0))]))
for i, sp in enumerate([0, 1, 2]):
    draw(path(circle(150, 150, 140)), rad(sp), local=(1, 0, 0, 1, 1100 + 260 * i, 400), group=0)
# blurred layer (group 2 moves it)
dl.nodes.append(Node(PUSH, group=2, layer_opacity=0.9, filter=1, sigma=6.0))
draw(path(circle(300, 800, 90)), green, group=2)
draw(path(rect(380, 760, 120, 80)), red, group=2)
dl.nodes.append(Node(POP))
# drop shadow layer, fractional offset
dl.nodes.append(Node(PUSH, filter=2, sigma=4.0, dx=7.25, dy=9.5, shadow_rgba=(0, 0, 0, 200)))
draw(path(circle(800, 800, 100)), white)
dl.nodes.append(Node(POP))
# clipped layer with a nested opacity layer, clip under group 3 (rotating), even-odd clip rule
clip = path(star(0, 0, 160))
dl.nodes.append(Node(PUSH, group=3, layer_opacity=1.0, clip_path=clip, clip_rule=1, clip_local=(1, 0, 0, 1, 0, 0)))
draw(path(rect(1200, 650, 400, 350)), lin(1), local=(1, 0, 0, 1, 0, 0))
dl.nodes.append(Node(PUSH, layer_opacity=0.5))
draw(path(circle(1400, 820, 120)), white)
draw(path(circle(1480, 820, 120)), red)
dl.nodes.append(Node(POP))
dl.nodes.append(Node(POP))

dl.groups = []
for f in range(dl.frame_count):
    a = f * 0.15
    g1 = (math.cos(a), math.sin(a), -math.sin(a), math.cos(a), 600.37, 800.21)
    g2 = (1, 0, 0, 1, 13.3 * f, 0)
    g3 = (math.cos(a), math.sin(a), -math.sin(a), math.cos(a), 1400, 820)
    dl.groups.append([(pdl.IDENT, 1.0), (g1, 1.0), (g2, 1.0 - 0.2 * f), (g3, 1.0)])
pdl.write(dl, sys.argv[1])
print('wrote', sys.argv[1], len(dl.paths), 'paths', len(dl.nodes), 'nodes')
