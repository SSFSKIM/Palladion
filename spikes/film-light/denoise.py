"""denoise.py W H OUT NEW NAME[:AUX]...: Intel's Open Image Denoise (as Blender ships it, on the card) over films written with aux=1 or truths with LINEAR=1: each part of a pixel
(PLACES a side) is a pixel of the picture that is denoised, in linear light; then each is developed and the pixel is their mean. OUT/NAME/*.sum -> OUT/NAME+NEW/*.f32; AUX: the film whose .aux is told.
NEW: hdr, or hdr1 (one part a pixel: the light's mean), ldr (the finished picture). KEEP=1: the .sum stay."""
import ctypes as C, os, sys, time
from pathlib import Path
import numpy as np
L = C.CDLL(os.environ.get("OIDN", "/home/mik145/science/blender-5.2.6-linux-x64/lib/libOpenImageDenoise.so.2"))
P, S = C.c_void_p, C.c_size_t
for n, r, a in (("oidnNewDevice", P, [C.c_int]), ("oidnCommitDevice", None, [P]), ("oidnNewFilter", P, [P, C.c_char_p]), ("oidnNewBuffer", P, [P, S]), ("oidnWriteBuffer", None, [P, S, S, P]), ("oidnReadBuffer", None, [P, S, S, P]),
                ("oidnSetFilterImage", None, [P, C.c_char_p, P, C.c_int, S, S, S, S, S]), ("oidnSetFilterBool", None, [P, C.c_char_p, C.c_bool]), ("oidnCommitFilter", None, [P]), ("oidnExecuteFilter", None, [P]),
                ("oidnGetDeviceError", C.c_int, [P, C.POINTER(C.c_char_p)])):
    f = getattr(L, n); f.restype, f.argtypes = r, a
dev = L.oidnNewDevice(3); L.oidnCommitDevice(dev)
def check():
    m = C.c_char_p()
    if L.oidnGetDeviceError(dev, C.byref(m)): sys.exit(f"denoise.py: {m.value.decode()}")
check()
made = {}
def denoised(colour, albedo, normal, hdr):
    h, w = colour.shape[:2]; key = (w, h, hdr)
    if key not in made:
        bufs = [L.oidnNewBuffer(dev, w*h*12) for _ in range(4)]; fs = []
        for name, i in ((b"albedo", 1), (b"normal", 2)):  # the noise of what it is told goes first
            f = L.oidnNewFilter(dev, b"RT"); L.oidnSetFilterImage(f, name, bufs[i], 3, w, h, 0, 0, 0); L.oidnSetFilterImage(f, b"output", bufs[i], 3, w, h, 0, 0, 0); L.oidnCommitFilter(f); fs.append(f)
        f = L.oidnNewFilter(dev, b"RT")
        for name, i in ((b"color", 0), (b"albedo", 1), (b"normal", 2), (b"output", 3)): L.oidnSetFilterImage(f, name, bufs[i], 3, w, h, 0, 0, 0)
        L.oidnSetFilterBool(f, b"hdr" if hdr else b"srgb", True), L.oidnSetFilterBool(f, b"cleanAux", True), L.oidnCommitFilter(f), check(); made[key] = bufs, fs+[f]
    bufs, fs = made[key]
    for b, x in zip(bufs, (colour, albedo, normal)): x = np.ascontiguousarray(x, np.float32); L.oidnWriteBuffer(b, 0, x.nbytes, x.ctypes.data)
    t = time.perf_counter()
    for f in fs: L.oidnExecuteFilter(f)
    took.append(1e3*(time.perf_counter()-t)); o = np.empty((h, w, 3), np.float32); L.oidnReadBuffer(bufs[3], 0, o.nbytes, o.ctypes.data); check(); return o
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
took = []
w, h, out, new = int(sys.argv[1]), int(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]; n = int(os.environ.get("PLACES", "4"))
for name in sys.argv[5:]:
    name, _, aux = name.partition(":"); to = out/f"{name}+{new}"; to.mkdir(exist_ok=True); took[:] = []
    for p in sorted((out/name).glob("*.sum")):
        s = np.fromfile(p, np.float32).reshape(h, w, n, n, 2, 4); a = np.fromfile(out/(aux or name)/(p.stem+".aux"), np.float32).reshape(h, w, 2, 3)
        n_of = float(os.environ.get("AUXN", "256")) if aux else np.maximum(s[..., 1, 3].sum((2, 3))[..., None], 1); albedo, normal = a[..., 0, :]/n_of, a[..., 1, :]/n_of  # AUXN: the samples of the film AUX
        if new == "ldr":
            o = np.fromfile(out/name/(p.stem+".f32"), np.float32).reshape(h, w, 3); o = denoised(np.clip(o, 0, 1), albedo, normal, False)
        else:
            k = 1 if new == "hdr1" else n
            s = s.sum((2, 3), keepdims=True) if k == 1 else s
            big = s.transpose(0, 2, 1, 3, 4, 5).reshape(h*k, w*k, 2, 4); lit = big[..., 0, 3:]
            light = denoised(big[..., 0, :3]/np.maximum(lit, 1), albedo.repeat(k, 0).repeat(k, 1), normal.repeat(k, 0).repeat(k, 1), True)
            o = big[..., 1, :3]/np.maximum(big[..., 1, 3:], 1)+lit/np.maximum(big[..., 1, 3:], 1)*film(light); o = enc(o.reshape(h, k, w, k, 3).mean((1, 3)))
        o.astype(np.float32).tofile(to/(p.stem+".f32"))
    print(f"{name}+{new}: {len(took)} pictures, {np.median(took):.1f} ms each on the card")
