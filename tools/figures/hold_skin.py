"""Holds `skin_eval.py` against Blender: python3 hold_skin.py rain.rig.json rain.skin.npz poses.json points.npz"""
import json
import sys
import time

import numpy as np

import rig_eval
import skin_eval


def main(rig, skin, poses, truth, *only):
    R, poses, B = rig_eval.Rig(json.load(open(rig))), json.load(open(poses)), dict(np.load(truth))
    at = sorted({int(k.split("/")[0]) for k in B if k[0].isdigit()})
    said = {k: np.array([poses[i][k] for i in at], float) for k in poses[at[0]]}
    t0 = time.time()
    S, K = R(said, len(at)), skin_eval.Skins(skin, R)
    for name in K.meshes:
        if only and name not in only:
            continue
        for stage in ("skin", "cage"):
            P, Q = K.points(name, S, stage), np.stack([B[f"{i}/{stage}/{name}"] for i in at])
            if P.shape != Q.shape:
                print(f"{name:26s} {stage}: {P.shape} here, {Q.shape} there")
                continue
            e = np.linalg.norm(P - Q, axis=2) * 1000
            print(f"{name:26s} {stage}: median {np.median(e):.4f} mm, 99.9 % {np.percentile(e, 99.9):.4f}, largest {e.max():.4f} at point {e.max(0).argmax()} in {at[e.max(1).argmax()]}; joints {len(K.meshes[name].joints)}")
    print(f"{time.time() - t0:.1f} s for {len(at)} moments")


main(*sys.argv[1:])
