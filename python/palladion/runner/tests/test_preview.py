"""`palladion preview`: a script run in the spare builder process does what `python3 scene.py`
does, and is given to the spare only when that holds (runner/spare.py, cpp/daemon/cli/src/preview.h)."""

from __future__ import annotations

import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import pytest

from palladion.client import default_daemon
from palladion.film.tests.test_copies import alive

PALLADION = default_daemon().with_name("palladion")
SDK = Path(__file__).resolve().parents[3]  # python/
pytestmark = pytest.mark.skipif(not default_daemon().exists() or not PALLADION.exists() or not shutil.which("python3"),
                                reason="no palladiond and palladion built, or no python3 on PATH")

BASE = "import palladion\nfrom palladion import *\n"
RUN = "\nif __name__ == '__main__':\n    palladion.run(build())\n"
DOT = BASE + ("def build():\n    s = Scene(fps=30)\n    s.add(Dot(key='a'))\n    s.timeline = Wait(.5)\n    return s\n") + RUN
SCRIPTS = {
    "scene": DOT,
    "helper": BASE + "from helper import R\ndef build():\n    s = Scene(fps=30)\n    s.add(Dot(radius=R, key='a'))\n"
              "    s.timeline = Wait(.5)\n    return s\n" + RUN,
    "random": BASE + "import random, numpy as np\ndef build():\n    s = Scene(fps=30)\n    random.seed(3)\n"
              "    rng = np.random.default_rng(4)\n    for i in range(5):\n"
              "        s.add(Dot(key=f'd{i}').move_to((random.random(), float(rng.random()), 0)))\n"
              "    s.timeline = Wait(.5)\n    return s\n" + RUN,
    "measured": BASE + "def build():\n    s = Scene(fps=30)\n    t = MathTex('a^2', key='t')\n    print(round(t.width, 3))\n"
                "    s.add(t)\n    s.timeline = Wait(.5)\n    return s\n" + RUN,
    "bad_tex": BASE + "def build():\n    s = Scene(fps=30)\n    s.add(MathTex(r'\\frac{a', key='t'))\n"
               "    s.timeline = Wait(.5)\n    return s\n" + RUN,
    "diagnostic": BASE + "s = Scene(fps=30)\nx = ValueTracker(0.)\ns.add(x)\n"
                  "s.timeline = x.animate(run_time=1.).set_value(2.)\nfloat(x.value + palladion.expr.time())\n",
    "name_error": BASE + "def build():\n    return Scen(fps=30)\n" + RUN,
    "chained": "try:\n    1 / 0\nexcept ZeroDivisionError as e:\n    raise ValueError('two') from e\n",
    "syntax": BASE + "def build(:\n    pass\n",
    "forgot_an_import": "import palladion\nprint(palladion.run.__name__)\npalladion.chart.BarChart\n",
    "forgot_the_runner": "import palladion\npalladion.runner\n",
    "imports_a_part": "import palladion.chart\nprint(palladion.chart.BarChart.__name__, palladion.chart.bars.__name__)\n"
                      "from palladion.runner import EXIT_OK\nimport palladion.client.client as c\n"
                      "print(c.Client is palladion.client.Client, palladion.runner.EXIT_OK == EXIT_OK)\n",
    "modules": "import sys\nprint(sorted(m for m in sys.modules if m.startswith('palladion')))\nimport palladion\n"
               "print(sorted(m for m in sys.modules if m.startswith('palladion')))\n"
               "print(palladion.__spec__.origin, palladion.__spec__.loader.__class__.__name__, sorted(vars(palladion)))\n"
               "import palladion.narration\nprint(sorted(m for m in sys.modules if m.startswith('palladion')))\n",
    "own_hook": "import sys, traceback\ndef hook(kind, error, tb):\n    print('mine', traceback.extract_tb(tb))\n"
                "sys.excepthook = hook\nimport palladion\nraise RuntimeError('x')\n",
    "exit_text": BASE + "import sys\nprint('hello')\nsys.exit('no')\n",
    "exit_3": BASE + "import atexit, sys\natexit.register(print, 'last')\nsys.exit(3)\n",
    "exits_at_once": BASE + "import os\nprint('x', flush=True)\nos._exit(7)\n",
    "killed": BASE + "import os, signal\nos.kill(os.getpid(), signal.SIGKILL)\n",
    "interrupted": BASE + "import os, signal\nos.kill(os.getpid(), signal.SIGINT)\n",
    "process": BASE + "import os, resource, sys\nprint(sys.argv, os.getcwd(), __file__, __name__, __spec__, sys.path)\n"
               "print(sorted(globals().keys() & {'__builtins__', '__annotations__', '__doc__', '__file__', '__loader__',"
               " '__cached__', '__package__'}), type(__loader__).__name__, sys.orig_argv, sys.executable, sys.prefix)\n"
               "print(sorted(os.environ.items() - {('SHLVL', os.environ.get('SHLVL'))}), sys.flags, sys._xoptions)\n"
               "print(sys.stdin.read(), sys.stdout.encoding, sys.stdout.line_buffering, sys.stderr.line_buffering)\n"
               "print(resource.getrlimit(resource.RLIMIT_NOFILE), os.umask(0), os.nice(0), sorted(os.listdir('/dev/fd'), key=int))\n"
               "print(sorted(set(sys.modules) & {'json', 'numpy', 'argparse', 'typing', 'signal', 'importlib.util'}))\n"
               "import signal\nprint([signal.getsignal(n) for n in range(1, 32)], signal.pthread_sigmask(signal.SIG_BLOCK, []))\n",
}


class Bench:
    def __init__(self, tmp_path: Path):
        self.dir = tmp_path
        self.runtime = Path(tempfile.mkdtemp(prefix="pldrt-preview-", dir="/tmp"))  # short: it holds sockets
        self.env = {**os.environ, "PALLADION_RUNTIME_DIR": str(self.runtime), "PALLADION_CACHE_DIR": str(tmp_path / "cache"),
                    "PYTHONPATH": f"{SDK}:{SDK / 'palladion_materializer' / 'src'}", "PYTHONDONTWRITEBYTECODE": "1"}

    def script(self, name: str, text: str) -> Path:
        d = self.dir / name
        d.mkdir(exist_ok=True)
        (d / "scene.py").write_text(text)
        (d / "helper.py").write_text("R = .3\n")
        return d / "scene.py"

    def run(self, *command, cwd=None, env=None, text="in"):
        p = subprocess.run([str(c) for c in command], cwd=cwd, env=env or self.env, input=text, capture_output=True,
                           text=True, timeout=60)
        said = re.sub(r"palladion: (measure provider: )?started palladiond.*\n", "", p.stderr)
        return p.returncode, p.stdout, said

    def preview(self, script, *flags, **kw):
        return self.run(PALLADION, "preview", script, "--no-sheet", *flags, **kw)

    def log(self) -> str:
        return "".join(p.read_text() for p in self.runtime.glob("spare-*.log"))

    def runs(self) -> int:
        """How many scripts the keeper that is up now has given to a spare."""
        return self.log().count("\nrun ") + self.log().startswith("run ")

    def in_spare(self, run):
        """What `run()` gives when a spare has run its script. It is run again where the keeper left instead, as it does
        when another test of the suite touches a file of the tree that the spare had read."""
        for _ in range(5):
            before = self.runs()
            got = run()
            end = time.monotonic() + 2  # the keeper writes its line beside the script's start
            while self.runs() != before + 1 and time.monotonic() < end:
                time.sleep(.01)
            if self.runs() == before + 1:
                return got
            self.spare_ready()
        pytest.fail(f"it never ran in a spare: {self.log()}")

    def spare_ready(self) -> None:
        """A daemon and a keeper with a spare: until a preview runs in one."""
        script = self.script("warm", DOT)
        for _ in range(40):
            code, _, said = self.preview(script)
            assert code == 0, said + self.log()
            if json.loads((script.parent / "scene.out/report.json").read_text())["builder"]["process"] == "spare":
                return
            time.sleep(.25)
        pytest.fail(f"no spare came up: {self.log()}")

    def close(self) -> None:
        self.run(PALLADION, "daemon", "stop")
        end = time.monotonic() + 60  # a busy machine takes its time over ending the daemon
        while list(self.runtime.glob("spare-*.sock")) and time.monotonic() < end:
            time.sleep(.05)
        left = list(self.runtime.glob("spare-*.sock"))
        shutil.rmtree(self.runtime, ignore_errors=True)
        assert not left, "the keeper outlived its daemon"


@pytest.fixture(scope="module")
def bench(tmp_path_factory):
    b = Bench(tmp_path_factory.mktemp("preview"))
    try:
        b.spare_ready()
        yield b
    finally:
        b.close()


def package(script: Path) -> str | None:
    """The hash of the package a run left, which is removed with everything else it left."""
    out, found = script.with_name("scene.out"), None
    if (out / "report.json").exists():
        jobs = json.loads((out / "report.json").read_text())["jobs"]
        found = next((j.get("package_hash") for j in jobs if j["job"] == "build"), None)
    shutil.rmtree(out, ignore_errors=True)
    return found


@pytest.mark.parametrize("name", SCRIPTS)
def test_the_spare_runs_a_script_as_a_fresh_python_does(bench, name):
    script = bench.script(name, SCRIPTS[name])
    fresh = (*bench.run("python3", script, "--preset", "preview", cwd=script.parent), package(script))
    assert bench.in_spare(lambda: (*bench.preview(script, "--preset", "preview", cwd=script.parent), package(script))) == fresh


LOADED = """import ast, importlib, sys, types
import palladion, palladion.runner as R
R.preload(), R._schema()
spare = ast.parse(open(R.__file__.replace("__init__", "spare")).read())
for name in ast.literal_eval(next(s.value for s in spare.body if isinstance(s, ast.Assign) and s.targets[0].id == "EXTRAS")):
    importlib.import_module(name)
had, script = set(sys.modules), sys.argv.pop(1)
main = sys.modules["__main__"] = types.ModuleType("__main__")
main.__file__ = script
try:
    exec(compile(open(script).read(), script, "exec"), main.__dict__)
finally:
    print([m for m in sys.modules if m not in had and m.startswith("palladion")])
"""


@pytest.mark.parametrize("writer", ["", "python"])
def test_a_preloaded_process_writes_with_the_writer_asked_for(tmp_path, writer):
    """The compiled field functions are in place before the writer is chosen; a Python one is served by them too."""
    said = []
    for preload in ("0\n", "import palladion.runner as R; R.preload()\n"):
        script = tmp_path / "wire.py"
        script.write_text("import sys\n" + preload + """import hashlib
from palladion import *
from palladion.ir import builder
s = Scene(fps=10)
a = Square()
s.play(Create(a))
s.play(a.animate.shift(RIGHT))
print(hashlib.sha256(s.to_wire()).hexdigest(), builder.report()["writer"])
""")
        got = subprocess.run([sys.executable, script], capture_output=True, text=True,
                             env={**os.environ, "PALLADION_WIRE_WRITER": writer})
        assert got.returncode == 0, got.stderr
        said.append(got.stdout.split())
    assert said[0][1] == said[1][1] and (not writer or said[0][1] == writer) and len(said[0][0]) == len(said[1][0]) == 64
    assert said[0][0] == said[1][0]


def test_the_spare_has_loaded_what_a_scene_of_plays_imports(bench):
    """`EXTRAS`: a module that is missing there is read from disk in every run."""
    script = bench.script("plays", BASE + """def build():
    s = Scene(fps=30)
    title, dot, x = Text("title").to_edge(UP), Dot(key="dot"), ValueTracker(0.)
    s.play(Write(title), Create(dot))
    s.play(dot.animate.shift(RIGHT), x.animate.set_value(2.))
    row = VGroup(Square(), Circle(), Arrow(LEFT, RIGHT)).arrange(RIGHT).next_to(dot, DOWN)
    s.play(LaggedStart(*[FadeIn(m) for m in row]), run_time=1)
    ax = Axes(x_range=(0, 3), y_range=(0, 3))
    s.play(FadeOut(row), Create(ax), Create(ax.plot(lambda t: t)), Transform(dot, Square().shift(LEFT)))
    s.wait(.5)
    return s
""" + RUN)
    (script.parent / "loaded.py").write_text(LOADED)
    code, out, said = bench.run("python3", script.parent / "loaded.py", script, "--build", cwd=script.parent)
    assert (code, out.splitlines()[-1:]) == (0, ["[]"]), said


def test_a_run_in_the_spare_reads_nothing_of_the_sdk_from_disk(bench):
    """Nor what a script's reads and layouts ask for, though the SDK opens its compiled parts by their files, which no
    path leads to."""
    script = bench.script("from_disk", """import importlib._bootstrap_external as B
read, was = [], B._LoaderBasics.exec_module
B._LoaderBasics.exec_module = lambda self, module: (read.append(module.__name__), was(self, module))[1]
""" + BASE + """def build():
    s = Scene(fps=30)
    row = Flex(Text("one"), Text("two").copy(), gap=.5)
    s.play(FadeIn(row))
    print(row.width > 0, [name for name in read if name.startswith("palladion")])
    return s
""" + RUN)
    code, out, said = bench.in_spare(lambda: bench.preview(script, "--build"))
    assert (code, out.splitlines()[:1]) == (0, ["True []"]), said


SCIPY_READ = """import importlib._bootstrap_external as B, sys
read, was = [], B._LoaderBasics.exec_module
B._LoaderBasics.exec_module = lambda self, module: (read.append(module.__name__), was(self, module))[1]
""" + BASE + """def build():
    IMPORT
    print("read", [name for name in read if name.startswith("scipy")][:3])
    print(sorted(name for name in sys.modules if name.startswith("scipy")))
    s = Scene(fps=30)
    s.add(Dot(key="a"))
    s.timeline = Wait(.5)
    END
    return s
""" + RUN


def test_the_scipy_a_script_uses_is_loaded_by_the_next_spare(bench):
    """And by the one after a run that failed; and gone once a script that used none has ended well. Each step stands on
    what the spare of the one before it left: where one was a fresh run, as on a machine that is too busy, all begin again."""
    script = bench.script("scipy", "")
    used = lambda: [name for p in bench.runtime.glob("spare-*.used") for name in p.read_text().split()]

    class Fresh(Exception):
        pass

    def run(line, end=""):
        script.write_text(SCIPY_READ.replace("IMPORT", line).replace("END", end))
        before = bench.runs()
        code, out, said = bench.preview(script, "--build")
        assert code == (1 if end else 0), said
        until = time.monotonic() + 2  # the keeper writes its line beside the script's start
        while bench.runs() != before + 1:
            if time.monotonic() > until:
                raise Fresh
            time.sleep(.01)
        return [line for line in out.splitlines() if line.startswith(("read", "["))]

    def fresh():
        return bench.run("python3", script, "--build")[1].splitlines()

    def steps():
        run("from scipy.spatial import cKDTree")
        assert "scipy.spatial" in used() and "scipy.ndimage" not in used()
        alone = fresh()
        assert "scipy" in alone[0] and run("from scipy.spatial import cKDTree") == ["read []", alone[1]]
        run("import scipy.ndimage", "raise ValueError")
        assert {"scipy.spatial", "scipy.ndimage"} <= set(used())
        assert run("from scipy.spatial import cKDTree") == ["read []", alone[1]]  # and not ndimage, which is loaded
        for line in ("0", "import scipy.sparse"):  # it sets a filter of `warnings`: there once a script imports it, and not before
            run("import scipy.sparse")
            assert "scipy.sparse" in used()
            line = f"import warnings; warnings.filterwarnings('error', 'mine'); {line}; print([str(f) for f in warnings.filters])"
            got = run(line)
            assert ("matrix subclass" in got[0]) == ("sparse" in line) and got[1] == "read []"
            assert got[0] == fresh()[0]
        run("pass")
        assert used() == []

    for _ in range(8):
        bench.spare_ready()
        try:
            return steps()
        except Fresh:
            pass
    pytest.fail(f"it never ran in spares alone: {bench.log()}")


def test_a_list_of_scipy_that_nobody_can_read_costs_no_spare(bench):
    script = bench.script("unread", DOT)
    bench.in_spare(lambda: bench.preview(script, "--build"))
    (path,) = bench.runtime.glob("spare-*.sock")
    for left in (b"\xff\xfe scipy", b"scipy.nothing of this name\n"):
        path.with_name(path.name + ".used").write_bytes(left)
        for _ in range(3):
            assert bench.in_spare(lambda: bench.preview(script, "--build"))[0] == 0


@pytest.mark.parametrize("spelled", ["scene.py", "./scene.py", "../process/scene.py", "link.py"])
def test_the_script_is_named_as_the_caller_named_it(bench, spelled):
    script = bench.script("process", SCRIPTS["process"])
    link = script.with_name("link.py")
    if not link.is_symlink():
        link.symlink_to("../helper/scene.py")
        bench.script("helper", SCRIPTS["process"])
    spare = bench.in_spare(lambda: bench.preview(spelled, cwd=script.parent))
    assert spare == bench.run("python3", spelled, cwd=script.parent)


def test_a_script_that_puts_another_sdk_first_gets_that_one(bench, tmp_path):
    other = tmp_path / "other" / "python"
    other.parent.mkdir()
    shutil.copytree(SDK, other, ignore=shutil.ignore_patterns("__pycache__", "tests"))
    (tmp_path / "other" / "cpp").symlink_to(SDK.parent / "cpp")
    script = bench.script("other_sdk", f"import sys\nsys.path.insert(0, {str(other)!r})\n" + SCRIPTS["modules"] + DOT)
    env = {**bench.env, "PALLADION_DAEMON": str(default_daemon())}
    fresh = (*bench.run("python3", script, env=env), package(script))
    code, out, err = bench.in_spare(lambda: bench.preview(script, env=env))
    report = json.loads((script.parent / "scene.out/report.json").read_text())
    assert (code, out, err, package(script)) == fresh and code == 0
    assert str(other) in out and report["builder"]["process"] == "fresh"


@pytest.mark.parametrize("text", [
    "import json\nprint(json.MINE)\n",  # beside the script
    "open('ran', 'a').write('x')\nimport sys, json\nsys.path.insert(0, 'theirs')\nimport palladion, queue, argparse\n"
    "print(json.loads('1'), queue.MINE, argparse.MINE, len(open('ran').read()))\n",
    "import sys\nsys.path.insert(0, 'theirs')\nimport palladion\nimport queue\nprint(queue.MINE)\n",
    "import sys\nimport palladion\nsys.path.insert(0, 'theirs')\nimport argparse, queue\nprint(argparse.MINE, queue.MINE)\n",
])
def test_the_scripts_own_modules_come_before_the_ones_the_spare_has(bench, tmp_path, text):
    script = tmp_path / "scene.py"
    script.write_text(text)
    (tmp_path / "theirs").mkdir()
    for module in ("queue", "argparse", *["json"] * text.startswith("import json")):
        path = tmp_path / ("json.py" if module == "json" else f"theirs/{module}.py")
        path.write_text("MINE = 1\n")
    fresh = bench.run("python3", script, cwd=tmp_path)

    def spare():
        (tmp_path / "ran").unlink(missing_ok=True)  # its first line writes this: it runs once
        return bench.preview(script, cwd=tmp_path)

    assert bench.in_spare(spare) == fresh and fresh[0] == 0, fresh


def test_the_callers_descriptors_and_signals_are_the_runs(bench):
    script = bench.script("inherits", "import os, signal, sys\nos.write(7, b'seven')\nprint(open('/dev/fd/9').read())\n"
                          "print([signal.getsignal(n) for n in range(1, 32)], signal.pthread_sigmask(signal.SIG_BLOCK, []))\n"
                          "print(sorted(os.listdir('/dev/fd'), key=int))\n")
    told = script.with_name("told.txt")
    env = {**bench.env, "SCRIPT": str(script), "TOLD": str(told), "PALLADION": str(PALLADION)}
    blocks = "import signal, os, sys; signal.pthread_sigmask(signal.SIG_BLOCK, [signal.SIGCHLD, signal.SIGUSR1]); " \
             "os.execvp(sys.argv[1], sys.argv[1:])"

    def run(command):
        line = f"trap '' HUP INT; {command} 7>\"$TOLD\" 9<<<nine"
        return bench.run(sys.executable, "-c", blocks, "bash", "-c", line, env=env), told.read_text()

    fresh, spare = run('python3 "$SCRIPT"'), bench.in_spare(lambda: run('"$PALLADION" preview "$SCRIPT"'))
    assert spare == fresh and fresh[0][0] == 0 and fresh[1] == "seven", (fresh, spare)


def test_a_pipe_the_run_closes_is_held_by_nobody_else(bench):
    script = bench.script("closes", "import os\nos.close(11)\nprint(os.read(12, 9), os.read(12, 9))\n")
    piped = "import os, sys; r, w = os.pipe(); os.dup2(w, 11); os.dup2(r, 12); os.write(w, b'pipe'); " \
            "os.close(r); os.close(w); os.execvp(sys.argv[1], sys.argv[1:])"
    assert bench.in_spare(lambda: bench.run(sys.executable, "-c", piped, PALLADION, "preview", script)) == (0, "b'pipe' b''\n", "")


def test_the_python_is_the_one_a_shell_would_run(bench, tmp_path):
    (tmp_path / "bin").mkdir()
    (tmp_path / "bin" / "python3").write_text("#!/bin/sh\necho mine \"$@\"\n")
    (tmp_path / "bin" / "python3").chmod(0o755)
    (tmp_path / "scene.py").write_text("")
    env = {**bench.env, "PATH": f"bin:{bench.env['PATH']}"}
    assert bench.preview("scene.py", cwd=tmp_path, env=env) == (0, "mine scene.py\n", "")


def test_a_caller_that_gives_up_gives_its_descriptors_back(tmp_path):
    """A caller that goes while the first spare loads: its output pipe ends, and the spare is the next caller's."""
    b = Bench(tmp_path)
    try:
        script = b.script("early", DOT)
        assert b.preview(script)[0] == 0  # fresh; its keeper loads the first spare
        end = time.monotonic() + 10
        while not list(b.runtime.glob("spare-*.sock")) and time.monotonic() < end:
            time.sleep(.005)
        p = subprocess.Popen([str(PALLADION), "preview", str(script)], env=b.env, stdout=subprocess.PIPE)
        time.sleep(.05)
        p.kill()
        assert p.communicate(timeout=5) == (b"", None)
        b.spare_ready()
    finally:
        b.close()


def test_a_signal_reaches_the_run_and_a_caller_that_dies_takes_it_along(bench):
    script = bench.script("sleeps", "import os, sys, time\nprint(os.getpid(), flush=True)\ntime.sleep(60)\n")
    for kill, status in ((signal.SIGTERM, -signal.SIGTERM), (signal.SIGINT, -signal.SIGINT), (signal.SIGKILL, -signal.SIGKILL)):
        def killed():
            p = subprocess.Popen([str(PALLADION), "preview", str(script)], env=bench.env, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, text=True,  # a shell's background job, as this may be, ignores SIGINT
                                 preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL))
            pid = int(p.stdout.readline())
            p.send_signal(kill)
            return pid != p.pid, pid, p.communicate(timeout=20)[1], p.returncode

        others, pid, said, returned = bench.in_spare(killed)
        assert others and returned == status and ("KeyboardInterrupt" in said) == (kill == signal.SIGINT), said
        end = time.monotonic() + 10
        while time.monotonic() < end:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                break
            time.sleep(.02)
        else:
            pytest.fail("the run outlived its caller")


HOW = "from palladion import copies\nprint('scenes from', copies._begun and type(copies._begun.process).__name__)\n"


def by_scene(got: tuple) -> tuple:
    """`(status, {scene: its lines}, ...)` of a film's run, whose scenes end in any order."""
    code, *texts = got[:3]
    split = [{name: [line for line in t.splitlines() if line.partition(":")[0] == name] for name in {x.partition(":")[0] for x in t.splitlines()}}
             for t in texts]
    return code, *split


def test_a_films_scenes_are_run_by_a_copy_of_the_spare_as_by_a_process_of_the_films_own(bench):
    """With what the caller gave the film, whose open files and pipes are no scene's."""
    names = ["scene", "helper", "random", "measured", "bad_tex", "diagnostic", "modules", "own_hook", "exit_3", "killed", "process"]
    for name in names:
        bench.script(name, SCRIPTS[name])
    listed = ", ".join(f"P.Shot('../{n}/scene.py', name={n!r})" for n in names)
    script = bench.script("film", f"import palladion as P\n{HOW}if __name__ == '__main__':\n    P.run(P.Film({listed}))\n")
    pipes = "import os, sys; r, w = os.pipe(); os.dup2(w, 11); os.dup2(r, 3); os.close(r); os.close(w); os.environ['MINE'] = 'x y'; " \
            "import signal; signal.signal(signal.SIGUSR2, signal.SIG_IGN); os.execvp(sys.argv[1], sys.argv[1:])"

    def run(*command):
        shutil.rmtree(script.with_name("scene.out"), ignore_errors=True)
        got = by_scene(bench.run(sys.executable, "-c", pipes, *command, script, *["--no-sheet"] * (len(command) > 1), cwd=script.parent))
        shots = json.loads((script.parent / "scene.out/report.json").read_text())["shots"]
        packages = [f.read_bytes() for f in sorted(script.parent.glob("scene.out/*/*.pldn"))]
        return *got, {s["name"]: s["status"] for s in shots}, packages

    fresh, spare = run("python3"), bench.in_spare(lambda: run(PALLADION, "preview"))
    assert fresh[1].pop("scenes from Popen") and spare[1].pop("scenes from _Forked")
    for name in names:
        for i in (1, 2, 3):
            assert spare[i].get(name) == fresh[i].get(name), name
    assert spare == fresh and fresh[0] == 3 and len(fresh[4]) == 4
    assert fresh[3] == dict.fromkeys(names, 0) | {"bad_tex": 1, "diagnostic": 1, "own_hook": 1, "exit_3": 3, "killed": -9}


def test_a_film_and_its_scenes_have_the_callers_temporary_directory(bench, tmp_path):
    said = "import tempfile\nprint('files in', tempfile.gettempdir())\n"
    bench.script("tmp_a", said)
    script = bench.script("film", f"import palladion as P\n{HOW}{said}P.run(P.Film(P.Shot('../tmp_a/scene.py', name='a')))\n")
    _, out, _ = bench.in_spare(lambda: bench.preview(script, env={**bench.env, "TMPDIR": str(tmp_path)}))
    assert "_Forked" in out and [line for line in out.splitlines() if "files in" in line] == [f"files in {tmp_path}", f"a: files in {tmp_path}"]


def test_a_films_scenes_draw_different_numbers(bench):
    for n in "xy":
        bench.script(f"draws_{n}", "import random, numpy as np\nprint(random.random(), np.random.rand())\n")
    script = bench.script("film", f"import palladion as P\n{HOW}P.run(P.Film(P.Shot('../draws_x/scene.py', name='x'), P.Shot('../draws_y/scene.py', name='y')))\n")
    _, out, _ = bench.in_spare(lambda: bench.preview(script))
    drawn = [line.split()[1:] for line in out.splitlines() if line[:3] in ("x: ", "y: ")]
    assert "_Forked" in out and len({n for scene in drawn for n in scene}) == 4, out


def test_a_film_that_changes_what_a_load_reads_has_a_process_of_its_own(bench):
    bench.script("scene", DOT)
    script = bench.script("film", f"import atexit, os\nimport palladion as P\n{HOW}os.environ['SOMETHING'] = '1'\nprint(copies._begun.process.pid)\n"
                                  "P.run(P.Film('../scene/scene.py'))\n")
    code, out, said = bench.in_spare(lambda: bench.preview(script))
    assert code == 0 and "scenes from _Forked" in out and not alive(int(out.splitlines()[1])), said
    assert "scene: palladion: done" in said


@pytest.mark.parametrize("how", [signal.SIGINT, signal.SIGTERM, signal.SIGKILL, None])
def test_nothing_of_a_film_outlives_its_caller(bench, tmp_path, how):
    """However it goes: by a signal, or by an error of the film's script before it is run."""
    text = ("import os, subprocess, time\np = subprocess.Popen(['sleep', '120'])\n"
            "print(os.getpid(), os.getppid(), p.pid, file=open(f'{os.environ[\"TOLD\"]}/{os.getpid()}', 'w'))\ntime.sleep(120)\n")
    for n in "ab":
        bench.script(f"stays_{n}", text)
    listed = "P.Film(P.Shot('../stays_a/scene.py', name='a'), P.Shot('../stays_b/scene.py', name='b'))"
    script = bench.script("film", f"import os\nimport palladion as P\n{HOW}print(copies._begun.process.pid, flush=True)\n"
                                  + (f"P.run({listed})\n" if how else "1 / 0\nP.Film()\n"))

    def run():
        told = Path(tempfile.mkdtemp(dir=tmp_path))
        p = subprocess.Popen([str(PALLADION), "preview", str(script)], env={**bench.env, "TOLD": str(told)}, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True, preexec_fn=lambda: signal.signal(signal.SIGINT, signal.SIG_DFL))
        found = {int(p.stdout.readline()) for _ in range(1) if "_Forked" in p.stdout.readline()}
        end = time.monotonic() + 60
        while how and time.monotonic() < end and [len(f.read_text().split()) for f in told.iterdir()] != [3, 3]:
            time.sleep(.02)
        if how:
            p.send_signal(how)
        p.communicate(timeout=30)
        return p.returncode, found | {int(n) for f in told.iterdir() for n in f.read_text().split()}

    code, pids = bench.in_spare(run)
    assert code == (-how if how else 1) and len(pids) == (5 if how else 1)
    end = time.monotonic() + 20
    while any(map(alive, pids)) and time.monotonic() < end:
        time.sleep(.02)
    assert not [n for n in pids if alive(n)]

def test_at_writes_that_frame_before_the_sheet(bench):
    script = bench.script("at", DOT)
    code, _, said = bench.run(PALLADION, "preview", script, "--at", "0.2")
    if ("no vulkan device" in said or "no metal device" in said) and not os.environ.get("PALLADION_REQUIRE_GPU"):
        pytest.skip("no GPU on this host")
    out = script.with_name("scene.out")
    report = json.loads((out / "report.json").read_text())
    assert code == 0 and [j["job"] for j in report["jobs"]] == ["build", "frame", "sheet"], said
    assert report["jobs"][1]["frame"] == 6 and f"palladion: frame 6 (0.2 s): {out / 'scene.frame.png'}" in said
    assert (out / "scene.frame.png").read_bytes()[:4] == b"\x89PNG" and (out / "scene.sheet.png").exists()


def test_two_at_once_one_of_them_fresh(bench):
    scripts = [bench.script(f"pair{i}", DOT) for i in range(2)]
    ps = [subprocess.Popen([str(PALLADION), "preview", str(s), "--no-sheet"], env=bench.env, stderr=subprocess.PIPE) for s in scripts]
    assert [p.wait(60) for p in ps] == [0, 0]
    for p in ps:
        p.stderr.close()
    assert package(scripts[0]) == package(scripts[1]) is not None


def test_another_start_up_environment_is_a_fresh_run_and_a_changed_sdk_file_is_the_one_used(tmp_path):
    """On a copy of the SDK, which the test may change."""
    b = Bench(tmp_path)
    copy = tmp_path / "sdk" / "python"
    shutil.copytree(SDK, copy, ignore=shutil.ignore_patterns("__pycache__", "tests"))
    (tmp_path / "sdk" / "cpp").symlink_to(SDK.parent / "cpp")
    b.env.update(PYTHONPATH=f"{copy}:{copy / 'palladion_materializer' / 'src'}", PALLADION_DAEMON=str(default_daemon()))
    try:
        time.sleep(.2)  # the copy is older than the load
        b.spare_ready()
        script = b.script("scene", "import palladion.chart.bars as bars\nprint(getattr(bars, 'ADDED', None))\n" + DOT)

        def run():
            code, said, err = b.preview(script)
            assert code == 0, err
            return json.loads((script.parent / "scene.out/report.json").read_text())["builder"]["process"], said

        b.env["PYTHONHASHSEED"] = "0"
        assert run() == ("fresh", "None\n")
        b.spare_ready()
        chart = copy / "palladion" / "chart" / "bars.py"
        for n in range(3):
            time.sleep(2 * (n > 0))  # the first write falls into the next spare's load, the others after it
            chart.write_text(chart.read_text() + f"ADDED = {n}\n")
            assert run()[1] == f"{n}\n"  # whichever process ran it
            time.sleep(.2)
            b.spare_ready()
    finally:
        b.close()


@pytest.mark.parametrize("scipy", [False, True], ids=["sdk", "scipy"])
def test_what_the_load_reads_is_what_the_keeper_watches(tmp_path, scipy):
    """Every file the load opens is stamped (or is a module's compiled form), and every environment
    variable it reads is one that callers must share (`read_at_start` in preview.cpp)."""
    source = (SDK.parent / "cpp/daemon/cli/src/preview.cpp").read_text()
    prefixes = tuple(re.findall(r'"([^"]*)"', source.split("kPrefixes[] = {")[1].split("};")[0]))
    boot = "".join(re.findall(r'^    "(.*)"', source.split("kBoot =")[1].split(";\n\n")[0], re.M))
    used = tmp_path / "used"
    if scipy:
        used.write_text(re.search(r"^SCIPY = \((.*?)\)", (SDK / "palladion/runner/spare.py").read_text(), re.M | re.S)[1]
                        .replace('"', "").replace(",", " "))
    probe = f"""
import fcntl, os, socket, sys, json
opened, read = set(), set()
here, there = (socket.socket(fileno=fcntl.fcntl(s, fcntl.F_DUPFD, 9)) for s in socket.socketpair())
os.dup2(there.fileno(), 3); there.close()
class Env(type(os.environ)):
    def __getitem__(self, key):
        if not isinstance(key, str): raise TypeError(key)
        read.add(key); return super().__getitem__(key)
os.environ.__class__ = Env
sys.addaudithook(lambda e, a: opened.add(str(a[0])) if e == 'open' and isinstance(a[0], str) else None)
pid = os.getpid()
import threading
def hear():
    text = b''
    while not text.endswith(b'ready\\n'): text += here.recv(1 << 16)
    json.dump([text.decode(), sorted(opened), sorted(read)], open({str(tmp_path / 'heard')!r}, 'w'))
    here.close()  # the spare ends
threading.Thread(target=hear).start()
exec({boot!r})
"""
    env = {k: v for k, v in os.environ.items()} | {"PYTHONPATH": f"{SDK}:{SDK / 'palladion_materializer' / 'src'}"}
    p = subprocess.run([sys.executable, "-c", probe, str(used)], env=env, capture_output=True, text=True, timeout=60)
    assert p.returncode == 0 and not p.stderr, p.stderr
    text, opened, read = json.loads((tmp_path / "heard").read_text())
    lines = text.splitlines()
    files = {line.split(" ", 5)[5] for line in lines if line.startswith("file ")}
    assert len(files) > 200 and lines[-1] == "ready"
    assert any("/scipy/signal/" in f for f in files) == scipy
    mine = {f for f in opened if f.startswith(str(SDK.parent)) and "__pycache__" not in f}
    assert mine <= files
    assert [v for v in read if not (v + "=").startswith(prefixes)] == []
