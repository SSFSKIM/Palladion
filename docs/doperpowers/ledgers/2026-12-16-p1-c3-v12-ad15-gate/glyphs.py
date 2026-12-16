import json,sys,tempfile,inspect,subprocess
from pathlib import Path
import cairo
import manim as M

assert M.__version__ == "0.20.1"
out=Path(sys.argv[1])
def raw(m):
    return [x.points.tolist() for x in m.family_members_with_points()]
with tempfile.TemporaryDirectory() as d, M.tempconfig(dict(media_dir=d,tex_dir=d+"/Tex",verbosity='ERROR',pixel_width=1920,pixel_height=1080,frame_rate=30)):
    Path(d+"/Tex").mkdir(exist_ok=True)
    tex=[M.MathTex(r"\tfrac{1}{2}("+a+r")("+b+r".0)^2 = "+c+r".0\ \text{J}",font_size=26).move_to([0,-2.95,0]) for a,b,c in ["239","211","148","326"]]
    data={"release":M.__version__,"dvisvgm":subprocess.check_output(["dvisvgm","--version"],text=True).splitlines()[0],"tex":[raw(t) for t in tex],"plays":[]}
    src=tex[0]
    for k,(dst,n,start) in enumerate(zip(tex[1:],[54,60,66],[502,649,967])):
        tr=M.Transform(src,dst,rate_func=M.linear)
        tr.begin()
        p={}
        for tag,alpha in [(str(t),t) for t in [0,.25,.5,.75,1]]+[(f"f{f}",M.smooth((f-start)/n)) for f in ([524] if k==0 else ([680] if k==1 else range(1000,1009)))]:
            tr.interpolate(alpha)
            p[tag]={"alpha":float(alpha),"points":raw(src)}
        tr.finish()
        data["plays"].append(p)
    out.write_text(json.dumps(data))
    print(data["release"],data["dvisvgm"],len(list(Path(d).rglob("*.svg"))),"SVGs",out.stat().st_size)
    print(inspect.getsource(M.Camera.apply_fill))
    print("fill rule code:",[x.strip() for x in inspect.getsource(M.Camera).splitlines() if "fill_rule" in x])
    cam=M.Camera()
    ctx=cam.get_cairo_context(cam.pixel_array)
    print("actual rule",ctx.get_fill_rule(),"winding",cairo.FILL_RULE_WINDING,"alternate",cairo.FILL_RULE_EVEN_ODD)
