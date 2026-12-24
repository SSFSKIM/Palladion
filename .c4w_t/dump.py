from palladion.timeline.tests.wiremodel import Model, NONE, _s
from palladion.ir import schema_fb as fb
name=lambda cls:{v:k for k,v in vars(cls).items() if isinstance(v,int)}
PID=name(fb.PropertyId); OP=name(fb.ExprOp); CH=name(fb.ReadChannel); ST=name(fb.Stands)
def dump(wire, only=None):
    m=Model(wire)
    def lab(i): return f"{m.keys[i] or m.types[i]}#{i}"
    def ex(i,d=0):
        n=m.expr[i]; o=OP[n.Op()]
        if o=="Const": return f"{n.Value():g}"
        if o=="Read":
            r=m.reads[n.Index()]
            return f"{lab(r.Node())}.{CH[r.Channel()] if r.Channel() else PID[r.Property()]}[{r.Component()}]{'!' if r.Captured() else ''}"
        if o=="Param": return f"p{n.Index()}"
        if d>7: return "…"
        a=[ex(x,d+1) for x in (n.A(),n.B(),n.C()) if x!=NONE]
        sy={"Add":"+","Sub":"-","Mul":"*","Div":"/"}.get(o)
        return f"({a[0]} {sy} {a[1]})" if sy and len(a)==2 else f"{o}({', '.join(a)})"
    v=lambda t: None if t is None else "("+", ".join(ex(x[1]) if isinstance(x,tuple) else f"{x:g}" for x in t)+")"
    kids={}
    for i,p in enumerate(m.parents): i and kids.setdefault(p,[]).append(i)
    def at(a):
        k=a.Kind(); i=a.Index() if hasattr(a,"Index") else a.Target()
        return "start" if k==0 else ("cue@%g"%(m.comp.Cues(i).Time()/705600000) if k==3 else f"{m.labels[i]}#{i}.{'start' if k==1 else 'end'}")
    def walk(i,d):
        pad="  "*d
        ps=" ".join(f"{PID[p]}={v(x)}" for (n,p),x in m.base.items() if n==i and p in (PIDS if only else PID))
        print(f"{pad}{lab(i)} {ps}")
        n=m.comp.Nodes(i)
        for j in range(n.WorldLength()):
            w=n.World(j); c=w.Anchor()
            print(f"{pad}   [{j+1}] {ST[w.Stands()]} at {at(w.LaidOutAt())} as_seen={w.AsSeen()} anchor=({c.X():g},{c.Y():g}) {'blurred' if w.Shutter() else 'sharp'}")
        for (n_,p),cl in m.tracks.items():
            if n_==i:
                for c in cl: print(f"{pad}   ~{PID[p]} {c.kind} during {m.labels[c.interval]}#{c.interval}: {v(c.start)} -> {v(c.end)} {v(tuple(('e',o) for o in c.outputs))}")
        for k in kids.get(i,[]): walk(k,d+1)
    PIDS=PID
    walk(0,0)
