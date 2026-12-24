"""build(scene, frames) -> the world of each frame, through pld-ir."""
import json, os, subprocess, tempfile
def build(s, frames=(), keep=None):
    d=keep or tempfile.mkdtemp(); w=f"{d}/s.wire"; p=f"{d}/s.pldn"
    open(w,"wb").write(s.to_wire(for_build=True) if True else b"")
    r=subprocess.run([os.environ["PALLADION_PLD_IR"],"build",w,"-o",p],capture_output=True,text=True)
    if r.returncode: raise RuntimeError(r.stdout+r.stderr)
    out=[]
    for f in frames:
        q=subprocess.run([os.environ["PALLADION_PLD_IR"],"snapshot",p,"--frame",str(f)],capture_output=True,text=True)
        if q.returncode: raise RuntimeError(q.stdout+q.stderr)
        out.append(json.loads(q.stdout))
    return out
def show(fr):
    w=fr.get("world") or {"layers":[]}
    g=lambda t:[round(x,4) for x in (t.get("values") or [1,0,0,1,0,0])]
    for l in w["layers"]: print("   layer z=%.3f blur=%.4f op=%.2f seen=%s n=%d"%(l["z"],l.get("blur",0),l.get("opacity",1),[g(x["transform"]) for x in l["seen"]],len(l["draws"])))
    for d in fr["overlay"]["steps"][0]["draws"] if fr.get("overlay") else []: print("   flat", g(d["transform"]))
