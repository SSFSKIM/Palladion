"""Classify Linux release stacks; fail on a divergent generation or worker count."""
import collections
import csv
import re
import subprocess
import sys
from pathlib import Path


def read_sites(build, name, steps):
    r = build / "corpus-runtime"
    trace = (r / f"sites-{name}-{steps}.log").read_text()
    stock = (r / f"price-{name}-{steps}-fused.log").read_text()
    if not trace.startswith(stock):
        raise ValueError("instrumented result differs")
    for line in trace[len(stock):].splitlines():
        tag, *row = line.split()
        if tag != "S" or len(row) < 9:
            raise ValueError(line)
        yield list(map(int, row[:6])), row[6:]


def resolve(exe, addresses):
    result = {}
    text = subprocess.check_output(["addr2line", "-a", "-i", "-f", "-C", "-e", exe, *sorted(addresses)], text=True)
    for line in text.splitlines():
        if re.fullmatch("0x[0-9a-f]+", line):
            current = result[format(int(line, 16), "x")] = []
        else:
            current.append(line.split("/")[-1] if line.startswith("/") else line)
    return result


def site(parts):
    labels = "\n".join(x for frame in parts for x in frame)
    # The price hook inserts three lines upstream of overlay_step_exact.
    locations = [int(line)-3 for line in re.findall(r"pq-price.inc:(\d+)", labels)]
    if "pq::probe(" in labels:
        return "Path32"
    if "scene::Encoder::raw" in labels:
        if "sections_digest" in labels:
            return "sections_hash"
        if "leaf_group_hash" in labels:
            return "group_hash"
        return "other_encoder"
    if "scene::detail::Memo<" in labels:
        if "Worker::State::geometry" in labels:
            return "geometry_memo"
        if "Writer::narrowed" in labels:
            return "narrow_memo"
        return "other_memo"
    if "eval::morph_at" in labels:
        return "morph_at"
    if "eval::Program::evaluate" in labels:
        return "expr_program"
    if "Leaf4Hasher::Leaf4Hasher" in labels:
        return "local_hasher"
    if "scene::make_overlay_step" in labels:
        return "make_step"
    if "Writer::draws" in labels:
        return "draw_array"
    if "overlay_step_exact" in labels:
        for line in locations:
            if line in {1862, 1895, 1914, 1922, 1923, 1982}:
                return {1862:"pieces", 1895:"draw_block", 1914:"written", 1922:"draw_list",
                        1923:"pins", 1982:"inserts"}[line]
            if 2070 <= line <= 2106:
                return "group_scratch"
        return "other_walk"
    return "other"


def main(build):
    ref = Path(__file__).with_name("narrow.tsv")
    with ref.open() as f:
        expected = {(r["shot"], int(r["steps_count"])):r for r in csv.DictReader(f, delimiter="\t")
                    if r["phase"] == "later" and r["arm"] == "fused"}
    jobs = {k:list(read_sites(build, *k)) for k in expected}
    addresses = {a for runs in jobs.values() for _, stack in runs for a in stack}
    names = resolve(build / "release/bin/pq-sites", addresses)
    output = []
    for key, rows in jobs.items():
        buckets = collections.defaultdict(lambda:[0]*6)
        for vals, stack in rows:
            v = buckets[site([names[a] for a in stack])]
            for j, count in enumerate(vals):
                v[j] += count
        for j, field in enumerate(("new_calls", "new_bytes")):
            if sum(sum(x[j::2]) for x in buckets.values()) != int(expected[key][field]):
                raise ValueError((key,field))
        for label, vals in sorted(buckets.items()):
            output.append([*key, label, *vals])
    print("shot\tsteps\tsite\tin_calls\tin_bytes\trelease_calls\trelease_bytes\tcarry_calls\tcarry_bytes")
    for row in output:
        print(*row, sep="\t")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
