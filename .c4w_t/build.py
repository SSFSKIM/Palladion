"""build(scene, frames) -> the world of each frame, through pld-ir."""
import json, os, subprocess, tempfile
def build(s, frames=(), keep=None):
    d=keep or tempfile.mkdtemp(); w=f"{d}/s.wire"; p=f"{d}/s.pldn"
    open(w,"wb").write(s.to_wire(for_build=True))
    r=subprocess.run([os.environ["PALLADION_PLD_IR"],"build",w,"-o",p],capture_output=True,text=True)
    if r.returncode: raise RuntimeError(r.stdout+r.stderr)
    out=[]
    for f in frames:
        q=subprocess.run([os.environ["PALLADION_PLD_IR"],"snapshot",p,"--frame",str(f)],capture_output=True,text=True)
        if q.returncode: raise RuntimeError(q.stdout+q.stderr)
        out.append(json.loads(q.stdout))
    return out
import struct
def num(v):
    if not isinstance(v,str): return v
    k,h=v.split(":"); return struct.unpack(">f" if k=="f32" else ">d",bytes.fromhex(h))[0]
def six(x):
    t=x.get("transform") or {}
    return [round(num(v),4) for v in (t.get("m") or t.get("values") or [1,0,0,1,0,0])]
def show(fr):
    for l in (fr.get("world") or {}).get("layers",[]): print("   layer z=%.3f blur=%.4f op=%.2f %s seen=%s n=%d"%(num(l.get("z",0)),num(l.get("blur",0)),num(l.get("opacity",1)),l.get("blend",""),[six(x) for x in l["seen"]],len(l.get("draws",[]))), [six(d) for d in l.get("draws",[])][:2])
    for st in (fr.get("overlay") or {}).get("steps",[]):
        for d in st.get("draws",[]): print("   flat", six(d))
