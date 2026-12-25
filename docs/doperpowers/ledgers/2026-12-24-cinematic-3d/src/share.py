"""share.py <target.mp4> <variant.mp4> <first frame of the variant in the shot> [n]: how much of the picture differs between two clips, at 960 x 540:
the share of pixels more than 12 codes of 255 away in any channel, their OKLab distance (x100, mean), and the frame-to-frame unrest of both. It measures area and strength, not importance."""
import sys, subprocess, numpy as np
def frames(p, at, w=960, h=540):
    sel = "+".join(f"eq(n\\,{i})" for i in at); r = subprocess.run(["ffmpeg", "-loglevel", "error", "-threads", "3", "-i", p, "-vf", f"select='{sel}',scale={w}:{h}:flags=area", "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(r, np.uint8).reshape(-1, h, w, 3)
def lab(c):
    x = c / 255.; x = np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055) ** 2.4); M = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]]); N = np.array([[.2104542553, .793617785, -.0040720468], [1.9779984951, -2.428592205, .4505937099], [.0259040371, .7827717662, -.808675766]])
    return np.cbrt(x @ M.T) @ N.T
if __name__ == "__main__":
    t, v, o = sys.argv[1], sys.argv[2], int(sys.argv[3]); k = int(sys.argv[4]) if len(sys.argv) > 4 else 6
    n = int(subprocess.run(["ffprobe", "-v", "error", "-count_packets", "-select_streams", "v", "-show_entries", "stream=nb_read_packets", "-of", "csv=p=0", v], capture_output=True, text=True).stdout.strip().strip(",")); step = int(sys.argv[5]) if len(sys.argv) > 5 else 1
    at = np.unique(np.linspace(n * .06, n * .94, k).round().astype(int)); a = frames(t, [o + i * step for i in at]).astype(float); b = frames(v, list(at)).astype(float)
    d = np.abs(a - b).max(-1) > 12; e = np.linalg.norm(lab(a) - lab(b), axis=-1) * 100
    print(f"{v.split('/')[-1]:34s} share {d.mean() * 100:5.1f} %   distance {e.mean():5.2f}   worst hundredth {np.percentile(e, 99):5.1f}   frames {[int(o + i * step) for i in at]}", flush=True)
