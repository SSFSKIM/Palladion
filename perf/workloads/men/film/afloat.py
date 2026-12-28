import palladion as P
s = P.Scene(fps=24, sky=P.ClearSky()); sea = P.Sea(wind=13, fetch=2e5); s.add(sea)
for k in range(9):
    s.add(P.Cylinder(radius=.5, height=.5, color="#e2491f").shift((4 * (k % 3), 5 * (k // 3), 0)).always.float_on(sea))
s.camera.set(look_at=(4, 5, 0), distance=18, azimuth=-90 * P.DEGREES, elevation=12 * P.DEGREES)
s.wait(4); P.run(s)
