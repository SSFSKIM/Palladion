import sys; from build import *; import c_scenes as C
for n in sys.argv[1:] or C.names:
    print("==",n)
    try:
        s=getattr(C,n)(); fr=build(s,[0,15,29,45,59,75]); 
        for i,f in zip([0,15,29,45,59,75],fr): print(" frame",i); show(f)
    except Exception as e: print(type(e).__name__, str(e)[:900])
