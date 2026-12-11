"""Static bound for the census: a video whose source scripts never name a way to attach an
updater (the release's own updater-adding classes included) cannot put a live updater on a
copy, so its files need no run. Writes pick-census.json (the units to run) and prefilter.json."""
import hashlib, json, os, re, sys
from pathlib import Path
ROOT = Path("~/.local/share/palladion-manim-ref").expanduser()
PAT = re.compile(r"add_updater|always_redraw|f_always|\balways\(|always_shift|always_rotate|turn_animation_into_updater|"
                 r"cycle_animation|TracedPath|AnimatedBoundary|\bGraph\(|DiGraph\(|Polyhedron|Tetrahedron|Octahedron|"
                 r"Icosahedron|Dodecahedron|\bVariable\(|start_submobject_movement|nudge_updater|\.updaters\b|"
                 r"begin_ambient_camera_rotation|begin_3dillusion_camera_rotation")
C = re.compile(r"def construct\(self")
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))
units, seen, keep_v = [], set(), {}
for v in names:
    sd = ROOT / v / "source"
    if not sd.is_dir():
        continue
    hit = False
    files = []
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in Path(dp).relative_to(sd).parts:
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py"):
                continue
            src = (Path(dp) / fn).read_text(errors="replace")
            if PAT.search(src):
                hit = True
            if fn != "scene_checks.py" and C.search(src):
                files.append((str((Path(dp) / fn).relative_to(sd)), hashlib.sha1(src.encode()).hexdigest()))
    for rel, h in files:
        if h in seen:
            continue
        seen.add(h)
        units.append((v, rel, h, hit))
kept = [[v, rel, []] for v, rel, h, hit in units if hit]
json.dump(kept, open("pick-census.json", "w"))
json.dump({"videos": len(names), "unique_files": len(units), "kept": len(kept), "pattern": PAT.pattern}, open("prefilter.json", "w"), indent=1)
print(len(names), "videos;", len(units), "unique files;", len(kept), "in videos that name an updater")
