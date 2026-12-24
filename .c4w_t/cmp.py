import json
def load(p):
    d={}
    for l in open(p):
        if l.startswith("WIRE "):
            s,g=json.loads(l[5:]); d[s]=[[x.replace("c4-camera-words","X").replace("c4-camera-base","X") for x in r] for r in g]
    return d
a,b=load("/home/ubuntu/c4w/base.out"),load("/home/ubuntu/c4w/mine.out")
n=0
for k in sorted(a.keys()|b.keys()):
    if a.get(k)!=b.get(k): print(k[:80], str(a.get(k))[:300], str(b.get(k))[:500])
    else: n+=1
print("same", n, "of", len(a), "scenes", sum(len(v) for v in a.values()))
