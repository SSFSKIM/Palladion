"""AD18: the values text file of one play from its two runs' JSON (ad18_play.py, MODE release and perprop).

    python3 ad18_values.py OUT TAG > TAG-values.txt"""
import json
import sys
from pathlib import Path

OUT, TAG = Path(sys.argv[1]), sys.argv[2]
R = {m: json.load(open(OUT / f"{TAG}-{m}.json")) for m in ("release", "perprop")}
a = R["release"]
assert a["manim"] == R["perprop"]["manim"] and a["frames"] == R["perprop"]["frames"]
n, fps = a["frames"], a["fps"]
t0 = a["plays"][a["play"]]["t0"]
nxt = a["plays"][a["play"] + 1] if len(a["plays"]) > a["play"] + 1 else None
print(f"manim.__version__ = {a['manim']} (the pinned release, read from the run's environment)")
print(f"{TAG}: scene {a['scene']}, {a['module']}:{a['line']}, play {a['play']} (0-based; every renderer play, "
      f"self.play and self.wait alike)")
print(f"the play: {', '.join(a['target_what'])}; {a['plays'][a['play']]['kw']}; N = {n} frames at {fps} fps, "
      f"scene time {t0:.4f} s to {t0 + n / fps:.4f} s")
print(f"the fourth frame: {a['after_how']}" + (f" (play {nxt['play']}, {a['module']}:{nxt['line']}, {nxt['what']})"
                                               if nxt and a["after_how"].startswith("next") else ""))
print("  its pixels against the state drawn the moment the play returned, largest channel difference: "
      + ", ".join(f"{m} {R[m]['after_vs_return_max_pixel_diff']}" for m in R))
print("release: the play as written. perprop: only this play replaced by ad18_play.py's hand-written equivalent "
      "(each animation's own rate on the properties it changes, nothing else reset).")
print("columns: the writers golden's (tests/parity/generators/writers.py): centre and box over the object's whole "
      "family; paint from its first member with points, Manim's stored sRGB-encoded components before Cairo clamps; "
      "in_family = in scene.get_mobject_family_members().")
print()
cols = a["columns"]
print(f"{'frame':<14} {'scene t':>8} {'object':<8} {'meaning':<8} " + " ".join(f"{c:>9}" for c in cols))
for i in range(4):
    for obj in a["saved"][i]["rows"]:
        for m in ("release", "perprop"):
            s = R[m]["saved"][i]
            k = s["frame"]
            t = t0 + k / fps if isinstance(k, int) else t0 + n / fps
            label = s["label"] + (f" k={k}" if isinstance(k, int) else "")
            print(f"{label:<14} {t:8.4f} {obj:<8} {m:<8} " + " ".join(f"{x:9.4f}" for x in s["rows"][obj]))
print()
print("the scene's plays up to the one after, as counted in the release run (index, source line, what, kwargs, "
      "scene time at its start):")
for p in a["plays"]:
    print(f"  {p['play']:>3}  {a['module']}:{p['line']}  {', '.join(p['what'])}  {p['kw'] or ''}  t={p['t0']:.4f}")
same = [p["line"] for p in a["plays"]] == [p["line"] for p in R["perprop"]["plays"]]
print(f"the perprop run counted the same plays at the same lines: {same}")
