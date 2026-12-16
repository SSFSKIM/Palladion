"""Regenerate the four-pair program survey; never infer counts from pixel footage."""
import csv
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from novel import packages, check


def measure(root, name, info):
    original, edit = packages(root, name, info)
    keys = {"cold": original, "revision": edit}
    with (root / ("field-" + name + ".log")).open() as log:
        for phase, stream in keys.items():
            for i, key in enumerate(stream):
                check(next(log).split() == ["K", phase, str(i), key], (name, phase, i))
            row = next(log).split()
            check(row[0] == phase and int(row[1]) == len(stream), name)
            yield row
        check(not log.read(), name)


def main(root):
    p = Path(__file__).resolve().parent
    with (p / "description_inputs.tsv").open() as file:
        inputs = {r["shot"]: r for r in csv.DictReader(file, delimiter="\t")}
    cols = "positions hits misses paths calls outputs raw folded joint made raw_nonleaf folded_nonleaf joint_nonleaf made_nonleaf raw_special joint_special made_special guards blocks runs changed changed_folded changed_made changed_special changed_made_special discovery edges outputs_seen live peak".split()
    print("shot", "phase", *cols, sep="\t")
    for name in ("standing_wave", "tetrahedron", "physics", "camera_pixels"):
        for phase, *values in measure(root, name, inputs[name]):
            v = dict(zip(cols, map(int, values), strict=True))
            check(0 <= v["live"] <= v["peak"] <= 4194304, name)
            check(v["runs"] <= v["blocks"] and v["changed"] <= v["calls"], name)
            for suffix in ("", "_nonleaf"):
                check(v["made"+suffix] <= v["folded"+suffix] <= v["raw"+suffix], name)
                check(v["joint"+suffix] <= v["folded"+suffix], name)
            check(v["changed_made"] <= v["changed_folded"] <= v["folded"], name)
            check(v["made_special"] <= v["raw_special"], name)
            print(name, phase, *values, sep="\t")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
