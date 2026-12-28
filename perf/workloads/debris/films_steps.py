import sys,re,collections,statistics as st,glob,os
def load(f):
    S=O=0; per=collections.defaultdict(lambda:collections.defaultdict(float)); cnt=collections.Counter(); C=[]
    for l in open(f):
        x=l.rstrip('\n').split('\t')
        if x[0]=='K': S,O=float(x[1]),float(x[2])
        elif x[0]=='R' and x[1]!='0':
            per[x[1],x[2]][x[3],x[4]]+=(float(x[5])-S-int(x[6])*(O-S))/1000; cnt[x[3],x[4]]+=1
        elif x[0]=='C': C.append([float(v) for v in x[2:5]])
    return per,cnt,C
def group(ph,n):
    if ph=='instantiate':
        if n.startswith('inst: cut') or n.startswith('sizes'): return 'sizes and cutting'
        if n.startswith('make'): return 'products made'
        return 'instance, rest'
    return ph+' '+n if ph in('describe',) else ph
for f in sorted(glob.glob(sys.argv[1]+'/gpu.*.tsv')):
    per,cnt,C=load(f)
    pos=[k for k in per if k[1]!='-1']
    tot=collections.defaultdict(float); fine=collections.defaultdict(float)
    for k in per:
        for (ph,n),v in per[k].items(): tot[ph or '-']+=v; fine[ph,n]+=v
    N=len(pos)
    print('==',os.path.basename(f)[4:-4],'frames',N,'process ms/frame',[round(c[2]/c[0],2) for c in C],'wall ms/frame',[round(c[1]/c[0],1) for c in C])
    print('   ',{k:round(v/N/1000,3) for k,v in sorted(tot.items(),key=lambda x:-x[1])})
    print('    top',[(a+'/'+b,round(v/N/1000,3),round(cnt[a,b]/N*1.0,1)) for (a,b),v in sorted(fine.items(),key=lambda x:-x[1])[:14]])
