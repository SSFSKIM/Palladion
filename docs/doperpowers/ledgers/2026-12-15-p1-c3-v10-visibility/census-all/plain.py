"""The bare release, for the census's release errors (M1 for V10, 2026-12-16): a scene the rider's run records as an
error is run again through the pinned release with admit.py's guards (no network, no program but TeX, the scene's own
os._exit an error), its config (dry run, 1920x1080 at 30 fps) and its raster stub, and none of its hooks. The same
error here is the release's own (release-error); no error here means the rider caused it (crash).

    <pinned venv>/bin/python -I -B plain.py WORK MEDIA MODULE OUT SCENE"""
import importlib.util
import json
import os
import pathlib
import socket
import subprocess
import sys

WORK, MEDIA, MODULE, OUT, SCENE = sys.argv[1:6]
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def _no_network(*a, **k):
    raise OSError("the instrument has no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("the instrument starts no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("the instrument starts no program"))
os._exit = lambda code=0: (_ for _ in ()).throw(SystemExit(f"os._exit({code}) from the scene's own check"))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
assert manim.__version__ == "0.20.1"


def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    self.time += int(duration / dt) * dt


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


out = open(OUT, "a")
os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
settle()
np.random.seed(0)
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
try:
    spec.loader.exec_module(module)
except BaseException as e:  # noqa: BLE001
    out.write(json.dumps({"t": "plain", "scene": SCENE, "error": "module " + type(e).__name__ + ": " +
                          (str(e).splitlines() or [""])[0][:200]}) + "\n")
    sys.exit(0)
cls = vars(module).get(SCENE)
settle()
np.random.seed(0)
err = None
try:
    cls().render()
except BaseException as e:  # noqa: BLE001
    err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
out.write(json.dumps({"t": "plain", "scene": SCENE, "error": err}) + "\n")
