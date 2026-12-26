"""Clips and flicker from frames that `trial motion out=DIR` wrote. clips.py DIR NAME[,NAME...] [--ref ref] [--clip OUT.mp4 --crop x,y,w,h --zoom 2] [--bands y0,y1,...]

For each name: how far it is from the reference (rms, in 8-bit codes), the change between neighbouring frames that the reference
doesn't have ("flicker"), and its own change between frames, over the whole picture and in bands of rows."""
import argparse, glob, os
import numpy as np
from PIL import Image, ImageDraw
a = argparse.ArgumentParser(); a.add_argument("dir"); a.add_argument("names"); a.add_argument("--ref", default="ref"); a.add_argument("--clip"); a.add_argument("--crop", default="0,0,1280,720"); a.add_argument("--zoom", type=int, default=1); a.add_argument("--bands", default=""); a.add_argument("--cols", type=int, default=2); a.add_argument("--fps", type=int, default=24)
o = a.parse_args(); names = o.names.split(","); load = lambda n: [np.asarray(Image.open(f).convert("RGB")) for f in sorted(glob.glob(os.path.join(o.dir, n + "-[0-9][0-9][0-9].png")))]
lum = lambda x: (x.astype(np.float32) @ np.array([.2126, .7152, .0722], np.float32)); rms = lambda x: float(np.sqrt((x.astype(np.float64) ** 2).mean())); films = {n: load(n) for n in names}
if o.ref != "none":
    R = [lum(x) for x in load(o.ref)]; H = R[0].shape[0]; ys = [0, H] if not o.bands else [int(y) for y in o.bands.split(",")]; spans = [(0, H)] + (list(zip(ys, ys[1:])) if o.bands else [])
    for n in [o.ref] + names:
        A = R if n == o.ref else [lum(x) for x in films[n]]; k = min(len(A), len(R)); D = [A[i] - R[i] for i in range(k)]
        for y0, y1 in spans:
            f = np.concatenate([np.abs(D[i] - D[i - 1])[y0:y1].ravel() for i in range(1, k)]); print(f"{n:12s} rows {y0:4d}-{y1:4d}: off {rms(np.stack([d[y0:y1] for d in D])):6.2f}  flicker rms {rms(f):6.2f} 99.9% {np.quantile(f, .999):6.1f}  own change {rms(np.stack([(A[i] - A[i-1])[y0:y1] for i in range(1, k)])):6.2f}")
if o.clip:
    import imageio_ffmpeg, subprocess
    x, y, w, h = map(int, o.crop.split(",")); z, c = o.zoom, min(o.cols, len(names)); r = (len(names) + c - 1) // c; W, H = c * w * z, r * h * z; W += W % 2; H += H % 2
    p = subprocess.Popen([imageio_ffmpeg.get_ffmpeg_exe(), "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(o.fps), "-i", "-", "-c:v", "libx264", "-crf", "16", "-pix_fmt", "yuv420p", o.clip], stdin=subprocess.PIPE)
    for i in range(min(len(films[n]) for n in names)):
        im = Image.new("RGB", (W, H))
        for j, n in enumerate(names):
            t = Image.fromarray(films[n][i][y:y + h, x:x + w]).resize((w * z, h * z), Image.NEAREST); ImageDraw.Draw(t).text((6, 5), n, fill=(255, 255, 0), stroke_width=2, stroke_fill=(0, 0, 0)); im.paste(t, ((j % c) * w * z, (j // c) * h * z))
        p.stdin.write(im.tobytes())
    p.stdin.close(); p.wait()
