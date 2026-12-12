import json,collections,sys
def load(ps): return [json.loads(l) for p in ps for l in open(p)]
def isorder(s): return s is not None and 'proven order' in s
def kind(s):
    if 'one frame the model takes a begin before an end' in s: return 'one-frame'
    if 'padding' in s: return 'padding'
    if 'not find' in s: return 'cannot find in scene'
    if 'breaks' in s: return 'breaks a group apart'
    if isorder(s): return 'still order'
    return 'other: '+s[:80]
for name,cens,run in (("suite","../../rows-runs/out2/out/counts.jsonl",sys.argv[1:2]),("natives","../../rows-runs/out2/out_natives/counts.jsonl",sys.argv[2:3])):
    import glob
    C=collections.defaultdict(list); R=collections.defaultdict(list)
    for r in load([cens]): C[r['test']].append(r)
    for r in load(glob.glob(run[0])): R[r['test']].append(r)
    k=collections.Counter(); named=collections.defaultdict(list)
    for t,cs in C.items():
        for i,c in enumerate(cs):
            if not isorder(c.get('stop')): continue
            rs=R.get(t,[]); r=rs[i] if i<len(rs) else None
            if r and r.get('solved') and r.get('proto') and r['proto']['stop']:
                kk=kind(r['proto']['stop']); k[kk]+=1; named[kk].append((t.split('/')[-1], r['proto']['stop'][:200]))
    print(name, dict(k))
    for t,s in named.get('one-frame',[]): print('   ONE-FRAME', t, '|', s)
