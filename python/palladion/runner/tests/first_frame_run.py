"""Runs the scene script of `argv` with the drawing stood in for (tests/test_first_frame.py): a
GPU's part is a file with the frame's `pld-ir` key in it, and a line in `drawn.txt`."""

import json
import os
import runpy
import subprocess
import sys

from palladion import runner
from palladion.timeline import solve


def render_key(self, package, preset, size, index, renderer=""):
    self.report["jobs"].append({"job": "keys", "ok": True})
    return json.loads(subprocess.run([solve.tool(), "keys", str(package), "--frames", f"{index}:{index + 1}"],
                                     capture_output=True, text=True, check=True).stdout)["frame_key"]


def frame(self, package, out, preset, size, at, *, cache=True):
    index, _ = self._on_screen(at)
    key = render_key(self, package, preset, size, index)
    self.report["jobs"][-1] = {"job": "frame", "ok": True, "frame": index, "render_key": key}
    out.write_text(key)
    with open(self.out / "drawn.txt", "a") as f:
        f.write(f"{os.getpid() == MAIN} {key}\n")
    print(f"palladion: frame {index}", file=sys.stderr, flush=True)
    return True


MAIN = os.getpid()
runner.Runner.frame, runner.Runner.render_key = frame, render_key
sys.argv = sys.argv[1:]
runpy.run_path(sys.argv[0], run_name="__main__")
