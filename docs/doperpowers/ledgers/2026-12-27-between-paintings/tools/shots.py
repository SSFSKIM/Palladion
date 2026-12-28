"""The two trials: which painting is reached when, as the film has them, and how a figure goes on between them."""
import json, os, numpy as np
from PIL import Image
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WIPE = [(0, "s_rag"), (.45, "i_rag_w1"), (.533, "s_w1"), (.783, "i_w1_w2"), (.894, "s_w2"), (1.005, "i_w2_w3"), (1.116, "s_w3"), (1.583, "i_w1_w2"), (1.694, "s_w1"), (1.883, "i_w1_w2"), (2.008, "s_w2"),
        (2.133, "i_w2_w3"), (2.258, "s_w3"), (2.866, "i_w3_w4"), (2.95, "s_w4"), (3.55, "i_w4_w5"), (3.661, "s_w5"), (3.772, "i_w5_see"), (3.883, "s_see")]
A = 1 / 11
GIRL = [(k * A, n) for k, n in enumerate("g_w1 j_w1_b g_w1b j_b_c g_w1c j_c_2 g_w2 j_2_2b g_w2b j_2b_k g_kneel".split())] + [(1.14 + k * A, n) for k, n in enumerate("j_k_pl g_plunge j_pl_pl2 g_pl2".split())]
def more(row, *new):
    """The row with drawings put in: (after which, name, how far to the next)."""
    row = list(row); old = {m for _, m in row}
    for a, n, u in new: i = [m for _, m in row].index(a); j = next(k for k in range(i + 1, len(row)) if row[k][1] in old); row = sorted(row + [(row[i][0] + u * (row[j][0] - row[i][0]), n)])
    return row
GIRL2 = more(GIRL, ("j_w1_b", "q_1b", .5), ("g_w1b", "q_2b", .55)); GIRL3 = more(GIRL, ("j_w1_b", "q_1b", .5), ("g_w1b", "q_pb", .36), ("g_w1b", "q_2b", .68))
even = lambda names: ([(.17 * k, n) for k, n in enumerate(names)], .17 * len(names))  # every way once, for pictures from the middle of them
SHOTS = dict(wipefew=even("s_rag i_rag_w1 s_w1 i_w1_w2 s_w2 i_w2_w3 s_w3 i_w3_w4 s_w4 i_w4_w5 s_w5 i_w5_see s_see".split()), girlfew=even([n for _, n in GIRL3]), wipe=(WIPE, 4.4), girl=(GIRL, 1.9), girl2=(GIRL2, 1.9), girl3=(GIRL3, 1.9))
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
