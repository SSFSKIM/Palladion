"""Each play and wait of S14_P14Solve under the pinned release: ordinal, kind, start time, run time,
frames at 30 fps (V10, local)."""
import json, sys
sys.path.insert(0, ".")
from manim import config, Scene
config.dry_run, config.disable_caching, config.verbosity, config.frame_rate = True, True, "ERROR", 30
config.pixel_width, config.pixel_height = 1920, 1080
log = []
_play, _wait = Scene.play, Scene.wait
def play(self, *a, **k):
    t0 = self.renderer.time; r = _play(self, *a, **k)
    log.append({"i": len(log), "kind": "play", "names": [type(x).__name__ for x in a], "t0": t0, "dt": self.renderer.time - t0}); return r
def wait(self, *a, **k):
    t0 = self.renderer.time; r = _wait(self, *a, **k)
    log.append({"i": len(log), "kind": "wait", "t0": t0, "dt": self.renderer.time - t0}); return r
Scene.play, Scene.wait = play, wait
import scenes
scenes.S14_P14Solve().render()
json.dump(log, open("timeline.json", "w"), indent=0)
for e in log: print(e["i"], e["kind"], e.get("names", ""), round(e["t0"], 4), round(e["dt"], 4), round(e["t0"] * 30, 2))
