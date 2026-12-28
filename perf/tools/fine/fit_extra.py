"""Check high-count visibility separately, and repeated structure over seeds."""

import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from fit import rebuild
from fit_batch import names, records, truth
from fit_io import Record
from fit_split import (
    blocks,
    code,
    combine,
    components,
    guides,
    predict,
    score,
    transport,
)


def run(args):
    root, name, n = args
    folder = records(root, name)
    ref = Record(next(folder.glob(f"{name}-ref-*.told")))
    answer, noise = truth(root, name, ref)
    assert noise is not None
    print(name, "reference", np.round(np.sqrt(np.quantile(blocks(noise), [0.99, 0.999])), 3), flush=True)
    first = {}
    for seed in ["s1", "s2"]:
        trial = Record(folder / f"{name}-{seed}-{n}.told")
        p = trial.p

        def show(label, x, t=trial):
            image = t.look(x)
            err = code(image) - code(answer)
            if seed == "s1":
                first[label] = err
            else:
                # The paired product contains the reference noise as well.
                repeat = np.mean(err * first[label] - noise**2)
                var = np.mean((err - first[label]) ** 2) / 2
                print(name, n, "repeated", label, round(float(repeat), 3), round(float(var), 3), flush=True)
            print(name, seed, n, label, *[round(float(k), 3) for k in score(image, answer, noise, n)], flush=True)

        show("raw", p.full)
        parts = predict(p, guides(p))
        show("split", rebuild(p, "quiet", sum(parts)))
        show("quarters", combine(p, parts, 0.25))
        show("no-filter", combine(p, components(p)[1:], 1))
        carried = transport(parts, p, ref.p)
        show("carry-ref", combine(ref.p, carried), ref)
        show("pure-base", rebuild(ref.p, "quiet", sum(carried)), ref)
        if n < 64:
            base = Record(folder / f"{name}-{'s2' if seed == 's1' else 's1'}-64.told")
            show("carry64", rebuild(base.p, "quiet", sum(transport(parts, p, base.p))), base)
            del base
        # Independent, high count lamp visibility.
        _, a, b = carried
        show("known-lit", rebuild(ref.p, "shaded", a + b), ref)
        # How much would disappear with perfect knowledge of the continuations?
        _, a, b = transport(components(ref.p)[1:], ref.p, p)
        show("known-rest", rebuild(p, "shaded", a + b))


if __name__ == "__main__":
    root, ns = sys.argv[1:]
    with ProcessPoolExecutor(2) as pool:
        list(pool.map(run, [(Path(root), name, int(n)) for n in ns.split(",") for name in names]))
