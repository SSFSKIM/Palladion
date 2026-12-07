"""The drivers' failure paths (harness.py): a failing tool is named with its case and exit status,
and nothing it prints, and no exception's message, reaches the log (C1 FD2: the repository is
public, and a child's output can carry a machine's paths and account names)."""
import os
import stat
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE))
import harness  # noqa: E402
import judge_fixtures  # noqa: E402
import tier0_hashes  # noqa: E402

SECRET = '/Users/some one/private dir'  # an account name, and spaces that path redaction misses


def stub(path, body):
    path.write_text(f'#!{sys.executable}\n{body}\n')
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


def noisy(path, code):
    stub(path, 'import sys\n'
         f'print("reading", sys.argv[1:], "and \'{SECRET}/cache.bin\'")\n'
         f'sys.stderr.write("Traceback: cannot open {SECRET}/x.pdl (C:/Users/x/y.txt)\\n")\n'
         f'sys.exit({code})')


def no_leak(text, tmp_path):
    for leak in (str(tmp_path), 'some one', 'private', 'Users', os.path.expanduser('~'), '/tmp', 'Traceback'):
        assert leak not in text


def test_a_failing_tool_is_named_and_nothing_it_prints_is_forwarded(tmp_path, capsys):
    noisy(tmp_path / 'pld-exact', 3)
    with pytest.raises(SystemExit) as e:
        judge_fixtures.main(['--bin', str(tmp_path), '--fixtures', 'F-axis', '--frames', '0', '--scales', '1'])
    assert e.value.code == 2
    out, err = capsys.readouterr()
    assert err == 'judge_fixtures: pld-exact F-axis frame 0 scale 1 exited 3\n'
    no_leak(out + err, tmp_path)


def test_an_exception_is_reported_by_its_type_alone(tmp_path, capsys):
    with pytest.raises(SystemExit) as e:  # no tools in --bin: the first exec fails
        harness.guard('judge_fixtures', lambda: judge_fixtures.main(['--bin', str(tmp_path / SECRET.strip('/')),
                                                                     '--fixtures', 'F-axis', '--frames', '0']))
    assert e.value.code == 2
    out, err = capsys.readouterr()
    assert err == 'judge_fixtures: stopped by FileNotFoundError\n'
    no_leak(out + err, tmp_path)


def test_the_hash_driver_takes_the_same_path(tmp_path, capsys, monkeypatch):
    gen = tmp_path / 'generate.py'
    stub(gen, 'import sys\nsys.exit(0)')
    monkeypatch.setattr(tier0_hashes, 'GENERATOR', gen)
    noisy(tmp_path / 'pld-tier0', 4)
    with pytest.raises(SystemExit) as e:
        tier0_hashes.main(['--bin', str(tmp_path), '--out', str(tmp_path / 'h.tsv')])
    assert e.value.code == 2
    out, err = capsys.readouterr()
    assert err == 'tier0_hashes: pld-tier0 hashes exited 4\n'
    no_leak(out + err, tmp_path)
    noisy(gen, 1)  # and a generator that fails
    with pytest.raises(SystemExit):
        tier0_hashes.main(['--bin', str(tmp_path), '--out', str(tmp_path / 'h.tsv')])
    out, err = capsys.readouterr()
    assert err == 'tier0_hashes: generate.py exited 1\n'
    no_leak(out + err, tmp_path)


def test_the_host_comparison_prints_no_path(tmp_path, capsys):
    secret = tmp_path / 'some one' / 'private dir'
    secret.mkdir(parents=True)
    a, b = secret / 'mac.tsv', secret / 'l4.tsv'
    a.write_text('x\ty\n' * 3)
    b.write_text('x\ty\n' * 3)
    cases = [
        ([a, b], 3, 0, '', '3 hashes equal on both hosts\n'),
        ([a, secret / 'missing.tsv'], 3, 1, 'tier0_hashes: hash file 2 of 2 cannot be read\n', ''),
        ([a, b], 4, 1, 'tier0_hashes: 3 and 3 lines, expected 4\n', ''),
    ]
    for files, lines, code, want_err, want_out in cases:
        assert tier0_hashes.main(['--compare', str(files[0]), str(files[1]), '--lines', str(lines)]) == code
        out, err = capsys.readouterr()
        assert (out, err) == (want_out, want_err)
    b.write_text('x\ty\n' * 2 + 'x\tz\n')
    assert tier0_hashes.main(['--compare', str(a), str(b), '--lines', '3']) == 1
    out, err = capsys.readouterr()
    assert err == 'tier0_hashes: the hash files differ\n'
    no_leak(out + err, tmp_path)
