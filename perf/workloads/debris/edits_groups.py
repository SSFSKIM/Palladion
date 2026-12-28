# groups of an edit's work, thread CPU and time under way, by median over the edits
import collections,statistics as st,sys
S,O=250.,350.
fr=[];cur=None
for l in open(sys.argv[1]):
    t,*x=l.rstrip('\n').split('\t')
    if t=='M': cur=[];fr.append((x[0],cur))
    elif cur is not None and len(x)>=7: cur.append((x[1],x[2],(float(x[3])-S-int(x[4])*O)/1000,(int(x[6])-int(x[5]))/1000))
def g(ph,n):
    if n.startswith('make textures'): return 'A textures made'
    if n.startswith('make bytes'): return 'B buffers made'
    if n=='destroy': return 'C destroyed'
    if n in('inst: unit',): return 'D unit lowered'
    if n.startswith('inst: check'): return 'E L5'
    if ph=='instantiate': return 'F instance rest'
    if n=='graph': return 'G graph'
    if n.startswith('frame data'): return 'H frame data'
    if ph=='describe': return 'I describe rest'
    if ph=='prepare': return 'J prepare'
    if ph=='record': return 'K record'
    if ph=='submit': return 'L submit'
    return 'M loop thread'
d=collections.OrderedDict()
for n,c in fr:
    if n=='end': continue
    s=collections.Counter()
    for ph,na,us,w in c: s[g(ph,na)]+=us; 
    s['N makes n']=1000*sum(na.startswith('make ') for _,na,_,_ in c)
    s['O makes MB']=sum(int(na.split()[-1][:-1])/1024 for _,na,_,_ in c if na.startswith('make '))*1000
    s['Z all']=sum(v for k,v in s.items() if k<'N')
    d.setdefault(n,[]).append(s)
keys=sorted({k for v in d.values() for s in v for k in s})
print(f"{'':28}"+''.join(f'{k[2:]:>16}' for k in keys))
for n,v in d.items(): print(f'{n:28}'+''.join(f"{st.median(s[k] for s in v)/1000:16.2f}" for k in keys))
