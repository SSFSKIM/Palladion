"""Untimed CPU fixture. Fresh, seed and sparse supplier are separate FFV1 encodes."""
from hashlib import sha256
from functools import partial
import json
import os
from pathlib import Path
import resource
import shutil
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery as d
import history

BIN = Path(os.environ["PALLADION_INSTALL"]) / "bin"
PLAN = [set(), {0, 1, 10, 49, 90, 99}, set(range(1, 100, 2)), set(range(100))]
N = 20  # three full parts and a short tail


def frame(i, rgb, source):
    # Two domains, no colour conversion in the oracle. Vary alpha as well.
    def plane(uv):
        buf = bytearray()
        for y in range(10):
            row = bytearray()
            for x in range(10):
                j = 10*y+x
                marked = j in PLAN[i//6]
                edit = marked and source != 'seed' and (i % 6 != 0 or j % 2 == 0)
                k = i*37+j*23+edit*117
                pixel = bytes((k % 256, (k*3) % 256, (k*13) % 256, (k*7) % 256))
                if source == 'supplier' and not marked:
                    pixel = bytes(4)
                row += pixel * 192 if rgb else pixel[1:3] * 96 if uv else pixel[:1] * 192
            buf += row * (54 if uv else 108)
        return buf
    raw = plane(False)
    if not rgb:
        raw += plane(True)
    return raw


def encode(path, rgb, source):
    tags = ['-color_primaries', 'bt709', '-color_trc', 'iec61966-2-1']
    if not rgb:
        tags += ['-colorspace', 'bt709', '-color_range', 'tv', '-chroma_sample_location', 'center']
    command = [BIN/'ffmpeg', '-v', 'error', '-xerror', '-nostdin', '-n', '-filter_threads', '1',
               '-f', 'rawvideo', '-pix_fmt', 'rgba' if rgb else 'nv12', '-s', '1920x1080',
               '-framerate', '30', '-threads', '1', *tags, '-i', 'pipe:0', '-c:v', 'ffv1',
               '-threads', '1', '-level', '3', '-pix_fmt', 'bgra' if rgb else 'yuv420p',
               '-slices', '100', '-slicecrc', '1', '-g', '6', *tags, path]
    hashes = []
    with sp.Popen(command, stdin=sp.PIPE) as child:
        for i in range(N):
            raw = frame(i, rgb, source)
            hashes.append(sha256(raw).digest())
            child.stdin.write(raw)
        child.stdin.close()
        if child.wait():
            raise RuntimeError('fixture encode')
    return hashes


def audit(path, rgb, hashes):
    # Out-of-band audit only. No gate or production-run claims.
    fields = ('stream=extradata_hash,pix_fmt,width,height,r_frame_rate,time_base,color_space,'
              'color_range,color_primaries,color_transfer,chroma_location:packet=pts,flags,data_hash')
    obj = json.loads(sp.check_output([BIN/'ffprobe', '-v', 'error', '-threads', '1', '-show_entries',
                                      fields, '-show_data_hash', 'sha256', '-of', 'json', path]))
    packets = sha256()
    for i, p in enumerate(obj['packets']):
        packets.update(bytes.fromhex(p['data_hash'].removeprefix('SHA256:')))
        assert p['flags'].startswith('K') == (i % 6 == 0) and p['pts'] == (i*1000+15)//30
    assert packets.digest() == hashes
    stream, = obj['streams']
    assert stream['pix_fmt'] == ('bgra' if rgb else 'yuv420p') and stream['r_frame_rate'] == '30/1'
    return stream


def exercise(root, rgb):
    seed, supplier, fresh, dest = [root/(name+'.mkv') for name in ('seed','supplier','fresh','published')]
    before = encode(seed, rgb, 'seed')
    expected = encode(fresh, rgb, 'fresh')
    encode(supplier, rgb, 'supplier')
    prior = d.check(seed, rgb, before)
    truth = d.check(fresh, rgb, expected)

    def submit(source=seed, plan=PLAN, fault=None):
        with d.Reader(supplier, rgb) as stream:
            def patches():
                for i in range(N):
                    packet = stream.take(i)
                    slices = d.split(packet)
                    patch = {j:bytes(slices[j]) for j in PLAN[i//6]}
                    if fault == 'mask' and i == 7:
                        del patch[0]
                    if fault == 'swap' and i == 8:
                        patch[1], patch[10] = patch[10], patch[1]
                    if fault == 'short' and i == 9:
                        patch[0] = patch[0][:-1]
                    yield patch
                stream.finish()
            return d.publish(source, prior.identity, stream.profile, plan, patches(), expected, dest, rgb)

    if not rgb:
        for fault in ('wrong', 'mask', 'short', 'swap'):
            try:
                submit(fresh if fault == 'wrong' else seed, fault=fault)
            except ValueError as e:
                print('refused', fault, str(e), flush=True)
            else:
                raise AssertionError(fault)
            assert not dest.exists()
    result, work = submit()
    assert result.packets == truth.packets and result.profile == prior.profile == truth.profile
    assert audit(dest, rgb, result.packets) == audit(fresh, rgb, truth.packets) == audit(seed, rgb, prior.packets)
    print('rgba' if rgb else 'nv12', 'seed', seed.stat().st_size, 'supplier', supplier.stat().st_size,
          'fresh', fresh.stat().st_size, 'final', dest.stat().st_size, 'work', work,
          'verified', result.io, 'rss_kib', resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
          'child_max_kib', resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss, flush=True)


def tamper(root, seed, rgb, plan, config):
    """One retained byte, one deliberately skipped byte, one bad commitment."""
    damaged = root/'changed.mkv'
    shutil.copyfile(seed, damaged)
    with d.Reader(seed, rgb) as src:
        row = d.split(src.take(0))
        offsets = [src.pos+4+sum(map(len, row[:j])) for j in range(100)]

    def flip(at):
        with damaged.open('r+b') as f:
            f.seek(at)
            byte = f.read(1)[0]
            f.seek(at)
            f.write(bytes([byte^1]))

    def retrieve(**changes):
        with history.Histories(damaged, rgb, **(config | changes)) as f:
            for i in range(config['count']):
                f.pieces(i, plan[i//6])
            f.finish()

    def refused(reason, fn):
        try:
            fn()
        except ValueError as e:
            assert str(e) == reason, str(e)
        else:
            raise AssertionError(reason)

    skip = max(offsets[j] for j in plan[0])
    use = max(offsets[j] for j in range(100) if j not in plan[0])
    assert skip > 4096 and use > 4096
    flip(skip)
    retrieve(mode='exact')
    retrieve(mode='forward')
    with d.Reader(damaged, rgb) as strict:
        for i in range(config['count']):
            strict.take(i)
        assert strict.finish() != config['identity']
    refused('wrong commitment', lambda: retrieve(mode='pages', root=bytes(32)))
    flip(use)
    refused('history changed', lambda: retrieve(mode='pages'))
    print('skipped accepted (strict differs); bad root and retained mutation refused')


def real(root, rgb):
    fixture = Path('handoff')/('rgba' if rgb else 'nv12')
    seed, edit = fixture/'worker-seed.mkv', fixture/'worker-edit.mkv'
    plan = [set(p) for p in json.loads((fixture/'plan.json').read_text())]
    expected = [bytes.fromhex(h) for h in (fixture/'fresh.sha256').read_text().splitlines()]
    assert len(expected) == 18 and list(map(len, plan)) == [17, 18, 17]
    identity = bytes.fromhex('80f562099ba8ca21e4a03c61c4b381b71dfef5d4c425991ff920c802a387f30d'
                             if rgb else 'fc6ff5a4b1e96a6bf938f61e2ed6663602f216a8982adc009ec07ee38448364d')
    index = root/'index'
    anchor, cold = history.capture(seed, rgb, len(expected), index, identity)
    print('capture', cold, 'index', index.stat().st_size, 'root', anchor.hex(), flush=True)
    config = dict(index=index, count=len(expected), root=anchor, identity=identity)
    for mode in ('strict', 'forward', 'exact', 'pages'):
        reader = d.Reader if mode == 'strict' else partial(history.Histories, mode=mode, **config)
        replay(root/(mode+'.mkv'), seed, edit, rgb, identity, plan, expected, reader)
    tamper(root, seed, rgb, plan, config)
    # Is skipping worthwhile for unrelated masks on these same packet sizes?
    for name, marked in [('clean', set()), ('band', set(range(40, 57))),
                         ('dispersed', set(range(0, 100, 6))), ('dense', set(range(100)))]:
        with history.Histories(seed, rgb, mode='pages', **config) as f:
            for i in range(len(expected)):
                f.pieces(i, marked)
            f.finish()
            print('access only', name, f.io, flush=True)


def replay(dest, seed, edit, rgb, identity, plan, expected, reader):
    reference = sha256()
    with d.Reader(edit, rgb) as stream:
        def patches():
            for i in range(len(expected)):
                packet = stream.take(i)
                reference.update(sha256(packet).digest())
                pieces = d.split(packet)
                yield {j:bytes(pieces[j]) for j in plan[i//6]}
            stream.finish()
        result, work = d.publish(seed, identity, stream.profile, plan, patches(), expected, dest, rgb,
                                 reader=reader)
    assert reference.digest() == result.packets
    if dest.stem == 'pages' and '--serial' not in sys.argv:
        assert audit(dest, rgb, result.packets) == audit(edit, rgb, result.packets)
    print(edit.parent, dest.stem, 'supplier', stream.io, 'prior edit', edit.stat().st_size,
          'final', dest.stat().st_size, 'work', work, 'verified', result.io,
          'rss_kib', resource.getrusage(resource.RUSAGE_SELF).ru_maxrss, flush=True)


if __name__ == '__main__':
    if '--serial' in sys.argv:
        assert '--real' in sys.argv  # no subprocesses in this lane
    if '--tiles' in sys.argv:
        import tiles
        for layout in (False, True):
            tiles.compare(layout)
    if '--leases' in sys.argv:
        import ctypes as c
        d.lib.leases.argtypes = [d.num, d.num, c.POINTER(d.num)]
        for layout in (False, True):
            for padded in (False, True):
                counts = (d.num * 8)()
                d.call(d.lib.leases, layout, padded, counts)
                keys = 'size crossings packets after_send after_recv peak_frames peak_refs parked'.split()
                print('leases rgb', layout, 'padded', padded, dict(zip(keys, counts)), flush=True)
    for rgb in (False, True):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as root:
            (real if '--real' in sys.argv else exercise)(Path(root), rgb)
