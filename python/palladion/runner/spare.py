"""The spare builder process: a Python that has loaded the SDK, holds no scene, and waits to
become one `python3 scene.py` run.

`palladion preview` keeps one through a small native keeper (cpp/daemon/cli/src/preview.h) and
gives it one script. It then is that run: the script executes in this process as `__main__`,
with the caller's arguments, environment, working directory and standard streams, and the
process ends with it. No process that has built a scene builds another, so nothing of an earlier
build can reach a later one.

This file is not imported: the keeper starts `python3 -c` on a line that executes it, with
`FRESH`, the names of the modules a Python has before its script runs. It uses the standard
library alone, so the SDK is loaded by the steps below and by nothing before them. What a script
sees is what a fresh Python gives it:

- What was loaded is kept out of `sys.modules` until something imports it (`_Kept`). An import is
  answered with the loaded module only if the script's own `sys.path` leads to the same file. So a
  script that puts another checkout's SDK first, or a `json.py` of its own, gets that one, from
  disk; and where such a module is one the SDK uses, the whole SDK is read from disk, to use it too.
  (Another build of numpy is the exception: one process cannot hold two, and numpy says so.)
- What `import palladion` alone does not load (`EXTRAS`) waits for its own import, so a script that
  forgot one fails here as it fails there. So does SciPy, whose parts are loaded where the last run
  used them (`SCIPY`): they take 0.1 to 0.6 s to load and 20 to 60 MB, and most scripts use none.
- The keeper gives a fresh run instead when a file read during the load has changed since
  (`_stamps`), or when the caller's Python, limits or start-up environment are not this process's.
- A traceback starts at the script's first line.

The keeper's end of the channel (file descriptor 3) reads lines, `file <inode> <size> <mtime ns>
<ctime ns> <path>`, then `ready`. It then sends the caller's inheritable descriptors with one
message: its length (8 bytes, little endian), then strings that each end in a NUL. They are the
working directory; the descriptors' numbers; the signals the caller ignores, `;`, those it
blocks; the script as the caller wrote it; the number of arguments; the arguments; and the
environment's `NAME=value` entries.

A film's run (palladion/copies.py) starts this file too, for all its scenes: its line also gives
`CHANNEL`, the descriptor's number, and `EACH`, how each run it sends is run (`_serve`). Where the
spare is given a film's script, it makes that process first, as a copy of itself (`_for_its_scenes`).
"""
import atexit
import fcntl
import gc
import importlib
import importlib.machinery
import os
import signal
import socket
import sys
import tempfile
import time
import types
import warnings

FRESH: set  # the keeper's line gives it
CHANNEL: int  # only a film's line gives these two
EACH: str

# What a run imports after `import palladion` and the runner, over the supported examples. One
# missing here is loaded from disk when it is asked for; one too many costs only memory. A module comes
# with all that the first here to load it brings, so what a script imports by itself comes first.
EXTRAS = ("palladion.narration", "palladion.runner.measure", "palladion.runner.first", "palladion.runner.early",
          "palladion.timeline.oneframe", "palladion.core.default_light",
          "palladion.timeline.view", "palladion.plot.camera", "palladion.generation", "palladion.generation.lock",
          "palladion.expr.containers", "palladion.timeline.lens", "palladion.timeline.shapes",
          "palladion.animation.captured", "palladion.animation.running", "palladion.animation.entropy", "palladion.animation.bake",
          "palladion.animation.callform", "palladion.timeline.script_state", "palladion.timeline.order",
          "palladion.timeline.settled", "palladion.timeline.asked", "palladion.timeline.regroup",
          "palladion.animation.follows", "palladion.animation.remove", "palladion.layout.moving_in", "ctypes.util",
          "numpy.ma",  # `np.unique` and others of numpy's load it
          "palladion.mobject.copying", "palladion.mobject.pose", "palladion.graph", "palladion.chart",
          "palladion.paint.edge", "palladion.paint.grain", "palladion.rig.joined", "palladion.core.reflections",
          "palladion_materializer.formats", "palladion_materializer.blobstore",
          "palladion.copies", "palladion.film.ahead", "palladion.film.run", "palladion.results.store")

# SciPy's packages, each after those it imports: what comes with one is then given by that one alone.
SCIPY = ("scipy", "scipy.constants", "scipy.linalg", "scipy.special", "scipy.fft", "scipy.fftpack", "scipy.sparse",
         "scipy.sparse.linalg", "scipy.sparse.csgraph", "scipy.spatial", "scipy.ndimage", "scipy.optimize",
         "scipy.integrate", "scipy.interpolate", "scipy.stats", "scipy.signal", "scipy.cluster", "scipy.io")


def _ours(name):
    return name.partition(".")[0].startswith("palladion")


_BY_FILE = set()  # the names of loaded modules that no path led to: the SDK's compiled parts, which it opens by their files


def _leads_to(name, module):
    """Whether `import name` on the path as it is now would load the file `module` came from."""
    file = getattr(module, "__file__", None)
    if file is None:
        return True  # built in: no path comes before it
    found = importlib.machinery.PathFinder.find_spec(name, None)
    if found is None and name in _BY_FILE:
        return True
    try:
        return found is not None and found.has_location and os.path.samefile(found.origin, file)
    except OSError:
        return False


def _home(module):
    """The directory whose listing holds a top-level module; None for one that is built in."""
    file = getattr(module, "__file__", None)
    if file is None:
        return None
    return os.path.dirname(os.path.dirname(file) if hasattr(module, "__path__") else file)


def _lead_to(modules):
    """`_leads_to` for every one of `modules` (by name), looking closer only at a name that some
    directory earlier on the path than the module's own lists: a hundred lookups take 30 ms."""
    left = {n: home for n, m in modules.items() if (home := _home(m)) is not None}
    for entry in sys.path:
        if not left:
            break
        try:
            listed = {f.partition(".")[0] for f in os.listdir(entry or ".")}
        except OSError:
            if os.path.exists(entry):
                break  # a zip file: its finder is asked
            continue
        for n in left.keys() & listed:
            if left[n] == entry or _leads_to(n, modules[n]):
                del left[n]
            else:
                return False
    return all(_leads_to(n, modules[n]) for n in left)


class _Kept:
    """Loaded modules out of `sys.modules`, each given back by the import that asks for it: a finder
    that is its own loader. Importing any module of a group gives the whole group, after the groups
    it needed, bound to their packages as the import system binds them. A group is the SDK's modules
    that one of its imports loaded, or another top-level package, or what a part of one, loaded by its
    own name, brought of it."""

    def __init__(self):
        self.groups = {}  # name: (modules by name, [(package, attribute, module)], names of the groups needed)
        self.group_of = {}
        self.loading = None  # the SDK's groups asked for by the import under way
        self.specs = {}
        self.filters = {}  # by the group's name, those of `warnings` that its load set: set again when it is given

    def load(self, name, use=None):
        """Imports `name`, calls `use` with it, and puts what that loaded away."""
        packages = [m for group, _, _ in self.groups.values() for m in group.values() if hasattr(m, "__path__")]
        earlier = {id(m): dict(vars(m)) for m in packages}
        self.loading = []
        module = importlib.import_module(name)
        if use is not None:
            use(module)
        needs, self.loading = list(dict.fromkeys(self.loading)), None
        away = {n: m for n, m in sys.modules.items() if n not in FRESH and n != "__main__"}
        new = {name: {}}
        for n, m in away.items():
            if n not in self.group_of:
                top = n.partition(".")[0]
                key = name if _ours(n) or name.startswith(f"{top}.") else top if top not in self.groups else n
                new.setdefault(key, {})[n] = m
                if n == top and _home(m) is not None and _home(m) not in sys.path:
                    _BY_FILE.add(n)
        for key, modules in new.items():
            binds = []
            for n, m in modules.items():
                package, _, attribute = n.rpartition(".")
                above = sys.modules.get(package)
                if package in away and package not in modules and vars(above).get(attribute) is m:
                    binds.append((above, attribute, m))  # on another group's package
            self.groups[key] = (modules, binds, [])
            self.group_of.update(dict.fromkeys(modules, key))
        self.groups[name][2].extend([*needs, *(key for key in new if key != name)])
        for _, bound, _ in self.groups.values():
            for above, attribute, m in bound:
                if vars(above).get(attribute) is m:
                    was = earlier.get(id(above), {})
                    if attribute in was:
                        setattr(above, attribute, was[attribute])
                    else:
                        delattr(above, attribute)
        for n in away:
            del sys.modules[n]

    def _give(self, name):
        if name not in self.groups:
            return
        group, binds, needs = self.groups[name] if self.loading is not None else self.groups.pop(name)
        for need in needs:
            self._give(need)
        for n, m in group.items():
            sys.modules.setdefault(n, m)
        for above, attribute, m in binds:
            setattr(above, attribute, m)
        if self.loading is None:
            for action, message, category, module, line in reversed(self.filters.pop(name, ())):
                warnings.filterwarnings(action, message.pattern if message else "", category, module.pattern if module else "", line)

    def _others(self, name):
        """The top-level modules of other packages that `name`'s group would give, by name."""
        if name not in self.groups:
            return {}  # given already
        group, _, needs = self.groups[name]
        found = {name: group[name]} if not _ours(name) and "." not in name and name in group else {}
        for need in needs:
            found |= self._others(need)
        return found

    # What the import system calls.

    def find_spec(self, name, path=None, target=None):
        key = self.group_of.get(name)
        if key not in self.groups:  # not kept, or given and since taken out of sys.modules by the script
            return None
        module = self.groups[key][0][name]
        if self.loading is None:
            top = name.partition(".")[0]
            forget = None
            if not _lead_to(self._others(key)):  # read against the script's own modules, as a fresh Python reads it
                forget = {n for n in self.group_of if (_ours(n) if name == "palladion" else self.group_of[n] == key)}
            elif name == top and not _leads_to(name, module):  # all of that package, or of the SDK
                forget = {n for n in self.group_of if (_ours(n) if _ours(name) else n.partition(".")[0] == top)}
            if forget:
                for n in forget:
                    del self.group_of[n]
                return None
        self.specs[name] = module.__spec__
        return importlib.machinery.ModuleSpec(name, self, origin=getattr(module, "__file__", None),
                                              is_package=hasattr(module, "__path__"))

    def create_module(self, spec):
        return self.groups[self.group_of[spec.name]][0][spec.name]

    def exec_module(self, module):
        name = module.__name__
        module.__spec__ = self.specs.pop(name)
        if self.loading is not None:
            self.loading.append(self.group_of[name])
        self._give(self.group_of[name])
        if name == "palladion" and self.loading is None:
            module._install_exit_hook()  # in front of the hook the script has by now
            module._watch_the_script()


def _stamps(modules, data, since):
    """The `file` lines of every file the load read. Raises when one was written after `since`:
    what was loaded may be the file before the write."""
    files = {f for m in modules for f in (getattr(m, "__file__", None),) if isinstance(f, str)}
    for path in sorted(files.union(data)):
        s = os.stat(path)
        if max(s.st_mtime_ns, s.st_ctime_ns) >= since or "\n" in path:
            raise RuntimeError(f"{path!r} was written while it was loaded, or its name holds a newline")
        yield f"file {s.st_ino} {s.st_size} {s.st_mtime_ns} {s.st_ctime_ns} {path}\n"


class _Used:
    """The names of `SCIPY` that the last run used, in the file the keeper's line names: what a run
    leaves to the next spare. A file with no name in it is as good as none."""

    def __init__(self, path):
        self.path = path
        self.loaded = []

    def load(self, kept):
        """Loads them. They are out of the file until that is done: a load that fails, or prints, which
        is no spare either, isn't tried again by the next."""
        try:
            with open(self.path, encoding="utf-8") as f:
                names = set(f.read().split())
        except (OSError, ValueError):
            return self._write("w", [])
        if not names or not self._write("w", []):
            return
        for name in SCIPY:
            if name in names:
                with warnings.catch_warnings(module=warnings):  # by its name it is found no more
                    before = warnings.filters[:]
                    kept.load(name)
                    after = warnings.filters[:]
                while before and after and before[-1] == after[-1]:
                    del before[-1], after[-1]
                kept.filters[name] = after
                self.loaded.append(name)
        sys.stdout.flush()
        if not (os.fstat(1).st_size or os.fstat(2).st_size):
            self._write("w", self.loaded)

    def note(self, whole):
        """At the end of a run. One that is not the `whole` of what the script does, since it failed, or is
        one scene of a film, only adds to them."""
        used = [name for name in SCIPY if name in sys.modules]
        if not whole:
            used = [name for name in used if name not in self.loaded]
            if used:
                self._write("a", used)
        elif used != self.loaded:
            self._write("w", used)

    def _write(self, mode, names):
        try:
            with open(self.path, mode, encoding="utf-8") as f:
                f.write("".join(f"{name}\n" for name in names))
            return True
        except OSError:  # the runtime directory is gone, and so is the next spare; or the disk is full
            return False


def _load(channel, used=None):
    gc.disable()  # what a load leaves behind is little, and looking for it takes a tenth of the load
    since = time.time_ns() - 50_000_000  # a file system's clock runs up to a tick behind this one
    hook, kept = sys.excepthook, _Kept()
    sys.meta_path.insert(0, kept)
    kept.load("palladion")
    data = [sys._getframe().f_code.co_filename]
    kept.load("palladion.runner", lambda runner: data.extend(runner.preload()))
    for name in EXTRAS:
        kept.load(name)
    if used is not None:
        used.load(kept)
    sys.excepthook = hook  # the SDK's goes in when the script imports it
    loaded = [m for group, _, _ in kept.groups.values() for m in group.values()]
    lines = _stamps([*loaded, *sys.modules.values()], data, since)
    sys.stdout.flush()  # what the load printed: the other end looks for it at `ready`
    gc.freeze()
    gc.enable()
    channel.sendall(("".join(lines) + "ready\n").encode("utf-8", "surrogateescape"))
    return kept


class _Run:
    """What the keeper sent: one caller's `python3 scene.py ...`, which this process becomes."""

    def __init__(self, channel, gone):
        """Waits for it; `gone()`, which ends the process, when the sender goes without sending one."""
        data, self.received, _, _ = socket.recv_fds(channel, 1 << 16, 64)
        while data and (len(data) < 8 or len(data) < 8 + int.from_bytes(data[:8], "little")):
            more = channel.recv(1 << 16)
            data = data + more if more else b""
        if not data:
            gone()
        self.cwd, fds, signals, self.script, count, *rest = (os.fsdecode(s) for s in data[8:].split(b"\0")[:-1])
        self.arguments, entries = rest[:int(count)], rest[int(count):]
        self.environment = dict(e.split("=", 1) for e in entries)
        self.ignored, self.blocked = ([int(n) for n in part.split()] for part in signals.split(";"))
        self.numbers = [int(n) for n in fds.split()]
        self.path = self.script if self.script.startswith("/") else f"{self.cwd.rstrip('/')}/{self.script}"
        self.scenes = None  # what `_for_its_scenes` made

    def let_go(self):
        for fd in self.received:
            os.close(fd)

    def take(self, channel):
        """Gives the caller's descriptors their numbers, one of which may be the channel's."""
        channel.close()
        above = max(self.numbers) + 1  # out of the way of every number that is still to be given
        moved = [fcntl.fcntl(fd, fcntl.F_DUPFD_CLOEXEC, above) for fd in self.received]
        self.let_go()
        for fd, number in zip(moved, self.numbers, strict=True):
            os.dup2(fd, number)
            os.close(fd)

    def begin(self, kept):
        """Makes this process that run, as it is before the script's first line: `__main__`'s names."""
        if not sys.stdout.write_through:  # PYTHONUNBUFFERED
            sys.stdout.reconfigure(line_buffering=os.isatty(1))
        for n in self.ignored:
            signal.signal(n, signal.SIG_IGN)
        os.environ.clear()
        os.environ.update(self.environment)
        os.chdir(self.cwd)
        sys.argv = [self.script, *self.arguments]
        sys.orig_argv = [sys.orig_argv[0], *sys.argv]
        if not sys.flags.safe_path:
            sys.path.insert(0, os.path.dirname(os.path.realpath(self.path)))
        for finder in filter(None, sys.path_importer_cache.values()):
            finder.invalidate_caches()  # a directory listed during the load may have gained a file
        signal.pthread_sigmask(signal.SIG_SETMASK, self.blocked)
        gc.set_threshold(200_000, 20, 100)  # as `run` does, before the script makes its objects: they stay
        main = types.ModuleType("__main__")
        main.__loader__ = importlib.machinery.SourceFileLoader("__main__", self.path)
        main.__dict__.update(__builtins__=sys.modules["builtins"], __annotations__={}, __file__=self.path, __cached__=None)
        sys.modules["__main__"] = main
        kept.groups["palladion"][0]["palladion.core.invocation"].taken = time.perf_counter()
        if self.scenes is not None:
            kept.groups["palladion.copies"][0]["palladion.copies"].begun_by_the_spare(*self.scenes)
        return main.__dict__

    def start(self):
        """Becomes a Python started on that run's script."""
        for n in self.ignored:
            signal.signal(n, signal.SIG_IGN)
        os.chdir(self.cwd)
        signal.pthread_sigmask(signal.SIG_SETMASK, self.blocked)
        flags = sys.orig_argv[1:sys.orig_argv.index("-c")]
        os.execve(sys.executable, [sys.executable, *flags, self.script, *self.arguments], self.environment)


def _serve(channel):
    """Runs every run it is sent, each in a copy (`fork`) of this process, which holds no scene and
    never does: returns in the copy, with its run. What it says of each is `started <pid>`, then
    `exit <pid> <wait status>`; the next is sent only after the first of them.

    The film's process put this one at the head of a process group. When that process is gone,
    however it went, the group is killed: this process, the copies and what they started."""
    def gone():
        os.killpg(0, signal.SIGKILL)

    def say(line):
        try:
            channel.sendall(line.encode())
        except OSError:
            gone()

    def ended(*_):
        while True:
            try:
                pid, status = os.waitpid(-1, os.WNOHANG)
            except ChildProcessError:
                return
            if not pid:
                return
            say(f"exit {pid} {status}\n")

    signal.signal(signal.SIGCHLD, ended)
    while True:
        signal.pthread_sigmask(signal.SIG_UNBLOCK, [signal.SIGCHLD])
        run = _Run(channel, gone)
        signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGCHLD])  # `started` before `exit`
        pid = os.fork()  # it may warn of numpy's threads, to where nobody reads: numpy provides for a fork
        if not pid:
            signal.signal(signal.SIGCHLD, signal.SIG_DFL)
            return run
        run.let_go()
        say(f"started {pid}\n")


def _for_its_scenes(run, channel):
    """Where the script is a film's: the process that its scenes will run in copies of, made now, since
    this one is to run the film's own script. It is what palladion/copies.py starts otherwise, but that
    it is loaded: the head of a process group that goes when this process does, with none of the
    caller's descriptors. Returns that process's side of it: the channel; and None in this one, where
    `run.scenes` has the other."""
    if any(a.startswith("--scene") for a in run.arguments):
        return None
    try:
        with open(run.path, "rb") as f:
            if b"Film(" not in f.read():
                return None
    except OSError:
        return None
    mine, its = socket.socketpair()
    printed = tempfile.TemporaryFile()
    tempfile.tempdir = None  # that was by the keeper's environment; the run finds its own by the caller's
    above = max(run.numbers) + 1  # as in `take`, out of whose way they are
    kept = [fcntl.fcntl(f.fileno(), fcntl.F_DUPFD_CLOEXEC, above) for f in (mine, printed)]
    pid = os.fork()
    if pid:
        for f in (mine, its, printed):
            f.close()
        os.setpgid(pid, pid)  # both do it, so that neither goes on before it is so
        run.scenes = pid, socket.socket(fileno=kept[0]), os.fdopen(kept[1], "w+b")
        return None
    os.setpgid(0, 0)
    channel.close()
    mine.close()
    for fd in kept:
        os.close(fd)
    run.let_go()
    os.dup2(printed.fileno(), 1), os.dup2(printed.fileno(), 2)
    printed.close()
    sys.orig_argv[0] = sys.executable  # as copies.py starts one
    its.sendall(b"ready\n")
    return its


def _draw_anew(kept):
    """Seeds numpy's own generator, as a fresh Python does while it loads numpy: the copies of one
    process would all draw the same. (Python's own is seeded by `fork`.)"""
    for modules, _, _ in kept.groups.values():
        if "numpy.random.mtrand" in modules:
            modules["numpy.random.mtrand"].seed()


def _hide_these_frames():
    """Leaves the traceback of the exception now ending the process with the script's own frames."""
    hook, here = sys.excepthook, globals()

    def excepthook(kind, error, tb):
        while tb is not None and tb.tb_frame.f_globals is here:
            tb = tb.tb_next
        hook(kind, error.with_traceback(tb), tb)

    sys.excepthook = excepthook


if __name__ == "__main__":  # the keeper's line; imported by whatever walks the package, it does nothing
    if not sys.flags.safe_path:
        del sys.path[0]  # `-c` put the working directory there
    with socket.socket(fileno=globals().get("CHANNEL", 3)) as _channel:
        if globals().get("EACH") == "started":  # nothing is loaded: each run is a Python of its own
            _channel.sendall(b"ready\n")
            _run = _serve(_channel)
            _run.take(_channel)
            _run.start()
        _used = _Used(sys.argv[1]) if len(sys.argv) > 1 else None
        _kept, _whole = _load(_channel, _used), [False]
        if "EACH" in globals():
            _run = _serve(_channel)
            _draw_anew(_kept)
        else:
            _run = _Run(_channel, lambda: os._exit(0))
            if (_its := _for_its_scenes(_run, _channel)) is not None:
                _channel = _its
                _run = _serve(_channel)
                _draw_anew(_kept)
            _one_of_many = _its is not None or _run.scenes is not None
        _run.take(_channel)
        if _used is not None:
            atexit.register(lambda: _used.note(_whole[0] and not _one_of_many))  # after the script's own handlers
        _scene = _run.begin(_kept)
    try:
        with open(_scene["__file__"], "rb") as _source:
            _code = _source.read()
        exec(compile(_code, _scene["__file__"], "exec", dont_inherit=True), _scene)
        _whole[0] = True
    except SystemExit as _end:
        _whole[0] = _end.code is None or isinstance(_end.code, int) and _end.code == 0
        raise
    except BaseException:
        _hide_these_frames()
        raise
