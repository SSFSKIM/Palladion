"""Compare changes in every native reference frame to the port's CPU key schedule."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

from .. import suite
from . import cadence


def compare(planes, keys):
    """Bin adjacent luma changes separately for held and changing render keys."""
    held, changed = [0]*4, [0]*4
    largest = None
    longest = dict(longest_held_motion=None, longest_quiet_change=None)
    identical = run = 0
    last_kind = None
    for i, (y, key) in enumerate(zip(planes, keys, strict=True)):
        if i:
            delta = cadence._delta(y, prev)
            count = int(np.count_nonzero(delta >= 16))
            band = 0 if not count else 1 if count*10000 < y.size else 2 if count*100 < y.size else 3
            same = key == previous_key
            (held if same else changed)[band] += 1
            if same and count and (not largest or count > largest["pixels"]):
                largest = dict(position=i, pixels=count)
            kind = None
            if same and band >= 2:
                kind = "longest_held_motion"
            elif not same and not count:
                kind = "longest_quiet_change"
                identical += int(not delta.any())
            run = run+1 if kind == last_kind else 1
            last_kind = kind
            if kind:
                best = longest[kind]
                if not best or run > best[1]-best[0]+1:
                    longest[kind] = [i-run+1, i]
        previous_key, prev = key, y
    return dict(held=held, changed=changed, largest_held_change=largest,
                identical_y_changed_key=identical, **longest)


def measure(root):
    library = suite.ROOT / "perf/c11/library"
    for path in sorted(library.glob("*/source.json")):
        ref = json.loads(path.read_text())
        shot, = suite.catalog([path.parent.name])["shots"]
        if (shot["project"], shot["frames"], shot["fps"]) != (ref["project"], ref["frames"], ref["fps"]):
            raise ValueError(f"reference mismatch: {path.parent.name}")
        hashes = ref["reference_sha256"] if "reference_sha256" in ref else ref["origin"]["sha256"]
        rel, = (p for p in hashes if p.endswith("/"+ref["scene"]+".mp4"))
        movie = root / ref["project"] / "source" / rel
        with movie.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != hashes[rel]:
                raise ValueError(f"changed reference: {movie.name}")
        with suite.private_build(shot) as (folder, script, env):
            info, keys = suite._build(shot, script, folder/"original", env)
        stats = compare(cadence._planes(movie, False, ref["size"]), keys)
        yield dict(name=shot["name"], project=shot["project"], split=shot["split"],
                   frames=len(keys), size=ref["size"], movie_sha256=hashes[rel],
                   input_sha256=shot["input_sha256"], key_digest=info["key_digest"], **stats)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference_root", type=Path)
    for row in measure(parser.parse_args().reference_root):
        print(json.dumps(row, separators=(",", ":")), flush=True)
