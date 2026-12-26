import json,sys
for p in sys.argv[1:]:
    M=[0]*40;n=0
    for l in open(p):
        try:r=json.loads(l)
        except Exception:continue
        if "coarse" not in r:continue
        n+=1
        for m in r["coarse"]:
            for k in range(40):M[k]+=m[k]
    print(p,n,"frames")
    for k in range(10):
        a,b,c,d=M[4*k:4*k+4]
        if a:print(f"   {'sky' if k==9 else 'lamp '+str(k)}: asked {a/max(n,1):9.0f} a frame, on one surface {100*b/a:5.1f}%, their four agree {100*c/a:5.1f}%, agree and wrong {100*d/a:5.2f}%")
