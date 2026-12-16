"""CPU timing fixtures: compare positional changes with whole-beat frame-key reuse."""
import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import subprocess
import tempfile

from palladion.core import Path as Shape, Scene
from palladion.expr import time


def scene(delta, pinned_end, absolute_time):
    """One held beat, two moves and a fade. Constrain the second move's end, not its start."""
    s = Scene(fps=60, key="retime")
    hold = s.beat(Fraction(30 + delta, 60), label="opening")
    rise = s.beat(1, label="rise")
    cross = s.beat(1.5, min=1, max=2, label="cross") if pinned_end else s.beat(1.5, label="cross")
    fade = s.beat(1, label="fade")
    s.timeline = s.seq(hold, rise, cross, fade)
    if pinned_end:
        s.constrain(cross.end, s.cue("fade", 3), lo=0, hi=0)
    marker = Shape([0, 1, 1, 4], [(-.4, -.3), (.4, -.3), (0, .4)], key="marker")
    # Negative control: its appearance changes with the scene clock even during the hold.
    marker.fill_opacity = .5 + .1*time() if absolute_time else 1.0
    marker.translation = (-3., -1., 0.)
    marker.tween("translation", to=(-3., 1., 0.), during=rise)
    marker.tween("translation", to=(3., 1., 0.), during=cross)
    marker.tween("opacity", to=0., during=fade)
    return s.add(marker)


def damage(before, after):
    """For a fixed preset/epoch and one candidate chunk per beat. No eviction or I/O model."""
    if not before or not after or not all(before) or not all(after):
        raise ValueError("expected nonempty beat sequences")
    old = [k for beat in before for k in beat]
    current = [k for beat in after for k in beat]
    prior = set(old)
    chunks = set(map(tuple, before))
    unmatched = [i for i, beat in enumerate(after) if tuple(beat) not in chunks]
    new = [k for k in current if k not in prior]
    return dict(same_index_misses=len(current)-sum(a == b for a, b in zip(old, current)),
                unmatched=unmatched, unmatched_positions=sum(len(after[i]) for i in unmatched),
                new_positions=len(new), new_distinct=len(set(new)))


def inspect(directory, tool):
    def ir(*args):
        return subprocess.check_output([tool, *args], text=True, env=dict(os.environ, PALLADION_SELF_CHECK="1"))

    rows = []
    for pinned, absolute in ((False, False), (True, False), (False, True)):
        originals = {}
        for delta in (0, -1, 1):
            wire = directory / f"{pinned}-{absolute}-{delta}.wire"
            package = wire.with_suffix(".pldn")
            scene(delta, pinned, absolute).write_wire(wire)
            solve = json.loads(ir("solve", wire))
            ends = [0, 30+delta, 90+delta, 180 if pinned else 180+delta, 240 if pinned else 240+delta]
            beats = [[a, b] for a, b in zip(ends, ends[1:])]
            if solve["intervals"] != beats + [[0, ends[-1]]] or solve["frames"] != ends[-1]:
                raise ValueError("unexpected solved timeline")
            built = json.loads(ir("build", wire, "-o", package))
            if json.loads(ir("verify", package)) != built:
                raise ValueError("package changed")
            for steps in (1, 8):
                args = ("keys", package, "--steps", str(steps))
                raw = ir(*args)
                if ir(*args, "--reverse") != raw:
                    raise ValueError("key depends on access order")
                frames = list(map(json.loads, raw.splitlines()))
                if [f["frame"] for f in frames] != list(range(ends[-1])):
                    raise ValueError("missing or reordered position")
                chunks = [[f["frame_key"] for f in frames[a:b]] for a, b in beats]
                if delta == 0:
                    originals[steps] = chunks
                else:
                    rows.append(dict(pinned_end=pinned, absolute_time=absolute, delta=delta, steps=steps,
                                     beat_lengths=list(map(len, chunks)), **damage(originals[steps], chunks)))
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pld-ir", type=Path, default=Path("build/release/cpp/ir/pld-ir"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="c11-retime-") as tmp:
        print(json.dumps(dict(provenance="CPU frame keys only, not chunk output or timing",
                              rows=inspect(Path(tmp), args.pld_ir)), indent=2))
