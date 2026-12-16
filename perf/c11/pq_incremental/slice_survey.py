"""Offline screen only. Never infer an atlas from a count of changed cells."""
from pathlib import Path
from collections import Counter, defaultdict
from itertools import groupby
import csv
import gzip
import json
from hashlib import sha256
import sys


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def records(path):
    with path.open() as stream:
        rows = csv.DictReader(stream)
        return [r for r in rows if r["variant"] == "consumer"]


def read(path, shot):
    rows = records(path)
    cold, edit = ([r for r in rows if r["pass"] == p] for p in ("cold", "revision"))
    require(len(cold) == len(edit) > 0, "incomplete shot")
    dirty = []
    for i, (a,b) in enumerate(zip(cold, edit)):
        require(int(a["pos"]) == int(b["pos"]) == i+(612 if shot == "excerpt" else 0), "order")
        require((a["description"] == b["description"]) == (b["kind"] == "unchanged"), "position key")
        require("cells" in b and b["cells"] is not None, "no dirty IDs; counts alone are insufficient")
        ids = [int(x) for x in b["cells"].split()]
        require(ids == sorted(set(ids)) and all(0 <= x < 8100 for x in ids), "cell range")
        if b["route"] in ("same", "unchanged", "local"):
            require(len(ids) == int(b["tiles"]), "lost cells")
            dirty.append(ids)
        else:
            require(not ids and int(b["tiles"]) == 8100, "uncharged refusal")
            dirty.append(None)
    if shot == "excerpt":
        for arm, expected in zip((cold, edit), (
                "06344f5b7c873d72ebe76939e16b5c6ffd88c4babe84a2f85bd524464811c96f",
                "5630a4f887d80cb280b22207c9043314f6ed42084781e2b28249ddf799db737a")):
            require(sha256("".join(r["description"] for r in arm).encode()).hexdigest() == expected, "key stream")
        require([len(x) for x in dirty] == [565,573,578,581,502,547,547,551,515,523,535,537,553,567,569,574,575,624],
                "changed physics footprint")
        require(sum(int(r["clears"]) for r in edit) == 443, "missing clears")
    return edit, dirty


def carry(old, new, dirty):
    # An earlier mask is valid only when both ends of the transition
    # repeat under the same fixed colour settings. Never carry pixels.
    result = dirty.copy()
    reused = []
    for i in range(1, len(new)):
        if (new[i] != old[i] and new[i] == new[i-1] and old[i] == old[i-1]
                and result[i-1] is not None):
            result[i] = result[i-1]
            reused.append(i)
    return result, reused


def partition(run, capacity, limit=24):
    """For each possible number of starts up to limit, minimum raw input.
    One run of adjacent nonempty parts, none individually oversized.
    """
    best = [{0:0}]
    for i in range(len(run)):
        row = {}
        span = together = 0
        for j in range(i, -1, -1):
            length, bits = run[j]
            together |= bits
            k = together.bit_count()
            if k > capacity:
                break
            span += length
            for starts, cost in best[j].items():
                if starts < limit:
                    n = starts+1
                    row[n] = min(row.get(n, float("inf")), cost+span*k)
        best.append(row)
    return best[-1]


def combine(a, b):
    joint = {}
    for i, left in a.items():
        for j, right in b.items():
            n = i+j
            if n <= 24:
                joint[n] = min(joint.get(n, float("inf")), left+right)
    return joint


def screen(dirty, side, cut, curves=None):
    """Slice-positions at the encoder input. A missing witness is dense."""
    require(side in (2, 6, 10) and cut > 0, "unsupported layout")
    size = side*side
    x, y = 30//side, 270//side
    capacity = 16384//(4*x*y)  # one strip, not a limit on the padded codec
    full = (1 << size)-1

    def mask(ids):
        if ids is None:
            return full
        bits = 0
        for t in ids:
            bits |= 1 << ((t//30//y)*side + t%30//x)
        return bits

    def history(group):
        bits = 0
        for ids in group:
            bits |= mask(ids)
        return bits

    parts = [(len(dirty[i:i+cut]), history(dirty[i:i+cut])) for i in range(0, len(dirty), cut)]
    runs = [list(g) for active,g in groupby(parts, key=lambda p: bool(p[1])) if active]
    counts = Counter(timeline=len(dirty)*size, tail=parts[-1][0], runs=len(runs))

    for run in runs:
        union = frames = 0
        # Partition consecutive parts at existing keyframes. Never turn
        # an otherwise fitting part dense; among those solutions minimize
        # starts first, then raw input. This is not a time objective.
        for n,bits in run:
            union |= bits
            frames += n
            k = bits.bit_count()
            counts["parts"] += 1
            counts["full_parts"] += k == size
            counts["part"] += n*k
            counts["part_charged"] += n*(size if k > capacity else k)
            counts["fallback_frames"] += n if k > capacity else 0
        for oversized, span in groupby(run, key=lambda p: p[1].bit_count() > capacity):
            block = list(span)
            if oversized:
                counts["starts"] += 1
                counts["split"] += size*sum(n for n,_ in block)
                require(curves is None, "frontier excludes dense fallback")
            else:
                costs = partition(block, capacity, max(len(block),24))
                starts = min(costs)
                counts["starts"] += starts
                counts["split"] += costs[starts]
                if curves is not None:
                    curves.append(costs)
        k = union.bit_count()
        counts["affected"] += frames
        counts["full_runs"] += k == size
        counts["run"] += frames*k
        counts["run_charged"] += frames*(size if k > capacity else k)
        counts["run_fallback_frames"] += frames if k > capacity else 0
    counts["dense"] = counts["affected"]*size
    require(counts["part"] <= counts["part_charged"] <= counts["split"] <= counts["run_charged"]
            <= counts["dense"] <= counts["timeline"], "invalid cost ordering")
    return counts


def audit(path, shot, keydir, frontier):
    cold = [r for r in records(path) if r["pass"] == "cold"]
    edit, dirty = read(path, shot)
    if shot != "excerpt":
        with gzip.open(keydir/(shot+".keys.gz"), "rt") as f:
            old, new = json.load(f)
        require([r["ir"] for r in cold] == old and [r["ir"] for r in edit] == new, "IR keys")
        with Path(__file__).with_name("description.tsv").open() as f:
            ref, = [r for r in csv.DictReader(f, delimiter="\t")
                    if (r["shot"], r["pass"], r["variant"]) == (shot, "revision", "consumer")]
        require(len(edit) == int(ref["positions"]), "duration")
        for key in ("hold", "unchanged"):
            require(sum(r["kind"] == key for r in edit) == int(ref[key]), key)
        for key in ("tiles", "clears", "probes", "gathered", "segments"):
            require(sum(int(r[key]) for r in edit if r["kind"] != "hold") == int(ref[key]), key)
    holds = [i for i,r in enumerate(edit) if r["kind"] == "hold"]
    require(all(i and edit[i-1]["description"] == edit[i]["description"] for i in holds), "false hold")
    print(shot, "positions", len(edit), "holds", len(holds), "refusals", dirty.count(None),
          "hold tiles/probes/gathered", *(sum(int(edit[i][key]) for i in holds)
                                         for key in ("tiles", "probes", "gathered")), file=sys.stderr)
    carried, reused = carry([r["description"] for r in cold], [r["description"] for r in edit], dirty)
    require(carried == dirty, "reused footprint differs from fresh proof on this corpus")
    print(shot, "hold witnesses avoided", len(reused), "of", len(holds), file=sys.stderr)
    for policy in ("conservative", "reprove"):
        changes = dirty.copy()
        if policy == "conservative":
            for i in holds:
                changes[i] = None
        for side in (2,6,10):
            for cut in (6,12):
                curves = [] if side == 10 and policy == "reprove" and shot != "excerpt" else None
                counts = screen(changes, side, cut, curves)
                if curves is not None:
                    for curve in curves:
                        frontier[cut] = combine(frontier[cut], curve)
                if shot == "excerpt" and side in (2,10):
                    expected = (72,72) if side == 2 else ((312,324) if cut == 6 else (318,324))
                    require((counts["part"], counts["run"]) == expected, "excerpt")
                yield (shot, policy, side, cut), counts


def survey(folder, keydir):
    columns = ("timeline tail parts full_parts runs full_runs affected dense part run "
               "part_charged run_charged fallback_frames run_fallback_frames starts split").split()
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(["shot","policy","side","cut",*columns])
    totals = defaultdict(Counter)
    frontier = {6:{0:0},12:{0:0}}
    for shot in ("excerpt","physics","illustration","recap"):
        path = folder/(("window" if shot == "excerpt" else shot)+".csv")
        for key, counts in audit(path, shot, keydir, frontier):
            writer.writerow([*key, *(counts[k] for k in columns)])
            if shot != "excerpt":
                totals[key[1:]].update(counts)
    for key, counts in totals.items():
        writer.writerow(["total", *key, *(counts[k] if k != "tail" else "-" for k in columns)])


    for cut, curve in frontier.items():
        counts = totals["reprove",10,cut]
        require(curve[counts["starts"]] == counts["split"] and min(curve.values()) >= counts["part"],
                "inconsistent raw frontier")
        print("10x10", "cut", cut, "starts:input", sorted(curve.items()), file=sys.stderr)


def controls():
    curve = partition([(1, 3), (1, 6), (1, 12)], 4)
    require(curve == {1:12, 2:8, 3:6}, "fixed-start tradeoff")
    require(partition([(1, 3), (1, 6), (1, 12)], 3) == {2:8, 3:6}, "oversized start")
    require(carry(["a", "a", "b"], ["x", "x", "x"], [[0], [7], [5]]) == ([[0], [0], [5]], [1]),
            "a hold alone does not prove identical damage")
    # A clear in the last row of a short final part still needs its
    # whole slice. A gap breaks a run even if keys repeat across it.
    corner = [[0], [], [8099], [], [], [], [8099]]
    r = screen(corner, 10, 2)
    require((r["part"], r["run"], r["affected"], r["runs"]) == (5, 9, 5, 2), "gap or final part")
    # Every footprint fits as an individual atlas, the run does not.
    # Adjacent FFV1 histories may split at a keyframe to avoid fallback.
    a = [27*30*y + 3*x for y in range(5) for x in range(10)]
    r = screen([a, [8099]], 10, 1)
    require((r["part"], r["run"], r["run_charged"], r["split"], r["starts"]) ==
            (51, 102, 200, 51, 2), "union exceeds one strip")
    # Both cuts need two starts, but grouping the smaller pair takes
    # 30 + 2*41 positions instead of 2*50 + 21 for a greedy first fit.
    cells = [27*30*y + 3*x for y in range(10) for x in range(10)]
    r = screen([cells[:30], cells[30:50], cells[50:71]], 10, 1)
    require((r["starts"], r["split"]) == (2,112), "nonminimal atlas")
    # A refused proof is the full screen. A 6x6 slice boundary is
    # 320x180, or 5x45 cells. Adjacency must not hide a dense fallback.
    r = screen([None, [4, 5, 30*45]], 6, 1)
    require((r["part"], r["run"], r["split"]) == (39, 72, 39), "refusal")


if __name__ == "__main__":
    controls()
    if len(sys.argv) > 1:
        survey(Path(sys.argv[1]), Path(sys.argv[2]))
