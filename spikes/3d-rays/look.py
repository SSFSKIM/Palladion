"""What the study's float pictures show, and how far two pictures are apart: rms in steps of 255 of the shown picture, over
all pixels and channels, as the edges study has it (spikes/3d-edges), and over the tiles of a kind.

    look.py FRAME... [--sizes 1920x1080] [--only NAME,...] [--png NAME,...] [--crop x,y,w,h,zoom]    in the study's directory (EDGE: its root)

A picture: `out/FRAME.W.NAME.f16` or `.f32` (pld-rays), or `engine/FRAME.W.NAME` (RGBA8, pld-frame-stages)."""
import glob, os, sys
import numpy as np
import PyOpenColorIO as ocio
from PIL import Image

ROOT = os.path.expanduser(os.environ.get('RAYS', '~/3d-rays'))
AGX = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../cpp/render/frame/colour/agx.ocio')


def codes(v):
    v = np.clip(v, 0, 1)
    return 255 * np.where(v <= .0031308, 12.92 * v, 1.055 * np.power(np.maximum(v, 1e-9), 1 / 2.4) - .055)


_look = None
def film(rgb):
    global _look
    if _look is None:
        cfg = ocio.Config.CreateFromFile(AGX)
        _look = cfg.getProcessor(cfg.getViewTransform('AgX film').getTransform(ocio.VIEWTRANSFORM_DIR_FROM_REFERENCE)).getDefaultCPUProcessor()
    a = np.ascontiguousarray(rgb, np.float32).reshape(-1, 3).copy()
    _look.applyRGB(a)
    return a.reshape(rgb.shape)


def shown(o, l):
    """Display-linear light, and radiance with its share, as codes."""
    a = l[..., 3:4]
    out = o[..., :3].copy()
    lit = a[..., 0] > 0
    if lit.any():
        out[lit] += film(l[..., :3][lit] / a[lit]) * a[lit]
    return codes(out)


def load(frame, name, w, h):
    base = f'{ROOT}/out/{frame}.{w}.{name}'
    if os.path.exists(base + '.f32'):
        x = np.fromfile(base + '.f32', np.float32).reshape(2, h, w, 4)
        n = x[0, :, :, 3:4]
        return shown(x[0] / n, x[1] / n)
    if os.path.exists(base + '.f16'):
        x = np.fromfile(base + '.f16', np.float16).reshape(2, h, w, 4).astype(np.float32)
        return shown(x[0], x[1])
    x = np.fromfile(f'{ROOT}/engine/{frame}.{w}.{name}', np.uint8).reshape(-1, h, w, 4)[0]
    return x[..., :3].astype(np.float32)


def kinds(frame, w, h):
    """0 still, 1 one motion, 2 both views, 3 and 4 the same with glass; a number a pixel, from the engine's painted tiles."""
    k = np.fromfile(f'{ROOT}/engine/{frame}.{w}.kinds', np.uint8).reshape(-1, h, w, 4)[0][..., :3] > 127
    one = 2 if os.environ.get('MOVING') else 1  # MOVING: what has one motion counts with what has several
    return np.select([k.sum(2) == 0, k[..., 1] & ~k[..., 2] & ~k[..., 0], k[..., 0] & ~k[..., 1] & ~k[..., 2], k[..., 0] & k[..., 2]], [0, one, 2, 3], 4)


M1 = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
M2 = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
def oklab(c):
    """Codes to OKLab times 100, where 2 is just visible (the design's floor)."""
    v = np.clip(c, 0, 255) / 255.
    v = np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4)
    return 100 * np.cbrt(v @ M1.T) @ M2.T


def apart(x, truth_lab): return np.sqrt(((oklab(x) - truth_lab) ** 2).sum(-1))


def worst(e): return float(np.percentile(e, 99)) if e.size else 0.


def rms(d): return float(np.sqrt((d.astype(np.float64) ** 2).mean())) if d.size else 0.


def crop(x, c):
    a, b, w, h, z = c
    v = np.rint(np.clip(x[b:b + h, a:a + w], 0, 255)).astype(np.uint8)
    return v.repeat(z, 0).repeat(z, 1)


if __name__ == '__main__':
    args = sys.argv[1:]
    opt = lambda k, d: args.pop(args.index(k) + 1) if k in args else d
    size = opt('--sizes', '1920x1080'); png = [p for p in opt('--png', '').split(',') if p]; box = opt('--crop', ''); only = [p for p in opt('--only', '').split(',') if p]
    args = [a for a in args if not a.startswith('--')]
    w, h = map(int, size.split('x'))
    for frame in args:
        truth = load(frame, 'truth', w, h); kind = kinds(frame, w, h)
        print(f'{frame} {size}  tiles: ' + ', '.join(f'{n} {100 * (kind == k).mean():.1f}%' for k, n in enumerate(('still', 'one motion', 'both views', 'glass', 'one with glass')) if (kind == k).any()))
        names = sorted({os.path.basename(p).split('.', 3)[3].rsplit('.', 1)[0] for p in glob.glob(f'{ROOT}/out/{frame}.{w}.*.f*')} - {'truth'})
        rows = [n for n in ('8', '8v', '1v', '1vr') if os.path.exists(f'{ROOT}/engine/{frame}.{w}.{n}')] + names
        if only: rows = [n for n in only if n in rows]
        both = kind == 2
        lab = oklab(truth)
        rest = load(frame, '8v', w, h) if os.path.exists(f'{ROOT}/engine/{frame}.{w}.8v') else None
        print(f"  {'':12s} {'codes rms':>9s} {'mean':>6s} {'worst 1%':>8s} {'over 2':>7s}  in the tiles that need both views;  whole frame: rms, worst 1%, over 2")
        for n in rows:
            x = load(frame, n, w, h)
            # An arm that draws only those tiles is put into the engine's picture.
            if n not in ('8', '8v', '1v') and not n.startswith(('e4', 'e8', 'w')) and rest is not None: x = np.where(both[..., None], x, rest)
            d = x - truth; e = apart(x, lab); t = e[both]
            print(f'  {n:12s} {rms(d[both]):9.3f} {t.mean() if t.size else 0:6.2f} {worst(t):8.2f} {100 * (t > 2).mean() if t.size else 0:6.2f}%   {rms(d):7.3f} {worst(e):7.2f} {100 * (e > 2).mean():6.2f}%')
            if n in png and box: Image.fromarray(crop(x, list(map(int, box.split(','))))).save(f'{ROOT}/out/{frame}.{w}.{n}.png')
        if box: Image.fromarray(crop(truth, list(map(int, box.split(','))))).save(f'{ROOT}/out/{frame}.{w}.truth.png')
