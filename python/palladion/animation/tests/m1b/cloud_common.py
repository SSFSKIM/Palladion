"""The S09-like electron cloud (C3 V5, M1b): one definition of its state and step, shared by the SDK scene
(`cloud_sdk.py`) and the pinned release's (`tests/parity/generators/m1b_cloud.py`), so the two sides run the
same arithmetic.

A tube's cloud of N pooled dots. Its dt-updater reads two trackers the timeline animates, brightness `b` and
frequency `f`: emission accrues at `b * max(0, f - F0)` electrons a second; each emitted dot leaves the cathode
at x = X0 with speed `SPEED * (f - F0)` and is parked (opacity 0, back at the cathode) when it passes X1. The
state is a numpy array per dot (x, active) and an accumulator: a recurrence that reads animated values, which
is what BAKE_ANIMATED_READ refused before M1b. Nothing is made or removed: the pool is made before the timeline.
"""

N = 12
X0, X1, Y0, DY = -3.0, 3.0, 0.0, 0.25
F0, SPEED = 0.5, 1.5
FPS = 10
# the timeline, in seconds: wait, brightness up, frequency up, wait (the waits are non-static: a dt-updater is on)
WAIT1, RAMP_B, RAMP_F, WAIT2 = 1.0, 2.0, 2.0, 1.5
B0, B1, F_START, F_END = 0.0, 3.0, 0.5, 2.0


def new_state():
    import numpy as np

    return {"x": np.full(N, X0), "on": np.zeros(N, dtype=bool), "acc": 0.0, "next": 0}


def step(state, b: float, f: float, dt: float):
    """One call: returns the per-dot (x, y, opacity) after it. `b` and `f` are numbers (the bake serves them)."""
    over = max(0.0, f - F0)
    state["acc"] += b * over * dt
    while state["acc"] >= 1.0:
        state["acc"] -= 1.0
        i = state["next"]
        state["next"] = (i + 1) % N
        state["x"][i] = X0
        state["on"][i] = True
    v = SPEED * over
    for i in range(N):
        if state["on"][i]:
            state["x"][i] += v * dt
            if state["x"][i] > X1:
                state["on"][i] = False
                state["x"][i] = X0
    return [(float(state["x"][i]), Y0 + DY * (i - (N - 1) / 2), 1.0 if state["on"][i] else 0.0) for i in range(N)]
