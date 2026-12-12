"""A working copy of one video's `source` for AD18's runs, by owner_set.shadow's rules (tests/parity/registration):
the .py files copied, data files linked, no dotfile, no `media`; Manim's Tex and text caches copied (SVGs only).

    python -I -B ad18_shadow.py SOURCE BOX   -> BOX/work, BOX/media"""
import os, shutil, sys
from pathlib import Path

LINKED = {".json", ".txt", ".csv", ".tsv", ".svg", ".png", ".jpg", ".jpeg", ".npy", ".npz", ".yaml", ".yml", ".tex",
          ".wav", ".mp3", ".md", ".toml", ".cfg"}
source, box = Path(sys.argv[1]), Path(sys.argv[2])
work, media = box / "work", box / "media"
for dp, dns, fns in os.walk(source, followlinks=True):
    rel = Path(dp).relative_to(source)
    dns[:] = sorted(d for d in dns if not d.startswith(".") and d not in ("media", "__pycache__", "node_modules"))
    for fn in sorted(fns):
        if fn.startswith("."):
            continue
        src, dst = Path(dp) / fn, work / rel / fn
        if fn.lower().endswith(".py"):
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dst)
        elif Path(fn.lower()).suffix in LINKED:
            dst.parent.mkdir(parents=True, exist_ok=True)
            os.symlink(os.path.realpath(src), dst)
for cache in ("Tex", "texts"):
    (media / cache).mkdir(parents=True, exist_ok=True)
    for found in sorted(source.glob(f"media/**/{cache}")):
        for f in found.glob("*.svg"):
            if not (media / cache / f.name).exists():
                shutil.copyfile(f, media / cache / f.name)
print(work, media)
