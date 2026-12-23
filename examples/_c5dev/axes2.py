import palladion as P
from palladion import expr as X
ax = P.ThreeDAxes(x_range=(0, 6), y_range=(0, 6), z_range=(0, 3), equal_units=True, names=("$x$", "$y$", "height"), numbers=True)
scene = P.Scene(fps=30, camera=P.Camera(look_at=(0,0,1), distance=16))
hill = ax.plot_surface(lambda x, y: 1.5 + X.sin(x)*X.cos(y), color=P.BLUE)
dot = P.Dot3D(ax.c2p(3, 3, 3), color=P.RED, radius=.12)
line = P.Line3D(ax.c2p(3,3,0), dot.live.get_center(), color=P.RED)
arrow = P.Arrow3D(ax.c2p(1,5,0), ax.c2p(1,5,3), color=P.YELLOW)
scene.add(ax, hill)
scene.play(P.Create(line), P.FadeIn(dot), P.Create(arrow))
scene.play(scene.camera.animate.orbit(360*P.DEGREES), run_time=8)
scene.play(P.Rotate(ax, 40*P.DEGREES, axis=P.RIGHT))
scene.play(ax.animate.scale(.5).shift(P.UP*2))
if __name__ == "__main__": P.run(scene)
