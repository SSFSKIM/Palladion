"""`scene.sound` and `scene.music` (C7's D23): the request each writes, the silence that stands in, and where the sound goes."""

from __future__ import annotations

import json
import sys
from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion.film.run import _music_blobs
from palladion.generation import GenerationWarning
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import LockDirectory, request_hash, request_identity
from palladion_materializer.formats.speech import pcm_to_wav, speech_media

EFFECT = {"provider": "elevenlabs", "model": "eleven_text_to_sound_v3"}
MUSIC = {"provider": "elevenlabs", "model": "music_v2_5"}
RATE = 24000


@pytest.fixture
def home(tmp_path: Path):
    (tmp_path / "palladion.json").write_text('{"format": "palladion.project/1", "project": "sounds", "assets": "cast.py"}')
    (tmp_path / "cast.py").write_text("import palladion as P\n")
    return tmp_path


@pytest.fixture
def make(home: Path):
    def make() -> P.Scene:
        s = P.Scene(fps=30)
        s._dir, s.lock_dir, s.blob_store = home, home / "scene.lock", BlobStore(home / "blobs")
        return s
    return make


def bind(store, lock_dir, request: dict, seconds: float) -> str:
    """Locks a sound of so many seconds for a request, as an approval does."""
    pcm = b"\x01\x02" * round(RATE * seconds)
    blob, h, at = store.put_bytes(pcm_to_wav(pcm, RATE)), request_hash(request), "2026-12-28T10:00:00Z"
    how = {"output_format": "opus_48000_192"}
    LockDirectory.create(lock_dir, "sounds", Path(lock_dir).stem).write_asset(request["id"], {
        "kind": "sound", "tier": "final", "rendition": how, "request_hash": h, "request": request_identity(request), "blob": blob,
        "size": len(pcm) + 44, "media": speech_media(len(pcm), RATE), "conditioning": [], "go_ahead": None,
        "approval": {"by": "me", "at": at, "blob": blob},
        "provenance": {"provider": "elevenlabs", "account": "elevenlabs:test", "attempt": 1, "client_request_id": "pldn-" + "0" * 32,
                       "provider_ids": {}, "cost": {"amount": "120", "unit": "credits"}, "delivered_at": at, "generated_request_hash": h,
                       "generated_rendition": how}})
    return blob


def played(s) -> list[tuple]:
    comp = (pkg := fb.ScenePackage.GetRootAs(read(s.to_wire()).ir)).Composition()
    blobs = {pkg.Blobs(i).Digest().Bytes().tobytes() if hasattr(pkg.Blobs(i).Digest().Bytes(), "tobytes") else bytes(pkg.Blobs(i).Digest().Bytes())
             for i in range(pkg.BlobsLength())}
    return [(c.Name().decode(), c.UnderSpeech()) for c in map(comp.Sounds, range(comp.SoundsLength()))], {"sha256:" + b.hex() for b in blobs}


def test_what_is_asked_for(make):
    s = make()
    s.sound("sfx/door", "an oak door slams", seconds=3)
    s.sound("sfx/rain", "steady rain", seconds=7.5, loop=True, influence=.6, takes=3, attempt_cap=5)
    s.music("theme", "a slow waltz", seconds=60)
    s.music("song", "a slow waltz", seconds=60, sung=True)
    s.music("turns", [("sparse piano, uneasy", 12), ("strings", Fraction(17, 2))])
    s.music("verse", [("a warm voice", 12, "home again")])
    door, rain, theme, song, turns, verse = s.requests
    assert door["spec"] == {**EFFECT, "prompt": "an oak door slams", "duration_ms": 3000, "influence": "0.7"} and "tier" not in door and door["takes"] == 4
    assert rain["spec"] == {**EFFECT, "prompt": "steady rain", "duration_ms": 7500, "loop": True, "influence": "0.6"}
    assert (rain["takes"], rain["attempt_cap"], rain["kind"]) == (3, 5, "sound")
    assert "takes" not in theme and make().sound("x", "x", seconds=1, attempt_cap=2).request["takes"] == 2
    assert theme["spec"] == {**MUSIC, "prompt": "a slow waltz", "duration_ms": 60000, "instrumental": True}
    assert song["spec"]["instrumental"] is False
    assert turns["spec"] == {**MUSIC, "duration_ms": 20500, "instrumental": True, "parts": [
        {"words": "sparse piano, uneasy", "duration_ms": 12000}, {"words": "strings", "duration_ms": 8500}]}
    assert verse["spec"]["instrumental"] is False and verse["spec"]["parts"][0]["lyrics"] == "home again"


@pytest.mark.parametrize("ask, says", [
    (lambda s: s.sound("x", "a door", seconds=31), "above 30000"),
    (lambda s: s.sound("x", "a door", seconds="3"), "how many seconds it lasts"),
    (lambda s: s.sound("x", "", seconds=3), "non-empty"),
    (lambda s: s.sound("x", "a door", seconds=3, key="C"), "takes no spec field 'key'"),
    (lambda s: s.sound("x", "a door", seconds=3, influence=2), "from 0 to 1"),
    (lambda s: s.music("x", "a waltz"), "how many seconds it lasts"),
    (lambda s: s.music("x", [("a waltz", 12)], seconds=12), "leave out seconds="),
    (lambda s: s.music("x", ["a waltz", "a march"]), "each with what it is like and its seconds"),
    (lambda s: s.music("x", [("a waltz", 2)]), "below 3000"),
])
def test_what_cannot_be_asked_is_refused_at_its_line(make, ask, says):
    s = make()
    with pytest.raises(ValueError, match=says) as e:
        ask(s)
    assert Path(__file__).name in str(e.value) and not s.requests


def test_silence_stands_in_until_one_is_there_and_nothing_moves(make, home):
    def script(s):
        door = s.sound("sfx/door", "an oak door slams", seconds=2)
        theme = s.music("theme", "a waltz", seconds=10)
        s.add_sound(door, at=.5)
        s.add_sound(theme)
        s.add_sound(theme, at=1, under_speech=False)
        s.wait(3)
        return door

    s = make()
    door = script(s)
    assert not door.bound and door.seconds == 2
    rows, blobs = played(s)
    assert rows == [("sfx-door (silence until it is there)", -1), ("theme (silence until it is there)", 12), ("theme (silence until it is there)", -1)]
    quiet = s.blob_store.get(next(iter(blobs))).read_bytes()
    assert len(blobs) == 2 and not any(quiet[44:])
    got = bind(s.blob_store, s.lock_dir, door.request, 2)
    s = make()
    door = script(s)
    rows, blobs = played(s)
    assert door.bound and rows[0] == ("sfx-door", -1) and got in blobs


@pytest.mark.parametrize("lasts, says", [(1.7, "lasts 1.7 s: silence follows"), (2.4, "heard to its end"), (2.03, None)])
def test_a_take_of_another_length_is_said(make, lasts, says, recwarn):
    s = make()
    bind(s.blob_store, s.lock_dir, make().sound("door", "a door", seconds=2).request, lasts)
    door = s.sound("door", "a door", seconds=2)
    told = [w.message for w in recwarn if isinstance(w.message, GenerationWarning)]
    assert door.seconds == 2 and ([m.code for m in told] == ["SOUND_LENGTH_OFF"] and says in str(told[0]) if says else not told)


def test_another_scenes_sound_is_refused_and_the_projects_is_shown(make, home, monkeypatch):
    monkeypatch.setattr(P.project, "_books", {})  # what this shows is shown by no later test
    (home / "cast.py").write_text('import palladion as P\nP.project.sound("bell", "a church bell far away", seconds=4)\n'
                                  'P.project.music("theme", "a waltz", seconds=30)\n')
    a, b = make(), make()
    with pytest.raises(ValueError, match="another scene"):
        b.add_sound(a.sound("door", "a door", seconds=2))
    script = home / "scene.py"
    script.write_text("import palladion as P\nbell, theme = P.project['bell'], P.project['theme']\nmusic = P.Music(theme)\n"
                      "film = lambda: P.Film(P.Shot('a.py'), music=music)\n")
    told: dict = {}
    exec(compile(script.read_text(), str(script), "exec"), told)
    shown = sys.modules["palladion.assets"].project.shown_in
    with pytest.raises(ValueError):
        b.add_sound(told["bell"], gain=70)
    assert not shown(script)  # what was refused isn't bought
    b.add_sound(told["bell"])
    b.wait(1)
    told["film"]()
    assert [n for n, _ in played(b)[0]] == ["bell (silence until it is there)"]
    ((book, ids),) = shown(script)
    assert ids == ["bell", "theme"] and [r["kind"] for r in book.manifest("scene")["requests"]] == ["sound", "sound"]
    # of the film: the silence in its store, whatever store that is, and then the music
    other = BlobStore(home / "others")
    (found,), wrong = _music_blobs((told["music"],), script, other)
    assert not wrong and other.has("sha256:" + found) and told["music"].name.startswith("theme (") and told["music"].under_speech == 12
    # its own, where only the film's store has it, and where only the store has it that was the user's when the script ran
    theme = next(r for r in book.manifest("scene")["requests"] if r["id"] == "theme")
    blob = bind(other, home / "cast.lock", theme, 30)
    monkeypatch.setattr(P.project, "_books", {})
    exec(compile(script.read_text(), str(script), "exec"), told)
    assert told["theme"].status.status == "LOCK_BLOB_MISSING" and told["music"].name == "theme"
    assert _music_blobs((told["music"],), script, other) == ([blob[7:]], [])
    (none,), (line,) = _music_blobs((told["music"],), script, BlobStore(home / "third"))
    assert none is None and "music theme: " in line and "theme" in line
    told["theme"]._found_in = other
    assert _music_blobs((told["music"],), script, third := BlobStore(home / "third")) == ([blob[7:]], []) and third.has(blob)


def test_a_file_that_is_no_sound_is_told_what_is(make):
    with pytest.raises(TypeError, match="scene.sound or scene.music"):
        make().add_sound(3)
