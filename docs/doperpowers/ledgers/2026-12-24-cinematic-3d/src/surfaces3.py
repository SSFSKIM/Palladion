"""Pictures for shot 3's metal: perlage (overlapping spots, each turned by a stick) as a height tile of 12 mm, and the engraving made to tile."""
import numpy as np, cv2, sys, os
out = sys.argv[1]; os.makedirs(out, exist_ok=True); rng = np.random.default_rng(5); n = 2048; mm = 12.; px = n / mm; S = 1.55; sp = 1.5
H = np.zeros((n, n), np.float32); order = [(r, c) for r in range(8) for c in range(8)]
for r, c in order + order[:9]:
    cx, cy = (c + (r % 2) * .5) * sp + rng.normal(0, .03), r * sp + rng.normal(0, .03); k = int(S * px) + 2; ix, iy = int(cx * px), int(cy * px); y, x = np.mgrid[-k:k + 1, -k:k + 1]; d = np.hypot(x + ix - cx * px, y + iy - cy * px) / px
    ring = np.convolve(rng.normal(0, 1, 700), np.ones(3) / 3, "same") + .8 * np.convolve(rng.normal(0, 1, 700), np.ones(9) / 9, "same") * 2; h = np.interp(d, np.linspace(0, S * 1.1, 700), ring) * .055 + .5 + .25 * (d / S) ** 2; m = np.clip((S - d) * px, 0, 1)
    X, Y = (x + ix) % n, (y + iy) % n; H[Y, X] = H[Y, X] * (1 - m) + h * m
cv2.imwrite(os.path.join(out, "perlage.png"), (np.clip(H, 0, 1) * 65535).astype(np.uint16))
if len(sys.argv) > 2:
    e = cv2.imread(sys.argv[2], 0).astype(np.float32) / 255; e = cv2.resize(e, (2048, 2048), interpolation=cv2.INTER_CUBIC); w = 160; t = np.linspace(0, 1, w)[None]          # cross-fade the borders so that it repeats
    e = np.concatenate([e[:, :w] * t + e[:, -w:] * (1 - t), e[:, w:-w]], 1); t = t.T; e = np.concatenate([e[:w] * t + e[-w:] * (1 - t), e[w:-w]], 0); e = cv2.GaussianBlur(e, (0, 0), 1.2); cv2.imwrite(os.path.join(out, "engrave.png"), (np.clip(e, 0, 1) * 65535).astype(np.uint16))
