"""C3 AD13's step stage, C1's property 3 (b): `clips` trackers stepped over `frames` frames, each
step reading through a chain of `plan` untracked trackers a tweened rate, among `unrelated`
tweened trackers that nothing reads. With --no-steps the same scene without the step clips (the
build's other stages alone). Writes <out>/<name>.wire.

    python3 step_clip.py <out> <name> --clips 16 --frames 3000 --plan 32 --unrelated 0 [--no-steps]
"""

from __future__ import annotations

import argparse

from palladion.core import Scene, Tracker


def scene(clips: int, frames: int, plan: int, unrelated: int, steps: bool = True) -> Scene:
    s = Scene(fps=60)
    b = s.beat(frames / 60.0)
    s.timeline = b
    rate = Tracker(key="rate")
    rate.tween("value", to=(1.0, 0.0), during=b)
    nodes = [rate]
    for c in range(clips):
        last = rate
        for k in range(plan - 1):  # the chain: plan steps with the rate's
            t = Tracker(key=f"chain{c}_{k}")
            t.value = (last.read("value") + 1.0, 0.0)
            nodes.append(t)
            last = t
        x = Tracker(key=f"x{c}")
        if steps:
            x.step("value", lambda st, last=last: (st.value[0] + last.read("value") * st.dt, st.value[1]), during=b)
        nodes.append(x)
    for k in range(unrelated):
        u = Tracker(key=f"u{k}")
        u.tween("value", to=(float(k), 0.0), during=b)
        nodes.append(u)
    s.add(*nodes)
    return s


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("name")
    ap.add_argument("--clips", type=int, default=1)
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--plan", type=int, default=1)
    ap.add_argument("--unrelated", type=int, default=0)
    ap.add_argument("--no-steps", action="store_true")
    a = ap.parse_args()
    scene(a.clips, a.frames, a.plan, a.unrelated, not a.no_steps).write_wire(f"{a.out}/{a.name}.wire")


if __name__ == "__main__":
    main()
