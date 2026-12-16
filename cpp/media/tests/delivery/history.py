"""A different guarantee than Reader: prove only consumed bytes against a seed-time root."""
from contextlib import ExitStack
from hashlib import sha256
from itertools import accumulate
import os
from struct import Struct

from delivery import Reader, require, split

# v1 = one fixed profile (including extent, clock, layout), 100 ordinal
# histories per cut of six. Final cut length follows from the count.
HEADER = Struct('>8sQQ32s')
ROW = 8+300
MAGIC = b'P6SHA256'


def start():
    return [sha256() for _ in range(100)]


def capture(seed, rgb, n, index, identity):
    """Test-only cold pass. Same packet tap can run inside initial verification."""
    root = sha256()
    with Reader(seed, rgb) as f, index.open('xb', buffering=0) as out:
        def put(data):
            root.update(data)
            require(out.write(data) == len(data), 'index write')
        put(HEADER.pack(MAGIC, n, seed.stat().st_size, f.profile))
        root.update(f.prefix())
        for first in range(0, n, 6):
            history = start()
            part = bytearray()
            for i in range(first, min(first+6, n)):
                row = split(f.take(i))
                # Pinned FFmpeg position is the block payload; skip the
                # one-byte track, two-byte time and one-byte flags.
                part.extend((f.pos+4).to_bytes(8, 'big'))
                for h, piece in zip(history, row, strict=True):
                    h.update(piece)
                    part.extend(piece[-8:-5])
            part.extend(b''.join(h.digest() for h in history))
            put(part)
        require(f.finish() == identity, 'wrong capture input')
        root.update(identity)
        return root.digest(), f.io


def spans(edges, marked, mode):
    """Within one packet. Never bridge an untouched 4 KiB page for 'pages'."""
    active = None
    for j in range(100):
        if j in marked:
            continue
        if active is not None:
            left, right = active
            if (mode == 'forward' or right == edges[j] or
                    (mode == 'pages' and (right-1)//4096+1 >= edges[j]//4096)):
                active = left, edges[j+1]
                continue
            yield active
        active = edges[j], edges[j+1]
    if active is not None:
        yield active


class Reads:
    def __init__(self, fd, size, mode):
        require(mode in ('exact', 'pages', 'forward'), 'mode')
        self.fd, self.size, self.mode = fd, size, mode
        # First page also touched by the separate libav header read.
        self.pages, self.last = 1, 0
        self.calls = self.amount = self.stop = 0
        self.buffer = b''

    def read(self, left, right):
        data = os.pread(self.fd, right-left, left)
        require(len(data) == right-left, 'short extent')
        self.calls += 1
        self.amount += len(data)
        last = (right-1)//4096
        self.pages += max(0, last-max(self.last+1, left//4096)+1)
        self.last = last
        return data

    def get(self, left, right):
        if self.mode != 'forward':
            return self.read(left, right)
        # Forward control reads **all** bytes once plus the shared header
        # probe but checks exactly the same histories as sparse.
        result = bytearray()
        while left < right:
            if left >= self.stop:
                end = min(self.size, self.stop+65536)
                self.buffer = self.read(self.stop, end)
                self.stop = end
                continue
            until = min(self.stop, right)
            start = self.stop-len(self.buffer)
            require(left >= start, 'backward read')
            result.extend(memoryview(self.buffer)[left-start:until-start])
            left = until
        return result

    def drain(self):
        if self.mode == 'forward' and self.stop < self.size:
            self.get(self.size-1, self.size)


class Histories(Reader):
    prefix_only = True

    def __init__(self, path, rgb, *, index, count, mode, root, identity):
        super().__init__(path, rgb)
        self.index, self.count, self.mode = index, count, mode
        self.root, self.identity = root, identity

    def __enter__(self):
        self.stack = ExitStack()
        try:
            super().__enter__()
            self.stack.callback(super().__exit__)
            self.side = self.stack.enter_context(self.index.open('rb', buffering=0))
            self.digest = sha256()
            self.size = self.path.stat().st_size
            self.index_bytes = self.index_calls = 0
            require(self.record(HEADER.size) == HEADER.pack(MAGIC, self.count, self.size, self.profile),
                    'wrong profile or extent')
            self.digest.update(self.prefix())
            fd = self.stack.enter_context(self.path.open('rb', buffering=0)).fileno()
            self.reads = Reads(fd, self.size, self.mode)
            self.end = self.next = 0
            return self
        except BaseException:
            self.stack.close()
            raise

    def __exit__(self, *_):
        self.stack.close()

    def record(self, n):
        buf = self.side.read(n)
        self.index_calls += 1
        self.index_bytes += len(buf)
        require(len(buf) == n, 'short index')
        self.digest.update(buf)
        return buf

    def pieces(self, i, marked):
        require(self.next == i < self.count, 'ordinal')
        if i%6 == 0:
            self.history = start()
            self.marked = set(marked)
            self.part = self.record(ROW*min(self.count-i, 6)+3200)
        require(marked == self.marked, 'changing source')
        offset = (i%6)*ROW
        row = self.part[offset:offset+ROW]
        pos = int.from_bytes(row[:8], 'big')
        lens = [int.from_bytes(row[j:j+3], 'big')+8 for j in range(8, ROW, 3)]
        edges = list(accumulate(lens, initial=pos))
        require(self.end <= pos and min(lens) > 8 and edges[-1] <= self.size
                and edges[-1]-pos <= 32*1024*1024, 'index offsets')
        self.end = edges[-1]
        pieces = [None]*100
        resident = 0
        j = 0
        for left, right in spans(edges, marked, self.mode):
            data = memoryview(self.reads.get(left, right))
            resident += len(data)
            while edges[j] < right:
                if j not in marked:
                    piece = data[edges[j]-left:edges[j+1]-left]
                    require(len(piece) == lens[j], 'plan')
                    self.history[j].update(piece)
                    pieces[j] = piece
                j += 1
        self.next += 1
        if self.next%6 == 0 or self.next == self.count:
            hashes = self.part[-3200:]
            for j, h in enumerate(self.history):
                if j not in marked:
                    require(h.digest() == hashes[j*32:j*32+32], 'history changed')
        return pieces, resident

    def finish(self):
        require(self.next == self.count and self.side.read(1) == b'', 'index extent')
        self.digest.update(self.identity)
        require(self.digest.digest() == self.root, 'wrong commitment')
        self.reads.drain()
        super().finish()
        self.io.update(pread=self.reads.amount, calls=self.reads.calls, pages=self.reads.pages,
                       index_read=self.index_bytes, index_calls=self.index_calls+1)
        return self.identity  # committed provenance, NOT a new digest of the whole file
