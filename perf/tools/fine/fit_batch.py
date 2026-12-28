"""Run on the five saved frames, never train against their references."""

import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from fit import joint_fit, rebuild
from fit_io import Record
from fit_split import code, guides, score, variants
from fit_split import predict as split

names = ["music_ne-157", "music_ne-250", "music_ne-400", "drawn_and_strange_ne-200", "container_port_ne-700"]


def records(root, name):
    return next(
        d for d in [root / "t", root / "tB", root / "tC", root / "tE", root] if next(d.glob(f"{name}-ref-*.told"), None)
    )


def truth(root, name, ref):
    one = ref.look(ref.p.full)
    f = root / "tD" / f"{name}-s10-4096.told"
    if not f.exists():
        return one, None
    other = Record(f)
    two = other.look(other.p.full)
    return (one + two) / 2, (code(one) - code(two)) / 2


def run(args):
    root, name, seed, n, mode = args
    folder = records(root, name)
    ref = Record(next(folder.glob(f"{name}-ref-*.told")))
    answer, noise = truth(root, name, ref)
    trial = Record(folder / f"{name}-{seed}-{n}.told")
    p = trial.p

    def show(label, estimate, t=trial):
        v = score(t.look(estimate), answer, noise, n)
        assert np.isfinite(v).all()
        print(name, seed, n, label, *[round(float(k), 3) for k in v], flush=True)

    show("raw", p.full)
    show("perfect-indirect", p.shaded + (ref.p.full - ref.p.shaded))
    show("perfect-rest", p.quiet + (ref.p.full - ref.p.quiet))
    if mode == "basis":
        for kind, radii in (("lamp", [2]), ("minimal", [2]), ("shape", [1, 2, 4])):
            for r, y in joint_fit(p, kind, radii, "shaded", 0.001):
                show(f"{kind}{r}", rebuild(p, "shaded", y))
        for label, x in variants(p):
            show(label, x)
    else:
        _, y = next(joint_fit(p, "shape", [1], "shaded", 0.001))
        show("shape1", rebuild(p, "shaded", y))
        s, a, b = split(p, guides(p))
        show("split", rebuild(p, "quiet", s + a + b))
        show("fixed-shadows", rebuild(p, "shaded", a + b))
        show("oracle-looks", rebuild(ref.p, "quiet", s + a + b), ref)
        if n < 64:
            extra = Record(folder / f"{name}-{'s2' if seed == 's1' else 's1'}-64.told")
            show("64-looks", rebuild(extra.p, "quiet", s + a + b), extra)


if __name__ == "__main__":
    root, mode, ns, seeds, workers = sys.argv[1:]
    with ProcessPoolExecutor(int(workers)) as pool:
        list(
            pool.map(
                run,
                [
                    (Path(root), name, seed, int(n), mode)
                    for n in ns.split(",")
                    for seed in seeds.split(",")
                    for name in names
                ],
            )
        )
