"""tools/lib/gate_quiet.py: a shared machine's quiet schedule."""

import sys
from datetime import datetime, timezone

from conftest import REPO, write

sys.path.insert(0, str(REPO / "tools/lib"))
import gate_quiet  # noqa: E402


def at(s: str) -> datetime:
    return datetime.fromisoformat(s).replace(tzinfo=timezone.utc)


def test_lines_parse_and_a_line_that_does_not_is_named():
    ws, problems = gate_quiet.parse("""
        # the coordinator's file
        14:30Z 15:25Z other project's release gate lanes=host,vm
        2026-12-07T15:55Z 2026-12-07T17:25Z release window niced-ok   # trailing comment
        25:00Z 26:00Z out of range
        15:00Z
        10:00Z 10:00Z empty
        2026-12-07T18:00Z 2026-12-07T17:00Z backwards
    """)
    assert [(w.start, w.end, w.niced_ok) for w in ws] == [
        ((14 * 60 + 30) * 60, (15 * 60 + 25) * 60, False), (at("2026-12-07T15:55"), at("2026-12-07T17:25"), True)]
    assert len(problems) == 4 and all(p.startswith("line ") for p in problems)


def test_seconds_are_accepted_and_an_unplaced_line_stops_everything():
    ws, problems = gate_quiet.parse("2026-12-07T15:43:00Z 2026-12-07T16:33:30Z gate\n23:00:15Z 23:50Z x\n")
    assert problems == []
    assert ws[0].until(at("2026-12-07T16:33:29")) == at("2026-12-07T16:33:30")
    assert ws[1].until(at("2026-12-07T23:00:14")) is None and ws[1].until(at("2026-12-07T23:00:15")) is not None
    clock, said = Clock(at("2026-12-07T16:00")), []
    gate_quiet.wait(lambda: "2026-12-07T15:43:00Z 2026-12-07T16:33:30Z gate\n", clock.now, clock.sleep, 10,
                    said.append)
    assert said[0].startswith("quiet line in force until 2026-12-07T16:33:30Z,")
    for bad in ("2026-12-07T15:43Z-2026-12-07T16:33Z gate", "15:43Z to 16:33Z", "15:43Z"):
        try:
            gate_quiet.placed(f"# ok\n23:00Z 23:50Z fine\n{bad}\n")
        except gate_quiet.Unplaced as e:
            assert "line 3" in str(e) and bad in str(e)
        else:
            raise AssertionError(bad)


def test_a_daily_window_across_midnight_utc():
    [w], _ = gate_quiet.parse("23:30Z 01:00Z nightly")
    assert w.until(at("2026-12-07T23:45")) == at("2026-12-08T01:00")
    assert w.until(at("2026-12-08T00:30")) == at("2026-12-08T01:00")
    assert w.until(at("2026-12-08T01:00")) is None  # the end is not in the window
    assert w.until(at("2026-12-08T12:00")) is None
    [d], _ = gate_quiet.parse("09:00Z 10:00Z")
    assert d.until(at("2026-12-07T09:00")) == at("2026-12-07T10:00") and d.until(at("2026-12-07T08:59")) is None


def test_niced_ok_lets_only_a_job_at_nice_10_or_more_start():
    ws, _ = gate_quiet.parse("2026-12-07T15:00Z 2026-12-07T16:00Z gate niced-ok\n")
    now = at("2026-12-07T15:30")
    assert gate_quiet.blocking(ws, now, 10) is None
    assert gate_quiet.blocking(ws, now, 0) == (ws[0], at("2026-12-07T16:00"))  # a timed job waits
    ws, _ = gate_quiet.parse("2026-12-07T15:00Z 2026-12-07T16:00Z niced-ok\n15:00Z 15:45Z strict\n")
    assert gate_quiet.blocking(ws, now, 10)[0].text == "15:00Z 15:45Z strict"
    ws, _ = gate_quiet.parse("2026-12-07T15:00Z 2026-12-07T16:00Z not-niced-ok\n")
    assert gate_quiet.blocking(ws, now, 19) is not None


class Clock:
    def __init__(self, t):
        self.t = t

    def now(self):
        return self.t

    def sleep(self, s):
        self.t = datetime.fromtimestamp(self.t.timestamp() + s, timezone.utc)


def test_a_line_added_between_two_jobs_holds_the_second_until_it_ends():
    clock = Clock(at("2026-12-07T14:52"))
    files = iter(["",  # the first job starts
                  "2026-12-07T14:53Z 2026-12-07T15:25Z added mid-run\n"])  # the second waits
    text = {"v": ""}

    def read():
        text["v"] = next(files, text["v"])
        return text["v"]

    said = []
    gate_quiet.wait(read, clock.now, clock.sleep, 10, said.append)
    assert clock.now() == at("2026-12-07T14:52") and said == []
    clock.t = at("2026-12-07T14:54")
    gate_quiet.wait(read, clock.now, clock.sleep, 10, said.append)
    assert clock.now() >= at("2026-12-07T15:25")
    assert said == ["quiet line in force until 2026-12-07T15:25Z, waiting: "
                    "2026-12-07T14:53Z 2026-12-07T15:25Z added mid-run"]


def test_the_gate_reads_the_hosts_quiet_file_and_a_bad_line_fails_the_job(checkout, tmp_path):
    from test_gate import HOSTS, run
    quiet = tmp_path / "ci-quiet"
    quiet.write_text("2020-01-01T00:00Z 2020-01-01T01:00Z long over\nnot a line\n")
    write(checkout, "ci/hosts.toml", HOSTS.replace('description = "first"',
                                                   f'description = "first"\nquiet_file = "{quiet}"'))
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\n')
    r, status, rd = run(checkout, tmp_path, "x")
    assert status == {("x", "a"): "fail"}, r.stdout + r.stderr
    assert "line 2: 'not a line'" in (rd / "a/x/log.txt").read_text() + r.stdout


def test_niced_ok_inside_the_lanes_note_does_not_count():
    ws, _ = gate_quiet.parse("10:00Z 11:00Z release lanes=host,niced-ok\n10:00Z 11:00Z (lanes=host,niced-ok)\n"
                             "10:00Z 11:00Z niced-ok lanes=host\n10:00Z 11:00Z release (lanes=host, niced-ok)\n"
                             "10:00Z 11:00Z [lanes=vm, niced-ok] gate\n10:00Z 11:00Z (lanes=host) niced-ok\n"
                             "10:00Z 11:00Z niced-(lanes=host)ok\n")
    assert [w.niced_ok for w in ws] == [False, False, True, False, False, True, False]


def test_a_window_that_begins_while_a_job_waits_for_its_slot_holds_it(tmp_path, monkeypatch):
    import gate
    quiet = tmp_path / "ci-quiet"
    quiet.write_text("")
    now = datetime.now(timezone.utc)
    line = f"{now:%Y-%m-%dT00:00Z} {now.replace(year=now.year + 1):%Y-%m-%dT00:00Z} coordinator\n"
    taken, closed, said = [], [], []

    class Slot:
        def close(self):
            closed.append(1)

    def take_slot(slots):  # another run held the slot; the window began meanwhile
        if not taken:
            quiet.write_text(line)
        taken.append(1)
        return Slot()

    monkeypatch.setattr(gate, "take_slot", take_slot)
    monkeypatch.setattr(gate.time, "sleep", lambda s: quiet.write_text(""))  # the window ends
    gate.start_slot({"quiet_file": str(quiet), "nice": 10}, [], said.append)
    assert len(taken) == 2 and len(closed) == 1
    assert said and "coordinator" in said[0]


def test_a_quiet_file_that_cannot_be_read_fails_the_job(checkout, tmp_path):
    import os
    from test_gate import HOSTS, run
    quiet = tmp_path / "ci-quiet"
    quiet.write_text("")
    quiet.chmod(0)
    if os.access(quiet, os.R_OK):
        return  # running as root
    write(checkout, "ci/hosts.toml", HOSTS.replace('description = "first"',
                                                   f'description = "first"\nquiet_file = "{quiet}"'))
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\nrun = "true"\n')
    r, status, rd = run(checkout, tmp_path, "x")
    assert status == {("x", "a"): "fail"}, r.stdout + r.stderr


def test_a_job_with_a_timed_entry_keeps_its_other_entries_niced(checkout, tmp_path):
    import os
    from test_gate import HOSTS, run
    write(checkout, "ci/hosts.toml", HOSTS.replace('description = "first"', 'description = "first"\nnice = 10'))
    write(checkout, "ci/jobs.d/k0.toml", """
        [[job]]
        name = "mixed"
        hosts = ["a"]
        run = 'sh -c "ps -o nice= -p \\$\\$" > "$PALLADION_ARTIFACTS/untimed.txt"'
        [[job]]
        name = "mixed"
        hosts = ["a"]
        timed = true
        run = 'true'
    """)
    r, status, rd = run(checkout, tmp_path, "mixed")
    assert int((rd / "a/mixed/artifacts/untimed.txt").read_text()) == max(os.nice(0), 10), r.stdout + r.stderr
