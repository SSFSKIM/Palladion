"""The processes of a film's run: each scene's script does what it does in a Python of its own, at the
same time as the others, and none of them is left when the film's process is gone. No daemon is used."""

from __future__ import annotations

import dataclasses
import os
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

import pytest

from palladion import copies

from .bench import SDK, Bench

FILM = "import palladion as P\nif __name__ == '__main__':\n    P.run(P.Film({}))\n"
SCRIPTS = {
    "one/scene_a.py": "import palladion, helper\nprint(helper.WHERE, helper.__file__, __file__, __name__)\n",
    "two/scene_b.py": "import helper, palladion\nprint(helper.WHERE)\nimport palladion.chart\nprint(sorted(vars(helper)))\n",
    "argv.py": "import os, sys\nprint(sys.argv, sys.path, os.getcwd(), sorted(os.listdir('/dev/fd'), key=int))\n",
    "theme.py": "import dataclasses, palladion as P\nP.set_theme(dataclasses.replace(P.current_theme(), frame_height=10.))\n"
                "print(P.current_theme().frame_height)\n",
    "theme_kept.py": "import time, palladion as P\ntime.sleep(.3)\nprint(P.current_theme().frame_height)\n",
    "seeded.py": "import random, numpy as np\nrandom.seed(3), np.random.seed(4)\nprint(random.random(), np.random.rand())\n",
    "raises.py": "import palladion as P\ndef f():\n    raise ValueError('no such thing')\nprint('before')\nf()\n",
    "diagnostic.py": "import palladion as P\ns = P.Scene(fps=30)\nx = P.ValueTracker(0.)\ns.add(x)\n"
                     "s.timeline = x.animate(run_time=1.).set_value(2.)\nfloat(x.value + P.expr.time())\n",
    "says.py": "import sys\nsys.stdout.write('one\\n\\ntwo')\nprint('err', file=sys.stderr)\nsys.exit('leaves')\n",
    "status.py": "import atexit, sys, palladion\natexit.register(print, 'last')\nsys.exit(7)\n",
    "killed.py": "import os, signal\nos.kill(os.getpid(), signal.SIGTERM)\n",
    "signals.py": "import signal\nprint([signal.getsignal(n) for n in range(1, 32)], signal.pthread_sigmask(signal.SIG_BLOCK, []))\n",
    "modules.py": "import sys\nprint(sorted(m for m in sys.modules if m.startswith('palladion')))\nimport palladion\n"
                  "print(sorted(m for m in sys.modules if m.startswith('palladion')), sys.flags, sys.warnoptions)\n",
    "blas.py": "import numpy as np\na = np.arange(640000.).reshape(800, 800) % 7\nprint(float((a @ a).sum()))\n",
}


@pytest.fixture(scope="module")
def bench(tmp_path_factory):
    b = Bench(tmp_path_factory.mktemp("film"))
    for name, text in SCRIPTS.items():
        b.write(name, text)
    b.write("one/helper.py", "WHERE = 'one'\n")
    b.write("two/helper.py", "WHERE = 'two'\n")
    return b


@pytest.mark.parametrize("how", ["copied", "started"])
def test_a_script_does_what_it_does_in_its_own_python(bench, how):
    film = bench.write("film.py", FILM.format(", ".join(f"'{name}'" for name in SCRIPTS)))
    if how == "started":  # what the load prints, every run prints: none is a copy
        bench.write("noisy/dataclasses.py", f"print('mine')\nexec(compile(open({dataclasses.__file__!r}).read(), 'dataclasses', 'exec'))\n")
        bench.env["PYTHONPATH"] = f"{bench.root / 'noisy'}:{bench.env['PYTHONPATH']}"
    try:
        scenes = {Path(name).stem: (bench.root / name, []) for name in SCRIPTS}
        whole, filmed, own = bench.films_and_own(film, scenes)
        for name in scenes:
            mine = own[name]
            if mine[1] and not mine[1].endswith("\n"):  # a line of its own, under a film
                mine = mine[0], mine[1] + "\n", *mine[2:]
            assert filmed[name] == mine, name
        assert whole.returncode == 1 and ("scene_a: mine" in whole.stdout) == (how == "started")
        assert "killed: ended by signal 15" in whole.stderr
    finally:
        bench.env["PYTHONPATH"] = f"{SDK}:{SDK / 'palladion_materializer' / 'src'}"


@pytest.mark.parametrize("flags", [["-X", "dev"], ["-X", "importtime"]])  # a Python that may print as it starts
def test_a_python_that_prints_at_every_start_builds_a_film(bench, flags):
    film = bench.write("film.py", FILM.format("'argv.py', 'status.py'"))
    p = subprocess.run([sys.executable, *flags, str(film), "--out", str(bench.root / "out")], cwd=bench.root,
                       env=bench.env, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=180)
    assert "argv: ['" in p.stdout and "status: last" in p.stdout and p.returncode == 1, p.stderr[-2000:]


def test_unseeded_draws_differ(bench):
    draw = "import random, numpy as np\nprint(random.random(), np.random.rand())\n"
    for n in "xyz":
        bench.write(f"draw_{n}.py", draw)
    p = bench.python(bench.write("film.py", FILM.format("'draw_x.py', 'draw_y.py', 'draw_z.py'")), "--out", bench.root / "out")
    lines = [line.split()[1:] for line in p.stdout.splitlines()]
    assert len(lines) == 3 and len({a for a, _ in lines}) == len({b for _, b in lines}) == 3


def test_every_scene_has_a_process_of_its_own_and_the_film_makes_none(bench):
    text = ("import os\nimport palladion as P\nprint('loaded', os.getpid())\n"
            "def a():\n    print('made', os.getpid(), flush=True)\n    raise SystemExit(5)\n"
            "def b(): a()\ndef c(): a()\nif __name__ == '__main__':\n    P.run(P.Film(a, b, P.Shot(c), a))\n")
    p = bench.python(bench.write("three.py", text), "--out", bench.root / "out")
    made = [line.split(": made ")[1] for line in p.stdout.splitlines() if ": made " in line]
    film = next(line.split()[1] for line in p.stdout.splitlines() if line.startswith("loaded "))
    assert len(made) == len(set(made)) == 3 and film not in made and p.returncode == 1


def test_scene_is_that_scenes_own_run(bench):
    text = ("import sys\nimport palladion as P\ndef a():\n    raise SystemExit(5)\n"
            "def b():\n    raise AssertionError('another scene')\n"
            "if __name__ == '__main__':\n    P.run(P.Film(a, b, 'argv.py', 'inner.py'))\n")
    film = bench.write("two_scenes.py", text)
    bench.write("inner.py", FILM.format("'argv.py'"))
    assert bench.python(film, "--scene", "a").returncode == 5
    for spelled in (["--scene", "argv"], ["--scene=argv"]):
        assert bench.python(film, "--at", "3", *spelled, "--out", "o").stdout == \
            bench.python(bench.root / "argv.py", "--at", "3", "--out", "o").stdout
    p = bench.python(film, "--scene", "inner")
    assert p.returncode == 2 and "a film can't be a shot of a film" in p.stderr


def alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
        # One that nobody reaps, in a container, is a zombie.
        return sys.platform != "linux" or Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0] != "Z"
    except (ProcessLookupError, FileNotFoundError):
        return False


@pytest.mark.parametrize("how", [signal.SIGINT, signal.SIGTERM, signal.SIGKILL])
@pytest.mark.parametrize("inspect", ["", "1"])  # with it every scene is a Python of its own
def test_nothing_outlives_the_film(bench, how, inspect):
    told = bench.root / "told"
    shutil.rmtree(told, ignore_errors=True)
    told.mkdir()
    text = ("import os, signal, subprocess, sys, time\nsignal.signal(signal.SIGTERM, signal.SIG_IGN)\n"
            "p = subprocess.Popen(['sleep', '120'])\n"
            f"open({str(told)!r} + '/.' + str(os.getpid()), 'w').write(f'{{os.getpid()}} {{os.getppid()}} {{p.pid}}')\n"
            f"os.rename({str(told)!r} + '/.' + str(os.getpid()), {str(told)!r} + '/' + str(os.getpid()))\ntime.sleep(120)\n")
    for n in "xyz":
        bench.write(f"sleeps_{n}.py", text)
    film = bench.write("film.py", FILM.format("'sleeps_x.py', 'sleeps_y.py', 'sleeps_z.py'"))
    p = subprocess.Popen([sys.executable, str(film), "--out", str(bench.root / "out")], stdin=subprocess.DEVNULL,
                         env={**bench.env, "PYTHONINSPECT": inspect}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    end = time.monotonic() + 60
    while len([f for f in told.iterdir() if f.name[0] != "."]) < 3 and time.monotonic() < end:
        time.sleep(.02)
    pids = {int(n) for f in told.iterdir() for n in f.read_text().split()}
    assert len(pids) == 7 and p.pid not in pids  # three scenes, what each started, and the one process above them
    p.send_signal(how)
    p.wait(20)
    end = time.monotonic() + 20
    while any(map(alive, pids)) and time.monotonic() < end:
        time.sleep(.02)
    assert not [n for n in pids if alive(n)]


def test_nothing_is_left_after_the_run(bench):
    bench.write("leaves.py", "import os, subprocess\nprint(subprocess.Popen(['sleep', '120']).pid, os.getppid())\n")
    p = bench.python(bench.write("film.py", FILM.format("'leaves.py'")), "--out", bench.root / "out")
    left, above = map(int, p.stdout.split()[1:])
    end = time.monotonic() + 10
    while (alive(left) or alive(above)) and time.monotonic() < end:
        time.sleep(.02)
    assert not alive(left) and not alive(above)


def test_a_load_begun_early_is_used_only_as_the_film_would_begin_it(monkeypatch):
    monkeypatch.setattr(copies, "_begun", None)
    copies.begin()
    early = copies._begun
    monkeypatch.setenv("SOMETHING", "a load may read")
    with copies.builder() as later:
        assert later is not early and early.process is None
    copies.begin()
    early = copies._begun
    with copies.builder() as same:
        assert same is early


def test_a_script_that_ends_before_its_film_leaves_no_process(bench):
    p = bench.python(bench.write("film.py", "import palladion as P\nfrom palladion import copies\n"
                                            "print(copies._begun.process.pid)\nraise ValueError\nP.Film('argv.py')\n"))
    end = time.monotonic() + 20
    while alive(int(p.stdout)) and time.monotonic() < end:
        time.sleep(.02)
    assert p.returncode == 1 and not alive(int(p.stdout))
