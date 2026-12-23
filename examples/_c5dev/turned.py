import math
import palladion as P
a = P.ValueTracker(.6)
gear = [(r*math.cos(t), r*math.sin(t)) for k in range(14) for r, t in ((1, k*P.TAU/14-.13), (1.22, k*P.TAU/14-.07), (1.22, k*P.TAU/14+.07), (1, k*P.TAU/14+.13))]
scene = P.Scene(fps=30, camera=P.Camera(look_at=(0,0,.6), distance=16))
floor = P.Box(11, 9, .1, color="#30343d").move_to((0,0,-.05))
wheel = P.Extrusion(gear, .4, bevel=.04, color=P.GOLD, metalness=1, roughness=.35).move_to((-3,-1.5,.2))
ring = P.Extrusion(P.Annulus(.4,.9,color=P.TEAL,fill_opacity=1), a.value*2).shift((-.4,-1.8,0))
star = P.Extrusion(P.Star(5, outer_radius=.9, color=P.RED, fill_opacity=1), .4, bevel=.08).shift((2.4,-2,0))
vase = P.SolidOfRevolution([(0,0),(.5,0),(.75,.3),(.8,.6),(.6,1.1),(.35,1.4),(.45,1.8),(.4,1.8),(.28,1.4),(.5,1.1),(.7,.6),(.6,.3),(0,.12)], color=P.BLUE_D, roughness=.25).shift((3.2,1.4,0))
curve = P.FunctionGraph(lambda x: .55+.3*math.sin(2*x), x_range=(-1.6,1.6), color=P.YELLOW)
swept = P.SolidOfRevolution(curve, axis=P.RIGHT, angle=a.value*P.TAU, color=P.YELLOW).shift((-.4,1.6,1))
scene.add(floor, wheel, ring, star, vase, swept)
scene.play(a.animate.set_value(1), wheel.animate.rotate(P.PI/2, axis=P.RIGHT).shift((0,0,1.2)), star.animate.flip(P.UP).shift(P.OUT))
if __name__ == "__main__": P.run(scene)
