"""Native 1080p CPU picture equality over complete timelines. No timing or GPU."""
import argparse
from collections import Counter
import hashlib
import json
import subprocess

from . import suite
from .evidence import require


def summary(keys, rows):
    """Runs use zero-based destination positions, including both ends."""
    runs, refusals = [], Counter()
    transitions = []
    changed = unknown = 0
    ready = False
    for i, (key, (position, observed, status)) in enumerate(zip(keys, rows, strict=True)):
        require(position == i and key == observed, "wrong frame or key")
        different = i > 0 and key != keys[i-1]
        changed += different
        if status in ("color", "tier1"):
            refusals[status] += 1
            unknown += different
            ready = False
        elif not ready:
            require(status == "start", "comparison crossed an unavailable frame")
            unknown += different
            ready = True
        else:
            require(status in ("equal", "different"), "missing picture comparison")
            require(different or status == "equal", "same key but different picture")
            if different and status == "equal":
                if runs and runs[-1][1] == i-1:
                    runs[-1][1] = i
                else:
                    runs.append([i, i])
        transitions.append(status[0].upper() if different else status[0])
    return dict(transitions="".join(transitions), changed_keys=changed,
                unobserved_changes=unknown, refused_frames=dict(refusals),
                equal_changes=sum(b-a+1 for a, b in runs), equal_runs=runs)


def measure(shot, mode):
    tool = suite.BIN/"pld-picture-pairs"
    with suite.private_build(shot) as (root, dest, env):
        package, keys = suite._build(shot, dest, root/"first", env)
        raw = subprocess.check_output([tool, root/"first/scene.pldn", mode], env=env)
    return dict(name=shot["name"], split=shot["split"], mode=mode, extent=[1920, 1080], steps=1,
                frames=len(keys), input_sha256=shot["input_sha256"], key_digest=package["key_digest"],
                rows_sha256=hashlib.sha256(raw).hexdigest(), **summary(keys, map(json.loads, raw.splitlines())))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["exact", "overlay"])
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    catalog = suite.catalog(args.names or list(suite.SHOTS))
    require(not catalog["gaps"], str(catalog["gaps"]))
    for shot in catalog["shots"]:
        print(json.dumps(measure(shot, args.mode), separators=(",", ":")), flush=True)
