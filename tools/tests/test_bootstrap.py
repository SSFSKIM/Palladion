"""tools/bootstrap's lock: one hash over deps.lock and its fragments, agreed by
tools/env and the bootstrap, and recipe hashes that move only with their inputs."""

import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
from conftest import REPO, write

spec = importlib.util.spec_from_file_location("bootstrap", REPO / "tools/lib/bootstrap.py")
bootstrap = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bootstrap)


def env_hash(root):
    return subprocess.run([str(root / "tools/env"), "--lock-hash"], capture_output=True, text=True,
                          check=True).stdout.strip()


def test_tools_env_and_bootstrap_agree_and_a_fragment_moves_the_hash(checkout):
    before = env_hash(checkout)
    assert before == bootstrap.lock_hash_of(bootstrap.lock_bytes(checkout))
    write(checkout, "deps.d/k7.lock", '[[dep]]\nname = "zstd"\nversion = "1"\nkind = "archive"\n')
    after = env_hash(checkout)
    assert after != before
    assert after == bootstrap.lock_hash_of(bootstrap.lock_bytes(checkout))


def test_the_real_lock_parses_and_agrees():
    snap = bootstrap.lock_bytes(REPO)
    assert env_hash(REPO) == bootstrap.lock_hash_of(snap)
    lock = bootstrap.load_lock(snap)
    for plat in bootstrap.PLATFORMS:
        deps = [d for d in (bootstrap.resolve(x, plat) for x in lock["deps"]) if d]
        assert {"ffmpeg", "opencolorio", "slang", "vulkan-sdk", "venv"} <= {d["name"] for d in deps}
        bootstrap.recipe_hashes(deps, plat)
        bootstrap.check_extras(deps, lock["system"], plat)


def deps_of(text):
    return [d for d in (bootstrap.resolve(x, "linux-x86_64")
                        for x in bootstrap.load_lock([("deps.lock", text.encode())])["deps"]) if d]


BASE = """
[[dep]]
name = "a"
version = "1"
kind = "archive"
[[dep]]
name = "b"
version = "1"
kind = "archive"
[[dep]]
name = "c"
version = "1"
kind = "cmake"
after = ["a"]
"""


def test_a_recipe_hash_moves_with_itself_and_its_declared_inputs_only():
    h0 = bootstrap.recipe_hashes(deps_of(BASE), "linux-x86_64")
    h1 = bootstrap.recipe_hashes(deps_of(BASE.replace('name = "b"\nversion = "1"', 'name = "b"\nversion = "2"')),
                                 "linux-x86_64")
    assert h1["a"] == h0["a"] and h1["c"] == h0["c"] and h1["b"] != h0["b"]
    h2 = bootstrap.recipe_hashes(deps_of(BASE.replace('name = "a"\nversion = "1"', 'name = "a"\nversion = "2"')),
                                 "linux-x86_64")
    assert h2["c"] != h0["c"]  # c builds against a


@pytest.mark.parametrize("text, message", [
    (BASE + '[[dep]]\nname = "a"\nversion = "1"\nkind = "archive"\n', "already defined"),
    ('[[dep]]\nname = "a"\nversion = "1"\nkind = "archive"\nshaa256 = "x"\n', "unknown keys"),
])
def test_lock_mistakes_are_named(text, message):
    with pytest.raises(SystemExit, match=message):
        bootstrap.load_lock([("deps.lock", text.encode())])


def test_a_machine_without_cc_or_the_pinned_rust_is_told_before_anything_is_built():
    channel = __import__("tomllib").loads((REPO / "rust-toolchain.toml").read_text())["toolchain"]["channel"]
    have = {"cc": "/usr/bin/cc", "rustup": "/x/rustup"}
    which = lambda name, path=None: have.get(name)  # noqa: E731
    run = lambda cmd, **k: subprocess.CompletedProcess(cmd, 0, toolchains, "")  # noqa: E731
    toolchains = f"stable-x86_64-unknown-linux-gnu\n{channel}-x86_64-unknown-linux-gnu (active)\n"
    assert bootstrap.missing_prerequisites(REPO, which, run) == []
    toolchains = "stable-x86_64-unknown-linux-gnu (default)\n"
    assert bootstrap.missing_prerequisites(REPO, which, run) == [
        f"Rust {channel}, which rust-toolchain.toml pins (`rustup toolchain install {channel}`)"]
    have = {}
    missing = bootstrap.missing_prerequisites(REPO, which, run)
    assert len(missing) == 2 and missing[0].startswith("a C toolchain") and missing[1].startswith("rustup with Rust")


def test_a_flaky_service_is_retried_and_its_last_failure_names_it():
    calls, waits = [], []

    def flaky(fail_times):
        def step():
            calls.append(1)
            if len(calls) <= fail_times:
                raise subprocess.CalledProcessError(1, ["add-apt-repository", "-y"])
        return step

    bootstrap.retrying(flaky(2), "Launchpad (ppa:x/y)", waits=(10, 20, 30, 40, 0), sleep=waits.append)
    assert len(calls) == 3 and waits == [10, 20]
    calls.clear()
    with pytest.raises(SystemExit) as e:
        bootstrap.retrying(flaky(9), "Launchpad (ppa:x/y)", waits=(10, 20, 30, 40, 0), sleep=waits.append)
    assert "Launchpad (ppa:x/y) did not answer after 5 attempts" in str(e.value) and len(calls) == 5


def test_a_configured_source_is_recognised_from_the_entries_apt_reads(tmp_path):
    d = tmp_path / "sources.list.d"
    d.mkdir()
    (tmp_path / "sources.list").write_text("deb http://archive.ubuntu.com/ubuntu jammy main\n")
    llvm = {"name": "llvm-20", "list": "deb http://apt.llvm.org/jammy/ llvm-toolchain-jammy-20 main", "key": "k"}
    ppa = {"ppa": "ubuntu-toolchain-r/test"}
    assert not bootstrap.source_configured(llvm, tmp_path) and not bootstrap.source_configured(ppa, tmp_path)
    # a backup apt ignores, and a commented entry, do not count
    (d / "toolchain.list.save").write_text("deb https://ppa.launchpadcontent.net/ubuntu-toolchain-r/test/ubuntu/ jammy main\n")
    (d / "old.list").write_text("# deb http://apt.llvm.org/jammy/ llvm-toolchain-jammy-20 main\n")
    assert not bootstrap.source_configured(llvm, tmp_path) and not bootstrap.source_configured(ppa, tmp_path)
    # the same repositories under other file names, and in deb822 form, do
    (d / "whatever.list").write_text("deb [arch=amd64] http://apt.llvm.org/jammy llvm-toolchain-jammy-20 main\n")
    (d / "tc.sources").write_text("Types: deb\nURIs: https://ppa.launchpadcontent.net/ubuntu-toolchain-r/test/ubuntu/\n")
    assert bootstrap.source_configured(llvm, tmp_path) and bootstrap.source_configured(ppa, tmp_path)
    assert not bootstrap.source_configured({**llvm, "list": "deb http://apt.llvm.org/jammy/ llvm-toolchain-jammy-21 main"},
                                           tmp_path)


class FakeApt:
    """jammy as apt sees it: a name with no package of its own (`g++-14` before the PPA)
    is read as a pattern, which `apt-cache policy` and `apt-get install` both follow."""
    PATTERN_MATCHES = {"g++-14": ["clang-14", "libclang-14-dev"]}

    def __init__(self, offered):
        self.offered, self.installed, self.added, self.ran = set(offered), set(), [], []

    def subprocess_run(self, cmd, **k):
        if cmd[:2] == ["dpkg-query", "-W"]:
            ok = cmd[-1] in self.installed
            shown = "1.0" if cmd[2] == "-f=${Version}" else "install ok installed 1.0"
            return subprocess.CompletedProcess(cmd, 0 if ok else 1, shown if ok else "", "")
        if cmd[:2] == ["apt-cache", "policy"]:
            names = [cmd[2]] if cmd[2] in self.offered else self.PATTERN_MATCHES.get(cmd[2], [])
            return subprocess.CompletedProcess(cmd, 0, "".join(f"{n}:\n  Candidate: 1.0\n" for n in names), "")
        raise AssertionError(cmd)

    def run(self, cmd, **k):
        self.ran.append(cmd)
        if "install" in cmd:
            pkgs = cmd[cmd.index("-q") + 1:]
            if any(p not in self.offered and p not in self.PATTERN_MATCHES for p in pkgs):
                raise subprocess.CalledProcessError(100, cmd)
            for p in pkgs:
                self.installed.update([p] if p in self.offered else self.PATTERN_MATCHES[p])

    def add_source(self, src, sudo):
        self.added.append(src.get("name") or src["ppa"])
        self.offered.add("clang-20" if src.get("name") == "llvm-20" else "g++-14")


def ensure_with(monkeypatch, apt):
    ctx = bootstrap.Ctx.__new__(bootstrap.Ctx)
    ctx.platform = "linux-x86_64"
    system = {"linux-x86_64": {"apt": ["clang-20", "g++-14"], "apt_sources": [
        {"list": "deb http://apt.llvm.org/jammy/ llvm-toolchain-jammy-20 main", "key": "https://apt.llvm.org/k",
         "name": "llvm-20"}, {"ppa": "ubuntu-toolchain-r/test"}]}}
    monkeypatch.setattr(bootstrap.subprocess, "run", apt.subprocess_run)
    monkeypatch.setattr(bootstrap, "run", apt.run)
    monkeypatch.setattr(bootstrap, "add_source", apt.add_source)
    monkeypatch.setattr(bootstrap, "source_configured", lambda src: False)
    monkeypatch.setattr(bootstrap.os, "geteuid", lambda: 0)
    monkeypatch.setattr(bootstrap, "RETRY_WAITS", (0,))
    return bootstrap.ensure_system(ctx, system, dry=False)


def test_a_source_is_added_only_for_a_package_without_a_candidate_of_its_own(monkeypatch):
    """The hosted image offers neither package by name: both sources are added, and
    `g++-14` is not taken as satisfied by what it matches as a pattern."""
    apt = FakeApt(offered=set())
    found = ensure_with(monkeypatch, apt)
    assert apt.added == ["llvm-20", "ubuntu-toolchain-r/test"]
    assert {"clang-20", "g++-14"} <= apt.installed and "clang-14" not in apt.installed
    assert dict(found)["apt:g++-14"] != "missing"


def test_a_source_the_configured_ones_make_needless_is_not_added(monkeypatch):
    """A machine whose sources already offer `g++-14` never reaches Launchpad."""
    apt = FakeApt(offered={"g++-14"})
    ensure_with(monkeypatch, apt)
    assert apt.added == ["llvm-20"]
    assert apt.ran[-1] == ["apt-get", "install", "-y", "-q", "clang-20", "g++-14"]


def test_a_package_no_source_offers_stops_bootstrap_before_any_install(monkeypatch):
    """The PPA turns out not to offer `g++-14`: apt is never asked to install its pattern matches."""
    apt = FakeApt(offered=set())
    added = apt.add_source
    apt.add_source = lambda src, sudo: added(src, sudo) if src.get("name") == "llvm-20" else None
    with pytest.raises(SystemExit, match="no configured source offers g\\+\\+-14"):
        ensure_with(monkeypatch, apt)
    assert not any("install" in c for c in apt.ran) and not apt.installed


def test_a_held_package_counts_as_installed(monkeypatch):
    apt = FakeApt(offered={"clang-20", "g++-14"})
    apt.installed = {"clang-20", "g++-14"}
    real = apt.subprocess_run
    def held(cmd, **k):
        r = real(cmd, **k)
        if cmd[:2] == ["dpkg-query", "-W"] and cmd[-1] == "g++-14":
            r.stdout = r.stdout.replace("install ok", "hold ok")
        return r
    apt.subprocess_run = held
    ensure_with(monkeypatch, apt)
    assert not apt.ran  # nothing to install, nothing refused


def test_a_name_apt_reads_as_a_pattern_has_no_candidate_of_its_own():
    """jammy without the PPA: `apt-cache policy g++-14` reports what the pattern matches."""
    policy = ("clang-14:\n  Installed: 1:14.0.0-1ubuntu1.1\n  Candidate: 1:14.0.0-1ubuntu1.1\n"
              "libclang-14-dev:\n  Installed: (none)\n  Candidate: 1:14.0.0-1ubuntu1.1\n")
    assert bootstrap.candidate(policy, "g++-14") is None
    with_ppa = "g++-14:\n  Installed: (none)\n  Candidate: 14.3.0-12ubuntu1~22~ppa2\n  Version table:\n"
    assert bootstrap.candidate(with_ppa, "g++-14") == "14.3.0-12ubuntu1~22~ppa2"
    assert bootstrap.candidate("clang-20:\n  Installed: (none)\n  Candidate: (none)\n", "clang-20") is None


# ------------------------------------------------------------------ extras (tools/bootstrap --extra)

EXTRAS_LOCK = """schema = 1
[system.linux-x86_64]
apt = ["clang-20"]
apt_extras = { cpu-vulkan = ["mesa-vulkan-drivers"] }
"""


def test_extras_union_per_name_across_fragments():
    lock = bootstrap.load_lock([
        ("deps.lock", EXTRAS_LOCK.encode()),
        ("deps.d/a.lock", b'[system.linux-x86_64]\napt_extras = { cpu-vulkan = ["mesa-vulkan-drivers", "vulkan-tools"],'
                          b' other = ["x"] }\n'),
    ])
    sysl = lock["system"]["linux-x86_64"]
    assert sysl["apt"] == ["clang-20"]
    assert sysl["apt_extras"] == {"cpu-vulkan": ["mesa-vulkan-drivers", "vulkan-tools"], "other": ["x"]}


@pytest.mark.parametrize("table, message", [
    ('[system.linux-x86_64]\napt_extras = ["mesa-vulkan-drivers"]\n', "apt_extras is a table"),
    ('[system.linux-x86_64]\napt_extras = { cpu-vulkan = "mesa-vulkan-drivers" }\n', "a list of apt package names"),
    ('[system.linux-x86_64]\napt_extras = { cpu-vulkan = [] }\n', "a list of apt package names"),
    ('[system.linux-x86_64]\napt_extras = { cpu-vulkan = [1] }\n', "a list of apt package names"),
    ('[system.linux-x86_64]\napt_extras = { "CPU Vulkan" = ["x"] }\n', "not an extra's name"),
    ('[system.macos-arm64]\napt_extras = { cpu-vulkan = ["x"] }\n', "only a Linux platform"),
])
def test_a_malformed_extra_is_refused_with_the_files_name(table, message):
    with pytest.raises(SystemExit, match=f"deps.d/bad.lock: .*{message}"):
        bootstrap.load_lock([("deps.lock", EXTRAS_LOCK.encode()), ("deps.d/bad.lock", table.encode())])


class Bootstrapped:
    """main() on a fixture checkout whose lock has no packages to build, against FakeApt: the
    install view is real (written under tmp_path), the machine's apt is not."""

    def __init__(self, tmp_path, monkeypatch, capsys, lock=EXTRAS_LOCK, installed=(), sudo=True, euid=1000):
        self.root = tmp_path / "wt"
        self.root.mkdir(parents=True)
        (self.root / "deps.lock").write_text(lock)
        self.monkeypatch, self.capsys = monkeypatch, capsys
        self.apt = FakeApt(offered={"clang-20", "mesa-vulkan-drivers", "vulkan-tools"})
        self.apt.installed = set(installed)
        self.sudo_asked = 0
        snap = bootstrap.lock_bytes(self.root)
        self.dest = tmp_path / "deps" / "linux-x86_64" / bootstrap.lock_hash_of(snap)
        tools = {"--platform": "linux-x86_64", "--lock-hash": bootstrap.lock_hash_of(snap)}
        real = self.apt.subprocess_run

        def subprocess_run(cmd, **k):
            if cmd[:2] == ["sudo", "-n"]:
                self.sudo_asked += 1
                return subprocess.CompletedProcess(cmd, 0 if sudo else 1, "", "" if sudo else "a password is required")
            return real(cmd, **k)

        def run(cmd, **k):
            if cmd[0] == "sudo" and not sudo:
                raise AssertionError(f"sudo without passwordless sudo: {cmd}")
            self.apt.run([c for c in cmd if c not in ("sudo", "-n")], **k)

        monkeypatch.setattr(bootstrap, "ROOT", self.root)
        monkeypatch.setattr(bootstrap, "env_tool", tools.__getitem__)
        monkeypatch.setattr(bootstrap, "missing_prerequisites", lambda root: [])
        monkeypatch.setattr(bootstrap.subprocess, "run", subprocess_run)
        monkeypatch.setattr(bootstrap, "run", run)
        monkeypatch.setattr(bootstrap.os, "geteuid", lambda: euid)
        monkeypatch.setattr(bootstrap, "RETRY_WAITS", (0,))
        monkeypatch.setenv("PALLADION_DEPS", str(tmp_path / "deps"))
        for k in ("GITHUB_ACTIONS", "PALLADION_GATE_MACHINE"):
            monkeypatch.delenv(k, raising=False)

    def __call__(self, *argv):
        self.capsys.readouterr()
        self.monkeypatch.setattr(bootstrap.sys, "argv", ["bootstrap.py", *argv])
        rc = bootstrap.main()
        out = self.capsys.readouterr().out
        return rc, out.replace(str(self.dest), "<install>")

    def installs(self):
        return [c for c in self.apt.ran if "install" in c]


def test_without_the_flag_an_extra_is_neither_installed_nor_printed(tmp_path, monkeypatch, capsys):
    """The head's property: a lock naming extras bootstraps exactly as one without them."""
    plain = EXTRAS_LOCK.replace('apt_extras = { cpu-vulkan = ["mesa-vulkan-drivers"] }\n', "")
    outs = []
    for i, lock in enumerate((plain, EXTRAS_LOCK)):
        b = Bootstrapped(tmp_path / str(i), monkeypatch, capsys, lock=lock)
        rc, published = b()
        assert rc == 0 and b.installs() == [["apt-get", "install", "-y", "-q", "clang-20"]]
        rc, present = b()
        assert rc == 0 and len(b.installs()) == 1
        assert "mesa" not in published + present and "extra" not in published + present
        outs.append((published, present))
    assert outs[0] == outs[1]


def test_the_flag_installs_the_extra_where_the_install_is_already_published(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys)
    b()
    assert b.dest.is_dir() and "mesa-vulkan-drivers" not in b.apt.installed
    view = sorted(p.name for p in b.dest.iterdir())
    rc, out = b("--extra", "cpu-vulkan")
    assert rc == 0 and "mesa-vulkan-drivers" in b.apt.installed
    assert b.installs()[-1] == ["apt-get", "install", "-y", "-q", "mesa-vulkan-drivers"]
    assert "install <install> (present)" in out and "extra cpu-vulkan: apt:mesa-vulkan-drivers 1.0" in out
    assert sorted(p.name for p in b.dest.iterdir()) == view  # a published view is never rewritten


def test_the_flag_on_a_first_bootstrap_publishes_the_base_then_installs_the_extra(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys)
    rc, out = b("--extra", "cpu-vulkan")
    assert rc == 0 and b.dest.is_dir()
    assert b.installs() == [["apt-get", "install", "-y", "-q", "clang-20"],
                            ["apt-get", "install", "-y", "-q", "mesa-vulkan-drivers"]]
    assert out.index("(published)") < out.index("extra cpu-vulkan: apt:mesa-vulkan-drivers 1.0")


def test_a_name_the_lock_does_not_define_lists_the_ones_it_does(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys)
    for flag in ("--extra", "--require-extra"):
        with pytest.raises(SystemExit, match=r"no extra 'lavapipe' for linux-x86_64 \(the lock defines: cpu-vulkan\)"):
            b(flag, "lavapipe")
    assert not b.apt.ran and not b.dest.exists()


def test_without_passwordless_sudo_the_extra_fails_clearly_and_the_base_install_stands(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys, installed={"clang-20"}, sudo=False)
    with pytest.raises(SystemExit, match=r"cpu-vulkan.*mesa-vulkan-drivers.*passwordless sudo"):
        b("--extra", "cpu-vulkan")
    assert b.dest.is_dir() and not b.apt.ran


def test_a_machine_without_sudo_at_all_gets_the_same_clear_failure(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys, installed={"clang-20"})
    real = bootstrap.subprocess.run

    def no_sudo(cmd, **k):
        if cmd[0] == "sudo":
            raise FileNotFoundError(2, "No such file or directory", "sudo")
        return real(cmd, **k)

    monkeypatch.setattr(bootstrap.subprocess, "run", no_sudo)
    with pytest.raises(SystemExit, match=r"cpu-vulkan.*mesa-vulkan-drivers.*passwordless sudo"):
        b("--extra", "cpu-vulkan")
    assert b.dest.is_dir() and not b.apt.ran


def test_require_extra_does_not_combine_with_an_install(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys, installed={"mesa-vulkan-drivers"})
    for other in (["--extra", "cpu-vulkan"], ["--dry-run"]):
        with pytest.raises(SystemExit) as e:
            b("--require-extra", "cpu-vulkan", *other)
        assert e.value.code == 2
    assert not b.apt.ran and not b.dest.exists()


def test_an_extra_already_installed_needs_no_sudo(tmp_path, monkeypatch, capsys):
    b = Bootstrapped(tmp_path, monkeypatch, capsys, installed={"clang-20", "mesa-vulkan-drivers"}, sudo=False)
    rc, out = b("--extra", "cpu-vulkan")
    assert rc == 0 and b.sudo_asked == 0 and not b.apt.ran
    assert "extra cpu-vulkan: apt:mesa-vulkan-drivers 1.0" in out


def test_require_extra_passes_only_where_every_package_is_installed_now(tmp_path, monkeypatch, capsys):
    two = EXTRAS_LOCK.replace('["mesa-vulkan-drivers"]', '["mesa-vulkan-drivers", "vulkan-tools"]')
    b = Bootstrapped(tmp_path, monkeypatch, capsys, lock=two, installed={"mesa-vulkan-drivers"})
    # the machine's own state, not a record: no install exists for this lock at all
    assert not b.dest.exists()
    with pytest.raises(SystemExit) as e:
        b("--require-extra", "cpu-vulkan")
    msg = str(e.value)
    assert "cpu-vulkan" in msg and "vulkan-tools" in msg and "mesa-vulkan-drivers," not in msg
    assert "this machine" in msg and "`tools/bootstrap --extra cpu-vulkan`" in msg
    monkeypatch.setenv("PALLADION_GATE_MACHINE", "palladion-cpu")
    with pytest.raises(SystemExit, match=r"on palladion-cpu.*`tools/on palladion-cpu tools/bootstrap --extra cpu-vulkan`"):
        b("--require-extra", "cpu-vulkan")
    monkeypatch.setenv("GITHUB_ACTIONS", "true")
    with pytest.raises(SystemExit, match=r"hosted runner.*bootstrap_extras.*ci/hosts.toml"):
        b("--require-extra", "cpu-vulkan")
    assert not b.apt.ran and b.sudo_asked == 0  # a check installs nothing
    b.apt.installed.add("vulkan-tools")
    rc, out = b("--require-extra", "cpu-vulkan")
    assert rc == 0 and out.splitlines() == ["extra cpu-vulkan: apt:mesa-vulkan-drivers 1.0",
                                            "extra cpu-vulkan: apt:vulkan-tools 1.0"]


# ------------------------------------------------------------------ patches and the meson kind

PATCH = """A header: what this patch fixes, where it was reported, its licence.

--- a/hello.txt
+++ b/hello.txt
@@ -1 +1 @@
-hello
+hello, patched
"""


def patched_lock(root, patch=PATCH, sha=None, version="1", url="https://example.invalid/m-1.tar.xz"):
    """A checkout holding one patch and a meson recipe that names it; returns its lock files."""
    (root / "deps.d" / "n2" / "m").mkdir(parents=True, exist_ok=True)
    p = root / "deps.d" / "n2" / "m" / "fix.patch"
    p.write_text(patch)
    sha = sha or bootstrap.sha256_file(p)
    frag = (f'[[dep]]\nname = "m"\nversion = "{version}"\nkind = "meson"\nurl = "{url}"\nsha256 = "0"\n'
            f'patches = [{{ path = "deps.d/n2/m/fix.patch", sha256 = "{sha}" }}]\n')
    (root / "deps.d" / "n2.lock").write_text(frag)
    return [("deps.lock", b"schema = 1\n"), ("deps.d/n2.lock", frag.encode())]


def keys(root, files):
    """The two keys an install is found by: the lock's hash (the view) and the recipe's (the package)."""
    deps = [bootstrap.resolve(d, "linux-x86_64") for d in bootstrap.load_lock(files)["deps"]]
    return bootstrap.lock_hash_of(files), bootstrap.recipe_hashes(deps, "linux-x86_64", root)["m"]


def test_a_changed_patch_byte_gives_another_install_key(tmp_path):
    view, pkg = keys(tmp_path, patched_lock(tmp_path))
    view2, pkg2 = keys(tmp_path, patched_lock(tmp_path, PATCH.replace("patched", "patched!")))
    assert view2 != view and pkg2 != pkg
    # the header is part of the file the lock pins: a byte changed there moves the keys too
    view3, pkg3 = keys(tmp_path, patched_lock(tmp_path, PATCH.replace("A header", "a header")))
    assert len({view, view2, view3}) == 3 and len({pkg, pkg2, pkg3}) == 3


def test_a_changed_tag_gives_another_install_key(tmp_path):
    view, pkg = keys(tmp_path, patched_lock(tmp_path))
    view2, pkg2 = keys(tmp_path, patched_lock(tmp_path, version="2", url="https://example.invalid/m-2.tar.xz"))
    assert view2 != view and pkg2 != pkg


def test_a_patch_whose_bytes_differ_from_the_locks_hash_is_refused_by_name(tmp_path):
    files = patched_lock(tmp_path)
    (tmp_path / "deps.d/n2/m/fix.patch").write_text(PATCH.replace("patched", "patched!"))
    with pytest.raises(SystemExit, match=r"m: the patch deps.d/n2/m/fix.patch has sha256 [0-9a-f]{64}, "
                                         r"the lock says [0-9a-f]{64}"):
        keys(tmp_path, files)


def test_a_missing_patch_is_refused_by_name(tmp_path):
    files = patched_lock(tmp_path)
    (tmp_path / "deps.d/n2/m/fix.patch").unlink()
    with pytest.raises(SystemExit, match=r"m: the patch deps.d/n2/m/fix.patch is missing"):
        keys(tmp_path, files)


@pytest.mark.parametrize("patches, message", [
    ('"deps.d/n2/m/fix.patch"', "patches is a list"),
    ('[{ path = "deps.d/n2/m/fix.patch" }]', "each patch is"),
    ('[{ path = "deps.d/n2/m/fix.patch", sha256 = "x", strip = 1 }]', "each patch is"),
    ('[{ path = "/abs/fix.patch", sha256 = "x" }]', "a patch's path is relative, inside the checkout"),
    ('[{ path = "deps.d/../../fix.patch", sha256 = "x" }]', "a patch's path is relative, inside the checkout"),
])
def test_a_malformed_patch_list_is_refused_by_name(tmp_path, patches, message):
    frag = f'[[dep]]\nname = "m"\nversion = "1"\nkind = "meson"\npatches = {patches}\n'
    with pytest.raises(SystemExit, match=f"m: {message}"):
        keys(tmp_path, [("deps.lock", b"schema = 1\n"), ("deps.d/n2.lock", frag.encode())])


def test_patches_and_native_programs_are_refused_on_a_kind_that_cannot_take_them(tmp_path):
    for key, value in (("patches", "[]"), ("native", "{ llvm-config = \"llvm-config-20\" }")):
        frag = f'[[dep]]\nname = "m"\nversion = "1"\nkind = "archive"\n{key} = {value}\n'
        with pytest.raises(SystemExit, match=f"m: {key} is for a recipe that builds from source"
                                             if key == "patches" else f"m: native is for the meson kind"):
            keys(tmp_path, [("deps.lock", b"schema = 1\n"), ("deps.d/n2.lock", frag.encode())])


class MesonFixture:
    """A real archive and a real `patch`, behind a fake `meson` and `ninja` that record their
    arguments; the fake meson's install copies the source's hello.txt into the destination."""

    def __init__(self, tmp_path, monkeypatch):
        self.tmp = tmp_path
        self.root = tmp_path / "wt"
        files = patched_lock(self.root)
        tree = tmp_path / "srcpkg" / "m-1"
        tree.mkdir(parents=True)
        (tree / "hello.txt").write_text("hello\n")
        (tree / "meson.build").write_text("project('m')\n")
        arc = tmp_path / "m-1.tar.gz"
        subprocess.run(["tar", "-czf", arc, "-C", tmp_path / "srcpkg", "m-1"], check=True)
        self.ctx = bootstrap.Ctx(tmp_path / "deps", "linux-x86_64", 3)
        self.ctx.pkgs.mkdir(parents=True)
        # meson and ninja as a build tool of the lock lends them; llvm-config-20 as the machine has it
        lender = self.ctx.pkgs / "mesonpy-1-0abc"
        self.ctx.pkg_dirs["mesonpy"], self.ctx.specs["mesonpy"] = lender, {"prefix_path": False}
        self.tools = lender / "bin"
        self.tools.mkdir(parents=True)
        self.host = tmp_path / "host"
        self.host.mkdir()
        self.calls = tmp_path / "calls.txt"
        fake = (f'#!/bin/sh\necho "$(basename "$0") $*" >> {self.calls}\n'
                'if [ "$1" = setup ]; then mkdir -p "$2"; echo "$3" > "$2.src"; fi\n'
                'if [ "$1" = install ]; then d="$6$(cat "$3.prefix")"; mkdir -p "$d/share";'
                ' cp "$(cat "$3.src")/hello.txt" "$d/share/"; fi\n')
        for name in ("meson", "ninja"):
            (self.tools / name).write_text(fake)
            (self.tools / name).chmod(0o755)
        (self.host / "llvm-config-20").write_text("#!/bin/sh\necho 20.1.8\n")
        (self.host / "llvm-config-20").chmod(0o755)
        self.dep = bootstrap.resolve(bootstrap.load_lock(files)["deps"][0], "linux-x86_64")
        self.dep.update(url=arc.as_uri(), sha256=bootstrap.sha256_file(arc), strip=1,
                        native={"llvm-config": "llvm-config-20"}, args=["-Dvulkan-drivers=swrast"])
        self.prefix = self.ctx.pkgs / "m-1-0123"
        self.work = self.ctx.pkgs / ".build" / "w"
        self.work.mkdir(parents=True)
        monkeypatch.setattr(bootstrap, "ROOT", self.root)
        # the machine's PATH holds only the programs these steps use, so a host whose own LLVM 20 is
        # installed (/usr/bin/llvm-config-20) still shows the refusal
        system = tmp_path / "system"
        system.mkdir()
        for tool in ("sh", "basename", "cat", "mkdir", "cp", "curl", "tar", "gzip", "patch"):
            (system / tool).symlink_to(shutil.which(tool))
        monkeypatch.setenv("PATH", f"{self.host}:{system}")
        monkeypatch.delenv("PALLADION_BUILD_LOAD", raising=False)

    def build(self):
        # the fake meson's install learns the prefix from a file the test leaves beside the build directory
        (self.work / "build.prefix").write_text(str(self.prefix))
        return bootstrap.build_meson(self.ctx, self.dep, self.prefix, self.work)

    def lines(self):
        return self.calls.read_text().splitlines() if self.calls.exists() else []


def test_the_meson_kind_patches_configures_builds_and_installs_for_the_final_prefix(tmp_path, monkeypatch):
    m = MesonFixture(tmp_path, monkeypatch)
    tree = m.build()
    assert tree == bootstrap.staged(m.work, m.prefix)
    assert (tree / "share" / "hello.txt").read_text() == "hello, patched\n"  # the source as patched
    setup, build, install = m.lines()
    b = m.work / "build"
    assert setup.startswith(f"meson setup {b} ") and f"--prefix={m.prefix}" in setup
    for flag in ("--libdir=lib", "--buildtype=release", "--wrap-mode=nodownload", "-Dvulkan-drivers=swrast"):
        assert flag in setup.split()
    native = next(a for a in setup.split() if a.startswith("--native-file=")).split("=", 1)[1]
    assert f"llvm-config = '{m.host / 'llvm-config-20'}'" in Path(native).read_text()
    assert build == f"ninja -C {b} -j 3"
    assert install == f"meson install -C {b} --no-rebuild --destdir {m.work / 'dest'}"


def test_the_meson_kind_keeps_to_the_machines_build_load(tmp_path, monkeypatch):
    m = MesonFixture(tmp_path, monkeypatch)
    monkeypatch.setenv("PALLADION_BUILD_LOAD", "32")
    m.build()
    assert m.lines()[1] == f"ninja -C {m.work / 'build'} -j 3 -l 32"


def test_a_host_without_a_native_program_is_refused_by_name_before_anything_runs(tmp_path, monkeypatch):
    """A host without LLVM 20: no llvm-config-20 on the build's PATH."""
    m = MesonFixture(tmp_path, monkeypatch)
    (m.host / "llvm-config-20").unlink()
    with pytest.raises(SystemExit, match=r"m needs the program llvm-config-20 \(llvm-config in its native file\), "
                                         r"which this machine does not have"):
        m.build()
    assert m.lines() == []


def test_a_native_program_enters_the_package_key_as_written_not_as_the_machine_resolves_it(tmp_path, monkeypatch):
    """Two machines with the same lock, whose LLVM 20 and install root are in different places,
    agree on the package's address: the key holds the native table as the lock writes it (a
    program's name, a path relative to an install's package), each build's native file the
    machine's own absolute paths."""
    hashes, natives = [], []
    for machine in ("one", "two"):
        m = MesonFixture(tmp_path / machine, monkeypatch)
        m.dep["native"] = {"llvm-config": "llvm-config-20", "python3": "{dep:mesonpy}/bin/python3"}
        m.dep["after"] = ["mesonpy"]
        (m.tools / "python3").write_text("#!/bin/sh\n")
        (m.tools / "python3").chmod(0o755)
        llvm = tmp_path / machine / f"llvm-in-{machine}" / "bin"
        llvm.mkdir(parents=True)
        (m.host / "llvm-config-20").rename(llvm / "llvm-config-20")
        monkeypatch.setenv("PATH", f"{llvm}:{tmp_path / machine / 'system'}")
        m.build()
        natives.append((m.work / "native.ini").read_text())
        assert f"llvm-config = '{llvm / 'llvm-config-20'}'" in natives[-1]
        assert f"python3 = '{m.tools / 'python3'}'" in natives[-1]
        # the archive's address and bytes are the fixture's own; the same lock names one archive
        same_archive = {**m.dep, "url": "https://example.invalid/m-1.tar.gz", "sha256": "0" * 64}
        lender = {"name": "mesonpy", "version": "1", "kind": "venv", "prefix_path": False}
        hashes.append(bootstrap.recipe_hashes([lender, same_archive], "linux-x86_64", m.root)["m"])
    assert natives[0] != natives[1] and hashes[0] == hashes[1]


def test_a_package_a_native_program_comes_from_must_be_an_input(tmp_path):
    """Else a new version of that package would leave this one's key as it was."""
    frag = ('[[dep]]\nname = "py"\nversion = "1"\nkind = "archive"\n'
            '[[dep]]\nname = "m"\nversion = "1"\nkind = "meson"\nnative = { python3 = "{dep:py}/bin/python3" }\n')
    files = [("deps.lock", b"schema = 1\n"), ("deps.d/n2.lock", frag.encode())]
    deps = [bootstrap.resolve(d, "linux-x86_64") for d in bootstrap.load_lock(files)["deps"]]
    with pytest.raises(SystemExit, match=r"m: native python3 names \{dep:py\}, which is not in its after"):
        bootstrap.recipe_hashes(deps, "linux-x86_64", tmp_path)
    deps[1]["after"] = ["py"]
    h1 = bootstrap.recipe_hashes(deps, "linux-x86_64", tmp_path)["m"]
    deps[0]["version"] = "2"
    assert bootstrap.recipe_hashes(deps, "linux-x86_64", tmp_path)["m"] != h1


def test_the_patch_applied_is_the_bytes_whose_hash_was_checked(tmp_path, monkeypatch):
    """A file changed between the check and the apply cannot reach the build."""
    m = MesonFixture(tmp_path, monkeypatch)
    real = bootstrap.verify_patch

    def then_change(name, p, root):
        data = real(name, p, root)
        (root / p["path"]).write_text(PATCH.replace("hello, patched", "something else"))
        return data

    monkeypatch.setattr(bootstrap, "verify_patch", then_change)
    tree = m.build()
    assert (tree / "share" / "hello.txt").read_text() == "hello, patched\n"


def test_without_a_meson_the_lock_lends_the_kind_is_refused_by_name(tmp_path, monkeypatch):
    m = MesonFixture(tmp_path, monkeypatch)
    (m.tools / "meson").rename(m.host / "meson")  # the machine's own meson is not the lock's
    with pytest.raises(SystemExit, match=r"m is built with meson, which no package of the lock lends"):
        m.build()
    assert m.lines() == []


def test_a_patch_that_does_not_apply_stops_the_build_naming_it(tmp_path, monkeypatch):
    m = MesonFixture(tmp_path, monkeypatch)
    bad = PATCH.replace("-hello\n", "-goodbye\n")
    (m.root / "deps.d/n2/m/fix.patch").write_text(bad)
    m.dep["patches"] = [{"path": "deps.d/n2/m/fix.patch", "sha256": bootstrap.sha256_file(m.root / "deps.d/n2/m/fix.patch")}]
    with pytest.raises(SystemExit, match=r"m: the patch deps.d/n2/m/fix.patch does not apply"):
        m.build()
    assert m.lines() == []


def test_a_patch_changed_after_the_lock_was_read_is_refused_when_applied(tmp_path, monkeypatch):
    m = MesonFixture(tmp_path, monkeypatch)
    (m.root / "deps.d/n2/m/fix.patch").write_text(PATCH.replace("patched", "patched!"))
    with pytest.raises(SystemExit, match=r"m: the patch deps.d/n2/m/fix.patch has sha256 .*, the lock says"):
        m.build()
    assert m.lines() == []


# ------------------------------------------------------------------ an extra's packages (deps marked `extra`)

LLVM_EXTRA_LOCK = """schema = 1
[system.linux-x86_64]
apt = ["clang-20"]
apt_extras = { cpu-vulkan = ["llvm-20-dev"] }

[[dep]]
name = "tool"
version = "1"
kind = "archive"
prefix_path = false
"""

MESA = """
[[dep]]
name = "mesa"
version = "25.3.6"
kind = "archive"
platforms = ["linux-x86_64"]
extra = "cpu-vulkan"
after = ["tool"]
env = { PALLADION_LAVAPIPE_ICD = "{prefix}/share/vulkan/icd.d/lvp_icd.x86_64.json" }
"""


class WithPackages(Bootstrapped):
    """Bootstrapped, with a recipe kind that builds for real into the scratch tree (a file naming
    the package), recording each build in order beside the apt commands."""

    def __init__(self, tmp_path, monkeypatch, capsys, lock, offered=True, **kw):
        super().__init__(tmp_path, monkeypatch, capsys, lock=lock, **kw)
        if offered:
            self.apt.offered.add("llvm-20-dev")
        self.built = []
        self.events = []
        apt_run = self.apt.run

        def recorded_apt(cmd, **k):
            if "install" in cmd:
                self.events.append(("apt", cmd[-1]))
            apt_run(cmd, **k)

        self.apt.run = recorded_apt

        self.lent = {}
        self.environ = {}

        def kind(ctx, dep, prefix, work):
            self.environ[dep["name"]] = dict(os.environ)
            self.built.append(dep["name"])
            self.events.append(("build", dep["name"]))
            self.lent[dep["name"]] = ctx.lent_bins(dep)
            tree = work / "tree"
            (tree / "share").mkdir(parents=True)
            (tree / "bin").mkdir()
            (tree / "share" / "what").write_text(dep["name"])
            return tree

        monkeypatch.setitem(bootstrap.RECIPES, "archive", kind)
        monkeypatch.setattr(bootstrap, "ROOT", self.root)

    def pkg(self, name):
        snap = bootstrap.lock_bytes(self.root)
        deps = [d for d in (bootstrap.resolve(x, "linux-x86_64") for x in bootstrap.load_lock(snap)["deps"]) if d]
        h = bootstrap.recipe_hashes(deps, "linux-x86_64", self.root)
        d = next(d for d in deps if d["name"] == name)
        return self.dest.parent / "pkgs" / f"{name}-{d['version']}-{h[name]}"


def view_files(dest):
    return {p.relative_to(dest).as_posix(): (os.readlink(p) if p.is_symlink() else p.read_text())
            for p in sorted(dest.rglob("*")) if p.is_symlink() or p.is_file()}


def test_without_the_flag_the_view_differs_from_todays_only_by_the_exported_path(tmp_path, monkeypatch, capsys):
    """Today's view is the one the same lock without the extra's packages gives (what today's
    bootstrap, which knows no `extra`, publishes for it)."""
    today = WithPackages(tmp_path / "today", monkeypatch, capsys, LLVM_EXTRA_LOCK)
    today()
    b = WithPackages(tmp_path / "extra", monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA)
    rc, out = b()
    assert rc == 0 and b.built == ["tool"] and not b.pkg("mesa").exists()
    assert not any("llvm-20-dev" in c for c in b.apt.ran) and "mesa" not in out
    t, e = view_files(today.dest), view_files(b.dest)
    # the paths of the two fixtures' install roots differ; the shared package's path is the same pkgs/ entry
    t = {k: v.replace(str(today.dest.parent.parent.parent), "<deps>") for k, v in t.items()}
    e = {k: v.replace(str(b.dest.parent.parent.parent), "<deps>") for k, v in e.items()}
    t = {k: v.replace(today.dest.name, "<hash>") for k, v in t.items()}
    e = {k: v.replace(b.dest.name, "<hash>") for k, v in e.items()}
    assert set(t) == set(e) == {"env.sh", "env.cmake", "manifest.json"}
    assert e["env.cmake"] == t["env.cmake"]
    strip = lambda m: {**json.loads(m), "created": None}  # noqa: E731
    assert strip(e["manifest.json"]) == strip(t["manifest.json"])
    added = [ln for ln in e["env.sh"].splitlines() if ln not in t["env.sh"].splitlines()]
    assert [ln for ln in t["env.sh"].splitlines() if ln not in e["env.sh"].splitlines()] == []
    icd = b.pkg("mesa") / "share/vulkan/icd.d/lvp_icd.x86_64.json"
    assert added == [f"export PALLADION_LAVAPIPE_ICD='{str(icd).replace(str(b.dest.parent.parent.parent), '<deps>')}'"]


def test_the_flag_ensures_the_apt_package_and_then_builds_the_extras_packages(tmp_path, monkeypatch, capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA)
    rc, _ = b()
    view = view_files(b.dest)
    rc, out = b("--extra", "cpu-vulkan")
    assert rc == 0 and b.built == ["tool", "mesa"]
    assert b.events.index(("apt", "llvm-20-dev")) < b.events.index(("build", "mesa"))
    assert (b.pkg("mesa") / "share/what").read_text() == "mesa" and (b.pkg("mesa") / "recipe.json").is_file()
    assert view_files(b.dest) == view  # the published view is never rewritten
    assert f"extra cpu-vulkan: mesa 25.3.6 (archive) {b.pkg('mesa').name.rsplit('-', 1)[1]}" in out
    rc, out = b("--extra", "cpu-vulkan")  # a second run builds nothing
    assert rc == 0 and b.built == ["tool", "mesa"] and "extra cpu-vulkan: mesa 25.3.6" in out


def test_the_flag_on_a_first_bootstrap_gets_the_extras_apt_package_first(tmp_path, monkeypatch, capsys):
    """An extra that builds packages ensures its apt packages before anything is built."""
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA)
    rc, out = b("--extra", "cpu-vulkan")
    assert rc == 0 and b.events == [("apt", "llvm-20-dev"), ("apt", "clang-20"), ("build", "tool"), ("build", "mesa")]
    assert out.index("(published)") < out.index("extra cpu-vulkan: mesa")


def test_the_flag_on_a_host_lacking_the_apt_package_fails_by_name_before_building_the_extra(tmp_path, monkeypatch,
                                                                                            capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA, installed={"clang-20"}, sudo=False)
    b()
    with pytest.raises(SystemExit, match=r"the extra cpu-vulkan needs llvm-20-dev.*passwordless sudo"):
        b("--extra", "cpu-vulkan")
    assert b.built == ["tool"] and not b.pkg("mesa").exists() and b.dest.is_dir()


def test_require_extra_fails_by_name_while_the_extras_package_is_not_built(tmp_path, monkeypatch, capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA, installed={"clang-20", "llvm-20-dev"})
    b()
    monkeypatch.setenv("PALLADION_GATE_MACHINE", "palladion-cpu")
    with pytest.raises(SystemExit, match=r"the extra 'cpu-vulkan' is not installed on palladion-cpu: the package "
                                         r"mesa 25\.3\.6 \(not built\) missing; run `tools/on palladion-cpu "
                                         r"tools/bootstrap --extra cpu-vulkan`"):
        b("--require-extra", "cpu-vulkan")
    b("--extra", "cpu-vulkan")
    rc, out = b("--require-extra", "cpu-vulkan")
    assert rc == 0 and out.splitlines() == [
        "extra cpu-vulkan: apt:llvm-20-dev 1.0",
        f"extra cpu-vulkan: mesa 25.3.6 (archive) {b.pkg('mesa').name.rsplit('-', 1)[1]}"]
    assert b.built == ["tool", "mesa"]  # the check built nothing


def test_dry_run_lists_the_extras_packages_only_with_the_flag(tmp_path, monkeypatch, capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA)
    rc, out = b("--dry-run")
    assert rc == 0 and "mesa" not in out and "tool" in out
    rc, out = b("--dry-run", "--extra", "cpu-vulkan")
    assert rc == 0 and "mesa" in out and "build" in out and not b.built


@pytest.mark.parametrize("extra, message", [
    (MESA.replace('extra = "cpu-vulkan"', 'extra = "lavapipe"'),
     r"mesa: extra 'lavapipe' is not an extra of linux-x86_64 \(the lock defines: cpu-vulkan\)"),
    (MESA + '[[dep]]\nname = "late"\nversion = "1"\nkind = "archive"\nafter = ["mesa"]\n',
     r"late builds against mesa, a package of the extra cpu-vulkan, and is not one itself"),
    (MESA.replace("after = [", 'bin = ["bin/x"]\nafter = ['),
     r"mesa: a package of an extra lends the view only its env, not bin"),
    (MESA.replace("env = {", 'env_prepend = { LD_LIBRARY_PATH = "{prefix}/lib" }\nenv = {'),
     r"mesa: a package of an extra lends the view only its env, not env_prepend"),
    (MESA.replace("PALLADION_LAVAPIPE_ICD", "SCCACHE_DIR") + '[[dep]]\nname = "s"\nversion = "1"\nkind = "archive"\n'
                                                            'env = { SCCACHE_DIR = "x" }\n',
     r"SCCACHE_DIR is set by both"),
    (MESA.replace("PALLADION_LAVAPIPE_ICD", "PATH"), r"mesa: PATH is the view's own"),
    (MESA.replace("PALLADION_LAVAPIPE_ICD", "PKG_CONFIG_PATH"), r"mesa: PKG_CONFIG_PATH is the view's own"),
    ('[[dep]]\nname = "sdk"\nversion = "1"\nkind = "archive"\nenv_prepend = { LD_LIBRARY_PATH = "{prefix}/lib" }\n'
     + MESA.replace("PALLADION_LAVAPIPE_ICD", "LD_LIBRARY_PATH"), r"mesa: LD_LIBRARY_PATH is the view's own"),
    (MESA.replace('"{prefix}/share', '"{dep:sdk}/share'), r"mesa: env PALLADION_LAVAPIPE_ICD names \{dep:sdk\}, which is "
                                                          r"not in its after"),
    (MESA.replace("PALLADION_LAVAPIPE_ICD", "PALLADION_DEPS"), r"mesa: PALLADION_DEPS is the view's own"),
    (MESA.replace("PALLADION_LAVAPIPE_ICD", "PALLADION_INSTALL"), r"mesa: PALLADION_INSTALL is the view's own"),
    (MESA.replace("after = [", 'args = ["-Dx={dep:other}/lib"]\nafter = ['),
     r"mesa: args names \{dep:other\}, which is not in its after"),
    (MESA + '[[dep]]\nname = "app"\nversion = "1"\nkind = "archive"\nafter = ["tool"]\n'
            'env = { APP_PLUGIN = "{dep:mesa}/lib" }\n',
     r"app: APP_PLUGIN names \{dep:mesa\}, a package of the extra cpu-vulkan, which the view does not hold"),
])
def test_an_extras_package_that_would_reach_the_base_install_is_refused_by_name(tmp_path, monkeypatch, capsys,
                                                                                 extra, message):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + extra)
    with pytest.raises(SystemExit, match=message):
        b()
    assert not b.dest.exists() and b.built == []


def test_gc_keeps_an_extras_package_a_live_checkout_names(tmp_path, monkeypatch, capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA, installed={"clang-20", "llvm-20-dev"})
    b("--extra", "cpu-vulkan")
    mesa, tool = b.pkg("mesa"), b.pkg("tool")
    monkeypatch.setattr(bootstrap, "live_roots", lambda: {b.root})
    monkeypatch.setattr(bootstrap, "lock_hash_at", lambda root: b.dest.name)
    b("--gc")
    assert mesa.is_dir() and tool.is_dir() and b.dest.is_dir()
    # a live checkout whose lock this bootstrap cannot read keeps every package: gc cannot tell what it needs
    other = tmp_path / "other"
    other.mkdir()
    (other / "deps.lock").write_text('[[dep]]\nname = "x"\nkind = "archive"\nnewkey = 1\n')
    monkeypatch.setattr(bootstrap, "live_roots", lambda: {other})
    monkeypatch.setattr(bootstrap, "lock_hash_at", lambda root: "0" * 16)
    _, out = b("--gc")
    assert mesa.is_dir() and tool.is_dir() and not b.dest.exists()
    monkeypatch.setattr(bootstrap, "live_roots", lambda: set())
    b("--gc")
    assert not mesa.exists() and not tool.exists()


def test_an_extra_that_builds_packages_is_refused_before_anything_is_built_on_a_cold_machine(tmp_path, monkeypatch,
                                                                                          capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA, installed={"clang-20"}, sudo=False)
    with pytest.raises(SystemExit, match=r"the extra cpu-vulkan needs llvm-20-dev.*passwordless sudo"):
        b("--extra", "cpu-vulkan")
    assert b.built == [] and not b.dest.exists() and not b.apt.ran


def test_an_extras_export_names_a_package_it_builds_against_where_it_will_be(tmp_path, monkeypatch, capsys):
    b = WithPackages(tmp_path, monkeypatch, capsys,
                     LLVM_EXTRA_LOCK + MESA.replace('"{prefix}/share/vulkan', '"{dep:tool}/share/vulkan'))
    b()
    sh = (b.dest / "env.sh").read_text()
    assert f"export PALLADION_LAVAPIPE_ICD='{b.pkg('tool')}/share/vulkan/icd.d/lvp_icd.x86_64.json'" in sh
    assert "{dep:" not in sh


def test_each_extras_packages_build_as_when_it_is_asked_for_alone(tmp_path, monkeypatch, capsys):
    """Asked for together, one extra's build tools are not lent to another's packages."""
    two = LLVM_EXTRA_LOCK.replace('apt_extras = { cpu-vulkan = ["llvm-20-dev"] }',
                                  'apt_extras = { cpu-vulkan = ["llvm-20-dev"], other = ["llvm-20-dev"] }')
    two += ('[[dep]]\nname = "xtool"\nversion = "1"\nkind = "archive"\nextra = "cpu-vulkan"\nprefix_path = false\n'
            '[[dep]]\nname = "ypkg"\nversion = "1"\nkind = "archive"\nextra = "other"\n')
    b = WithPackages(tmp_path / "together", monkeypatch, capsys, two, installed={"clang-20", "llvm-20-dev"})
    b("--extra", "cpu-vulkan", "--extra", "other")
    alone = WithPackages(tmp_path / "alone", monkeypatch, capsys, two, installed={"clang-20", "llvm-20-dev"})
    alone("--extra", "other")
    assert b.built == ["tool", "xtool", "ypkg"] and alone.built == ["tool", "ypkg"]
    assert [Path(x).parent.name for x in b.lent["ypkg"]] == [Path(x).parent.name for x in alone.lent["ypkg"]]
    assert not any("xtool" in x for x in b.lent["ypkg"])


def test_an_extras_build_environment_is_constructed_by_name(monkeypatch):
    """Nothing reaches an extra's build unless named: no variable of a sourced view, whatever it
    points at, and a fixed system PATH."""
    environ = {"HOME": "/h", "USER": "u", "LANG": "C.UTF-8", "LC_ALL": "C", "TMPDIR": "/t",
               "PALLADION_DEPS": "/d", "PALLADION_UV": "/d/linux-x86_64/tools/uv-1/uv",
               "UV_PYTHON_INSTALL_DIR": "/d/linux-x86_64/tools/python", "PALLADION_BUILD_LOAD": "32",
               "https_proxy": "http://proxy.invalid:3128",
               "PATH": "/d/linux-x86_64/0123456789abcdef/bin:/usr/bin", "LD_LIBRARY_PATH": "/x/lib",
               "PALLADION_INSTALL": "/d/linux-x86_64/0123456789abcdef", "VULKAN_SDK": "/x", "CFLAGS": "-I/x/include",
               "PYTHONPATH": "/wt/python", "CC": "gcc", "PKG_CONFIG_PATH": "/x/lib/pkgconfig"}
    env = bootstrap.extra_build_environ(environ, Path("/d"))
    assert env == {**{k: environ[k] for k in ("HOME", "USER", "LANG", "LC_ALL", "TMPDIR", "PALLADION_DEPS",
                                              "PALLADION_UV", "UV_PYTHON_INSTALL_DIR", "PALLADION_BUILD_LOAD",
                                              "https_proxy")},
                   "PATH": bootstrap.SYSTEM_PATH}
    # the root the run resolved, whether the caller left it unset (tools/bootstrap's default) or
    # tools/env exported it
    del environ["PALLADION_DEPS"]
    assert bootstrap.extra_build_environ(environ, Path("/d")) == env


def test_an_extra_no_source_offers_is_refused_before_anything_is_built(tmp_path, monkeypatch, capsys):
    """With passwordless sudo, but no apt source that offers the extra's package."""
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA, offered=False)
    with pytest.raises(SystemExit, match=r"no configured source offers llvm-20-dev"):
        b("--extra", "cpu-vulkan")
    assert b.built == [] and not b.dest.exists()


def test_no_program_a_build_runs_sees_a_sourced_install(tmp_path, monkeypatch, capsys):
    """Every recipe and every program it runs gets the environment without the view tools/env
    sourced on a warm machine, not only the recipes that ask Ctx.build_env."""
    b = WithPackages(tmp_path, monkeypatch, capsys, LLVM_EXTRA_LOCK + MESA)
    b()
    monkeypatch.setenv("PATH", f"{b.dest}/bin:{b.pkg('tool')}/bin:" + os.environ["PATH"])
    monkeypatch.setenv("PALLADION_INSTALL", str(b.dest))
    monkeypatch.setenv("VULKAN_SDK", str(b.pkg("tool")))
    b("--extra", "cpu-vulkan")
    seen = b.environ["mesa"]
    assert str(b.dest.parent) not in seen["PATH"] and "PALLADION_INSTALL" not in seen and "VULKAN_SDK" not in seen
    assert seen["PALLADION_DEPS"] == str(tmp_path / "deps")


def test_the_bootstraps_own_tools_reach_an_extras_build_and_nothing_unnamed_does(tmp_path, monkeypatch, capsys):
    """The wrapper's uv lives under <platform>/tools/, beside the views: it reaches the build. A
    variable a view exports (a flag naming a package's headers) and any other unnamed one do not."""
    lock = LLVM_EXTRA_LOCK.replace('prefix_path = false\n', 'prefix_path = false\nenv = { TOOL_FLAGS = "-I{prefix}/include" }\n')
    b = WithPackages(tmp_path, monkeypatch, capsys, lock + MESA)
    b()
    tools = b.dest.parent / "tools"
    monkeypatch.setenv("PALLADION_UV", str(tools / "uv-0.9.0" / "uv"))
    monkeypatch.setenv("UV_PYTHON_INSTALL_DIR", str(tools / "python"))
    monkeypatch.setenv("TOOL_FLAGS", f"-I{b.pkg('tool')}/include")
    monkeypatch.setenv("OTHER", "unnamed")
    b("--extra", "cpu-vulkan")
    seen = b.environ["mesa"]
    assert seen["PALLADION_UV"] == str(tools / "uv-0.9.0" / "uv") and seen["UV_PYTHON_INSTALL_DIR"] == str(tools / "python")
    assert "TOOL_FLAGS" not in seen and "OTHER" not in seen


# ------------------------------------------------------------------ what an extra's build subprocesses receive

PY_LOCK = """schema = 1
[system.linux-x86_64]
apt_extras = { cpu-vulkan = ["llvm-20-dev"] }

[[dep]]
name = "python"
version = "3.12.13"
kind = "python"
prefix_path = false

[[dep]]
name = "mesa-build-py"
version = "1"
platforms = ["linux-x86_64"]
extra = "cpu-vulkan"
kind = "venv"
python = "python"
packages = ["meson==1.12.1"]
prefix_path = false
"""

FAKE_UV = """#!/bin/sh
# records the environment it received, then acts as uv for the python and venv recipes
n=$(ls {log} | wc -l | tr -d ' ')
{{ echo "ARGS $*"; env | sort; }} > {log}/$n
case "$1 $2" in
  "python install") mkdir -p "$5/cpython-$6-fake/bin" && ln -s {python} "$5/cpython-$6-fake/bin/python3" ;;
  "venv --quiet") mkdir -p "$6/bin" && ln -s {python} "$6/bin/python3" ;;
esac
"""


def bootstrap_as_the_wrapper_runs_it(root, monkeypatch, capsys, environ, *argv):
    """main() for a checkout at `root` whose dependency root is root/deps, laid out as tools/bootstrap
    lays it out (the pinned uv under <platform>/tools/), with the process environment `environ`
    plus the wrapper's own variables; apt is not asked. Returns each uv call's arguments and
    environment, the run's root written as <root>."""
    base = root / "deps" / "linux-x86_64"
    uv = base / "tools" / "uv-0.9.5" / "uv"
    log = root / "uvlog"
    if not uv.exists():
        uv.parent.mkdir(parents=True)
        log.mkdir()
        uv.write_text(FAKE_UV.format(log=log, python=os.path.realpath(sys.executable)))
        uv.chmod(0o755)
        (root / "wt").mkdir()
        (root / "wt" / "deps.lock").write_text(PY_LOCK)
    snap = bootstrap.lock_bytes(root / "wt")
    for k in list(os.environ):
        monkeypatch.delenv(k)
    for k, v in {**environ, "PALLADION_DEPS": str(root / "deps"), "PALLADION_UV": str(uv),
                 "UV_PYTHON_INSTALL_DIR": str(base / "tools" / "python")}.items():
        monkeypatch.setenv(k, v)
    monkeypatch.setattr(bootstrap, "ROOT", root / "wt")
    monkeypatch.setattr(bootstrap, "env_tool", {"--platform": "linux-x86_64",
                                                "--lock-hash": bootstrap.lock_hash_of(snap)}.__getitem__)
    monkeypatch.setattr(bootstrap, "missing_prerequisites", lambda r: [])
    monkeypatch.setattr(bootstrap, "ensure_system", lambda ctx, system, dry: [])
    monkeypatch.setattr(bootstrap, "ensure_extras", lambda ctx, system, extras, dry: [])
    monkeypatch.setattr(bootstrap.sys, "argv", ["bootstrap.py", *argv])
    before = len(list(log.iterdir()))
    assert bootstrap.main() == 0
    capsys.readouterr()
    calls = []
    for f in sorted(log.iterdir(), key=lambda p: int(p.name))[before:]:
        text = re.sub(r"(\.build/[^/ ]+)\.[^/ ]+/", r"\1.<tmp>/", f.read_text().replace(str(root), "<root>"))
        args, *env = text.splitlines()
        calls.append((args, dict(line.split("=", 1) for line in env if "=" in line)))
    return calls


def test_an_extras_build_subprocesses_get_the_same_environment_cold_and_with_a_view_sourced(tmp_path, monkeypatch,
                                                                                           capsys):
    """The extra's venv recipe runs uv with the same environment on a cold machine and on one where
    tools/env sourced a published view (this checkout's, and another dependency root's), and the
    wrapper's own variables reach the base python recipe and the extra's venv recipe alike."""
    host = {"HOME": str(tmp_path / "home"), "USER": "u", "LANG": "C.UTF-8", "PATH": "/usr/bin:/bin"}
    cold = bootstrap_as_the_wrapper_runs_it(tmp_path / "cold", monkeypatch, capsys, host, "--extra", "cpu-vulkan")
    assert [a.split()[1:3] for a, _ in cold] == [["python", "install"], ["venv", "--quiet"], ["pip", "install"]]
    for _, env in cold:
        assert env["PALLADION_UV"] == "<root>/deps/linux-x86_64/tools/uv-0.9.5/uv"

    warm_root = tmp_path / "warm"
    bootstrap_as_the_wrapper_runs_it(warm_root, monkeypatch, capsys, host)  # the base install, then its view sourced
    view = next(p for p in (warm_root / "deps" / "linux-x86_64").iterdir() if (p / "env.sh").is_file())
    other = tmp_path / "elsewhere" / "deps" / "linux-x86_64"
    sourced = {**host,
               "PATH": f"{view}/bin:{other}/0123456789abcdef/bin:{other}/pkgs/venv-1-aa/bin:/usr/bin:/bin",
               "PALLADION_INSTALL": str(view), "PALLADION_ROOT": str(warm_root / "wt"),
               "VULKAN_SDK": f"{other}/pkgs/vulkan-sdk-1-bb", "LD_LIBRARY_PATH": f"{other}/pkgs/vulkan-sdk-1-bb/lib",
               "PYTHONPATH": str(warm_root / "wt" / "python"), "CFLAGS": f"-I{other}/pkgs/x-1-cc/include"}
    warm = bootstrap_as_the_wrapper_runs_it(warm_root, monkeypatch, capsys, sourced, "--extra", "cpu-vulkan")
    assert [a.split()[1:3] for a, _ in warm] == [["venv", "--quiet"], ["pip", "install"]]
    assert warm == cold[1:]
