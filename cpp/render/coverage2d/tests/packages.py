#!/usr/bin/env python3
"""Build the three videos and the illustration, as <name>.pldn in the directory given, from their
scenes with this checkout's engine: a stored package would stop opening at the next schema change."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "source/tests"))
import video  # noqa: E402

if len(sys.argv) != 2 or not Path(sys.argv[1]).is_dir():
    sys.exit("usage: packages.py DIRECTORY")
video.build_packages(video.SHOTS, Path(sys.argv[1]))
