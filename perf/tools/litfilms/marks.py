import json,sys
for p in sys.argv[1:]:
    M=[0]*160;n=0;lv=[0,0]
    for l in open(p):
        try:r=json.loads(l)
        except Exception:continue
        if "marks" not in r:continue
        n+=1
        for m in r["marks"]:
            for k in range(160):M[k]+=m[k]
    print(p.split("/")[-2:],n,"frames")
    for go in (0,1):
        for part in range(10):
            w=M[80*go+8*part:80*go+8*part+8];N=sum(w)
            if not N:continue
            T=w[1]+w[3]+w[5]+w[7];C=w[2]+w[3]+w[6]+w[7];B=w[4]+w[5]+w[6]+w[7]
            f=lambda a:100*a/N
            print(f"   {'going' if go else 'at rest':8s} {'sky' if part==9 else 'lamp '+str(part):7s} {N:8d} places: truly different {f(T):5.2f}% | closing marks {f(C):5.1f}%, misses {f(w[1]+w[5]):5.2f}% | boxes mark {f(B):5.1f}%, miss {f(w[1]+w[3]):5.2f}% | both mark {f(w[6]+w[7]):5.1f}%, miss {f(w[1]+w[3]+w[5]):5.2f}% | either misses {f(w[1]):5.2f}%")
