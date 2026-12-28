"""Results kept between runs: `@P.cached` on a function of the script that only computes.

An edit runs the whole script again, a simulation of half a minute included. A function marked so is computed once,
and later runs read what it gave, until something it computes from changes: its code, the values and functions of the
script it reads, in whatever file, its arguments, or an installed package (contents.py). What it printed and warned of
is said again. Unlike `functools.cache` it sees a change of a global, and it lasts.

    @P.cached
    def liquid(steps): ...    # numbers and arrays in, numbers and arrays out

Mark the function that takes seconds, not one it calls ten thousand times: looking a result up takes a fraction of a
millisecond, and longer for large arguments.

What it gives is numbers, arrays, text, and lists, dicts, sets and the script's own objects of them; its arrays can't
be written to (`.copy()` them). A function that can't be kept runs as if it weren't marked, and the run says why: one
that uses the scene or its objects, reads the clock, a file or chance, sets a global, or changes what it was given.
Read a file outside it and pass what it holds; draw from a generator of its own, `np.random.default_rng(7)`.

Not seen: the time, the environment or the system's state read inside a package; whether a file is there; a generator
seeded with None; what C code prints or reads, or a pool of threads that was at work before; and a result that varies
though nothing it computes from does, as when threads add in the order they end. With `PALLADION_CACHED=check` every result found is computed again, and one whose bytes are others ends the
run with `ResultDiffers`.

The files are under the cache root's `results/` (store.py). `--no-cache` neither reads nor writes them. A package made
from a kept result is the one that the script makes without it (docs/doperpowers/specs/2026-12-23-kept-results-design.md).
"""

from __future__ import annotations

import contextlib
import functools
import os
import sys
import threading
import time
import types
import warnings
from dataclasses import dataclass, field
from pathlib import Path

from . import contents
from .contents import Inputs, Refused, of_the_author, shared

__all__ = ["cached"]


class ResultDiffers(Exception):
    """A function marked `P.cached` gave another result from the same inputs."""


@dataclass
class _Told:
    """What a run did with one marked function."""

    name: str
    at: str
    store: object  # None: nothing is kept
    found: int = 0
    computed: int = 0
    saved: float = 0.0  # the seconds that computing what was found took, once
    computing: float = 0.0
    looking: float = 0.0  # digests and files
    changed: list[str] | None = None  # why the first that was computed was; None: it is new
    refused: list[str] = field(default_factory=list)

    def costs(self) -> bool:
        """Whether looking its results up takes longer than computing them: from then on in this run it is just called."""
        return self.looking > 1 and self.looking > 2 * (self.saved + self.computing)


_told: dict[types.FunctionType, _Told] = {}


def cached(f):
    """Keeps what `f` gives between runs, by the content of all it computes from: for a slow function of numbers.
    (palladion/results says what may be kept.)

        @P.cached
        def liquid(steps): ...
    """
    if not isinstance(f, types.FunctionType):
        raise TypeError(f"P.cached marks a function: write @P.cached right above its def, under any other mark, not on {f!r}")

    @functools.wraps(f)
    def kept(*args, **kwargs):
        return _call(kept, f, args, kwargs)

    contents.kept[kept] = f
    return kept


def _call(mark, f, args, kwargs):
    from .store import Packed

    told = _told.get(f)
    if told is None:
        told = _told.setdefault(f, _Told(f.__qualname__.replace("<locals>.", ""), f"{os.path.basename(f.__code__.co_filename)}:"
                                         f"{f.__code__.co_firstlineno}", _store(f)))
    if told.costs():
        return f(*args, **kwargs)
    began, store, check, found, path = time.perf_counter(), told.store, os.environ.get("PALLADION_CACHED") == "check", None, None
    with _hushed():
        try:
            inputs = _inputs(mark, args, kwargs)
        except Refused as e:
            _refuse(told, e)
            inputs = None
        if inputs and store:
            path = store.path(f.__name__, inputs.key)
            if (found := store.load(path)) and not check:
                try:
                    result = found[1].result()
                except Exception:  # noqa: BLE001 - a class it needs is gone: as good as none
                    found = None
            if not found and not told.computed:
                told.changed = store.nearest(f.__name__, inputs.parts)
        before, modules = shared(), len(sys.modules)
    told.looking += time.perf_counter() - began
    if inputs is None:
        return f(*args, **kwargs)
    if found and not check:
        _say_again(found[0]["said"])
        told.found += 1
        told.saved += found[0]["seconds"]
        return result
    told.computed += 1
    with _Recording() as heard:
        began = time.perf_counter()
        result = f(*args, **kwargs)
        seconds = time.perf_counter() - began
    told.computing += seconds
    began = time.perf_counter()
    with _hushed():
        try:
            if heard.reached:
                raise Refused(heard.reached[0])
            for (name, was), (_, now) in zip(before, shared()):
                if was != now and not (name.startswith("the filters") and len(sys.modules) > modules):  # an import's own
                    raise Refused((_DRAWS if "generator" in name else _CHANGES).format(name))
            _unchanged(inputs, mark, args, kwargs)
            packed = Packed.of(result, inputs)
            if found:
                _compare(told, found[1], packed)
            elif path:
                store.save(path, packed, inputs.parts, seconds, heard.said)
            result = packed.result()  # as every later run has it
        except Refused as e:
            _refuse(told, e)
    told.looking += time.perf_counter() - began
    return result


_DRAWS = ("it draws from {}, and what draws from that later would get other numbers on a run that read its result: make a "
          "generator inside it, np.random.default_rng(7)")


_CHANGES = "it changes {}, which a run that read its result would not"


_deep, _limit = 0, 0  # threads that make a key, and the recursion limit they found


def _inputs(mark, args, kwargs, before: Inputs | None = None) -> Inputs:
    global _deep, _limit
    with _lock:  # atoms that hold their neighbours are a chain as long as the crystal
        if not _deep:
            _limit = sys.getrecursionlimit()
            sys.setrecursionlimit(max(50_000, _limit))
        _deep += 1
    try:
        return Inputs(mark, args, kwargs, before)
    except Refused:
        raise
    except Exception as e:  # noqa: BLE001 - of whatever object it met: the script itself may do well with it
        raise Refused(f"what it computes from can't be read ({type(e).__name__}: {e})") from None
    finally:
        with _lock:
            _deep -= 1
            if not _deep:
                sys.setrecursionlimit(_limit)


def _unchanged(inputs: Inputs, mark, args, kwargs) -> None:
    if changed := inputs.changed(_inputs(mark, args, kwargs, inputs)):
        what = changed[0]
        if inputs.kinds.get(what) is sys.modules["numpy"].random.Generator:
            raise Refused(_DRAWS.format(what))
        raise Refused(_CHANGES.format(what))


def _refuse(told: _Told, e: Refused) -> None:
    if str(e) not in told.refused:
        told.refused.append(str(e))


def _compare(told: _Told, kept, now) -> None:
    """`PALLADION_CACHED=check`: the two results by their bytes, dicts and lists by what they hold."""
    def digests(result) -> bytes:
        i = Inputs.__new__(Inputs)
        i._empty(None)
        i.kinds = {}
        i._part("it", result.result())
        return i.parts["it"]

    if digests(kept) == digests(now):
        return
    others = sum(a[0] != b[0] or a[2] != b[2] for a, b in zip(kept.arrays, now.arrays))
    raise ResultDiffers(f"{told.name} ({told.at}) computed again from the same inputs gives another result than the one kept"
                        f"{f': {others} of its {len(now.arrays)} arrays differ' if others else ''}. Take the mark off, or "
                        "make it give the same every time")


# ------------------------------------------------------------------ the store of this run

_stores: dict[Path, object] = {}


@functools.cache
def _processor() -> tuple:
    try:
        from numpy._core._multiarray_umath import __cpu_features__ as features
    except ImportError:
        features = {}
    return os.uname().machine, sorted(k for k, on in features.items() if on)


def arithmetic() -> tuple:
    """What the last bits of NumPy's numbers go by, and what it does where they leave its range: for the key of a `by_content`
    whose result it computes."""
    import numpy as np

    return np.__version__, *_processor(), sorted(np.geterr().items())


def by_content(kind: str, key: str, make):
    """What `make()` gives, which follows from what `key` is a digest of and from nothing else: read from the store where
    a run before this one made it. For the SDK's own slow steps, as `cached` is for a script's; each `kind` has a folder of
    its own beside `results/`, a quarter as large, so that it can't push out what took a script half a minute."""
    [(_, result)] = each_by_content(kind, [key], lambda _: [make()])
    return result


def each_by_content(kind: str, keys: list[str], make, sizes: list[int] | None = None, *, keeps: bool = True, of: list | None = None):
    """`by_content` for several keys, all different: yields each one's place in the list and its result, those that are kept first.
    `make(places)` gives at once what isn't, of `sizes` that together are at most _AT_ONCE. What doesn't fit into the store beside
    the others of the list isn't kept: written, it would push those out, and be pushed out itself, at every run. Without `keeps`
    none is. `of`: what each is made from; those of one thing are made at once, and its size counts once."""
    from .store import Packed, holds

    checks, kept, missing, room, wrote = os.environ.get("PALLADION_CACHED") == "check", None, [], 0.0, False
    with _hushed():
        if keeps and (beside := _store()):
            kept, room = beside.beside(kind, .25), .25 * holds()

    def there(k: int):
        """What is kept of it and the result it makes; None where there is none, or a class it needs is gone."""
        with _hushed(), contextlib.suppress(Exception):
            if kept and (found := kept.load(kept.path(kind, keys[k]))):
                return found[1], found[1].result()
        return None

    def packed(k: int, result, seconds: float):
        """`result` as later runs have it, kept where it fits."""
        nonlocal room, wrote
        known = there(k) if checks else None
        # A check keeps nothing new, which could push out what it compares the next one with.
        if kept is None or not known and (checks or getattr(result, "nbytes", 0) > room):
            return result
        with _hushed(), contextlib.suppress(Refused):  # of a store that can't be written to: then it is made each time
            pack = Packed.of(result, None)
            if known and (pack.arrays, pack.body) != (known[0].arrays, known[0].body):
                raise ResultDiffers(f"one of the {kind} made again from the same bytes gives another result than the one kept, "
                                    f"{kept.path(kind, keys[k])}")
            if not known and pack.size() <= room:
                kept.save(kept.path(kind, keys[k]), pack, {}, seconds, [])
                room, wrote = room - pack.size(), True
            return pack.result()
        return result

    for k in range(len(keys)):
        if checks or (found := there(k)) is None:
            missing.append(k)
        else:
            room -= found[0].size()
            yield k, found[1]
            found = None  # not held while others are made
    try:
        alike: dict = {}
        for k in missing:
            alike.setdefault(k if of is None else of[k], []).append(k)
        waiting = list(alike.values())
        while waiting:
            some, size = [], 0
            while waiting and (not some or size + (sizes[waiting[0][0]] if sizes else 0) <= _AT_ONCE):
                size += sizes[waiting[0][0]] if sizes else 0
                some += waiting.pop(0)
            began = time.perf_counter()
            made = list(make(some))
            if len(made) != len(some):
                raise ValueError(f"{len(made)} {kind} were made of {len(some)}")
            seconds = (time.perf_counter() - began) / len(some)
            while some:  # each is let go before the next ones are made
                k = some.pop()
                yield k, packed(k, made.pop(), seconds)
    finally:
        if wrote and len(keys) > 1:  # it reads the whole directory: too much for each of many that are made alone
            with _hushed():
                kept.settle(.25 * holds())


_AT_ONCE = 1 << 29  # bytes


def kept_bytes(kind: str, key: str) -> bytes | None:
    """The file that `keep_bytes` left under this key; None where there is none, or where nothing kept is to be used. Whoever reads it must be able to tell
    a file that is damaged."""
    with _hushed():
        if (beside := _store()) is None or os.environ.get("PALLADION_CACHED") == "check":
            return None
        path = beside.beside(kind, .25).path(kind, key)
        try:
            data = path.read_bytes()
        except OSError:
            return None
        with contextlib.suppress(OSError):
            os.utime(path)  # when it was last used
        return data


def keep_bytes(kind: str, key: str, data: bytes) -> None:
    """Keeps these for later runs, as `by_content` does, for what tells itself in bytes of its own; where nothing can be kept, nothing is."""
    with _hushed(), contextlib.suppress(Refused):
        if (beside := _store()) is not None:
            store = beside.beside(kind, .25)
            store.write(store.path(kind, key), [data])


def _store(f=None):
    """The store of the project the script is in; None under `--no-cache`, or where it may hold nothing. `f`: a function
    whose file stands for the script where none runs."""
    from palladion.client import Roots
    from palladion.core.invocation import scene_script
    from palladion.runner import FlagError, _project_root, main_flags

    from .store import Store, holds

    if not holds():
        return None
    script = scene_script()
    if script is not None:
        try:
            if main_flags(strict=False).no_cache:
                return None
        except FlagError:  # the run will say so
            pass
    if script is None and f is None:
        return None
    home = (script or Path(f.__code__.co_filename).resolve()).parent
    if home not in _stores:
        _stores[home] = Store(Roots.for_project(_project_root(home)).cache / "results")
    return _stores[home]


def kept_by(kind: str, by: tuple, make, *files):
    """`by_content` of numbers and arrays: `by`, all that `make()` works from, whose text tells it apart and whose arrays are told by their bytes, and the
    text of `files`, the modules that make it."""
    import hashlib

    import numpy as np
    import scipy

    name = hashlib.sha256(f"{np.__version__} {scipy.__version__} ".encode())
    for f in files:
        name.update(Path(f).read_bytes())
    for v in by:
        name.update(f"{v.dtype} {v.shape} ".encode() + v.tobytes() if isinstance(v, np.ndarray) else repr(v).encode() + b"|")
    return by_content(kind, name.hexdigest()[:40], make)


# ------------------------------------------------------------------ what a function says and reaches for

_active: list[_Recording] = []  # in every thread
_mine = threading.local()  # .all: this thread's; .quiet: `_hushed`
_lock = threading.Lock()
_listening = False
_REACHES = {"open": "it reads {}: read it outside and pass what it holds", "os.listdir": "it lists the directory {}",
            "os.scandir": "it lists the directory {}", "glob.glob": "it looks for files, {}",
            "subprocess.Popen": "it runs {}", "os.system": "it runs {}", "socket.connect": "it asks another computer",
            "sqlite3.connect": "it reads the database {}", "os.mkdir": "it makes the directory {}", "os.remove": "it removes {}",
            "_thread.start_new_thread": ""}


def _hearing() -> list[_Recording]:
    """The recordings that what this thread does belongs to: its own, and those of the function that started it."""
    thread = threading._active.get(threading.get_ident())  # `current_thread` makes one where there is none
    return [*getattr(thread, "_palladion_heard_by", ()), *getattr(_mine, "all", ())]


@contextlib.contextmanager
def _hushed():
    """What this thread does meanwhile is not the function's: the store's own work, or a warning's text."""
    was, _mine.quiet = getattr(_mine, "quiet", False), True
    try:
        yield
    finally:
        _mine.quiet = was


def _listen(event: str, args: tuple) -> None:
    """Python's own word of what it opens and starts (`sys.addaudithook`), by whatever library it is asked."""
    if not _active or event not in _REACHES or getattr(_mine, "quiet", False):
        return
    what = args[0] if args else ""
    if event == "_thread.start_new_thread":
        if isinstance(thread := getattr(what, "__self__", None), threading.Thread) and (heard := _hearing()):
            thread._palladion_heard_by = heard
        return
    if event in ("open", "os.listdir", "os.scandir", "os.mkdir", "os.remove"):
        if not isinstance(what, (str, bytes, os.PathLike)):  # a descriptor
            return
        what = os.path.abspath(os.fsdecode(what))
        if what.startswith(("/dev/null", "/proc/", "/sys/")) or what.endswith((".py", ".pyc")) or not of_the_author(what) \
                or _importing(sys._getframe(1)):
            return
        what = os.path.basename(what)
    for r in _hearing():
        r.reached.append(_REACHES[event].format(what))


def _importing(frame) -> bool:
    """Whether an import that the function makes is under way: what a package reads then is its own."""
    while frame is not None and frame.f_code is not _call.__code__:
        if frame.f_code.co_filename.startswith("<frozen importlib"):
            return True
        frame = frame.f_back
    return False


class _Heard:
    """A standard stream while kept functions run, which hears what they write."""

    def __init__(self, stream, name: str):
        self._stream, self._name = stream, name

    def write(self, text):
        if not getattr(_mine, "quiet", False):
            for r in _hearing():
                r.said.append((self._name, text))
        return self._stream.write(text)

    def writelines(self, lines):
        for line in lines:
            self.write(line)

    def __getattr__(self, name):
        return getattr(self._stream, name)


class _Recording:
    """What a function prints, warns of and reaches for while it runs."""

    _was: tuple = ()  # the streams and the way to show a warning, while there is a recording; and what stands in their place
    _now: tuple = ()

    def __enter__(self):
        global _listening
        self.said, self.reached = [], []
        with _lock:
            if not _listening:
                sys.addaudithook(_listen)
                _listening = True
            if not _active:
                show = warnings.showwarning
                _Recording._was = sys.stdout, sys.stderr, show
                _Recording._now = _Heard(sys.stdout, "stdout"), _Heard(sys.stderr, "stderr"), functools.partial(_warned, show)
                sys.stdout, sys.stderr, warnings.showwarning = _Recording._now
            _active.append(self)
        if not hasattr(_mine, "all"):
            _mine.all = []
        _mine.all.append(self)
        self._quiet, _mine.quiet = getattr(_mine, "quiet", False), False
        return self

    def __exit__(self, *_):
        _mine.all.remove(self)
        _mine.quiet = self._quiet
        with _lock:
            _active.remove(self)
            if not _active:
                for (home, name), was, now in zip(((sys, "stdout"), (sys, "stderr"), (warnings, "showwarning")),
                                                  _Recording._was, _Recording._now):
                    if getattr(home, name) is now:  # and not another that the function has put there
                        setattr(home, name, was)


def _warned(show, message, category, filename, lineno, file=None, line=None):
    with _hushed():
        show(message, category, filename, lineno, file, line)
    for r in _hearing():
        r.said.append(("warning", (str(message), category, filename, lineno)))


def _say_again(said: list) -> None:
    for where, what in said:
        if where == "warning":
            warnings.warn_explicit(*what)
        else:
            getattr(sys, where).write(what)


# ------------------------------------------------------------------ what the run says of it

def begin() -> None:
    """Forgets what was said and done so far."""
    _told.clear()


def end() -> dict:
    """Prints what the marked functions saved and which can't be kept: the report's `cached`, or nothing."""
    if not _told:
        return {}
    good, rows = [], []
    for t in _told.values():
        rows.append({"function": t.name, "at": t.at, "found": t.found, "computed": t.computed, "saved": round(t.saved, 3),
                     "computing": round(t.computing, 3), "looking": round(t.looking, 3), "changed": t.changed,
                     "refused": t.refused})
        if t.refused:
            print(f"palladion: P.cached can't keep {t.name} ({t.at}): {t.refused[0]}", file=sys.stderr)
        elif t.costs():
            print(f"palladion: P.cached costs {t.name} ({t.at}) more than it saves: its first {t.found + t.computed} calls take "
                  f"{t.saved + t.computing:.1f} s to compute and took {t.looking:.1f} s to look up, so the others were just made. "
                  "Mark what calls it instead", file=sys.stderr)
        elif t.computing >= 1 or t.saved >= 1:
            parts = [f"{t.saved:.1f} s saved"] if t.saved >= 1 else []
            if t.computing >= 1:
                parts.append(f"{t.computing:.1f} s computed{_because(t.changed)}")
            good.append(f"{t.name} {' and '.join(parts)}")
    if good:
        print(f"palladion: cached: {'; '.join(good)}", file=sys.stderr, flush=True)
    begin()
    return {"cached": rows}


def _because(changed: list[str] | None) -> str:
    """Why the first result asked for was not there."""
    if not changed:
        return ""
    more = f" and {len(changed) - 3} more" if len(changed) > 3 else ""
    return f" because {', '.join(changed[:3])}{more} changed"


def explain(error: ValueError) -> None:
    """Adds to an error of NumPy's, that an array can't be written to, what made it so."""
    if any(t.found or t.computed for t in _told.values()):
        error.add_note("What a function marked @P.cached gives can't be written to: .copy() it first.")


def marked() -> set[str]:
    """Where the marked functions that ran are: `scene.py:169`."""
    return {t.at for t in _told.values()}
