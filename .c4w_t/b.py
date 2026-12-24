import palladion as P
s=P.Scene()
hill=P.Circle().at_distance(60); tree=P.Square().at_distance(8)
cap=P.Rectangle().to_edge(P.DOWN)
cam=s.camera
dot=P.Dot()
dot.always.next_to(cam.project(tree), P.UP)
s.add(hill,tree,cap,dot)
cam.aperture=0.2
s.play(cam.animate.travel(3).set(focus=tree))
tree.move_to_distance(6)
s.play(tree.animate.move_to_distance(4))
cap.fix_in_frame()
s.play(cam.frame.animate.scale(0.5))
cap.unfix_from_frame()
cam.travel(1)
hill.make_flat()
s.play(hill.animate.shift(P.RIGHT))
print(len(s.to_wire()))
def walk(n,d=0):
    print("  "*d, n.type_name, n.kind if hasattr(n,'kind') else '')
from fractions import Fraction
from dump import dump
dump(s.to_wire())
