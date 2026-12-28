"""The world passes' busy landscape as an author has it: eighteen drawn layers from 200 units to 6, a camera that travels past
them. SPEED: units a second ahead; aside goes at 5/6 of it, as in pld-world2d's `busy`."""
import glob, os, sys
import palladion as P

ART = os.environ["ART"]
SPEED, SECONDS, APERTURE = (float(os.environ[k]) for k in ("SPEED", "SECONDS", "APERTURE"))
COUNT = int(os.environ.get("COUNT", 18))
files = sorted(glob.glob(ART + "/[0-9]*.svg"))
scene = P.Scene(fps=24)
camera = scene.camera
layers = []
for k in range(COUNT):
    far = 200 * (6 / 200) ** (k / (COUNT - 1))
    drawing = P.SVGMobject(files[0 if k == 0 else 1 + (k - 1) % (len(files) - 1)], height=8, page=True)
    layers.append(drawing.at_distance(far))
scene.add(*layers)
camera.aperture = APERTURE
camera.focus = 30
scene.play(camera.animate(run_time=SECONDS, rate_func=P.linear).travel(float(os.environ['AHEAD']) * SECONDS, SPEED * SECONDS))
if __name__ == "__main__":
    P.run(scene)
