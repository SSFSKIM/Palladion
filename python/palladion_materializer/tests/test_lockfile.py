import copy
import os
import shutil

import pytest
from entries import H, H2, speech_entry, video_entry

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.codes import (
    APPROVAL_HASH_MISMATCH,
    LOCK_BLOB_MISMATCH,
    LOCK_BLOB_MISSING,
    LOCK_INVALID,
    MaterializerError,
)
from palladion_materializer.formats import (
    LockDirectory,
    dump_bytes,
    honour_entry,
    identity_hash,
    lock_dir_for,
    read_lock,
    validate_entry,
)

IMPORT = {"blob": H, "size": 10, "media_type": "image/svg+xml", "by": "owner", "at": "2026-12-07T10:00:00Z",
          "source_name": "planet-sketch.svg"}


@pytest.fixture
def store(tmp_path):
    return BlobStore(tmp_path / "blobs")


def test_lock_dir_for():
    assert lock_dir_for("scenes/riemann.py") == lock_dir_for("scenes/riemann.py").parent / "riemann.lock"
    assert str(lock_dir_for("scenes/riemann.py")) == os.path.join("scenes", "riemann.lock")


def test_lock_directory_round_trips_byte_identically(tmp_path, store):
    lock = LockDirectory.create(tmp_path / "riemann.lock", "calculus-series", "riemann")
    speech, video = speech_entry(store), video_entry()
    lock.write_asset("narr/intro-010", speech)
    lock.write_asset("gen/planet-pushin", video)
    lock.write_import("refs/planet-sketch", IMPORT)

    files = sorted(p.relative_to(lock.path).as_posix() for p in lock.path.rglob("*") if p.is_file())
    assert files == ["assets/gen/planet-pushin.json", "assets/narr/intro-010.json", "imports/refs/planet-sketch.json",
                     "lock.json"]
    assert (lock.path / "lock.json").read_bytes() == (
        b'{"format": "palladion.lock/1", "project": "calculus-series", "scene": "riemann"}\n'
    )

    loaded = read_lock(lock.path)
    assert (loaded.project, loaded.scene) == ("calculus-series", "riemann")
    assert loaded.assets == {"gen/planet-pushin": video, "narr/intro-010": speech}
    assert loaded.imports == {"refs/planet-sketch": IMPORT}

    # Read every file, write it back through the library into a fresh directory: byte-identical.
    copy_ = LockDirectory.create(tmp_path / "copy.lock", loaded.project, loaded.scene)
    for asset_id, entry in loaded.assets.items():
        copy_.write_asset(asset_id, entry)
    for name, entry in loaded.imports.items():
        copy_.write_import(name, entry)
    for rel in files:
        assert (copy_.path / rel).read_bytes() == (lock.path / rel).read_bytes(), rel


def test_create_is_idempotent_and_refuses_another_scene(tmp_path):
    LockDirectory.create(tmp_path / "s.lock", "p", "s")
    LockDirectory.create(tmp_path / "s.lock", "p", "s")
    with pytest.raises(MaterializerError) as e:
        LockDirectory.create(tmp_path / "s.lock", "p", "other")
    assert e.value.code == LOCK_INVALID


def test_reader_ignores_temporaries_and_refuses_strays(tmp_path):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_import("a", IMPORT)
    (lock.path / "imports" / ".a.json.x1y2.tmp").write_text("partial")
    (lock.path / "imports" / ".DS_Store").write_text("")
    assert lock.import_names() == ["a"]
    (lock.path / "imports" / "notes.txt").write_text("")
    with pytest.raises(MaterializerError) as e:
        lock.import_names()
    assert e.value.code == LOCK_INVALID
    os.remove(lock.path / "imports" / "notes.txt")
    (lock.path / "imports" / "Bad.json").write_bytes(dump_bytes(IMPORT))
    with pytest.raises(MaterializerError):
        lock.import_names()


@pytest.mark.parametrize("sub", ["assets", "imports"])
def test_entry_directory_that_is_not_a_directory(tmp_path, sub):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    (lock.path / sub).write_text("")
    with pytest.raises(MaterializerError) as e:
        lock.load()
    assert e.value.code == LOCK_INVALID


def test_absent_entry_directories_mean_empty(tmp_path):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    assert (lock.load().assets, lock.load().imports) == ({}, {})


@pytest.mark.parametrize("kind", ["dangling symlink", "symlink to a file", "directory"])
def test_entry_that_is_not_a_regular_file(tmp_path, kind):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_import("a", IMPORT)
    target = lock.path / "imports" / "b.json"
    if kind == "dangling symlink":
        os.symlink(tmp_path / "nowhere.json", target)
    elif kind == "symlink to a file":
        os.symlink(lock.import_path("a"), target)
    else:
        target.mkdir()
    with pytest.raises(MaterializerError) as e:
        lock.load()
    assert e.value.code == LOCK_INVALID
    if kind != "directory":
        with pytest.raises(MaterializerError) as e:
            lock.read_import("b")  # a direct lookup refuses it too; only absence is None
        assert e.value.code == LOCK_INVALID


def test_load_fails_when_an_enumerated_entry_cannot_be_read(tmp_path, monkeypatch):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_import("a", IMPORT)
    monkeypatch.setattr(LockDirectory, "import_names", lambda self: ["a", "gone"])  # vanished after the scan
    assert lock.read_import("gone") is None
    with pytest.raises(MaterializerError) as e:
        lock.load()
    assert e.value.code == LOCK_INVALID


def test_symlinked_directory_is_refused(tmp_path):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_import("a", IMPORT)
    (tmp_path / "elsewhere").mkdir()
    os.symlink(tmp_path / "elsewhere", lock.path / "imports" / "linked")
    with pytest.raises(MaterializerError) as e:
        lock.import_names()
    assert e.value.code == LOCK_INVALID


@pytest.mark.skipif(os.geteuid() == 0, reason="root reads unreadable directories")
def test_scan_errors_propagate(tmp_path):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    lock.write_import("refs/a", IMPORT)
    sub = lock.path / "imports" / "refs"
    os.chmod(sub, 0)
    try:
        with pytest.raises(PermissionError):
            lock.import_names()
    finally:
        os.chmod(sub, 0o755)


@pytest.mark.parametrize("bad", ["gen/planet.json/x", "gen/x.json"])
def test_lock_paths_refuse_json_segments(tmp_path, bad):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    for call in (lambda: lock.write_asset(bad, video_entry()), lambda: lock.read_asset(bad),
                 lambda: lock.write_import(bad, IMPORT)):
        with pytest.raises(MaterializerError) as e:
            call()
        assert e.value.code == LOCK_INVALID
    assert not (lock.path / "assets").exists() and not (lock.path / "imports").exists()


def test_write_refuses_approval_of_another_blob(tmp_path):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    entry = video_entry()
    entry["approval"]["blob"] = H2
    with pytest.raises(MaterializerError) as e:
        lock.write_asset("gen/x", entry)
    assert e.value.code == APPROVAL_HASH_MISMATCH
    assert not (lock.path / "assets").exists()


def test_float_literal_in_an_entry_file(tmp_path, store):
    lock = LockDirectory.create(tmp_path / "s.lock", "p", "s")
    path = lock.write_asset("gen/x", video_entry())
    path.write_bytes(path.read_bytes().replace(b'"frames": 150', b'"frames": 150.0'))
    with pytest.raises(MaterializerError) as e:
        lock.read_asset("gen/x")
    assert e.value.code == LOCK_INVALID and "float literal 150.0" in str(e.value)


def _speech_edits():
    return [
        lambda e: e.update(tier="draft"),
        lambda e: e.update(go_ahead={"by": "o", "at": "2026-12-07T10:00:00Z", "request_hash": e["request_hash"]}),
        lambda e: e.update(conditioning=[]),
        lambda e: e.update(request_hash="sha256:" + "0" * 64),
        lambda e: (e["request"]["spec"].update(text="Other text entirely."),
                   e.update(request_hash=identity_hash(e["request"]))),
        lambda e: e["request"].update(kind="video"),
        lambda e: e.update(size=e["size"] + 2),
        lambda e: e["media"].update(duration_flicks=e["media"]["duration_flicks"] + 1),
        lambda e: e["media"].update(codec="mp3"),
        lambda e: e["speech"]["words"].pop(),
        lambda e: e["speech"]["words"][0].update(c1=e["speech"]["words"][0]["c1"] + 1),
        lambda e: e["speech"]["words"][0].update(w="There"),
        lambda e: e["speech"]["words"][-1].update(t1=e["media"]["duration_flicks"] + 1),
        lambda e: e["speech"]["words"][0].update(t1=e["speech"]["words"][0]["t0"] - 1),
        lambda e: e["speech"]["words"][0].update(t0=0.0),
        lambda e: e["speech"]["timestamps"].update(trust="maybe"),
        lambda e: e["speech"].pop("alignment_blob"),
        lambda e: e["approval"].update(at="2026-12-07 10:00:00"),
        lambda e: e["provenance"].update(client_request_id="pldn-XYZ"),
        lambda e: e["provenance"].update(attempt=0),
        lambda e: e["provenance"]["cost"].update(amount="1e3"),
        lambda e: e["provenance"].update(note="x"),
        lambda e: e.update(extra=1),
        lambda e: e["provenance"].update(generated_request_hash=H),
        lambda e: e["provenance"].update(generated_rendition={"output_format": "mp3_44100_128"}),
        lambda e: e["speech"]["words"][0].update(c0=False),  # bool is not an integer
        lambda e: e["speech"]["words"][1].update(c1=True, c0=False),
    ]


@pytest.mark.parametrize("edit", _speech_edits())
def test_speech_entry_rejections(store, edit):
    entry = speech_entry(store)
    validate_entry(entry)
    edit(entry)
    with pytest.raises(MaterializerError) as e:
        validate_entry(entry)
    assert e.value.code == LOCK_INVALID


@pytest.mark.parametrize(
    "edit",
    [
        lambda e: e.pop("conditioning"),
        lambda e: e["conditioning"].pop(),
        lambda e: e["conditioning"][0].update(role="reference"),
        lambda e: e["conditioning"][0].pop("width"),
        lambda e: e["media"].update(frame_rate=[30]),
        lambda e: e["media"].update(frames=0),
        lambda e: e.update(accepted=[{"by": "o", "at": "2026-12-07T10:00:00Z"}]),
        lambda e: e["rendition"].update(size=[1, 2]),
        lambda e: e.update(speech={}),
        lambda e: e.update(go_ahead=None),  # final tier without its go-ahead
        lambda e: e["go_ahead"].update(request_hash=H),
        lambda e: e.update(rendition={"resolution": "720p"}),  # pin moved with no accept
        lambda e: _rehash(e, prompt="edited"),
        lambda e: (_rehash(e, prompt="edited"), e.update(accepted=[])),
    ],
)
def test_video_entry_rejections(edit):
    entry = video_entry()
    validate_entry(entry)
    edit(entry)
    with pytest.raises(MaterializerError) as e:
        validate_entry(entry)
    assert e.value.code == LOCK_INVALID


def _rehash(entry, **spec):
    entry["request"]["spec"].update(spec)
    entry["request_hash"] = identity_hash(entry["request"])


def test_accept_lets_the_pin_move_but_not_the_go_ahead():
    entry = video_entry()
    _rehash(entry, prompt="edited")
    entry["rendition"] = {"resolution": "720p"}
    entry["accepted"] = [{"by": "owner", "at": "2026-12-08T10:00:00Z", "from_request_hash": entry["provenance"]["generated_request_hash"]}]
    validate_entry(entry)
    entry["go_ahead"]["request_hash"] = entry["request_hash"]  # the go-ahead binds what was generated
    with pytest.raises(MaterializerError):
        validate_entry(entry)


def test_draft_entry_needs_no_go_ahead():
    entry = video_entry()
    entry.update(tier="draft", go_ahead=None)
    validate_entry(entry)


def test_reference_video_pin_has_no_size():
    req = {"kind": "video", "spec": {"provider": "openrouter", "model": "alibaba/wan-3.0", "prompt": "p", "duration_s": 4},
           "conditioning": [{"role": "reference_video", "source": {"kind": "blob", "blob": H2}}]}
    entry = video_entry(request=req)
    entry["conditioning"] = [{"role": "reference_video", "kind": "blob", "key": H2, "blob": H2}]
    entry["accepted"] = [{"by": "owner", "at": "2026-12-08T10:00:00Z", "from_request_hash": H}]
    validate_entry(entry)
    entry["conditioning"][0]["width"] = 640
    with pytest.raises(MaterializerError):
        validate_entry(entry)


def test_a_picture_that_went_to_a_drawer_as_it_was_has_no_size():
    req = {"kind": "image", "spec": {"provider": "open", "model": "flux-2-klein-4b", "prompt": "p", "aspect": [1, 1]},
           "conditioning": [{"role": "base", "source": {"kind": "blob", "blob": H2}}]}
    entry = video_entry(request=req)
    entry.update(kind="image", tier="draft", go_ahead=None, media={"container": "png", "width": 1024, "height": 1024}, rendition={})
    entry["conditioning"] = [{"role": "base", "kind": "blob", "key": H2, "blob": H2}]
    entry["accepted"] = [{"by": "owner", "at": "2026-12-08T10:00:00Z", "from_request_hash": H}]
    validate_entry(entry)
    for pin in ({**entry["conditioning"][0], "width": 640}, {**entry["conditioning"][0], "key": H}, None):  # one that was scaled is another file, and says its size
        with pytest.raises(MaterializerError):
            validate_entry({**entry, "conditioning": [pin]})


def test_honour_entry(store, tmp_path):
    entry = speech_entry(store)
    assert honour_entry(entry, store) == store.path(entry["blob"])
    assert honour_entry(entry, store, digest=True) == store.path(entry["blob"])

    other = copy.deepcopy(entry)
    other["approval"]["blob"] = H2
    with pytest.raises(MaterializerError) as e:
        honour_entry(other, store)
    assert e.value.code == LOCK_BLOB_MISMATCH

    with pytest.raises(MaterializerError) as e:
        honour_entry(entry, BlobStore(tmp_path / "empty"))
    assert e.value.code == LOCK_BLOB_MISSING

    # A flipped byte keeps the size: existence and size pass, the digest does not.
    path = store.path(entry["blob"])
    os.chmod(path, 0o644)
    data = bytearray(path.read_bytes())
    data[-1] ^= 1
    path.write_bytes(bytes(data))
    honour_entry(entry, store)
    with pytest.raises(MaterializerError) as e:
        honour_entry(entry, store, digest=True)
    assert e.value.code == LOCK_BLOB_MISMATCH

    path.write_bytes(bytes(data[:-1]))
    with pytest.raises(MaterializerError) as e:
        honour_entry(entry, store)
    assert e.value.code == LOCK_BLOB_MISMATCH


def test_entries_read_from_a_copied_directory(tmp_path, store):
    """A lock directory is plain files: a copy (a git checkout) reads the same."""
    lock = LockDirectory.create(tmp_path / "a" / "s.lock", "p", "s")
    lock.write_asset("narr/a", speech_entry(store))
    shutil.copytree(lock.path, tmp_path / "b" / "s.lock")
    assert read_lock(tmp_path / "b" / "s.lock").assets == read_lock(lock.path).assets


def test_a_new_lock_directory_never_exists_without_its_header(tmp_path, monkeypatch):
    """A process starting beside the one that creates a scene's lock directory refuses a directory
    with no ``lock.json``; so the directory appears with it, at every instant another could look."""
    from palladion_materializer import durable

    lock_dir = tmp_path / "scenes" / "riemann.lock"
    seen = []

    def looking(real):
        def call(*args, **kw):
            seen.append(lock_dir.exists() and not (lock_dir / "lock.json").is_file())
            result = real(*args, **kw)
            seen.append(lock_dir.exists() and not (lock_dir / "lock.json").is_file())
            return result
        return call

    for name in ("replace", "rename", "mkdir", "open", "fsync"):
        monkeypatch.setattr(durable.os, name, looking(getattr(os, name)))
    lock = LockDirectory.create(lock_dir, "calculus-series", "riemann")
    monkeypatch.undo()
    assert seen and not any(seen)
    assert lock.header() == {"format": "palladion.lock/1", "project": "calculus-series", "scene": "riemann"}
    assert os.listdir(lock_dir.parent) == ["riemann.lock"] and os.listdir(lock_dir) == ["lock.json"]
    assert stat_mode(lock_dir) == stat_mode(lock_dir.parent)  # an ordinary directory of the checkout


def stat_mode(path):
    return os.stat(path).st_mode & 0o777


def _create(lock_dir, scene, barrier, out):
    barrier.wait()
    try:
        out.put(("ok", LockDirectory.create(lock_dir, "calculus-series", scene).header()["scene"]))
    except MaterializerError as e:
        out.put((e.code, e.message))


def test_racing_creators_of_one_lock_directory_agree(tmp_path):
    """Two processes creating one scene's lock directory both get it; for two scenes, one is refused."""
    import multiprocessing

    ctx = multiprocessing.get_context("spawn")
    for round_ in range(8):
        for scenes in (("riemann", "riemann"), ("riemann", "taylor")):
            lock_dir = tmp_path / f"{round_}-{scenes[1]}" / "riemann.lock"
            barrier, out = ctx.Barrier(2), ctx.Queue()
            procs = [ctx.Process(target=_create, args=(lock_dir, s, barrier, out)) for s in scenes]
            for p in procs:
                p.start()
            results = sorted(out.get(timeout=60) for _ in procs)
            for p in procs:
                p.join(timeout=60)
            winner = LockDirectory(lock_dir).header()["scene"]
            if scenes[0] == scenes[1]:
                assert results == [("ok", "riemann")] * 2
            else:
                assert results[1] == ("ok", winner) and results[0][0] == LOCK_INVALID, results
            assert os.listdir(lock_dir.parent) == ["riemann.lock"]  # the loser's temporary is gone


def test_an_existing_directory_without_a_header_is_adopted_only_when_it_holds_nothing(tmp_path):
    empty = tmp_path / "a" / "riemann.lock"
    empty.mkdir(parents=True)
    (empty / ".lock.json.x1.tmp").write_text("{")  # what an interrupted creation of an earlier build left
    assert LockDirectory.create(empty, "p", "riemann").header()["scene"] == "riemann"
    appeared = LockDirectory(tmp_path / "b" / "riemann.lock")  # an empty directory that shows up mid-creation
    appeared.path.mkdir(parents=True)
    appeared._appear(dump_bytes({"format": "palladion.lock/1", "project": "p", "scene": "riemann"}))
    assert appeared.header()["scene"] == "riemann" and os.listdir(appeared.path.parent) == ["riemann.lock"]
    held = tmp_path / "c" / "riemann.lock"
    (held / "assets").mkdir(parents=True)
    (held / "assets" / "x.json").write_text("{}")
    with pytest.raises(MaterializerError) as e:
        LockDirectory.create(held, "p", "riemann")
    assert e.value.code == LOCK_INVALID and "assets" in e.value.message
    assert not (held / "lock.json").exists() and os.listdir(held.parent) == ["riemann.lock"]


def test_adopting_an_empty_directory_never_replaces_a_header_written_meanwhile(tmp_path, monkeypatch):
    """Two adopters of one empty directory: one writes the header, the other compares it."""
    from palladion_materializer.formats import lockfile

    real = lockfile.write_new
    for rival_scene, mine in (("riemann", "riemann"), ("taylor", "riemann")):
        lock_dir = tmp_path / rival_scene / "riemann.lock"
        lock_dir.mkdir(parents=True)

        def rival_first(path, data, *args, **kw):
            real(path, dump_bytes({"format": "palladion.lock/1", "project": "p", "scene": rival_scene}), *args, **kw)
            return real(path, data, *args, **kw)

        monkeypatch.setattr(lockfile, "write_new", rival_first)
        if rival_scene == mine:
            assert LockDirectory.create(lock_dir, "p", mine).header()["scene"] == mine
        else:
            with pytest.raises(MaterializerError) as e:
                LockDirectory.create(lock_dir, "p", mine)
            assert e.value.code == LOCK_INVALID and "is for p/taylor" in e.value.message
        monkeypatch.undo()
        assert LockDirectory(lock_dir).header()["scene"] == rival_scene and os.listdir(lock_dir) == ["lock.json"]


def test_the_headerless_check_takes_a_header_that_arrives_while_it_looks(tmp_path, monkeypatch):
    from palladion_materializer.formats import lockfile

    lock_dir = tmp_path / "riemann.lock"
    lock_dir.mkdir()
    real = os.listdir

    def adopted_meanwhile(path):
        names = real(path)
        (lock_dir / "lock.json").write_bytes(dump_bytes({"format": "palladion.lock/1", "project": "p", "scene": "riemann"}))
        return names + ["lock.json"]

    monkeypatch.setattr(lockfile.os, "listdir", adopted_meanwhile)
    LockDirectory(lock_dir).refuse_headerless()  # no refusal: the directory has its header now


@pytest.mark.skipif(os.geteuid() == 0, reason="root reads any directory")
def test_a_headerless_directory_that_cannot_be_listed_is_invalid(tmp_path):
    lock_dir = tmp_path / "riemann.lock"
    lock_dir.mkdir()
    os.chmod(lock_dir, 0o300)
    try:
        with pytest.raises(MaterializerError) as e:
            LockDirectory(lock_dir).refuse_headerless()
    finally:
        os.chmod(lock_dir, 0o755)
    assert e.value.code == LOCK_INVALID and "cannot be listed" in e.value.message
