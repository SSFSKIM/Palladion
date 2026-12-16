"""Frame-order FFV1 slice supply test. Only the pinned private Worker fixture."""
import argparse
import ctypes as c
import os
from hashlib import sha256
from pathlib import Path
import resource
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rice
from slices import CUT, N, check, packets, selected

LIMIT = 18


def codec():
    lib = c.CDLL(str(Path(os.environ["PALLADION_RUNTIME_DIR"])/"live.so"))
    p, n = c.c_void_p, c.c_int
    lib.open_slot.argtypes = [c.POINTER(p), n]
    lib.supply.argtypes = [p, c.c_char_p, n, n, n, n, c.POINTER(p), c.POINTER(n)]
    for fn in (lib.drain_slot, lib.release_piece, lib.drop_slot):
        fn.argtypes = [p]
    lib.drop_slot.restype = None
    return lib


def call(fn, *args):
    rc = fn(*args)
    check(rc == 0, f"{fn.__name__} refused at live.c:{rc}")


def live(fmt, headers, frames):
    """Yield a patch per position. A slot can change owners only at a cut."""
    rice.profile(headers, fmt)
    lib = codec()
    stride = rice.W * rice.H * (8 if fmt == "bgra" else 3) // 2
    contexts = []
    try:
        # enumerate() may retain its previous tuple while asking for the next.
        i = 0
        for slots, marked, frame in frames:
            offset = i % CUT
            check(slots == sorted(set(slots)) and marked <= set(slots) <= set(range(100)), "layout")
            check(len(marked) <= LIMIT, "capacity")
            check(len(frame) == len(slots) * stride, "extent")
            if not offset:
                owners = sorted(marked)
                while len(contexts) < len(owners):
                    handle = c.c_void_p()
                    contexts.append(handle)
                    call(lib.open_slot, c.byref(handle), fmt == "bgra")
            check(owners == sorted(marked), "owners changed within part")
            out = {}
            for handle, j in zip(contexts, owners):
                ptr, size = c.c_void_p(), c.c_int()
                call(lib.supply, handle, frame, len(frame), len(slots), slots.index(j), offset,
                     c.byref(ptr), c.byref(size))
                piece = c.string_at(ptr, size.value)
                call(lib.release_piece, handle)
                check(rice.crc(piece) == bytes(4), "mini CRC")
                out[j] = rice.relocate(piece, headers[int(offset != 0)], fmt, j)
                del piece
            del frame
            yield out
            del out
            i += 1
        for handle in contexts:
            call(lib.drain_slot, handle)
    finally:
        for handle in contexts:
            lib.drop_slot(handle)


def witness(root, repeats):
    # The oracle may hold the seed and checked edit; the encoder must
    # accept one frame and return its complete replacements before the next.
    config, old = packets(root/"worker-seed.mkv", 10)
    new, expected = packets(root/"worker-edit.mkv", 10)
    check(config == new, "codec mismatch")
    fmt = config["pix_fmt"]
    rice.profile(old, fmt)
    headers = [[piece[:int(n)] for piece, n in zip(row, rice.LENGTHS[fmt], strict=True)]
               for row in old[:2]]
    del old
    plan = selected(root, 10)
    slots = sorted(set.union(*plan))
    size = rice.W * rice.H * (8 if fmt == "bgra" else 3) * len(slots) // 2
    atlas = root/"atlas.raw"
    check(atlas.stat().st_size == N * size, "atlas extent")

    # Reuse the same three complete parts in a different order, inserting
    # empty six-frame gaps. End inside a history. The per-position digests
    # are from an already verified edit, never from a second live encoder.
    def order():
        yield from range(N)
        if repeats:
            for _ in range(repeats):
                for g in (2, None, 1, 0):
                    for k in range(CUT):
                        yield None if g is None else g*CUT+k
            yield from range(3)

    consumed = 0

    def frames():
        nonlocal consumed
        with atlas.open("rb") as f:
            for n, i in enumerate(order()):
                check(n == consumed, "asked for a future frame before emitting this one")
                if i is None:
                    yield [], set(), b""
                else:
                    f.seek(i * size)
                    yield slots, plan[i//CUT], f.read(size)

    def must_refuse(seq, reason):
        try:
            list(live(fmt, headers, seq))
        except ValueError as e:
            check(reason in str(e), f"unexpected error: {e}")
        else:
            raise AssertionError(f"accepted {reason}")

    high = total = active = 0
    rolling = sha256()
    for i, patches in zip(order(), live(fmt, headers, frames()), strict=True):
        check(patches.keys() == (set() if i is None else plan[i//CUT]), "wrong supply")
        for j, piece in sorted(patches.items()):
            check(piece == expected[i][j], f"wrong packet for {consumed} slice {j}")
            rolling.update(piece)
        active = max(active, len(patches))
        high = max(high, sum(map(len, patches.values())))
        total += len(patches)
        consumed += 1
        del patches
    if not repeats:
        with atlas.open("rb") as f:
            sample = f.read(size)
        first = (slots, plan[0], sample)
        must_refuse([(slots, plan[0], sample[:-1])], "extent")
        must_refuse([first, (slots, set(), sample)], "changed")
        must_refuse([(slots, {-1}, sample)], "layout")
        must_refuse([(slots, plan[0], sample), (slots, plan[0], b"")], "extent")
        must_refuse([(list(range(19)), set(range(19)), bytes(19*size//len(slots)))], "capacity")
    print(fmt, "positions", consumed, "new slices", total, "peak active", active,
          "peak input", size, "peak replacement", high, "process peak KiB",
          resource.getrusage(resource.RUSAGE_SELF).ru_maxrss, "digest", rolling.hexdigest())


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path)
    ap.add_argument("--repeats", type=int, choices=range(33), default=0)
    args = ap.parse_args()
    witness(args.root, args.repeats)
