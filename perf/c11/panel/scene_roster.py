"""Enumerate base clips across production layouts, independent of chapter repairs."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import re

from . import masters, sample


def locate(source, project):
    candidates = []
    for base in (Path("."), Path("chapter")):
        script = base/"scenes.py"
        if not (source/script).is_file():
            continue
        names = sorted(s.scene for s in sample.scenes(project, (source/script).read_bytes())
                       if re.fullmatch(r"S[0-9]+[a-z]?_.+", s.scene))
        for name in (sample.MOVIES, "final_scenes", "renders_1080p30", "renders/1080p30",
                     "renders", "final_renders", "final_parts"):
            movies = base/name
            clips = sorted(p.stem for p in (source/movies).glob("*.mp4") if p.is_file())
            if names and names == clips:
                candidates.append((script, movies, names))
    if len(candidates) != 1:
        raise ValueError(f"{project}: ambiguous or absent complete layout: {candidates}")
    return candidates[0]


def draw(roster):
    def rank(name):
        return hashlib.sha256(("c11-science-v1/"+name).encode()).digest()
    result = {}
    for series in ("ap1", "ap2", "apchem"):
        p = min((p for p in roster if p.startswith(series+"-")), key=rank)
        result[p] = min((c[0] for c in roster[p]["clips"]), key=lambda n: rank(p+"/"+n))
    return result


def collect(root):
    for row in masters.load():
        p = row["project"]
        source = root/p/"source"
        script, movies, names = locate(source, p)
        old = []
        clips = []
        for name in names:
            path = source/movies/(name+".mp4")
            n, _ = sample.probe(path)
            with path.open("rb") as f:
                sha = hashlib.file_digest(f, "sha256").hexdigest()
            clips.append([name, n, sha])
            legacy = source/sample.MOVIES/path.name
            if (source/"scenes.py").is_file() and legacy.is_file():
                with legacy.open("rb") as f:
                    old.append([name, hashlib.file_digest(f, "sha256").hexdigest() == sha])
        yield dict(project=p, script=str(script), folder=str(movies), old=old, clips=clips,
                   script_sha256=hashlib.sha256((source/script).read_bytes()).hexdigest())


ARCHIVE = "f0e503ab326e4f6cfd2fc3709e12ba0345db3bf4bf2b908a6392a13d165b3f24"


def load():
    raw = gzip.decompress(Path(__file__).with_name("scene-roster.jsonl.gz").read_bytes())
    if hashlib.sha256(raw).hexdigest() != ARCHIVE:
        raise ValueError("changed base roster")
    rows = list(map(json.loads, raw.splitlines()))
    if [r["project"] for r in rows] != [r["project"] for r in masters.load()]:
        raise ValueError("master coverage changed")
    return {r["project"]: r for r in rows}


def summary(roster):
    released = {r["project"]: r["final"]["video"]["frames"] for r in masters.load()}

    def describe(group):
        lengths = {r["project"]: sum(c[1] for c in r["clips"]) for r in group}
        return dict(chapters=len(group), missing=sum(not r["old"] for r in group),
                    partial=sum(0 < len(r["old"]) < len(r["clips"]) for r in group),
                    old_changed=sum(not match for r in group for _, match in r["old"]),
                    old_clips=sum(len(r["old"]) for r in group),
                    clips=sum(len(r["clips"]) for r in group), frames=sum(lengths.values()),
                    different_length=sum(count != released[p] for p, count in lengths.items()))

    groups = {}
    for p, row in roster.items():
        groups.setdefault(p.split("-")[0], []).append(row)
    return dict(all=describe(roster.values()), **{k: describe(v) for k, v in groups.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--collect", type=Path)
    args = parser.parse_args()
    if args.collect:
        for r in collect(args.collect):
            print(json.dumps(r, separators=(",", ":")))
    else:
        data = load()
        print(json.dumps(dict(picks=draw(data), summary=summary(data)), indent=2))
