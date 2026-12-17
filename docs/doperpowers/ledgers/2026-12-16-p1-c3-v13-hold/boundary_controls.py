"""CE 0.20.1, boundary execution §5.3. From the repo root run with -I -B,
one case per process in CASES order; stdout is boundary_controls.jsonl.
Requires tests/parity/generators/_lifecycle.py at a58054942.
Use updater_calls.py's call, state and frozen-write format. The phase
'after' is post-cleanup and post-update, never another drawn frame.
"""

import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path("tests/parity/generators").resolve()))
import updater_calls as u  # noqa: E402
import _lifecycle as L  # noqa: E402
from manim import AnimationGroup, Dot, Indicate, RIGHT, Wait  # noqa: E402

assert u.manim.__version__ == "0.20.1"
u.FPS = 10
L.install(lambda: (u.R["frames"], u.R["item"], len(u.R["calls"])))


def stateful(name):
    k = 0

    def write(m, _):
        nonlocal k
        k += 1
        m.set_x(.1 * k)
        return m.get_x()

    return u.counting(name, write, takes_dt=False)


def second_attachment(sc):
    """test_bake_faithful: two distinct counters; only the latter is repeated."""
    d = u.original("d", Dot())
    d.add_updater(stateful("initial"))
    count = stateful("count")
    sc.add(d)
    u.watch({"d": d})
    u.item(sc, "wait", .2)
    d.add_updater(count)
    d.add_updater(count, call_updater=True)
    d.clear_updaters()
    d.add_updater(count)
    u.item(sc, "wait", .2)


def later_copy(sc):
    """test_bake_holds: the hold first, then a suspender whose copies run."""
    d = u.original("d", Dot())
    d.n = 0

    def step(m, dt):
        m.n += 1
        m.shift(RIGHT * (m.n / 100 + dt))
        return m.get_x()

    d.add_updater(u.counting("step", step))
    sc.add(d)
    u.watch({"d": d})
    u.item(sc, "play", .5, AnimationGroup(Wait(.5), group=d))
    u.item(sc, "play", 1, Indicate(d))


def unheld(sc):
    """test_bake_holds: release_parity_floor_step[0] without the group."""
    x = u.original("x", Dot())
    y = u.original("y", Dot((-2, -1, 0)))

    def step(m, dt):
        m.shift(RIGHT * dt)
        return m.get_x()

    x.add_updater(u.counting("step", step))
    sc.add(x, y)
    u.watch({"x": x, "y": y})
    u.item(sc, "wait", 1)
    u.item(sc, "wait", 1)


CASES = {fn.__name__: fn for fn in (second_attachment, later_copy, unheld)}


if __name__ == "__main__":
    name, = sys.argv[1:]
    L.reset()
    row = u.run(CASES[name], {})
    L.check()
    row["events"] = L.columns()
    assert "other" not in row["calls"]["place"] + row["calls"]["role"]
    print(json.dumps({"name": name, "fps": u.FPS, "columns": u.COLUMNS, **row}, allow_nan=False))
