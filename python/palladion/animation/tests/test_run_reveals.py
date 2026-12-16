"""Typeset reveals and morphs built the way an author's script builds them: `palladion.run`
with no provider set by hand, so the default measure provider (the daemon's) answers each
equation's and text's structure (C1 K3.g, V6's #148). The wire-level tests install a fake
typesetter and the daemon-built ones a provider set by hand; only this file and
`runner/tests/test_run_structure.py` take the path a script takes.

Each scene runs as its own script under one daemon for the module, in a runtime directory
of its own (a short path under /tmp: the socket's path must stay under the platform's limit
on a Unix socket's path). Needs the release build's palladiond: skips without it, unless
PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from palladion import runner
from palladion.client import default_daemon
from palladion.ir import schema_fb as fb

HEAD = """\
import palladion
from palladion.timeline import Scene, Sequential

s = Scene(fps=30)
"""
TAIL = "\npalladion.run(s)\n"
CASES = {
    "Write of an equation": 's.timeline = Sequential(palladion.Write(palladion.MathTex("a^2", "+", "b^2")))',
    "Create of a text": 's.timeline = Sequential(palladion.Create(palladion.Text("office hours")))',
    "Uncreate of an equation": 'eq = palladion.MathTex("x^2")\ns.add(eq)\ns.timeline = Sequential(palladion.Uncreate(eq))',
    "Unwrite of a text": 't = palladion.Text("ab")\ns.add(t)\ns.timeline = Sequential(palladion.Unwrite(t))',
    "Write of a part alone": 's.timeline = Sequential(palladion.Write(palladion.MathTex("a", "+", "b^2")[2]))',
    "Create of a letter alone": 's.timeline = Sequential(palladion.Create(palladion.Text("office hours")[1]))',
    "FadeIn of a part alone": 's.timeline = Sequential(palladion.FadeIn(palladion.MathTex("a", "+", "b^2")[0]))',
    "Add of a part alone": 's.timeline = Sequential(palladion.Add(palladion.MathTex("a", "+", "b^2")[0]), '
                           'palladion.Wait(0.5))',
    "lagged FadeIn of an equation": 's.timeline = Sequential(palladion.FadeIn(palladion.MathTex("x^2"), lag_ratio=0.5))',
    "ReplacementTransform of equations": 'a = palladion.MathTex("x^2")\nb = palladion.MathTex("y^2")\ns.add(a)\n'
                                         's.timeline = Sequential(palladion.ReplacementTransform(a, b))',
    "Write, then a morph": 'a = palladion.MathTex("x^2")\nb = palladion.MathTex("y^2")\n'
                           's.timeline = Sequential(palladion.Write(a), palladion.ReplacementTransform(a, b))',
    "TransformMatchingShapes of equations": 'a = palladion.MathTex("x^2 + y")\nb = palladion.MathTex("y + x^2")\n'
                                            's.add(a)\ns.timeline = Sequential(palladion.TransformMatchingShapes(a, b))',
}


@pytest.fixture(scope="module")
def runtime():
    """One daemon for the module, in a runtime directory of its own, stopped at the end."""
    if not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond: build the release preset")
        pytest.skip("no palladiond built (build the release preset)")
    rt = Path("/tmp") / f"pldrt-v5-run-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    yield rt
    from palladion.client import Client

    with pytest.MonkeyPatch.context() as mp:
        mp.setenv("PALLADION_RUNTIME_DIR", str(rt))
        Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _run(body: str, tmp_path: Path, runtime: Path) -> subprocess.CompletedProcess:
    (tmp_path / "scene.py").write_text(HEAD + body + TAIL)
    # The daemon as this process resolves it (a relative PALLADION_DAEMON would be read from
    # the script's directory), and a bound on the scene so a reply that never comes ends.
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(default_daemon().resolve())}
    return subprocess.run([sys.executable, "scene.py"], cwd=tmp_path, capture_output=True, text=True, env=env,
                          stdin=subprocess.DEVNULL, timeout=600)


def _glyph_nodes(package: Path) -> int:
    from palladion.ir import container

    c = container.read(package.read_bytes())
    nodes = fb.ScenePackage.GetRootAs(c.ir, 0).Composition()
    return sum(nodes.Nodes(i).KindType() == fb.NodeKind.Glyph for i in range(nodes.NodesLength()))


# A lagged fade of an equation nothing else names would fade it as one node, where Manim
# staggers its glyphs (#190's recorded finding; animation.py:284, transform.py:239): it is
# refused by name (`reveal.refuse_lagged_glyphs`) until the fade names its subject.
LAGGED = "lagged FadeIn of an equation"


@pytest.mark.parametrize("name", list(CASES))
def test_a_typeset_reveal_or_morph_builds_through_run_with_the_default_provider(name, tmp_path, runtime) -> None:
    """The scene builds, its one job is ok, and the package draws the typeset subject by its
    glyphs, which only a provider answering the structure declares (the module's daemon,
    started by the first scene's default provider and reached by the others)."""
    p = _run(CASES[name], tmp_path, runtime)
    out = tmp_path / "scene.out"
    if name == LAGGED:
        assert p.returncode != runner.EXIT_OK
        assert "FadeIn(lag_ratio=0.5) staggers the drawn members of <MathTex> one after another; in Manim each of " \
               "the 2 glyphs of <MathTex> is a member" in p.stderr, p.stderr[-1500:]
        return
    if p.returncode != runner.EXIT_OK:
        pytest.fail(p.stderr[-1500:])  # not the expected failure of a case marked so
    report = json.loads((out / "report.json").read_text())
    if [j["ok"] for j in report["jobs"]] != [True]:
        pytest.fail(str(report["jobs"]))
    [package] = out.glob("*.pldn")
    assert _glyph_nodes(package) > 0
