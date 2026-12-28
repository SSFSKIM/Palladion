"""tools/eng.sh "py tools/come.py" (on the build machine; needs opencv): plates/hands_come.mov, the film's last picture.
In the bought clip `hands-return` the hands slide and settle until its seventh second, and it is too short for the last words. So its wheel is begun
faster and slows down, and near its end it goes over into the opening's clip, `hands-leave`, in which the same hands lie still from the first second
to the fifth. At the join the hands of both pictures are drawn at the same place while the one fades into the other. 60 pictures a second."""
import os, subprocess
import cv2
import numpy as np
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
W, H, LAP, LONG = 1920, 1080, .5, 12.                      # seconds
FAST, SLOW, A, B = 1.4, .85, 3.8, 4.8                      # its pace until A and from B
def come(t):
    """The second of `hands-return` that is seen after t."""
    e = min(max(t - A, 0), B - A)
    return FAST*min(t, A) + FAST*e - (FAST - SLOW)*e*e/2/(B - A) + SLOW*max(t - B, 0)
JOIN, IN, OUT = 5.92, .8, 5.15

def clip(name):
    b = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-i", f"plates/{name}.mp4", "-vf", "scale=in_color_matrix=bt709:in_range=tv,format=rgb24", "-f", "rawvideo", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(b, "u1").reshape(-1, H, W, 3)
at = lambda c, t: c[min(int(t*30 + 1e-6), len(c) - 1)]

PALE = 185
def skin(a):
    """Hands and sleeves: paler than the clay, above the wheel, beside the pot's middle."""
    s = cv2.GaussianBlur(cv2.cvtColor(a, cv2.COLOR_RGB2HSV)[..., 1], (0, 0), 4).astype("f4")
    m = np.zeros((H, W), "f4")
    for x, limit in ((slice(0, 900), 168), (slice(960, W), PALE)): m[:, x] = np.clip((limit - s[:, x])/14, 0, 1)
    m[:300] = 0; m[820:] = 0
    return m

Y, X = np.mgrid[:H, :W].astype("f4")
def moved(a, f):
    return cv2.remap(a, X + f[..., 0], Y + f[..., 1], cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE).astype("f4")

def between(a, b):
    """For each place of a, how far it lies away in b: found on the hands, and carried on softly from there."""
    g = [cv2.GaussianBlur(cv2.cvtColor(x, cv2.COLOR_RGB2GRAY), (0, 0), 2) for x in (a, b)]
    q = skin(a); f = np.zeros((H, W, 2), "f4")
    for x in (slice(0, 900), slice(960, W)):               # each hand as a whole first
        small = lambda v: cv2.resize(v[300:820, x], None, fx=.25, fy=.25, interpolation=cv2.INTER_AREA).astype("f4")
        u, v, w = small(g[0]), small(g[1]), small(q); best = None
        for dy in range(-8, 9):
            for dx in range(-8, 9):
                e = (np.abs(np.roll(v, (-dy, -dx), (0, 1)) - u)*w)[8:-8, 8:-8].mean()
                if best is None or e < best[0]: best = (e, dx*4, dy*4)
        f[:, x] = best[1:]
    d = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM); d.setFinestScale(1)
    f = d.calc(*g, f)
    f = np.dstack([cv2.medianBlur(f[..., i].astype("f4"), 5) for i in (0, 1)])
    k = lambda x: cv2.GaussianBlur(x, (0, 0), 9)
    return k(f*q[..., None])/(k(q) + 1e-3)[..., None]*np.clip(k(q)*2, 0, 1)[..., None]

def over(a, b, t):
    t = t*t*(3 - 2*t); f, g = between(a, b), between(b, a)
    return np.clip(moved(a, -f*t)*(1 - t) + moved(b, -g*(1 - t))*t, 0, 255).astype("u1")

if __name__ == "__main__":
    back, leave = clip("back1"), clip("leave1")
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", "60", "-i", "-", "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p", "-c:v", "libx264",
                          "-crf", "12", "-preset", "medium", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv", "plates/hands_come.mov"], stdin=subprocess.PIPE)
    for i in range(int(LONG*60)):
        t = i/60
        one, two = lambda: at(back, come(t)), lambda: at(leave, min(IN + SLOW*(t - JOIN), OUT))
        p.stdin.write((one() if t < JOIN else over(one(), two(), (t - JOIN)/LAP) if t < JOIN + LAP else two()).tobytes())
    p.stdin.close(); p.wait(); print("at the words", come(4.9), "at the join", come(JOIN), come(JOIN + LAP), "the rest ends at", JOIN + (OUT - IN)/SLOW)
    for n, x in (("one", at(back, come(JOIN + .25))), ("two", at(leave, IN + .2))): cv2.imwrite(f"plates/mask_{n}.jpg", np.hstack([cv2.cvtColor(x, cv2.COLOR_RGB2BGR), np.dstack([skin(x)*255]*3).astype("u1")])[250:850])
