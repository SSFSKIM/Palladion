"""What the study's float pictures show, and how far two pictures are apart: rms in steps of 255 of the shown picture, over
all pixels and channels, as the edges study has it (spikes/3d-edges), and over the tiles of a kind.

    look.py FRAME... [--sizes 1920x1080] [--png NAME,...] [--crop x,y,w,h,zoom]    in the study's directory (EDGE: its root)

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
    return np.select([k.sum(2) == 0, k[..., 1] & ~k[..., 2] & ~k[..., 0], k[..., 0] & ~k[..., 1] & ~k[..., 2], k[..., 0] & k[..., 2]], [0, 1, 2, 3], 4)


def rms(d): return float(np.sqrt((d.astype(np.float64) ** 2).mean())) if d.size else 0.


def crop(x, c):
    a, b, w, h, z = c
    v = np.rint(np.clip(x[b:b + h, a:a + w], 0, 255)).astype(np.uint8)
    return v.repeat(z, 0).repeat(z, 1)


if __name__ == '__main__':
    args = sys.argv[1:]
    opt = lambda k, d: args.pop(args.index(k) + 1) if k in args else d
    size = opt('--sizes', '1920x1080'); png = [p for p in opt('--png', '').split(',') if p]; box = opt('--crop', '')
    args = [a for a in args if not a.startswith('--')]
    w, h = map(int, size.split('x'))
    for frame in args:
        truth = load(frame, 'truth', w, h); kind = kinds(frame, w, h)
        print(f'{frame} {size}  tiles: ' + ', '.join(f'{n} {100 * (kind == k).mean():.1f}%' for k, n in enumerate(('still', 'one motion', 'both views', 'glass', 'one with glass')) if (kind == k).any()))
        names = sorted({os.path.basename(p).split('.', 3)[3].rsplit('.', 1)[0] for p in glob.glob(f'{ROOT}/out/{frame}.{w}.*.f*')} - {'truth'})
        rows = [n for n in ('8', '8v') if os.path.exists(f'{ROOT}/engine/{frame}.{w}.{n}')] + names
        both = kind == 2
        for n in rows:
            x = load(frame, n, w, h); d = x - truth
            print(f'  {n:18s} whole {rms(d):7.3f}  still {rms(d[kind == 0]):7.3f}  one motion {rms(d[kind == 1]):7.3f}  both views {rms(d[both]):7.3f}  over 16 there {100 * (np.abs(d[both]).max(-1) > 16).mean() if both.any() else 0:6.2f}%')
            if n in png and box: Image.fromarray(crop(x, list(map(int, box.split(','))))).save(f'{ROOT}/out/{frame}.{w}.{n}.png')
        if box: Image.fromarray(crop(truth, list(map(int, box.split(','))))).save(f'{ROOT}/out/{frame}.{w}.truth.png')
