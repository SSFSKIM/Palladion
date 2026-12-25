"""film.py SCENE WAYS FRAMES [WxH] [spp] [from]: a way's film and the exact one, frame by frame, and how much the way's error moves.
Each frame is written when it is done; a turn does as many as it can and the next goes on."""
import sys, time
from ways import *
n, W = sys.argv[1], sys.argv[2].split(','); nf = int(sys.argv[3]); w, h = map(int, (sys.argv[4] if len(sys.argv) > 4 else '960x540').split('x')); spp = int(sys.argv[5]) if len(sys.argv) > 5 else 256; t0 = float(sys.argv[6]) if len(sys.argv) > 6 else 0.; D = f'{ROOT}/film/{n.replace("@", "-")}-{w}{env("TAG", "")}'; os.makedirs(D, exist_ok=True); T0 = time.time()
todo = [(i, y) for i in range(nf) for y in W + ['exact'] if not os.path.exists(f'{D}/{y.replace(":", "")}-{i:03d}.npy')]
if todo:
    s = Ways(n, w, h); b = s.BUILD_T if s.BUILD_T >= 0 else t0; s.frame(b); s.build(); s.frame(b); s.rows()
    for i in sorted({i for i, _ in todo}):
        if time.time() - T0 > env('PATIENCE', 80.): print(f'{n}: frame {i} of {nf}, more next time', flush=True); sys.exit(3)
        s.see(t0 + i / s.S.fps); np.save(f'{D}/mask-{i:03d}.npy', s.mask())
        for y in W + ['exact']:
            p = f'{D}/{y.replace(":", "")}-{i:03d}.npy'
            if os.path.exists(p): continue
            if y == 'exact': s.truth(spp, per=4); a = s.picture()  # the same walks' seeds in every frame: what differs between frames is the light
            else: s.way(y); a = s.picture(s.f['sB'])
            np.save(p, a.astype(np.float16))
get = lambda y, i: np.load(f'{D}/{y.replace(":", "")}-{i:03d}.npy').astype(np.float32); E = {y: [] for y in W}; M = {y: [] for y in W + ['exact']}; last = {}
for i in range(nf):
    x = blurred(get('exact', i), 4); m = np.load(f'{D}/mask-{i:03d}.npy'); m = m & last.get('m', m)
    for y in W:
        d = oklab(blurred(get(y, i), 4)) - oklab(x); E[y].append(100 * np.linalg.norm(d, axis=-1)[m].mean())
        if y in last: q = 100 * np.linalg.norm(d - last[y], axis=-1)[m]; M[y].append((q.mean(), np.percentile(q, 99), np.percentile(q, 99.9)))
        last[y] = d
    q = oklab(x)
    if 'x' in last: z = 100 * np.linalg.norm(q - last['x'], axis=-1)[m]; M['exact'].append((z.mean(), np.percentile(z, 99), np.percentile(z, 99.9)))
    last['x'] = q; last['m'] = np.load(f'{D}/mask-{i:03d}.npy')
for y in W: print(f'{n} {y:8s} over 9 px: error mean {np.mean(E[y]):.3f} worst frame {np.max(E[y]):.3f} (frame {int(np.argmax(E[y]))}) | from frame to frame the error moves by mean {np.mean([m[0] for m in M[y]]):.3f}, 99th {np.mean([m[1] for m in M[y]]):.3f}, worst frame 99.9th {np.max([m[2] for m in M[y]]):.2f}')
print(f'{n} the exact light itself moves by mean {np.mean([m[0] for m in M["exact"]]):.3f}, 99th {np.mean([m[1] for m in M["exact"]]):.3f}')
import subprocess, glob; ff = (glob.glob(os.path.expanduser('~/.local/share/palladion-deps/linux-x86_64/*/bin/ffmpeg')) + glob.glob(os.path.expanduser('~/.local/share/palladion-deps/linux-x86_64/*/*/bin/ffmpeg')) + ['ffmpeg'])[0]
p = subprocess.Popen([ff, '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{w * (len(W) + 1)}x{h}', '-r', '24', '-i', '-', '-c:v', 'libx264', '-crf', '14', '-pix_fmt', 'yuv420p', f'{OUT}/{n.replace("@", "-")}{env("TAG", "")}.mp4'], stdin=subprocess.PIPE)
for i in range(nf): p.stdin.write((np.clip(np.concatenate([get(y, i) for y in W + ['exact']], 1), 0, 1) * 255 + .5).astype(np.uint8).tobytes())
p.stdin.close(); p.wait(); print('film', W + ['exact'])
