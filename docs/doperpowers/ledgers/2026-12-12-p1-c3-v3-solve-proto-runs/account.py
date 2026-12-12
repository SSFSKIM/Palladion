import json, glob, collections, statistics, sys
def load(ps): return [json.loads(l) for p in ps for l in open(p)]
def isorder(s): return s is not None and 'proven order' in s
def bytest(rs):
    d=collections.defaultdict(list)
    for r in rs: d[r['test']].append(r)
    return d
def outcome(r):
    if r is None: return 'NO RECORD'
    if 'error' in r: return 'unmeasured: ' + r['error'][:70]
    if not r.get('solved'):
        t=r['today']['stop'] or ''
        return 'unmeasured: ' + (r.get('why') or '')[:90]
    p=r['proto']['stop']
    if p is None: return 'decided'
    if isorder(p): return 'still order'
    return 'later stop: ' + p.split(':')[0][:60]
for name, cens, run in (("suite", "../../rows-runs/out2/out/counts.jsonl", glob.glob("out.0*/records.jsonl")),
                        ("natives", "../../rows-runs/out2/out_natives/counts.jsonl", ["out_natives/records.jsonl"])):
    C=bytest(load([cens])); R=bytest(load(run))
    acc=collections.Counter(); named=collections.defaultdict(list)
    for t, cs in C.items():
        rs=R.get(t, [])
        for i, c in enumerate(cs):
            if not isorder(c.get('stop')): continue
            r=rs[i] if i < len(rs) else None
            o=outcome(r)
            key=o if not o.startswith('later stop') else 'later stop'
            acc[key]+=1
            if o!='decided': named[o].append(t.split('/')[-1][:100])
    print(f"== {name}: census order stops {sum(acc.values())}")
    for k,v in acc.most_common(): print(f"   {v}  {k}")
    for o, ts in named.items():
        print(f"   [{o}] {len(ts)}:", sorted(collections.Counter(ts).items())[:12])
    allr=[r for rs in R.values() for r in rs]
    m=[r for r in allr if 'today' in r]
    dec=[r for r in m if r.get('proto') and r['proto']['stop'] is None]
    fin=collections.Counter((r.get('final') or '')[:30] for r in dec)
    print("   condition 1 over", len(dec), "decided:", dict(fin))
    print("   not same:", [(r['test'].split('/')[-1][:80], r.get('final'), r.get('moved')) for r in dec if r.get('final')!='same'][:10])
    print("   decided both, wire changed:", [r['test'].split('/')[-1][:80] for r in m if r['today']['stop'] is None and r.get('proto') and r['proto']['stop'] is None and r['today']['sha']!=r['proto']['sha']][:10])
    print("   decided -> stop:", [(r['test'].split('/')[-1][:70], r['proto']['stop'][:90]) for r in m if r['today']['stop'] is None and r.get('proto') and r['proto']['stop'] is not None][:10])
    print("   errors:", collections.Counter(r['error'][:60] for r in allr if 'error' in r).most_common(3))
    print("   unsolved by reason:", collections.Counter((r.get('why') or '')[:70] for r in m if not r.get('solved')).most_common(8))
    print("   how:", dict(collections.Counter(r.get('how') for r in m)))
    st=[r['solve_s'] for r in m if 'solve_s' in r]
    print(f"   solve_s median {statistics.median(st)*1000:.0f} ms mean {statistics.mean(st)*1000:.1f} ms max {max(st)*1000:.0f} ms")
    if name=="suite":
        tag=[r for r in m if r.get('native')]; o=[r for r in tag if isorder(r['today']['stop'])]
        print("   tagged:", len(tag), "order stops today:", len(o), dict(collections.Counter(outcome(r) for r in o)))
