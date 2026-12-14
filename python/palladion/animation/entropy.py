"""The operating system's entropy inside a baked call, served from a stream the build repeats.

A step or a `Do` that makes a generator with no seed (`random.Random()`, `random.seed()`,
`numpy.random.default_rng()`, `RandomState()`, `np.random.seed()`, a bit generator), or that
reads `secrets.randbits`, `random.SystemRandom` or `os.urandom`, draws from the operating
system in Manim. Inside a baked call the draw is served instead from a stream keyed by the
scene (`"scene:" + its name, or its class's`), the frame, the call's place among the frame's
calls, the callout (0 until a frame has more than one) and the draw's ordinal in the call: the
same scene builds to the same bytes on every run, a draw added in one call shifts no other
call's, and two calls in different frames draw differently (main's ruling of 2026-12-14 on
the bake speed page). Manim draws anew on every render; an author who wants a different draw
seeds the generator explicitly.

Three patches, in force only while a baked call runs in some thread (`serving`), restored on
every exit, exceptions included; a thread with no call open passes through to the system:

- `random._urandom`: `SystemRandom`'s `getrandbits`, `random` and `randbytes` read it at each
  call, so it serves `secrets` (its module-level `SystemRandom`) and every numpy entropy draw
  (numpy takes it through `secrets.randbits`);
- `os.urandom`, the module attribute: any `os.urandom(...)` looked up at the call;
- `random.Random.seed`'s code, swapped in place, so every reference runs it (`random.seed`,
  bound at import, and `from random import seed` included): a seed of None takes the stream.

Identity values stay the system's: `uuid.uuid4()`, `secrets.token_bytes`/`token_hex`/
`token_urlsafe` and `tempfile`'s names. They name things rather than move them, and two builds
of one scene at once (two agents, one temp directory) would otherwise make the same names.

Known limits, none caught before either: an `os.urandom` captured before the call (`from os
import urandom` at import) reads the system; a C library that seeds itself from the system;
a seed taken from the clock (`default_rng(int(time.time()))`), which is a seed, so it is
used as given (seed from the scene instead: a fixed number, or one derived from the frame);
two unnamed scenes of one class share a stream (give each scene a `name`), and renaming a
scene changes its draws, as a seed keyed by the scene does. numpy's legacy `seed()` with no
seed sets the generator's key and keeps its position, so a draw after it also follows the
module generator's earlier draws, as many on every run of the script."""

from __future__ import annotations

import contextlib
import hashlib
import os
import random
import secrets
import sys
import tempfile
import threading
import types
import uuid

_SEP = b"\x1f"


def stream(key: tuple, ordinal: int, n: int) -> bytes:
    """`n` bytes of draw `ordinal` under `key` (scene, frame, place, callout): SHAKE-256 of the
    key's parts, each as UTF-8 text, then the ordinal as 8 little-endian bytes, the parts
    separated by 0x1F. Pinned by a test: a change here changes every served draw."""
    head = _SEP.join(str(part).encode("utf-8") for part in key)
    return hashlib.shake_256(head + _SEP + ordinal.to_bytes(8, "little")).digest(n)


class _Key:
    """A thread's open baked call: its key and the ordinal of its next draw."""

    __slots__ = ("key", "drawn")

    def __init__(self, key: tuple):
        self.key, self.drawn = key, 0

    def take(self, n: int) -> bytes:
        got = stream(self.key, self.drawn, n)
        self.drawn += 1
        return got


_THREAD = threading.local()  # .open: the thread's _Key while a baked call runs
_LOCK = threading.Lock()
_USERS = [0]  # the baked calls open in any thread: the patches are in force while it is above 0

_SYSTEM_URANDOM = os.urandom  # the system's, as the patches found it at import
_RANDOM_URANDOM = random._urandom
_SEED_CODE = random.Random.seed.__code__
_SYSTEM_SEED = types.FunctionType(_SEED_CODE, random.__dict__, "seed", random.Random.seed.__defaults__,
                                  random.Random.seed.__closure__)  # the original, callable beside the swap


def _identities() -> frozenset:
    """The code of the stdlib's identity values: draws made under it stay the system's."""
    return frozenset({uuid.uuid4.__code__, secrets.token_bytes.__code__,
                      tempfile._RandomNameSequence.rng.fget.__code__})


_IDENTITY = _identities()


def _for_identity(depth: int) -> bool:
    """Whether a draw `depth` frames above this one's caller is made for an identity value."""
    f = sys._getframe(depth + 1)
    for _ in range(4):
        if f is None:
            return False
        if f.f_code in _IDENTITY:
            return True
        f = f.f_back
    return False


def _urandom(n: int) -> bytes:
    """`os.urandom` and `random._urandom` while the patches are in force."""
    k = getattr(_THREAD, "open", None)
    if k is None or _for_identity(1):
        return _SYSTEM_URANDOM(n)
    return k.take(n)


def seed_value():
    """For `Random.seed`'s swapped code: the seed a None takes inside a baked call, else None
    (the system's, as before)."""
    k = getattr(_THREAD, "open", None)
    if k is None or _for_identity(2):
        return None
    return int.from_bytes(k.take(32), "little")


def _swapped_seed_code():
    __class__ = random.Random  # noqa: F841 - the cell the original's code holds, so the swap fits it

    def seed(self, a=None, version=2):
        __class__  # noqa: B018 - keeps the one free variable the original has
        from palladion.animation import entropy  # the swapped code runs with random's globals

        if a is None:
            a = entropy.seed_value()
        return entropy._SYSTEM_SEED(self, a, version)

    return seed.__code__.replace(co_name=_SEED_CODE.co_name, co_qualname=_SEED_CODE.co_qualname)


_SWAPPED_SEED = _swapped_seed_code()


def _install() -> None:
    random._urandom = _urandom
    os.urandom = _urandom
    random.Random.seed.__code__ = _SWAPPED_SEED


def _restore() -> None:
    random._urandom = _RANDOM_URANDOM
    os.urandom = _SYSTEM_URANDOM
    random.Random.seed.__code__ = _SEED_CODE


@contextlib.contextmanager
def serving(key: tuple):
    """Serves this thread's OS-entropy draws from `key`'s stream while it is open (one baked
    call). The patches are put in force by the first call open in any thread and restored by
    the last, on every exit."""
    if getattr(_THREAD, "open", None) is not None:
        raise RuntimeError("internal: a baked call's entropy inside another's")
    counted = False
    try:
        with _LOCK:
            if _USERS[0] == 0:
                _install()
            _USERS[0] += 1
            counted = True
        _THREAD.open = _Key(key)
        yield
    finally:
        _THREAD.open = None
        if counted:
            with _LOCK:
                _USERS[0] -= 1
                if _USERS[0] == 0:
                    _restore()
        elif _USERS[0] == 0:  # interrupted between installing and counting
            with _LOCK:
                if _USERS[0] == 0:
                    _restore()
