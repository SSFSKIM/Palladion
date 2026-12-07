#!/usr/bin/env python3
"""Summarise a timing.sh stats file (one JSON line per timed frame) for the transparency comparison.

  transp_summary.py stats.jsonl [fixture timing.log ...]

Per block (tag) and technique: transparency = count + peel (build + resolve) + resolve3d, the GPU time every technique
spends on transparency in a step, because the variants move work between those phases (the compute resolve absorbs the
3D resolve, "nc" drops the count pass); then the whole frame's GPU time; mean [min-max] over the timed frames (the first
repeat of every run is discarded, as timing.sh's protocol says); the frame count; and memory: peak textures, and for the
A-buffer the heads, slot nodes and the nodes actually used (node pool bytes beyond that are an allocation, not use).
f12 lines are read from timing logs given after the stats file ("[f12 abuf-mib=N] ..." lines).
"""
import json, re, sys, collections

NODE_BYTES = {'abuf': 20, 'abufpix': 32}

def spec_base(t): return t.split('+')[0]

def main():
    rows = collections.defaultdict(list)
    order_tags, order_techs = [], []
    for line in open(sys.argv[1]):
        try: r = json.loads(line)
        except ValueError: continue
        if r.get('rep', 0) == 0: continue
        key = (r['tag'].split('-')[0] if '-' in r['tag'] else r['tag'], r['technique'])
        tag, tech = key
        if tag not in order_tags: order_tags.append(tag)
        if tech not in order_techs: order_techs.append(tech)
        rows[key].append(r)
    for tag in order_tags:
        print(f'\n### {tag}\n')
        print('| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |')
        print('|---|---|---|---|---|---|---|')
        for tech in order_techs:
            rs = rows.get((tag, tech))
            if not rs: continue
            tr = [sum(r['phases'].get(p, 0.0) for p in ('count', 'peel', 'resolve3d')) for r in rs]
            pe = [r['phases'].get('peel', 0.0) for r in rs]
            fr = [r['gpuMs'] for r in rs]
            tex = max(r['peakTextureBytes'] for r in rs) / 2**20
            base = spec_base(tech)
            ab = ''
            if base in NODE_BYTES:
                w, h = rs[0]['w'], rs[0]['h']
                m = re.search(r'\+ps(\d*)', tech)
                k = (int(m.group(1)) if m and m.group(1) else 4) if m else 0
                cells = w * h * (4 if base == 'abuf' else 1) * (2 if k else 1)
                nodes = max(r['abufNodes'] for r in rs) + w * h * k
                ab = f"{(cells * 4 + nodes * NODE_BYTES[base]) / 2**20:.0f}"
            f = lambda v: f'{sum(v)/len(v):.2f} [{min(v):.2f}-{max(v):.2f}]'
            print(f'| `{tech}` | {f(tr)} | {sum(pe)/len(pe):.2f} | {f(fr)} | {len(rs)} | {tex:.0f} | {ab} |')
    for log in sys.argv[2:]:
        f12 = [l.strip() for l in open(log) if l.startswith('[f12')]
        if not f12: continue
        print(f'\n### f12 ({log})\n')
        print('| technique | node budget MiB | bands | nodes | best ms | mean ms | build / resolve / resolve3d ms (last run) |')
        print('|---|---|---|---|---|---|---|')
        for l in f12:
            m = re.search(r'abuf-mib=(\d+)\] (?:FIXTURE )?f12 +technique=(\S+) +(\w+).*bands (\d+) nodes (\d+).*gpu best ([\d.]+) mean ([\d.]+).*build ([\d.]+) resolve ([\d.]+) resolve3d ([\d.]+)', l)
            if m:
                mib, t, ok, b, n, best, mean, bu, re_, r3 = m.groups()
                print(f'| `{t}`{"" if ok == "PASS" else " **" + ok + "**"} | {mib} | {b} | {n} | {best} | {mean} | {bu} / {re_} / {r3} |')

if __name__ == '__main__':
    main()
