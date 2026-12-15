"""A built lesson, not a timeline guessed from the SDK inputs."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from cube_shell import lesson

BUILD = Path("build") / os.getenv("CUBE_PRESET", "release")


def package(path, **options):
    lesson(**options).write_wire(path.with_suffix(".wire"))
    ir = BUILD / "cpp/ir/pld-ir"
    def run(*args):
        return subprocess.check_output([ir, *args], text=True)
    made = json.loads(run("build", path.with_suffix(".wire"), "-o", path))
    if json.loads(run("verify", path))["package_hash"] != made["package_hash"]:
        raise ValueError("package changed during build")
    return [json.loads(line) for line in run("keys", path, "--steps", "1").splitlines()]


class Lesson(unittest.TestCase):
    def test_isolated_intervals_and_revisions(self):
        with tempfile.TemporaryDirectory(prefix="c12-advisor-stream-shell-") as tmp:
            def render(name, **kwargs):
                return package(Path(tmp) / (name + ".pldn"), **kwargs)
            rows = render("base")
            self.assertEqual(len(rows), 180)
            # Six seconds: held, key intensity, key direction, one cube,
            # camera orbit, held. Meshes and lighting stop before the orbit.
            for start in (0, 150):
                self.assertEqual(len({r["frame_key"] for r in rows[start:start+30]}), 1)
            self.assertEqual(len({r["view"] for r in rows[:120]}), 1)
            for start in (30, 60, 90, 120):
                self.assertGreater(len({r["frame_key"] for r in rows[start:start+30]}), 24)
            self.assertGreater(len({r["view"] for r in rows[120:150]}), 24)
            self.assertEqual(len({r["overlay"] for r in rows}), 1)
            renumber = render("ids", renumber=True)
            self.assertEqual([r["frame_key"] for r in rows], [r["frame_key"] for r in renumber])
            change = render("light", revised=True)
            self.assertEqual([r["view"] for r in rows], [r["view"] for r in change])
            self.assertNotEqual(rows[50]["frame_key"], change[50]["frame_key"])

            probe = BUILD / "cpp/render/view3d/pld-cube-shell"
            rows = subprocess.check_output([probe, Path(tmp)/"base.pldn", Path(tmp)/"ids.pldn"], text=True)
            print(rows)
            profiles = [dict(pair.split("=") for pair in line.split())
                        for line in rows.splitlines() if line.startswith("width=")]
            self.assertEqual([row["width"] for row in profiles], ["320", "3840"])
            for row in profiles:
                self.assertEqual([int(row[k]) for k in ("light_only", "local", "fresh", "held")], [60, 30, 31, 59])
                for field in ("local_draws", "local_pixels", "shutter_views", "shutter_pixels"):
                    active, total = map(int, row[field].split("/"))
                    self.assertTrue(0 < active < total, field)
                self.assertEqual(row["shutter_views"], "600/1440")


if __name__ == "__main__":
    unittest.main()
