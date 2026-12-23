"""How a scene's process ends: its objects are not taken apart, and nothing else of the ending is missed.
No daemon is used."""

from __future__ import annotations

import subprocess
import sys

import pytest

SCENE = """\
import atexit, os, sys
atexit.register(print, 'before the import')
import palladion as P

class Dot(P.Dot):
    def __del__(self, write=os.write):
        write(1, b'freed\\n')

scene = P.Scene(fps=30)
dot = Dot(key='a')
dot.itself = dot
scene.add(dot)
atexit.register(print, 'last')
sys.stdout.write('no newline')
"""


def end_of(tmp_path, text: str, *flags) -> subprocess.CompletedProcess:
    script = tmp_path / "scene.py"
    script.write_text(SCENE + text)
    return subprocess.run([sys.executable, *flags, str(script)], cwd=tmp_path, capture_output=True, text=True,
                          stdin=subprocess.DEVNULL, timeout=60)


@pytest.mark.parametrize("text, status, said", [
    ("", 0, ""), ("sys.exit(7)", 7, ""), ("sys.exit('why')", 1, "why\n"), ("raise KeyError('k')", 1, "KeyError: 'k'\n"),
    ("dot.x = P.expr.time(); float(P.expr.time())", 1, "TIME_VARYING_READ")])
def test_the_end_is_the_same_but_for_the_scene(tmp_path, text, status, said):
    p = end_of(tmp_path, text)
    assert p.returncode == status and said in p.stderr
    assert p.stdout == "no newlinelast\nbefore the import\n"  # and the dot is not freed


@pytest.mark.parametrize("opened, read", [
    ("open('kept.txt', 'w')", lambda p, d: (d / "kept.txt").read_text()),
    ("open(__import__('os').dup(1), 'w')",
     lambda p, d: p.stdout.split("before the import\n")[1].replace("freed\n", ""))])
def test_what_the_scene_alone_still_has_to_write_is_written(tmp_path, opened, read):
    p = end_of(tmp_path, f"dot.log = {opened}\ndot.log.write('held by the scene')\n")
    assert p.returncode == 0 and read(p, tmp_path) == "held by the scene", (p.stdout, p.stderr)
