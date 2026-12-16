"""Validate class-wide spill and lazy local counters against both prior links."""
from pathlib import Path
import csv
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from narrow import check


def read(name):
    with Path(__file__).with_name(name+".tsv").open() as file:
        return list(csv.DictReader(file, delimiter="\t"))


def compare(build):
    costs = read("narrow")
    sites = {(r["shot"], r["steps"], r["site"]): r for r in read("sites")}
    for ref in costs:
        name, k, phase, route = [ref[key] for key in ("shot", "steps_count", "phase", "arm")]
        if route not in ("stock", "direct"):
            continue
        stem = f"{name}-{k}"
        keys = (build / "pqr" / ("keys-"+stem+".log")).read_bytes()
        base = {key:int(ref[key]) for key in ("new_calls","new_bytes")}
        for mode in ("eager", "lazy"):
            path = build / "corpus-runtime" / f"wide-{stem}-{route}-{mode}.log"
            lines = path.read_bytes()
            check(lines.startswith(keys), path)
            records = list(csv.DictReader(lines[len(keys):].decode().splitlines(), delimiter="\t"))
            check([r["phase"] for r in records] == ["first","later"], path)
            r = records[int(phase=="later")]
            for key in r:
                if key not in ("new_calls","new_bytes","hash_calls","hash_bytes","convert_calls","convert_bytes"):
                    check(r[key] == ref[key], (path, phase, key))
            check(r["hash_calls"] == r["hash_bytes"] == "0", path)
            v = {key:int(r[key]) for key in base}
            if phase == "later":
                expected = {key:base[key]-int(ref[key.replace("new", "hash")]) for key in v}
                for site in ["group_hash","sections_hash"] + (["local_hasher"] if mode=="lazy" else []):
                    info = sites.get((name, k, site))
                    if info:
                        for key in v:
                            expected[key] -= int(info[key.replace("new", "in")])
                check(expected == v, (path, v, expected))
            yield dict(shot=name, steps=k, phase=phase, conversion=route, fallback=mode,
                       frames=r["frames"], **v)


if __name__ == "__main__":
    rows = list(compare(Path(sys.argv[1])))
    w = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
    w.writeheader()
    w.writerows(rows)
