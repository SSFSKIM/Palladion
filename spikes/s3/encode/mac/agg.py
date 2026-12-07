#!/usr/bin/env python3
"""Tables from a timing.log written by timing.sh: one row per configuration.
Usage: agg.py timing.log"""
import re, sys

rows = []
cur = None
for line in open(sys.argv[1]):
    line = line.rstrip('\n')
    if line.startswith('### '):
        cur = {'args': line.split(' :: ', 1)[1], 'stages': {}}
        if 'two processes' in cur['args']:
            cur = None   # parallel-session blocks hold two processes' lines; not a configuration row
            continue
        rows.append(cur)
    elif cur is None:
        continue
    elif line.startswith('SUMMARY'):
        m = re.search(r'source=(\S+) path=(\S+) (\d+x\d+) handoff=(\S+) depth=(\d+) encode=(\S+) frames=(\d+) reps\(timed\)=(\d+) \| fps (.*?) \| cpu ms/frame (.*?) \| encoder service ms/frame (.*?) \| gpu util % (.*?) \| surfaces=(\d+)', line)
        if m:
            cur.update(dict(zip(['source', 'path', 'size', 'handoff', 'depth', 'encode', 'frames', 'reps', 'fps', 'cpu', 'svc', 'util', 'surfaces'], m.groups())))
    elif line.startswith('  ') and ' ms (n=' in line:
        name, rest = line.strip().split('  ', 1)
        cur['stages'][name.strip()] = rest.strip().replace(' ms', '')
    elif 'RUN FAILED' in line:
        cur['failed'] = True

def mean(s):
    return s.split(' ')[0] if s else '-'

for src in ['cheap', 'w3d']:
    for size in ['1920x1080', '3840x2160']:
        sel = [r for r in rows if r.get('source') == src and r.get('size') == size]
        if not sel:
            continue
        print(f'\n### {src} {size}\n')
        print('| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |')
        print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
        for r in sel:
            st = r['stages']
            print('| {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} | {} |'.format(
                r['path'] + (' (f16 intermediate)' if '--inter f16' in r['args'] else ''), r['handoff'] + ('' if r['handoff'] == 'sync' else ' d' + r['depth']), r['encode'], r['fps'], r['cpu'], r['svc'], r['util'], r['surfaces'],
                st.get('gpu produce', '-'), st.get('gpu convert', st.get('gpu readback copy', '-')), st.get('gpu frame', '-'), st.get('cpu copy', '-'), st.get('cpu wait gpu', '-'),
                st.get('latency', '-')) + (' FAILED' if r.get('failed') else ''))
