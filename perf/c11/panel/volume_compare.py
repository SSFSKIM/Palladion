"""The complete mixed movie versus its fixed subwindow and edit, no device or timer."""
from collections import Counter
import json
import subprocess

from .. import evidence, suite
from . import volume

LAYERS = ("view", "tier1", "overlay")


def profile(rows):
    layers = volume.profile(rows, len(rows))
    changes = Counter()
    for a, b in zip(rows, rows[1:]):
        changed = [k for k in LAYERS if a[k] != b[k]]
        evidence.require(bool(changed) == (a["frame_key"] != b["frame_key"]), "inconsistent frame and layer keys")
        changes["+".join(changed) or "hold"] += 1
    return dict(layers=layers, changes=dict(changes))


def _rows(package, env, steps, frames):
    raw = subprocess.check_output([suite.IR, "keys", package, "--steps", str(steps)], env=env)
    rows = list(map(json.loads, raw.splitlines()))
    evidence.require(len(rows) == frames, "incomplete shot")
    return rows


def measure():
    shot, = suite.catalog(["volume"])["shots"]
    frames = shot["frames"]
    with suite.private_build(shot) as (root, script, env):
        first, _ = suite._build(shot, script, root/"first", env)
        suite.edit(shot, script)
        edit, _ = suite._build(shot, script, root/"edit", env)
        series = []
        for steps in (1, 8):
            a, b = (_rows(root/ver/"scene.pldn", env, steps, frames) for ver in ("first", "edit"))
            old, new = profile(a), profile(b)
            window = [dict(row, frame=i) for i, row in enumerate(a[volume.FIRST:volume.STOP])]
            differing = {name: [i for i, (x, y) in enumerate(zip(a, b, strict=True)) if x[name] != y[name]]
                         for name in (*LAYERS, "frame_key")}
            evidence.require(not differing["view"] and not differing["overlay"] and
                             differing["frame_key"] == differing["tier1"], "not a stage-only edit")
            changes = differing["frame_key"]
            evidence.require(changes and changes == list(range(changes[0], changes[-1]+1)), "noncontiguous edit")
            original, edited = ([r["frame_key"] for r in rows] for rows in (a, b))
            series.append(dict(steps=steps, first=old, edit=new, window=profile(window),
                               changed=[changes[0], changes[-1]+1], shared=len(set(original)&set(edited)),
                               new=len(set(edited)-set(original)),
                               digests=[evidence.digest(keys) for keys in (original, edited)]))
    return dict(input_sha256=shot["edit_sha256"], packages=[first["package_hash"], edit["package_hash"]],
                window=[volume.FIRST, volume.STOP], series=series)


if __name__ == "__main__":
    print(json.dumps(measure(), indent=2))
