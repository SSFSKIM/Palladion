"""tools/bootstrap's lock: one hash over deps.lock and its fragments, agreed by
tools/env and the bootstrap, and recipe hashes that move only with their inputs."""

import importlib.util
import subprocess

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
