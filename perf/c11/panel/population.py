"""Census the development movies and draw two whole shots per chapter without tag filters."""
import argparse
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
from statistics import mean, variance
import sys

if __package__:
    from . import sample
else:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import sample

SEED = "c11-math-chapters-v1"


def draw(pool):
    groups = defaultdict(dict)
    for shot in pool:
        if sample.cohort(shot.project) != "development" or shot.scene in groups[shot.project]:
            raise ValueError("foreign or duplicate shot")
        groups[shot.project][shot.scene] = shot

    def rank(s):
        return hashlib.sha256(f"{SEED}/{s.project}/{s.scene}".encode()).digest()

    if not groups or any(len(group) < 2 for group in groups.values()):
        raise ValueError("need at least two scenes per chapter")
    return {p: sorted(groups[p].values(), key=rank)[:2] for p in sorted(groups)}


def estimate(chapters):
    """Stratified total and estimated standard error, not between-production uncertainty."""
    total = var = 0
    for size, pair in chapters:
        if len(pair) != 2 or size < 2:
            raise ValueError("missing chapter observations")
        total += size * mean(pair)
        var += size * (size - 2) * variance(pair) / 2
    return total, math.sqrt(var)


def _check_size(projects, scenes):
    reference = json.loads(Path(__file__).with_name("manifest.json").read_text())["development"]
    if (projects, scenes) != (reference["projects"], reference["scenes"]):
        raise ValueError("changed development population")


def census(root):
    pool = sample.inventory(root, split="development")
    selected = draw(pool)
    _check_size(len(selected), len(pool))
    chapters = []
    for project, pair in selected.items():
        source = root / project / "source"
        shots = [s for s in pool if s.project == project]
        frames = {}
        movies = {}
        for s in shots:
            path = source / sample.MOVIES / (s.scene + ".mp4")
            frames[s], _ = sample.probe(path)
            with path.open("rb") as f:
                movies[s] = hashlib.file_digest(f, "sha256").hexdigest()
        untagged = [s for s in shots if not s.tags]
        ordinary = [s for s in shots if "ordinary" in s.tags]
        inventory = [(s.scene, frames[s], movies[s]) for s in shots]
        chapters.append(dict(project=project, scenes=len(shots), frames=sum(frames.values()),
            untagged=len(untagged), untagged_frames=sum(frames[s] for s in untagged),
            ordinary=len(ordinary), ordinary_frames=sum(frames[s] for s in ordinary),
            script_sha256=hashlib.sha256((source / "scenes.py").read_bytes()).hexdigest(),
            inventory_sha256=hashlib.sha256(json.dumps(sorted(inventory)).encode()).hexdigest(),
            shots=[dict(scene=s.scene, line=s.line, plays=s.plays, tags=s.tags, frames=frames[s],
                        movie_sha256=movies[s]) for s in pair]))
    return chapters


def summary(chapters):
    projects = {c["project"] for c in chapters}
    if (len(projects) != len(chapters) or any(sample.cohort(p) != "development" for p in projects)
            or any(len({s["scene"] for s in c["shots"]}) != 2 for c in chapters)):
        raise ValueError("duplicate, missing or foreign chapter or shot")
    totals = {k: sum(c[k] for c in chapters) for k in
              ("scenes", "frames", "untagged", "untagged_frames", "ordinary", "ordinary_frames")}
    _check_size(len(chapters), totals["scenes"])
    shots = [s for c in chapters for s in c["shots"]]
    projected, se = estimate((c["scenes"], [s["frames"] for s in c["shots"]]) for c in chapters)
    return dict(seed=SEED, projects=len(chapters), population=totals, selected=len(shots),
                selected_untagged=sum(not s["tags"] for s in shots), selected_frames=sum(s["frames"] for s in shots),
                estimated_total_frames=projected, estimated_se_frames=round(se, 2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference_root", type=Path, nargs="?", help="regenerate from source instead of summarizing")
    args = parser.parse_args()
    if args.reference_root:
        for chapter in census(args.reference_root):
            print(json.dumps(chapter, separators=(",", ":")))
    else:
        rows = Path(__file__).with_name("population.jsonl").read_text().splitlines()
        print(json.dumps(summary([json.loads(row) for row in rows]), indent=2))
