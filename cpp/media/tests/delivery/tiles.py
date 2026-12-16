"""Compare independent libavcodec histories, atlas vs non-contiguous strip."""
import ctypes as c
from random import Random
from delivery import lib, num, ptr, call, require

lib.open_slot.argtypes = [c.POINTER(ptr), num]
lib.supply.argtypes = [ptr, c.c_char_p, num, num, num, num, c.POINTER(ptr), c.POINTER(num)]
lib.supply_tiles.argtypes = [*lib.supply.argtypes, c.POINTER(c.c_uint32)]
for fn in (lib.release_piece, lib.drain_slot, lib.drop_slot):
    fn.argtypes = [ptr]
lib.drop_slot.restype = None


def pack(strip, source, rgb):
    # Independent oracle: construct the original atlas *by scanline*.
    out = bytearray()
    for chroma in range(1 if rgb else 2):
        rows = 2 if chroma else 4
        stride = 256 if rgb else 64
        plane = 256*len(source) if chroma else 0
        for y in range(len(source)//3*rows):
            for x in range(3):
                src = source[3*(y//rows)+x]
                start = plane + (src*rows+y%rows)*stride
                out.extend(strip[start:start+stride])
    return bytes(out)


def compare(rgb):
    rng = Random(73)
    control, direct = ptr(), ptr()
    data, size = ptr(), num()
    try:
        for slot in (control, direct):
            call(lib.open_slot, c.byref(slot), rgb)
        # Active slot reassigns across two full groups and a short tail.
        for slots, index, count in ((3, 1, 6), (1, 0, 6), (100, 99, 1)):
            order = list(range(slots*81))
            rng.shuffle(order)
            mapping = (c.c_uint32 * len(order))(*order)
            amount = len(order)*(1024 if rgb else 384)
            for offset in range(count):
                strip = rng.randbytes(amount)
                atlas = pack(strip, order, rgb)
                args = (amount, slots, index, offset, c.byref(data), c.byref(size))
                call(lib.supply, control, atlas, *args)
                expected = c.string_at(data, size.value)
                call(lib.release_piece, control)
                if offset == 0:
                    def rejects(table=mapping, n=amount, idx=index, t=offset):
                        require(lib.supply_tiles(direct, strip, n, slots, idx, t, c.byref(data),
                                                 c.byref(size), table) != 0, 'admitted invalid strip')
                    rejects(table=None)
                    rejects(n=amount-1)
                    rejects(idx=slots)
                    rejects(t=1)
                    last = index*81+80
                    mapping[last] = len(order)
                    rejects()
                    mapping[last] = order[last]
                call(lib.supply_tiles, direct, strip, *args, mapping)
                require(c.string_at(data, size.value) == expected, 'different FFV1 bytes')
                call(lib.release_piece, direct)
        for slot in (control, direct):
            call(lib.drain_slot, slot)
    finally:
        lib.drop_slot(control)
        lib.drop_slot(direct)
    print('RGBA' if rgb else 'NV12', 'tile-major: 13 matching packets, 15 bad inputs refused', flush=True)
