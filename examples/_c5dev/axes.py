import palladion as P
from palladion import expr as X
n = P.ValueTracker(1)
ax = P.ThreeDAxes(x_range=(0, 4), y_range=(-2, 2), z_range=(-2, 2), x_length=8, y_length=6, z_length=5, names=("x", "y", "z"), numbers=True)
scene = P.Scene(fps=30, camera=P.Camera(look_at=ax.c2p(2, 0, 0), distance=16, azimuth=-65*P.DEGREES, elevation=22*P.DEGREES))
view = scene.camera
curve = ax.plot_parametric_curve(lambda t: (t, 0, X.sqrt(t)), t_range=(0, 4), color=P.YELLOW, thickness=.03)
helix = ax.plot_parametric_curve(lambda t: (2 + X.cos(t*4), X.sin(t*4), n.value*t/2 - 1), t_range=(0, 4), color=P.TEAL)
hill = ax.plot_surface(lambda x, y: X.exp(-(x-2)**2 - y*y) - 1.5)
pts = P.Curve3D([(-3,2,-2),(-1,2.5,-2),(-1,2.5,0),(1,2.5,0),(1,3,2),(2,2,2)], thickness=.06, color=P.RED)
ring = P.Curve3D([(3+P.np.cos(a), -2+P.np.sin(a), .3*P.np.sin(3*a)) for a in P.np.linspace(0,P.TAU,60,endpoint=False)], thickness=.05, color=P.GREEN, closed=True)
scene.play(P.Create(ax))
scene.play(P.Create(curve), P.Create(helix), P.Create(hill), P.FadeIn(pts), P.FadeIn(ring))
scene.play(view.animate.orbit(70*P.DEGREES), n.animate.set_value(2), run_time=2)
scene.play(P.Rotate(ax, 40*P.DEGREES, axis=P.RIGHT))
if __name__ == "__main__": P.run(scene)
