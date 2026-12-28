# near_cost.py DIR KIND: ms a frame by node, the first 4 frames left out; KIND: warm, passes or whole
import json,sys,re,collections,os
D,K=sys.argv[1:3]
def load(p):
    T=collections.Counter(); w=[]; n=0
    for i,l in enumerate(open(p)):
        j=json.loads(l)
        if i<4: continue
        n+=1; w.append(j.get('gpu',0))
        for k,v in j.get('p',{}).items(): T[re.sub(r'#\d+.*','',k).replace('engine.','')]+=v/1000
    return {k:v/n for k,v in T.items()},w,n
for f in ('classroom','diorama','music'):
    A={a:load(f'{D}/{f}.{a}.{K}.jsonl') for a in ('none','16','64','256') if os.path.exists(f'{D}/{f}.{a}.{K}.jsonl')}
    if not A: continue
    print(f, {a:v[2] for a,v in A.items()},'frames counted')
    print('   %-30s'%'all passes',*['%8.2f'%sum(A[a][0].values()) for a in A])
    ks=set().union(*[A[a][0] for a in A]); b=A.get('none',({},))[0]
    for k in sorted(ks,key=lambda k:-max(abs(A[a][0].get(k,0)-b.get(k,0)) for a in A))[:9]: print('   %-30s'%k,*['%8.2f'%A[a][0].get(k,0) for a in A])
