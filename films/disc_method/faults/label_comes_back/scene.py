"""A label of the camera's that has faded out is brought back while another play moves the camera."""
import palladion as P
s = P.Scene(fps=30)
v = s.camera
v.set(look_at=(0, 0, 0), distance=8, bloom=.6)
s.add(P.Sphere(radius=1))
a, b = (v.label(P.MathTex(t), at=(x, 0, 1.4), side=P.UP) for t, x in (("a", -1), ("b", 1)))
s.play(P.FadeIn(a, b))
s.play(P.FadeOut(a, b), v.animate.set(azimuth=-1.2))
s.play(v.animate.set(azimuth=-1.6), P.FadeIn(a, b, run_time=.4))
s.wait(.5)
P.run(s)
