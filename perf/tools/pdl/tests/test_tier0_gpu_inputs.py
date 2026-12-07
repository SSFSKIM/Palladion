"""pld-tier0-gpu's input failures (check and replay): the tool stops with status 2 and names the
input by position, never by path, since a job's output is public (C1 FD2). Inputs are read before a
device is made, so this runs on a host without a GPU."""
import os
import subprocess

import pytest

TOOL = os.environ['PLD_TIER0_GPU']  # set by ctest (perf/tools/pdl/CMakeLists.txt)
SECRET = 'some one/private dir'  # an account name, and a space


def run(*args):
    return subprocess.run([TOOL, *map(str, args)], capture_output=True, text=True, timeout=60)


@pytest.mark.parametrize('kind', ['missing', 'directory', 'malformed', 'symlink-loop'])
@pytest.mark.parametrize('cmd', ['check', 'replay'])
def test_a_bad_input_is_named_by_position_and_no_path_is_printed(tmp_path, kind, cmd):
    d = tmp_path / SECRET
    d.mkdir(parents=True)
    bad = d / 'W-scene.pdl'
    if kind == 'directory':
        bad.mkdir()
    elif kind == 'symlink-loop':  # stat fails with ELOOP: the error must still name no path
        bad.symlink_to(bad.name)
    elif kind == 'malformed':
        bad.write_bytes(b'PDL\0' + bytes(40))
    out = d / 'out'
    args = ['check', bad, '--out', out] if cmd == 'check' else ['replay', bad]
    r = run(*args)
    assert r.returncode == 2
    text = r.stdout + r.stderr
    assert 'input 1' in text
    for leak in (str(tmp_path), 'some one', 'private', 'W-scene', os.path.expanduser('~')):
        assert leak not in text
    assert not out.exists()
