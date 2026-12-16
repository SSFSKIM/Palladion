"""Private FFV1 spatial-6 join. Trusted single-track fixtures, one live seed packet."""
import ctypes as c
from dataclasses import dataclass
from hashlib import sha256
import os
from pathlib import Path
from tempfile import TemporaryDirectory

lib = c.CDLL(str(Path(os.environ['PALLADION_RUNTIME_DIR'])/'bridge.so'))
ptr, num, i64 = c.c_void_p, c.c_int, c.c_int64
lib.begin.argtypes = [c.POINTER(ptr), c.c_char_p, num, ptr]
lib.writer.argtypes = [ptr, c.c_char_p]
lib.take.argtypes = [ptr, num, c.POINTER(ptr), c.POINTER(num), c.POINTER(i64)]
lib.prove.argtypes = [ptr, c.c_char_p]
lib.emit.argtypes = [ptr, c.c_char_p, num]
lib.finish.argtypes = [ptr, ptr, ptr]
lib.dispose.argtypes = [ptr]


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def call(fn, *args):
    rc = fn(*args)
    require(not rc, f'{fn.__name__} rejected at bridge.c:{rc}')


class Reader:
    def __init__(self, path, rgb):
        self.path, self.rgb = path, rgb

    def __enter__(self):
        self.handle = ptr()
        profile = c.create_string_buffer(32)
        try:
            call(lib.begin, c.byref(self.handle), os.fsencode(self.path), self.rgb, profile)
            self.profile = profile.raw
            return self
        except BaseException:
            call(lib.dispose, self.handle)
            raise

    def __exit__(self, *_):
        call(lib.dispose, self.handle)

    def take(self, i):
        data, size, pos = ptr(), num(), i64()
        call(lib.take, self.handle, i, c.byref(data), c.byref(size), c.byref(pos))
        self.pos = pos.value
        # The view expires at take/finish/close. Don't lend it to a patch supplier.
        return memoryview((c.c_ubyte * size.value).from_address(data.value)).cast('B').toreadonly()

    def finish(self):
        identity = c.create_string_buffer(32)
        io = (i64 * 5)()
        call(lib.finish, self.handle, identity, io)
        require(io[0] == self.path.stat().st_size, 'short input')
        self.io = dict(zip(('read', 'read_calls', 'written', 'write_calls', 'seeks'), io))
        return identity.raw


def extent(piece):
    require(len(piece) > 8 and piece[-5] == 0, 'short or failed slice')
    return int.from_bytes(piece[-8:-5], 'big') + 8


def split(packet):
    pieces = []
    end = len(packet)
    for _ in range(100):
        n = extent(packet[:end])
        require(8 < n <= end, 'slice length')
        pieces.append(packet[end-n:end])
        end -= n
    require(not end, 'slice count')
    return pieces[::-1]


@dataclass
class Receipt:
    identity: bytes
    profile: bytes
    packets: list
    io: dict


def check(path, rgb, expected, ordered=None):
    packets = []
    with Reader(path, rgb) as f:
        for i, h in enumerate(expected):
            require(len(h) == 32, 'tight hash')
            packet = f.take(i)
            digest = sha256(packet).digest()
            require(ordered is None or digest == ordered[i], 'packet changed')
            packets.append(digest)
            call(lib.prove, f.handle, h)
        require(len(packets) > 0, 'empty timeline')
        return Receipt(f.finish(), f.profile, packets, f.io)


def publish(seed, identity, profile, plan, patches, expected, dest, rgb):
    """expected is independent tight SHA-256, not native FFV1 frame hash."""
    n = len(expected)
    require(n and len(plan) == (n+5)//6, 'cut count')
    work = dict(copied=0, replaced=0, max_payload=0)
    ordered = []
    with TemporaryDirectory(dir=dest.parent) as tmp:
        path = Path(tmp)/'staged.mkv'
        with Reader(seed, rgb) as f:
            require(f.profile == profile, 'patch configuration')
            call(lib.writer, f.handle, os.fsencode(path))
            for i, patch in zip(range(n), patches, strict=True):
                require(set(patch) == plan[i//6] and set(patch) <= set(range(100)), 'part mask')
                packet = f.take(i)
                pieces = split(packet)
                for j, data in patch.items():
                    require(type(data) is bytes and extent(data) == len(data), 'bad replacement')
                    pieces[j] = data
                new = sum(map(len, patch.values()))
                joined = b''.join(pieces)
                work['copied'] += len(joined)-new
                work['replaced'] += new
                # payload only: seed + supplied bytes + Python join + C packet copy
                work['max_payload'] = max(work['max_payload'], len(packet)+new+2*len(joined))
                ordered.append(sha256(joined).digest())
                call(lib.emit, f.handle, joined, len(joined))
                del joined, pieces, patch, packet
            require(f.finish() == identity, 'seed changed')
            work.update(f.io)
        checked = check(path, rgb, expected, ordered)
        require(checked.profile == profile, 'mux configuration')
        os.link(path, dest)
        return checked, work
