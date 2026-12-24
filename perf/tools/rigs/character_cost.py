"""What one full character costs on today's core, written with nothing but what the core has: joints are trackers
that follow expressions, rigid parts read them, bent parts are paths of expressions, springs are step clips.

    tools/env python3 perf/tools/rigs/character_cost.py --pld-ir PLD_IR --pld-scene PLD_SCENE --out DIR
        [--seconds 20] [--fps 60] [--rigid 200] [--bent 40] [--springs 30] [--characters 1]

Prints the time of each stage: the script, the wire, the package's build and the description of every frame."""
from __future__ import annotations

import argparse
import json
import math
import subprocess
import time
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import ExprPath, Group, Scene, Tracker
from palladion.core import Path as Shape
from palladion.ir import schema_fb as fb

V = fb.PathVerb
FREE = .6


def with_(node, **props):
    for name, v in props.items():
        setattr(node, name, v)
    return node


def blob(n, rx, ry, rng):
    """A closed smooth shape of n cubics: (verbs, points)."""
    a = np.linspace(0, 2 * math.pi, n, endpoint=False)
    r = 1 + .12 * np.sin(3 * a + rng.uniform(0, 6))
    p = np.stack([rx * r * np.cos(a), ry * r * np.sin(a)], -1)
    t = (np.roll(p, -1, 0) - np.roll(p, 1, 0)) / 6
    pts = [p[0]]
    for i in range(n):
        j = (i + 1) % n
        pts += [p[i] + t[i], p[j] - t[j], p[j]]
    return [V.MoveTo] + [V.CubicTo] * n + [V.Close], np.array(pts)


def character(scene, whole, k, args, rng):
    root = Group(key=f"character{k}")
    beats, angles, springs = whole
    J, W, last = [], [], []
    for j in range(args.joints):  # ten chains of four, from the root
        head = j % 4 == 0
        a = Tracker(key=f"a{k}.{j}")
        for i, b in enumerate(beats):
            a.tween("value", to=(.6 * math.sin(1.7 * i + j + k), 0.0), during=b, rate=lambda u: u * u * (3 - 2 * u))
        turn = a.read("value")
        if len(springs) < args.springs * (k + 1) and not head:  # it follows its own angle and its parent's
            s = Tracker(key=f"s{k}.{j}")
            w, z = 2 * math.pi * 2, .3
            target = turn + .3 * last[-1]

            def step(st, target=target):
                x, v = st.value
                for _ in range(4):
                    h = st.dt / 4
                    v = (v + h * w * w * (target - x)) / (1 + 2 * z * w * h)
                    x = x + h * v
                return x, v

            s.step("value", step, during=scene.timeline)
            springs.append(s)
            turn = s.read("value")
        last.append(turn)
        base = (3.0 * k + .5 * (j // 4), 0.0) if head else (J[-1].read("value"), J[-1].read("value", 1))
        way = turn if head else W[-1].read("value") + turn
        ww = with_(Tracker(key=f"w{k}.{j}"), value=(way, 0.0))
        p = with_(Tracker(key=f"p{k}.{j}"), value=(base[0] + .5 * X.cos(ww.read("value")), base[1] + .5 * X.sin(ww.read("value"))))
        W.append(ww), J.append(p)
        root.add(a, ww, p)
        if springs and springs[-1].key == f"s{k}.{j}":
            root.add(springs[-1])
    for i in range(args.rigid):
        j = int(rng.integers(len(J)))
        verbs, pts = blob(args.curves, .2, .15, rng)
        root.add(with_(Shape(verbs, pts, key=f"r{k}.{i}"), translation=(J[j].read("value"), J[j].read("value", 1), 0.0),
                       angle=W[j].read("value"), fill_color=tuple(rng.uniform(0, 1, 3)), fill_opacity=1.0))
    for i in range(args.bent):
        c = 4 * int(rng.integers(len(J) // 4))
        q = [(J[c + m].read("value"), J[c + m].read("value", 1)) for m in range(3)]
        verbs, pts = blob(args.bent_curves, .5, .16, rng)
        h = .15
        d = [[(b[0] - a[0]) / .5, (b[1] - a[1]) / .5] for a, b in zip(q, q[1:])]
        cross = d[0][0] * d[1][1] - d[0][1] * d[1][0]
        out = []
        for x, y in pts:
            s = x  # along the limb, 0 at its middle joint
            if abs(s) >= h:
                a = d[0] if s < 0 else d[1]
                out.append((q[1][0] + s * a[0] - y * a[1], q[1][1] + s * a[1] + y * a[0]))
                continue
            v = (s + h) / (2 * h)
            w, dw, iw = v * v * (3 - 2 * v), 6 * v * (1 - v) / (2 * h), v ** 3 - v ** 4 / 2
            g = [(1 - w) * d[0][m] + w * d[1][m] for m in (0, 1)]
            m = X.sqrt(g[0] * g[0] + g[1] * g[1]) + 1e-9
            kap = dw * cross / (m * m * m)
            u = y * kap
            y1 = X.where(u > FREE, (1 - (1 - FREE) * X.exp((FREE - u) / (1 - FREE))) / kap, y)
            px = [q[1][e] - h * d[0][e] + 2 * h * ((v - iw) * d[0][e] + iw * d[1][e]) for e in (0, 1)]
            out.append((px[0] - y1 * g[1] / m, px[1] + y1 * g[0] / m))
        root.add(with_(ExprPath(verbs, out, key=f"b{k}.{i}"), fill_color=tuple(rng.uniform(0, 1, 3)), fill_opacity=1.0))
    scene.add(root)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True), ap.add_argument("--pld-scene", required=True), ap.add_argument("--out", type=Path, required=True)
    for name, v in dict(seconds=20, fps=60, joints=40, rigid=200, curves=16, bent=40, bent_curves=40, springs=30, characters=1).items():
        ap.add_argument("--" + name.replace("_", "-"), type=int, default=v)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    rng, clock, T = np.random.default_rng(3), time.perf_counter, {}
    t = clock()
    scene = Scene(fps=args.fps)
    beats = [scene.beat(1.0, label=f"b{i}") for i in range(args.seconds)]
    scene.timeline = scene.seq(*beats)
    springs = []
    for k in range(args.characters):
        character(scene, (beats, None, springs), k, args, rng)
    T["script"] = clock() - t
    t = clock()
    wire = scene.to_wire()
    T["wire"] = clock() - t
    (args.out / "c.wire").write_bytes(wire)
    t = clock()
    r = subprocess.run([args.pld_ir, "build", str(args.out / "c.wire"), "-o", str(args.out / "c.pldn")], capture_output=True, text=True)
    T["build"] = clock() - t
    if r.returncode:
        raise SystemExit(r.stderr[:3000])
    T["wire_mb"], T["pldn_mb"] = len(wire) / 1e6, (args.out / "c.pldn").stat().st_size / 1e6
    print(json.dumps({k: round(v, 3) for k, v in T.items()}))
    r = subprocess.run([args.pld_scene, "cost", str(args.out / "c.pldn")], capture_output=True, text=True)
    print((r.stdout + r.stderr)[:6000])


if __name__ == "__main__":
    main()
