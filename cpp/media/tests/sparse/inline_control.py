"""CPU preflight using the checked atlas as a simulated tile-major readback."""
import ctypes as c
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from slices import CUT, N, check, selected, packets, verify

lib = c.CDLL(str(Path(sys.argv[1]).resolve()))
p, n, a = c.c_void_p, c.c_int, c.c_char_p
lib.pq_begin.argtypes = [c.POINTER(p), a, a, n, a]
lib.pq_emit.argtypes = [p, n, n, p, p, a, n]
lib.pq_finish.argtypes = [p]
lib.pq_drop.argtypes = [p]


def send(root, rgb, fail):
    seed = root/"worker-seed.mkv"
    identity = sha256(seed.read_bytes()).digest()
    plan = selected(root, 10)
    slots = sorted(set.union(*plan))
    fmt, frames = packets(root/"worker-edit.mkv", 10)
    with TemporaryDirectory(dir=root) as tmp, (root/"atlas.raw").open("rb") as f:
        dest = Path(tmp)/"check.mkv"
        handle = p()
        try:
            rc = lib.pq_begin(c.byref(handle), bytes(seed), bytes(dest), rgb,
                              bytes(32) if fail == "identity" else identity)
            check(not rc, f"begin {rc}")
            for i in range(N):
                marked = sorted(plan[i//CUT])
                b = 1024 if rgb else 384
                atlas = f.read(len(slots)*81*b)
                # Reverse all tiles: the table, not the address order,
                # must define x/y and owner.
                order = [(slots.index(j), k//3, k%3) for j in marked for k in range(81)][::-1]
                raw = bytearray()
                for offset, rows, stride in ([(0,4,256)] if rgb else
                                              [(0,4,64), (256*81*len(slots),2,64)]):
                    for pos, r, x in order:
                        for line in range(rows):
                            lo = offset + ((pos*27+r)*rows*3 + line*3+x)*stride
                            raw.extend(atlas[lo:lo+stride])
                src = (c.c_uint32*len(order))(*reversed(range(len(order))))
                if fail == "order" and i == 1:
                    marked[0], marked[1] = marked[1], marked[0]
                if fail == "source" and i == 0:
                    src[0] = src[1]
                keys = (c.c_uint32*len(marked))(*marked)
                rc = lib.pq_emit(handle, i, len(marked), keys, src, bytes(raw), len(raw))
                if rc:
                    check((fail, i) in (("order", 1), ("source", 0)), f"emit {rc} at {i}")
                    return
            rc = lib.pq_finish(handle)
            check(bool(rc) == (fail == "identity"), f"finish {rc}")
        finally:
            check(lib.pq_drop(handle) == 0, "close")
        if not fail:
            verify(root, dest, fmt, frames)
        else:
            check(fail == "identity", "missed refusal")
    print("CPU", rgb, fail or "verified", flush=True)


for layout in ("nv12", "rgba"):
    for fault in ("", "identity", "order", "source"):
        send(Path(sys.argv[2])/layout/"lavapipe", layout == "rgba", fault)
