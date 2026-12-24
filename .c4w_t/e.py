import palladion as P
from build import *
def go(cam,frame):
    d,x,y=35,2,1
    a=P.Dot().move_to((x,y,0)).at_distance(d); b,c=P.Dot(),P.Dot()
    s=P.Scene(fps=10); s.add(a,b,c)
    b.always.move_to(s.camera.project(a)); c.always.move_to(s.camera.project((x*d/20,d-20,y*d/20)))
    m=[]
    if cam: m.append(cam(s.camera.animate))
    if frame: m.append(frame(s.camera.frame.animate))
    s.play(*m); f=build(s,[4])[0]
    print([six(q)[4:] for q in f["overlay"]["steps"][0]["draws"]], six(f["world"]["layers"][0]["seen"][0]))
go(lambda c:c.travel(6,aside=1),None)
go(lambda c:c.orbit(.2,.1),None)
go(lambda c:c.set(lens_shift=(.5,.2)),None)
go(lambda c:c.set(fov=.5),None)
go(None,lambda f:f.scale(.7))
go(None,lambda f:f.shift(P.LEFT))
def lay():
    x,mark=P.Dot().move_to((2,1,0)),P.Dot(); s=P.Scene(fps=10); s.add(x,mark); x.at_distance(10); mark.always.move_to(s.camera.project(x)); s.play(s.camera.animate.travel(3)); s.play(P.Wait(.2)); x.make_flat(); s.play(P.Wait(.2)); return s
for f in build(lay(),[11,13]): show(f)
