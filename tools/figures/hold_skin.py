"""Holds `palladion.figures.skins` against Blender: python3 hold_skin.py rain.rig.json rain.skin.npz poses.json points.npz"""
import json
import sys
import time

import numpy as np

from palladion.figures import bones as rig_eval
from palladion.figures import skins as skin_eval


def nearest(A, B, cell=.004):
    """For each of A the nearest of B, by cells."""
    where, out = {}, np.zeros(len(A), int)
    for i, k in enumerate(map(tuple, np.floor(B / cell).astype(int))):
        where.setdefault(k, []).append(i)
    for i, (a, k) in enumerate(zip(A, np.floor(A / cell).astype(int))):
        near = [j for d in np.ndindex(3, 3, 3) for j in where.get((k[0] + d[0] - 1, k[1] + d[1] - 1, k[2] + d[2] - 1), ())]
        out[i] = near[int(((B[near] - a) ** 2).sum(1).argmin())] if near else 0
    return out


def main(rig, skin, poses, truth, *only):
    R, poses, B = rig_eval.Rig(json.load(open(rig))), json.load(open(poses)), dict(np.load(truth))
    at = sorted({int(k.split("/")[0]) for k in B if k[0].isdigit()})
    said = {k: np.array([poses[i][k] for i in at], float) for k in poses[at[0]]}
    t0 = time.time()
    S, K = R(said, len(at)), skin_eval.Skins(dict(np.load(skin)), R)
    for name in K.meshes:
        if only and not any(o in name for o in only):
            continue
        for stage in ("skin", "cage", "end"):
            P, Q = K.points(name, S, stage), np.stack([B[f"{i}/{stage}/{name}"] for i in at])
            if P.shape != Q.shape:
                print(f"{name:26s} {stage}: {P.shape} here, {Q.shape} there")
                continue
            if stage == "end" or np.abs(P - Q).max() > .001:  # another order of the same points, found at one moment and kept
                P = P[:, nearest(Q[0], P[0])]
            e = np.linalg.norm(P - Q, axis=2) * 1000
            print(f"{name:26s} {stage}: median {np.median(e):.4f} mm, 99.9 % {np.percentile(e, 99.9):.4f}, largest {e.max():.4f} at point {e.max(0).argmax()} in {at[e.max(1).argmax()]}; joints {len(K.meshes[name].joints)}")
    print(f"{time.time() - t0:.1f} s for {len(at)} moments")


main(*sys.argv[1:])
