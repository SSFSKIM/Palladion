"""tools/on: a sync refuses a checkout something still works in, and a machine that does
not answer is told apart (ssh's 255), with ssh and rsync replaced by the stand-ins."""

import json
import os
import resource
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
from conftest import REPO, run_group, write

FAKES = Path(__file__).resolve().parent / "fake_remote"


@pytest.fixture
def machine(checkout, tmp_path):
    """The checkout, synced once to a machine (this one, at a home of its own)."""
    home = tmp_path / "home"
    home.mkdir()
    write(checkout, "ci/hosts.toml", "")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION", "FAKE_"))}
    env.update(HOME=str(home), PATH=f"{FAKES}:{env['PATH']}", FAKE_REAL_RSYNC=shutil.which("rsync"))
    on = lambda *a: run_group([str(checkout / "tools/on"), *a], cwd=checkout, env=env, timeout=120)  # noqa: E731
    r = on("fakehost", "--no-sync", "true")  # tools/env there needs nothing for a bare `true`
    r = on("fakehost", "true")
    assert r.returncode == 0, r.stdout + r.stderr
    return checkout, home, env, on


def started_in(cwd: Path, exe: str = "sleep", name: str | None = None) -> subprocess.Popen:
    """A process with its working directory in `cwd`, under the command name `name`."""
    prog = shutil.which(exe)
    if name:
        copy = cwd.parent / name
        if sys.platform == "darwin":  # macOS kills a copied system binary: build a sleeper of that name
            src = cwd.parent / f"{name}.c"
            src.write_text("#include <stdlib.h>\n#include <unistd.h>\n"
                           "int main(int c, char **v) { sleep(c > 1 ? atoi(v[1]) : 60); return 0; }\n")
            subprocess.run(["cc", "-o", str(copy), str(src)], check=True, capture_output=True)
        else:
            shutil.copy(prog, copy)
        prog = str(copy)
    # not as a process of the gate run these tests may themselves run inside
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    return subprocess.Popen([prog, "60"], cwd=cwd, env=env)


def test_a_sync_into_a_checkout_with_a_process_in_it_is_refused_and_writes_nothing(machine):
    checkout, home, env, on = machine
    (home / "c1/wt/build").mkdir()
    p = started_in(home / "c1/wt/build")
    try:
        write(checkout, "new.txt", "x")
        r = on("fakehost", "true")
    finally:
        p.kill()
        p.wait()
    assert r.returncode == 1
    assert f"has processes working in it, so nothing was synced: {p.pid} sleep" in r.stderr, r.stderr
    assert "--no-sync" in r.stderr
    assert not (home / "c1/wt/new.txt").exists()
    assert (home / "c1/wt/.pld-sync-commit").read_text() == "worktree\n"  # the record is untouched


def test_a_daemon_left_running_is_named_as_possibly_shared_with_what_harms_nobody(machine):
    # Checkouts whose palladiond has the same bytes share one daemon (CLAUDE.md, Traps): the
    # refusal says stopping it ends every job on it, and offers waiting or --no-sync, never a stop.
    checkout, home, env, on = machine
    p = started_in(home / "c1/wt", name="palladiond")
    try:
        r = on("fakehost", "true")
    finally:
        p.kill()
        p.wait()
    assert r.returncode == 1
    note = r.stderr.split(f"{p.pid} palladiond (", 1)[1]
    assert note.startswith("a Palladion daemon, which may be another session's") and "shares one" in note, r.stderr
    assert "stopping it ends every job on it" in note and "wait for that" in note, r.stderr
    assert "Wait for them or end only those that are yours, or run beside them with --no-sync" in note, r.stderr
    assert "safe to stop" not in r.stderr and "daemon stop" not in r.stderr and f"kill {p.pid}" not in r.stderr, r.stderr


def test_a_daemon_note_offers_waiting_and_leaves_the_rest_to_its_caller():
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_lib

    note = on_lib.describe_procs([f"proc\t123\t{on_lib.DAEMON}\t\t\t"])  # the gate's refusal has no --no-sync
    assert "stopping it ends every job on it" in note and "wait for that" in note
    assert "--no-sync" not in note and "safe to stop" not in note


@pytest.mark.skipif(not os.path.isdir("/proc/self"), reason="a command name apart from the file is Linux's")
def test_a_daemon_that_reexecuted_itself_is_still_named_as_one(machine):
    checkout, home, env, on = machine
    shutil.copy(shutil.which("sleep"), home / "c1/palladiond")
    (home / "c1/exe").symlink_to(home / "c1/palladiond")  # as /proc/self/exe: its command name is "exe"
    p = subprocess.Popen([str(home / "c1/palladiond"), "60"], executable=str(home / "c1/exe"), cwd=home / "c1/wt",
                         env={k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")})
    try:
        r = on("fakehost", "true")
    finally:
        p.kill()
        p.wait()
    assert r.returncode == 1 and f"{p.pid} palladiond (a Palladion daemon, which may be" in r.stderr, r.stderr


def test_no_sync_runs_beside_them(machine):
    checkout, home, env, on = machine
    p = started_in(home / "c1/wt")
    try:
        r = on("fakehost", "--no-sync", "echo beside")
    finally:
        p.kill()
        p.wait()
    assert r.returncode == 0 and r.stdout.strip() == "beside", r.stderr


def test_a_sync_to_a_machine_that_does_not_answer_exits_as_ssh_does(machine, tmp_path):
    checkout, home, env, on = machine
    machines = tmp_path / "machines"
    machines.mkdir()
    (machines / "fakehost").symlink_to(home)
    (machines / "fakehost.down").touch()
    r = run_group([str(checkout / "tools/on"), "fakehost", "true"], cwd=checkout,
                  env={**env, "FAKE_MACHINES": str(machines)}, timeout=60)
    assert r.returncode == 255, r.stdout + r.stderr
    assert "Connection refused" in r.stderr



def test_an_ssh_killed_by_a_signal_exits_as_a_broken_connection(machine, tmp_path):
    """A gate run follows a node again after a connection that broke (255), whatever broke it: a
    client killed by its pid as much as a link that dropped."""
    checkout, home, env, on = machine
    stub = tmp_path / "killed/ssh"
    stub.parent.mkdir()
    stub.write_text("#!/bin/sh\nkill -9 $$\n")
    stub.chmod(0o755)
    r = run_group([str(checkout / "tools/on"), "fakehost", "--no-sync", "true"], cwd=checkout,
                  env={**env, "PATH": f"{stub.parent}:{env['PATH']}"}, timeout=60)
    assert r.returncode == 255, r.stdout + r.stderr


def test_a_sync_whose_ssh_is_killed_by_a_signal_exits_as_a_broken_connection(machine, tmp_path):
    """Every ssh a sync makes (its look at the checkout's processes first) reports a client killed by
    a signal as ssh's 255, so the gate tries the sync again rather than failing it."""
    checkout, home, env, on = machine
    stub = tmp_path / "killed/ssh"
    stub.parent.mkdir()
    stub.write_text("#!/bin/sh\nkill -9 $$\n")
    stub.chmod(0o755)
    r = run_group([str(checkout / "tools/on"), "fakehost", "true"], cwd=checkout,
                  env={**env, "PATH": f"{stub.parent}:{env['PATH']}"}, timeout=60)
    assert r.returncode == 255, r.stdout + r.stderr


def real_rsync_with(tmp_path, env, ssh_body, rsync_body=""):
    """PATH for a sync through the real rsync and ssh_relay, with this ssh stand-in in front of the
    fake one (which runs the far side here), and these lines before each rsync started (both sides')."""
    stub = tmp_path / "real"
    stub.mkdir(exist_ok=True)
    real = shutil.which("rsync", path=env["PATH"].split(":", 1)[1])
    (stub / "rsync").unlink(missing_ok=True)
    if rsync_body:
        (stub / "rsync").write_text(f"#!/bin/sh\n{rsync_body}\nexec {shlex.quote(real)} \"$@\"\n")
        (stub / "rsync").chmod(0o755)
    else:
        (stub / "rsync").symlink_to(real)
    (stub / "ssh").write_text(f"#!/bin/sh\n{ssh_body}\nexec {shlex.quote(str(FAKES / 'ssh'))} \"$@\"\n")
    (stub / "ssh").chmod(0o755)
    return {**env, "PATH": f"{stub}:{env['PATH']}"}


@pytest.mark.parametrize("session", ["at-256", "low-hard-limit", "already-higher", "raise-refused"])
@pytest.mark.parametrize("shell", ["bash", "zsh"])  # the login shells of the Linux machines and the mini
def test_a_syncs_far_rsync_has_its_open_file_limit_raised_and_syncs_where_it_cannot_be(machine, tmp_path, shell,
                                                                                       session):
    """An ssh session on macOS starts at a soft limit of 256 open files, which openrsync's receiver ran
    out of on a large --link-dest delta ("Too many open files"). The far rsync runs at 32768, or as high
    as the machine's hard limit allows, or higher where it already was; where the shell refuses to
    change it, even one that stops at its first failing command, the sync still goes."""
    if not shutil.which(shell):
        pytest.skip(f"no {shell} on this machine")
    hard = resource.getrlimit(resource.RLIMIT_NOFILE)[1]
    if session == "already-higher" and 0 <= hard < 40000:
        pytest.skip("this machine's hard limit is below 40000")
    checkout, home, env, on = machine
    refuse = tmp_path / "refuse"  # read first by the far shell: bash as $BASH_ENV, zsh in $ZDOTDIR
    refuse.mkdir()
    (refuse / ".zshenv").write_text("set -e\nulimit() { return 1; }\n")
    q = lambda p: shlex.quote(str(p))  # noqa: E731
    start = {"at-256": "ulimit -Sn 256", "low-hard-limit": "ulimit -Sn 256; ulimit -Hn 1024",
             "already-higher": "ulimit -Sn 40000",
             "raise-refused": f"ulimit -Sn 256; export BASH_ENV={q(refuse / '.zshenv')} ZDOTDIR={q(refuse)}"}[session]
    want = {"at-256": hard if 0 <= hard < 32768 else 32768, "low-hard-limit": 1024, "already-higher": 40000,
            "raise-refused": 256}[session]
    seen = tmp_path / "limits"
    write(checkout, "fresh.txt", "x")
    r = run_group([str(checkout / "tools/on"), "fakehost", "true"], cwd=checkout, timeout=120,
                  env=real_rsync_with(tmp_path, env,
                                      f'case "$*" in *--server*) {start}; export FAKE_REMOTE_SHELL={shell};; esac',
                                      f'case "$*" in *--server*) ulimit -Sn >> {q(seen)};; esac'))
    assert r.returncode == 0 and (home / "c1/wt/fresh.txt").read_text() == "x", r.stdout + r.stderr
    assert seen.read_text().split() == [str(want)]


def test_a_syncs_copy_runs_through_the_relay_with_the_real_rsync(machine, tmp_path):
    checkout, home, env, on = machine
    write(checkout, "fresh.txt", "x")
    r = run_group([str(checkout / "tools/on"), "fakehost", "true"], cwd=checkout,
                  env=real_rsync_with(tmp_path, env, ":"), timeout=120)
    assert r.returncode == 0 and (home / "c1/wt/fresh.txt").read_text() == "x", r.stdout + r.stderr


def test_a_syncs_copy_whose_ssh_is_killed_exits_as_a_broken_connection_whatever_rsync_says(machine, tmp_path):
    """The reviewer's sixth reproduction: macOS's rsync reports an ssh killed under it as 16, which
    tools/on passed on as a copy's failure; ssh_relay records the broken link, and it exits 255."""
    checkout, home, env, on = machine
    write(checkout, "fresh.txt", "x")
    r = run_group([str(checkout / "tools/on"), "fakehost", "true"], cwd=checkout, timeout=120,
                  env=real_rsync_with(tmp_path, env, 'case "$*" in *--server*) kill -9 $$;; esac'))
    assert r.returncode == 255, r.stdout + r.stderr
    assert not (home / "c1/wt/fresh.txt").exists()


def test_a_copys_own_error_is_not_taken_for_a_broken_connection(machine, tmp_path):
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_lib
    checkout, home, env, on = machine
    real = real_rsync_with(tmp_path, env, ":")
    script = (f"import sys; sys.path.insert(0, {str(checkout / 'tools/lib')!r}); import on; "
              f"sys.exit(on.rsync(['-r', {str(tmp_path / 'missing')!r} + '/', 'fakehost:c1/elsewhere/']))")
    r = run_group([sys.executable, "-c", script], cwd=checkout, env=real, timeout=60)
    assert r.returncode not in (0, on_lib.SSH_LOST), r.stdout + r.stderr


def test_a_sync_stages_its_files_and_publishes_them_with_their_modes(machine):
    """Nothing lands in the checkout before the sync's last step; then the changed files, a mode
    changed alone (macOS's rsync links a file whose mode alone differs), and the files it no longer
    carries go."""
    checkout, home, env, on = machine
    write(checkout, "tool.sh", "echo hi\n")
    write(checkout, "old.txt", "x")
    assert on("fakehost", "true").returncode == 0
    keep = (home / "c1/wt/tools/gate").stat().st_ino
    (checkout / "tool.sh").chmod(0o755)
    (checkout / "old.txt").unlink()
    write(checkout, "new.txt", "y")
    r = on("fakehost", "true")
    assert r.returncode == 0, r.stdout + r.stderr
    assert (home / "c1/wt/tool.sh").stat().st_mode & 0o777 == 0o755 and (home / "c1/wt/new.txt").read_text() == "y"
    assert not (home / "c1/wt/old.txt").exists() and (home / "c1/wt/tools/gate").stat().st_ino == keep
    assert not list((home / "c1").glob(".stage.*")) and (home / "c1/wt/.pld-sync-commit").read_text() == "worktree\n"


def test_a_publish_whose_file_list_arrived_cut_short_changes_nothing(machine, tmp_path):
    """The reviewer's fifth finding of 0745ac0f4: the manifest step took whatever arrived before the
    connection's end as the whole list, and pruned the rest (tools/gate went)."""
    checkout, home, env, on = machine
    live, stage = home / "c1/wt", home / "c1/.stage.wt.cut"
    shutil.copytree(live, stage, symlinks=True)
    listing = b"644 tools/gate\n"
    r = subprocess.run([sys.executable, str(checkout / "tools/lib/on.py"), "--publish", str(live), str(stage),
                        str(len(listing) + 100), "worktree"], input=listing, capture_output=True, text=False)
    assert r.returncode == 6 and b"arrived cut short" in r.stderr, r.stderr
    assert (live / "tools/gate").exists() and not stage.exists()
    assert (live / ".pld-sync-commit").read_text() == "worktree\n"


def publish_as_a_gate_runs(checkout, home, env, value, generation, rid="20261214-000000-wt-abc-9", epoch=1):
    """A gate run's sync's last step, by hand: a stage of the checkout there with data.txt = value."""
    live = home / "c1/wt"
    stage = home / f"c1/.stage.wt.g{generation}"
    shutil.copytree(live, stage, symlinks=True)
    (stage / "data.txt").write_text(value)
    files = (live / ".pld-sync-manifest").read_text().splitlines() + ["data.txt"]
    listing = "".join(f"{(stage / f).lstat().st_mode & 0o7777:o} {f}\n" for f in sorted(set(files))).encode()
    return subprocess.run([sys.executable, str(stage / "tools/lib/on.py"), "--publish", str(live), str(stage),
                           str(len(listing)), "worktree", rid, str(epoch), str(generation)], input=listing,
                          capture_output=True, env={**env, "HOME": str(home)})


def test_an_older_syncs_publish_or_one_after_the_attempts_first_node_changes_nothing(machine):
    """The fifth review's first finding: two syncs of one attempt (a retry after a cut) published under
    the same attempt, so the first, arriving late, put its older files back under a running node."""
    checkout, home, env, on = machine
    st = home / ".local/share/palladion-gate/runs/20261214-000000-wt-abc-9/.attempts.json"
    assert publish_as_a_gate_runs(checkout, home, env, "newer\n", 2).returncode == 0
    late = publish_as_a_gate_runs(checkout, home, env, "older\n", 1)
    assert late.returncode == 5 and b"a later sync of gate run" in late.stderr, late.stderr
    assert (home / "c1/wt/data.txt").read_text() == "newer\n" and json.loads(st.read_text())["sync"] == 2
    st.write_text(json.dumps({**json.loads(st.read_text()), "seq": 1}))  # attempt 1 has started a node
    late = publish_as_a_gate_runs(checkout, home, env, "later\n", 3)
    assert late.returncode == 5 and b"has started a node here" in late.stderr, late.stderr
    assert (home / "c1/wt/data.txt").read_text() == "newer\n"


def test_a_publish_refuses_a_start_record_it_cannot_read(machine):
    """The fifth review's seventh finding: an unreadable start record read as a new one let an earlier
    attempt's publish replace the checkout and reset the record."""
    checkout, home, env, on = machine
    st = home / ".local/share/palladion-gate/runs/20261214-000000-wt-abc-9/.attempts.json"
    st.parent.mkdir(parents=True)
    for broken in ("not json", None):
        st.write_text("not json" if broken else json.dumps({"epoch": 2, "seq": 1, "token": "x", "cancelled": 1}))
        if broken is None:
            st.chmod(0o000)
        try:
            late = publish_as_a_gate_runs(checkout, home, env, "older\n", 5 if broken else 6)
        finally:
            st.chmod(0o644)
        assert late.returncode == 5 and b"cannot be read" in late.stderr, late.stderr
        assert not (home / "c1/wt/data.txt").exists()


def test_a_publish_cut_short_leaves_nothing_the_next_one_does_not_prune(machine, monkeypatch):
    """The fifth review's eighth finding: a publish ended between putting a new file in place and
    writing the file list left that file outside every list, so no later publish removed it."""
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_lib
    checkout, home, env, on = machine
    live = home / "c1/wt"
    rows = [[f"{(live / f).lstat().st_mode & 0o7777:o}", f] for f in (live / on_lib.MANIFEST).read_text().split()]
    stage = home / "c1/.stage.wt.cut"
    shutil.copytree(live, stage, symlinks=True)
    (stage / "old_only.py").write_text("x")
    real, seen = os.replace, []

    def replace(src, dst):
        seen.append(dst)
        if str(dst).endswith(on_lib.MANIFEST) and len([x for x in seen if str(x).endswith(on_lib.MANIFEST)]) == 2:
            raise KeyboardInterrupt  # a SIGHUP from a dropped ssh, just before the last list goes in
        return real(src, dst)
    monkeypatch.setattr(on_lib.os, "replace", replace)
    with pytest.raises(KeyboardInterrupt):
        on_lib.place(live, stage, rows + [["644", "old_only.py"]], "worktree")
    monkeypatch.setattr(on_lib.os, "replace", real)
    assert (live / "old_only.py").exists() and (live / ".pld-sync-commit").read_text() == "syncing\n"
    stage2 = home / "c1/.stage.wt.next"
    shutil.copytree(live, stage2, symlinks=True)
    on_lib.place(live, stage2, rows, "worktree")
    assert not (live / "old_only.py").exists() and (live / ".pld-sync-commit").read_text() == "worktree\n"


def test_a_publish_never_prunes_through_a_link_in_the_checkout(machine):
    """The closure check's first regression: a file list a cut-short publish left can name a path under
    a directory the checkout has as a link (pkg -> build); pruning it removed what lay past the link."""
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_lib
    checkout, home, env, on = machine
    live = home / "c1/wt"
    (live / "build").mkdir()
    (live / "build/data").write_text("a build's\n")
    (live / "pkg").symlink_to("build")
    rows = [[f"{(live / f).lstat().st_mode & 0o7777:o}", f] for f in (live / on_lib.MANIFEST).read_text().split()]
    (live / on_lib.MANIFEST).write_text((live / on_lib.MANIFEST).read_text() + "pkg/data\n")  # the journal
    stage = home / "c1/.stage.wt.next"
    shutil.copytree(live, stage, symlinks=True)
    on_lib.place(live, stage, rows, "worktree")
    assert (live / "build/data").read_text() == "a build's\n"
    assert "pkg/data" not in (live / on_lib.MANIFEST).read_text().split()


def test_a_publish_of_another_versions_arity_changes_nothing(machine):
    """The closure check's second regression: the earlier version's gate publish (a run id and an
    attempt, no generation) was taken as a by-hand sync's, and installed unfenced."""
    checkout, home, env, on = machine
    live = home / "c1/wt"
    stage = home / "c1/.stage.wt.old"
    shutil.copytree(live, stage, symlinks=True)
    (stage / "data.txt").write_text("unfenced\n")
    files = (live / ".pld-sync-manifest").read_text().splitlines() + ["data.txt"]
    listing = "".join(f"{(stage / f).lstat().st_mode & 0o7777:o} {f}\n" for f in sorted(set(files))).encode()
    r = subprocess.run([sys.executable, str(stage / "tools/lib/on.py"), "--publish", str(live), str(stage),
                        str(len(listing)), "worktree", "20261214-000000-wt-abc-9", "1"], input=listing,
                       capture_output=True, env={**env, "HOME": str(home)})
    assert r.returncode == 5 and b"another version of tools/on" in r.stderr, r.stderr
    assert not (live / "data.txt").exists() and not stage.exists()


def test_a_syncs_copy_keeps_its_connection_alive_as_the_gates_do(machine):
    checkout, home, env, on = machine
    assert on("fakehost", "true").returncode == 0
    copies = [x for x in (home / "rsync.log").read_text().splitlines() if "--files-from" in x]
    assert copies and "ServerAliveInterval=15" in copies[-1] and "ServerAliveCountMax=4" in copies[-1], copies[-1:]


def test_a_process_is_a_runs_own_only_by_its_run_id_or_a_daemons_socket_in_its_runtime_directory():
    import sys
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_mod
    rid, tag = "20261209-000000-wt-abc-1", on_mod.run_tag("20261209-000000-wt-abc-1")
    row = lambda name, run="", t="": f"proc\t1\t{name}\t/c1/wt\t{run}\t{t}"  # noqa: E731
    assert on_mod.own(row("sleep", rid), rid)  # its environment says so (Linux)
    assert not on_mod.own(row("palladiond", "20261209-000000-wt-other-2", tag), rid)  # it says another run
    assert on_mod.own(row("palladiond", "", tag), rid)  # macOS: a daemon in the run's directory
    assert not on_mod.own(row("tail", "", tag), rid)  # a command that only names the directory
    assert not on_mod.own(row("palladiond", "", on_mod.run_tag("other")), rid)
    assert not on_mod.own(row("palladiond", "", tag), "")


def test_a_gate_syncs_filter_agrees_with_own():
    import sys
    sys.path.insert(0, str(REPO / "tools/lib"))
    import on as on_mod
    rid = "20261209-000000-wt-abc-1"
    tag = on_mod.run_tag(rid)
    rows = [f"proc\t1\tsleep\t/c\t{rid}\t", "proc\t2\tsleep\t/c\t20261209-000000-wt-other-2\t",
            f"proc\t3\tpalladiond\t/c\t\t{tag}", f"proc\t4\ttail\t/c\t\t{tag}",
            f"proc\t5\tpalladiond\t/c\t\t{on_mod.run_tag('x')}", "proc\t6\tsleep\t/c\t\t", "scan-ok"]
    for run in (rid, ""):
        out = subprocess.run(["bash", "-c", on_mod.not_own_filter(run)], input="\n".join(rows) + "\n",
                             capture_output=True, text=True, check=True).stdout.splitlines()
        assert out == [r for r in rows if not (r.startswith("proc") and on_mod.own(r, run))], (run, out)


def test_a_commit_sync_records_the_full_sha_whatever_form_it_was_given_in(machine):
    # The gate takes a checkout as a commit's clean files only when `.pld-sync-commit` holds 40 hex
    # digits (gate.head_and_dirty); a short SHA once made two passing runs read "unknown", dirty.
    checkout, home, env, on = machine
    write(checkout, "a.txt", "a")
    subprocess.run(["git", "add", "-A"], cwd=checkout, check=True)
    subprocess.run(["git", "commit", "-q", "-m", "a"], cwd=checkout, check=True)
    full = subprocess.run(["git", "rev-parse", "HEAD"], cwd=checkout, check=True, capture_output=True,
                          text=True).stdout.strip()
    for given in (full[:9], "main"):
        r = on("fakehost", "--commit", given, "true")
        assert r.returncode == 0, r.stdout + r.stderr
        assert (home / "c1/wt/.pld-sync-commit").read_text() == full + "\n", given
    r = on("fakehost", "--commit", "no-such-rev", "true")
    assert r.returncode != 0 and "not a commit in this repository" in r.stderr, r.stderr
