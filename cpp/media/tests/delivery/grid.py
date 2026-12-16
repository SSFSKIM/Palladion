"""Fresh FFV1 controls and reuse of already published edits. No render or timing."""
import ctypes as c
from hashlib import sha256
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery as d

d.lib.grid.argtypes = [c.c_char_p, *([d.num]*6), d.ptr, c.POINTER(d.num)]
d.lib.prove_single.argtypes = [d.ptr, c.c_char_p]


def encode(root, scale, rgb, slices, gop, version, n):
    path = root/f'fresh-{version}.mkv'
    assert not path.exists()
    chain = scale == 1 and slices >= 100 and gop == 6
    raw = c.create_string_buffer(n*32) if chain else None
    info = (d.num * (4+n))()
    rc = d.lib.grid(os.fsencode(path), scale, rgb, slices, gop, version, n, raw, info)
    if rc in (-1, -3) and slices >= 225:
        print('refused', rgb, slices, 'stage', rc, 'libav error', info[2], flush=True)
        return None
    if rc in (-1, -2):
        print('profile refused', scale, rgb, slices, gop, rc, 'plane,row', info[2:4], flush=True)
        assert slices in (64, 256)  # diagnostic only, not admitted to a join
        return None
    d.require(rc == 0, f'grid.c:{rc}')
    hashes = None if not chain else [raw.raw[i:i+32] for i in range(0,n*32,32)]
    return path, info[:2], info[4:], hashes


def rectangle(x0, y0, x1, y1):
    return {j for j in range(100) if j%10*192 < x1 and (j%10+1)*192 > x0
            and j//10*108 < y1 and (j//10+1)*108 > y0}


def chain(root, rgb, controls):
    ab = rectangle(274,166,502,266)
    bc = rectangle(1300,650,1520,766)
    full = set(range(100))
    seed, _, _, raw = controls[0]
    receipt = d.check(seed, rgb, raw)
    for k, (target, plan) in enumerate([(1,[ab,set(),set()]), (2,[set(),bc,full]), (0,[ab,bc,full])]):
        path, _, _, expected = controls[target]
        dest = root/f'edit-{k}.mkv'
        reference, holds = sha256(), 0
        with d.Reader(path,rgb) as supplier:
            def supply():
                nonlocal holds
                last = None
                for i in range(len(expected)):
                    packet = supplier.take(i)
                    h = sha256(packet).digest()
                    reference.update(h)
                    if i and expected[i-1] == expected[i]:
                        holds += h != last
                    last = h
                    pieces = d.split(packet)
                    yield {j:bytes(pieces[j]) for j in plan[i//6]}
                supplier.finish()
            assert supplier.profile == receipt.profile
            result, io = d.publish(seed, receipt.identity, receipt.profile, plan,
                                   supply(), expected, dest, rgb)
        assert reference.digest() == result.packets
        assert io['read'] == seed.stat().st_size and result.io['read'] == dest.stat().st_size
        equal = sum(a == b for a,b in zip(expected,expected[1:]))
        print('chain', rgb, k, [len(a) for a in plan], 'held_but_distinct', holds, '/', equal,
              'seed',io['read'],'supplier',supplier.io['read'],'kept',io['copied'],'new',io['replaced'],
              'written',io['written'],'checked',result.io['read'],flush=True)
        # No recapture, no parent lookup. The published result is now the only seed.
        seed, receipt = dest, result


def screen(root, scale, rgb, slices, gop, n):
    controlled = scale == 1 and (slices,gop) == (100,6)
    rows = []
    for version in range(3 if controlled else 2):
        row = encode(root, scale, rgb, slices, gop, version, n)
        if row is None:
            return
        rows.append(row)
    assert rows[0][1] == rows[1][1]
    print('grid', scale, rgb, 'requested', slices,gop, 'observed gop/count', rows[0][1],
          'n', n, 'payload', [sum(r[2]) for r in rows], 'files',[r[0].stat().st_size for r in rows],
          'key0/6', rows[0][2][0], rows[0][2][6] if n > 6 else '-', flush=True)
    if controlled:
        chain(root, rgb, rows)


def finer(root, rgb, columns):
    n = columns*15
    def verified(version, frames):
        result = encode(root, 1, rgb, n, 6, version, frames)
        if result is None:
            return None
        path, settings, sizes, truth = result
        assert settings == [6,n]
        with d.Reader(path, rgb) as stream:
            for i, digest in enumerate(truth):
                packet = stream.take(i)
                d.call(d.lib.prove_single, stream.handle, digest)
                if frames == 1:
                    # Tiny uniform or checker packet, not a film.
                    pieces = []
                    while len(packet):
                        size = d.extent(packet)
                        assert 8 < size <= len(packet)
                        pieces.append(bytes(packet[-size:]))
                        packet = packet[:-size]
                    assert len(pieces) == n
            stream.finish()
        if frames == 1:
            return pieces[::-1]
        return sum(sizes), path.stat().st_size

    a = verified(4,1)
    if a is None:
        return
    b = verified(5,1)
    pattern = verified(6 if columns == 15 else 7,1)
    assert all(x != y for x,y in zip(a,b,strict=True))
    mismatched = [j for j in range(n)
                  if pattern[j] != (b if (j//columns+j%columns)%2 else a)[j]]
    print('geometry', rgb, columns, 15, 'checker mismatches', len(mismatched), flush=True)
    if not mismatched:
        print('fresh payload/file pair', rgb, n, verified(0,13), verified(1,13),
              'maxrss', resource.getrusage(resource.RUSAGE_SELF).ru_maxrss, flush=True)


if __name__ == '__main__':
    if '--finer' in sys.argv:
        for cols in (15,30):
            for rgb in (False,True):
                with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                    finer(Path(tmp),rgb,cols)
        sys.exit(0)
    for scale, rgb in ((1,False), (1,True), (2,False), (2,True)):
        profiles = [(0,0), (100,6)]
        if scale == 1:
            profiles += [(36,6), (100,12)]
        if not rgb:
            profiles += [(64 if scale == 1 else 256,6)]
        for slices, gop in profiles:
            with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                screen(Path(tmp), scale, rgb, slices, gop, 13 if scale == 1 else 7)
    print('rss KiB', resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
