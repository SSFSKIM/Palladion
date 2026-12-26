"""Shot 3's two cut surfaces as pictures an engine reads: <s3 folder> <out>. Heights become normal pictures (bump of Blender: depth in mm over a tile in mm), v up."""
import cv2, sys, os, numpy as np
s3, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True)
def load(f): a = cv2.imread(os.path.join(s3, f), cv2.IMREAD_UNCHANGED).astype(np.float32); a = a if a.ndim == 2 else a[..., 0]; return a / (65535 if a.max() > 255 else 255)
def normals(h, depth, tile, name):
    px = h.shape[1] / tile; dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / 2 * px * depth; dv = -(np.roll(h, -1, 0) - np.roll(h, 1, 0)) / 2 * px * depth
    n = np.stack([-dx, -dv, np.ones_like(h)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True); cv2.imwrite(os.path.join(out, name), ((n * .5 + .5) * 255 + .5).astype(np.uint8)[..., ::-1])
normals(load("perlage.png"), .035, 12., "perlage_normal.png")
e = load("engrave.png"); normals(e, .11, 26., "gilt_normal.png")                 # the cut goes down where the picture is dark
k = .75 * (1 - e)[..., None]; c = np.array([.93, .66, .30]) * (1 - k) + np.array([.10, .045, .015]) * k; c = np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055); cv2.imwrite(os.path.join(out, "gilt_color.png"), (c * 255 + .5).astype(np.uint8)[..., ::-1])
