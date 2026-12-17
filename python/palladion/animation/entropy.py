"""The operating system's entropy inside a baked call, served from a stream the build repeats.

A step or a `Do` that makes a generator with no seed (`random.Random()`, `random.seed()`,
`numpy.random.default_rng()`, `RandomState()`, `np.random.seed()`, a bit generator), or that
reads `secrets.randbits`, `random.SystemRandom` or `os.urandom`, draws from the operating
system in Manim. Inside a baked call the draw is served instead from a stream keyed by the
scene (`bake.scene_seed`: its lock directory, relative to its checkout), the frame (a run's
call: its frame less the run's first frame; none for a Do, which its place names), the
call's place (a run's: its handle, its position among the handle's runs, its updaters and its
side of the frame's instants; a Do's: its callable's qualified name and its position among the
Dos with that name), the place's occurrence in the frame, the callout (0 until a frame has more
than one) and the draw's ordinal in the call: the same scene builds to
the same bytes on every run and in every checkout, a draw added in one call shifts no other
call's, and two calls in different frames draw differently (main's ruling of 2026-12-14 on
the bake speed page). Manim draws anew on every render; an author who wants a different draw
seeds the generator explicitly.

Four patches, in force only while a baked call runs in some thread (`serving`), and on every
exit, exceptions included, given back what they replaced; a thread with no call open passes
through to what was there:

- `random._urandom`: `SystemRandom`'s `getrandbits`, `random` and `randbytes` read it at each
  call, so it serves `secrets` (its module-level `SystemRandom`) and every numpy entropy draw
  (numpy takes it through `secrets.randbits`);
- `os.urandom` and `os.getrandom` (where the system has it), the module attributes: a call
  that looks them up when it runs;
- `random.Random.seed`'s code, swapped in place, so every reference runs it (`random.seed`,
  bound at import, and `from random import seed` included): a seed of None takes the stream.

Identity values stay the system's: `uuid.uuid4()`, `secrets.token_bytes`/`token_hex`/
`token_urlsafe` and `tempfile`'s names. They name things rather than move them, and two builds
of one scene at once (two agents, one temp directory) would otherwise make the same names.

Stability: what moves a scene's draws. Every later change is judged against this text.
- Stable under adding or removing updaters on other objects, and under inserting or
  removing plays and waits: in full on the default frame clock (`frame_clock="exact"`); on
  Manim's, but for its boundary passes' draws (the limit below). A run's call is
  keyed by its frame less the run's first frame, both whole frames the solve placed on the
  frame grid, and a Do by its name, not its frame. The cost: a run lengthened or shortened
  at its start, or by an item inserted inside its span, shifts its own draws after that
  point.
- Moves under: inserting an object earlier in the tree when handles have no node key (they are
  keyed by their node's index: set a node key); inserting earlier a Do whose callable has the
  same qualified name (lambdas share one: name the Do's function to keep its draws apart);
  moving or renaming the scene's script or its directory.
- Always: the same scene source, at the same place relative to its checkout, draws the same
  bytes on every host.

Known limits, none caught before either:
- an `os.urandom` captured before the call (`from os import urandom` at import) reads the
  system;
- a C library that seeds itself from the system;
- a seed taken from the clock (`default_rng(int(time.time()))`) is a seed, so it is used as
  given: seed from the scene instead (a fixed number, or one derived from the frame);
- `_random.Random()` made directly, and a `Random` subclass whose `seed` never reaches
  `Random.seed`, seed themselves from the system;
- a thread the step starts has no call open, so it draws from the system;
- the scenes one script constructs share its lock directory, so they share a stream (two
  scenes of one script whose steps draw alike draw the same values);
- outside a checkout (no `.git` or host sync stamp above it) the lock directory is keyed by
  its directory's name and its own, so two scripts of one directory name and file name in
  different places share one;
- handles without a node key are keyed by their node's index, which moves when an object is
  inserted earlier in the tree: set a node key;
- adding, removing or reordering updaters on the same handle can move that handle's draws:
  its runs are keyed by their order among the handle's runs, so an updater attached and removed
  before a later run moves that run's draws, and an updater appended to a running group changes
  the group's key;
- Manim's frame clock, its boundary passes: on a non-static wait's first frame and at a
  play's end, a handle updating alone has its adjacent passes' calls (both at dt 0) draw
  from one stream in turn, as one run of calls at one place (each pass's visit its own
  builder call, `bake._Loop._calls`); an updater added on another object interleaves them,
  so the handle's draws on those frames can move;
- a set `lock_dir` written with `..` through a symbolic link: the key collapses the `..` as
  written, the lock reader follows the link, so it can share a stream with another lock
  directory's scene;
- numpy's legacy `seed()` with no seed sets the generator's key and keeps its position, so a
  draw after it also follows the module generator's earlier draws, as many on every run of
  the script."""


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
    """`n` bytes of draw `ordinal` under `key` (scene, frame part, place, the place's
    occurrence in the frame, callout: `bake.Builder._key`): SHAKE-256 of the key's parts, each
    as UTF-8 text, then the ordinal as 8 little-endian bytes, the parts separated by 0x1F.
    Pinned by a test: a change here changes every served draw."""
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

_SEED_CODE = random.Random.seed.__code__
_SYSTEM_SEED = types.FunctionType(_SEED_CODE, random.__dict__, "seed", random.Random.seed.__defaults__,
                                  random.Random.seed.__closure__)  # the original, callable beside the swap
_HAS_GETRANDOM = hasattr(os, "getrandom")
# what `_install` replaced, given back by `_restore`, and what a draw passes through to: the
# values there when the first call opened (a wrapper or a mock installed since import
# included); kept after a restore, for a thread that looked a patch up just before it
_REPLACED: dict = {"random._urandom": random._urandom, "os.urandom": os.urandom, "seed": _SEED_CODE,
                   **({"os.getrandom": os.getrandom} if _HAS_GETRANDOM else {})}
_INSTALLED = [False]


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
    """`os.urandom` while the patches are in force."""
    k = getattr(_THREAD, "open", None)
    if k is None or _for_identity(1):
        return _REPLACED["os.urandom"](n)
    return k.take(n)


def _random_urandom(n: int) -> bytes:
    """`random._urandom` while the patches are in force."""
    k = getattr(_THREAD, "open", None)
    if k is None or _for_identity(1):
        return _REPLACED["random._urandom"](n)
    return k.take(n)


def _getrandom(size: int, flags: int = 0) -> bytes:
    """`os.getrandom` while the patches are in force (where the system has it)."""
    k = getattr(_THREAD, "open", None)
    if k is None or _for_identity(1):
        return _REPLACED["os.getrandom"](size, flags)
    return k.take(size)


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
    """Under `_LOCK`: keeps what is there, then patches it."""
    global _SYSTEM_SEED
    _INSTALLED[0] = True
    _REPLACED.update({"random._urandom": random._urandom, "os.urandom": os.urandom,
                      "seed": random.Random.seed.__code__})
    _SYSTEM_SEED = types.FunctionType(_REPLACED["seed"], random.__dict__, "seed", random.Random.seed.__defaults__,
                                      random.Random.seed.__closure__)
    if _HAS_GETRANDOM:
        _REPLACED["os.getrandom"] = os.getrandom
        os.getrandom = _getrandom
    random._urandom = _random_urandom
    os.urandom = _urandom
    random.Random.seed.__code__ = _SWAPPED_SEED


def _restore() -> None:
    """Under `_LOCK`: gives back what `_install` replaced."""
    if not _INSTALLED[0]:
        return
    _INSTALLED[0] = False
    random._urandom = _REPLACED["random._urandom"]
    os.urandom = _REPLACED["os.urandom"]
    random.Random.seed.__code__ = _REPLACED["seed"]
    if "os.getrandom" in _REPLACED:
        os.getrandom = _REPLACED["os.getrandom"]


@contextlib.contextmanager
def serving(key: tuple):
    """Serves this thread's OS-entropy draws from `key`'s stream while it is open (one baked
    call), from its first draw unless the call goes on from a later one (`go_on`). The patches
    are put in force by the first call open in any thread and restored by the last, on every
    exit."""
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


def drawn() -> int:
    """How many draws this thread's open baked call has taken from its stream (`serving`)."""
    return _THREAD.open.drawn


def go_on(n: int) -> None:
    """This thread's open baked call draws on from draw `n` of its stream: a later call of one
    run of calls at one place, whose calls draw from the run's one stream in turn, as one call's
    (`bake._Loop._calls`: a run's visits, each its own builder call)."""
    _THREAD.open.drawn = n
