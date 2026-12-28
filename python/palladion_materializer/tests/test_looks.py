"""What a person looks at before approving: pages of pictures, kept with the candidate."""

from __future__ import annotations

import json
import stat
import sys
from pathlib import Path

import pytest
from helpers import Env, image, manifest
from test_assets_3d import FORM, approve, candidates, chain

from palladion_materializer.formats import dump_bytes, read_lock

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


def test_every_take_can_still_be_seen_after_a_choice(env, tmp_path):
    import hashlib

    m, lock = env.checkout("a", manifest(*chain(takes=2)))
    env.materialize(m, lock)
    pictures = candidates(env, "people/nurse/picture")
    approve(env, lock, "people/nurse/picture", pictures[0])
    assert not candidates(env, "people/nurse/picture")
    for blob in pictures:
        to = tmp_path / "take.png"
        p = env.cli("candidates", "--export", blob, to)
        assert p.returncode == 0, p.stderr
        assert "sha256:" + hashlib.sha256(to.read_bytes()).hexdigest() == blob
    assert not candidates(env, "people/nurse/picture")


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


def test_things_that_would_have_one_page_have_one_each(env, tmp_path):
    from palladion_materializer.looks import _side_by_side

    d = env.checkout("a")[0].parent
    for scene, ids in (("one", ("sky", "a/b", "a-b", "sun")), ("two", ("sky",))):
        (m := d / f"{scene}.json").write_bytes(dump_bytes(manifest(*(image(i) for i in ids), scene=scene)))
        env.materialize(m, d / f"{scene}.lock")
    blobs = {(r["scene"], r["asset"]): r["blob"] for r in env.rows()}

    def pages(*more):
        p = env.cli("candidates", "--look", tmp_path / "looks", "--python", "none", *more)
        assert p.returncode == 0, p.stderr
        return {d["blobs"][0]: d["page"] for d in json.loads(p.stdout)}

    seen = pages()
    assert len(set(seen.values())) == 5 and seen[blobs["one", "sun"]] == str(tmp_path / "looks/sun.png")
    assert "/sky-two-" in seen[blobs["two", "sky"]]
    assert pages("--scene-name", "one") | pages("--scene-name", "two") == seen  # what one look wrote, no other overwrites
    for blob, page in seen.items():
        _side_by_side([env.home / "blobs/sha256" / blob[7:9] / blob[7:]], tmp_path / "own.png")
        assert (tmp_path / "own.png").read_bytes() == Path(page).read_bytes()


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


def test_no_approval_is_suggested_for_a_piece_the_model_reader_refused(env, tmp_path):
    python = _interpreter(tmp_path, "#!/bin/sh\necho 'MODEL_NOT_DRAWN_YET: material is not drawn' >&2; exit 1\n")
    m, lock = env.checkout("a", manifest(*chain()))
    env.materialize(m, lock)
    approve(env, lock, "people/nurse/picture")
    env.materialize(m, lock)
    p = env.cli("candidates", "--look", tmp_path / "looks", "--python", python)
    assert "MODEL_NOT_DRAWN_YET" in p.stderr and " approve " not in p.stderr
