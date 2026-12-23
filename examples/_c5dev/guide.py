import palladion as P
from palladion import expr as X

REACH, COUNT = 4, 16

def radius(x):
    return X.sqrt(x)

scene = P.Scene(fps=60)
ax = P.ThreeDAxes(x_range=(0, REACH), y_range=(-2, 2), z_range=(-2, 2), equal_units=True, names=("$x$", "$y$", "$z$"))
unit, step = ax.x_axis.get_unit_size(), REACH / COUNT
curve = ax.plot_parametric_curve(lambda x: (x, 0, radius(x)), t_range=(0, REACH), color=P.YELLOW)
discs = [P.Cylinder(radius=unit * float(radius(x)), height=.9 * unit * step, direction=P.RIGHT, color=P.BLUE).move_to(ax.c2p(x, 0, 0))
         for x in (step * (k + .5) for k in range(COUNT))]
view = scene.camera
view.set(look_at=ax.c2p(REACH / 2, 0, 0), distance=25, azimuth=-45 * P.DEGREES, elevation=22 * P.DEGREES)
name = view.label(P.MathTex(r"r=\sqrt{x}"), at=ax.c2p(3, 0, float(radius(3))), side=P.UP)

scene.add(ax)
scene.play(P.Create(curve), P.FadeIn(name))
scene.play(P.LaggedStart(*(P.GrowFromCenter(d) for d in discs), lag_ratio=.2, run_time=3))
scene.play(view.animate.orbit(-50 * P.DEGREES), run_time=4)
P.run(scene)
