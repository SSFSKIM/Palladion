"""The ``tex`` lock entry (C6-D7): one externally typeset equation, keyed by its request."""

import copy
import hashlib
import json
import multiprocessing
import os
import re

import pytest

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.codes import LOCK_BLOB_MISMATCH, LOCK_BLOB_MISSING, LOCK_INVALID, MaterializerError
from palladion_materializer.formats import (
    LockDirectory,
    dump_bytes,
    loads,
    read_lock,
    read_tex,
    tex_key,
    validate_tex,
    write_tex,
)

REQUEST = {
    "source": r"\int_0^1 x^2\,dx",
    "preamble": r"\documentclass[preview]{standalone}\usepackage{amsmath}",
    "template": "\\begin{document}\n\\begin{align*}\n%s\n\\end{align*}\n\\end{document}\n",
    "arguments": {"compiler": ["latex", "-output-format=dvi"], "dvisvgm": ["--page=1", "--no-fonts"]},
}
TOOLCHAIN = {"latex": "pdfTeX 3.141592653-2.6-1.40.26", "dvisvgm": "3.4"}
SVG = b'<svg xmlns="http://www.w3.org/2000/svg"><path d="M0 0h1"/></svg>\n'
SVG2 = b'<svg xmlns="http://www.w3.org/2000/svg"><path d="M0 0h2"/></svg>\n'


@pytest.fixture
def store(tmp_path):
    return BlobStore(tmp_path / "blobs")


def write(lock_dir, store, request=REQUEST, data=SVG, **kw):
    blob = store.put_bytes(data)
    return write_tex(lock_dir, "calculus-series", "riemann", request, blob, len(data), TOOLCHAIN, "c3:mathtex", **kw)


def entry_path(lock_dir, request=REQUEST):
    return lock_dir / "tex" / (tex_key(request).removeprefix("sha256:") + ".json")


def edited(edit, request=REQUEST):
    r = copy.deepcopy(request)
    edit(r)
    return r


# --- the key ------------------------------------------------------------------------


def test_key_is_the_canonical_hash_of_the_whole_request_and_ignores_member_order():
    expected = "sha256:" + hashlib.sha256(
        json.dumps(REQUEST, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
    ).hexdigest()
    assert tex_key(REQUEST) == expected
    reordered = {k: REQUEST[k] for k in reversed(list(REQUEST))}
    reordered["arguments"] = {k: REQUEST["arguments"][k] for k in reversed(list(REQUEST["arguments"]))}
    assert list(reordered) != list(REQUEST)
    assert tex_key(reordered) == expected


@pytest.mark.parametrize(
    "edit",
    [
        lambda r: r.update(source=r["source"] + " "),
        lambda r: r.update(preamble=r["preamble"] + r"\usepackage{amssymb}"),
        lambda r: r.update(template=r["template"].replace("align*", "gather*")),
        lambda r: r["arguments"]["compiler"].append("-interaction=nonstopmode"),
        lambda r: r["arguments"]["dvisvgm"].append("--exact-bbox"),
        lambda r: r["arguments"]["dvisvgm"].reverse(),  # the order passed is part of what was asked
    ],
)
def test_key_changes_with_every_request_member(edit):
    assert tex_key(edited(edit)) != tex_key(REQUEST)


def test_key_changes_with_the_order_of_compiler_arguments():
    def with_compiler(*args):
        return edited(lambda r: r["arguments"].update(compiler=["latex", *args]))

    assert tex_key(with_compiler("-a", "-b")) != tex_key(with_compiler("-b", "-a"))


def test_nothing_outside_the_request_moves_the_key(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    first = write(lock_dir, store)
    second = write_tex(lock_dir, "calculus-series", "riemann", REQUEST, store.put_bytes(SVG2), len(SVG2),
                       {"latex": "LuaHBTeX 1.18"}, "someone-else", replace=True, at="2027-01-01T00:00:00Z")
    assert first["key"] == second["key"] == tex_key(REQUEST)
    assert [p.name for p in (lock_dir / "tex").iterdir()] == [entry_path(lock_dir).name]


def test_key_refuses_a_malformed_request():
    with pytest.raises(MaterializerError) as e:
        tex_key(edited(lambda r: r.update(extra="x")))
    assert e.value.code == LOCK_INVALID


# --- writing and reading ------------------------------------------------------------


def test_write_then_read(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    entry = write(lock_dir, store, at="2026-12-09T10:00:00Z")
    assert entry == {
        "kind": "tex",
        "key": tex_key(REQUEST),
        "request": REQUEST,
        "blob": "sha256:" + hashlib.sha256(SVG).hexdigest(),
        "size": len(SVG),
        "media_type": "image/svg+xml",
        "toolchain": TOOLCHAIN,
        "by": "c3:mathtex",
        "at": "2026-12-09T10:00:00Z",
    }
    assert loads((lock_dir / "lock.json").read_bytes(), LOCK_INVALID) == {
        "format": "palladion.lock/1", "project": "calculus-series", "scene": "riemann"}
    assert read_tex(lock_dir, REQUEST, store) == entry
    assert LockDirectory(lock_dir).tex_path(entry["key"]) == entry_path(lock_dir)


def test_default_time_is_the_current_utc_second(tmp_path, store):
    from datetime import datetime, timezone

    before = datetime.now(timezone.utc).replace(microsecond=0)
    at = write(tmp_path / "s.lock", store)["at"]
    after = datetime.now(timezone.utc)
    assert re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z", at)
    assert before <= datetime.strptime(at, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc) <= after


def test_round_trip_through_the_serializer_is_byte_identical(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    data = entry_path(lock_dir).read_bytes()
    assert dump_bytes(loads(data, LOCK_INVALID)) == data
    assert data.endswith(b"}\n")


def test_create_only_keeps_the_first_binding(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    first = write(lock_dir, store, at="2026-12-09T10:00:00Z")
    before = entry_path(lock_dir).read_bytes()
    again = write(lock_dir, store, data=SVG2, at="2026-12-09T11:00:00Z")
    assert again == first
    assert entry_path(lock_dir).read_bytes() == before
    assert read_tex(lock_dir, REQUEST, store)["blob"] == first["blob"]


def test_replace_moves_the_binding(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    first = write(lock_dir, store)
    moved = write(lock_dir, store, data=SVG2, replace=True)
    assert moved["blob"] != first["blob"]
    assert read_tex(lock_dir, REQUEST, store) == moved


def test_create_only_refuses_to_stand_on_an_invalid_entry(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    entry_path(lock_dir).write_text("{")
    with pytest.raises(MaterializerError) as e:
        write(lock_dir, store)
    assert e.value.code == LOCK_INVALID
    assert write(lock_dir, store, replace=True)["blob"] == store.put_bytes(SVG)  # replace repairs it


def test_write_refuses_a_lock_directory_of_another_scene(tmp_path, store):
    LockDirectory.create(tmp_path / "riemann.lock", "calculus-series", "other")
    with pytest.raises(MaterializerError) as e:
        write(tmp_path / "riemann.lock", store)
    assert e.value.code == LOCK_INVALID
    assert not (tmp_path / "riemann.lock" / "tex").exists()


def _race(lock_dir, blob_root, data, barrier, out):
    store = BlobStore(blob_root)
    blob = store.put_bytes(data)
    barrier.wait()
    entry = write_tex(lock_dir, "calculus-series", "riemann", REQUEST, blob, len(data), TOOLCHAIN, f"w{data[-8:]!r}")
    out.put(entry)


def test_racing_writers_agree_on_one_entry(tmp_path):
    """No check-then-write window: of two processes writing one key, exactly one creates it."""
    ctx = multiprocessing.get_context("spawn")
    for round_ in range(12):
        lock_dir = tmp_path / f"r{round_}.lock"
        barrier, out = ctx.Barrier(2), ctx.Queue()
        procs = [ctx.Process(target=_race, args=(lock_dir, tmp_path / "blobs", d, barrier, out)) for d in (SVG, SVG2)]
        for p in procs:
            p.start()
        results = [out.get(timeout=60) for _ in procs]
        for p in procs:
            p.join(timeout=60)
            assert p.exitcode == 0
        on_disk = loads(entry_path(lock_dir).read_bytes(), LOCK_INVALID)
        assert results[0] == results[1] == on_disk, f"round {round_}"
        assert sorted(os.listdir(lock_dir / "tex")) == [entry_path(lock_dir).name]  # no temporaries left


# --- refusals -----------------------------------------------------------------------


def test_absent_is_none(tmp_path, store):
    assert read_tex(tmp_path / "missing.lock", REQUEST, store) is None
    lock_dir = tmp_path / "riemann.lock"
    LockDirectory.create(lock_dir, "calculus-series", "riemann")
    assert read_tex(lock_dir, REQUEST, store) is None
    write(lock_dir, store)
    assert read_tex(lock_dir, edited(lambda r: r.update(source="x")), store) is None


def _refused(lock_dir, store, code=LOCK_INVALID, request=REQUEST):
    with pytest.raises(MaterializerError) as e:
        read_tex(lock_dir, request, store)
    assert e.value.code == code, e.value
    return e.value


def test_malformed_entry_file_is_invalid(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    entry_path(lock_dir).write_text('{"kind": "tex", "size": 1.5}')
    _refused(lock_dir, store)


def test_entry_whose_key_is_not_its_requests_hash_is_invalid(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    entry = write(lock_dir, store)
    entry["request"] = edited(lambda r: r.update(source="y"))  # key and file name still REQUEST's
    entry_path(lock_dir).write_bytes(dump_bytes(entry))
    assert "$.key" in _refused(lock_dir, store).where


def test_entry_under_another_keys_file_name_is_invalid(tmp_path, store):
    """A self-consistent entry for request B in request A's file: the request is not the one asked for."""
    lock_dir = tmp_path / "riemann.lock"
    other = edited(lambda r: r.update(source="y"))
    write(lock_dir, store, request=other)
    os.replace(entry_path(lock_dir, other), entry_path(lock_dir))
    _refused(lock_dir, store)
    with pytest.raises(MaterializerError) as e:
        LockDirectory(lock_dir).load()
    assert e.value.code == LOCK_INVALID


def test_entry_that_is_not_a_regular_file_is_invalid(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    entry = write(lock_dir, store)
    real = tmp_path / "elsewhere.json"
    real.write_bytes(dump_bytes(entry))
    os.remove(entry_path(lock_dir))
    os.symlink(real, entry_path(lock_dir))
    _refused(lock_dir, store)


def test_missing_blob(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    _refused(lock_dir, BlobStore(tmp_path / "empty"), LOCK_BLOB_MISSING)


def test_wrong_size_blob(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    entry = write(lock_dir, store)
    entry["size"] += 1
    entry_path(lock_dir).write_bytes(dump_bytes(entry))
    _refused(lock_dir, store, LOCK_BLOB_MISMATCH)


def valid_entry():
    blob = "sha256:" + hashlib.sha256(SVG).hexdigest()
    return {"kind": "tex", "key": tex_key(REQUEST), "request": copy.deepcopy(REQUEST), "blob": blob,
            "size": len(SVG), "media_type": "image/svg+xml", "toolchain": dict(TOOLCHAIN), "by": "c3:mathtex",
            "at": "2026-12-09T10:00:00Z"}


# Edits that break the entry, with the JSON path the refusal names. Shared with the schema parity test.
INVALID = [
    (lambda e: e.update(kind="asset"), "$.kind"),
    (lambda e: e.pop("toolchain"), "$"),
    (lambda e: e.update(extra=1), "$"),
    (lambda e: e.update(key="sha256:" + "0" * 63), "$.key"),
    (lambda e: e["request"].pop("template"), "$.request"),
    (lambda e: e["request"].update(engine="tex"), "$.request"),
    (lambda e: e["request"].update(source=""), "$.request.source"),
    (lambda e: e["request"].update(preamble=None), "$.request.preamble"),
    (lambda e: e["request"].update(template=3), "$.request.template"),
    (lambda e: e["request"]["arguments"].pop("dvisvgm"), "$.request.arguments"),
    (lambda e: e["request"]["arguments"].update(env=[]), "$.request.arguments"),
    (lambda e: e["request"]["arguments"].update(compiler=[]), "$.request.arguments.compiler"),
    (lambda e: e["request"]["arguments"].update(compiler=["", "-x"]), "$.request.arguments.compiler[0]"),
    (lambda e: e["request"]["arguments"].update(compiler="latex"), "$.request.arguments.compiler"),
    (lambda e: e["request"]["arguments"].update(compiler=["/usr/bin/latex"]), "$.request.arguments.compiler[0]"),
    (lambda e: e["request"]["arguments"].update(compiler=["tex\\latex.exe"]), "$.request.arguments.compiler[0]"),
    (lambda e: e["request"]["arguments"].update(dvisvgm=["--page=1", 1]), "$.request.arguments.dvisvgm[1]"),
    (lambda e: e.update(blob="sha256:" + "A" * 64), "$.blob"),
    (lambda e: e.update(size=-1), "$.size"),
    (lambda e: e.update(size=1.5), "$.size"),
    (lambda e: e.update(size=True), "$.size"),
    (lambda e: e.update(media_type=""), "$.media_type"),
    (lambda e: e.update(toolchain={"latex": {"version": "x"}}), "$.toolchain.latex"),
    (lambda e: e.update(toolchain=["latex"]), "$.toolchain"),
    (lambda e: e.update(by=""), "$.by"),
    (lambda e: e.update(at="2026-12-09 10:00:00"), "$.at"),
]


# What only the library checks: a schema cannot hash.
LIBRARY_ONLY = [(lambda e: e.update(key="sha256:" + "0" * 64), "$.key")]


def test_valid_entry_passes():
    assert validate_tex(valid_entry()) == valid_entry()


@pytest.mark.parametrize("edit,where", INVALID + LIBRARY_ONLY)
def test_validator_refusals_name_the_path(edit, where):
    entry = valid_entry()
    edit(entry)
    with pytest.raises(MaterializerError) as e:
        validate_tex(entry)
    assert e.value.code == LOCK_INVALID
    assert e.value.where == where, e.value


# --- the directory ------------------------------------------------------------------


def test_load_sees_tex_entries(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    a = write(lock_dir, store)
    b = write(lock_dir, store, request=edited(lambda r: r.update(source="y")), data=SVG2)
    lock = read_lock(lock_dir)
    assert lock.tex == {a["key"]: a, b["key"]: b}
    assert LockDirectory(lock_dir).tex_keys() == sorted([a["key"], b["key"]])
    assert (lock.assets, lock.imports) == ({}, {})


@pytest.mark.parametrize("stray", ["notes.txt", "ABCD.json", "sub/x.json", "sha256:" + "0" * 64 + ".json"])
def test_load_refuses_strays_in_the_tex_directory(tmp_path, store, stray):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    (lock_dir / "tex" / ".x.json.123.tmp").write_text("partial")  # an interrupted write's temporary is ignored
    assert len(LockDirectory(lock_dir).tex_keys()) == 1
    path = lock_dir / "tex" / stray
    path.parent.mkdir(exist_ok=True)
    path.write_text("{}")
    with pytest.raises(MaterializerError) as e:
        LockDirectory(lock_dir).load()
    assert e.value.code == LOCK_INVALID


def test_tex_path_refuses_a_malformed_key(tmp_path):
    with pytest.raises(MaterializerError) as e:
        LockDirectory(tmp_path).tex_path("sha256:../../x")
    assert e.value.code == LOCK_INVALID


# --- what the review of the entry found ---------------------------------------------


def test_a_lock_directory_without_its_header_binds_nothing(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    (lock_dir / "lock.json").unlink()
    _refused(lock_dir, store)


def test_a_linked_tex_directory_is_refused_by_reads_and_writes(tmp_path, store):
    """A scene whose ``tex/`` points at another scene's neither reads nor replaces that scene's bindings."""
    other = tmp_path / "other.lock"
    theirs = write(other, store)
    before = entry_path(other).read_bytes()
    lock_dir = tmp_path / "riemann.lock"
    LockDirectory.create(lock_dir, "calculus-series", "riemann")
    (lock_dir / "tex").symlink_to(other / "tex", target_is_directory=True)
    _refused(lock_dir, store)
    for replace in (False, True):
        with pytest.raises(MaterializerError) as e:
            write(lock_dir, store, data=SVG2, replace=replace)
        assert e.value.code == LOCK_INVALID
    assert entry_path(other).read_bytes() == before and read_tex(other, REQUEST, store) == theirs


def test_an_entry_found_only_by_case_folding_is_refused(tmp_path, store):
    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    p = entry_path(lock_dir)
    shouted = p.with_name(p.name[:64].upper() + ".json")
    p.rename(shouted)
    if not p.exists():
        pytest.skip("this filesystem tells the two names apart: the entry is simply absent")
    _refused(lock_dir, store)


def test_a_writer_that_finds_the_name_taken_flushes_the_directory_before_it_returns(tmp_path, store, monkeypatch):
    """The standing entry it returns may be a racing writer's whose own flush has not happened yet."""
    from palladion_materializer import durable

    lock_dir = tmp_path / "riemann.lock"
    write(lock_dir, store)
    flushed = []
    monkeypatch.setattr(durable, "fsync_chain", lambda directory, upto: flushed.append(os.fspath(directory)))
    assert write(lock_dir, store, data=SVG2)["size"] == len(SVG)  # the first binding stands
    assert flushed == [os.fspath(lock_dir / "tex")]


@pytest.mark.parametrize("program", ["/opt/homebrew/bin/latex", "bin/latex", "C:\\texlive\\latex.exe"])
def test_the_compiler_is_named_not_located(program):
    with pytest.raises(MaterializerError) as e:
        tex_key(edited(lambda r: r["arguments"].update(compiler=[program, "-output-format=dvi"])))
    assert (e.value.code, e.value.where) == (LOCK_INVALID, "$.request.arguments.compiler[0]")


def test_the_command_line_verifies_pushes_and_hydrates_tex_blobs(tmp_path):
    """The SVGs are in no package's closure: `lock push` carries them, `lock verify` hydrates and hashes them."""
    from helpers import PROJECT, SCENE, Env

    host = Env(tmp_path / "host1")
    _, lock_dir = host.checkout("work")
    store = BlobStore(host.home / "blobs")
    blob = store.put_bytes(SVG)
    entry = write_tex(lock_dir, PROJECT, SCENE, REQUEST, blob, len(SVG), TOOLCHAIN, "c3:mathtex")

    def verify(env, lock):
        p = env.cli("lock", "verify", "--lock-dir", lock)
        return p.returncode, json.loads(p.stdout)

    assert verify(host, lock_dir) == (0, [{"section": "tex", "id": entry["key"], "status": "ok", "blob": blob}])
    assert json.loads(host.cli("closure", "push", "--lock-dir", lock_dir).stdout) == []  # no package names it
    pushed = host.cli("lock", "push", "--lock-dir", lock_dir)
    assert pushed.returncode == 0 and json.loads(pushed.stdout) == [blob], pushed.stderr

    clone = Env(tmp_path / "host2", remote=host.remote)  # an empty store, the same remote, no TeX
    _, lock2 = clone.checkout("clone")
    import shutil

    shutil.copytree(lock_dir, lock2)
    assert verify(clone, lock2)[0] == 0
    theirs = BlobStore(clone.home / "blobs")
    assert read_tex(lock2, REQUEST, theirs) == entry and theirs.get(blob).read_bytes() == SVG

    path = theirs.get(blob)  # the same size, other bytes: only the digest tells
    os.chmod(path, 0o644)
    path.write_bytes(SVG2)
    code, res = verify(clone, lock2)
    assert code == 1 and [r["status"] for r in res] == [LOCK_BLOB_MISMATCH]

    # a clone that typesets another equation pushes it without holding the lock's other blobs
    other = Env(tmp_path / "host4", remote=host.remote)
    _, lock4 = other.checkout("other")
    shutil.copytree(lock_dir, lock4)
    request2 = edited(lambda r: r.update(source="y"))
    blob2 = BlobStore(other.home / "blobs").put_bytes(SVG2)
    write_tex(lock4, PROJECT, SCENE, request2, blob2, len(SVG2), TOOLCHAIN, "c3:mathtex")
    pushed = other.cli("lock", "push", "--lock-dir", lock4)
    assert pushed.returncode == 0 and json.loads(pushed.stdout) == sorted([blob, blob2]), pushed.stderr
    assert (host.remote_dir / "sha256" / blob2.split(":", 1)[1]).read_bytes() == SVG2

    # the remote's copy is damaged: the entry is reported, the others still are, and the output is still JSON
    (host.remote_dir / "sha256" / blob.split(":", 1)[1]).write_bytes(SVG2)
    damaged = Env(tmp_path / "host5", remote=host.remote)
    _, lock5 = damaged.checkout("damaged")
    shutil.copytree(lock4, lock5)
    code, res = verify(damaged, lock5)
    assert code == 1 and {r["blob"]: r["status"] for r in res} == {blob: LOCK_BLOB_MISMATCH, blob2: "ok"}

    alone = Env(tmp_path / "host3", remote=None)  # no remote and no blob
    _, lock3 = alone.checkout("alone")
    shutil.copytree(lock_dir, lock3)
    code, res = verify(alone, lock3)
    assert code == 1 and [r["status"] for r in res] == [LOCK_BLOB_MISSING]
