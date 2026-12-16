"""The fixture generators, and the path generator -> pld-exact -> pld-compare end to end."""
import hashlib
import json
import math
import os
import random
import struct
import subprocess
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import detmath  # noqa: E402
import generate  # noqa: E402

# SHA-256 of each generated file; every host must produce them (C1 K5.a compares strip buffers
# across hosts). The first three equal S1's files (spike/s1 spikes/s1/data/, the bytes S1
# measured); F-coverage equals what S1's builder writes with its text line set in New Computer
# Modern Italic (generate.py).
PINNED = {
    'F-abut-white': 'afa9063c5f57e3084489702d8fc42a2cfbec550f441e2ce302c05c4982f1cc44',
    'F-abut-color': '3c17fb18824a8d572d6cd3f0586b14014aad54ad26f5b0670646a3aa07a2c411',
    'F-axis': '8f1d1156468909a90305703061865cd6d39c5782b168ffabcbcfbc0d193c79fd',
    'F-coverage': '22252b31772ecc8cf9e0a20d81b7a8eb64f0ada50b8e570c11f8c6b274867e3f',
}


@pytest.mark.parametrize('name', generate.NAMES)
def test_bytes_are_pinned(name):
    data, side = generate.build(name)
    assert hashlib.sha256(data).hexdigest() == PINNED[name]
    assert side['draws'] > 0


def test_detmath_within_one_ulp_of_libm():
    def ulps(a, b):
        ia, ib = (struct.unpack('<q', struct.pack('<d', v))[0] for v in (a, b))
        return abs(ia - ib)
    rng = random.Random(3)
    for _ in range(20000):
        x = rng.uniform(-40, 40)
        assert ulps(detmath.sin(x), math.sin(x)) <= 1
        assert ulps(detmath.cos(x), math.cos(x)) <= 1
        t = rng.uniform(-0.78, 0.78)
        assert ulps(detmath.tan(t), math.tan(t)) <= 2
    assert detmath.sin(0.0) == 0.0 and detmath.cos(0.0) == 1.0


def test_command_line(tmp_path):
    out = tmp_path / 'fx'
    subprocess.run([sys.executable, generate.__file__, '--out', str(out), 'F-axis'], check=True, capture_output=True)
    assert hashlib.sha256((out / 'F-axis.pdl').read_bytes()).hexdigest() == PINNED['F-axis']
    assert json.loads((out / 'F-axis.json').read_text())['name'] == 'F-axis'


# ---- end to end through the commands (ctest sets PLD_BIN to the build's bin directory) ------

BIN = os.environ.get('PLD_BIN')
needs_bin = pytest.mark.skipif(not BIN, reason='PLD_BIN not set (run through ctest)')


def run(*args, ok=(0,)):
    p = subprocess.run([os.path.join(BIN, args[0]), *map(str, args[1:])], capture_output=True, text=True)
    assert p.returncode in ok, p.stderr + p.stdout
    return p


@needs_bin
def test_bleed_measured_end_to_end(tmp_path):
    (tmp_path / 'F-abut-white.pdl').write_bytes(generate.build('F-abut-white')[0])
    run('pld-exact', tmp_path / 'F-abut-white.pdl', '--out', tmp_path / 'ref', '--frames', 2, '--coverage')
    ref = tmp_path / 'ref_f2_s1'
    W, H = 1920, 1080
    rgba = bytearray((ref.with_suffix('.f32')).read_bytes())
    # the reference against itself: identical, zero bleed
    r = json.loads(run('pld-compare', 'image', ref.with_suffix('.f32'), ref.with_suffix('.f32'), '--size', f'{W}x{H}',
                       '--interior', str(ref) + '.cov.f32', '--profile', 'f-abut-white').stdout)
    assert r['pass'] and r['psnr_db'] is None and r['bleed']['zero_bleed']
    assert r['bleed']['interior_pixels'] > 300000
    # a conflating candidate: an interior pixel darkened by 3 codes in every channel
    cov = struct.unpack(f'<{W * H}f', (tmp_path / 'ref_f2_s1.cov.f32').read_bytes())
    p = next(i for i in range(W * 270 + 480, W * H) if all(
        cov[i + dy * W + dx] >= 1 for dy in (-2, -1, 0, 1, 2) for dx in (-2, -1, 0, 1, 2)))
    for c in range(3):
        struct.pack_into('<f', rgba, (p * 4 + c) * 4, 252 / 255)
    cand = tmp_path / 'cand.f32'
    cand.write_bytes(rgba)
    r = json.loads(run('pld-compare', 'image', ref.with_suffix('.f32'), cand, '--size', f'{W}x{H}',
                       '--interior', str(ref) + '.cov.f32', '--profile', 'f-abut-white', ok=(1,)).stdout)
    assert not r['pass'] and r['bleed']['bleed_code'] == [3, 3, 3] and r['max_abs_code'] == 3


@needs_bin
def test_coverage_measured_end_to_end(tmp_path):
    (tmp_path / 'F-coverage.pdl').write_bytes(generate.build('F-coverage')[0])
    run('pld-exact', tmp_path / 'F-coverage.pdl', '--out', tmp_path / 'c', '--frames', 1, '--coverage')
    W, H = 1920, 1080
    j = json.loads((tmp_path / 'c_f1_s1.json').read_text())
    assert j['coverage']['pixels_touched_by_several_draws'] == 0  # items are isolated
    cov = (tmp_path / 'c_f1_s1.cov.f32')
    # white on black: the exact render's red channel is the coverage
    r = json.loads(run('pld-compare', 'coverage', cov, tmp_path / 'c_f1_s1.f32', '--size', f'{W}x{H}',
                       '--profile', 'f-coverage').stdout)
    assert r['pass'] and r['max'] < 1e-6 and r['edge_pixels'] > 5000
    # a candidate whose edges are all 0.2 too dark fails the registered bar
    vals = struct.unpack(f'<{W * H}f', cov.read_bytes())
    bad = struct.pack(f'<{W * H}f', *(v - 0.2 if 0 < v < 1 else v for v in vals))
    (tmp_path / 'bad.f32').write_bytes(bad)
    r = json.loads(run('pld-compare', 'coverage', cov, tmp_path / 'bad.f32', '--size', f'{W}x{H}', '--format', 'r32f',
                       '--profile', 'f-coverage', ok=(1,)).stdout)
    assert not r['pass'] and abs(r['max'] - 0.2) < 1e-6


@needs_bin
def test_dir_mode_and_png(tmp_path):
    (tmp_path / 'F-axis.pdl').write_bytes(generate.build('F-axis')[0])
    a, b = tmp_path / 'a', tmp_path / 'b'
    a.mkdir()
    b.mkdir()
    run('pld-exact', tmp_path / 'F-axis.pdl', '--out', a / 'x', '--frames', '0-1', '--crop', 0, 0, 640, 360)
    for f in a.iterdir():
        if f.suffix != '.png':
            f.unlink()
        else:
            (b / f.name).write_bytes(f.read_bytes())
    r = json.loads(run('pld-compare', 'dir', a, b, '--profile', 'within-1').stdout)
    assert r['pass'] and len(r['files']) == 2
    (b / 'extra.png').write_bytes((b / 'x_f0_s1.png').read_bytes())
    r = json.loads(run('pld-compare', 'dir', a, b, '--profile', 'within-1', ok=(1,)).stdout)
    assert not r['pass'] and r['only_in_one']


@needs_bin
def test_yuv_quality_is_diagnostic_only(tmp_path):
    src = tmp_path / 'source.nv12'
    dec = tmp_path / 'decoded.nv12'
    src.write_bytes(bytes([16, 32, 44, 128, 128, 129]) * 2)
    dec.write_bytes(bytes([16, 34, 44, 128, 128, 129, 16, 30, 44, 128, 128, 129]))
    for candidate, code in ((src, 0), (dec, 1)):
        cmd = ('pld-compare', 'yuv', src, candidate, '--size', '2x2', '--pix-fmt', 'nv12', '--profile', 'lossless')
        plain = run(*cmd, ok=(code,))
        if candidate == src:  # Pre-option CLI bytes; identical planes avoid platform libm rounding.
            assert hashlib.sha256(plain.stdout.encode()).hexdigest() == (
                '190c725ee3b70a7b7f73f8d97f3d58d400663c47b0c2baf717e3b1485ef19cd3')
        report = json.loads(run(*cmd, '--quality-detail', ok=(code,)).stdout)
        first, second = [f.pop('quality') for f in report['frames']]
        assert report == json.loads(plain.stdout)
        assert first['source_held'] is None and first['residual_delta_rms'] == [None] * 3
        assert second['source_held'] is True
        assert second['residual_delta_rms'] == [2 if candidate == dec else 0, 0, 0]


@needs_bin
def test_options_a_mode_would_ignore_are_refused(tmp_path):
    a = tmp_path / 'a.u32'
    a.write_bytes(bytes(16))
    run('pld-compare', 'entity', a, a, '--size', '2x2', '--profile', 'within-1', ok=(2,))
    run('pld-compare', 'dir', tmp_path, tmp_path, '--entity', a, a, ok=(2,))
    run('pld-compare', 'image', a, a, '--size', '2x2', '--max-fraction', '0', ok=(2,))
    r = json.loads(run('pld-compare', 'entity', a, a, '--size', '2x2', '--max-fraction', '0').stdout)
    assert r['pass'] and r['differing'] == 0
