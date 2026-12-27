"""What a person looks at before approving: pages of pictures, kept with the candidate."""

from __future__ import annotations

import json
import stat
import sys

import pytest
from helpers import Env, manifest
from test_assets_3d import FORM, approve, candidates, chain

from palladion_materializer.formats import read_lock

DRAWS = """#!{python}
import sys
from pathlib import Path
from PIL import Image
file, out = Path(sys.argv[3]), Path(sys.argv[sys.argv.index("--out") + 1])
assert sys.argv[1:3] == ["-m", "palladion.assets.sheet"] and file.exists()
Path({told!r}).open("a").write(" ".join(sys.argv[4:]).replace(str(out), "OUT") + "\\n")
out.mkdir()
Image.new("RGB", (40, 30), "red").save(out / "sheet.storyboard.1.png")
"""


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


def _interpreter(tmp_path, text):
    p = tmp_path / "python3-of-scripts"
    p.write_text(text.format(python=sys.executable, told=str(tmp_path / "told")))
    p.chmod(p.stat().st_mode | stat.S_IXUSR)
    return p


def _look(env, to, python):
    p = env.cli("candidates", "--look", to, "--python", python)
    assert p.returncode == 0, p.stderr
    return {d["asset"]: d for d in json.loads(p.stdout)}


def test_pictures_lie_side_by_side_and_what_was_made_is_drawn_once_and_kept(env, tmp_path):
    from PIL import Image

    python = _interpreter(tmp_path, DRAWS)
    m, lock = env.checkout("a", manifest(*chain(takes=2, form={**FORM, "card": "person"})))
    env.materialize(m, lock)
    said = _look(env, tmp_path / "looks", python)
    two = candidates(env, "people/nurse/picture")
    assert sorted(said["people/nurse/picture"]["blobs"]) == sorted(two)
    assert said["people/nurse/picture"]["page"] == str(tmp_path / "looks/people-nurse-picture.png")
    with Image.open(tmp_path / "looks/people-nurse-picture.png") as page:
        assert page.width > page.height  # both
    assert not (tmp_path / "told").exists()  # a picture needs no engine
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock)
    for _ in range(2):
        assert _look(env, tmp_path / "looks", python)["people/nurse"]["blobs"] == candidates(env, "people/nurse")
        assert (tmp_path / "looks/people-nurse.png").exists()
    assert (tmp_path / "told").read_text() == "--out OUT --body person\n"
    approve(env, lock, "people/nurse")
    sheet = read_lock(lock).assets["people/nurse"]["sheet"]
    assert any(sheet[7:] in p.name for p in env.remote_dir.rglob("*"))  # where a fresh clone finds it


def test_without_an_engine_the_candidate_stays_and_the_reason_is_said(env, tmp_path):
    python = _interpreter(tmp_path, "#!/bin/sh\necho 'no engine here' >&2; exit 3\n")
    m, lock = env.checkout("a", manifest(*chain()))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock)
    said = _look(env, tmp_path / "looks", python)["people/nurse"]
    assert "no engine here" in said["why"] and said["page"] is None and said["blobs"] == candidates(env, "people/nurse")
    approve(env, lock, "people/nurse")
    assert read_lock(lock).assets["people/nurse"]["sheet"] is None


def test_many_pictures_lie_in_rows_that_a_page_has_room_for(tmp_path):
    from PIL import Image

    from palladion_materializer.looks import ROW, WIDEST, _side_by_side

    for i in range(9):
        Image.new("RGB", (1120, 896), (0, 28 * i, 255)).save(tmp_path / f"{i}.png")
    _side_by_side([tmp_path / f"{i}.png" for i in range(9)], tmp_path / "page.png")
    with Image.open(tmp_path / "page.png") as page:
        high = page.height // 3
        assert ROW == 4 and WIDEST - 8 <= page.width <= WIDEST == 3200 and page.height % 3 == 0
        assert [page.getpixel((page.width * (k % 4) // 4 + 300, high * (k // 4) + high // 2))[1] for k in range(9)] == [28 * k for k in range(9)]
