"""HDR10 clips and sRGB sheets of the looks, from real light.

    python clips.py DIR SCENE [WORKERS [choice]]        DIR/clips/SCENE*.mp4; with `choice` only the first question's

Light is DIR/light/film/SCENE-NNNN.npy (lamps_light.py), or the engine's six partial pictures DIR/raw/SCENE-*.rgba (the patch
beside this file): the scene's radiance in 16 bits of log2, the ink over it, the drawn light of the 3D pass and the scene's
share of the pixel. The composite is the engine's: ink over the shown light in sRGB-encoded values, carried on above white.
"""
import json
import subprocess
import sys
from functools import lru_cache
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import alternatives
from looks import PEAK, TO_2020, WHITE_NITS, linear, pq, show, srgb

W, H, FPS, COUNT = 1920, 1080, 30, 120
DIR = Path(sys.argv[1])
SCENES = {  # the left edge of the 960 columns that the side by side shows; a title in graphics white
    'classroom': dict(crop=60), 'diorama': dict(crop=820), 'street': dict(crop=520), 's4_gearbox': dict(crop=60, title='4.5 turns in,\n1 turn out')}
WAYS = {
    'today': ('sRGB film, as on an ordinary screen', lambda x: show('film', x, 1.0)),
    'film': ('film on PQ', lambda x: show('film', x)),
    'vivid': ('vivid on PQ', lambda x: show('vivid', x)),
    'soft': ('soft on PQ', lambda x: show('soft', x)),
    'vivid-today': ('sRGB vivid', lambda x: show('vivid', x, 1.0)),
    'soft-today': ('sRGB soft', lambda x: show('soft', x, 1.0)),
    'steady': ('film on PQ, only lights open', lambda x: alternatives.steady('film', x)),
    'pale': ('film on PQ, lights as pale as today', lambda x: alternatives.pale('film', x)),
}


def part(scene, name, k):
    a = np.fromfile(DIR / f'raw/{scene}-{name}.rgba', np.uint8, W * H * 4, offset=k * W * H * 4)
    return a.reshape(H, W, 4)[..., :3].astype(np.float64)


class Frame:
    """The light of a frame, and what the composite needs beside it."""

    def __init__(self, scene, k):
        file = DIR / f'light/film/{scene}-{k:04d}.npy'
        title = SCENES[scene].get('title')
        self.ink = title is not None
        if file.exists():
            self.light, self.share, self.drawn = np.load(file).astype(np.float64), 1.0, 0.0
        else:
            code = part(scene, 'radianceHigh', k) * 256 + part(scene, 'radianceLow', k)
            self.light = np.where(code > 0, 2.0 ** (code / 65535 * 32 - 16), 0)
            self.share, self.drawn = part(scene, 'sceneShare', k) / 255, linear(part(scene, 'drawnLight', k) / 255)
            self.over, self.alpha, self.ink = part(scene, 'inkColour', k) / 255, part(scene, 'inkAlpha', k) / 255, True
        if title:
            im = Image.new('L', (W, H), 0)
            ImageDraw.Draw(im).multiline_text((60, 330), title, 255, font=ImageFont.load_default(72), spacing=22)
            self.over = self.alpha = np.asarray(im, np.float64)[..., None] / 255

    def picture(self, way):
        """Working-space light, 1 at graphics white."""
        y = self.drawn + self.share * WAYS[way][1](self.light)
        return linear(self.over + (1 - self.alpha) * srgb(y)) if self.ink else y


@lru_cache(None)
def label(text, size=30):
    font = ImageFont.load_default(size)
    x0, y0, x1, y1 = font.getbbox(text)
    im = Image.new('L', (x1 + 28, y1 + 22), 0)
    ImageDraw.Draw(im).text((14, 8), text, 255, font=font)
    return np.asarray(im, np.float64)[..., None] / 255


def labelled(y, text, x=36, at=None):
    """Graphics white on a darkened plate, blended as ink is."""
    a = label(text)
    h, w = a.shape[:2]
    at = H - h - 36 if at is None else at
    y = y.copy()
    under = srgb(y[at:at + h, x:x + w])
    y[at:at + h, x:x + w] = linear(a + (1 - a) * np.minimum(under, 1) * .35)
    return y


def beside(a, b, scene, names):
    """The same 960 columns of two pictures at full size, with a thin black line between."""
    c = SCENES[scene]['crop']
    y = np.concatenate([labelled(a[:, c:c + W // 2], names[0]), labelled(b[:, c:c + W // 2], names[1])], 1)
    y[:, W // 2 - 2:W // 2 + 2] = 0
    return y


def planes(y):
    """10-bit limited Y'CbCr of BT.2100 PQ, 4:2:0 with chroma at the top left, and the frame's largest and mean light in nits."""
    nits = np.clip(y @ TO_2020.T, 0, None) * WHITE_NITS
    top = nits.max(-1)
    e = pq(np.minimum(nits, 1000))
    luma = e @ (.2627, .6780, .0593)
    out = [64 + 876 * luma]
    for c, d in ((e[..., 2], 1.8814), (e[..., 0], 1.4746)):
        q = np.pad((c - luma) / d, 1, 'edge')
        q = (q[:, :-2] + 2 * q[:, 1:-1] + q[:, 2:])[:, ::2] / 4
        out.append(512 + 896 * (q[:-2] + 2 * q[1:-1] + q[2:])[::2] / 4)
    return b''.join(np.clip(np.floor(p + .5), 4, 1019).astype('<u2').tobytes() for p in out), float(top.max()), float(top.mean())


def cuts(scene, only=len(sys.argv) > 4):
    """Every clip: its name and its sections, each a way or a pair of ways."""
    out = {} if only else {scene: [('today', 'film'), 'today', 'film'], f'{scene}-looks': ['film', 'vivid', 'soft']}
    if scene in ('diorama', 'classroom'):
        out[f'choice-1-white-{scene}'] = [('film', 'steady'), 'film', 'steady']
    if scene == 'street' and not only:
        out['choice-2-colour-street'] = [('film', 'pale'), 'film', 'pale']
    return out


def draw(job):
    scene, k = job
    f, made, said = Frame(scene, k), {}, {}
    for name, sections in cuts(scene).items():
        for s in sections:
            tag = s if isinstance(s, str) else '+'.join(s)
            if tag in said:
                continue
            for w in ([s] if isinstance(s, str) else s):
                if w not in made:
                    made[w] = f.picture(w)
            y = labelled(made[s], WAYS[s][0]) if isinstance(s, str) else beside(made[s[0]], made[s[1]], scene, [WAYS[w][0] for w in s])
            data, top, mean = planes(y)
            (DIR / f'work/{scene}-{tag}-{k:04d}.yuv').write_bytes(data)
            said[tag] = (top, mean)
    return said


def encode(ffmpeg, name, files, most, mean):
    # What the engine's PQ files say: P3-D65 mastering display of 1,000 nits; here with the light measured.
    x265 = ('hdr10=1:repeat-headers=1:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:range=limited:chromaloc=2:'
            'master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1):'
            f'max-cll={round(most)},{round(mean)}:pools=8:log-level=error')
    p = subprocess.Popen([ffmpeg, '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'yuv420p10le', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
                          '-c:v', 'libx265', '-preset', 'medium', '-crf', '12', '-profile:v', 'main10', '-x265-params', x265, '-tag:v', 'hvc1',
                          '-color_primaries', 'bt2020', '-color_trc', 'smpte2084', '-colorspace', 'bt2020nc', '-color_range', 'tv',
                          '-chroma_sample_location', 'topleft', '-movflags', '+faststart+write_colr', str(DIR / f'clips/{name}.mp4')], stdin=subprocess.PIPE)
    for f in files:
        p.stdin.write(f.read_bytes())
    p.stdin.close()
    if p.wait():
        raise SystemExit(f'{name}: ffmpeg failed')


if __name__ == '__main__':
    import imageio_ffmpeg
    scene, workers = sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 10
    for d in ('work', 'clips'):
        (DIR / d).mkdir(exist_ok=True)
    with Pool(workers) as pool:
        said = pool.map(draw, [(scene, k) for k in range(COUNT)], 1)
    rows = {}
    for name, sections in cuts(scene).items():
        tags = [s if isinstance(s, str) else '+'.join(s) for s in sections]
        most, mean = (max(q[t][i] for q in said for t in tags) for i in (0, 1))
        encode(imageio_ffmpeg.get_ffmpeg_exe(), name, [DIR / f'work/{scene}-{t}-{k:04d}.yuv' for t in tags for k in range(COUNT)], most, mean)
        rows[name] = {t: dict(most=round(max(q[t][0] for q in said)), mean_brightest_frame=round(max(q[t][1] for q in said), 1)) for t in tags}
        print(name, json.dumps(rows[name]), flush=True)
    for f in (DIR / 'work').glob(f'{scene}-*.yuv'):
        f.unlink()
