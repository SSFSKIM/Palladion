"""`--at`: the frame's own wire is built and drawn by a copy of the process, and the whole
scene's build, which is the one without `--at`, says whether that was the frame
(runner/first.py). The builds are a real daemon's, the drawing `first_frame_run.py`'s."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from fractions import Fraction
from pathlib import Path

import pytest

from palladion.client import Client, default_daemon
from palladion.timeline import solve

pytestmark = pytest.mark.skipif(not default_daemon().exists() or solve.tool() is None,
                                reason="no palladiond and pld-ir built")
RUN = Path(__file__).with_name("first_frame_run.py")
HEAD = """import random, sys
import palladion
from palladion import *
s = Scene(fps=10)
a = Square()
s.add(a)
"""
PLAY = "s.play(a.animate.shift(RIGHT))\n"
TAIL = "s.wait(1)\npalladion.run(s)\n"


@pytest.fixture
def run(monkeypatch, tmp_path):
    """Runs a script with a daemon of its own: (status, report, what was drawn and by whom, stderr, stdout, package)."""
    rt = Path(tempfile.mkdtemp(prefix="pldff-", dir="/tmp"))
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))

    def go(body: str, *args, script: str = "", before: str = ""):  # `before`: what comes before the first play
        out = tmp_path / ("at" if args else "plain")
        (tmp_path / "scene.py").write_text(script or HEAD + before + PLAY + body + TAIL)
        p = subprocess.run([sys.executable, str(RUN), str(tmp_path / "scene.py"), "--build", "--out", str(out), *args],
                           capture_output=True, text=True,
                           env={**os.environ, "PYTHONPATH": str(Path(__file__).resolve().parents[3])})
        assert not list(out.glob(".*.pldn"))
        drawn, package = out / "drawn.txt", out / "scene.pldn"
        said = "".join(x for x in p.stderr.splitlines(True) if "palladiond pid" not in x and str(out) not in x)
        return (p.returncode, json.loads((out / "report.json").read_text()) if (out / "report.json").exists() else {},
                [x.split() for x in drawn.read_text().splitlines()] if drawn.exists() else [], said, p.stdout,
                package.read_bytes() if package.exists() else b"")

    yield go
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


AT = ("--at", "0.5")


def test_the_copy_draws_the_frame_and_the_package_is_the_same(run) -> None:
    status, report, drawn, said, _, package = run("", *AT)
    assert status == 0, said
    assert [who for who, _ in drawn] == ["False"] and said.count("palladion: frame") == 1
    assert report["first_frame"]["same"] is True
    assert [j["job"] for j in report["first_frame"]["jobs"]] == ["build", "keys"]
    assert [j["job"] for j in report["jobs"]] == ["build", "frame"]  # as where the whole scene's was drawn
    plain = run("")
    assert plain[0] == 0 and "first_frame" not in plain[1] and plain[5] == package


def test_the_frame_is_drawn_while_the_script_runs(run) -> None:
    """The script goes on only once its frame is there; the frame before the last play's is the script's end's."""
    waits = """import os, time
from pathlib import Path
picture = Path(sys.argv[sys.argv.index("--out") + 1]) / "scene.frame.png"
end = time.monotonic() + 60
while not picture.exists() and time.monotonic() < end:
    time.sleep(.01)
print("there" if picture.exists() else "not there")
"""
    status, report, drawn, said, printed, package = run(waits + "a.set_color(RED)\ns.play(FadeOut(a))\n", *AT)
    assert status == 0 and printed == "there\n", said
    assert [who for who, _ in drawn] == ["False"] and said.count("palladion: frame") == 1
    assert report["first_frame"]["plays"] == 1 and report["first_frame"]["same"] is True
    assert run("\n" * waits.count("\n") + "a.set_color(RED)\ns.play(FadeOut(a))\n")[5] == package


def test_a_frame_that_the_rest_of_the_script_changes_is_drawn_again(run) -> None:
    status, report, drawn, said, *_ = run("Scene.wait(s, 1); a.node.opacity = .5\n", *AT)
    assert status == 0, said
    assert [who for who, _ in drawn] == ["False", "True"] and drawn[0][1] != drawn[1][1]
    assert report["first_frame"]["same"] is False and "what comes later changes this frame" in said


LATER = """import palladion
from palladion import *
s = Scene(fps=10)
x = ValueTracker(0.)
wall = Square(); wall.shift(RIGHT * x.value)
label = avoid(Square(side_length=.5), wall, candidates=[(3, 0), (0, 3)], clearance=.1)
b = Circle()
s.add(x, wall, label)
s.timeline = Sequential(Wait(1), %s, FadeIn(b), Wait(1))
palladion.run(s)
"""


def test_what_starts_after_the_frame_is_left_out(run) -> None:
    script = LATER % "wall.animate.shift(DOWN)"
    status, report, drawn, said, _, package = run("", *AT, script=script)
    assert status == 0 and [who for who, _ in drawn] == ["False"], said
    assert report["first_frame"]["left_out"] == 3 and report["first_frame"]["same"] is True
    assert package == run("", script=script)[5]


def test_a_frame_that_what_comes_later_changes_is_asked_whole_the_next_time(run) -> None:
    script = LATER % "x.animate.set_value(3.)"  # the label's place is clear of the wall's whole way
    status, report, drawn, said, *_ = run("", *AT, script=script)
    assert status == 0 and [who for who, _ in drawn] == ["False", "True"] and drawn[0][1] != drawn[1][1]
    assert report["first_frame"]["same"] is False and "what comes later changes this frame" in said
    status, report, again, said, *_ = run("", *AT, "--no-cache", script=script + "# edited\n")
    assert status == 0 and [who for who, _ in again[2:]] == ["False"] and again[2][1] == drawn[1][1], said
    assert "left_out" not in report["first_frame"] and report["first_frame"]["same"] is True


@pytest.mark.parametrize("tree, left", [
    ("Sequential(Wait(1), Wait(1), Wait(1))", 2),
    ("Sequential(Parallel(Wait(2), a.at(.2), b.at(.8)), c)", 2),
    ("Parallel(a.at(.1), Sequential(Wait(.8), b, c))", 2),
    ("Sequential(Wait(.8), Parallel(b, c.at(b.end)))", 3),
    ("Sequential(a, Wait(1))", 0),  # what starts with the frame before it is over
    ("Parallel(Wait(1), a.at(b.start - .5), Sequential(Wait(.8), b))", 0),  # an item held to one of those
    ("Sequential(Hold(), a.at(2), b, c)", 2),  # how long it holds follows from `a`
    ("Sequential(Hold(), a, b.at(2), c)", 1),
    ("Sequential(Parallel(Hold(), Wait(.2)), a.at(2), b)", 1),
    ("Sequential(Hold(), Sequential(a, b.at(2), c))", 1),
    ("Sequential(Hold(), Parallel(a.at(2), b))", 0),
    ("Sequential(Hold(), a, b)", 0),
    ("Parallel(Hold(), a.at(2))", 0),
    ("Sequential(Wait(1), Hold(), a.at(2))", 2),
    ("AnimationGroup(a, b, lag_ratio=1)", 0),
    ("Sequential(Parallel(Wait(.2), a.at(2)), b)", 2),  # `b` comes after `a`, not in the gap before it
    ("(lambda q: Parallel(Wait(run_time=(0, None)).until(q.end), q))(Sequential(a, b, c))", 0),  # held to the end of all
    ("(lambda q: Parallel(a.at(q.start), q))(Sequential(Wait(1), b))", 1),
    ("(TracedPath(Dot()).until(c.end), Sequential(a, b, c))[1]", 0),
    ("(palladion.expr.time(since=c), Sequential(a, b, c))[1]", 0),
])
def test_which_items_are_left_out(tree, left) -> None:
    import palladion as P
    from palladion.timeline.later import leave_out_later

    s, names = P.Scene(fps=10), {k: P.Wait(.5) for k in "abc"}
    s.timeline = root = eval(tree, vars(P) | names | {"palladion": P})
    assert leave_out_later(s, Fraction(1, 2)) == left
    assert not left or type(root.items[-1]) is P.Wait  # in case the frame is in a gap


def test_a_frame_without_a_picture_asks_for_the_whole_only_where_what_comes_later_is_why(run) -> None:
    fails = """real = Scene.to_wire
def to_wire(self, *, at=None, **k):
    if at is not None:
        %s
    return real(self, at=at, **k)
Scene.to_wire = to_wire
"""
    for wrong, starts_early in (("import os; os.abort()", True), ("raise KeyError", False)):
        body = "s.wait(1)\n"
        assert run(body, *AT, before=fails % wrong)[1]["first_frame"].get("same") is None
        status, report, _, said, *_ = run(body, *AT)
        assert status == 0 and report["first_frame"]["same"] is True, said
        assert ("plays" in report["first_frame"]) is starts_early


def test_the_picture_is_the_scene_that_is_run(run) -> None:
    other = "b = Circle()\nt = Scene(fps=10); t.add(b); t.play(b.animate.shift(UP)); s = t\n"
    status, report, drawn, said, *_ = run(other + PLAY.replace("a.", "b."), *AT)
    assert status == 0, said
    assert report["first_frame"]["same"] is True and "plays" not in report["first_frame"]
    assert drawn[-1][1] == run(other + PLAY.replace("a.", "b."), "--at", "0.5", "--no-cache")[2][-1][1]


def test_a_run_of_another_script_draws_that_ones(run, tmp_path) -> None:
    (tmp_path / "other.py").write_text("")
    body = HEAD + PLAY + f"s.wait(1)\npalladion.run(s, script={str(tmp_path / 'other.py')!r})\n"
    status, report, drawn, said, *_ = run("", *AT, script=body)
    assert status == 0 and (tmp_path / "at/other.frame.png").exists(), said
    assert "plays" not in report["first_frame"]


def test_what_a_script_that_fails_leaves(run) -> None:
    """No package of the copy's (`run` looks), whether its picture was there first or not."""
    wait = "import time; time.sleep(3)\n"
    assert run(wait + "raise SystemExit(3)\n", *AT)[0] == 3
    assert run("raise SystemExit(3)\n", *AT)[0] == 3


def test_a_warning_shown_once_is_not_shown_again(run) -> None:
    before = "import warnings\ndef f(): warnings.warn('look')\nf()\n"
    assert run("f()\n", *AT, before=before)[3].count("UserWarning: look") == 1


def test_the_length_a_write_counts_is_not_asked_for_while_the_script_runs(run) -> None:
    before = """real = Write._from_length
asked = []
Write._from_length = lambda self: asked.append(1) or real(self)
s.play(Write(Text("one")))
print(len(asked))
"""
    assert run("", "--at", "8", before=before)[4] == run("", before=before)[4]


@pytest.mark.parametrize("before", [
    "other = Scene()\n",  # which of them is run is not known yet
    "Film = None\n",  # `--at` may be the film's time
    "s.play(Wait(run_time=(0, None)))\n",  # what is played later may say how long this lasts
])
def test_a_script_that_has_to_end_first(run, before) -> None:
    status, report, drawn, said, *_ = run("", *AT, before=before)
    assert status == 0 and "plays" not in report["first_frame"] and report["first_frame"]["same"] is True, said
    assert [who for who, _ in drawn] == ["False"]


CORE = """import palladion
from palladion.core import Path, Scene, Tracker
s = Scene(fps=10)
s.timeline = s.seq(first := s.beat(1.), second := s.beat(1.))
square, x = [0, 1, 1, 4], Tracker()
a, late = (Path(square, [(0., 0.), (1., 0.), (0., 1.)], key=k) for k in ("a", "late"))
late.visible = False
late.tween("visible", start=1., to=1., during=second)
x.tween("value", start=(0., 0.), to=(1., 0.), during=first)
a.translation = (x.read("value"), 0., 0.)
a.fill_opacity = late.fill_opacity = 1.
def turn(p, *now):
    print("traced")
    return tuple(v + p for v in now)
a.progress("scale", turn, during=second)
s.add(x, a, late)
palladion.run(s)
"""


def test_a_core_scene_has_its_frame_first_too(run) -> None:
    at, plain = run("", *AT, script=CORE), run("", script=CORE)
    assert at[0] == plain[0] == 0, at[3]
    assert [who for who, _ in at[2]] == ["False"] and at[1]["first_frame"]["same"] is True
    assert at[5] == plain[5] and at[4] == plain[4]
    assert [x for x in at[3].splitlines() if x != "palladion: frame 5"] == plain[3].splitlines()


def test_what_the_script_gives_once_is_the_whole_builds(run) -> None:
    """Random draws, prints and counts of an author's function: as without `--at`."""
    body = """n = [0]
def rate(p):
    n[0] += 1
    print("called", n[0], file=sys.stderr)
    print("called", n[0])
    return p * random.random()
random.seed(3)
s.play(a.animate(rate_func=rate).shift(UP))
b = Dot(); fade = FadeIn(b); b.shift(UP); s.play(fade)
"""
    at, plain = run(body, "--at", "1.5"), run(body)
    assert at[0] == plain[0] == 0, at[3]
    assert at[1]["first_frame"]["plays"] == 2
    assert at[5] == plain[5] and at[4] == plain[4]
    assert [x for x in at[3].splitlines() if not x.startswith("palladion: ")] == plain[3].splitlines()
    assert at[1].get("builder_diagnostics") == plain[1].get("builder_diagnostics")


def test_a_first_picture_that_was_not_the_frame_is_replaced(run) -> None:
    status, report, drawn, said, *_ = run("", *AT, before="""real = Scene.to_wire
def to_wire(self, *, at=None, **k):
    if at is not None:
        self.core.background = (1., 0., 0.)
    return real(self, at=at, **k)
Scene.to_wire = to_wire
""")
    assert status == 0 and [who for who, _ in drawn] == ["False", "True"] and drawn[0][1] != drawn[1][1]
    assert report["first_frame"]["same"] is False and "drawing it again" in said


@pytest.mark.parametrize("wrong, ends, why", [
    ("raise KeyError('only here')", True, "KeyError: 'only here'"),
    ("os.abort()", True, "its process ended with wait status"),
    ("import time; time.sleep(60)", False, "it was stopped"),
])
def test_a_frame_the_copy_cannot_give_is_the_whole_builds(run, wrong, ends, why) -> None:
    """Of a copy that `ends`, the whole build waits for the end, which closes the last end of a pipe: a system that keeps
    an aborted process's memory may take longer for that than a copy is given."""
    status, report, drawn, said, *_ = run("", *AT, before=f"""import os
real, pipe = Scene.to_wire, list(os.pipe())
def to_wire(self, *, at=None, **k):
    if at is not None:
        {wrong}
    if {ends} and pipe:
        os.close(pipe.pop())
        os.read(pipe.pop(), 1)
    return real(self, **k)
Scene.to_wire = to_wire
""")
    assert status == 0 and [who for who, _ in drawn] == ["True"], said
    assert report["first_frame"]["none"].startswith(why) and "only here" not in said


def test_a_picture_that_takes_the_daemon_long_is_waited_for(run) -> None:
    """The whole build would ask for the same one again, from its beginning."""
    status, report, drawn, said, *_ = run("", *AT, before="""import os, time
from palladion.runner import Runner
here, real = os.getpid(), Runner.frame
def frame(self, *a, **k):
    if os.getpid() != here:
        time.sleep(3)
    return real(self, *a, **k)
Runner.frame = frame
""")
    assert status == 0 and [who for who, _ in drawn] == ["False"], (said, report["first_frame"])
    assert report["first_frame"]["same"] is True


def test_a_script_with_threads_is_not_copied(run) -> None:
    status, report, drawn, *_ = run("", *AT, before="""import threading
threading.Thread(target=threading.Event().wait, daemon=True).start()
""")
    assert status == 0 and [who for who, _ in drawn] == ["True"]
    assert report["first_frame"] == {"jobs": [], "none": "the script has threads"}


def test_a_script_that_ignores_its_children(run) -> None:
    status, report, drawn, said, *_ = run("", *AT, before="import signal\nsignal.signal(signal.SIGCHLD, signal.SIG_IGN)\n")
    assert status == 0 and [who for who, _ in drawn] == ["False"], (said, report["first_frame"])
    assert report["first_frame"]["same"] is True


def test_a_script_with_many_files_open(run) -> None:
    """Whichever of the two draws it: the client itself does not take a socket above 1024."""
    run("")  # a daemon runs already
    status, _, drawn, said, *_ = run("", *AT, before="""import resource
soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
resource.setrlimit(resource.RLIMIT_NOFILE, (min(hard, 4096) if hard > 0 else 4096, hard))
held = [open("/dev/null") for _ in range(1100)]
""")
    assert status == 0 and len(drawn) == 1, said


def test_a_run_that_is_killed_takes_its_copy_with_it(run) -> None:
    t0 = time.monotonic()
    status, report, drawn, *_ = run("""import os, signal, time
real = Scene.to_wire
def to_wire(self, *, at=None, **k):
    if at is not None:
        time.sleep(60)
    os.kill(os.getpid(), signal.SIGKILL)
Scene.to_wire = to_wire
""")
    assert status == -9 and not drawn and time.monotonic() - t0 < 30  # the pipe of its stderr closed: it is gone


def test_an_error_elsewhere_is_said_as_without_at(run) -> None:
    body = "s.play(Indicate(Circle()))\n"  # never on screen
    at, plain = run(body, *AT), run(body)
    assert at[0] == plain[0] == 1 and "never on screen" in plain[3]
    assert [who for who, _ in at[2]] == ["False"]  # the picture is there all the same
    assert [x for x in at[3].splitlines() if x != "palladion: frame 5"] == plain[3].splitlines()
