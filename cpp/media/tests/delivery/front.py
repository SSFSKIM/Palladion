"""Packet-only MP4 I/O. Synthetic placeholders, never a playable output."""
import ctypes as c
import os
from pathlib import Path
from tempfile import TemporaryDirectory

lib = c.CDLL(str(Path(os.environ['PALLADION_RUNTIME_DIR'])/'bridge.so'))


class Result(c.Structure):
    _fields_ = [(k,c.c_int64) for k in ('writes calls seeks reopen shift trailer '
                                       'size moov free payload audit packet_peak').split()]
    _fields_ += [('extra_size',c.c_int),('passthrough',c.c_int),('extra',c.c_ubyte*256)]


lib.front.argtypes = [c.c_char_p,*([c.c_int]*4),c.POINTER(c.c_int),c.POINTER(c.c_int),c.POINTER(Result)]


def trial(name,n,total,rate=30,den=1,all_keys=False,negative=False):
    # Synthetic variable packet shape, not a model of encoder rate control.
    keys = [int(all_keys or i%round(2*rate/den)==0) for i in range(n)]
    weights = [10+int(40*k)+i%11 for i,k in enumerate(keys)]
    scale = sum(weights)
    sizes = [total*w//scale for w in weights]
    sizes[-1] += total-sum(sizes)
    assert min(sizes)>=12
    args = ((c.c_int*n)(*sizes),(c.c_int*n)(*keys))
    reservation = 2048+8*n
    metadata = None
    for reserve in ([0,reservation,512] if negative else [0,reservation]):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as root:
            path = Path(root)/'private.mp4'
            row = Result()
            status = lib.front(os.fsencode(path),n,rate,den,reserve,*args,c.byref(row))
            extra = bytes(row.extra[:row.extra_size])
            print(name,n,sum(keys),reserve,'status',status,
                  ' '.join(f'{key}={getattr(row,key)}' for key,_ in row._fields_[:-1]),
                  'demux_config',extra.hex(),flush=True)
            if reserve==512:
                assert status == -1 and row.writes>=total and row.audit==0
            else:
                assert status == 0, f'front.c:{status}'
                assert row.payload == total and path.stat().st_size == row.size
                # Compare the observed configuration and the actual private
                # box of the two mux modes. The synthetic empty array is not
                # evidence of a playable profile or valid parameter sets.
                with path.open('rb') as f:
                    header = f.read(row.moov+row.free+40)
                pos = header.index(b'hvcC')
                length = int.from_bytes(header[pos-4:pos],'big')
                assert 8 <= length <= row.moov and pos-4+length <= len(header)
                pair = (extra,header[pos-4:pos-4+length])
                if not reserve:
                    metadata = pair
                    print('hvcC',pair[1].hex(),flush=True)
                else:
                    assert metadata == pair
                assert (row.reopen==1 and row.shift>=total) if not reserve else (not row.reopen and not row.shift)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    # Mixed: exact total bytes at encoder boundary from cbb611cbc; physics:
    # use the whole-file size only as a reference scale, not an encoder trace.
    trial('mixed-scale',1696,1343101,negative=True)
    trial('physics-scale',1110,22385286)
    trial('fractional',179,500000,30000,1001)
    trial('short',3,60000,60,1)
    trial('all-key',1696,1343101,all_keys=True)
