"""Per pair: the first painting; the second one brought onto it by the match; how sure; and the other way round."""
import sys, numpy as np, cv2
from shots import *
from PIL import Image
rows = []
box = tuple(map(int, sys.argv[2].split(",")))
for pr in sys.argv[3:]:
    a, c = pr.split(":"); z = np.load(f"{ROOT}/match/{a}__{c}.npz"); A, C = (np.asarray(Image.open(f"{ROOT}/comp/{n}.png").convert("RGB")) for n in (a, c)); row = []
    for s, o, k in ((A, C, "AB"), (C, A, "BA")):
        m = cv2.resize(z[k].transpose(1, 2, 0), (1536, 864), interpolation=cv2.INTER_LINEAR); w = cv2.remap(o, m[..., 0], m[..., 1], cv2.INTER_LINEAR); u = cv2.resize(z["sure" + k].astype(np.float32), (1536, 864))
        row += [s, w, np.repeat((np.clip(u, 0, 1) * 255).astype(np.uint8)[..., None], 3, 2)]
    rows.append(np.hstack([cv2.resize(x[box[1]:box[3], box[0]:box[2]], (330, round(330 * (box[3] - box[1]) / (box[2] - box[0]))), interpolation=cv2.INTER_AREA) for x in row]))
Image.fromarray(np.vstack(rows)).save(sys.argv[1], quality=88)
