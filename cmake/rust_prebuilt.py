#!/usr/bin/env python3
"""A Rust crate's outputs, kept per machine by the content that made them (cmake/Palladion.cmake,
pld_rust_staticlib).

  rust_prebuilt.py build --crate-dir D --target-dir T --profile P [--tests] -- <cargo build ...>
  rust_prebuilt.py test  --crate-dir D --target-dir T -- <cargo test ...>

`build` computes the key of what the build would make: the bytes of every file under the crate
directory (so a dirty tree keys itself), the toolchain (`rustc -vV`, `cargo -V`, which carry the
host triple), the profile and the cargo command, and the environment a build reads (KEY_ENV,
CARGO_ENCODED_RUSTFLAGS carrying the build epoch).

- A hit (the store holds an entry for the key) runs no Cargo: the entry's static library, binaries
  and, with --tests, test executables are hard-linked (or copied) to where an in-tree build puts
  them, so the build links them and jobs find them as before.
- A miss builds in-tree, in the build directory's own target directory, exactly as without the
  store, then copies the outputs into a new entry for the key unless one exists by then.

An entry is never rewritten: it is assembled under a temporary name, made read-only and renamed
into place whole; a fill that loses the race to another, or is killed, leaves no entry. A hit
that cannot place an entry's files builds in-tree instead. Eviction renames an entry away before
deleting it.

`test` runs the crate's tests: on a hit, the entry's test executables, from the crate directory
with the variables `cargo test` sets; otherwise `cargo test` as given.

The store is $PALLADION_RUST_STORE (default ~/.local/share/palladion-rust-store), bounded by
$PALLADION_RUST_STORE_GB (default STORE_GB): past that, the entries least recently used, and
not used in the last hour, go. It is off in CI (`CI` set: every runner starts empty) and with
PALLADION_NO_RUST_STORE.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
import secrets
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path

FORMAT = 1  # raise when what an entry holds or what keys it changes
STORE_GB = 5  # about ten entries: one is 461 MB on Linux, release with tests (2026-12-09)
SKIP_DIRS = {"target", "__pycache__", ".pytest_cache"}  # never inputs to the build
# What a build script or the compiler reads from the environment besides the command line.
KEY_ENV = ("CARGO_ENCODED_RUSTFLAGS", "RUSTFLAGS", "RUSTDOCFLAGS", "CARGO_BUILD_TARGET", "CARGO_PROFILE_RELEASE_LTO",
           "CC", "CXX", "AR", "CFLAGS", "CXXFLAGS", "LDFLAGS", "MACOSX_DEPLOYMENT_TARGET", "SDKROOT", "TARGET_CC",
           "TARGET_CFLAGS", "PKG_CONFIG_PATH")
STATE = ".pld-prebuilt.json"  # in the target directory: what the last build there did
TESTS_DIR = "pld-prebuilt-tests"  # in the target directory: a hit's test executables
RECENT_S = 3600  # an entry used this recently is never evicted


def say(msg: str) -> None:
    print(f"rust-prebuilt: {msg}", file=sys.stderr, flush=True)


def store_dir() -> Path | None:
    if os.environ.get("CI") or os.environ.get("PALLADION_NO_RUST_STORE"):
        return None
    return Path(os.environ.get("PALLADION_RUST_STORE") or Path.home() / ".local/share/palladion-rust-store")


def crate_files(crate: Path):
    for root, dirs, files in os.walk(crate):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
        for f in sorted(files):
            yield Path(root) / f


def key_of(crate: Path, profile: str, cargo: list[str], tests: bool) -> str:
    h = hashlib.sha256()

    def add(label: str, data: bytes) -> None:
        h.update(f"{label}\0{len(data)}\0".encode())
        h.update(data)

    add("format", str(FORMAT).encode())
    for p in crate_files(crate):
        rel = p.relative_to(crate).as_posix()
        if p.is_symlink():
            add("link " + rel, os.readlink(p).encode())
        else:
            add(("exec " if os.access(p, os.X_OK) else "file ") + rel, p.read_bytes())
    for tool in (["rustc", "-vV"], ["cargo", "-V"]):  # in the crate directory: its toolchain file applies
        add(" ".join(tool), subprocess.run(tool, cwd=crate, capture_output=True, check=True).stdout)
    add("profile", profile.encode())
    add("tests", b"1" if tests else b"0")
    add("cargo", "\0".join(key_args(cargo)).encode())
    for v in KEY_ENV:
        add("env " + v, os.environ.get(v, "\0unset").encode())
    return h.hexdigest()[:32]


def key_args(cargo: list[str]) -> list[str]:
    """The cargo command as it bears on the outputs: not the program's path, not the manifest's
    (each checkout has its own)."""
    out, skip = [], False
    for x in cargo[1:]:
        if skip:
            skip = False
        elif x == "--manifest-path":
            skip = True
        elif not x.startswith("--manifest-path="):
            out.append(x)
    return out


def cargo_json(cmd: list[str], crate: Path, env: dict) -> list[dict]:
    """Run a cargo command with machine-readable output; diagnostics still reach the console."""
    r = subprocess.run([*cmd, "--message-format=json-render-diagnostics"], cwd=crate, env=env,
                       stdout=subprocess.PIPE, text=True)
    if r.returncode:
        raise SystemExit(r.returncode)
    return [json.loads(ln) for ln in r.stdout.splitlines() if ln.startswith("{")]


def ours(msg: dict, manifest: Path) -> bool:
    return msg.get("reason") == "compiler-artifact" and Path(msg.get("manifest_path", "")).resolve() == manifest


def built_outputs(msgs: list[dict], manifest: Path) -> list[Path]:
    """The static libraries and binaries the crate itself produced (where the build directory keeps them)."""
    out = []
    for m in msgs:
        if ours(m, manifest) and not m["profile"].get("test"):
            out += [Path(f) for f in m.get("filenames", []) if f.endswith(".a")]
            if m.get("executable"):
                out.append(Path(m["executable"]))
    return sorted(set(out))


def test_executables(msgs: list[dict], manifest: Path) -> list[Path]:
    return sorted({Path(m["executable"]) for m in msgs if ours(m, manifest) and m["profile"].get("test")
                   and m.get("executable")})


def place(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.name}.{secrets.token_hex(4)}")
    try:
        os.link(src, tmp)
    except OSError:  # another filesystem
        shutil.copy2(src, tmp)
    os.replace(tmp, dst)


def read_state(target: Path) -> dict:
    try:
        return json.loads((target / STATE).read_text())
    except (OSError, ValueError):
        return {}


def write_state(target: Path, state: dict) -> None:
    tmp = target / (STATE + ".tmp")
    tmp.write_text(json.dumps(state, indent=1) + "\n")
    os.replace(tmp, target / STATE)


def unplace(target: Path, state: dict) -> None:
    """Take a hit's files out of the target directory before Cargo writes there."""
    if state.get("mode") != "hit":
        return
    for rel in state.get("placed", []):
        with contextlib.suppress(FileNotFoundError):
            (target / rel).unlink()


def hit(store: Path, key: str, target: Path, tests: bool, build: dict) -> bool:
    entry = store / key
    try:
        manifest = json.loads((entry / "entry.json").read_text())
    except (OSError, ValueError):
        return False
    placed = []
    try:
        for rel in manifest["outputs"]:
            place(entry / "out" / Path(rel).name, target / rel)
            placed.append(rel)
        test_rels = []
        if tests:
            shutil.rmtree(target / TESTS_DIR, ignore_errors=True)
            for name in manifest["tests"]:
                rel = f"{TESTS_DIR}/{name}"
                place(entry / "tests" / name, target / rel)
                placed.append(rel)
                test_rels.append(rel)
    except OSError as e:  # evicted meanwhile: build in-tree instead
        say(f"entry {key[:12]} could not be used ({e.strerror}); building")
        unplace(target, {"mode": "hit", "placed": placed})
        return False
    with contextlib.suppress(OSError):
        (store / ".used").mkdir(exist_ok=True)
        (store / ".used" / key).touch()
    write_state(target, {"mode": "hit", "key": key, "placed": placed, "tests": test_rels, "build": build})
    say(f"{manifest['crate']} from the store (key {key[:12]}): no Cargo run")
    return True


def fill(store: Path, key: str, crate_name: str, target: Path, outputs: list[Path], tests: list[Path]) -> None:
    entry = store / key
    if entry.exists():
        return
    store.mkdir(parents=True, exist_ok=True)
    tmp = store / f".tmp-{key}-{os.getpid()}-{secrets.token_hex(3)}"
    try:
        (tmp / "out").mkdir(parents=True)
        (tmp / "tests").mkdir()
        for p in outputs:
            shutil.copy2(p, tmp / "out" / p.name)
        names = []
        for p in tests:
            shutil.copy2(p, tmp / "tests" / p.name)
            names.append(p.name)
        (tmp / "entry.json").write_text(json.dumps({
            "crate": crate_name, "outputs": [p.relative_to(target).as_posix() for p in outputs], "tests": names,
            "created": time.time()}, indent=1) + "\n")
        for p in tmp.rglob("*"):
            if p.is_file():
                p.chmod(p.stat().st_mode & ~(stat.S_IWUSR | stat.S_IWGRP | stat.S_IWOTH))
        try:
            os.rename(tmp, entry)  # complete when it appears, whole
        except OSError:  # another build filled it first
            return
        size = sum(p.stat().st_size for p in entry.rglob("*") if p.is_file())
        say(f"{crate_name}: stored as {key[:12]} ({size / 1e6:.0f} MB)")
    finally:
        if tmp.exists():
            remove_tree(tmp)
    evict(store)


def remove_tree(p: Path) -> None:
    def writable(func, path, _exc):
        os.chmod(os.path.dirname(path), 0o755)
        with contextlib.suppress(OSError):
            os.chmod(path, 0o755)
        func(path)
    shutil.rmtree(p, onerror=writable)


def evict(store: Path, now: float | None = None) -> None:
    now = time.time() if now is None else now
    cap = float(os.environ.get("PALLADION_RUST_STORE_GB", STORE_GB)) * 1e9
    entries = []
    for e in store.iterdir():
        try:  # other builds fill and evict beside this one
            if e.name.startswith(".tmp-") and now - e.stat().st_mtime > 86400:  # a fill killed long ago
                remove_tree(e)
            if e.name.startswith(".") or not e.is_dir():
                continue
            used = store / ".used" / e.name
            last = used.stat().st_mtime if used.exists() else e.stat().st_mtime
            entries.append((last, e, sum(p.stat().st_size for p in e.rglob("*") if p.is_file())))
        except FileNotFoundError:
            continue
    total = sum(s for _, _, s in entries)
    for last, e, size in sorted(entries, key=lambda x: x[0]):
        if total <= cap or now - last < RECENT_S:
            break
        trash = store / f".tmp-evicted-{e.name}-{secrets.token_hex(3)}"
        try:
            os.rename(e, trash)  # gone whole before it is deleted
        except OSError:
            continue
        remove_tree(trash)
        with contextlib.suppress(OSError):
            (store / ".used" / e.name).unlink()
        total -= size
        say(f"evicted {e.name[:12]} ({size / 1e6:.0f} MB): the store is capped at {cap / 1e9:g} GB")


def cmd_build(a, cargo: list[str]) -> int:
    crate, target = Path(a.crate_dir).resolve(), Path(a.target_dir).resolve()
    manifest = (crate / "Cargo.toml").resolve()
    crate_name = a.crate_name
    store = store_dir()
    target.mkdir(parents=True, exist_ok=True)
    key = key_of(crate, a.profile, cargo, a.tests) if store else ""
    build = {"profile": a.profile, "cargo": cargo, "tests": a.tests}
    if store and hit(store, key, target, a.tests, build):
        return 0
    unplace(target, read_state(target))
    env = {**os.environ, "CARGO_TARGET_DIR": str(target)}
    msgs = cargo_json(cargo, crate, env)
    outputs = built_outputs(msgs, manifest)
    tests: list[Path] = []
    if a.tests:
        test_cmd = [cargo[0], "test", "--no-run", *(x for x in cargo[2:])]
        tests = test_executables(cargo_json(test_cmd, crate, env), manifest)
    missing = [p for p in outputs + tests if not p.is_file()]
    if missing:
        say("cargo did not leave " + ", ".join(map(str, missing)))
        return 1
    write_state(target, {"mode": "built", "key": key})
    # Stored only if the crate did not change while it built: the entry is that content's.
    if store and key_of(crate, a.profile, cargo, a.tests) == key:
        fill(store, key, crate_name, target, outputs, tests)
    return 0


def cmd_test(a, cargo_test: list[str]) -> int:
    crate, target = Path(a.crate_dir).resolve(), Path(a.target_dir).resolve()
    state = read_state(target)
    b = state.get("build") or {}
    if state.get("mode") == "hit" and key_of(crate, b["profile"], b["cargo"], b["tests"]) != state["key"]:
        say("the crate changed since its build took it from the store: running cargo test")
        state = {}
    if state.get("mode") != "hit":
        return subprocess.run(cargo_test, cwd=crate, env={**os.environ, "CARGO_TARGET_DIR": str(target)}).returncode
    env = {**os.environ, "CARGO_MANIFEST_DIR": str(crate)}
    for rel in state.get("placed", []):  # the crate's own binaries, as the tests reach them
        p = target / rel
        if not rel.startswith(TESTS_DIR) and os.access(p, os.X_OK) and not rel.endswith(".a"):
            env["PLD_BIN_EXE_" + p.name.replace("-", "_").upper()] = str(p)
    failed = []
    for rel in state.get("tests", []):
        say(f"running {rel}")
        if subprocess.run([str(target / rel)], cwd=crate, env=env).returncode:
            failed.append(rel)
    if failed:
        say("failed: " + ", ".join(failed))
        return 1
    return 0


def main(argv: list[str]) -> int:
    if "--" not in argv:
        raise SystemExit(__doc__)
    i = argv.index("--")
    ap = argparse.ArgumentParser(prog="rust_prebuilt.py")
    ap.add_argument("cmd", choices=["build", "test"])
    ap.add_argument("--crate-dir", required=True)
    ap.add_argument("--crate-name", default="")
    ap.add_argument("--target-dir", required=True)
    ap.add_argument("--profile", default="release")
    ap.add_argument("--tests", action="store_true")
    a = ap.parse_args(argv[:i])
    rest = argv[i + 1:]
    return cmd_build(a, rest) if a.cmd == "build" else cmd_test(a, rest)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
