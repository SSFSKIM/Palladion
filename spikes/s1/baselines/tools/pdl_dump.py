#!/usr/bin/env python3
"""Canonical text dump of a .pdl via common/pdl.py; diff against `pdl_vello --dump FILE` to
check the Rust reader. Usage: pdl_dump.py FILE.pdl"""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'common'))
import pdl

def f(v):
    return '%08x' % struct.unpack('<I', struct.pack('<f', v))[0]

fa = lambda m: ','.join(f(v) for v in m)
lst = lambda t: '[' + ', '.join(str(x) for x in t) + ']'
d = pdl.read(sys.argv[1])
out = ['header %s %s %d %s %s' % (f(d.width), f(d.height), d.frame_count, f(d.fps), lst(d.background))]
for i, p in enumerate(d.paths):
    out.append('path %d %s %s' % (i, lst(p.verbs), fa([c for q in p.points for c in q])))
for i, p in enumerate(d.paints):
    sts = ';'.join('%s:%s' % (f(o), lst(c)) for o, c in p.stops)
    out.append('paint %d %d %s %s %s %d [%s]' % (i, p.kind, lst(p.rgba), fa(p.geom), fa(p.xform), p.spread, sts))
for i, n in enumerate(d.nodes):
    if n.type == pdl.DRAW:
        out.append('node %d draw %d %d %d %d %s %s %d %s' % (i, n.path, n.paint, n.fill_rule, n.group, fa(n.local), f(n.opacity), n.flags, f(n.stroke_width)))
    elif n.type == pdl.PUSH:
        out.append('node %d push %d %s %d %s %s %s %s %d %d %s' % (i, n.group, f(n.layer_opacity), n.filter, f(n.sigma), f(n.dx), f(n.dy),
                                                               lst(n.shadow_rgba), n.clip_path, n.clip_rule, fa(n.clip_local)))
    else:
        out.append('node %d pop' % i)
k = 0
for fr in d.groups:
    for m, op in fr:
        out.append('group %d %s %s' % (k, fa(m), f(op))); k += 1
print('\n'.join(out))
