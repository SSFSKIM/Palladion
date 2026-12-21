"""Native color motion in completed chapters. No speed or production-weight estimates."""
import argparse
from fractions import Fraction
import gzip
import hashlib
import json
from pathlib import Path
import subprocess

from . import masters, window_draw

FIELDS = ("pairs", "y_active", "y_broad", "y_area", "y_tiles", "active", "broad", "area", "tiles")


def blocks(lines, frames):
    """Keep the transition into each picture, including across block boundaries."""
    result = []
    count = 0
    for line in lines:
        y, union, yt, ut = map(int, line.split())
        if not (0 <= y <= union <= 1920*1080 and 0 <= yt <= ut <= 2040 and
                yt <= y <= yt*1024 and ut <= union <= ut*1024 and ut-yt <= union-y):
            raise ValueError("inconsistent motion counts")
        if count % 300 == 0:
            result.append([0]*9)
        b = result[-1]
        b[0] += 1
        for i, area, tiles in ((1, y, yt), (5, union, ut)):
            b[i] += area != 0
            b[i+1] += area >= 20736
            b[i+2] += area
            b[i+3] += tiles
        count += 1
    if count != frames-1 or not count:
        raise ValueError("wrong number of decoded pictures")
    return result


def measure(probe, path, row):
    with path.open("rb") as src:
        if hashlib.file_digest(src, "sha256").hexdigest() != row["final"]["sha256"]:
            raise ValueError("changed master")
    data = subprocess.run([probe, path], capture_output=True, check=True)
    if data.stderr:
        raise ValueError(data.stderr.decode())
    return dict(project=row["project"], sha256=row["final"]["sha256"],
                blocks=blocks(data.stdout.splitlines(), row["final"]["video"]["frames"]))


def collect(probe, root):
    probe = probe.resolve(strict=True)
    for row in masters.load():
        path = root/row["project"]/"source"/row["file"]
        yield measure(probe, path, row)


def bind(rows, roster):
    result = {}
    for row, ref in zip(rows, roster, strict=True):
        count = ref["final"]["video"]["frames"]-1
        sizes = [min(300, count-i) for i in range(0, count, 300)]
        if (row["project"] != ref["project"] or row["sha256"] != ref["final"]["sha256"]
                or [b[0] for b in row["blocks"]] != sizes or row["project"] in result):
            raise ValueError("chapter identity or extent changed")
        result[row["project"]] = dict(zip(FIELDS, map(sum, zip(*row["blocks"], strict=True)), strict=True))
    return result


def baseline(scenes, projects):
    total = active = broad = 0
    for shot in scenes:
        if shot["project"] in projects:
            quiet, local, wide = shot["native_pairs"]
            total += quiet+local+wide
            active += local+wide
            broad += wide
    return dict(pairs=total, y_active=active, y_broad=broad)


def forecast(training, targets):
    """Predict finished-film counts using one pooled rate, given target lengths."""
    output = {}
    for field in ("y_active", "y_broad", "active", "broad"):
        if field not in training:
            continue
        rate = training[field]/training["pairs"]
        actual = sum(t[field] for t in targets)
        predicted = rate*sum(t["pairs"] for t in targets)
        mae = sum(abs(rate-t[field]/t["pairs"]) for t in targets)/len(targets)
        output[field] = dict(actual=actual, predicted=predicted, rate=rate,
                             signed_total_error=predicted/actual-1 if actual else None,
                             chapter_mean_abs_rate_error=mae)
    return output


def coverage(chapters):
    ranked = sorted(chapters, key=lambda p: (Fraction(chapters[p]["active"], chapters[p]["pairs"]), p))
    return dict(typical=ranked[(len(ranked)-1)//2],
                broad=min(chapters, key=lambda p: (-chapters[p]["broad"], p)),
                extra=min(chapters, key=lambda p: (chapters[p]["y_active"]-chapters[p]["active"], p)))


def group(chapters):
    totals = {field: sum(c[field] for c in chapters.values()) for field in FIELDS}
    top = sorted(chapters, key=lambda p: (-chapters[p]["broad"], p))[:5]
    return dict(n=len(chapters), totals=totals, coverage=coverage(chapters), top=top,
                top_broad=sum(chapters[p]["broad"] for p in top))


def series(chapters):
    pools = {}
    for p, c in chapters.items():
        pools.setdefault(p.split("-")[0], {})[p] = c
    return pools


def report(rows, roster, scenes):
    chapters = bind(rows, roster)
    earlier = {s["project"] for s in scenes}
    common = {p: c for p, c in chapters.items() if p in earlier}
    other = {p: c for p, c in chapters.items() if p not in earlier}
    source = baseline(scenes, common)
    training = group(common)
    predictions = {k: forecast(training["totals"], pool.values())
                   for k, pool in dict(series(other), remaining=other).items()}
    blocks_by_chapter = [[dict(zip(FIELDS, b, strict=True)) for b in r["blocks"]] for r in rows]
    passed = {r["project"]: chapters[r["project"]] for r in roster if r["decision"] == "passed"}
    return dict(all=group(chapters), passed=group(passed), calibration=training,
                series={k: group(pool) for k, pool in series(chapters).items()},
                scene_counts=source, scenes_to_masters=forecast(source, common.values()),
                transfer=predictions, excerpts=window_draw.report(blocks_by_chapter), chapters=chapters)


def directory_bias(chapters, base):
    if chapters.keys() != base.keys():
        raise ValueError("different chapter populations")
    seen = group({p: c for p, c in chapters.items() if base[p]["old"]})
    unseen = group({p: c for p, c in chapters.items() if not base[p]["old"]})
    return dict(present=seen, absent=unseen)


ARCHIVE = "4cba489a233a324993e5bff376add1c5d85523714f4974ce83bed7dec711f39c"


def load():
    data = gzip.decompress(Path(__file__).with_name("chapter-motion.jsonl.gz").read_bytes())
    if hashlib.sha256(data).hexdigest() != ARCHIVE:
        raise ValueError("different chapter motion archive")
    return list(map(json.loads, data.splitlines()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--collect", nargs=2, type=Path, metavar=("PROBE", "REFERENCE_ROOT"))
    args = parser.parse_args()
    if args.collect:
        for r in collect(*args.collect):
            print(json.dumps(r, separators=(",", ":")), flush=True)
    else:
        from . import motion, scene_roster
        result = report(load(), masters.load(), motion.load())
        result["directory"] = directory_bias(result["chapters"], scene_roster.load())
        print(json.dumps(result, indent=2))
