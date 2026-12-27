"""The two trials: which painting is reached when, as the film has them, and how a figure goes on between them."""
import json, os, numpy as np
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WIPE = [(0, "s_rag"), (.45, "i_rag_w1"), (.533, "s_w1"), (.783, "i_w1_w2"), (.894, "s_w2"), (1.005, "i_w2_w3"), (1.116, "s_w3"), (1.583, "i_w1_w2"), (1.694, "s_w1"), (1.883, "i_w1_w2"), (2.008, "s_w2"),
        (2.133, "i_w2_w3"), (2.258, "s_w3"), (2.866, "i_w3_w4"), (2.95, "s_w4"), (3.55, "i_w4_w5"), (3.661, "s_w5"), (3.772, "i_w5_see"), (3.883, "s_see")]
A = 1 / 11
GIRL = [(k * A, n) for k, n in enumerate("g_w1 j_w1_b g_w1b j_b_c g_w1c j_c_2 g_w2 j_2_2b g_w2b j_2b_k g_kneel".split())] + [(1.14 + k * A, n) for k, n in enumerate("j_k_pl g_plunge j_pl_pl2 g_pl2".split())]
SHOTS = dict(wipe=(WIPE, 4.4), girl=(GIRL, 1.9))
def keys(shot, inbetweens=True):
    k, end = SHOTS[shot]
    return [x for x in k if inbetweens or x[1][:2] not in ("i_", "j_")], end
def load(n): return np.asarray(Image.open(f"{ROOT}/src/{n}.png").convert("RGB"), np.float32) / 255
def beats(shot, inbetweens=True, step=.125):
    """(time, painting): where a painting is held for longer than a step there are two of it, when it is reached and when it is left."""
    k, end = keys(shot, inbetweens); out = []
    for i, (t, n) in enumerate(k):
        out.append((t, n)); nxt = k[i + 1][0] if i + 1 < len(k) else end
        if nxt - t > 1.45 * step or i + 1 == len(k): out.append((nxt - (step if i + 1 < len(k) else 0), n))
    return out
