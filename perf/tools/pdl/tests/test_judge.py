"""judge_fixtures.py's failure path: a failing tool is named with its case, and nothing it
prints reaches the log with a machine's absolute paths (C1 FD2: the repository is public)."""
import importlib.util
import os
import stat
import sys
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location('judge_fixtures', Path(__file__).resolve().parents[1] / 'judge_fixtures.py')
judge = importlib.util.module_from_spec(spec)
spec.loader.exec_module(judge)


def stub(path, body):
    path.write_text(f'#!{sys.executable}\n{body}\n')
    path.chmod(path.stat().st_mode | stat.S_IXUSR)


def test_a_failing_child_is_named_without_paths(tmp_path, capsys):
    secret = tmp_path / 'home' / 'someone' / 'private'
    stub(tmp_path / 'pld-exact', 'import sys\n'
         f'print("reading", sys.argv[1], "and {secret}/cache.bin")\n'
         f'sys.stderr.write("error: cannot open {secret}/x.pdl (C:/Users/x/y.txt)\\n")\n'
         'sys.exit(3)')
    with pytest.raises(SystemExit) as e:
        judge.main(['--bin', str(tmp_path), '--fixtures', 'F-axis', '--frames', '0', '--scales', '1'])
    assert e.value.code == 2
    err = capsys.readouterr().err
    assert 'pld-exact F-axis frame 0 scale 1 exited 3' in err
    assert '.../x.pdl' in err and '.../cache.bin' in err and '.../F-axis.pdl' in err
    for leak in (str(tmp_path), 'someone', os.path.expanduser('~'), 'Users/x', '/tmp'):
        assert leak not in err


def test_scrub_keeps_relative_text():
    assert judge.scrub('F-axis frame 0: 3 codes at (1, 2), see build/x') == 'F-axis frame 0: 3 codes at (1, 2), see build/x'
    assert judge.scrub('open /a/b/c.f32: no') == 'open .../c.f32: no'
