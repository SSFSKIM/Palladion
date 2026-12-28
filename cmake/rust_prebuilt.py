#!/usr/bin/env python3
"""A Rust crate's outputs, kept per machine by the content that made them (cmake/Palladion.cmake,
pld_rust_staticlib).

  rust_prebuilt.py build       --crate-dir D --target-dir T --profile P [--tests] -- <cargo build ...>
  rust_prebuilt.py build-tests --crate-dir D --target-dir T --profile P --tests -- <cargo build ...>
  rust_prebuilt.py test        --crate-dir D --target-dir T -- <cargo test ...>

The key of what a build would make: the bytes of every file under the crate directory (so a dirty
tree keys itself; symlinks followed), the toolchain the build's Cargo runs (`cargo -V`, and
`rustc -vV` of the compiler it selects, which carries the host triple), every Cargo configuration
file Cargo reads for the crate, the profile and the cargo command, and the environment a build
reads (key_env: Cargo's own settings, the compiler flags carrying the build epoch, and what the
`cc` crate reads for native code).

- `build`: a hit (the store holds an entry for the key) runs no Cargo: the entry's static library,
  binaries and, with --tests, test executables are hard-linked (or copied) to where an in-tree
  build puts them, so the build links them and jobs find them as before. A miss builds in-tree,
  in the build directory's own target directory, exactly as without the store; without --tests
  it then stores the outputs.
- `build-tests` (with --tests; a target of its own, so that nothing linking the library waits
  for the tests to compile): after a hit, nothing; after a miss, `cargo test --no-run` in-tree,
  then the outputs and test executables are stored.
- `test`: on a hit whose content is still the crate's, the stored test executables, run from the
  crate directory with the variables `cargo test` sets; otherwise `cargo test` as given.

An entry is stored only when no input file changed while it built (sizes and modification times
before and after, so an edit reverted meanwhile counts), and never rewritten: it is assembled
under a temporary name, made read-only and renamed into place whole; a fill that loses the race to
another, or is killed, leaves no entry. A hit that cannot place an entry's files builds in-tree
instead. The target directory's record says a hit only once all of the hit's files are in place,
and stops saying it before anything there changes. Eviction renames an entry away before deleting
it, after checking it is the entry it measured and still unused.

The store is $PALLADION_RUST_STORE (default ~/.local/share/palladion-rust-store), bounded by
$PALLADION_RUST_STORE_GB (default STORE_GB): past that, the entries least recently used, and not
used in the last hour, go. It is off in CI (`CI` set: every runner starts empty) and with
PALLADION_NO_RUST_STORE.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
import re
import secrets
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path

FORMAT = 3  # raise when what an entry holds or what keys it changes
# On Linux an entry of palladion_typeset is 1.5 GB, release with tests, one of palladion_vector 0.2 GB (2026-12-25);
# a Mac's disk is the smaller one.
STORE_GB = 5 if sys.platform == "darwin" else 12
# Never inputs to the build: Cargo's own output at the crate's root, and Python's caches, which
# the crate's layout scripts leave beside themselves when their tests run. A `target` anywhere
# else (a vendored crate's source directory, say) is an input like any other.
CACHE_DIRS = {"__pycache__", ".pytest_cache"}
# The environment a build reads besides the command line: Cargo's settings (not where it puts
# things or how many jobs it runs), the compilers' flags, the `cc` crate's native-code inputs and
# the C compilers' own, and what the dependencies' build scripts and sources declare they read
# (the build's `rerun-if-env-changed` and `env-dep` lines on macOS and Linux, 2026-12-09). A
# build that declares a name this misses is not stored (unkeyed_env).
KEY_ENV_RE = re.compile(r"(CARGO_(?!TARGET_DIR$|HOME$|BUILD_JOBS$|TERM_|MAKEFLAGS$|LOG$).*"
                        r"|RUSTC.*|RUSTFLAGS|RUSTDOCFLAGS|(HOST_|TARGET_)?(CC|CXX|AR|CFLAGS|CXXFLAGS|CPPFLAGS|ARFLAGS|LDFLAGS)(_.*)?"
                        r"|CRATE_CC_NO_DEFAULTS|MACOSX_DEPLOYMENT_TARGET|SDKROOT|DEVELOPER_DIR|TOOLCHAINS|PKG_CONFIG.*"
                        r"|C_INCLUDE_PATH|CPLUS_INCLUDE_PATH|OBJC_INCLUDE_PATH|OBJCPLUS_INCLUDE_PATH|CPATH|COMPILER_PATH"
                        r"|GCC_EXEC_PREFIX|CCC_OVERRIDE_OPTIONS|CLANG_NO_DEFAULT_CONFIG|RC_DEBUG_.*|SOURCE_DATE_EPOCH"
                        r"|ICU4X_DATA_DIR|LIBC_BUILD_VERBOSE|RUST_LIBC_.*|TYPST_.*)")
KEY_ENV_IGNORED = {"RUSTC_WRAPPER"}  # sccache: the same compiler's output
CARGO_SET_ENV = {"OUT_DIR"}  # set by Cargo for the compile, never read from the caller
ENV_DECL_RE = re.compile(r"^cargo::?rerun-if-env-changed=(\S+)|^# env-dep:([^=\s]+)", re.M)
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
    for root, dirs, files in os.walk(crate, followlinks=True):
        here = Path(root)
        above = [here.parent, *here.parent.parents][:len(here.relative_to(crate).parts)]
        if os.path.realpath(here) in {os.path.realpath(x) for x in above}:  # a link back up its own path
            dirs[:] = []
            continue
        dirs[:] = sorted(d for d in dirs if d not in CACHE_DIRS and not (here == crate and d == "target"))
        for f in sorted(files):
            yield Path(root) / f


def snapshot(crate: Path) -> dict[str, tuple]:
    """Each input file's (the crate's files and the Cargo configs read) size, modification time,
    inode and change time, as read through links. The change time moves on any write or rename,
    so a file swapped away and restored with its old modification time still shows."""
    out = {}
    for p in [*crate_files(crate), *cargo_configs(crate)]:
        with contextlib.suppress(OSError):
            st = p.stat()
            name = p.relative_to(crate).as_posix() if p.is_relative_to(crate) else str(p)
            out[name] = (st.st_size, st.st_mtime_ns, st.st_ino, st.st_ctime_ns)
    return out


def cargo_configs(crate: Path) -> list[Path]:
    """The configuration files Cargo reads for a build run in the crate directory."""
    dirs = [crate, *crate.parents]
    home = Path(os.environ.get("CARGO_HOME") or Path.home() / ".cargo")
    out = []
    for d in [*(x / ".cargo" for x in dirs), home]:
        out += [d / n for n in ("config", "config.toml") if (d / n).is_file()]
    return out


def toolchain(crate: Path, cargo: str) -> bytes:
    """The build's Cargo, and the compiler it selects (RUSTC, else the one beside a rustup
    proxy or on PATH), each asked in the crate directory so its toolchain file applies."""
    beside = Path(cargo).with_name("rustc")
    rustc = os.environ.get("RUSTC") or os.environ.get("CARGO_BUILD_RUSTC") or (str(beside) if beside.is_absolute() and beside.exists() else "rustc")
    out = b""
    for tool in ([cargo, "-V"], [rustc, "-vV"]):
        out += subprocess.run(tool, cwd=crate, capture_output=True, check=True).stdout
    if sys.platform == "darwin":  # the SDK a link records: it follows xcode-select and Xcode updates
        for q in ("--show-sdk-path", "--show-sdk-version"):
            r = subprocess.run(["xcrun", q], cwd=crate, capture_output=True)
            out += r.stdout + f"{r.returncode}\n".encode()
    return out


def key_env() -> str:
    """A digest of the environment the build reads (KEY_ENV_RE): recorded as a digest, never as
    values, which may include a registry token."""
    h = hashlib.sha256()
    for v in sorted(os.environ):
        if KEY_ENV_RE.fullmatch(v) and v not in KEY_ENV_IGNORED:
            h.update(f"{v}\0{os.environ[v]}\0".encode())
    return h.hexdigest()


def key_of(crate: Path, profile: str, cargo: list[str], tests: bool, env: str | None = None) -> str:
    """`env`: the build's key environment (key_env), when the key is recomputed elsewhere (ctest)."""
    env = key_env() if env is None else env
    h = hashlib.sha256()

    def add(label: str, data: bytes) -> None:
        h.update(f"{label}\0{len(data)}\0".encode())
        h.update(data)

    add("format", str(FORMAT).encode())
    for p in crate_files(crate):
        rel = p.relative_to(crate).as_posix()
        add(("exec " if os.access(p, os.X_OK) else "file ") + rel, p.read_bytes())
    for c in cargo_configs(crate):
        add("config", c.read_bytes())
    add("toolchain", toolchain(crate, cargo[0]))
    add("profile", profile.encode())
    add("tests", b"1" if tests else b"0")
    add("cargo", "\0".join(key_args(cargo)).encode())
    add("env", env.encode())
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
    with contextlib.suppress(OSError):
        if os.path.samefile(src, dst):  # placed by an earlier hit
            return
    tmp = dst.with_name(f".{dst.name}.{secrets.token_hex(4)}")
    try:
        try:
            os.link(src, tmp)
        except OSError:  # another filesystem
            shutil.copy2(src, tmp)
        os.replace(tmp, dst)
    finally:
        with contextlib.suppress(FileNotFoundError):
            tmp.unlink()


def read_state(target: Path) -> dict:
    try:
        return json.loads((target / STATE).read_text())
    except (OSError, ValueError):
        return {}


def write_state(target: Path, state: dict) -> None:
    tmp = target / (STATE + ".tmp")
    tmp.write_text(json.dumps(state, indent=1) + "\n")
    os.replace(tmp, target / STATE)


def retire(target: Path) -> None:
    """Before anything in the target directory changes: it no longer holds a hit, and a hit's
    files leave it, so Cargo writes its own and never through a link into the store."""
    state = read_state(target)
    write_state(target, {"mode": "changing"})
    if state.get("mode") == "hit":
        for rel in state.get("placed", []):
            with contextlib.suppress(FileNotFoundError):
                (target / rel).unlink()


def hit(store: Path, key: str, target: Path, tests: bool, build: dict) -> bool:
    entry = store / key
    try:
        manifest = json.loads((entry / "entry.json").read_text())
    except (OSError, ValueError):
        return False
    if read_state(target).get("mode") == "hit" and read_state(target).get("key") == key:
        placed = read_state(target)["placed"]
        if all(same(entry, rel, target) for rel in placed):  # still this entry's very files
            touch_used(store, key)
            say(f"{manifest['crate']} from the store (key {key[:12]}): no Cargo run")
            return True
    retire(target)
    placed, test_rels = [], []
    try:
        for rel in manifest["outputs"]:
            place(entry / "out" / Path(rel).name, target / rel)
            placed.append(rel)
        if tests:
            shutil.rmtree(target / TESTS_DIR, ignore_errors=True)
            for name in manifest["tests"]:
                rel = f"{TESTS_DIR}/{name}"
                place(entry / "tests" / name, target / rel)
                placed.append(rel)
                test_rels.append(rel)
    except OSError as e:  # evicted meanwhile: build in-tree instead
        say(f"entry {key[:12]} could not be used ({e.strerror}); building")
        for rel in placed:
            with contextlib.suppress(FileNotFoundError):
                (target / rel).unlink()
        return False
    touch_used(store, key)
    write_state(target, {"mode": "hit", "key": key, "placed": placed, "tests": test_rels, "build": build})
    say(f"{manifest['crate']} from the store (key {key[:12]}): no Cargo run")
    return True


def same(entry: Path, rel: str, target: Path) -> bool:
    src = entry / (f"tests/{Path(rel).name}" if rel.startswith(TESTS_DIR) else f"out/{Path(rel).name}")
    try:
        return os.path.samefile(src, target / rel)
    except OSError:
        return False


def mark_placed(outputs: list[Path]) -> None:
    """Beside each static library, `<library>.placed`: rewritten when another library stands there than before, so that
    what links it is linked again. The library's own time doesn't show that: one from the store keeps the time it was
    built, which can be earlier than what the build directory linked from the library before it. Size and time name a
    library: a copy keeps both, so a build's own library coming back from the store links nothing again."""
    for p in outputs:
        if p.suffix == ".a":
            st, mark = p.stat(), p.with_name(p.name + ".placed")
            now = f"{st.st_size} {st.st_mtime_ns}\n"
            with contextlib.suppress(OSError):
                if mark.read_text() == now:
                    continue
            mark.write_text(now)


def touch_used(store: Path, key: str) -> None:
    with contextlib.suppress(OSError):
        (store / ".used").mkdir(exist_ok=True)
        (store / ".used" / key).touch()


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


def last_use(store: Path, e: Path) -> float:
    used = store / ".used" / e.name
    try:
        return used.stat().st_mtime
    except FileNotFoundError:
        return e.stat().st_mtime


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
            st = e.stat()
            entries.append((last_use(store, e), e, (st.st_dev, st.st_ino),
                            sum(p.stat().st_size for p in e.rglob("*") if p.is_file())))
        except FileNotFoundError:
            continue
    total = sum(s for *_, s in entries)
    for last, e, ident, size in sorted(entries, key=lambda x: x[0]):
        if total <= cap or now - last < RECENT_S:
            break
        try:  # still the entry measured, and unused since
            st = e.stat()
            if (st.st_dev, st.st_ino) != ident or last_use(store, e) != last:
                continue
        except FileNotFoundError:
            continue
        trash = store / f".tmp-evicted-{e.name}-{secrets.token_hex(3)}"
        try:
            os.rename(e, trash)  # gone whole before it is deleted
        except OSError:
            continue
        remove_tree(trash)
        total -= size
        say(f"evicted {e.name[:12]} ({size / 1e6:.0f} MB): the store is capped at {cap / 1e9:g} GB")


def unkeyed_env(target: Path) -> list[str]:
    """The environment variables the build declared it read (build scripts' rerun-if-env-changed,
    rustc's env-dep for env!/option_env!) that the key does not hold."""
    names = set()
    for f in [*target.glob("*/build/*/output"), *target.glob("*/deps/*.d")]:
        with contextlib.suppress(OSError):
            names |= {m[0] or m[1] for m in ENV_DECL_RE.findall(f.read_text(errors="replace"))}
    return sorted(n for n in names if n not in CARGO_SET_ENV and n not in KEY_ENV_IGNORED and not KEY_ENV_RE.fullmatch(n))


def stored_if_unchanged(a, store, key, before, crate, cargo, target, outputs, tests) -> None:
    """Store only what this build made from content that held still while it built, and from an
    environment the key holds."""
    if not store or snapshot(crate) != before or key_of(crate, a.profile, cargo, a.tests) != key:
        return
    if missed := unkeyed_env(target):
        say(f"not stored: the build read {', '.join(missed)}, which the store's key does not hold "
            "(add it to KEY_ENV_RE in cmake/rust_prebuilt.py)")
        return
    fill(store, key, a.crate_name, target, outputs, tests)


def paths(a) -> tuple[Path, Path, Path]:
    crate, target = Path(a.crate_dir).resolve(), Path(a.target_dir).resolve()
    return crate, target, (crate / "Cargo.toml").resolve()


def cmd_build(a, cargo: list[str]) -> int:
    crate, target, manifest = paths(a)
    store = store_dir()
    target.mkdir(parents=True, exist_ok=True)
    before = snapshot(crate) if store else {}
    key = key_of(crate, a.profile, cargo, a.tests) if store else ""
    build = {"profile": a.profile, "cargo": cargo, "tests": a.tests, "env": key_env()}
    if store and hit(store, key, target, a.tests, build):
        mark_placed([target / rel for rel in read_state(target)["placed"]])
        return 0
    retire(target)
    env = {**os.environ, "CARGO_TARGET_DIR": str(target)}
    outputs = built_outputs(cargo_json(cargo, crate, env), manifest)
    if missing := [p for p in outputs if not p.is_file()]:
        say("cargo did not leave " + ", ".join(map(str, missing)))
        return 1
    mark_placed(outputs)
    write_state(target, {"mode": "built", "key": key, "before": before,
                         "outputs": [str(p) for p in outputs]})
    if not a.tests:  # else the tests' target stores the entry, tests included
        stored_if_unchanged(a, store, key, before, crate, cargo, target, outputs, [])
    return 0


def cmd_build_tests(a, cargo: list[str]) -> int:
    crate, target, manifest = paths(a)
    state = read_state(target)
    if state.get("mode") == "hit":
        return 0
    env = {**os.environ, "CARGO_TARGET_DIR": str(target)}
    tests = test_executables(cargo_json([cargo[0], "test", "--no-run", *cargo[2:]], crate, env), manifest)
    store = store_dir()
    if state.get("mode") == "built" and state.get("key") and store:
        before = {k: tuple(v) for k, v in state["before"].items()}
        stored_if_unchanged(a, store, state["key"], before, crate, cargo, target,
                            [Path(p) for p in state["outputs"]], tests)
    return 0


def cmd_test(a, cargo_test: list[str]) -> int:
    crate, target, _ = paths(a)
    state = read_state(target)
    b = state.get("build") or {}
    if state.get("mode") == "hit" and key_of(crate, b["profile"], b["cargo"], b["tests"], b["env"]) != state["key"]:
        say("the crate changed since its build took it from the store: running cargo test")
        retire(target)  # cargo test rebuilds in-tree: the hit's files go first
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
    ap.add_argument("cmd", choices=["build", "build-tests", "test"])
    ap.add_argument("--crate-dir", required=True)
    ap.add_argument("--crate-name", default="")
    ap.add_argument("--target-dir", required=True)
    ap.add_argument("--profile", default="release")
    ap.add_argument("--tests", action="store_true")
    a = ap.parse_args(argv[:i])
    rest = argv[i + 1:]
    return {"build": cmd_build, "build-tests": cmd_build_tests, "test": cmd_test}[a.cmd](a, rest)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
