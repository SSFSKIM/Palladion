import json,sys
for l in open(sys.argv[1]):
    j=json.loads(l)
    if j.get('test','').startswith('wc') and 'frames' in j['r']:
        fr=j['r']['frames']; seq=json.load(open(f"files/{j['file'].rsplit('.',2)[0]}.json"))['seq']; t=[round(a[0]*60/1e6) for a in fr]
        print(j['file'],j['test'],'frames',len(fr),'missing',sorted(set(range(len(seq)))-set(t))[:5],'wrong picture for its time',sum(a[2]!=seq[k] for a,k in zip(fr,t)),'in order',t==sorted(t),j['r']['err'])
