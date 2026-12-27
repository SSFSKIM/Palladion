"""A shader with a long table among its values. How long does it compile? Compare rows = 24 and 240."""
import palladion as P
s = P.Scene()
rows = [((i * 37 % 120) / 10 - 6, i / 60, (i * 53 % 60) / 10 - 3, 0.) for i in range(240)]
s.camera.add_effects(P.ShaderEffect("array.slang", "Dots", values=dict(t=P.time(), count=240, rows=rows)))
s.add(P.Dot())
s.wait(4)
P.run(s)
