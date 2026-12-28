"""The landscape's drawings under a camera that moves a little, eased, and rests, over and over. CUTS=1: each time another set of them."""
import glob, os
import palladion as P
files = sorted(glob.glob(os.environ["ART"] + "/[0-9]*.svg"))
cuts = os.environ.get("CUTS") == "1"
scene = P.Scene(fps=24)
camera = scene.camera
def landscape(s):
    return [P.SVGMobject(files[0 if k == 0 else 1 + (k - 1 + 3 * s) % (len(files) - 1)], height=8, page=True).at_distance(200 * (8 / 200) ** (k / 11) * (1 + .03 * s) + 1.5 * s) for k in range(12)]
layers = landscape(0)
scene.add(*layers)
camera.aperture = .02
camera.focus = 30
for s in range(6):
    if cuts and s:
        scene.remove(*layers)
        layers = landscape(s)
        scene.add(*layers)
    scene.wait(.4)
    scene.play(camera.animate(run_time=.7).travel(.6, .8 * (-1) ** s))
if __name__ == "__main__": P.run(scene)
