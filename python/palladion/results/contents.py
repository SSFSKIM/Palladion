"""What a function computes from, as digests: the key of a kept result (palladion/results).

`Inputs(f, args, kwargs)` reads `f`'s compiled code, and from it which names it uses, and goes on through every
function, class and module of the author's that it reaches, in whatever file. What it finds is told apart by name
(`parts`), so that a change can be named: "LEVEL", "style.WIDTH", "the argument k". What has no content that can be
compared, or gives another answer at every run, is refused by name.

- The author's code counts by its bytecode, without lines, remarks and docstrings; its values by their whole content.
  A set counts without its order, which differs from run to run; a dict with it.
- `module.name` counts as that one value, so a change elsewhere in the module is none.
- An installed package counts by its files' sizes and dates, the SDK's functions by the SDK's own source text. All
  packages installed count by name and version, because one computes with another.
- So do Python, the processor and the number of threads: the last bits of a sum may depend on them.
"""

from __future__ import annotations

import builtins
import copyreg
import functools
import hashlib
import importlib.util
import os
import pickle
import random
import sys
import types
import warnings
import weakref
from array import array
from pathlib import Path

import numpy as np

from palladion.core.watch import of_the_author

SDK = Path(__file__).resolve().parents[1]
# The SDK's functions that compute numbers from numbers. Any other makes, reads or changes a scene.
NUMERIC = ("palladion.theme", "palladion.rate", "palladion.mobject.helpers", "palladion.plot._ranges")
NOT_THE_SCRIPTS = {"time": "the clock", "secrets": "chance", "uuid": "chance", "os": "the system", "sys": "the process",
                   "platform": "the system", "locale": "the system", "importlib": "whatever module it names",
                   "inspect": "code itself", "traceback": "code itself", "gc": "the process"}
ALLOWED = {"os.path.join", "os.path.basename", "os.path.dirname", "os.path.split", "os.path.splitext", "os.path.normpath",
           "sys.float_info", "sys.maxsize", "sys.stdout", "sys.stderr", "sys.byteorder"}
NOW = {"now", "today", "utcnow"}
SHARED = random._inst  # what `random.random` and the others draw from
PLAIN = (bool, int, float, complex, str, bytes, tuple, list, dict, set, np.ndarray)
UNSEEN = {"input", "eval", "exec", "globals", "locals", "vars", "id", "hash", "__import__"}  # builtins
# Attributes: what they give of a class or a function is not in its digest, or is of a file.
UNREAD = {"__subclasses__": "looks for the subclasses there are", "__doc__": "reads a docstring", "__globals__": "reads code itself",
          "__code__": "reads code itself", "__closure__": "reads code itself", "is_file": "looks for a file",
          "is_dir": "looks for a file"}
SEEDED = {"default_rng", "RandomState", "SeedSequence", "PCG64", "PCG64DXSM", "MT19937", "Philox", "SFC64", "Random", "SystemRandom"}
CLASS_MACHINERY = {"__module__", "__dict__", "__weakref__", "__doc__", "__qualname__", "__firstlineno__",
                   "__static_attributes__", "__annotations__", "__abstractmethods__", "_abc_impl", "__dataclass_fields__",
                   "__dataclass_params__", "__match_args__", "__orig_bases__", "__parameters__", "__annotate__",
                   "__annotations_cache__", "__slotnames__", "__hash__"}


class Refused(Exception):
    """Why a function can't be kept, in words that follow its name."""


# ------------------------------------------------------------------ arrays

_given: dict[int, tuple] = {}  # arrays that kept functions gave: id -> (weak reference, form, digest)


def form(a: np.ndarray) -> tuple:
    """How its bytes are read: NumPy adds in the order in which the numbers lie, and computes otherwise over gaps."""
    return np.lib.format.dtype_to_descr(a.dtype), a.shape, a.strides


def remember(a: np.ndarray, digest: bytes) -> None:
    """The digest of an array whose bytes nothing can write to. Its shape can still be set."""
    key = id(a)
    _given[key] = weakref.ref(a, lambda _: _given.pop(key, None)), form(a), digest


def of_array(a: np.ndarray) -> bytes:
    """The digest of its form and its bytes."""
    known = _given.get(id(a))
    if known is not None and known[0]() is a and known[1] == form(a):
        return known[2]
    h = hashlib.blake2b(repr(form(a)).encode(), digest_size=20)
    h.update(as_it_lies(a))
    return h.digest()


def packed(a: np.ndarray) -> np.ndarray:
    """`a`, or where it has gaps a copy without them, its axes in the same order."""
    return a if a.flags.c_contiguous or a.flags.f_contiguous else a.copy(order="K")


def as_it_lies(a: np.ndarray) -> np.ndarray:
    """Its bytes in the order of `packed(a)`'s memory."""
    if not a.nbytes:
        return np.empty(0, np.uint8)
    a = packed(a)
    if not a.flags.c_contiguous:
        a = a.transpose(sorted(range(a.ndim), key=lambda i: -a.strides[i]))
    return a.reshape(-1).view(np.uint8)


# ------------------------------------------------------------------ code

class _Code:
    """What a function's code says: its digest; the names it takes from its module, each with the chains of
    attributes it reads of it; the modules it imports; and what in it can't be kept."""

    def __init__(self, code: types.CodeType, doc: str | None):
        import dis

        self.reads: dict[str, dict[tuple, None]] = {}
        self.imports: dict[tuple, None] = {}
        self.attributes: set[str] = set()
        self.wrong = ""
        self.h = hashlib.blake2b(digest_size=20)
        self._dis, self._constants = dis, Inputs.__new__(Inputs)
        self._constants._empty(self.h)
        self._one(code, doc)
        self.digest = self.h.digest()
        del self._dis, self._constants, self.h

    def _one(self, code, doc) -> None:
        arguments = code.co_argcount + code.co_kwonlyargcount + bool(code.co_flags & 4) + bool(code.co_flags & 8)
        self.h.update(repr((code.co_code, code.co_flags & 0xffff, code.co_argcount, code.co_kwonlyargcount,
                            code.co_posonlyargcount, code.co_varnames[:arguments], code.co_names, code.co_freevars,
                            code.co_cellvars, code.co_exceptiontable)).encode())
        for i, constant in enumerate(code.co_consts):
            if isinstance(constant, types.CodeType):
                self._one(constant, None)
            elif not (i == 0 and doc is not None and constant == doc):
                self._constants.value(constant)
        self._instructions([i for i in self._dis.get_instructions(code) if i.opname not in ("PUSH_NULL", "PRECALL", "EXTENDED_ARG")])

    def _instructions(self, all_of_them) -> None:
        for i, now in enumerate(all_of_them):
            op, name = now.opname, now.argval
            if op in ("STORE_GLOBAL", "DELETE_GLOBAL"):
                self.wrong = self.wrong or f"it sets the global {name}"
            elif op in ("LOAD_GLOBAL", "LOAD_NAME", "LOAD_FROM_DICT_OR_GLOBALS"):
                chain = []
                for after in all_of_them[i + 1:]:
                    if after.opname not in ("LOAD_ATTR", "LOAD_METHOD"):
                        break
                    chain.append(after.argval)
                self.reads.setdefault(name, {})[tuple(chain)] = None
            elif op in ("LOAD_ATTR", "LOAD_METHOD"):
                self.attributes.add(name)
                if name in UNREAD:
                    self.wrong = self.wrong or f"it {UNREAD[name]} (.{name}), which its digest does not hold"
            elif op == "IMPORT_NAME":
                names, level = all_of_them[i - 1].argval, all_of_them[i - 2].argval
                self.imports[name, level or 0, tuple(names or ())] = None
            if op in ("LOAD_GLOBAL", "LOAD_ATTR", "LOAD_METHOD", "LOAD_FAST", "LOAD_DEREF") and name in SEEDED \
                    and i + 1 < len(all_of_them) and all_of_them[i + 1].opname == "CALL" and all_of_them[i + 1].arg == 0:
                self.wrong = self.wrong or f"it draws a new seed at every run: give {name} a number"


_codes: dict[types.CodeType, _Code] = {}
_homes: dict[int, tuple] = {}  # of ufuncs and the like, known by name alone: the module that has it under that name


def _code(f: types.FunctionType) -> _Code:
    c = f.__code__
    found = _codes.get(c)
    if found is None:
        found = _codes[c] = _Code(c, f.__doc__)
    return found


# ------------------------------------------------------------------ what is installed

def _places(top: str) -> list[str]:
    """The directories of a top-level package, or the one file it is; none that Python itself holds. Nothing is loaded."""
    try:
        spec = importlib.util.find_spec(top)
    except (ImportError, ValueError):
        spec = None
    if spec is None:
        return []
    return [*(spec.submodule_search_locations or ())] or [spec.origin] * bool(spec.has_location)


@functools.cache
def _files(top: str) -> bytes:
    """A top-level package's files as they lie: names, sizes, dates."""
    places = _places(top)
    places += [p + ".libs" for p in places if os.path.isdir(p + ".libs")]  # a wheel's own BLAS
    h = hashlib.blake2b(digest_size=20)
    for place in places:
        walk = [(place, [], [""])] if os.path.isfile(place) else os.walk(place)
        for d, below, names in walk:
            below[:] = sorted(b for b in below if b not in ("__pycache__", "tests"))
            for n in sorted(names):
                file = os.path.join(d, n) if n else d
                s = os.stat(file)
                h.update(f"{file}\0{s.st_size}\0{s.st_mtime_ns}\0".encode("utf-8", "surrogateescape"))
    return h.digest()


@functools.cache
def _sdk() -> bytes:
    h = hashlib.blake2b(digest_size=20)
    for p in sorted(SDK.rglob("*.py")):
        if "tests" not in p.relative_to(SDK).parts:
            h.update(f"{p.relative_to(SDK)}\0".encode() + p.read_bytes() + b"\0")
    return h.digest()


@functools.cache
def _computer() -> dict[str, bytes]:
    """Digests of Python, its packages, and what NumPy and its BLAS choose their code and their threads by."""
    installed = sorted({n for d in sys.path if os.path.basename(d) in ("site-packages", "dist-packages") and os.path.isdir(d)
                        for n in os.listdir(d) if n.endswith((".dist-info", ".egg-info"))})
    try:
        from numpy._core._multiarray_umath import __cpu_features__ as features
    except ImportError:
        features = {}
    try:
        processors = len(os.sched_getaffinity(0))
    except AttributeError:  # macOS
        processors = os.cpu_count()
    threads = {k: v for k, v in sorted(os.environ.items()) if k.endswith("_NUM_THREADS") or k.startswith("NPY_")}
    parts = {"the installed packages": (sys.version, installed, _files("numpy")),
             "the processor and its threads": (os.uname().machine, sorted(k for k, on in features.items() if on),
                                               processors, threads)}
    return {name: hashlib.blake2b(repr(part).encode(), digest_size=20).digest() for name, part in parts.items()}


def settings() -> tuple:
    """What a library computes by that is set in one place for all: name and value."""
    printing = np.get_printoptions()
    chosen = printing.pop("formatter", None)
    found = [("NumPy's error settings", repr(np.geterr())), ("NumPy's print options", (repr(printing), chosen))]
    if "decimal" in sys.modules:
        c = sys.modules["decimal"].getcontext()  # but for its flags, which say what has happened
        found.append(("decimal's context", repr((c.prec, c.rounding, c.Emin, c.Emax, c.capitals, c.clamp, c.traps))))
    if "mpmath" in sys.modules:
        found.append(("mpmath's precision", sys.modules["mpmath"].mp.prec))
    return tuple(found)


def shared() -> tuple:
    """What the whole process shares and a function may change without giving it: name and value. First the generators
    that everybody draws from."""
    found = [("NumPy's shared generator", _spread(np.random.get_state(legacy=False)))]
    found += [("random's shared generator", random.getstate()), ("the filters of warnings", list(warnings.filters))]
    return tuple(found)


def _spread(state: dict) -> str:
    return repr({**state, "state": {k: v.tobytes() if isinstance(v, np.ndarray) else v for k, v in state["state"].items()}})


# ------------------------------------------------------------------ values

def _installed(file: str) -> bool:
    """Whether code of this file is a package's or Python's own. Code made while the script runs, `<string>`, is not."""
    return not of_the_author(file) and (not file.startswith("<") or file.startswith("<frozen"))


def _authors(m: types.ModuleType) -> bool:
    """Whether a module is the author's: by its file, by its directories where it is a bare package, and one made while
    the script runs."""
    places = [m.__file__] if getattr(m, "__file__", None) else list(getattr(m, "__path__", ()))
    if places:
        return any(map(of_the_author, places))
    return m.__name__.partition(".")[0] not in sys.stdlib_module_names


class _Body:
    """An author's class as what it holds, where the class itself stands for its name."""

    def __init__(self, of: type):
        self.of = of


kept: dict[types.FunctionType, types.FunctionType] = {}  # what `P.cached` made -> the function it marks


def _set_on(mark: types.FunctionType) -> dict:
    """What the script has set on a marked function: `liquid.steps = 0`."""
    return {k: x for k, x in vars(mark).items() if k != "__wrapped__"}


def _by_name(x) -> str | None:
    """The module that a class or a function of an installed package's or of Python's is in, there under its own name."""
    for name in {x.__module__, x.__globals__.get("__name__") if isinstance(x, types.FunctionType) else x.__module__}:
        found = sys.modules.get(name)
        if found is None or name == "__main__" or name.partition(".")[0] != "palladion" and _authors(found):
            continue
        for part in x.__qualname__.split("."):
            found = getattr(found, part, None)
        if found is x:
            return name
    return None


def vars_of(v) -> dict | None:
    try:
        return vars(v)
    except TypeError:  # it has none
        return None


def of_numbers(x) -> bool:
    """Whether its hash is the same in every process."""
    return type(x) in (int, float, bool, complex) or isinstance(x, np.number) or type(x) is tuple and all(map(of_numbers, x))


def _row(v) -> bytes | None:
    """A long list of floats, or of whole numbers, at once."""
    kinds = set(map(type, v))
    try:
        return b"d" + array("d", v).tobytes() if kinds == {float} else b"q" + array("q", v).tobytes() if kinds == {int} else None
    except OverflowError:
        return None


class Inputs:
    """The digests of everything `mark(*args, **kwargs)` computes from, by name (`parts`), and of them all (`key`), where
    `mark` is what `P.cached` made of a function. Given what they were `before` the function ran, what a library's object
    or a `cached_property` has since kept for itself is no change."""

    def __init__(self, mark: types.FunctionType, args: tuple, kwargs: dict, before: Inputs | None = None):
        self._empty(None)
        self.kinds: dict[str, type] = {}
        self.before = before
        f = kept[mark]
        self.parts.update(_computer())
        for name, value in settings():
            self._part(name, value)
        self._part("its code", f)
        self._part("an attribute set on it", _set_on(mark))
        names = f.__code__.co_varnames[:f.__code__.co_argcount]
        for i, a in enumerate(args):
            self._part(f"the argument {names[i] if i < len(names) else i + 1}", a)
        for name, a in kwargs.items():
            self._part(f"the argument {name}", a)
        while self.waiting:  # the classes reached, and what the functions reached read of their modules
            kind, *what = self.waiting.pop(0)
            kind(*what)
        h = hashlib.blake2b(digest_size=20)
        for name, digest in self.parts.items():
            h.update(name.encode() + b"\0" + digest)
        self.key = h.hexdigest()

    def _empty(self, h) -> None:
        self.h, self.parts, self.seen = h, {}, {}
        self.waiting, self.functions = [], set()  # to look into, and what was: functions and classes
        self.where: dict[str, tuple] = {}  # of the parts that are names of modules
        self.before, self.held = None, {}  # by an object's id, the names of what it holds and whether that is None

    def _part(self, name: str, value) -> None:
        self.h = hashlib.blake2b(digest_size=20)
        try:
            self.value(value)
        except Refused as e:
            raise Refused(str(e).replace("{it}", name)) from None
        except RecursionError:
            raise Refused(f"{name} is nested too deep") from None
        self.parts[name] = self.h.digest()
        self.kinds[name] = type(value)

    def changed(self, other: Inputs) -> list[str]:
        return [n for n in {**self.parts, **other.parts} if self.parts.get(n) != other.parts.get(n)]

    # Each below adds to `h`. `{it}` in a refusal is the part's name.

    def _put(self, kind: str, data=b"") -> None:
        data = data if isinstance(data, bytes) else str(data).encode("utf-8", "surrogatepass")
        self.h.update(f"{kind}:{len(data)}:".encode())
        self.h.update(data)

    def value(self, v) -> None:
        t = type(v)
        if v is None or v is Ellipsis or t is bool:
            self._put(t.__name__, repr(v))
        elif t is int:
            self._put("int", hex(v))
        elif t is float:
            self._put("float", v.hex())
        elif t is str or t is bytes:
            self._put(t.__name__, v)
        elif isinstance(v, np.generic) and not isinstance(v, np.object_):
            self._put("number", repr(np.lib.format.dtype_to_descr(v.dtype)))
            self._put("", v.tobytes())
        elif id(v) in self.seen:
            self._put("again", self.seen[id(v)][0])
        else:
            self.seen[id(v)] = len(self.seen), v  # held, so that no other object takes its id
            self._whole(v, t)

    def _whole(self, v, t: type) -> None:
        if t is np.ndarray and not v.dtype.hasobject:
            self._put("array", of_array(v))
        elif t is np.ndarray:
            self._put("objects", (v.shape, v.dtype))
            for x in v.reshape(-1).tolist():
                self.value(x)
        elif t is tuple or t is list:
            self._put(t.__name__, len(v))
            if len(v) > 32 and (numbers := _row(v)) is not None:
                self._put("", numbers)
                return
            for x in v:
                self.value(x)
        elif t is dict:
            self._put("dict", len(v))
            for k, x in v.items():
                self.value(k)
                self.value(x)
        elif t is set or t is frozenset:
            self._set(v, t)
        elif isinstance(v, types.FunctionType):
            self._function(v)
        elif isinstance(v, types.ModuleType):
            if _authors(v):
                raise Refused(f"{{it}} is the whole module {v.__name__}: read what you need of it by name, {v.__name__}.NAME")
            self._library(v.__name__, "")
        elif isinstance(v, type):
            self._class(v)
        elif t is _Body:
            self._attributes(v.of)
        elif isinstance(v, types.MethodType):
            self._put("method")
            self.value(v.__func__)
            self.value(v.__self__)
        elif isinstance(v, types.BuiltinFunctionType) and (v.__self__ is None or isinstance(v.__self__, types.ModuleType)):
            self._library(v.__module__ or "builtins", v.__qualname__)
        elif v is np.random.mtrand._rand or v is SHARED:
            self._put("shared generator")  # its state is the process's, and `shared` sees whether it is drawn from
        elif t is np.vectorize:  # but for the ufunc that it makes at its first call
            self.value([v.pyfunc, v.otypes, v.signature, v.excluded, v.cache])
        elif t.__name__ in ("KDTree", "cKDTree") and t.__module__.startswith("scipy.spatial"):  # its pickle has addresses
            self._put(t.__name__)
            self.value([v.data, v.leafsize, v.boxsize, v.indices, self._settled(v, t, vars_of(v) or {})])
        elif isinstance(v, functools._lru_cache_wrapper):
            self._put("cached", v.cache_parameters())
            self.value(v.__wrapped__)
        else:
            self._object(v, t)

    def _set(self, v, t: type) -> None:
        """Without its order, which differs from process to process; but numbers lie in the same one in each."""
        if all(map(of_numbers, v)):
            self._put(t.__name__ + " of numbers", len(v))
            for x in v:
                self.value(x)
            return
        whole, seen, members = self.h, self.seen, []
        for x in v:
            self.h, self.seen = hashlib.blake2b(digest_size=20), dict(seen)
            self.value(x)
            members.append(self.h.digest())
        self.h, self.seen = whole, seen
        self._put(t.__name__, b"".join(sorted(members)))

    def _object(self, v, t: type) -> None:
        """What it would be made of again from a pickle."""
        if (what := of_the_sdk(t)) is not None:
            raise Refused(f"{{it}} is {what}")
        own = vars_of(v)  # first: asking for it makes it, and a pickle then has it
        try:
            reduce = copyreg.dispatch_table.get(t)
            made = reduce(v) if reduce is not None else v.__reduce_ex__(5)
        except Exception:  # noqa: BLE001 - whatever it says, it can't be written down
            raise Refused(f"{{it}} is a {t.__qualname__}, whose content can't be read") from None
        if isinstance(made, str):
            home = _homes.get(id(v)) or _homes.setdefault(id(v), (pickle.whichmodule(v, made), v))
            if getattr(sys.modules.get(home[0]), made, None) is not v:
                raise Refused(f"{{it}} is a {t.__qualname__}, whose content can't be read")
            self._library(home[0], made)
            return
        self._put("object", len(made))
        self.value(made[0])
        self.value(made[1])
        if own is not None:
            settled, state = self._settled(v, t, own), made[2] if len(made) > 2 else None
            if state is None or isinstance(state, dict) and state.keys() == own.keys():
                self.value(list(settled.items()))
                made, own = (*made[:2], None, *made[3:]), None
            else:
                own = settled
        self.value(made[2] if len(made) > 2 else None)
        for items in made[3:5]:
            for x in items or ():
                self.value(x)
        for part in made[5:]:
            self.value(part)
        if own and not _by_name(t):  # a pickle may leave out what an author's object holds
            self.value(list(own.items()))

    def _settled(self, v, t: type, own: dict) -> dict:
        """What the object holds; of an installed package's, without what it has kept for itself since the function ran,
        under a private name or a `cached_property`."""
        self.held[id(v)] = {k: x is None for k, x in own.items()}
        was = self.before.held.get(id(v)) if self.before is not None else None
        if was is None:
            return own
        settled, library = {}, (home := _by_name(t)) and home.partition(".")[0] not in sys.stdlib_module_names
        for k, x in own.items():
            kept_there = isinstance(getattr(t, k, None), functools.cached_property)
            if library and k.startswith("_") and was.get(k):  # nothing before
                settled[k] = None
            elif k in was or not kept_there and not (library and k.startswith("_")):
                settled[k] = x
            elif not library:  # the function may have changed it in place
                raise Refused(f"it is the first to read .{k} of {{it}}, a cached_property: read that once before you call it")
        return settled

    def _function(self, f: types.FunctionType) -> None:
        if f in kept:
            self.value(_set_on(f))
            f = kept[f]
        module = f.__globals__.get("__name__") or ""  # where its code is: a decorator's may bear another's name
        if module.partition(".")[0] == "palladion":
            if not module.startswith(NUMERIC) or f.__name__ in ("set_theme", "random_bright_color"):
                raise Refused(f"it uses P.{'expr.' * module.startswith('palladion.expr')}{f.__name__}, which is of scenes: only "
                              "numbers can be kept")
            self._theme()
        elif not _installed(f.__code__.co_filename):
            code = _code(f)
            if code.wrong:
                raise Refused(code.wrong)
            self._put("function", f.__name__)
            self._put(f.__qualname__, code.digest)
            self._made_of(f)
            if f not in self.functions:
                self.functions.add(f)
                self.waiting.append((self._reads, f.__globals__, code))
            return
        if home := _by_name(f):
            self._library(home, f.__qualname__)
        else:  # made while the script runs, of what it was given: by a decorator, or `P.squish_rate_func`
            self._library(module, f.__code__.co_qualname)
            self._made_of(f)

    def _made_of(self, f: types.FunctionType) -> None:
        for x in (f.__defaults__, f.__kwdefaults__, *(vars(f).items() if vars(f) else ())):
            self.value(x)
        for cell in f.__closure__ or ():
            try:
                self.value(cell.cell_contents)
            except ValueError:
                self._put("empty")

    def _theme(self) -> None:
        if "the theme" not in self.parts:
            from palladion.theme import current_theme

            whole = self.h
            self._part("the theme", current_theme())
            self.h = whole

    def _class(self, c: type) -> None:
        if (what := of_the_sdk(c)) is not None:
            raise Refused(f"it uses P.{c.__name__}, which is of scenes: only numbers can be kept")
        if _by_name(c):
            self._library(c.__module__, c.__qualname__)
            return
        self._put("class", f"{c.__module__}.{c.__qualname__}")
        if c not in self.functions:
            self.functions.add(c)
            self.waiting.append((self._body, c))

    def _body(self, c: type) -> None:
        """An author's class, as a part of its own."""
        name = "the class " + (c.__qualname__ if c.__module__ == "__main__" else f"{c.__module__}.{c.__qualname__}")
        while name in self.parts:  # another of the same name: a function makes its class anew at each call
            name += "'"
        self._part(name, _Body(c))

    def _attributes(self, c: type) -> None:
        for base in (type(c), *c.__bases__):
            self.value(base)
        for name, x in vars(c).get("__annotations__", {}).items():
            self._put(name, x if isinstance(x, str) else getattr(x, "__qualname__", None) or repr(x))
        for name, x in vars(c).get("__dataclass_fields__", {}).items():
            self._put(name)
            self.value(dict(x.metadata))
        for name, x in vars(c).items():
            if name in CLASS_MACHINERY:
                continue
            self._put("attribute", name)
            if isinstance(x, property):
                made = x.fget, x.fset, x.fdel
            elif isinstance(x, (staticmethod, classmethod)):
                made = x.__func__,
            elif isinstance(x, functools.cached_property):
                made = x.func,
            elif isinstance(x, (types.MemberDescriptorType, types.GetSetDescriptorType)):
                made = ()
            else:
                made = x,
            for part in made:
                self.value(part)

    def _library(self, module: str, name: str) -> None:
        """Something of an installed package or of Python, by its name and the package's files."""
        whole = f"{module}.{name}" if name else module
        top = module.partition(".")[0]
        if top in NOT_THE_SCRIPTS and not (whole in ALLOWED or whole.replace("posixpath", "os.path") in ALLOWED or not name):
            raise Refused(f"it reads {NOT_THE_SCRIPTS[top]} ({whole}), which is another at every run")
        if module == "builtins" and name in UNSEEN:
            raise Refused(f"it calls {name}(), whose answer can't be foreseen")
        self._put("library", whole)
        if top not in sys.stdlib_module_names and top != "numpy":  # those count for all
            self._put("", _files(top) if top != "palladion" else _sdk())

    # ------------------------------------------- what a function reads of its module

    def _named(self, name: str, where: tuple, add) -> None:
        """A part of what lies at `where` (the names it is one of, its name there), once, by `add()`. Two that a script
        gives one name, an `import night as style` and a module `style`, are two."""
        while self.where.get(name, where) != where:
            name += "'"
        if name not in self.where:
            self.where[name] = where
            add(name)

    def _reads(self, names: dict, code: _Code) -> None:
        home = names.get("__name__", "")
        for name, chains in code.reads.items():
            for chain in chains:
                if name in names:
                    self._read(name if home == "__main__" else f"{home}.{name}", names, name, chain)
                elif hasattr(builtins, name):
                    if name in UNSEEN:
                        raise Refused(f"it calls {name}(), whose answer can't be foreseen")
                else:
                    self.parts[name] = b"absent"
        for module, level, wanted in code.imports:
            if module == "datetime" and NOW & code.attributes:
                raise Refused("it reads the clock (datetime), which is another at every run")
            self._import(module, level, wanted, names)

    def _read(self, name: str, names: dict, at: str, chain: tuple) -> None:
        """`names[at]`, called `name`, and of a module what `chain` reads of it."""
        config, v, where = getattr(sys.modules.get("palladion"), "config", None), names[at], (id(names), at)
        while chain and (isinstance(v, types.ModuleType) or v is config):
            if v is not config and v.__name__.partition(".")[0] != "palladion" and not _authors(v):
                break
            name, where = f"{name}.{chain[0]}", (id(v), chain[0])
            try:
                v, chain = getattr(v, chain[0]), chain[1:]
            except Exception:  # noqa: BLE001 - a name of Manim's says with an error of its own what to write
                raise Refused(f"it reads {name}, which is not there") from None
        if isinstance(v, types.ModuleType) and chain:  # a library's: its names are in the code
            whole = f"{name}.{'.'.join(chain)}"
            while len(chain) > 1 and isinstance(within := getattr(v, chain[0], None), types.ModuleType):
                v, chain = within, chain[1:]  # `scipy.ndimage.label` is of scipy.ndimage
            if chain[-1] in NOW and v.__name__ == "datetime":
                raise Refused(f"it reads the clock ({whole}), which is another at every run")
            self._named(whole, (id(v), chain), lambda name: self._of_library(name, v, chain[0]))
            return
        if getattr(v, "__module__", None) == "datetime" and NOW & set(chain):
            raise Refused(f"it reads the clock ({name}.{chain[0]}), which is another at every run")
        self._named(name, where, lambda name: self._part(name, v))

    def _of_library(self, name: str, module: types.ModuleType, what: str) -> None:
        self.h = hashlib.blake2b(digest_size=20)
        self._library(module.__name__.replace("posixpath", "os.path"), what)
        x = getattr(module, what, None)
        if type(x) in PLAIN or isinstance(x, types.FunctionType) and of_the_author(x.__code__.co_filename):
            self.value(x)  # a setting, or a function that the script has put there
        self.parts[name] = self.h.digest()

    def _import(self, module: str, level: int, wanted: tuple, names: dict) -> None:
        """What a function imports when it runs: nothing is loaded for it here but the author's own modules."""
        top = module.partition(".")[0]
        if level or top == "palladion" or top not in sys.stdlib_module_names and any(map(of_the_author, _places(top))):
            if not wanted or "*" in wanted:
                raise Refused(f"it imports {module} inside: import it at the top of the file")
            package = names.get("__package__") or names.get("__name__", "").rpartition(".")[0]
            try:
                found = importlib.import_module("." * level + module, package if level else None)
            except ImportError:  # which the function may expect
                self.parts[f"the module {module}"] = b"absent"
                return
            for x in wanted:
                if x in vars(found):
                    self._read(f"{module}.{x}", vars(found), x, ())
                else:
                    self.parts[f"{module}.{x}"] = b"absent"
            return
        if not wanted and top in NOT_THE_SCRIPTS:
            raise Refused(f"it reads {NOT_THE_SCRIPTS[top]} ({module}), which is another at every run")
        self.h = hashlib.blake2b(digest_size=20)
        for x in wanted or ("",):
            self._library(module, x)
        self.parts[f"{module} {' '.join(wanted)}"] = self.h.digest()


def of_the_sdk(t: type) -> str | None:
    """What an object of this type is where it is of a scene; None where it is only numbers."""
    for c in t.__mro__:
        module = c.__module__ or ""
        if module.partition(".")[0] == "palladion" and not module.startswith(NUMERIC):
            return f"an expression ({c.__name__})" if module.startswith("palladion.expr") else f"a P.{c.__name__}"
        if c.__name__ == "LiveColor" and module.startswith("palladion.theme"):
            return "a colour that follows a value"
    return None
