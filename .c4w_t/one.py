import sys, runpy, os
root, script, out = sys.argv[1:4]
os.chdir(root)
import palladion as P, palladion.runner as R
class Done(BaseException): pass
def run(s,*a,**k): open(out,"wb").write(s.to_wire()); raise Done
P.run=run; R.run=run; sys.argv=[script]
try: runpy.run_path(script, run_name="__main__")
except Done: pass
os._exit(0)
