"""Draw whole math reference scenes for porting; never imports or renders their source."""
import argparse
import ast
import hashlib
import json
import re
import subprocess
import warnings
from dataclasses import asdict, dataclass
from pathlib import Path

import numpy as np


@dataclass(frozen=True)
class Shot:
    project: str
    scene: str
    line: int
    plays: int
    tags: tuple[str, ...]


SLOTS = ("camera", "plot", "moving_label", "matching", "redraw", "ordinary", "ordinary")
SEED = "c11-math-v1"


def cohort(project):
    chapter = re.fullmatch(r"(amc10|calcab|calcbc|linalg|ranal)-u[0-9]+c[0-9]+-[a-z0-9-]+", project)
    # A1: reserve the whole disc-method chapter. The other two series are not in scope.
    if not chapter or project.startswith("calcab-u8c05-"):
        return None
    return "holdout" if chapter[1] == "amc10" else "development"


def features(construct):
    labels, frames, calls, tags = set(), {"self.camera.frame"}, [], set()
    for node in ast.walk(construct):
        if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name):
            name, value = node.targets[0].id, node.value
            if isinstance(value, ast.Attribute) and ast.unparse(value) == "self.camera.frame":
                frames.add(name)
            # Look through chained layout calls such as Tex(...).next_to(...).
            while isinstance(value, ast.Call) and isinstance(value.func, ast.Attribute):
                value = value.func.value
            if isinstance(value, ast.Call) and isinstance(value.func, ast.Name):
                if value.func.id in {"MathTex", "Tex", "Text", "DecimalNumber", "Integer", "MarkupText"}:
                    labels.add(name)
        elif isinstance(node, ast.Call):
            calls.append(node.func)

    names = {fn.id if isinstance(fn, ast.Name) else fn.attr for fn in calls
             if isinstance(fn, (ast.Name, ast.Attribute))}
    if names & {"move_camera", "begin_ambient_camera_rotation"}:
        tags.add("camera")
    if names & {"TransformMatchingTex", "TransformMatchingShapes"}:
        tags.add("matching")
    if names & {"always_redraw", "add_updater"}:
        tags.add("redraw")
    if "plot" in names:
        tags.add("plot")

    plays = 0
    for fn in calls:
        if not isinstance(fn, ast.Attribute):
            continue
        if fn.attr == "play" and isinstance(fn.value, ast.Name) and fn.value.id == "self":
            plays += 1
        if isinstance(fn.value, ast.Attribute) and fn.value.attr == "animate":
            target = ast.unparse(fn.value.value)
            if target in frames:
                tags.add("camera")
            if target in labels and fn.attr in {"move_to", "shift", "next_to", "to_edge", "set_x", "set_y"}:
                tags.add("moving_label")
    if not tags and 2 <= plays <= 8 and names & {"at", "wait", "cue", "hold"}:
        tags.add("ordinary")
    return plays, tuple(sorted(tags))


def scenes(project, source):
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", SyntaxWarning)  # TeX escapes in historical scripts
        tree = ast.parse(source)
    for cls in tree.body:
        if isinstance(cls, ast.ClassDef):
            methods = {m.name: m for m in cls.body if isinstance(m, ast.FunctionDef)}
            for name in ("construct", "body", "build", "beat_body", "build_beat"):
                if name in methods:
                    yield Shot(project, cls.name, cls.lineno, *features(methods[name]))
                    break


def choose(pool, slots=SLOTS):
    draw = []
    used = set()
    for split in ("development", "holdout"):
        for slot in slots:
            def rank(shot):
                key = f"{SEED}/{slot}/{shot.project}"
                return (hashlib.sha256(key.encode()).digest(),
                        hashlib.sha256(f"{key}/{shot.scene}".encode()).digest())

            candidates = (s for s in pool if cohort(s.project) == split and slot in s.tags
                          and s.project not in used)
            shot = min(candidates, key=rank, default=None)
            if shot is None:
                raise ValueError(f"unfilled {split} slot: {slot}")
            used.add(shot.project)
            draw.append((slot, shot))
    return draw


def changes(y):
    delta = np.abs(np.diff(y.astype(np.int16), axis=0))
    cells = np.count_nonzero(delta >= 16, axis=(1, 2))
    quiet = int(np.count_nonzero(cells == 0))
    broad = int(np.count_nonzero(cells * 100 >= y[0].size))
    return {"quiet": quiet, "local": len(cells) - quiet - broad, "broad": broad}


MOVIES = "media/videos/scenes/1080p30"


def inventory(root, *, split=None):
    pool, seen = [], set()
    projects = sorted(row["id"] for row in json.loads((root / "index.json").read_text()))
    for project in projects:
        if not cohort(project) or (split is not None and cohort(project) != split):
            continue
        key = tuple(project.split("-", 2)[:2])
        if key in seen:
            raise ValueError(f"duplicate chapter: {project}")
        seen.add(key)
        source = root / project / "source"
        script = source / "scenes.py"
        if script.is_file() and (source / MOVIES).is_dir():
            for shot in scenes(project, script.read_bytes()):
                if (source / MOVIES / f"{shot.scene}.mp4").is_file():
                    pool.append(shot)
    return pool


def probe(movie):
    info = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
        "stream=width,height,r_frame_rate,nb_frames,duration", "-of", "json", movie,
    ])
    stream, = json.loads(info)["streams"]
    if (stream["width"], stream["height"], stream["r_frame_rate"]) != (1920, 1080, "30/1"):
        raise ValueError(f"expected 1080p30: {movie.name}")
    frames = int(stream["nb_frames"])
    if frames <= 0:
        raise ValueError(f"empty movie: {movie.name}")
    return frames, float(stream["duration"])


def measure(movie):
    frames, seconds = probe(movie)
    raw = subprocess.check_output([
        "ffmpeg", "-v", "error", "-xerror", "-nostdin", "-filter_threads", "1",
        "-threads", "2", "-hwaccel", "none", "-i", movie, "-map", "0:v:0", "-vf",
        r"select=not(mod(n\,6)),extractplanes=y,scale=320:180:flags=area+accurate_rnd+bitexact",
        "-fps_mode", "passthrough", "-f", "rawvideo", "-",
    ])
    y = np.frombuffer(raw, dtype=np.uint8).reshape((frames + 5) // 6, 180, 320)
    return {"frames": frames, "seconds": seconds, "intervals": changes(y)}


def manifest(root):
    pool = inventory(root)
    result = {"seed": SEED, "inventory_sha256": hashlib.sha256(
        json.dumps([asdict(s) for s in pool], sort_keys=True).encode()).hexdigest()}
    for split in ("development", "holdout"):
        group = [s for s in pool if cohort(s.project) == split]
        result[split] = {
            "projects": len({s.project for s in group}), "scenes": len(group),
            "tag_counts": {tag: sum(tag in s.tags for s in group) for tag in dict.fromkeys(SLOTS)},
            "shots": [],
        }
    for slot, shot in choose(pool):
        source = root / shot.project / "source"
        movie = source / MOVIES / f"{shot.scene}.mp4"
        result[cohort(shot.project)]["shots"].append({
            "slot": slot, **asdict(shot), **measure(movie),
            "script_sha256": hashlib.sha256((source / "scenes.py").read_bytes()).hexdigest(),
            "movie_sha256": hashlib.sha256(movie.read_bytes()).hexdigest(),
        })
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference_root", type=Path)
    print(json.dumps(manifest(parser.parse_args().reference_root), indent=2))
