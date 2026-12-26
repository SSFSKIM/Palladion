"""Holds `rig_eval.py` against what Blender made of the same poses: python3 hold_rig.py rain.rig.json poses.json truth.npz"""
import json
import sys
import time

import numpy as np

from palladion.figures import bones as rig_eval


def main(rig, poses, truth):
    data, poses, B = json.load(open(rig)), json.load(open(poses)), dict(np.load(truth, allow_pickle=True))
    R, t0 = rig_eval.Rig(data), time.time()
    n, said = len(poses), {}
    for i, p in enumerate(poses):
        for at, v in p.items():
            b, what = at.split("|", 1)
            if at not in said:
                d = R.bones[b]
                rest = d["props"][what[5:]] if what.startswith("prop:") else d[{"rotation_euler": "euler", "rotation_quaternion": "quaternion"}.get(what, what)]
                said[at] = np.tile(np.array(rest, float), (n, 1) if np.ndim(rest) else n)
            said[at][i] = v
    S, names = R(said, n), [str(x) for x in B["names"]]
    M, refused = np.full((n, len(names), 4, 4), np.nan), {}
    for j, b in enumerate(names):
        try:
            M[:, j] = S.matrix(b)
        except (ValueError, KeyError) as e:
            refused.setdefault(str(e)[:150], []).append(b)
            S._busy.clear()
    print(f"{time.time() - t0:.2f} s for {n} poses of {len(names)} bones")
    for e, bs in refused.items():
        print("REFUSED", len(bs), e, bs[:3])
    truth_ = B["matrices"].astype(float)
    off = np.linalg.norm(M[..., :3, 3] - truth_[..., :3, 3], axis=2)
    turn = np.abs(M[..., :3, :3] - truth_[..., :3, :3]).max((2, 3))
    rank = lambda b: 0 if (p := R.bones[b]["parent"]) is None else 1 + rank(p)  # noqa: E731
    for title, e, bar in (("place, mm", off * 1000, .01), ("axes", turn, 1e-3)):
        w = np.nan_to_num(e, nan=0)
        print(f"{title}: median {np.nanmedian(e):.2g}, 99.9 % {np.nanpercentile(e, 99.9):.3g}, largest {np.nanmax(e):.3g}; bones over {bar}: {(w.max(0) > bar).sum()}, poses {(w.max(1) > bar).sum()}")
    bad = np.nan_to_num(np.maximum(off * 1000 / .01, turn / 1e-3), nan=0)
    # Those whose own sources are right: where an error begins.
    wrong = {names[j] for j in np.nonzero(bad.max(0) > 1)[0]}
    first = []
    for b in wrong:
        d = R.bones[b]
        near = {d["parent"], *(t[0] for k in d["constraints"] if not k["mute"] for t in k["targets"])}
        if not near & wrong:
            first.append(b)
    for b in sorted(first, key=lambda b: -bad[:, names.index(b)].max())[:25]:
        j = names.index(b)
        i = int(bad[:, j].argmax())
        print("BEGINS", b, f"pose {i}", f"{off[i, j] * 1000:.4g} mm", f"axes {turn[i, j]:.3g}", [(k["type"], k["name"]) for k in R.bones[b]["constraints"] if not k["mute"]], R.bones[b]["inherit_scale"], "poses", int((bad[:, j] > 1).sum()))
    if "pieces" in B:
        at, worst = 0, []
        for b in map(str, B["curved"]):
            m = R.bones[b]["curved"]["segments"] + 1
            try:
                e = np.abs(S.pieces(b) - B["pieces"][:, at:at + m]).max((1, 2, 3))
                worst.append((float(e.max()), b, int(e.argmax())))
            except (ValueError, KeyError) as x:
                worst.append((9., b, str(x)[:80]))
                S._busy.clear()
            at += m
        worst.sort(reverse=True)
        print("pieces of curved bones, largest difference:", worst[:6], "over 1e-3:", sum(w[0] > 1e-3 for w in worst), "of", len(worst))


main(*sys.argv[1:])
