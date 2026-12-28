import sys,statistics as st,collections
fr=[];cur=None
for l in open(sys.argv[1]):
    t,*x=l.rstrip('\n').split('\t')
    if t=='M': cur=[];fr.append((x[0],cur))
    elif cur is not None and len(x)>=7: cur.append((x[1],x[2],int(x[5]),int(x[6])))
W=collections.defaultdict(list)
for l in open(sys.argv[2]):
    _,n,us=l.split(); W[n.replace('kept.','',1)].append(int(us)/1000)
d=collections.OrderedDict()
for n,c in fr:
    if n=='end': continue
    a=min(x[2] for x in c); q=lambda ph,f,i:f(x[i] for x in c if x[0]==ph) if any(x[0]==ph for x in c) else a
    ie=q('instantiate',max,3); ps=q('prepare',min,2); se=q('submit',max,3)
    done=[x[2] for x in c if x[1]=='loop thread' and x[2]>se]
    d.setdefault(n,[]).append(((ie-a)/1e6,(ps-ie)/1e6,(se-ps)/1e6,((done[0] if done else se)-se)/1e6))
for n,v in d.items():
    print(f'{n:26}', 'to instance / instance to prepare / prepare to submitted / submitted to done:', *(f'{st.median(x):8.1f}' for x in zip(*v)),' asker waits',round(st.median(W[n]),1))
    print('      gaps',*(round(x[1]) for x in v))
