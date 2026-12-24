"""``palladion-materializer run`` against the built engine (C6 M4, "Orchestration").

The scene scripts run through C1's runner (``--build``) under the SDK's interpreter, the
daemon builds their packages, and speech goes to the stand-in for ElevenLabs
(``fake_elevenlabs``) through the real adapter. Steps 7 and 8 render conditioning frames
through ``palladion keys`` and ``palladion render`` for a clip the script declares with
``scene.video``, which goes to the stand-in for OpenRouter and its relay (``fake_openrouter``)
through the real adapter. These tests need the release build
(``cmake --build --preset release``): they skip without it, and fail instead under
``PALLADION_REQUIRE_ENGINE=1`` (the gate's ``materializer-engine`` job).
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import textwrap
from pathlib import Path

import pytest

from conftest import PACKAGE
from fake_elevenlabs import KEY, FakeElevenLabs
from fake_openrouter import KEY as OPENROUTER_KEY
from fake_openrouter import RELAY_TOKEN, FakeOpenRouter, FakeRelay
from helpers import Env

from palladion_materializer.adapters.openrouter import OpenRouterVideo
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.codes import CONDITIONING_CYCLE
from palladion_materializer.core import Materializer
from palladion_materializer.engine import EngineError, PackageFrames, ScriptBuilder, package_blobs, script_python
from palladion_materializer.formats import LockDirectory, read_lock
from palladion_materializer.orchestrate import run
from palladion_materializer.relay import Relay

REPO = PACKAGE.parents[1]
CLI = REPO / "build" / "release" / "bin" / "palladion"
EXAMPLE = REPO / "examples" / "circle_area" / "scene.py"

pytestmark = [pytest.mark.engine, pytest.mark.own_project]



def _missing() -> str | None:
    """Why the engine tests cannot run here: no release build, or no interpreter with the SDK's packages."""
    if not (CLI.is_file() and (CLI.parent / "palladiond").is_file()):
        return f"needs the release build ({CLI.parent})"
    try:
        python = script_python()
    except Exception as e:  # noqa: BLE001 - reported as the reason
        return str(e)
    if subprocess.run([python, "-c", "import flatbuffers, numpy"], capture_output=True).returncode != 0:
        return f"needs the SDK's interpreter (tools/env's python3 or $PALLADION_PYTHON), not {python}"
    return None


if (_why := _missing()) is not None:
    if os.environ.get("PALLADION_REQUIRE_ENGINE") == "1":
        raise RuntimeError(f"PALLADION_REQUIRE_ENGINE=1: {_why}")
    pytest.skip(_why, allow_module_level=True)

VOICE = '{"provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": "JBFqnCBsd6RMkjVDRZzb", "seed": 1}'

HEAD = textwrap.dedent(f"""\
    from pathlib import Path

    import palladion
    from palladion import BLUE, RED, Circle, FadeIn, Parallel, Scene, Sequential

    V = {VOICE}
    HERE = Path(__file__).resolve().parent


    def bound(asset):  # whether the lock directory has an entry for the asset (for the drift scripts)
        return (HERE / "scene.lock" / "assets" / (asset + ".json")).is_file()


    """)
TAIL = '\n\nif __name__ == "__main__":\n    palladion.run(scene)\n'


def _project(root: Path, project: str = "demo") -> Path:
    root.mkdir(parents=True, exist_ok=True)
    (root / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": project}))
    return root


def _script(root: Path, body: str) -> Path:
    p = root / "scene.py"
    p.write_text(HEAD + textwrap.dedent(body) + TAIL)
    return p


@pytest.fixture
def fake():
    f = FakeElevenLabs()
    yield f
    f.close()


@pytest.fixture
def world(tmp_path, fake, engine_runtime_dir):
    """A host: a materializer home (ledger, blobs, a directory remote), the ElevenLabs stand-in,
    and a project directory ``proj`` (project ``demo``)."""
    secrets = tmp_path / "secrets"
    secrets.mkdir()
    (secrets / "key").write_text(KEY + "\n")
    env = Env(tmp_path, extra_env={"PALLADION_ELEVENLABS_API": fake.url,
                                   "PALLADION_ELEVENLABS_KEY_FILE": str(secrets / "key"),
                                   "PALLADION_CLI": str(CLI), "PALLADION_PYTHON": script_python(),
                                   "PALLADION_RUNTIME_DIR": engine_runtime_dir})
    env.home.mkdir(parents=True)
    (env.home / "config.json").write_text(json.dumps({"accounts": {"elevenlabs": "test"}}))
    env.proj = _project(tmp_path / "proj")
    return env


def _run(env: Env, script: Path, *extra: str) -> tuple[subprocess.CompletedProcess, dict]:
    p = subprocess.run([sys.executable, "-m", "palladion_materializer.cli", "--json", "run", str(script),
                        "--conditioning-preset", "preview", *extra],
                       env=env.env(), capture_output=True, text=True, timeout=600)
    assert p.stdout, p.stderr
    return p, json.loads(p.stdout)


def _steps(log: dict) -> list[str]:
    return [s["step"] for s in log["steps"]]


def test_a_copy_of_the_example_scene_is_taken_to_a_closed_package(world, fake):
    script = world.proj / "scene.py"
    shutil.copyfile(EXAMPLE, script)  # a copy of a real narrated scene, with no lock directory
    p, log = _run(world, script)
    assert p.returncode == 0, p.stdout + p.stderr
    assert _steps(log) == ["build", "speech", "build", "push", "done"]
    assert [b["status"] for b in log["steps"] if b["step"] == "build"] == [4, 0]
    assert [(o["asset"], o["outcome"]) for o in log["steps"][1]["outcomes"]] == [("narr/area", "locked")]
    assert len(fake.charged()) == 1  # one call per utterance
    entry = read_lock(world.proj / "scene.lock").assets["narr/area"]
    assert entry["speech"]["timestamps"]["trust"] == "cue"
    package = Path(log["package"])
    assert package == world.proj / "scene.out" / "scene.pldn" and package.is_file()
    blobs = package_blobs(CLI, package, {**world.env(), "PALLADION_BLOB_ROOT": str(world.home / "blobs")})
    assert [(b["id"], b["present"]) for b in blobs] == [(entry["blob"], True)]  # closed: its blob is in the store
    assert json.loads((world.proj / "scene.out" / "materialize.json").read_text())["steps"] == log["steps"]
    p, log = _run(world, script)  # a rerun: one build, nothing to do, no call
    assert p.returncode == 0 and _steps(log) == ["build", "push", "done"] and len(fake.charged()) == 1


def test_one_scene_of_a_films_script_has_a_lock_of_its_own(world, fake):
    script = world.proj / "lesson.py"
    script.write_text(HEAD + textwrap.dedent("""\
        def intro():
            scene = Scene(fps=30)
            a = scene.narrate("narr/a", "A first sentence to say.", **V)
            a.duration
            scene.timeline = Parallel(a)
            return scene


        if __name__ == "__main__":
            palladion.run(palladion.Film(intro, "other.py"))
        """))
    (world.proj / "other.py").write_text(HEAD + 'scene = Scene(fps=30)\nscene.timeline = Parallel(scene.narrate("narr/b", '
                                                '"Of a script of its own.", **V))' + TAIL)
    p, log = _run(world, script, "--scene", "intro")
    assert p.returncode == 0, p.stdout + p.stderr
    assert list(read_lock(world.proj / "lesson.intro.lock").assets) == ["narr/a"]
    assert Path(log["package"]) == world.proj / "lesson.intro.out" / "lesson.intro.pldn"
    p = subprocess.run([sys.executable, "-m", "palladion_materializer.cli", "run", str(script), "--scene", "other"],
                       env=world.env(), capture_output=True, text=True, timeout=600)
    assert p.returncode and "a script of its own" in p.stderr, p.stderr
    assert not (world.proj / "lesson.other.lock").exists() and len(fake.charged()) == 1


def test_a_films_script_takes_each_of_its_scenes_in_turn(world, fake):
    script = world.proj / "lesson.py"
    body = HEAD + textwrap.dedent("""\
        def part(name, words):
            scene = Scene(fps=30)
            scene.timeline = Parallel(scene.narrate("narr/" + name, words, **V))
            return scene


        def intro():
            return part("a", "A first sentence to say.")


        def outro():
            return part("c", "And a last one.")


        if __name__ == "__main__":
            palladion.run(palladion.Film(intro, "other.py", outro, intro))
        """)
    script.write_text(body)
    other = world.proj / "other.py"
    other.write_text(HEAD + 'scene = Scene(fps=30)\nraise RuntimeError("not written yet")\n')
    p, log = _run(world, script)
    assert p.returncode and not log["ok"] and not fake.charged(), p.stdout  # one scene doesn't build: none is paid for
    other.write_text(HEAD + 'scene = Scene(fps=30)\nscene.timeline = Parallel(scene.narrate("narr/b", '
                            '"Of a script of its own.", **V))' + TAIL)
    p, log = _run(world, script)
    assert p.returncode == 0 and log["ok"], p.stdout + p.stderr
    assert list(log["scenes"]) == ["intro", "other", "outro"] and len(fake.charged()) == 3
    for lock, bound in (("lesson.intro", "narr/a"), ("other", "narr/b"), ("lesson.outro", "narr/c")):
        assert list(read_lock(world.proj / f"{lock}.lock").assets) == [bound]
    assert not (world.proj / "lesson.lock").exists()
    script.write_text(body.replace("And a last one.", "And another last one."))
    p, log = _run(world, script)
    assert p.returncode == 0 and len(fake.charged()) == 4, p.stdout + p.stderr  # the changed line alone
    built = subprocess.run([world.env()["PALLADION_PYTHON"], str(script), "--build", "--out", str(world.proj / "film")],
                           env=world.env(), capture_output=True, text=True, timeout=600)
    assert built.returncode == 0, built.stderr


def test_a_films_scene_that_waits_holds_up_no_other(world, fake):
    """The scenes of a film with a look: a file's gets it too; one listed through another film's script is that
    file's; one the materializer refuses is named, and the next one is still bought."""
    (world.proj / "part").mkdir()
    say = 'scene = Scene(fps=30)\nscene.timeline = Parallel(scene.narrate("narr/{}", "{}", **V))'
    (world.proj / "first.py").write_text(HEAD + 'import os\nassert os.environ["PALLADION_FILM_LOOK"] == "vivid"\n'
                                         + say.format("a", "A first sentence to say.") + TAIL)
    (world.proj / "part" / "other.py").write_text(HEAD + say.format("b", "In a film of its own.") + TAIL)
    (world.proj / "part" / "lesson.py").write_text(
        HEAD + 'if __name__ == "__main__":\n    palladion.run(palladion.Film("other.py"))\n')
    (world.proj / "part" / "first.py").write_text(HEAD + say.format("c", "Of a name that is taken.") + TAIL)
    (world.proj / "last.py").write_text(HEAD + say.format("d", "And a last one.") + TAIL)
    script = world.proj / "whole.py"
    script.write_text(HEAD + 'if __name__ == "__main__":\n    S = palladion.Shot\n    palladion.run(palladion.Film("first.py", '
                             'S("part/lesson.py", scene="other"), S("part/first.py", name="taken"), "last.py", look="vivid"))\n')
    p, log = _run(world, script)
    assert p.returncode == 1 and {n: s["ok"] for n, s in log["scenes"].items()} == {
        "first": True, "other": True, "taken": False, "last": True}, p.stdout + p.stderr
    assert log["scenes"]["taken"]["stopped"] and len(fake.charged()) == 3
    assert (world.proj / "part" / "other.lock").is_dir() and not (world.proj / "part" / "lesson.other.lock").exists()


def test_a_script_that_makes_nothing_is_told_so(world, fake):
    script = world.proj / "scene.py"
    script.write_text("x = 1\n")
    p, log = _run(world, script)
    assert p.returncode == 1 and "did not reach palladion.run" in log["stopped"], p.stderr


def test_a_films_scene_in_a_script_of_the_same_stem_is_not_the_films(world, fake):
    """Its speech is bound beside its own script, whatever the names say."""
    script, own = world.proj / "lesson.py", world.proj / "part" / "lesson.py"
    own.parent.mkdir()
    script.write_text(HEAD + 'if __name__ == "__main__":\n    palladion.run(palladion.Film('
                             'palladion.Shot("part/lesson.py", scene="intro")))\n')
    own.write_text(HEAD + textwrap.dedent("""\
        def intro():
            scene = Scene(fps=30)
            scene.timeline = Parallel(scene.narrate("narr/a", "A first sentence to say.", **V))
            return scene


        if __name__ == "__main__":
            palladion.run(palladion.Film(intro))
        """))
    p = subprocess.run([sys.executable, "-m", "palladion_materializer.cli", "run", str(script), "--scene", "intro"],
                       env=world.env(), capture_output=True, text=True, timeout=600)
    assert p.returncode and "a script of its own" in p.stderr and not fake.charged(), p.stderr
    p, _ = _run(world, own, "--scene", "intro")
    assert p.returncode == 0 and (own.parent / "lesson.intro.lock").is_dir(), p.stdout + p.stderr


def test_the_commands_bind_a_films_scene_where_its_build_reads(world, fake):
    script = world.proj / "lesson.py"
    script.write_text(HEAD + textwrap.dedent("""\
        def intro():
            scene = Scene(fps=30)
            scene.timeline = Parallel(scene.narrate("narr/a", "A first sentence to say.", **V))
            return scene


        if __name__ == "__main__":
            palladion.run(palladion.Film(intro))
        """))
    out = world.proj / "out"
    build = [world.env()["PALLADION_PYTHON"], str(script), "--scene", "intro", "--build", "--out", str(out)]
    assert subprocess.run(build, env=world.env(), capture_output=True, timeout=600).returncode == 4
    tool = [sys.executable, "-m", "palladion_materializer.cli", "materialize", "--manifest", str(out / "requests.json")]
    p = subprocess.run([*tool, "--lock-dir", str(world.proj / "lesson.lock")], env=world.env(), capture_output=True,
                       text=True, timeout=600)
    assert p.returncode and "lesson.intro.lock" in p.stderr and not fake.charged(), p.stderr
    p = subprocess.run([*tool, "--scene", str(script)], env=world.env(), capture_output=True, text=True, timeout=600)
    assert p.returncode == 0 and list(read_lock(world.proj / "lesson.intro.lock").assets) == ["narr/a"], p.stderr
    assert not (world.proj / "lesson.lock").exists()
    assert subprocess.run(build, env=world.env(), capture_output=True, timeout=600).returncode == 0


def test_lengths_read_at_module_level_at_two_places_take_three_builds(world, fake):
    script = _script(world.proj, """\
        scene = Scene(fps=30)
        a = scene.narrate("narr/a", "A first sentence to say.", **V)
        first = a.duration  # read at module level: the exit hook stops the script here until a is bound
        b = scene.narrate("narr/b", "And a second one.", **V)
        second = b.duration
        dot = Circle(radius=0.5 + first / 100 + second / 100, color=BLUE, key="dot")
        scene.timeline = Sequential(a, b, FadeIn(dot, run_time=0.5))
        """)
    p, log = _run(world, script)
    assert p.returncode == 0, p.stdout + p.stderr
    builds = [(s["status"], s["complete"], s["speech"]) for s in log["steps"] if s["step"] == "build"]
    assert builds == [(4, False, ["narr/a"]), (4, False, ["narr/a", "narr/b"]), (0, True, ["narr/a", "narr/b"])]
    assert [c["text"] for c in fake.charged()] == ["A first sentence to say.", "And a second one."]


def test_an_utterance_that_changes_once_bound_is_drift_with_no_call_for_it(world, fake):
    script = _script(world.proj, """\
        scene = Scene(fps=30)
        text = "The changed words." if bound("narr/a") else "The first words."
        a = scene.narrate("narr/a", text, **V)
        scene.timeline = Parallel(a)
        """)
    p, log = _run(world, script)
    assert p.returncode == 1 and log["code"] == "SPEECH_REQUEST_DRIFT" and log["ids"] == ["narr/a"]
    assert [c["text"] for c in fake.charged()] == ["The first words."]


def test_an_utterance_declared_after_a_build_reached_run_is_drift(world, fake):
    script = _script(world.proj, """\
        scene = Scene(fps=30)
        a = scene.narrate("narr/a", "The first words.", **V)
        items = [a] + ([scene.narrate("narr/b", "Words added later.", **V)] if bound("narr/a") else [])
        scene.timeline = Sequential(*items)
        """)
    p, log = _run(world, script)
    assert p.returncode == 1 and log["code"] == "SPEECH_REQUEST_DRIFT" and log["ids"] == ["narr/b"]
    assert [c["text"] for c in fake.charged()] == ["The first words."]


def test_two_narrated_scenes_and_one_run_report_the_other_utterance_with_its_cost(world, fake):
    script = _script(world.proj, """\
        other = Scene(fps=30)
        o = other.narrate("narr/other", "Words of a scene that never plays.", **V)
        other.timeline = Parallel(o)
        scene = Scene(fps=30)
        n = scene.narrate("narr/own", "Words that play.", **V)
        length = n.duration
        scene.timeline = Parallel(n)
        """)
    p, log = _run(world, script)
    assert p.returncode == 0, p.stdout + p.stderr
    (unused,) = log["unused"]
    assert unused["id"] == "narr/other" and unused["paid_this_run"]
    assert unused["cost"] == {"amount": str(len("Words of a scene that never plays.")), "unit": "credits"}
    assert len(fake.charged()) == 2


def test_a_script_reading_another_blob_store_stops_after_one_materialization(world, fake):
    script = _script(world.proj, """\
        from palladion_materializer.blobstore.local import BlobStore

        scene = Scene(fps=30)
        scene.blob_store = BlobStore(HERE / "elsewhere")  # not the store the materializer writes
        a = scene.narrate("narr/a", "Words in the wrong store.", **V)
        scene.timeline = Parallel(a)
        """)
    p, log = _run(world, script)
    assert p.returncode == 1 and log["ids"] == ["narr/a"] and "blob store" in log["stopped"]
    assert _steps(log) == ["build", "speech", "build", "stop"] and len(fake.charged()) == 1
    p, log = _run(world, script)  # a rerun makes no call
    assert p.returncode == 1 and log["ids"] == ["narr/a"] and len(fake.charged()) == 1


@pytest.mark.parametrize("body, status", [
    ("raise RuntimeError('the script fails')\n", 1),  # the script itself
    ('scene = Scene(fps=30)\na = scene.narrate("narr/a", "Words.", **V)\nscene.timeline = Parallel(a)\n'
     'import os\nos.environ["PALLADION_DAEMON"] = "/nonexistent/palladiond"\n', 3),  # no daemon for the build
])
def test_a_build_that_fails_with_any_other_status_stops_with_nothing_spent(world, fake, body, status):
    script = _script(world.proj, body)
    if status == 3:  # the unbound status comes before the daemon: bind the speech first, then lose the daemon
        script.write_text(script.read_text().replace('os.environ["PALLADION_DAEMON"]', 'if bound("narr/a"): os.environ["PALLADION_DAEMON"]'))
    p, log = _run(world, script)
    assert p.returncode == 1
    last = [s for s in log["steps"] if s["step"] == "build"][-1]
    assert last["status"] == status and _steps(log)[-1] == "stop"
    assert len(fake.charged()) == (0 if status == 1 else 1)  # nothing spent after the failing build


def test_a_successful_build_with_no_requests_file_has_nothing_to_materialize(world, fake):
    script = _script(world.proj, 'scene = Scene(fps=30)\nscene.add(Circle(radius=1, color=BLUE, key="c"))\n')
    p, log = _run(world, script)
    assert p.returncode == 0 and _steps(log) == ["build", "done"]
    assert not (world.proj / "scene.out" / "requests.json").exists() and fake.charged() == []


def test_the_closure_of_a_package_is_what_palladion_blobs_lists_and_suffices_alone(world, fake, tmp_path):
    texture = world.proj / "texture.bin"
    texture.write_bytes(bytes(range(256)) * 64)  # an in-project file the scene names, with no import entry
    script = _script(world.proj, """\
        from palladion_materializer.blobstore.resolve import resolve_asset
        from palladion_materializer.formats import find_project

        scene = Scene(fps=30)
        a = scene.narrate("narr/a", "A narration beside a file.", **V)
        # The SDK has no file-reference node yet (C3): the script resolves the file through C6
        # and names its blob in the package's blob table.
        blob = resolve_asset(HERE / "texture.bin", find_project(__file__).root, None, scene.blob_store)
        scene.core.blob(blob.split(":", 1)[1], size=(HERE / "texture.bin").stat().st_size, role="texture")
        scene.timeline = Parallel(a)
        """)
    p, log = _run(world, script)
    assert p.returncode == 0, p.stdout + p.stderr
    package = Path(log["package"])
    listed = package_blobs(CLI, package, {**world.env(), "PALLADION_BLOB_ROOT": str(world.home / "blobs")})
    assert {b["role"] for b in listed} == {"narration", "texture"}
    closure = tmp_path / "closure"
    p = world.cli("closure", "export", "--package", package, closure)
    assert p.returncode == 0, p.stderr
    assert sorted(json.loads(p.stdout)) == sorted(b["id"] for b in listed)
    files = sorted(str(f.relative_to(closure)) for f in closure.rglob("*") if f.is_file())
    assert files == sorted(["MANIFEST.sha256"] + [f"sha256/{b['id'][7:9]}/{b['id'][7:]}" for b in listed])
    before = {f: f.read_bytes() for f in closure.rglob("*") if f.is_file()}
    # The closure alone as the blob root (an empty home, no remote): the daemon's own check at
    # the build passes, and the build adds nothing to it.
    empty = {**world.env(remote="none"), "PALLADION_HOME": str(tmp_path / "empty-home"),
             "PALLADION_BLOB_ROOT": str(closure)}
    q = subprocess.run([world.env()["PALLADION_PYTHON"], str(script), "--build", "--out", str(tmp_path / "again")],
                       env=empty, capture_output=True, text=True, timeout=300)
    assert q.returncode == 0, q.stderr
    assert {f: f.read_bytes() for f in closure.rglob("*") if f.is_file()} == before  # nothing added or changed
    report = json.loads((tmp_path / "again" / "report.json").read_text())
    assert [j["ok"] for j in report["jobs"] if j["job"] == "build"] == [True]


@pytest.fixture
def openrouter(tmp_path, monkeypatch):
    """The OpenRouter stand-in and its relay, and a factory of the real video adapter against
    them: `scene.video` names provider openrouter, so its clip is generated there."""
    o = FakeOpenRouter()
    r = FakeRelay(o)
    monkeypatch.setenv("PALLADION_OPENROUTER_API", o.url)
    secrets = tmp_path / "openrouter-secrets"
    secrets.mkdir()
    (secrets / "key").write_text(OPENROUTER_KEY + "\n")
    (secrets / "token").write_text(RELAY_TOKEN + "\n")

    def adapter(store):
        return OpenRouterVideo(store, secrets / "key", "openrouter:test", relay=Relay(r.url, secrets / "token"))

    yield o, adapter
    r.close()
    o.close()


# What `first=True` writes: the frame just before the clip's span, in the anchor form.
AUTHORED = {"v": 1, "anchor": "gen/clip", "edge": "start", "offset": -1}


class _Reanchored:
    """The builder, with the first frame of the request "gen/clip" the script wrote replaced in
    the built manifest by `frame`: a descriptor `scene.video` does not write (the index form,
    or a frame of the clip's own span, which the SDK refuses at the author's line), which a
    manifest may still carry to the materializer."""

    def __init__(self, builder: ScriptBuilder, frame: dict):
        self.builder, self.frame = builder, frame

    def build(self):
        b = self.builder.build()
        if b.manifest is not None:
            (request,) = [r for r in b.manifest["requests"] if r["id"] == "gen/clip"]
            (first,) = [c for c in request["conditioning"] if c["role"] == "first_frame"]
            assert first["source"] == {"kind": "render", "frame": AUTHORED}
            first["source"]["frame"] = self.frame
        return b


# A 1 s fade-in (frames 0 to 29), then the 2 s generated clip "gen/clip" (frames 30 to 89),
# conditioned on the frame just before it (frame 29), as an author writes it.
CLIP_SCENE = """\
    scene = Scene(fps=30)
    dot = Circle(radius=1.5, color=BLUE, fill_opacity=1.0, key="dot")
    dot.shift((-2.0, 0.0, 0.0))
    scene.add(Circle(radius=0.3, color=RED, key="mark"))
    clip = scene.video("gen/clip", "push in", duration_s=2, first=True)
    scene.timeline = Sequential(FadeIn(dot, run_time=1.0), clip)
    """


# Frame 29, the last of the fade-in, by its anchor as `first=True` writes it, and by index (a
# form `scene.video` does not write, put in the manifest by `_Reanchored`): the frame before the clip.
@pytest.mark.parametrize("frame", [{"v": 1, "frame": 29}, AUTHORED], ids=["index", "anchor"])
def test_steps_7_and_8_through_the_real_ports(world, tmp_path, openrouter, frame):
    root = world.proj
    LockDirectory.create(root / "scene.lock", "demo", "scene")  # a lock directory: the scene has a manifest
    script = _script(root, CLIP_SCENE)
    store = BlobStore(tmp_path / "blobs")
    env = {**world.env(), "PALLADION_BLOB_ROOT": str(store.root), "PALLADION_HOME": str(world.home)}
    made: list[PackageFrames] = []

    def frames(package):
        made.append(PackageFrames(CLI, package, "preview", env))
        return made[-1]

    provider, adapter = openrouter

    def materializer():
        return Materializer(home=world.home, store=store, remote=DirectoryRemote(tmp_path / "remote"),
                            adapters=[adapter(store)])

    builder = ScriptBuilder(script, root / "scene.out", script_python(), env)
    if frame != AUTHORED:
        builder = _Reanchored(builder, frame)
    with materializer() as m:
        log = run(builder, m, root / "scene.lock", frames=frames)
        assert log.ok, log.as_json()
        (o,) = [s for s in log.steps if s["step"] == "generation"][0]["outcomes"]
        assert o["outcome"] == "candidate"
        assert made[0].renders == 1  # the conditioning frame, rendered by the engine and frozen
        assert m.approve("gen/clip", o["blob"], "tester", root / "scene.lock").outcome == "locked"
    calls = len(provider.charged())
    assert calls == 1
    written = json.loads((root / "scene.out" / "requests.json").read_text())["requests"]
    assert [r["conditioning"] for r in written if r["id"] == "gen/clip"] == [
        [{"role": "first_frame", "source": {"kind": "render", "frame": AUTHORED}}]]  # as the script wrote it
    entry = read_lock(root / "scene.lock").assets["gen/clip"]
    (pin,) = entry["conditioning"]
    package = root / "scene.out" / "scene.pldn"
    assert pin["key"] == PackageFrames(CLI, package, "preview", env).render_key(frame, (1920, 1080))
    assert pin["key"] == PackageFrames(CLI, package, "preview", env).render_key({"v": 1, "frame": 29}, (1920, 1080))
    assert (pin["width"], pin["height"]) == (1920, 1080) and store.has(pin["blob"])
    row = PackageFrames(CLI, package, "preview", env).frame_row(frame, (1920, 1080))
    assert (row["index"], row["within"]) == (29, [])  # the frame before the clip shows no clip
    assert pin["frame"] == frame and pin.get("index") == 29  # the descriptor as given, and its index

    def status():
        b = builder.build()
        request = next(r for r in b.manifest["requests"] if r["id"] == "gen/clip")
        fs = frames(b.package)
        with materializer() as m:
            m.conditioner.frame_source = fs
            return m.status(request, LockDirectory(root / "scene.lock")).status, fs

    st, fs = status()  # an unchanged package: fresh by its render key, with no render
    assert (st, fs.renders) == ("LOCKED", 0) and fs is not made[0]
    script.write_text(script.read_text().replace("color=BLUE", "color=RED"))  # visibly changes frame 29
    st, fs = status()
    assert (st, fs.renders) == ("STALE_CONDITIONING", 1)
    assert len(provider.charged()) == calls  # no call after the first


def test_a_frame_within_its_own_clip_is_refused_as_a_cycle_through_the_real_ports(world, tmp_path, openrouter):
    """The daemon's ``within`` for an anchor inside the clip it conditions closes the ring:
    ``CONDITIONING_CYCLE``, before any frame is frozen and before any reservation. `scene.video`
    refuses such a frame at the author's line, so the manifest's descriptor is the test's: this
    is the materializer's own refusal of a manifest the SDK did not write."""
    root = world.proj
    LockDirectory.create(root / "scene.lock", "demo", "scene")
    script = _script(root, CLIP_SCENE)
    store = BlobStore(tmp_path / "blobs")
    env = {**world.env(), "PALLADION_BLOB_ROOT": str(store.root), "PALLADION_HOME": str(world.home)}
    made: list[PackageFrames] = []

    def frames(package):
        made.append(PackageFrames(CLI, package, "preview", env))
        return made[-1]

    provider, adapter = openrouter
    first = {"v": 1, "anchor": "gen/clip", "edge": "start", "offset": 0}  # the clip's own first frame
    builder = _Reanchored(ScriptBuilder(script, root / "scene.out", script_python(), env), first)
    with Materializer(home=world.home, store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[adapter(store)]) as m:
        log = run(builder, m, root / "scene.lock", frames=frames)
        assert not log.ok and log.code == CONDITIONING_CYCLE, log.as_json()
        assert made and made[-1].frame_row(first, (1920, 1080))["within"] == ["gen/clip"]
        assert sum(f.renders for f in made) == 0  # nothing rendered, so nothing frozen
        assert provider.charged() == [] and m.ledger.find() == []
    assert "gen/clip" not in read_lock(root / "scene.lock").assets


def test_the_daemon_these_tests_start_is_in_their_own_runtime_directory(world):
    """Not the user's shared one, and not left to idle: ``engine_runtime_dir`` stops it at the session's end."""
    script = _script(world.proj, 'scene = Scene(fps=30)\nc = Circle(radius=1, color=BLUE, key="c")\n'
                                 'scene.timeline = Sequential(FadeIn(c, run_time=1.0))\n')
    ScriptBuilder(script, world.proj / "scene.out", script_python(), world.env()).build()
    own = world.env()["PALLADION_RUNTIME_DIR"]
    status = subprocess.run([str(CLI), "daemon", "status"], env=world.env(), capture_output=True, text=True, timeout=120).stdout
    assert status.startswith("running") and f" at {own}/palladiond-" in status, status
    assert Path(own).name.startswith("pld-c6-") and list(Path(own).glob("palladiond-*.sock"))


def test_a_rendered_frame_is_the_pixels_of_its_render_key(world, tmp_path):
    script = _script(world.proj, 'scene = Scene(fps=30)\nc = Circle(radius=1, color=BLUE, key="c")\n'
                                 'scene.timeline = Sequential(FadeIn(c, run_time=1.0))\n')
    b = ScriptBuilder(script, world.proj / "scene.out", script_python(), world.env()).build()
    fs = PackageFrames(CLI, b.package, "preview", world.env())
    key = fs.render_key({"v": 1, "frame": 0}, (320, 180))
    png = fs.render_png({"v": 1, "frame": 0}, (320, 180))
    from palladion_materializer.pngio import png_size

    assert png_size(png) == (320, 180) and fs.renders == 1
    assert fs.render_key({"v": 1, "frame": 0}, (320, 180)) == key
    # An anchor goes to palladion keys as given (the port does not rewrite it into an index of
    # its own): this package has no generated clip "gen/x", so the daemon refuses it.
    with pytest.raises(EngineError, match=r"(?s)palladion keys exited 1: .*FRAME_UNRESOLVED"):
        fs.render_png({"v": 1, "anchor": "gen/x", "edge": "start", "offset": 0}, (320, 180))

