"""Join ordinary allocator traffic to the unmodified M4 key streams."""
from pathlib import Path
import csv
import hashlib
import sys


def check(ok, why):
    if not ok:
        raise ValueError(why)


def join(build):
    cases = {"morph_algebra": 534, "vertex_form": 522}
    logs = build / "corpus-runtime"
    for name, count in cases.items():
        sha = hashlib.sha256((logs / ("src-" + name) / "scene.pldn").read_bytes()).hexdigest()
        for steps in (1, 8):
            stem = f"{name}-{steps}"
            keys = (build / "pqr" / ("keys-" + stem + ".log")).read_bytes()
            check(len(keys.splitlines()) == count and b"refused" not in keys, stem)
            streams = hashlib.sha256(keys).hexdigest()
            base, separate = {}, {}
            for arm in ("stock", "stream", "direct", "fused"):
                raw = (logs / f"price-{stem}-{arm}.log").read_bytes()
                check(raw.startswith(keys), (stem, arm))
                data = list(csv.DictReader(raw[len(keys):].decode().splitlines(), delimiter="\t"))
                check([r["phase"] for r in data] == ["first", "later"], stem)
                for row in data:
                    phase = row.pop("phase")
                    v = {k: int(value) for k, value in row.items()}
                    check(v["frames"] == (1 if phase == "first" else count-1), stem)
                    check(v["nonempty"] == v["misses"] == v["calls"] == v["checks"], stem)
                    check(v["hash"] == v["verbs"] + v["points"] + 49*v["nonempty"], stem)
                    check(v["hash_bytes"] == 16384*v["hash_calls"], stem)
                    check(v["hash_calls"] == (v["large"] if arm in ("stock", "direct") else 0), stem)
                    check(v["new_bytes"] >= v["convert_bytes"] >= v["hash_bytes"], stem)
                    if arm == "stock":
                        base[phase] = v
                    else:
                        ref = base[phase]
                        for k in list(v)[:list(v).index("direct")]:
                            check(v[k] == ref[k], (stem, phase, k))
                        for unit in ("calls", "bytes"):
                            diff = ref["new_"+unit] - v["new_"+unit]
                            check(diff == ref["convert_"+unit] - v["convert_"+unit], (stem, phase, unit))
                            if arm == "stream":
                                check(diff == ref["hash_"+unit], (stem, phase, unit))
                    check(v["direct"] + v["fallback"] == (v["calls"] if arm in ("direct", "fused") else 0), stem)
                    if arm == "direct":
                        separate[phase] = v
                    if arm == "fused":
                        for unit in ("calls", "bytes"):
                            check(separate[phase]["new_"+unit]-v["new_"+unit] == base[phase]["hash_"+unit], stem)
                    yield dict(shot=name, steps_count=steps, arm=arm, phase=phase, **v,
                               package_sha=sha, keys_sha=streams)


if __name__ == "__main__":
    rows = list(join(Path(sys.argv[1])))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), delimiter="\t", lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
