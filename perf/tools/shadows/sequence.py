"""sequence.py SCENE WAYS FRAMES [BLUR] [--boxes x,y ...]: the scene moving, every way beside the exact answer. Numbers by frame, and videos.
A box is the corner of a 640 by 510 cut; the first six ways, exact first, stand together in one video a box."""
import json, subprocess, time
from study import *
from PIL import Image, ImageDraw, ImageFont
import imageio_ffmpeg

LABEL = dict(exact='Exact: 512 rays', A='A: one map, filter', At='A, turned per pixel', B='B: 1 ray, wide filter', C='C: 4 rays, small filter', E16='D: 16 maps', E32='D: 32 maps', E64='D: 64 maps', K4='D: 64 maps, 4 reads a pixel', K44='D: 16 maps, 4 reads a pixel', J1='D: 16 maps, 1 read', I1='1 ray, points shared 4 x 4', I2='2 rays, points shared 4 x 4', M4='4 rays, points shared, 16 where alone', I4='4 rays, points shared 4 x 4', Q4='4 rays shared, 16 where alone', Q2='2 rays shared, 16 where alone', again='Exact, other rays', L64s='Mac: 64 kept maps, 4 reads', L16='Mac: 16 kept maps, 4 reads', Z4='L4: 4 rays shared, 16 where alone', Z2='2 rays shared, 16 where alone', Z2r='2 rays, second view reuses')


class Film:
    def __init__(s, p, w, h, fps=60):
        s.p = subprocess.Popen([imageio_ffmpeg.get_ffmpeg_exe(), '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb48le', '-s', f'{w}x{h}', '-r', str(fps), '-i', '-', '-c:v', 'libx265', '-x265-params', 'log-level=error', '-preset', 'veryfast', '-crf', '15', '-pix_fmt', 'yuv420p10le', '-tag:v', 'hvc1', '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'iec61966-2-1', p], stdin=subprocess.PIPE)
    def add(s, a): s.p.stdin.write((np.clip(a, 0, 1) * 65535 + .5).astype('<u2').tobytes())
    def end(s): s.p.stdin.close(); s.p.wait()


def label(text, w=640, h=30):
    im = Image.new('RGB', (w, h), (18, 19, 24)); ImageDraw.Draw(im).text((8, 6), text, (235, 235, 235), font=ImageFont.load_default(size=17)); return np.asarray(im, np.float32) / 255


if __name__ == '__main__':
    a = sys.argv; boxes = [(*map(int, x.split(',')), 1)[:3] for x in a[a.index('--boxes') + 1:]] if '--boxes' in a else []; name, ways, n = a[1], [WAYS[k] for k in a[2].split(',')], int(a[3]); blur = 'blur' in a; tag = name[:2] + ('-' + name.split('@')[1] if '@' in name else '') + ('-blur' if blur else ''); full = os.environ.get('FULL', 'Z4').split(',')
    S = Study(name); os.makedirs(f'{ROOT}/film', exist_ok=True); order = ['exact'] + [W.name for W in ways]; prev = None; rows = []; t0 = time.time()
    films = {f'{tag}-cut{i + 1}': Film(f'{ROOT}/film/{tag}-cut{i + 1}.mp4', 1920, 1080) for i in range(len(boxes))}; whole = {k: Film(f'{ROOT}/film/{tag}-{k}.mp4', 1920, 1080) for k in full if k in order}; lab = [label(LABEL.get(k, k)) for k in order[:6]]
    cmp_ = S.tex(FM.rgba32_float); old = {k: S.tex(FM.rgba16_float) for k in order}; oldP = S.tex(FM.rgba32_float)
    for f in range(n):
        t = f / 60; S.picture(t, ways, 1 / 120 if blur else 0, spp=512, amb=128, raw=True, views=(2, 6) if blur else None); pics = {k: S.fin[k].to_numpy()[..., :3].astype(np.float32) for k in order[:6] + [k for k in whole if k not in order[:6]]}; c = S.camnow; ty = math.tan(c[4] / 2); w = c if prev is None else prev; v4 = lambda v, q=0.: [*map(float, v), float(q)]
        row = dict(frame=f)
        for k in order[1:]:
            e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=S.fin[k], curR=S.fin['exact'], prevC=old[k], prevR=old['exact'], prevP=oldP, lin=S.lin, was=v4(w[0]), wrx=v4(w[1], ty * S.w / S.h), wry=v4(w[2], ty), wrz=v4(w[3]), outA=cmp_, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle(); m = cmp_.to_numpy(); q0 = os.environ.get('BOX'); m = m if not q0 else (lambda x, y, u, v: m[y:y + v, x:x + u])(*map(int, q0.split(','))); d = m[..., 0]; row[k] = dict(mean=float(d.mean()) * 100, p99=float(np.quantile(d[::2, ::2], .99)) * 100)
            if prev is not None: z = m[..., 1][m[..., 2] > 0]; row[k].update(move=float(z.mean()) * 100, move99=float(np.quantile(z[::4], .99)) * 100, move999=float(np.quantile(z[::2], .999)) * 100, moved=float((z > .02).mean()) * 100)
        e = S.d.create_command_encoder(); [e.copy_texture(old[k], 0, 0, [0, 0, 0], S.fin[k], 0, 0, [0, 0, 0]) for k in order]; e.copy_texture(oldP, 0, 0, [0, 0, 0], S.tP, 0, 0, [0, 0, 0]); S.submit(e); prev = c; rows.append(row)
        for i, (x, y, z) in enumerate(boxes):  # x, y and how many times enlarged
            G = np.zeros((1080, 1920, 3), np.float32) + .07
            for q, k in enumerate(order[:6]): u, v = q % 3 * 640, q // 3 * 540; G[v:v + 30, u:u + 640] = lab[q]; G[v + 30:v + 540, u:u + 638] = pics[k][y:y + 510 // z + 1, x:x + 638 // z + 1].repeat(z, 0).repeat(z, 1)[:510, :638]
            films[f'{tag}-cut{i + 1}'].add(G)
        for k in whole: whole[k].add(pics[k])
        if f % 60 == 0: print(f, f'{time.time() - t0:.0f} s', flush=True)
    [x.end() for x in [*films.values(), *whole.values()]]; json.dump(rows, open(f'{ROOT}/film/{tag}.json', 'w'))
    print(f'{name} {n} frames{" blurred" if blur else ""}: OKLab x 100, mean over frames | error mean, 99th | what moves in the error between frames, on still surfaces: mean, 99th, 99.9th, % of pixels by more than 2, worst frame of the 99.9th')
    for k in order[1:]: g = lambda q: np.mean([r[k][q] for r in rows if q in r[k]]); print(f'  {k:6} {g("mean"):.3f} {g("p99"):.2f} | {g("move"):.3f} {g("move99"):.2f} {g("move999"):.2f} {g("moved"):.3f} {max(r[k].get("move999", 0) for r in rows):.1f}', flush=True)
