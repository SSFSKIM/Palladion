"""walk.py with a stand-in build: a package whose picture shows what a slot held is found and its slot named, one that isn't drawn fails
the run, what the engine says it can't light is no fault, and a run without its controls fails. No GPU."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

WALK = Path(__file__).with_name("walk.py")

# Frames of four bytes. `bad` shows slot "n7.words"; `gone` isn't drawn; `lit` has no way with all its light; `twice` changes by itself.
PALLADION = '''#!{python} -IS
import json, os, sys, pathlib
if sys.argv[1] == "daemon": sys.exit(0)
command, package, rest = sys.argv[1], pathlib.Path(sys.argv[2]).stem, sys.argv[3:]
value = lambda name: rest[rest.index(name) + 1] if name in rest else ""
env = os.environ
if package == "gone": sys.exit("palladion: pipeline 'sky.csJoin' is pushed a null pointer in sides")
if package == "burns" and value("--frames") != "99999999": sys.exit("palladiond pid 7 went away while running job 1; it lost the GPU")
if package == "torn" and value("--frames") != "99999999":  # drawn twice, and not again
    count = pathlib.Path(sys.argv[2] + ".drawn")
    count.write_bytes(count.read_bytes() + b"." if count.exists() else b".")
    if len(count.read_bytes()) > 2: sys.exit("palladion: it cannot fit")
if package == "large" and value("--frames") != "99999999":
    first = pathlib.Path(sys.argv[2] + ".drawn")
    if not first.exists(): sys.exit((first.touch(), "palladion: it cannot fit")[1])
if value("--light") and package == "lit": sys.exit("palladion: ALL_LIGHT_UNSUPPORTED: not yet")
if value("--frames") == "99999999": sys.exit("palladion: frame 99999999 is outside the scene's 30 frames")
out = pathlib.Path(value("--out")); out.mkdir(parents=True)
if command == "chunks":
    (out / "0.mp4").write_bytes(env["PALLADION_GPU_FILL_LIVES"].encode() if package == "found" and value("--bits") == "10" else b"film")
    sys.exit((out / "film.mkv").write_bytes(str(os.getpid()).encode()) and 0)
assert env["PALLADION_FRAME_PATH"] == "loop" and env.get("PALLADION_GPU_FILL_SLOTS") != "/another"
words = dict.fromkeys(("a.words", "n7.words", "z"), env["PALLADION_GPU_FILL_LIVES"])
if "PALLADION_GPU_FILL_SLOTS" in env and {fills}:
    path = pathlib.Path(env["PALLADION_GPU_FILL_SLOTS"])
    first, *named = path.read_text().splitlines()
    words.update((n, first) for n in named)
    pathlib.Path(str(path) + ".filled").write_text("".join(n + "\\n" for n in words))
frames = []
for f in value("--frames").split(","):
    shown = int(words["n7.words"], 0) if package == "bad" and f == "0" and "--edges" in rest else os.getpid() if package in ("twice", "torn") else 7
    (out / f).write_bytes(shown.to_bytes(4, "little"))
    if package == "short" and f != "0": continue
    frames.append(dict(frame=int(f), file=f))
(out / "frames.json").write_text(json.dumps(dict(frames=frames)))
'''


class Walk(unittest.TestCase):
    def setUp(self):
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home = Path(home.name)

    def walk(self, *packages, control="[  PASSED  ] 1 test.", fills=True, names=True, made={}, more=()):
        at = self.home / "packages"
        for d in ("bin", "keep"):
            (at / d).mkdir(parents=True, exist_ok=True)
        for name in packages:
            (at / "keep" / f"{name}.pldn").touch()
        (at / "made.json").write_text(json.dumps({"head": "a head", "only": ".", "missing": [], "packages": sorted(p.name for p in (at / "keep").iterdir())} | made))
        for name, text in {"palladion": PALLADION.format(python=sys.executable, fills=fills), "palladiond": "PALLADION_GPU_FILL_SLOTS" if names else "", "graph-check": f"#!{sys.executable}\nprint({control!r})\n"}.items():
            (at / "bin" / name).write_text(text)
            (at / "bin" / name).chmod(0o755)
        done = subprocess.run([sys.executable, "-B", WALK, "--packages", at, "--out", self.home / "out", "--size", "1x1", *more], capture_output=True, text=True, env=os.environ | {"PALLADION_GPU_FILL_SLOTS": "/another"})
        return done.returncode, done.stdout + done.stderr

    def test_all_is_well(self):
        code, said = self.walk("circle_area", "lit")
        self.assertEqual(code, 0, said)
        self.assertIn("refused by name: lit light", said)
        self.assertIn("1 refused by name, 12 the same", said)

    def test_a_picture_that_shows_a_slot(self):
        code, said = self.walk("bad", "good", more=["--ways", "areas,film"])
        self.assertEqual(code, 1, said)
        self.assertIn("differs: bad areas: 1 of 14 frames: 0 (1 pixels, by up to", said)
        self.assertIn("bad areas 0 shows: slot 'n7.words', one of 3", said)
        self.assertEqual(sorted(p.name for p in (self.home / "out").iterdir()), ["bad.areas.0.0x3E800001", "bad.areas.0.0xDEADBEEF"])

    def test_a_film_that_shows_a_slot(self):
        code, said = self.walk("circle_area", "found")
        self.assertEqual(code, 1, said)
        self.assertIn("differs: found chunks10: 1 of 2 frames: 0.mp4", said)
        self.assertIn("1 differs, 15 the same", said)

    def test_what_changes_by_itself_is_said_to(self):
        code, said = self.walk("twice", more=["--ways", "sharp"])
        self.assertEqual(code, 1, said)
        self.assertIn("another under the same pattern too", said)

    def test_a_package_that_is_not_drawn(self):
        code, said = self.walk("gone", "good", more=["--ways", "steps"])
        self.assertEqual(code, 1, said)
        self.assertIn("not drawn: gone steps: exit 1: palladion: pipeline 'sky.csJoin' is pushed a null pointer in sides", said)

    def test_less_than_was_asked_for(self):
        code, said = self.walk("short", more=["--ways", "sharp"])
        self.assertEqual(code, 1, said)
        self.assertIn("not drawn: short sharp: 1 frames for 14", said)
        code, said = self.walk("good", made={"missing": ["bench"]}, more=["--ways", "sharp", "--only", "good"])
        self.assertEqual(code, 1, said)
        self.assertIn("NOT MADE, so not drawn: bench", said)
        for made in ({"only": "good"}, {"packages": ["good.pldn", "gone.pldn"]}):
            code, said = self.walk("good", made=made)
            self.assertEqual(code, 1, said)
            self.assertIn("not every package is in", said)

    def test_a_card_that_is_lost(self):
        code, said = self.walk("burns", "good", more=["--ways", "sharp"])
        self.assertEqual(code, 1, said)
        self.assertIn("lost: burns sharp: palladiond pid 7 went away while running job 1; it lost the GPU", said)
        self.assertIn("drawn alone, lost: burns sharp: palladiond pid 7 went away", said)
        self.assertIn("1 lost, 1 the same", said)

    def test_a_card_that_others_had_filled(self):
        code, said = self.walk("circle_area", "large", more=["--ways", "sharp"])
        self.assertEqual(code, 0, said)
        self.assertIn("not drawn: large sharp: exit 1: palladion: it cannot fit", said)
        self.assertIn("drawn alone, the same: large sharp", said)

    def test_a_difference_stays_one_though_no_third_draw_is_to_be_had(self):
        code, said = self.walk("circle_area", "torn", more=["--ways", "sharp"])
        self.assertEqual(code, 1, said)
        self.assertIn("(not drawn a third time)", said)
        self.assertIn("1 differs, 1 the same", said)

    def test_no_control_no_pass(self):
        self.assertIn("DOESN'T SHOW", self.walk("good", control="[  FAILED  ] 1 test", more=["--ways", "sharp"])[1])
        for how in (dict(control="[  SKIPPED ] 1 test\n[  PASSED  ] 0 tests."), dict(fills=False)):
            code, said = self.walk("good", more=["--ways", "sharp"], **how)
            self.assertEqual(code, 1, said)
            self.assertIn("NO CONTROL", said)

    def test_a_build_that_names_no_slots(self):
        code, said = self.walk("bad", fills=False, names=False, more=["--ways", "areas"])
        self.assertIn("this build names no slots, so it isn't shown", said)
        self.assertIn("bad areas 0 shows: this build names no slots", said)
        code, said = self.walk("good", fills=False, names=False, more=["--ways", "areas", "--only", "good"])
        self.assertEqual(code, 0, said)

    def test_a_way_nobody_has(self):
        self.assertEqual(self.walk("good", more=["--ways", "sideways"])[0], 2)
        self.assertEqual(self.walk("good", more=["--also", "scene.py"])[0], 2)  # there are packages already


if __name__ == "__main__":
    unittest.main()
