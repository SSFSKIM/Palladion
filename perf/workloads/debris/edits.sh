# packages with one edit each into build/n3pack/edits: <scene>.<edit>.<k>.pldn
O=$PWD/build/n3pack; E=$O/edits; mkdir -p $E; W=perf/c11/unseen/1/orbits
python3 - <<'P'
from pathlib import Path
import subprocess, shutil, concurrent.futures as cf
E=Path('build/n3pack/edits').resolve()
S={'orbits':('perf/c11/unseen/1/orbits/scene.py',{'value':('"#ffd666", "#8df0b5"','"#ffd6{:02x}", "#8df0b5"'),'text':('say("falls back"','say("falls back {}"')}),
   'gearbox':('examples/gearbox/scene.py',{'value':('(3.2, 3.2), 1050','(3.2, 3.2), {}'),'text':('Text("1 turn out"','Text("{} turns out"')})}
jobs=[]
for n,(f,es) in S.items():
    t=Path(f).read_text(); jobs.append((n+'.plain.0',Path(f),t))
    for e,(a,b) in es.items():
        assert t.count(a)==1,(n,e)
        for k in range(8): jobs.append((f'{n}.{e}.{k}',Path(f),t.replace(a,b.format({'value':80 if n=='orbits' else 900,'text':2}[e]+k))))
def make(j):
    n,f,t=j; p=f.with_name('n3_'+n.replace('.','_')+'.py'); p.write_text(t)
    r=subprocess.run(['python3',str(p),'--build','--out',str(E/(n+'.out'))],capture_output=True,text=True); p.unlink()
    got=list((E/(n+'.out')).glob('*.pldn'))
    if not got: print(n,r.stderr[-800:]); return
    shutil.move(got[0],E/(n+'.pldn')); shutil.rmtree(E/(n+'.out'))
with cf.ThreadPoolExecutor(6) as x: list(x.map(make,jobs))
print(len(list(E.glob('*.pldn'))),'packages')
P
