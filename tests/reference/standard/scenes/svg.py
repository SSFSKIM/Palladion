"""One imported picture, still: the file that $SVG names."""
import os

import palladion as P

scene = P.Scene()
scene.add(P.SVGMobject(os.path.expanduser(os.environ["SVG"]), height=8))
scene.wait(1)
P.run(scene)
