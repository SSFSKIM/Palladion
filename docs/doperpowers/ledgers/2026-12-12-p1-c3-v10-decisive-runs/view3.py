import json, sys
import manim
print(f'manim.__version__ = {manim.__version__} (view3.py over {sys.argv[1].rsplit("/", 1)[-1]}, the toys run through steps3.py)')
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d.get('t') != 'bake':
        continue
    print('==', d['scene'], d['key'].split('.')[-1], 'calls', d['calls_n'], 'win', d['windows'], 'sus', d['suspended_frames'],
          'forks', d['forks'], 'mism', d['ref_mismatch'], d['probe_errors'][:2], d['notes'])
    print('  calls', d['calls'][:4])
    print('  verbs', json.dumps(d['verbs'])[:300], 'setattr', d['setattr'], 'writes', json.dumps(d['writes'])[:200], 'uncovered', d['uncovered'], 'direct', d['direct'])
    for s in d['shared'][:4]:
        ow = s.get('overwrite')
        print('  shared', s['class'], s['chain'], s['kwargs'], 'O', s['O'], 'anim', s['anim_mobject'], 'desc', s['descendant'],
              s['frames'], s['timing'], 'wd', s['writes_during'], 'gap', s['after_gap'], s.get('why'))
        if isinstance(ow, dict):
            print('    ', {k: v[0] for k, v in ow.items()})
            print('    ', ow)
    for b in d['boxes'][:3]:
        print('  box', b)
    if d['follows_bake']:
        print('  follows', d['follows_bake'])
    print('  fam', d['family_change'])
