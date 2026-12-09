"""A scene's entity-id checks (C1 FD5): `palladion pick` at each point its picks.json lists.

picks.json holds {"picks": [{"frame": N, "at": [u, v], "key": "<node key>" or null}]}, where
(u, v) is a point of the output frame as a fraction of its width and height from the top-left,
so one list holds at any `--size`; null is the background. A pick passes when the pixel under
the point names the key, with the scene's file and a line, or names nothing for null.

    python3 examples/tools/picks.py RUN_DIR PICKS_JSON   # writes RUN_DIR/picks.json; exit 0 on pass

RUN_DIR is a run's output with its package (`*.pldn`), frames.json, whose size the picks are
made at, and report.json, whose preset they are made under. `replay_check.py` calls `check` on
its first run.
"""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build" / "release" / "bin"


def check(package: Path, picks: Path, width: int, height: int, preset: str,
          env: dict | None = None) -> tuple[list[dict], list[str]]:
    """Each pick's result and the failures, at a `width` x `height` output under `preset`."""
    package = package.resolve()  # the CLI runs from /
    got_all, failures = [], []
    for want in json.loads(picks.read_text())["picks"]:
        u, v = want["at"]
        x, y = min(int(u * width), width - 1), min(int(v * height), height - 1)
        p = subprocess.run([str(BIN / "palladion"), "pick", str(package), "--frame", str(want["frame"]), "--at",
                            f"{x},{y}", "--size", f"{width}x{height}", "--preset", preset], cwd="/", env=env, capture_output=True, text=True)
        if p.returncode != 0:
            failures.append(f"palladion pick exited {p.returncode}: {p.stderr.strip()[-2000:]}")
            break
        [got] = json.loads(p.stdout)["picked"]
        got_all.append({"want": want, "got": got})
        where = f"frame {want['frame']} at ({u}, {v}), pixel {x},{y} of {width}x{height} under {preset}"
        if want["key"] is None and got["entity"] != 0:
            failures.append(f"{where}: expected the background, got {got}")
        elif want["key"] is not None and (got.get("key") != want["key"] or not str(got.get("file", "")).endswith("scene.py")
                                          or got.get("line", 0) <= 0):
            failures.append(f"{where}: expected {want['key']!r} at a line of scene.py, got {got}")
    return got_all, failures


def main() -> int:
    run, picks = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
    [package] = run.glob("*.pldn")
    frames = json.loads((run / "frames.json").read_text())
    preset = json.loads((run / "report.json").read_text())["preset"]
    got, failures = check(package, picks, frames["width"], frames["height"], preset)
    (run / "picks.json").write_text(json.dumps({"picks": got, "failures": failures}, indent=2) + "\n")
    print(f"picks: {len(got) - len(failures)} of {len(json.loads(picks.read_text())['picks'])} passed "
          f"at {frames['width']}x{frames['height']} under {preset}", flush=True)
    for f in failures:
        print(f"picks:   {f}", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
