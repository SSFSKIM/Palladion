"""cmake/rust_prebuilt.py: a crate's outputs kept per machine by content, with a stand-in cargo."""

import importlib.util
import json
import os
import shutil
import threading
import time
from pathlib import Path

import pytest
from conftest import REPO

spec = importlib.util.spec_from_file_location("rust_prebuilt", REPO / "cmake/rust_prebuilt.py")
rp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rp)
FAKES = Path(__file__).resolve().parent / "fake_cargo"
CARGO = ["cargo", "build", "--quiet", "--locked", "--manifest-path", "MANIFEST", "--release"]


@pytest.fixture
def env(tmp_path, monkeypatch):
    monkeypatch.setenv("PATH", f"{FAKES}:{os.environ['PATH']}")
    monkeypatch.setenv("PALLADION_RUST_STORE", str(tmp_path / "store"))
    monkeypatch.setenv("FAKE_CARGO_LOG", str(tmp_path / "cargo.log"))
    monkeypatch.setenv("FAKE_TEST_LOG", str(tmp_path / "tests.log"))
    monkeypatch.setenv("CARGO_ENCODED_RUSTFLAGS", "--cfg=pld_build_epoch_2")
    for v in ("CI", "PALLADION_NO_RUST_STORE"):
        monkeypatch.delenv(v, raising=False)
    return tmp_path


def crate(root: Path, lib="pub fn f() {}") -> Path:
    c = root / "demo"
    (c / "src").mkdir(parents=True)
    (c / "vendor/dep/src").mkdir(parents=True)
    (c / "Cargo.toml").write_text('[package]\nname = "demo"\n')
    (c / "Cargo.lock").write_text("# lock\n")
    (c / "src/lib.rs").write_text(lib)
    (c / "vendor/dep/src/lib.rs").write_text("pub fn g() {}")
    return c


def build(c: Path, target: Path, tests=True) -> int:
    """What the build does: the library's target, then (with tests) the tests' target."""
    cmd = [x if x != "MANIFEST" else str(c / "Cargo.toml") for x in CARGO]
    args = ["--crate-dir", str(c), "--crate-name", "demo", "--target-dir", str(target), "--profile", "release",
            *(["--tests"] if tests else []), "--", *cmd]
    rc = rp.main(["build", *args])
    return rc or (rp.main(["build-tests", *args]) if tests else 0)


def cargo_runs(env) -> list[str]:
    p = env / "cargo.log"
    return p.read_text().splitlines() if p.exists() else []


def test_the_key_follows_content_not_place(env):
    a, b = crate(env / "a"), crate(env / "b")
    key = lambda c: rp.key_of(c, "release", [x if x != "MANIFEST" else str(c / "Cargo.toml") for x in CARGO], True)  # noqa: E731
    k = key(a)
    assert key(b) == k  # another checkout of the same content
    (a / "src/__pycache__").mkdir()
    (a / "src/__pycache__/x.pyc").write_bytes(b"\0")
    assert key(a) == k  # what a test run leaves behind
    (a / "target/release").mkdir(parents=True)
    (a / "target/release/libdemo.a").write_bytes(b"\0")
    assert key(a) == k  # Cargo's own output, at the crate's root
    (a / "vendor/dep/src/target").mkdir()
    (a / "vendor/dep/src/target/mod.rs").write_text("pub fn t() {}")
    assert key(a) != k  # a source directory that happens to be named `target`
    k = key(a)
    for change in (lambda: (a / "src/lib.rs").write_text("pub fn f() { }"),
                   lambda: (a / "vendor/dep/src/lib.rs").write_text("pub fn g() { }"),
                   lambda: (a / "Cargo.lock").write_text("# lock 2\n"),
                   lambda: os.environ.__setitem__("CARGO_ENCODED_RUSTFLAGS", "--cfg=pld_build_epoch_3")):
        change()
        assert key(a) != k
        k = key(a)


def test_a_miss_builds_in_tree_and_stores_a_hit_runs_no_cargo(env):
    c = crate(env)
    assert build(c, env / "t1") == 0
    assert [r.split()[0] for r in cargo_runs(env)] == ["build", "test"]
    entries = [e for e in (env / "store").iterdir() if not e.name.startswith(".")]
    assert len(entries) == 1
    assert all(not os.access(p, os.W_OK) for p in entries[0].rglob("*") if p.is_file())
    assert build(c, env / "t2") == 0
    assert len(cargo_runs(env)) == 2  # no Cargo
    assert (env / "t2/release/libdemo.a").read_text() == "lib of pub fn f() {}"
    assert os.access(env / "t2/release/demo-tool", os.X_OK)
    # the hit's tests run from the crate directory, with the crate's binary named
    assert rp.main(["test", "--crate-dir", str(c), "--target-dir", str(env / "t2"), "--", "cargo", "test"]) == 0
    assert (env / "tests.log").read_text() == f"{c} {env / 't2/release/demo-tool'}\n"
    assert len(cargo_runs(env)) == 2
    os.environ["FAKE_TEST_RC"] = "1"
    try:
        assert rp.main(["test", "--crate-dir", str(c), "--target-dir", str(env / "t2"), "--", "cargo", "test"]) == 1
    finally:
        del os.environ["FAKE_TEST_RC"]


def test_an_edit_after_a_hit_builds_in_tree_and_never_writes_the_entry(env):
    c = crate(env)
    build(c, env / "t1")
    build(c, env / "t2")
    entry = next(e for e in (env / "store").iterdir() if not e.name.startswith("."))
    before = (entry / "out/libdemo.a").read_text()
    (c / "src/lib.rs").write_text("pub fn f() { 1; }")
    # ctest before the rebuild: the stored tests are not this content's, so cargo test runs
    assert rp.main(["test", "--crate-dir", str(c), "--target-dir", str(env / "t2"), "--", "cargo", "test"]) == 0
    assert cargo_runs(env)[-1] == "test"
    assert build(c, env / "t2") == 0
    assert (env / "t2/release/libdemo.a").read_text() == "lib of pub fn f() { 1; }"
    assert (entry / "out/libdemo.a").read_text() == before
    assert len([e for e in (env / "store").iterdir() if not e.name.startswith(".")]) == 2


def test_two_fills_of_one_key_leave_one_entry(env):
    c = crate(env)
    key = rp.key_of(c, "release", CARGO, False)
    outs = []
    for i in range(2):
        t = env / f"t{i}/release"
        t.mkdir(parents=True)
        (t / "libdemo.a").write_text("x")
        outs.append((env / f"t{i}", [t / "libdemo.a"]))
    barrier = threading.Barrier(2)
    real = shutil.copy2

    def slow_copy(*a, **k):
        barrier.wait(5)
        return real(*a, **k)

    rp.shutil.copy2 = slow_copy
    try:
        ts = [threading.Thread(target=rp.fill, args=(env / "store", key, "demo", t, o, [])) for t, o in outs]
        for t in ts:
            t.start()
        for t in ts:
            t.join()
    finally:
        rp.shutil.copy2 = real
    assert [e.name for e in (env / "store").iterdir() if e.name != ".used"] == [key]


def test_a_fill_killed_mid_copy_leaves_no_entry(env):
    c = crate(env)
    t = env / "t/release"
    t.mkdir(parents=True)
    (t / "libdemo.a").write_text("x")
    (t / "demo-tool").write_text("y")
    calls = []

    def dies(*a, **k):
        calls.append(1)
        if len(calls) == 2:
            raise KeyboardInterrupt  # stands for the kill: the second file never arrives
        return shutil.copyfile(*a)

    real = rp.shutil.copy2
    rp.shutil.copy2 = dies
    try:
        with pytest.raises(KeyboardInterrupt):
            rp.fill(env / "store", "k1", "demo", env / "t", [t / "libdemo.a", t / "demo-tool"], [])
    finally:
        rp.shutil.copy2 = real
    assert not (env / "store/k1").exists()
    assert rp.hit(env / "store", "k1", env / "t2", False, {}) is False


def test_a_hit_on_an_entry_evicted_meanwhile_builds_in_tree(env):
    c = crate(env)
    build(c, env / "t1")
    entry = next(e for e in (env / "store").iterdir() if not e.name.startswith("."))
    os.chmod(entry / "out", 0o755)
    (entry / "out/libdemo.a").unlink()
    assert build(c, env / "t2") == 0
    assert cargo_runs(env)[-2].startswith("build")
    assert json.loads((env / "t2" / rp.STATE).read_text())["mode"] == "built"


def test_the_store_keeps_under_its_cap_by_last_use(env, monkeypatch):
    store = env / "store"
    for i, age in enumerate((9000, 8000, 10)):
        e = store / f"k{i}/out"
        e.mkdir(parents=True)
        (e / "lib.a").write_bytes(b"\0" * 400)
        os.utime(store / f"k{i}", (1e6 - age, 1e6 - age))
    monkeypatch.setenv("PALLADION_RUST_STORE_GB", str(900 / 1e9))
    rp.evict(store, now=1e6)
    assert sorted(e.name for e in store.iterdir()) == ["k1", "k2"]  # the oldest went; the newest is recent


def test_ci_and_the_switch_turn_the_store_off(env, monkeypatch):
    c = crate(env)
    monkeypatch.setenv("CI", "true")
    build(c, env / "t1")
    build(c, env / "t2")
    assert len(cargo_runs(env)) == 4 and not (env / "store").exists()


def test_an_edit_made_and_reverted_while_building_is_not_stored(env, monkeypatch):
    c = crate(env)
    real = rp.cargo_json

    def edits_meanwhile(cmd, crate_dir, e):
        out = real(cmd, crate_dir, e)
        lib = c / "src/lib.rs"
        text = lib.read_text()
        lib.write_text(text + " ")
        lib.write_text(text)  # the same bytes, a new modification time
        os.utime(lib, ns=(lib.stat().st_atime_ns, lib.stat().st_mtime_ns + 10**9))
        return out

    monkeypatch.setattr(rp, "cargo_json", edits_meanwhile)
    assert build(c, env / "t1") == 0
    assert not (env / "store").exists() or [e for e in (env / "store").iterdir() if not e.name.startswith(".")] == []


def entries(env) -> list[Path]:
    store = env / "store"
    return [e for e in store.iterdir() if not e.name.startswith(".")] if store.exists() else []


def test_a_file_swapped_away_and_restored_while_building_is_not_stored(env, monkeypatch):
    c = crate(env)
    (c / "src/other.rs").write_text("pub fn h() {}")
    real = rp.cargo_json

    def swaps_meanwhile(cmd, crate_dir, e):
        lib, aside = c / "src/lib.rs", c / "src/lib.rs.aside"
        lib.rename(aside)
        (c / "src/other.rs").rename(lib)  # what Cargo compiles
        out = real(cmd, crate_dir, e)
        lib.rename(c / "src/other.rs")
        aside.rename(lib)  # size, modification time and inode all as before
        return out

    monkeypatch.setattr(rp, "cargo_json", swaps_meanwhile)
    assert build(c, env / "t1") == 0
    assert entries(env) == []


def test_a_cargo_config_edited_and_restored_while_building_is_not_stored(env, monkeypatch):
    c = crate(env)
    cfg = env / ".cargo/config.toml"
    cfg.parent.mkdir()
    cfg.write_text("[profile.release]\nopt-level = 3\n")
    real = rp.cargo_json

    def edits_meanwhile(cmd, crate_dir, e):
        st = cfg.stat()
        cfg.write_text("[profile.release]\nopt-level = 0\n")
        out = real(cmd, crate_dir, e)
        cfg.write_text("[profile.release]\nopt-level = 3\n")
        os.utime(cfg, ns=(st.st_atime_ns, st.st_mtime_ns))
        return out

    monkeypatch.setattr(rp, "cargo_json", edits_meanwhile)
    assert build(c, env / "t1") == 0
    assert entries(env) == []


@pytest.mark.parametrize("declared, stored", [("PLD_UNKEYED_SETTING", False), ("TYPST_VERSION", True),
                                               ("CC_aarch64_apple_darwin", True), ("OUT_DIR", True)])
def test_a_build_reading_an_unkeyed_variable_is_not_stored(env, monkeypatch, declared, stored):
    c = crate(env)
    real = rp.cargo_json

    def declares(cmd, crate_dir, e):
        out = real(cmd, crate_dir, e)
        t = Path(e["CARGO_TARGET_DIR"]) / "release"
        (t / "build/dep-0123").mkdir(parents=True, exist_ok=True)
        (t / "build/dep-0123/output").write_text(f"cargo:rerun-if-env-changed={declared}\n")
        (t / "deps").mkdir(exist_ok=True)
        (t / "deps/dep-0123.d").write_text(f"x.rlib: src/lib.rs\n\n# env-dep:{declared}=1\n")
        return out

    monkeypatch.setattr(rp, "cargo_json", declares)
    assert build(c, env / "t1") == 0
    assert bool(entries(env)) == stored


def test_a_repeated_hit_leaves_no_stray_links(env):
    c = crate(env)
    build(c, env / "t1")
    build(c, env / "t2")
    build(c, env / "t2")
    assert sorted(p.name for p in (env / "t2/release").iterdir()) == ["demo-tool", "libdemo.a", "libdemo.a.placed"]
    entry = next(e for e in (env / "store").iterdir() if not e.name.startswith("."))
    assert (entry / "out/libdemo.a").stat().st_nlink == 2  # the entry and t2: nothing hidden beside them


def test_another_library_shows_as_newer_than_what_was_linked_before_it(env):
    """One from the store keeps the time it was built, which can be earlier than a link of the library before it."""
    c = crate(env)
    build(c, env / "t1")  # fills the store
    (c / "src/lib.rs").write_text("pub fn f() { 2; }")
    build(c, env / "t2")
    lib, placed = env / "t2/release/libdemo.a", env / "t2/release/libdemo.a.placed"
    linked = lib.stat().st_mtime_ns + 10**6
    while time.time_ns() < linked + 10**7:
        time.sleep(0.01)
    (c / "src/lib.rs").write_text("pub fn f() {}")
    build(c, env / "t2")  # a hit: t1's library
    assert lib.stat().st_mtime_ns < linked < placed.stat().st_mtime_ns
    before = placed.stat().st_mtime_ns
    build(c, env / "t2")  # the same library again: nothing to link again
    assert placed.stat().st_mtime_ns == before
    # nor when a build's own library comes back from the store, another file with the same content
    own, mark = env / "t1/release/libdemo.a", env / "t1/release/libdemo.a.placed"
    ino, before = own.stat().st_ino, mark.stat().st_mtime_ns
    build(c, env / "t1")
    assert own.stat().st_ino != ino and mark.stat().st_mtime_ns == before


def test_the_test_run_after_an_edit_retires_the_hit(env):
    c = crate(env)
    build(c, env / "t1")
    build(c, env / "t2")
    (c / "src/lib.rs").write_text("pub fn f() { 2; }")
    rp.main(["test", "--crate-dir", str(c), "--target-dir", str(env / "t2"), "--", "cargo", "test"])
    assert json.loads((env / "t2" / rp.STATE).read_text())["mode"] == "changing"
    assert not (env / "t2/release/libdemo.a").exists()  # the hit's files left before cargo test ran
    (c / "src/lib.rs").write_text("pub fn f() {}")
    # reverting does not bring the old record back: the next build decides afresh
    assert rp.main(["test", "--crate-dir", str(c), "--target-dir", str(env / "t2"), "--", "cargo", "test"]) == 0
    assert cargo_runs(env)[-1] == "test"


def test_the_key_follows_the_build_environment_and_cargo_config(env, monkeypatch):
    c = crate(env)
    k = rp.key_of(c, "release", CARGO, True)
    monkeypatch.setenv("CARGO_PROFILE_RELEASE_OPT_LEVEL", "1")
    assert rp.key_of(c, "release", CARGO, True) != k
    monkeypatch.delenv("CARGO_PROFILE_RELEASE_OPT_LEVEL")
    monkeypatch.setenv("HOST_CFLAGS", "-O0")
    assert rp.key_of(c, "release", CARGO, True) != k
    monkeypatch.delenv("HOST_CFLAGS")
    monkeypatch.setenv("TYPST_VERSION", "9.8.7")  # compiled into the library by a build script
    assert rp.key_of(c, "release", CARGO, True) != k
    monkeypatch.delenv("TYPST_VERSION")
    monkeypatch.setenv("CARGO_BUILD_JOBS", "3")  # how, not what
    assert rp.key_of(c, "release", CARGO, True) == k
    (env / ".cargo").mkdir()
    (env / ".cargo/config.toml").write_text("[profile.release]\nopt-level = 1\n")
    assert rp.key_of(c, "release", CARGO, True) != k


def test_retargeting_a_directory_link_changes_the_key(env):
    c = crate(env)
    for d in ("a", "b"):
        (c / d).mkdir()
        (c / d / "f.otf").write_text(d)
    (c / "fonts").symlink_to("a")
    k = rp.key_of(c, "release", CARGO, True)
    (c / "fonts").unlink()
    (c / "fonts").symlink_to("b")
    assert rp.key_of(c, "release", CARGO, True) != k
    (c / "src/loop").symlink_to("..")  # a cycle ends the walk there
    rp.key_of(c, "release", CARGO, True)


def test_no_integration_test_bakes_a_tool_path_at_compile_time():
    """A stored test executable runs from every checkout with the same crate, so a path it holds
    from `env!("CARGO_BIN_EXE_…")` names the checkout that built it, which may be gone. An
    integration test reads the path when it runs, through its crate's tests/common/mod.rs (the
    one file that may name the compile-time variable, as the fallback under plain `cargo test`)."""
    baked = [str(p.relative_to(REPO)) for p in sorted((REPO / "rust").glob("*/tests/**/*.rs"))
             if "CARGO_BIN_EXE_" in p.read_text(errors="replace")
             and p.relative_to(REPO / "rust").parts[1:] != ("tests", "common", "mod.rs")]
    assert baked == []
