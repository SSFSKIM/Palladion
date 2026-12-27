"""Small picture sums, here (pillow) or on the build machine (ffmpeg)."""
import numpy as np, pathlib, subprocess, struct, sys
try: from PIL import Image
except ImportError: Image = None
D = pathlib.Path(__file__).resolve().parents[1]; P = D/"pictures"
OUT = pathlib.Path(sys.argv[sys.argv.index("--out")+1]) if "--out" in sys.argv else None     # what a run on the build machine brings back
def read(path, mode="RGB"):
    """A picture's 8-bit numbers."""
    path = str(path)
    if Image: return np.asarray(Image.open(path).convert(mode))
    w, h = map(int, subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height", "-of", "csv=p=0", path], text=True).strip().split(",")[:2])
    f, n = {"RGB": ("rgb24", 3), "RGBA": ("rgba", 4), "L": ("gray", 1)}[mode]
    raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", f, "-"])
    a = np.frombuffer(raw, np.uint8).reshape(h, w, n); return a[..., 0] if n == 1 else a
def write(path, a):
    path = pathlib.Path(path)
    if OUT and D in path.parents and OUT not in path.parents: path = OUT/path.relative_to(D)
    path.parent.mkdir(parents=True, exist_ok=True)
    if a.dtype != np.uint8: a = u8(a)
    a = np.ascontiguousarray(a)
    if Image: Image.fromarray(a).save(path, compress_level=4); return
    f = {2: "gray", 3: "rgb24", 4: "rgba"}[a.ndim if a.ndim == 2 else a.shape[2]]
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", f, "-s", f"{a.shape[1]}x{a.shape[0]}", "-i", "-", "-compression_level", "3", str(path)], input=a.tobytes(), check=True)
def u8(a): return (np.clip(a, 0, 1)*255+.5).astype(np.uint8)
def load(n, mode="RGB"): return read(P/f"{n}.png", mode).astype(np.float32)/255
def save(n, a): write(P/f"{n}.png", a)
def ramp(x, a, b): t = np.clip((x-a)/(b-a), 0, 1); return t*t*(3-2*t)
def lin(v): return np.where(v < .04045, v/12.92, ((v+.055)/1.055)**2.4)
def enc(v): v = np.maximum(v, 0); return np.where(v < .0031308, v*12.92, 1.055*v**(1/2.4)-.055)
def atlas(ims, cols, out):
    h, w = ims[0].shape[:2]; rows = -(-len(ims)//cols)
    s = np.zeros((rows*h, cols*w, ims[0].shape[2]), np.uint8)
    for i, im in enumerate(ims): s[i//cols*h:i//cols*h+h, i % cols*w:i % cols*w+w] = im
    write(D/"art"/out, s); print(out, s.shape)
Y, X = np.mgrid[0:864, 0:1536].astype(np.float32)
def look(names, out="/tmp/lil/k.png", cols=2, w=1000):
    ims = [Image.open(n if "/" in n else P/f"{n}.png").convert("RGB") for n in names]
    h = round(w*ims[0].height/ims[0].width); rows = -(-len(ims)//cols)
    s = Image.new("RGB", (w*cols, h*rows))
    for i, im in enumerate(ims): s.paste(im.resize((w, h), Image.LANCZOS), (w*(i % cols), h*(i//cols)))
    s.save(out)
