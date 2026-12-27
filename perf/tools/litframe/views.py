"""Study 18: compare the real node names; measure held payloads including allocated edge capacity."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path


def names(path):
    lines = path.read_text().splitlines()
    assert any("[  PASSED  ]" in row for row in lines), path
    views = [row.split() for row in lines if row.startswith("view ")]
    now = {(int(t), kind, key) for _, t, d, i, parent, kind, key in views if d == "0"}
    frames = {t for t, kind, key in now}
    counts = Counter()
    for _, t, d, i, parent, kind, key in views:
        future = int(t) + 3
        if d != "3" or future not in frames:
            continue
        counts[kind, (future, kind, key) in now] += 1
    print(path.stem, len(frames), "frames; (+3 kind, same hash), count:", dict(counts))


def payload(path):
    live = {}
    peak = [0]*4
    own = Counter()
    frames = defaultdict(list)
    for row in path.read_text().splitlines():
        if not row.startswith("held "):
            continue
        _, t, d, i, parent, mode, base, raster, key = row.split()
        frames[int(t)].append((int(d), i == parent, mode, int(base), int(raster), key))
    last = None
    for t, lines in frames.items():
        if last is None or t != last + 1:
            live.clear()
        last = t
        live = {key: data for key, data in live.items() if data[0] >= t}
        for d, surface, mode, base, raster, key in lines:
            if d == 0 and mode == "read":
                own["surface" if surface else "material"] += 1
            live[key] = (t+d, int(surface), int(not surface), base, raster)
        peak = [max(x, sum(r[j+1] for r in live.values())) for j, x in enumerate(peak)]
    print(path.stem, "read", dict(own), "peak views / materials, bytes without raster, raster bytes:", *peak)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("logs", type=Path, nargs="+")
    for log in p.parse_args().logs:
        (names if log.suffix == ".names" else payload)(log)
