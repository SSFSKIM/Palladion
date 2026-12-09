"""The gate's hold on a machine with an idle agent (gate.MachineHold), and the format it
shares with that agent (tools/l4agent/l4agent.py): two writers of one file format."""

import json
import os
import re
import subprocess
import sys
import time
from types import SimpleNamespace

import pytest
from conftest import REPO, write

sys.path.insert(0, str(REPO / "tools/lib"))
import gate  # noqa: E402
from test_gate_remote import remote, run  # noqa: F401  (the fixture)

sys.path.insert(0, str(REPO / "tools/l4agent"))
import l4agent  # noqa: E402

RUN_ID = "20261209-071500-c1_k0.h-aa32845-4242"  # a worktree name may carry `_` and `.`


def remote_sh(home, cmd):
    """hold_command as the machine runs it: under sh, at that machine's $HOME."""
    return subprocess.run(["sh", "-c", cmd], env={"HOME": str(home), "PATH": "/usr/bin:/bin"},
                          capture_output=True, text=True, check=True).stdout


def agent(tmp_path):
    return l4agent.Paths(home=str(tmp_path / "home"), state=str(tmp_path / "state"), proc=str(tmp_path / "proc"),
                         etc=str(tmp_path / "etc"))


def test_the_agent_reads_the_gates_hold_until_it_lapses_and_its_removal(tmp_path):
    paths = agent(tmp_path)
    paths.holds.mkdir(parents=True)
    (paths.holds / "someone-else.json").write_text(json.dumps({"until": 4e9, "reason": "by hand"}))
    name = gate.hold_name(RUN_ID)
    before = time.time()
    assert remote_sh(paths.home, gate.hold_command("~/locks/l4-holds", name, RUN_ID)).strip() == "hold-written"
    assert re.fullmatch(r"[0-9A-Za-z-]+", name)  # the agent's id rule (`hold release`)
    held = json.loads((paths.holds / f"{name}.json").read_text())
    assert set(held) == {"until", "reason", "by", "created"} and held["by"] == "gate"
    assert l4agent.load_hold(paths.holds / f"{name}.json", paths.max_hold_s)["until"] == held["until"]
    assert int(before) <= held["created"] <= time.time() and held["until"] == held["created"] + 25 * 60
    now = held["created"]  # the machine's own clock, which the agent reads `until` against
    ours = [h for h in l4agent.holds(paths, now) if h["id"] == name]
    assert ours and ours[0]["reason"] == "gate run " + RUN_ID
    l4agent.sweep_holds(paths, now + 25 * 60 - 1)
    assert {h["id"] for h in l4agent.holds(paths, now + 25 * 60 - 1)} == {"someone-else", name}
    assert [h["id"] for h in l4agent.holds(paths, now + 25 * 60)] == ["someone-else"]  # `until` is exclusive
    assert remote_sh(paths.home, gate.hold_command("~/locks/l4-holds", name, None)).strip() == "hold-removed"
    assert sorted(p.name for p in paths.holds.iterdir()) == ["someone-else.json"]  # only the run's own


def test_a_rewrite_renews_the_agents_ceiling(tmp_path):
    """The agent caps a hold at its file's mtime plus `max_hold_s`: each refresh renews it."""
    (tmp_path / "etc").mkdir()
    (tmp_path / "etc/config.json").write_text(json.dumps({"max_hold_s": 60}))
    paths = agent(tmp_path)
    paths.holds.mkdir(parents=True)
    cmd = gate.hold_command("~/locks/l4-holds", "r1", "r1")
    remote_sh(paths.home, cmd)
    f = paths.holds / "r1.json"
    os.utime(f, (time.time() - 120, time.time() - 120))  # written two minutes ago, never refreshed
    assert l4agent.holds(paths, time.time()) == []
    remote_sh(paths.home, cmd)
    assert [h["id"] for h in l4agent.holds(paths, time.time())] == ["r1"]


def test_a_half_written_hold_is_never_one_the_agents_sweep_meets(tmp_path):
    """The write goes to a name outside the agent's `*.json` glob, then is renamed."""
    paths = agent(tmp_path)
    paths.holds.mkdir(parents=True)
    cmd = gate.hold_command("~/locks/l4-holds", "r1", "r1")
    tmp = re.search(r'"\$d"/(\S+\.tmp)', cmd).group(1)
    assert not tmp.endswith(".json") and "mv -f" in cmd
    (paths.holds / tmp).write_text('{"until": ')
    l4agent.sweep_holds(paths, time.time())
    assert (paths.holds / tmp).exists() and l4agent.holds(paths, time.time()) == []


def test_a_machine_without_the_agents_directory_gets_nothing(tmp_path):
    home = tmp_path / "home"
    home.mkdir()
    assert remote_sh(home, gate.hold_command("~/locks/l4-holds", "r1", "r1")).strip() == "hold-absent"
    assert not (home / "locks").exists()
    said = []
    h = gate.MachineHold("~/locks/l4-holds", "r1", said.append, refresh=0.01)
    h.command("m")
    h.noted(SimpleNamespace(returncode=0, stdout="hold-absent\n", stderr=""))
    h.start()
    h.ssh_run = lambda *a, **k: pytest.fail("no ssh to a machine without the directory")
    h.remove()
    assert said == [] and h.thread is None


def until(cond, seconds=10):
    deadline = time.time() + seconds
    while not cond():
        assert time.time() < deadline, "timed out"
        time.sleep(0.01)


def test_a_failing_machine_is_said_once_and_never_fails_the_run(tmp_path):
    said, sent = [], []
    h = gate.MachineHold("~/locks/l4-holds", "r1", said.append, refresh=0.01)
    h.command("m")
    def ssh_run(cmd, timeout, keep=False):
        sent.append(cmd)
        if len(sent) == 2:
            raise OSError("ssh vanished")
        return SimpleNamespace(returncode=255, stdout="", stderr="ssh: connect: Connection timed out\n")
    h.ssh_run = ssh_run
    h.noted(SimpleNamespace(returncode=0, stdout="hold-written\n", stderr=""))
    h.start()
    try:
        until(lambda: len(sent) >= 4)
    finally:
        h.remove()
    assert len(said) == 1 and said[0].startswith(gate.HOLD_SAY + "not written on m (ssh: connect")
    assert "rm -f" in sent[-1]


def test_the_runs_end_kills_a_renewal_and_waits_briefly_for_the_removal(tmp_path, monkeypatch):
    """A machine that stops answering keeps the run's end waiting REMOVE_WAIT at most."""
    hang = tmp_path / "hang"
    hang.write_text("#!/bin/sh\nexec sleep 30\n")
    hang.chmod(0o755)
    monkeypatch.setattr(gate, "SSH", [str(hang)])
    monkeypatch.setattr(gate, "REMOVE_WAIT", 0.5)
    said = []
    h = gate.MachineHold("~/locks/l4-holds", "r1", said.append, refresh=0.01)
    h.command("m")
    h.written = h.contacted = True
    h.start()
    until(lambda: h.proc is not None)
    renewal = h.proc
    t0 = time.time()
    h.remove()
    assert time.time() - t0 < 3 and renewal.wait(timeout=5) is not None
    assert len(said) == 1 and "not removed on m" in said[0] and "lapses within 25 min" in said[0]


def test_one_machine_has_one_hold_dir(checkout):
    write(checkout, "ci/hosts.toml", '[host.a]\ndescription = "x"\nssh = "m"\nhold_dir = "~/h1"\n'
          '[host.b]\ndescription = "y"\nssh = "m"\nhold_dir = "~/h2"\n')
    with pytest.raises(gate.GateError, match="one machine with two hold_dir"):
        gate.load_config(checkout)


@pytest.mark.parametrize("bad", ["/abs/dir", "~/a b", "~/$(x)", 3, "~/../other", "~/a/../../b", "~/locks/", "~//x"])
def test_hold_dir_is_a_plain_directory_under_home(checkout, bad):
    write(checkout, "ci/hosts.toml", f'[host.h]\ndescription = "x"\nhold_dir = {json.dumps(bad)}\n')
    with pytest.raises(gate.GateError, match="hold_dir"):
        gate.load_config(checkout)


JOB = """
[[job]]
name = "x"
hosts = ["r"]
run = 'cat "$HOME"/locks/l4-holds/*.json > "$PALLADION_ARTIFACTS/hold.json"'
"""


def test_a_run_holds_the_machine_from_its_first_contact_and_lets_go(remote, tmp_path):  # noqa: F811
    checkout, home, env, _ = remote
    write(checkout, "ci/hosts.toml", (checkout / "ci/hosts.toml").read_text()
          .replace('ssh = "fakehost"', 'ssh = "fakehost"\nhold_dir = "~/locks/l4-holds"'))
    write(checkout, "ci/jobs.d/k0.toml", JOB)
    (home / "locks/l4-holds").mkdir(parents=True)
    r, status, rd = run(checkout, tmp_path, env, "x")
    assert status[("x", "r")][0] == "pass", r.stdout + r.stderr
    held = json.loads((rd / "r/x/artifacts/hold.json").read_text())
    assert held["by"] == "gate" and held["reason"].startswith("gate run ")
    first = (home / "ssh.log").read_text().splitlines()[0]
    assert "df -Pk" in first and "l4-holds" in first  # the preflight, before the sync, wrote it
    assert list((home / "locks/l4-holds").iterdir()) == []
    assert gate.HOLD_SAY not in r.stdout


FENCED = ("palladion-l4 is pausing: nothing used it for 20 minutes. Run your command again in a minute and it "
          "will be resumed. [palladion-l4-idle]\nConnection closed by 203.0.113.7 port 22\n")


class Contact:
    """A first contact's ssh calls as the machine answers them, on a fake clock."""

    def __init__(self, answers, on_demand=True):
        self.answers, self.now, self.said, self.calls, self.on_demand = list(answers), 0.0, [], 0, on_demand

    def run(self):
        self.calls += 1
        seconds, rc, err = self.answers.pop(0)
        self.now += seconds
        return SimpleNamespace(returncode=rc, stdout="ok\n" if rc == 0 else "", stderr=err)

    def __call__(self):
        return gate.first_contact("palladion-l4", "true", self.said.append, on_demand=self.on_demand, run=self.run,
                                  sleep=lambda s: setattr(self, "now", self.now + s), clock=lambda: self.now)


def test_first_contact_with_a_paused_machine_waits_out_the_resume():
    """The hook resumes it inside the one ssh call: no attempt bound below the hook's own."""
    assert gate.CONTACT_TIMEOUT > 1500
    c = Contact([(62, 0, "")])
    assert c().returncode == 0 and c.said == []


def test_first_contact_with_a_pausing_machine_is_tried_again_into_the_resume():
    c = Contact([(1, 255, FENCED), (1, 255, FENCED), (75, 0, "")])
    assert c().returncode == 0 and c.calls == 3
    assert len(c.said) == 2 and "Connection closed" in c.said[0] and "attempt 2 in 60 s" in c.said[0]


def test_first_contact_outlasts_the_fence_of_an_accepted_pause_still_online():
    """The agent keeps its fence 600 s after a pause the provider accepted, plus a tick."""
    c = Contact([(1, 255, FENCED)] * 11 + [(70, 0, "")])
    assert c().returncode == 0 and c.calls == 12


@pytest.mark.parametrize("err", ["palladion-l4: not connecting: the resumed machine failed its check (driver 580.82 != 570.172)\n"
                                 "kex_exchange_identification: Connection closed by remote host\nConnection closed by UNKNOWN port 65535\n",
                                 "Host key verification failed.\n", "user@palladion-l4: Permission denied (publickey).\n",
                                 "ensure-up: palladion-l4: no capacity in the region\n"])
def test_first_contact_takes_a_definite_refusal_at_once(err):
    c = Contact([(2, 255, err)])
    assert c().returncode == 255 and c.calls == 1 and c.said == []


def test_first_contact_with_a_machine_that_never_pauses_is_one_attempt():
    c = Contact([(1, 255, FENCED)], on_demand=False)
    assert c().returncode == 255 and c.calls == 1


def test_first_contact_with_a_resume_the_hook_gives_up_on_fails_with_its_reason():
    """A failure after a long wait is the hook's verdict: it is not tried again."""
    c = Contact([(1500, 255, "ensure-up: palladion-l4 did not come up: no capacity in the region\n")])
    r = c()
    assert r.returncode == 255 and c.calls == 1 and "no capacity" in r.stderr


def test_first_contact_stops_trying_after_its_window():
    c = Contact([(1, 255, FENCED)] * 40)  # up to about T+1000: an agent that died with its fence up
    assert c().returncode == 255 and gate.CONTACT_RETRY_S <= c.now < gate.CONTACT_RETRY_S + 62 and c.calls < 40
    bound = gate.CONTACT_RETRY_S + gate.CONTACT_FAST_S + gate.CONTACT_GAP_S + gate.CONTACT_TIMEOUT
    assert bound == 2760


def test_first_contact_with_a_resuming_machine_waits_for_its_admission():
    """Another caller is resuming it: this one waits on the hook's shared lock, then is admitted."""
    c = Contact([(40, 0, "")])
    assert c().returncode == 0 and c.calls == 1 and c.said == []


def test_a_stopped_run_makes_no_new_contact_attempt(monkeypatch):
    calls = []
    def run():
        calls.append(1)
        gate.stop_in_flight()  # the run is stopped while this attempt is refused
        return SimpleNamespace(returncode=255, stdout="", stderr=FENCED)
    monkeypatch.setattr(gate, "CONTACT_GAP_S", 5)
    try:
        t0 = time.time()
        r = gate.first_contact("palladion-l4", "true", lambda s: None, on_demand=True, run=run)
        assert r.returncode == 255 and calls == [1] and time.time() - t0 < 2
    finally:
        gate.STOPPING.clear()


def test_a_first_write_that_failed_on_a_reached_machine_is_tried_again(tmp_path):
    said, sent = [], []
    h = gate.MachineHold("~/locks/l4-holds", "r1", said.append, refresh=0.01)
    h.command("m")
    h.noted(SimpleNamespace(returncode=0, stdout="81 Use% /home\ninstall-ok\n", stderr="mv: cannot move: No space left\n"))
    def ssh_run(cmd, timeout, keep=False):
        sent.append(cmd)
        return SimpleNamespace(returncode=0, stdout="hold-removed\n" if keep else "hold-written\n", stderr="")
    h.ssh_run = ssh_run
    h.start()
    try:
        until(lambda: h.written)
    finally:
        h.remove()
    assert len(said) == 1 and "rm -f" in sent[-1]


def test_a_machine_never_reached_gets_no_hold_ssh_at_all():
    h = gate.MachineHold("~/locks/l4-holds", "r1", lambda s: None, refresh=0.01)
    h.command("m")
    h.noted(SimpleNamespace(returncode=255, stdout="", stderr="palladion-l4: not connecting: no capacity\n"))
    h.ssh_run = lambda *a, **k: pytest.fail("an ssh that could wake the machine")
    h.start()
    h.remove()
    assert h.thread is None


@pytest.mark.parametrize("err", ["ssh: connect to host 203.0.113.7 port 22: Operation timed out\n",
                                 "Connection timed out during banner exchange\n"])
def test_first_contact_retries_a_connection_that_went_unanswered(err):
    """The hook's probe passed just before the provider cut the machine: the next call resumes it."""
    c = Contact([(21, 255, err), (62, 0, "")])
    assert c().returncode == 0 and c.calls == 2
