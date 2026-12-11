#!/usr/bin/env python3
"""Index the rendered scenes of a reference set of Manim CE projects and draw a seeded sample.

    python3 index.py <reference root> <scratch dir> [--n 60] [--seed 20261210]

Writes <scratch>/index.json (every entry's rendered scenes) and <scratch>/sample.json (the
sample, each item keyed by an opaque integer). Both stay in the scratch directory: they name
entries and scenes, which never enter the repository.

What counts as a rendered scene: an mp4 at <entry>/source/**/videos/<module>/<quality>/<Scene>.mp4
(any media directory, partial movie files excluded), at the entry's best quality, whose module
script exists in the entry and defines (anywhere in the entry's scripts) a class of that name.
The quality directory gives the rendered frame rate and resolution.

Sampling rule: entries with at least one rendered scene, sorted by name, are drawn without
replacement with random.Random(seed).sample; within a drawn entry one scene is drawn uniformly
with the same generator (scenes sorted by (module, name)). The full permutation is kept so the
sample can be extended in order (sample.json's "order").
"""
from __future__ import annotations

import argparse
import ast
import json
import os
import random
import re
from pathlib import Path

QUAL = re.compile(r"^(\d+)p(\d+)")


def quality_key(q: str):
    m = QUAL.match(q)
    if not m:
        return None
    return (int(m.group(1)), int(m.group(2)))


def scene_classes(py: Path) -> set[str]:
    try:
        tree = ast.parse(py.read_text(errors="replace"))
    except Exception:
        return set()
    return {n.name for n in ast.walk(tree) if isinstance(n, ast.ClassDef)}


def index_entry(ent: Path):
    src = ent / "source"
    if not src.is_dir():
        return None, "no source dir"
    vids = {}
    for mp4 in src.glob("**/videos/*/*/*.mp4"):
        q = mp4.parent.name
        mod = mp4.parent.parent.name
        qk = quality_key(q)
        if qk is None or "partial_movie_files" in mp4.parts:
            continue
        vids.setdefault(qk, {}).setdefault(mod, set()).add(mp4.stem)
    if not vids:
        return None, "no rendered scene videos"
    best = max(vids)  # highest resolution, then highest frame rate
    pys = [p for p in src.glob("**/*.py") if "media" not in p.parts[len(src.parts):][:1]]
    classes_anywhere = set()
    for p in pys:
        classes_anywhere |= scene_classes(p)
    scenes = []
    for mod, names in sorted(vids[best].items()):
        cands = sorted((p for p in pys if p.stem == mod), key=lambda p: (len(p.parts), str(p)))
        if not cands:
            continue
        script = cands[0]
        for name in sorted(names):
            if name in classes_anywhere:
                scenes.append({"script": str(script.relative_to(ent)), "scene": name})
    if not scenes:
        return None, "rendered videos match no script class"
    w, fps = best
    res = {2160: (3840, 2160), 1440: (2560, 1440), 1080: (1920, 1080), 720: (1280, 720),
           480: (854, 480)}.get(w, (int(w * 16 / 9), w))
    return {"fps": fps, "res": res, "scenes": scenes}, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("root")
    ap.add_argument("scratch")
    ap.add_argument("--n", type=int, default=60)
    ap.add_argument("--seed", type=int, default=20261210)
    a = ap.parse_args()
    root, scratch = Path(a.root), Path(a.scratch)
    scratch.mkdir(parents=True, exist_ok=True)
    ents = sorted(p for p in root.iterdir() if p.is_dir() and not p.name.startswith("_"))
    index, skipped = {}, {}
    for e in ents:
        rec, why = index_entry(e)
        if rec:
            index[e.name] = rec
        else:
            skipped[e.name] = why
    (scratch / "index.json").write_text(json.dumps({"entries": index, "skipped": skipped}, indent=1))
    names = sorted(index)
    rng = random.Random(a.seed)
    order = rng.sample(names, len(names))
    sample = []
    for k, name in enumerate(order):
        rec = index[name]
        sc = rng.choice(rec["scenes"])
        sample.append({"idx": k, "entry": name, "script": sc["script"], "scene": sc["scene"],
                       "fps": rec["fps"], "res": rec["res"], "n_scenes_in_entry": len(rec["scenes"])})
    (scratch / "sample.json").write_text(json.dumps({"seed": a.seed, "n_entries_total": len(ents),
                                                     "n_eligible": len(names), "order": sample}, indent=1))
    reasons = {}
    for why in skipped.values():
        reasons[why] = reasons.get(why, 0) + 1
    print(f"entries {len(ents)}, eligible {len(names)}, skipped {reasons}")


if __name__ == "__main__":
    main()
