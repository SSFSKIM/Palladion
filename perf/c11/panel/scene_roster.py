"""Enumerate base clips across production layouts, independent of chapter repairs."""
from pathlib import Path
import re

from . import sample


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
