"""sleeper.py SOCKET LOG: a prototype of sleeping copies (private; see the edit-preview design, step 3).

This process holds the SDK and no scene. A request (JSON, with stdin/stdout/stderr) is one `python3 scene.py ...`. It is
answered by a fork of this process, or, where an earlier run of the same command left copies of itself asleep part-way through
the script, by the last copy that had read nothing which has changed since. A copy has never built: a run's process forks
again before it goes on, and only the process that goes on builds, once.

How a script is run so that it can be left part-way: module statement by module statement, and each plain top-level function
with a mark before every statement of its body. At a mark a run may fork a sleeping copy; and where the text has changed since
the function was compiled, the rest of the body is compiled from the new text and run over the same variables (their cells)."""
import ast, builtins, functools, gc, importlib, importlib.machinery, json, os, select, signal, socket, sys, time, types

STEP, MOST = float(os.environ.get("SLEEP_STEP", ".01")), int(os.environ.get("SLEEP_MOST", "24"))
NAMES = "__pld_mark__", "__pld_rest__"
now = time.perf_counter


class Text:
    """A version of the main script: its module statements, and the source lines of each statement."""
    def __init__(self, source):
        self.source = source
        self.lines = source.split("\n")
        self.tree = ast.parse(source)
        self.body = self.tree.body
        self.future = 0
        for n in self.body:
            if isinstance(n, ast.ImportFrom) and n.module == "__future__":
                import __future__
                for a in n.names:
                    self.future |= getattr(__future__, a.name).compiler_flag

    def first(self, n):
        return min([n.lineno, *(d.lineno for d in getattr(n, "decorator_list", ()))])

    def of(self, n):
        return "\n".join(self.lines[self.first(n) - 1:n.end_lineno])

    @staticmethod
    def marked(n):
        """Whether a module statement is a function whose body gets marks."""
        if not isinstance(n, ast.FunctionDef) or n.decorator_list:
            return False
        todo = list(n.body)
        while todo:
            x = todo.pop()
            if isinstance(x, (ast.Yield, ast.YieldFrom, ast.Await)):
                return False
            if not isinstance(x, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef, ast.Lambda)):
                todo += ast.iter_child_nodes(x)
        return not any(isinstance(x, ast.Global) for x in ast.walk(n))

    def head(self, n):
        """A function's text down to its first statement, a docstring counted as a statement."""
        return "\n".join(self.lines[n.lineno - 1:n.body[0].lineno - 1]) + self.lines[n.body[0].lineno - 1][:n.body[0].col_offset]


def same(old, a, new, b, strict=False):
    return old.of(a) == new.of(b) and (not strict or a.lineno == b.lineno)


def values(n):
    """What a module statement gives its names, where they are plain values: `X, Y = "#FFC24B", 3`."""
    if not isinstance(n, ast.Assign) or len(n.targets) != 1:
        return None
    t, v = n.targets[0], n.value
    names = [t] if isinstance(t, ast.Name) else getattr(t, "elts", [None])
    parts = [v] if isinstance(t, ast.Name) else getattr(v, "elts", [None])
    if len(names) != len(parts) or not all(isinstance(x, ast.Name) for x in names):
        return None
    try:
        return {x.id: ast.literal_eval(p) for x, p in zip(names, parts)}
    except ValueError:
        return None


def changed(a, b):
    """The names to which `b` gives another value than `a`, where that is the statements' whole difference; else None."""
    a, b = values(a), values(b)
    return None if a is None or b is None or list(a) != list(b) else {n: b[n] for n in a if repr(a[n]) != repr(b[n])}


def why_not(copy, new):
    """Why a copy cannot go on into the script text `new`; None when it can. `copy`: text, at (module statement), mid (inside
    it), stack ([module statement, body statement] of each marked function under way, the outermost first), inside (the
    innermost is inside its statement, not before it), entered (module statements whose code has run)."""
    old, at = copy["text"], copy["at"]
    if old.source == new.source:
        return None
    stack = {}
    for i, (k, j) in enumerate(copy["stack"]):  # how many of its statements have run, or are under way
        stack[k] = max(stack.get(k, 0), j + (1 if i < len(copy["stack"]) - 1 or copy["inside"] else 0))
    if len(new.body) < at + (1 if copy["mid"] else 0):
        return "the module is shorter"
    if copy["mid"] and not same(old, old.body[at], new, new.body[at]):
        return f"line {old.body[at].lineno} is under way"
    named = set()  # names the edit gives another value, and all that has run and may have read them
    for k in range(at):
        a, b = old.body[k], new.body[k]
        if same(old, a, new, b):
            continue
        if values_changed := changed(a, b):
            named |= values_changed.keys()
            continue
        if not (old.marked(a) and new.marked(b)) or old.head(a) != new.head(b):
            return f"line {a.lineno} has run"
        if k in stack:
            j = stack[k]
            if len(b.body) < j or any(not same(old, x, new, y) for x, y in zip(a.body[:j], b.body[:j])):
                return f"a statement before line {a.body[min(j, len(a.body) - 1)].lineno} has run"
        elif k in copy["entered"]:
            return f"{a.name} has run"
    if named:
        for k, a in enumerate(old.body[:at + (1 if copy["mid"] else 0)]):
            run = a.body[:stack[k]] if k in stack else [a] if k in copy["entered"] or not isinstance(a, ast.FunctionDef) else [a.args]
            for x in (x for part in run for x in ast.walk(part)):
                if isinstance(x, ast.Name) and (isinstance(x.ctx, ast.Load) and x.id in named or x.id in ("globals", "exec", "eval")):
                    return f"{x.id} was read by line {x.lineno}"
    return None


# ---------------------------------------------------------------- in a run

class Run:
    def __init__(self, q, ctl, step):
        self.q, self.ctl, self.step = q, ctl, step
        self.path = q["script"]
        self.version, self.texts = 0, [Text(open(self.path).read())]
        self.entered, self.codes, self.reads, self.at, self.mid = set(), {}, {}, 0, False
        self.last, self.copies, self.over, self.busy = now(), 0, False, False
        self.acc, self.since, self.before = 0., now(), 0

    def progress(self):
        return self.acc + now() - self.since

    @property
    def text(self):
        return self.texts[self.version]

    # What marks look like, and what they do.

    def _mark(self, version, k, j, cells, line):
        names = sorted({n for n in cells})
        lam = ast.Lambda(ast.arguments([], [], None, [], [], None, []), ast.Tuple([ast.Name(n, ast.Load()) for n in names], ast.Load()))
        call = ast.Call(ast.Name(NAMES[0], ast.Load()), [ast.Constant(version), ast.Constant(k), ast.Constant(j), lam], [])
        s = ast.If(call, [ast.Return(ast.Call(ast.Name(NAMES[1], ast.Load()), [], []))], [])
        for x in ast.walk(s):
            x.lineno = x.end_lineno = line
            x.col_offset = x.end_col_offset = 0
        return s

    def _locals(self, k, version):
        """The names local to a marked function, by the compiler."""
        t = self.texts[version]
        code = compile(ast.Module([t.body[k]], []), self.path, "exec", t.future, True)
        fn = next(c for c in code.co_consts if isinstance(c, types.CodeType))
        return [n for n in dict.fromkeys(fn.co_varnames + fn.co_cellvars) if not n.startswith(".")]

    def _marked_body(self, body, version, k, cells, start):
        out = []
        for j, s in enumerate(body[start:], start):
            if not (j == 0 and isinstance(s, ast.Expr) and isinstance(s.value, ast.Constant)):
                out.append(self._mark(version, k, j, cells, s.lineno))
            out.append(s)
        if not out or not isinstance(body[-1], ast.Return):
            out.append(self._mark(version, k, len(body), cells, body[-1].end_lineno))
        return out

    def function(self, k, version):
        """Module statement `k`, marked."""
        n = self.texts[version].body[k]
        new = ast.FunctionDef(n.name, n.args, self._marked_body(n.body, version, k, self._locals(k, version), 0), [], n.returns, n.type_comment, n.type_params)
        return ast.copy_location(new, n)

    def rest(self, k, j, cells):
        """The function that runs statement `j` and on of marked function `k` in the text as it is now, over `cells`."""
        t, v = self.text, self.version
        n = t.body[k]
        have = dict(zip(cells.__code__.co_freevars, cells.__closure__ or ()))
        both = list(dict.fromkeys([*have, *self._locals(k, v)]))
        body = self._marked_body(n.body, v, k, both, j)
        none = ast.arguments([], [], None, [], [], None, [])
        inner = ast.FunctionDef(n.name, none, [ast.Nonlocal(both), *body] if both else body, [], None, None, [])
        outer = ast.FunctionDef("_", none, [ast.Assign([ast.Name(x, ast.Store())], ast.Constant(None)) for x in both] + [inner], [], None, None, [])
        ast.copy_location(inner, n), ast.copy_location(outer, n)
        ast.fix_missing_locations(outer)
        code = compile(ast.Module([outer], []), self.path, "exec", t.future, True)
        code = next(c for c in code.co_consts if isinstance(c, types.CodeType))
        code = next(c for c in code.co_consts if isinstance(c, types.CodeType)).replace(co_qualname=n.name)
        self.codes[code] = (k, v)
        return types.FunctionType(code, self.g, n.name, None, tuple(have.get(x) or types.CellType() for x in code.co_freevars))

    def mark(self, version, k, j, cells):
        if version == self.version:
            self.before = j
            self.checkpoint(False)
        if version == self.version or same(self.texts[version], self.texts[version].body[k], self.text, self.text.body[k], True):
            return False
        self.tail = self.rest(k, j, cells)
        return True

    # Sleeping.

    def _stack(self):
        """[module statement, body statement] of each marked function under way."""
        f, out = sys._getframe(2), []
        while f is not None:
            if f.f_code is self.resting:  # its caller only waits for the function that does the rest of it
                f = f.f_back.f_back
                continue
            if f.f_code in self.codes:
                k, v = self.codes[f.f_code]
                body = self.texts[v].body[k].body
                out.append([k, max((j for j, s in enumerate(body) if s.lineno <= f.f_lineno), default=0)])
            f = f.f_back
        out.reverse()
        return out

    def checkpoint(self, inside, force=False):
        """Leaves a sleeping copy here, if it is time for one; returns in it when it is woken, the text being the new one."""
        if self.over or self.busy or not force and now() - self.last <= max(self.step, self.progress() / 8 if self.q["step"] == STEP else 0):
            return
        import threading
        if threading.active_count() > 1:
            return
        self.busy = True
        stack = self._stack()
        if not inside and stack:
            stack[-1][1] = self.before
        meta = {"progress": self.progress(), "at": self.at, "mid": self.mid, "stack": stack, "inside": inside, "entered": sorted(self.entered),
                "reads": self.reads, "source": self.text.source, "run": self.q["id"]}
        q = None
        while True:
            self.fork(meta)
            if self.role == "run":
                break
            q = self.sleep()  # returns in the copy once woken; then it leaves a copy of itself, and goes on
        if q:
            self.wake(meta, *q)
        self.last, self.busy = now(), False

    def fork(self, meta):
        mine, its = socket.socketpair()
        gc.freeze()
        pid = os.fork()
        if pid:
            its.close()
            self.role = "run"
            meta["pid"] = pid
            raw = json.dumps(meta).encode()
            socket.send_fds(self.ctl, [len(raw).to_bytes(8, "little")], [mine.fileno()])
            self.ctl.sendall(raw)
            mine.close()
            return
        self.role = "copy"
        mine.close()
        self.bed = its

    def sleep(self):
        self.ctl.close()
        null = os.open(os.devnull, os.O_RDWR)
        for n in range(3):
            os.dup2(null, n)
        os.close(null)
        raw, fds, _, _ = socket.recv_fds(self.bed, 1 << 20, 8)
        if not raw:
            os._exit(0)
        woken = now()
        while raw[-1:] != b"\n":
            raw += self.bed.recv(1 << 20)
        self.bed.close()
        for n, fd in enumerate(fds[:3]):
            os.dup2(fd, n)
            os.close(fd)
        self.ctl = socket.socket(fileno=fds[3])
        return woken, raw

    def wake(self, meta, woken, raw):
        self.acc, self.since = meta["progress"], woken
        self.q = json.loads(raw)
        self.step = self.q["step"]
        sys.argv[1:] = self.q["argv"]
        invocation = sys.modules.get("palladion.core.invocation")
        if invocation:
            invocation.taken = woken
        runner = sys.modules.get("palladion.runner")
        if runner and runner._measuring is not None and runner._measuring.client is not None:
            self.kept = runner._measuring.client  # the other processes' too: not closed
            runner._measuring.client = None
        source = open(self.path).read()
        import linecache
        linecache.checkcache(self.path)
        if source != self.text.source:
            self.texts.append(Text(source))
            old = self.text
            self.version = len(self.texts) - 1
            for k in range(self.at):
                a, b = old.body[k], self.text.body[k]
                self.g.update(changed(a, b) or ())
                if old.marked(a) and not same(old, a, self.text, b, True):
                    f = self.g.get(a.name)
                    if isinstance(f, types.FunctionType) and f.__code__ in self.codes:
                        code = self.compiled(k)
                        f.__code__ = next(c for c in code.co_consts if isinstance(c, types.CodeType) and c.co_name == a.name)

    # Running.

    def compiled(self, k):
        t, n = self.text, self.text.body[k]
        code = compile(ast.Module([self.function(k, self.version) if t.marked(n) else n], []), self.path, "exec", t.future, True)
        if t.marked(n):
            self.codes[next(c for c in code.co_consts if isinstance(c, types.CodeType) and c.co_name == n.name)] = (k, self.version)
        return code

    def watch(self):
        """Notes what is read, before it is read, and which of the script's functions have run."""
        own = tuple(os.path.realpath(p) + "/" for p in (sys.prefix, sys.base_prefix, os.path.dirname(os.path.dirname(sys.modules["palladion"].__file__)))) + ("/proc/", "/dev/", "/sys/", "/tmp/claude")

        def read(path):
            if self.over or self.busy:
                return
            path = os.path.abspath(os.fsdecode(path))
            if path in self.reads or path == self.path or path.startswith(own) or f"{os.sep}__pycache__{os.sep}" in path:
                return
            self.checkpoint(True)
            self.reads[path] = stamp(path)

        def hook(event, args):
            if event == "open" and isinstance(args[0], (str, bytes)) and not (isinstance(args[2], int) and args[2] & (os.O_WRONLY | os.O_RDWR)):
                read(args[0])
        sys.addaudithook(hook)
        stats = importlib.machinery.SourceFileLoader.path_stats

        def path_stats(loader, path):  # a module's source is asked for its time, not opened, where its bytecode is up to date
            read(path)
            return stats(loader, path)
        importlib.machinery.SourceFileLoader.path_stats = path_stats
        m = sys.monitoring
        m.use_tool_id(4, "sleeper")

        def start(code, offset):
            if code.co_filename == self.path:
                line = code.co_firstlineno
                t = self.texts[self.codes[code][1]] if code in self.codes else self.text
                k = next((k for k, n in enumerate(t.body) if t.first(n) <= line <= n.end_lineno), None)
                if k is not None and code.co_name != "<module>":
                    self.entered.add(k)
            return m.DISABLE
        m.register_callback(4, m.events.PY_START, start)
        m.set_events(4, m.events.PY_START)

    def go(self):
        main = types.ModuleType("__main__")
        main.__loader__ = importlib.machinery.SourceFileLoader("__main__", self.path)
        self.g = main.__dict__
        self.g.update(__builtins__=builtins, __annotations__={}, __file__=self.path, __cached__=None)
        setattr(builtins, NAMES[0], self.mark)
        rest = lambda: self.tail()  # noqa: E731
        self.resting = rest.__code__
        setattr(builtins, NAMES[1], rest)
        sys.modules["__main__"] = main
        import palladion.runner as R
        whole = R.run

        def run(*a, **k):
            self.checkpoint(True, force=self.q["copies"] and now() - self.last > .004)  # everything is made: what is left is another look at it
            self.over = True
            sys.monitoring.set_events(4, 0)
            raw = json.dumps({"took": self.progress()}).encode()
            self.ctl.sendall(len(raw).to_bytes(8, "little") + raw)
            return whole(*a, **k)
        R.run = run
        sys.modules["palladion"].run = run
        self.watch()
        t = self.text
        first = t.body[0] if t.body else None
        if isinstance(first, ast.Expr) and isinstance(first.value, ast.Constant) and isinstance(first.value.value, str):
            self.g["__doc__"] = first.value.value
        self.last = now()
        while self.at < len(self.text.body):
            self.mid = False
            self.checkpoint(False)
            code = self.compiled(self.at)
            self.mid = True
            exec(code, self.g)
            self.at += 1


def stamp(path):
    try:
        s = os.stat(path)
        return [s.st_ino, s.st_size, s.st_mtime_ns, s.st_ctime_ns]
    except OSError:
        return None


# ---------------------------------------------------------------- the process with no scene

def held(pids):
    if sys.platform == "linux":
        total = 0
        for p in pids:
            try:
                total += next(int(l.split()[1]) for l in open(f"/proc/{p}/smaps_rollup") if l.startswith("Pss:")) / 1024
            except OSError:
                pass
        return round(total, 1)
    import subprocess
    text = subprocess.run(["footprint", *map(str, pids)], capture_output=True, text=True).stdout
    return [l.strip() for l in text.splitlines() if "ootprint" in l][-4:]


def main():
    where, log = sys.argv[1], open(sys.argv[2], "a", buffering=1)
    listen = socket.socket(socket.AF_UNIX)
    listen.bind(where)
    listen.listen(8)
    import palladion, palladion.runner as R  # noqa: F401
    R.preload()
    spare = open(os.path.join(os.path.dirname(R.__file__), "spare.py")).read()
    for n in ast.literal_eval(next(ast.unparse(s.value) for s in ast.parse(spare).body if isinstance(s, ast.Assign) and s.targets[0].id == "EXTRAS")):
        importlib.import_module(n)
    gc.collect()
    gc.freeze()
    signal.signal(signal.SIGCHLD, signal.SIG_IGN)
    texts = functools.lru_cache(64)(Text)
    gc.disable()
    copies, runs, took, ident = [], {}, {}, 0
    log.write("ready\n")

    def drop(c):
        c["bed"].close()
        copies.remove(c)

    while True:
        ready, _, _ = select.select([listen, *runs], [], [])
        for ctl in [r for r in ready if r is not listen]:
            raw, fds, _, _ = socket.recv_fds(ctl, 8, 1)
            if not raw:
                runs.pop(ctl)
                ctl.close()
                continue
            size, raw = int.from_bytes(raw, "little"), b""
            while len(raw) < size:
                raw += ctl.recv(size - len(raw))
            c = json.loads(raw)
            if "took" in c:
                took[runs[ctl]] = c["took"]
                continue
            c["bed"], c["text"] = socket.socket(fileno=fds[0]), texts(c.pop("source"))
            c["command"] = runs[ctl]
            copies.append(c)
        if listen not in ready:
            continue
        caller, _ = listen.accept()
        raw, fds, _, _ = socket.recv_fds(caller, 1 << 20, 3)
        q = json.loads(raw)
        if q.get("ask") == "stop":
            return
        if q.get("ask") == "held":
            caller.sendall(json.dumps({"copies": len(copies), "base": held([os.getpid()]), "all": held([os.getpid(), *(c["pid"] for c in copies)])}).encode())
            caller.close()
            continue
        t0 = now()
        ident += 1
        argv = q["argv"]
        command = json.dumps([q["script"], q["cwd"], [a for i, a in enumerate(argv) if a != "--at" and argv[i - 1:i] != ["--at"]], sorted(q["env"].items())])
        q["id"], q["copies"] = ident, q.get("copies", True)
        q["step"] = max(STEP, took.get(command, 0) / MOST) if q.get("copies", True) else 1e9
        new, best, notes = Text(open(q["script"]).read()), None, []
        for c in list(copies):
            why = "another command" if c["command"] != command else f"{f} has changed" if (f := next((p for p, s in c["reads"].items() if stamp(p) != s), None)) else why_not(c, new)
            if why is None:
                best = c if best is None or c["progress"] >= best["progress"] else best
            else:
                notes.append(why)
                drop(c)
        if not q.get("copies", True):
            best = None
            for c in list(copies):
                drop(c)
        mine, its = socket.socketpair()
        raw = json.dumps(q).encode() + b"\n"
        t1 = now()
        if best is not None:
            copies.remove(best)  # it leaves another in its place
            socket.send_fds(best["bed"], [raw], [*fds, its.fileno()])
            best["bed"].close()
            said = {"from": "copy", "at": best["at"], "stack": best["stack"], "progress": round(1e3 * best["progress"]), "left": len(copies) + 1}
        else:
            pid = os.fork()
            if not pid:
                signal.signal(signal.SIGCHLD, signal.SIG_DFL)
                listen.close(), mine.close(), caller.close(), log.close()
                for c in copies:
                    c["bed"].close()
                for r in runs:
                    r.close()
                for n, fd in enumerate(fds):
                    os.dup2(fd, n)
                    os.close(fd)
                os.environ.clear()
                os.environ.update(q["env"])
                os.chdir(q["cwd"])
                sys.argv = [q["script"], *argv]
                sys.path[0] = os.path.dirname(os.path.realpath(q["script"]))
                sys.modules["palladion.core.invocation"].taken = now()
                run = Run(q, its, q["step"])
                sys.modules["__main__"].RUN = run
                run.go()
                return
            said = {"from": "base"}
        runs[mine] = command
        its.close()
        for fd in fds:
            os.close(fd)
        said["deciding"], said["notes"] = round(1e3 * (t1 - t0), 1), notes[:3]
        log.write(json.dumps(said) + "\n")
        caller.sendall(json.dumps(said).encode())
        caller.close()


main()
