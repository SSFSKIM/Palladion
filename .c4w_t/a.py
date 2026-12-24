import palladion as P
s=P.Scene()
c=P.Circle(); s.play(P.Create(c))
s.camera.azimuth = 1.0
s.play(c.animate.shift(P.RIGHT))
cam=s.camera
print(cam._values["azimuth"].node.base("value"), [ (k.prop.name) for k in cam._values["azimuth"].node.clips()])
w=s.to_wire(); print(len(w), len(s._plays))
