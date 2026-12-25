"""develop.py W H OUT NAME...: films of scene light, OUT/NAME/FRAME.f32 (float3 a pixel, exposed), through the engine's look: OUT/NAME+shown/FRAME.f32, encoded. Also the look itself, for denoise.py."""
import os, sys
from pathlib import Path
import numpy as np
curve = np.array([float(l) for l in open(os.environ.get("LOOK", "src/agx_film_contrast.spi1d")) if l.strip()[:1].isdigit() or l.strip()[:1] == "-"], np.float32)
M = lambda *r: np.array(r, np.float32)
to2020 = M([.627403895934699, .3292830383778838, .043313065687417183], [.069097289358232, .9195403950754588, .011362315566309173], [.016391438875150224, .08801330787722578, .8955952532476239])
inset = M([.856627153315983, .0951212405381588, .0482516061458583], [.137318972929847, .761241990602591, .101439036467562], [.11189821299995, .0767994186031903, .811302368396859])
satur = M([1.141732, -.128736, -.012996], [-.038268, 1.051264, -.012996], [-.038268, -.128736, 1.167004])
outset = M([1.1271005818144368, -.11060664309660323, -.016493938717834573], [-.1413297634984383, 1.157823702216272, -.016493938717834257], [-.14132976349843826, -.11060664309660294, 1.2519364065950405])
to709 = M([1.660491002108435, -.5876411387885496, -.07284986331988487], [-.12455047452159075, 1.1328998971259603, -.008349422604369515], [-.018150763354905303, -.10057889800800739, 1.118729661362913])
def film(c):
    c = np.maximum(c@to2020.T, 0)@inset.T; c = np.clip((np.log2(np.maximum(c, 1e-10))+12.969008)/16.499999, 0, 1); y = np.interp(c, np.linspace(0, 1, len(curve)), curve).astype(np.float32)
    return np.maximum(y@satur.T@outset.T, 0)**2.2@to709.T
enc = lambda c: np.where(np.clip(c, 0, 1) <= .0031308, 12.92*np.clip(c, 0, 1), 1.055*np.maximum(np.clip(c, 0, 1), 1e-9)**(1/2.4)-.055)
if __name__ == "__main__":
    w, h, out = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3])
    for name in sys.argv[4:]:
        to = out/f"{name}+shown"; to.mkdir(exist_ok=True)
        for p in sorted((out/name).glob("*.f32")): enc(film(np.fromfile(p, np.float32).reshape(h, w, 3))).astype(np.float32).tofile(to/p.name)
