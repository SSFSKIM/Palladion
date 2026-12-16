"""Validate the instrumented miss streams against the full archived novelty run."""
import csv
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from novel import packages, check


def rows(path):
    with path.open() as f:
        return list(csv.DictReader(f, delimiter="\t"))


def measure(root, name, info, archive):
    original, edit = packages(root, name, info)
    arms = ("total", "recent", "bounded", "compulsory")
    with (root / ("piece-" + name + ".log")).open() as log:
        header = next(log).split()
        for phase, side, stream in (("cold", "seed", original), ("revision", "edit", edit)):
            for i, key in enumerate(stream):
                check(next(log).split() == ["K", side, str(i), key], (name, side, i))
            def control(policy, stage):
                key = (name, phase, policy, stage)
                data = dict(zip(header, next(log).split(), strict=True))
                check({"name": name, **data} == archive[key], key)
                return data
            reference = control("direct", "stroke")
            control("direct", "flat")
            for arm in arms:
                tag, job, bank, *vals = next(log).split()
                check((tag, job, bank) == ("C", phase, arm), (name, phase, arm))
                calls, points, curves, probes, passed, complete = map(int, vals)
                check(calls == int(reference[arm + "_calls"]) and
                      points == int(reference[arm + "_units"]), (name, phase, arm))
                check(0 <= complete <= min(passed, calls) and
                      passed <= probes <= curves, (name, phase, arm))
                yield (name, phase, arm, *vals)
            control("unique", "stroke")
            control("unique", "flat")
        check(not log.read(), name)


def main(root):
    p = Path(__file__).resolve().parent
    inputs = {r["shot"]: r for r in rows(p / "description_inputs.tsv")}
    archive = {(r["name"], r["phase"], r["policy"], r["stage"]): r for r in rows(p / "novel.tsv")}
    data = []
    for name in ("standing_wave", "tetrahedron", "physics", "camera_pixels"):
        data.extend(measure(root, name, inputs[name], archive))
    print("shot\tphase\tarm\tstrokes\tpoints\tcurves\tprobes\tpassed\tcomplete")
    for row in data:
        print(*row, sep="\t")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
