"""Bit-level reading/writing, Exp-Golomb, Annex B splitting and emulation prevention.

Shared by the HEVC and H.264 rewriters in this directory (see staticrun.py for the overview).
"""

import re


class BitReader:
    __slots__ = ("data", "pos", "nbits")

    def __init__(self, data: bytes, pos: int = 0):
        self.data = data
        self.pos = pos  # in bits
        self.nbits = len(data) * 8

    def u(self, n: int) -> int:
        v = 0
        for _ in range(n):
            byte = self.data[self.pos >> 3]
            v = (v << 1) | ((byte >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v

    def flag(self) -> int:
        return self.u(1)

    def ue(self) -> int:
        zeros = 0
        while self.u(1) == 0:
            zeros += 1
            if zeros > 32:
                raise ValueError("bad exp-golomb code")
        return (1 << zeros) - 1 + (self.u(zeros) if zeros else 0)

    def se(self) -> int:
        k = self.ue()
        return (k + 1) // 2 if k & 1 else -(k // 2)

    def byte_aligned(self) -> bool:
        return (self.pos & 7) == 0

    def more_rbsp_data(self) -> bool:
        # True if there is anything other than the rbsp_trailing_bits left.
        if self.pos >= self.nbits:
            return False
        last = len(self.data) - 1
        while last >= 0 and self.data[last] == 0:
            last -= 1
        if last < 0:
            return False
        b = self.data[last]
        tz = (b & -b).bit_length() - 1  # position of stop bit from LSB
        stop_pos = last * 8 + (7 - tz)
        return self.pos < stop_pos


class BitWriter:
    __slots__ = ("out", "cur", "n")

    def __init__(self):
        self.out = bytearray()
        self.cur = 0
        self.n = 0  # bits in cur

    def u(self, n: int, v: int):
        for i in range(n - 1, -1, -1):
            self.cur = (self.cur << 1) | ((v >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.cur)
                self.cur = 0
                self.n = 0

    def flag(self, v: int):
        self.u(1, 1 if v else 0)

    def ue(self, v: int):
        v += 1
        nb = v.bit_length()
        self.u(nb - 1, 0)
        self.u(nb, v)

    def se(self, v: int):
        self.ue(2 * v - 1 if v > 0 else -2 * v)

    def copy_bits(self, data: bytes, start: int, end: int):
        """Append bits [start, end) of data."""
        pos = start
        # head to byte boundary of source
        while pos < end and (pos & 7):
            self.u(1, (data[pos >> 3] >> (7 - (pos & 7))) & 1)
            pos += 1
        if self.n == 0:
            nbytes = (end - pos) >> 3
            self.out += data[pos >> 3:(pos >> 3) + nbytes]
            pos += nbytes * 8
        else:
            while pos + 8 <= end:
                self.u(8, data[pos >> 3])
                pos += 8
        while pos < end:
            self.u(1, (data[pos >> 3] >> (7 - (pos & 7))) & 1)
            pos += 1

    @property
    def bitpos(self) -> int:
        return len(self.out) * 8 + self.n

    def byte_aligned(self) -> bool:
        return self.n == 0

    def align_zero(self):
        while self.n:
            self.u(1, 0)

    def trailing(self):
        """rbsp_trailing_bits / byte_alignment(): a one bit then zeros to the byte boundary."""
        self.u(1, 1)
        self.align_zero()

    def getvalue(self) -> bytes:
        assert self.n == 0, "writer not byte aligned"
        return bytes(self.out)


def split_annexb(data: bytes):
    """Yield NAL unit payloads (with NAL header, still escaped) from an Annex B byte stream."""
    n = len(data)
    i = data.find(b"\x00\x00\x01")
    starts = []
    while i >= 0:
        starts.append(i + 3)
        i = data.find(b"\x00\x00\x01", i + 3)
    for k, s in enumerate(starts):
        e = starts[k + 1] - 3 if k + 1 < len(starts) else n
        # strip trailing zero bytes (the leading zero of a 4-byte start code / trailing_zero_8bits)
        while e > s and data[e - 1] == 0:
            e -= 1
        yield data[s:e]


_EPB = re.compile(b"\x00\x00(?=[\x00-\x03])")


def unescape(nal: bytes) -> bytes:
    """Remove emulation_prevention_three_byte (00 00 03 -> 00 00). Valid for conforming NAL units,
    where a zero run never exceeds two bytes without an EPB; C speed via bytes.replace."""
    return nal.replace(b"\x00\x00\x03", b"\x00\x00")


def escape(rbsp: bytes) -> bytes:
    """Insert emulation prevention bytes (and protect a trailing zero byte); C speed via re.sub."""
    out = _EPB.sub(b"\x00\x00\x03", rbsp)
    if out and out[-1] == 0:
        out += b"\x03"
    return out


def unescape_slow(nal: bytes) -> bytes:
    """Reference implementation of unescape()."""
    out = bytearray()
    zeros = 0
    i = 0
    n = len(nal)
    while i < n:
        b = nal[i]
        if zeros >= 2 and b == 3:
            zeros = 0
            i += 1
            continue
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
        i += 1
    return bytes(out)


def escape_slow(rbsp: bytes) -> bytes:
    """Reference implementation of escape()."""
    if b"\x00\x00" not in rbsp:
        return rbsp
    out = bytearray()
    zeros = 0
    for b in rbsp:
        if zeros >= 2 and b <= 3:
            out.append(3)
            zeros = 0
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    if out and out[-1] == 0:
        out.append(3)
    return bytes(out)


def escape_map(rbsp: bytes):
    """Escape and also return, for each rbsp byte index, its index in the escaped output."""
    out = bytearray()
    pos = []
    zeros = 0
    for b in rbsp:
        if zeros >= 2 and b <= 3:
            out.append(3)
            zeros = 0
        pos.append(len(out))
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    if out and out[-1] == 0:
        out.append(3)
    return bytes(out), pos


START = b"\x00\x00\x00\x01"
