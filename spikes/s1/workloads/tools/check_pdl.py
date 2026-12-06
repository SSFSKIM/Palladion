#!/usr/bin/env python3
"""Load every ../data/*.pdl with the reference Python reader and check it against its sidecar."""
import glob, json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '../../common'))
import pdl  # noqa: E402

ok = True
for fn in sorted(glob.glob(os.path.join(HERE, '../../data/*.pdl'))):
    d = pdl.read(fn)
    side = json.load(open(fn + '.json'))
    c = side['counts']
    got = {'paths': len(d.paths), 'verbs': sum(len(p.verbs) for p in d.paths), 'points': sum(len(p.points) for p in d.paths),
           'nodes': len(d.nodes), 'layers': sum(n.type == pdl.PUSH for n in d.nodes), 'groups': d.n_groups}
    bad = {k: (v, c[k]) for k, v in got.items() if c[k] != v}
    assert d.frame_count == side['frames']['count']
    # every path starts with MoveTo, groups[0] identity
    assert all(p.verbs and p.verbs[0] == pdl.MOVE for p in d.paths)
    assert all(fr[0] == (pdl.IDENT, 1.0) for fr in d.groups)
    # byte identity: re-serialise with the reference writer
    import tempfile
    with tempfile.NamedTemporaryFile(suffix='.pdl') as t:
        pdl.write(d, t.name)
        same = open(t.name, 'rb').read() == open(fn, 'rb').read()
    if not same:
        bad['bytes'] = 'differs from pdl.py re-serialisation'
    print(f"{os.path.basename(fn)}: pdl.py ok, byte-identical re-write, {got}" if not bad else f"{fn}: MISMATCH {bad}")
    ok &= not bad
sys.exit(0 if ok else 1)
