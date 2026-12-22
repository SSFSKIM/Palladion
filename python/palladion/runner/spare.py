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

- The SDK's modules are kept out of `sys.modules` until something imports them (`_Kept`).
  `import palladion` is then answered with the loaded package, if the script's own `sys.path`
  leads to the same file; a script that puts another checkout's SDK first gets that one, from
  disk. What `import palladion` alone does not load (`EXTRAS`) waits for its own import, so a
  script that forgot one fails here as it fails there.
- The other modules that `import palladion` loads are in `sys.modules` from the start. If the
  script's path leads to another file for one of them (a `json.py` beside the script), this
  process starts over as a plain `python3 scene.py` (`_Run.start_over`): before the script's first
  line, or at its `import palladion` if the script changed its path first.
- The keeper gives a fresh run instead when a file read during the load has changed since
  (`_stamps`), or when the caller's Python, limits or start-up environment are not this process's.
- A traceback starts at the script's first line.

The keeper's end of the channel (file descriptor 3) reads lines, `file <inode> <size> <mtime ns>
<ctime ns> <path>`, then `ready`. It then sends the caller's inheritable descriptors with one
message: its length (8 bytes, little endian), then strings that each end in a NUL. They are the
working directory; the descriptors' numbers; the signals the caller ignores, `;`, those it
blocks; the script as the caller wrote it; the number of arguments; the arguments; and the
environment's `NAME=value` entries.
"""
import fcntl
import gc
import importlib
import importlib.machinery
import os
import signal
import socket
import sys
import time
import types

FRESH: set  # the keeper's line gives it

# What a run imports after `import palladion` and the runner, over the supported examples. One
# missing here is loaded from disk when it is asked for; one too many costs only memory.
EXTRAS = ("palladion.runner.measure", "palladion.timeline.view", "palladion.plot.camera",
          "palladion.generation", "palladion.generation.lock", "palladion.expr.containers", "palladion.narration",
          "palladion.timeline.lens", "palladion.animation.running", "palladion.animation.entropy",
          "palladion.animation.bake", "palladion.mobject.copying", "palladion.graph", "palladion.chart",
          "palladion_materializer.formats", "palladion_materializer.blobstore")


def _ours(name):
    return name.partition(".")[0].startswith("palladion")


def _leads_to(name, module):
    """Whether `import name` on the path as it is now would load the file `module` came from."""
    file = getattr(module, "__file__", None)
    if file is None:
        return True  # built in: no path comes before it
    found = importlib.machinery.PathFinder.find_spec(name, None)
    try:
        return found is not None and found.has_location and os.path.samefile(found.origin, file)
    except OSError:
        return False


class _Kept:
    """Loaded modules out of `sys.modules`, each given back by the import that asks for it: a finder
    that is its own loader. A group is the SDK's modules that one import loaded; importing any of
    them gives the whole group, after the groups it needed, bound to their packages as the import
    system binds them. Each other module that `EXTRAS` loaded is a group of its own."""

    def __init__(self):
        self.groups = {}  # name: (modules by name, [(package, attribute, module)], names of the groups needed)
        self.group_of = {}
        self.loading = None  # the groups asked for by the import under way
        self.specs = {}
        self.before_sdk = lambda: None  # called as the script's `import palladion` begins

    def load(self, name, use=None):
        """Imports `name`, calls `use` with it, and puts what that loaded away."""
        before = set(sys.modules)
        packages = [m for group, _, _ in self.groups.values() for m in group.values() if hasattr(m, "__path__")]
        earlier = {id(m): dict(vars(m)) for m in packages}
        self.loading = []
        module = importlib.import_module(name)
        if use is not None:
            use(module)
        needs, self.loading = list(dict.fromkeys(self.loading)), None
        # `import palladion` leaves the modules that are not the SDK's where they are.
        away = {n: m for n, m in sys.modules.items() if _ours(n) or (name != "palladion" and n not in before)}
        group = {n: m for n, m in away.items() if _ours(n) and n not in self.group_of}
        new = {name: group} | {n: {n: m} for n, m in away.items() if not _ours(n) and n not in self.group_of}
        for key, modules in new.items():
            binds = []
            for n, m in modules.items():
                package, _, attribute = n.rpartition(".")
                above = sys.modules.get(package)
                if above is not None and package not in modules and vars(above).get(attribute) is m:
                    binds.append((above, attribute, m))  # on another group's package
            self.groups[key] = (modules, binds, needs if key == name else [])
            self.group_of.update(dict.fromkeys(modules, key))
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
        group, binds, needs = self.groups[name]
        for need in needs:
            importlib.import_module(need)
        for n, m in group.items():
            sys.modules.setdefault(n, m)
        for above, attribute, m in binds:
            setattr(above, attribute, m)

    # What the import system calls.

    def find_spec(self, name, path=None, target=None):
        if name not in self.group_of:
            return None
        module = self.groups[self.group_of[name]][0][name]
        if self.loading is None and name == "palladion":
            self.before_sdk()
        if self.loading is None and "." not in name and not _leads_to(name, module):
            # Another file comes first on this path: it is read, and for the SDK, all of it is.
            for n in [n for n in self.group_of if n == name or (_ours(name) and _ours(n))]:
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
        if self.loading is not None and _ours(name):
            self.loading.append(self.group_of[name])
        self._give(self.group_of[name])
        if name == "palladion" and self.loading is None:
            module._install_exit_hook()  # in front of the hook the script has by now


def _stamps(modules, data, since):
    """The `file` lines of every file the load read. Raises when one was written after `since`:
    what was loaded may be the file before the write."""
    files = {f for m in modules for f in (getattr(m, "__file__", None),) if isinstance(f, str)}
    for path in sorted(files.union(data)):
        s = os.stat(path)
        if max(s.st_mtime_ns, s.st_ctime_ns) >= since or "\n" in path:
            raise RuntimeError(f"{path!r} was written while it was loaded, or its name holds a newline")
        yield f"file {s.st_ino} {s.st_size} {s.st_mtime_ns} {s.st_ctime_ns} {path}\n"


def _load(channel):
    since = time.time_ns() - 50_000_000  # a file system's clock runs up to a tick behind this one
    hook, kept = sys.excepthook, _Kept()
    sys.meta_path.insert(0, kept)
    kept.load("palladion")
    data = [sys._getframe().f_code.co_filename]
    kept.load("palladion.runner", lambda runner: data.extend(runner.preload()))
    for name in EXTRAS:
        kept.load(name)
    sys.excepthook = hook  # the SDK's goes in when the script imports it
    loaded = {n: m for group, _, _ in kept.groups.values() for n, m in group.items()} | sys.modules
    lines = _stamps(loaded.values(), data, since)
    gc.collect()
    gc.freeze()
    channel.sendall(("".join(lines) + "ready\n").encode("utf-8", "surrogateescape"))
    return kept


class _Run:
    """What the keeper sent: one caller's `python3 scene.py ...`, which this process becomes."""

    def __init__(self, channel):
        """Waits for it; ends the process when the keeper goes without sending one."""
        data, received, _, _ = socket.recv_fds(channel, 1 << 16, 64)
        while data and (len(data) < 8 or len(data) < 8 + int.from_bytes(data[:8], "little")):
            more = channel.recv(1 << 16)
            data = data + more if more else b""
        if not data:
            os._exit(0)
        channel.close()
        self.cwd, fds, signals, self.script, count, *rest = (os.fsdecode(s) for s in data[8:].split(b"\0")[:-1])
        self.arguments, entries = rest[:int(count)], rest[int(count):]
        self.environment = dict(e.split("=", 1) for e in entries)
        self.ignored, self.blocked = ([int(n) for n in part.split()] for part in signals.split(";"))
        self._take(received, [int(n) for n in fds.split()])

    @staticmethod
    def _take(received, numbers):
        """Gives the caller's descriptors their numbers."""
        above = max(numbers) + 1  # out of the way of every number that is still to be given
        moved = [fcntl.fcntl(fd, fcntl.F_DUPFD_CLOEXEC, above) for fd in received]
        for fd in received:
            os.close(fd)
        for fd, number in zip(moved, numbers, strict=True):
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
        path = self.script if self.script.startswith("/") else f"{self.cwd.rstrip('/')}/{self.script}"
        if not sys.flags.safe_path:
            sys.path.insert(0, os.path.dirname(os.path.realpath(path)))
        importlib.invalidate_caches()  # a directory listed during the load may have gained a file
        # The modules `import palladion` finds loaded, less those every Python starts with.
        loaded = {n: m for n, m in sys.modules.items() if "." not in n and n not in FRESH and n != "__main__"}
        checked = []

        def check():
            if checked != sys.path:
                checked[:] = sys.path
                if not all(_leads_to(n, m) for n, m in loaded.items()):
                    self.start_over()

        check()
        kept.before_sdk = check
        signal.pthread_sigmask(signal.SIG_SETMASK, self.blocked)
        main = types.ModuleType("__main__")
        main.__loader__ = importlib.machinery.SourceFileLoader("__main__", path)
        main.__dict__.update(__builtins__=sys.modules["builtins"], __annotations__={}, __file__=path, __cached__=None)
        sys.modules["__main__"] = main
        kept.groups["palladion"][0]["palladion.core.invocation"].taken = time.perf_counter()
        return main.__dict__

    def start_over(self):
        """Becomes a fresh Python on the script. What the script printed and has not flushed is
        dropped: it says it again."""
        os.chdir(self.cwd)
        os.execve(sys.executable, [sys.orig_argv[0], self.script, *self.arguments], self.environment)


def _hide_these_frames():
    """Leaves the traceback of the exception now ending the process with the script's own frames."""
    hook, here = sys.excepthook, globals()

    def excepthook(kind, error, tb):
        while tb is not None and tb.tb_frame.f_globals is here:
            tb = tb.tb_next
        hook(kind, error.with_traceback(tb), tb)

    sys.excepthook = excepthook


if not sys.flags.safe_path:
    del sys.path[0]  # `-c` put the working directory there
with socket.socket(fileno=3) as _channel:
    _kept = _load(_channel)
    _scene = _Run(_channel).begin(_kept)
try:
    with open(_scene["__file__"], "rb") as _source:
        _code = _source.read()
    exec(compile(_code, _scene["__file__"], "exec", dont_inherit=True), _scene)
except SystemExit:
    raise
except BaseException:
    _hide_these_frames()
    raise
