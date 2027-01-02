"""tools/gate: blobs named by a manifest, delivered to each host's store.

A fake `ssh` on PATH runs the remote side on this machine under another HOME,
so the whole path runs here: tools/on's sync, the store status, the streamed
transfer and the job reading $PALLADION_GATE_BLOBS.
"""

import hashlib
import json
import os
import shutil
import stat
import subprocess
from pathlib import Path

import pytest
from conftest import REPO, run_group, sh, write

HOSTS = """
[host.a]
description = "this machine"
[host.r]
description = "a machine over ssh"
ssh = "fake"
"""

FAKE_SSH = r"""#!/usr/bin/env bash
# ssh [options] target command...: run the command here, in the fake remote's home.
while [ $# -gt 0 ]; do
  case "$1" in -o|-p|-l|-i|-F|-J|-b|-c|-E|-S|-W) shift 2 ;; -*) shift ;; *) break ;; esac
done
shift
unset PALLADION_BLOB_ROOT PALLADION_HOME PALLADION_DEPS XDG_DATA_HOME
export HOME="$FAKE_REMOTE_HOME"
cd "$HOME" && exec bash -c "$*"
"""


@pytest.fixture
def repo(checkout, tmp_path):
    shutil.copytree(REPO / "python/palladion_materializer/src/palladion_materializer",
                    checkout / "python/palladion_materializer/src/palladion_materializer",
                    ignore=shutil.ignore_patterns("__pycache__"))
    write(checkout, "ci/hosts.toml", HOSTS)
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    (bin_dir / "ssh").write_text(FAKE_SSH)
    (bin_dir / "ssh").chmod(0o755)
    # the remote machine has the dependency install for the lock (the gate checks it first)
    tool = lambda arg: subprocess.run([str(checkout / "tools/env"), arg], capture_output=True, text=True,  # noqa: E731
                                      check=True).stdout.strip()
    install = tmp_path / "remote-home/.local/share/palladion-deps" / tool("--platform") / tool("--lock-hash")
    install.mkdir(parents=True)
    (install / "env.sh").write_text("")
    return checkout


def env_for(tmp_path, **extra):
    (tmp_path / "home").mkdir(exist_ok=True)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("PALLADION_GATE", "PALLADION_BLOB", "PALLADION_HOME")) and k != "GITHUB_ACTIONS"}
    env.update(PATH=f"{tmp_path / 'bin'}:{env['PATH']}", FAKE_REMOTE_HOME=str(tmp_path / "remote-home"),
               PALLADION_BLOB_ROOT=str(tmp_path / "local-store"), PALLADION_GATE_SLOTS_DIR=str(tmp_path / "slots"),
               # A home of the test's own: every test checkout is `wt`, and a run that reaches a
               # machine takes ~/.local/share/palladion-gate/live/wt.lock, which two test runs on
               # one machine would otherwise share. The dependency install stays the machine's.
               HOME=str(tmp_path / "home"),
               PALLADION_DEPS=os.environ.get("PALLADION_DEPS") or str(Path.home() / ".local/share/palladion-deps"))
    env.update(extra)
    return env


def gate(root, tmp_path, *args, **extra):
    return run_group([str(root / "tools/gate"), *args], cwd=root, env=env_for(tmp_path, **extra))


def run(root, tmp_path, job, **extra):
    rd = tmp_path / "run"
    shutil.rmtree(rd, ignore_errors=True)
    r = gate(root, tmp_path, "run", job, "--as", "a", "--run-dir", str(rd), **extra)
    assert (rd / "summary.json").is_file(), \
        f"the run left no summary (exit {r.returncode}):\n{r.stdout}\n{r.stderr}"
    summary = json.loads((rd / "summary.json").read_text())
    return r, {n["host"]: n for n in summary["nodes"]}, rd


def add_blob(root, tmp_path, data: bytes, name="data.bin", manifest="ci/blobs/t.json"):
    f = tmp_path / f"src-{name}"
    f.write_bytes(data)
    r = gate(root, tmp_path, "blobs", "add", manifest, name, str(f))
    assert r.returncode == 0, r.stderr
    return json.loads(r.stdout)["blob"]


def store_path(store, blob):
    hx = blob.split(":")[1]
    return store / "sha256" / hx[:2] / hx


REMOTE_STORE = "remote-home/.local/share/palladion/blobs"


def job(hosts, check='test "$(cat "$PALLADION_GATE_BLOBS/data.bin")" = hello-blob'):
    return f"""
        [[job]]
        name = "reads"
        hosts = {json.dumps(hosts)}
        blobs = "ci/blobs/t.json"
        run = '{check}'
    """


def regular_files(d):
    for base, _, files in os.walk(d):
        for f in files:
            p = os.path.join(base, f)
            if not os.path.islink(p):
                yield p


def test_a_remote_host_gets_the_blob_once_and_the_job_reads_it(repo, tmp_path):
    blob = add_blob(repo, tmp_path, b"hello-blob")
    write(repo, "ci/jobs.d/t.toml", job(["r"]))
    r, nodes, rd = run(repo, tmp_path, "reads")
    assert nodes["r"]["status"] == "pass", r.stdout + (rd / "r/reads/log.txt").read_text()
    log = (rd / "r/reads/log.txt").read_text()
    assert "sending data.bin" in log
    there = store_path(tmp_path / REMOTE_STORE, blob)
    assert there.read_bytes() == b"hello-blob" and not there.stat().st_mode & stat.S_IWUSR
    r, nodes, rd = run(repo, tmp_path, "reads")
    assert nodes["r"]["status"] == "pass" and "sending" not in (rd / "r/reads/log.txt").read_text()
    # The bytes live only in the stores: run directories hold links.
    for d in (rd, tmp_path / "remote-home/.local/share/palladion-gate"):
        for p in regular_files(d):
            assert b"hello-blob" != open(p, "rb").read(), p


def test_a_blob_missing_here_fails_before_anything_is_sent(repo, tmp_path):
    write(repo, "ci/blobs/t.json", json.dumps({"format": "palladion.gate-blobs/1", "blobs": [
        {"name": "data.bin", "blob": "sha256:" + hashlib.sha256(b"absent").hexdigest(), "size": 6}]}))
    write(repo, "ci/jobs.d/t.toml", job(["r"]))
    r, nodes, rd = run(repo, tmp_path, "reads")
    assert r.returncode == 1 and nodes["r"]["status"] == "fail"
    assert "data.bin" in nodes["r"]["reason"] and "nothing was sent" in nodes["r"]["reason"]
    assert not (tmp_path / REMOTE_STORE).exists()


def test_a_partial_transfer_resumes_and_bad_copies_are_replaced(repo, tmp_path):
    data = os.urandom(3 << 20)
    blob = add_blob(repo, tmp_path, data)
    write(repo, "ci/jobs.d/t.toml", job(["r"], check=f'test "$(shasum -a 256 < "$PALLADION_GATE_BLOBS/data.bin" '
                                                      f'| cut -c1-64)" = {blob[7:]}'))
    tmp = tmp_path / REMOTE_STORE / "tmp"
    tmp.mkdir(parents=True)
    part = tmp / f"gate-{blob[7:]}.part"
    part.write_bytes(data[:(1 << 20) + 5])
    r, nodes, rd = run(repo, tmp_path, "reads")
    log = (rd / "r/reads/log.txt").read_text()
    assert nodes["r"]["status"] == "pass", r.stdout + log
    assert f"resuming after {(1 << 20) + 5}" in log and not part.exists()

    there = store_path(tmp_path / REMOTE_STORE, blob)  # a corrupt copy in the remote store
    there.chmod(0o644)
    there.write_bytes(bytes(len(data)))
    r, nodes, rd = run(repo, tmp_path, "reads")
    log = (rd / "r/reads/log.txt").read_text()
    assert nodes["r"]["status"] == "pass" and "does not hash to its id there" in log
    assert there.read_bytes() == data

    there.unlink()  # a partial whose prefix is wrong: discarded at the end, sent again whole
    part.write_bytes(bytes(1 << 20))
    r, nodes, rd = run(repo, tmp_path, "reads")
    log = (rd / "r/reads/log.txt").read_text()
    assert nodes["r"]["status"] == "pass", log
    assert "do not hash to the blob's id" in log and there.read_bytes() == data


def test_this_machine_checks_its_own_store(repo, tmp_path):
    blob = add_blob(repo, tmp_path, b"hello-blob")
    write(repo, "ci/jobs.d/t.toml", job(["a"]))
    r, nodes, _ = run(repo, tmp_path, "reads")
    assert nodes["a"]["status"] == "pass", r.stdout
    here = store_path(tmp_path / "local-store", blob)
    here.chmod(0o644)
    here.write_bytes(b"jello-blob")
    r, nodes, _ = run(repo, tmp_path, "reads")
    assert nodes["a"]["status"] == "fail" and "data.bin" in nodes["a"]["reason"]
    assert "does not hash to its id" in nodes["a"]["reason"]


def test_never_on_the_hosted_runner(repo, tmp_path):
    add_blob(repo, tmp_path, b"hello-blob")
    write(repo, "ci/hosts.toml", HOSTS + '[host.hosted]\nci_advisory = "ubuntu-22.04"\nci_runs = { all = ["reads"] }\n')
    write(repo, "ci/jobs.d/t.toml", job(["a", "hosted"]))
    r = gate(repo, tmp_path, "list")
    assert r.returncode != 0 and "never runs on the hosted runner" in r.stderr
    write(repo, "ci/hosts.toml", HOSTS)
    write(repo, "ci/jobs.d/t.toml", job(["a"]))
    r, nodes, _ = run(repo, tmp_path, "reads", GITHUB_ACTIONS="true")
    assert nodes["a"]["status"] == "fail" and "never runs on the hosted runner" in nodes["a"]["reason"]


def test_the_same_command_outside_the_gate(repo, tmp_path):
    add_blob(repo, tmp_path, b"hello-blob")
    cmd = 'test "$(cat "$PALLADION_GATE_BLOBS/data.bin")" = hello-blob && echo ran'
    r = gate(repo, tmp_path, "blobs", "run", "ci/blobs/t.json", cmd)
    assert r.returncode == 0 and "ran" in r.stdout, r.stderr
    (tmp_path / "local-store").rename(tmp_path / "elsewhere")
    r = gate(repo, tmp_path, "blobs", "run", "ci/blobs/t.json", cmd)
    assert r.returncode == 1 and "data.bin" in r.stderr and "missing" in r.stderr and "ran" not in r.stdout


def test_receive_takes_turns_and_keeps_progress(repo, tmp_path):
    """The remote half directly: a stale offset is refused either way, a complete
    partial left read-only is promoted, and lock files survive the stale-part sweep."""
    data = os.urandom(1 << 16)
    blob = "sha256:" + hashlib.sha256(data).hexdigest()
    env = env_for(tmp_path)

    def receive(offset, payload):
        return subprocess.run([str(repo / "tools/gate"), "blobs", "receive", blob, str(len(data)), str(offset)],
                              cwd=repo, input=payload, capture_output=True, env=env)

    part = tmp_path / "local-store/tmp" / f"gate-{blob[7:]}.part"
    part.parent.mkdir(parents=True)
    part.write_bytes(data[:100])
    assert receive(50, data[50:]).returncode == 75 and part.stat().st_size == 100  # behind: progress kept
    assert receive(200, data[200:]).returncode == 75 and part.stat().st_size == 100  # ahead
    part.write_bytes(data)
    part.chmod(0o444)
    r = receive(len(data), b"")
    assert r.returncode == 0, r.stdout + r.stderr
    assert store_path(tmp_path / "local-store", blob).read_bytes() == data
    lock = part.with_suffix(".lock")
    assert lock.exists()
    old = 0
    os.utime(lock, (old, old))
    r = gate(repo, tmp_path, "blobs", "status", f"{blob}:{len(data)}")
    assert r.returncode == 0 and lock.exists()


def test_add_refuses_a_bad_name_without_touching_the_manifest(repo, tmp_path):
    add_blob(repo, tmp_path, b"hello-blob")
    before = (repo / "ci/blobs/t.json").read_text()
    f = tmp_path / "x"
    f.write_bytes(b"x")
    r = gate(repo, tmp_path, "blobs", "add", "ci/blobs/t.json", "a/b", str(f))
    assert r.returncode == 1 and (repo / "ci/blobs/t.json").read_text() == before


def test_a_manifest_linked_from_outside_is_refused(repo, tmp_path):
    (tmp_path / "outside.json").write_text('{"format": "palladion.gate-blobs/1", "blobs": []}')
    (repo / "ci/blobs").mkdir(parents=True)
    (repo / "ci/blobs/t.json").symlink_to(tmp_path / "outside.json")
    write(repo, "ci/jobs.d/t.toml", job(["a"]))
    r = gate(repo, tmp_path, "list")
    assert r.returncode != 0 and "outside the repository" in r.stderr


B = "sha256:" + "0" * 64


@pytest.mark.parametrize("manifest, message", [
    ({"format": "other", "blobs": []}, "expected"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "a/b", "blob": B, "size": 1}]}, "one path segment"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "..", "blob": B, "size": 1}]}, "one path segment"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "x", "blob": B, "size": 1},
                                                    {"name": "x", "blob": B, "size": 1}]}, "appears twice"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "x", "blob": "sha256:AB", "size": 1}]}, "64 lowercase"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "x", "blob": B, "size": True}]}, "byte count"),
    ({"format": "palladion.gate-blobs/1", "blobs": [{"name": "x", "blob": B}]}, "{name, blob, size}"),
])
def test_manifest_mistakes_are_named(repo, tmp_path, manifest, message):
    write(repo, "ci/blobs/t.json", json.dumps(manifest))
    write(repo, "ci/jobs.d/t.toml", job(["a"]))
    r = gate(repo, tmp_path, "list")
    assert r.returncode != 0 and message in r.stderr, r.stderr


def test_the_manifest_path_stays_in_the_repository(repo, tmp_path):
    write(repo, "ci/jobs.d/t.toml", job(["a"]).replace("ci/blobs/t.json", "../t.json"))
    r = gate(repo, tmp_path, "list")
    assert r.returncode != 0 and "repository-relative" in r.stderr
