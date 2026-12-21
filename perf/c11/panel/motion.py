"""Measure sampling error on a complete development motion census. No engine timings."""
import argparse
from collections import Counter, defaultdict
import gzip
import hashlib
import json
import math
from pathlib import Path
from statistics import variance
import sys

if __package__:
    from . import cadence, population, sample
else:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import cadence
    import population
    import sample

ROOT = Path(__file__).parent
DRAW = "f78a8aaacca1f431c241788b15cb661614fd73c10eb597fa01f43ea99146f277"
CENSUS = "5408d0355f92fa57959e61fd824ae6d25c96e7f70df0ecb97072bcb08d7153ac"


def chapters():
    raw = (ROOT/"population.jsonl").read_bytes()
    if hashlib.sha256(raw).hexdigest() != DRAW:
        raise ValueError("the development draw changed")
    rows = list(map(json.loads, raw.splitlines()))
    population.summary(rows)
    return rows


def measure(path, shot):
    with path.open("rb") as movie:
        if hashlib.file_digest(movie, "sha256").hexdigest() != shot["movie_sha256"]:
            raise ValueError(f"wrong reference: {path.name}")
    n, _ = sample.probe(path)
    if n != shot["frames"]:
        raise ValueError("frame count changed")
    return cadence.audit(cadence._planes(path, False), list(cadence._planes(path, True)), n)


def collect(reference):
    pool = defaultdict(list)
    for item in sample.inventory(reference, split="development"):
        pool[item.project].append(item)
    for chapter in chapters():
        project = chapter["project"]
        source = reference/project/"source"
        if hashlib.sha256((source/"scenes.py").read_bytes()).hexdigest() != chapter["script_sha256"]:
            raise ValueError("changed script")
        records = []
        for shot in sorted(pool[project], key=lambda s: s.scene):
            path = source/sample.MOVIES/(shot.scene+".mp4")
            n, _ = sample.probe(path)
            with path.open("rb") as f:
                records.append((shot, n, hashlib.file_digest(f, "sha256").hexdigest()))
        _inventory(chapter, [(s.scene, n, sha) for s, n, sha in records])
        for shot, n, sha in records:
            path = source/sample.MOVIES/(shot.scene+".mp4")
            yield dict(project=project, scene=shot.scene, movie_sha256=sha,
                       **measure(path, dict(frames=n, movie_sha256=sha)), tags=shot.tags)


def load():
    raw = gzip.decompress((ROOT/"motion.jsonl.gz").read_bytes())
    if hashlib.sha256(raw).hexdigest() != CENSUS:
        raise ValueError("changed motion census")
    return list(map(json.loads, raw.splitlines()))


def _inventory(chapter, items):
    if hashlib.sha256(json.dumps(sorted(items)).encode()).hexdigest() != chapter["inventory_sha256"]:
        raise ValueError("different films or frame counts")


def study(groups, picks, prior):
    """Groups of (count, opportunities); picks are the two frozen indices in each.

    The prior is fixed across possible draws. Compare estimation of a population
    total with prediction of each chapter's *remaining* films, excluding both picks.
    """
    total = sum(y for g in groups for y, _ in g)
    size = sum(x for g in groups for _, x in g)
    expanded = risk = residual_risk = pair_error = outside_error = remaining = 0
    adjusted = prior*size
    for group, (i, j) in zip(groups, picks, strict=True):
        n = len(group)
        cy, cx = map(sum, zip(*group))
        y, x = map(sum, zip(group[i], group[j]))
        expanded += n*y/2
        adjusted += n*(y - prior*x)/2
        # Exact design variances, with finite-population correction. Not
        # estimates from the two sampled movies or between-project errors.
        risk += n*(n-2)*variance(a for a, _ in group)/2
        residual_risk += n*(n-2)*variance(a-prior*b for a, b in group)/2
        remaining += cy-y
        pair_error += abs((cx-x)*y/x - (cy-y))
        outside_error += abs((cx-x)*(total-cy)/(size-cx) - (cy-y))
    return dict(actual=total, opportunities=size, prior_total=prior*size,
                expanded=expanded, expansion_sd=math.sqrt(risk),
                adjusted=adjusted, adjusted_sd=math.sqrt(residual_risk),
                remaining=remaining, pair_abs_error=pair_error, outside_abs_error=outside_error)


def counts(row):
    quiet, local, broad = row["native_pairs"]
    changes = row["quiet_changes"]
    return Counter(pairs=quiet+local+broad, identical=row["equal_y_pairs"],
                   quiet=quiet, broad=broad, windows=sum(map(sum, row["native_to_span"])),
                   small_quiet=sum(row["thumbnail_quiet_span"]), missed=len(changes),
                   endpoints=sum(n > 0 for _, n, _ in changes),
                   missed_208=sum(n >= 208 for _, _, n in changes),
                   missed_1000=sum(n >= 1000 for _, _, n in changes))


def augment(groups, budget):
    """Count extreme movies once and draw the usual two from each remainder."""
    ranked = sorted((-v["broad"], p, name) for p, g in groups.items() for name, v in g.items())
    fixed = [[p, name] for _, p, name in ranked[:budget]]
    certainty = set(map(tuple, fixed))
    rest = {p: {k: v for k, v in g.items() if (p, k) not in certainty} for p, g in groups.items()}
    if any(len(g) < 2 for g in rest.values()):
        raise ValueError("need a pair outside the certainty set in every chapter")
    draw = population.draw([sample.Shot(p, k, 0, 0, ()) for p, g in rest.items() for k in g])
    pairs = {p: [s.scene for s in pair] for p, pair in draw.items()}
    result = dict(fixed=fixed, pairs=pairs)
    _, project, name = ranked[0]
    for field in groups[project][name]:
        total = sum(groups[p][k][field] for p, k in fixed)
        risk = 0
        for p, g in rest.items():
            n = len(g)
            total += n*sum(g[k][field] for k in pairs[p])/2
            risk += n*(n-2)*variance(r[field] for r in g.values())/2
        result[field if field != "pairs" else "pairs_total"] = dict(expanded=total, expansion_sd=math.sqrt(risk))
    return result


def control_sd(groups, field, extra):
    """Same number of movies, spending the extra draws on the largest chapters."""
    risk = 0
    order = sorted(groups, key=lambda p: (-len(groups[p]), p))
    for i, p in enumerate(order):
        n = len(groups[p])
        take = 3 if i < extra else 2
        risk += n*(n-take)*variance(r[field] for r in groups[p].values())/take
    return math.sqrt(risk)


def summarize(rows):
    panel = chapters()
    groups = {c["project"]: {} for c in panel}
    for r in rows:
        p, name = r["project"], r["scene"]
        if p not in groups or name in groups[p]:
            raise ValueError("foreign or duplicate movie")
        groups[p][name] = r
    metrics = {p: {k: counts(row) for k, row in g.items()} for p, g in groups.items()}
    values, picks = [], []
    for c in panel:
        group = groups[c["project"]]
        _inventory(c, [(name, sum(r["native_pairs"])+1, r["movie_sha256"]) for name, r in group.items()])
        values.append(list(metrics[c["project"]].values()))
        picks.append([list(group).index(s["scene"]) for s in c["shots"]])
    features = json.loads((ROOT/"manifest.json").read_bytes())["development"]["shots"]
    feature = Counter()
    for s in features:
        row = groups[s["project"]][s["scene"]]
        if row["movie_sha256"] != s["movie_sha256"]:
            raise ValueError("feature movie changed")
        feature.update(counts(row))
    sampled = {(c["project"], s["scene"]) for c in panel for s in c["shots"]}
    shared = sum((s["project"], s["scene"]) in sampled for s in features)
    prior = [json.loads(s) for s in (ROOT/"holds.jsonl").read_bytes().splitlines()]
    hashes = {s["movie_sha256"] for s in prior if s["split"] == "development"}
    ports = {(r["project"], r["scene"]) for r in rows if r["movie_sha256"] in hashes}
    coverage = dict(movies=len(ports), sampled=len(ports & sampled),
                    native=sum((metrics[p][k] for p, k in ports), Counter()))
    totals, untagged = Counter(), Counter()
    for r in rows:
        totals.update(counts(r))
        if not r["tags"]:
            untagged.update(counts(r))
    trials = {}
    for y, x in (("quiet", "pairs"), ("broad", "pairs"), ("identical", "pairs"),
                 ("small_quiet", "windows"), ("missed", "windows"), ("missed_208", "windows")):
        trials[y] = study([[(r[y], r[x]) for r in group] for group in values], picks, feature[y]/feature[x])
        trials[y]["control_sd"] = control_sd(metrics, y, 10)
    design = augment(metrics, 10)
    return dict(sampled=len(sampled), shared=shared, population=totals, feature=feature,
                untagged=untagged, trials=trials, augmented=design, port_coverage=coverage)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", nargs="?", type=Path, help="regenerate raw JSON lines instead of scoring")
    args = parser.parse_args()
    if args.reference:
        for row in collect(args.reference):
            print(json.dumps(row, separators=(",", ":")), flush=True)
    else:
        print(json.dumps(summarize(load()), indent=2))
