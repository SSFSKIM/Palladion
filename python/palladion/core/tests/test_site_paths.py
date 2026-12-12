"""A package's site paths depend on neither the working directory nor the machine (#287).

A site's file is named from the root of the repository holding it (the nearest directory
above it holding `.git`, or the tree the SDK runs from), which is what a build from that root
always wrote; a file outside every repository is named by its name alone. Each build runs as
its own process, as an author's does: the script Python starts on and every site's file are
as that process spells them."""

from __future__ import annotations

import hashlib
import os
import subprocess
import sys
from pathlib import Path as FsPath

import pytest

from palladion.core import Group, Path, Scene
from palladion.core import scene as S
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = FsPath(__file__).resolve().parents[4]

# The issue's scene (V3's reproducer): it needs the SDK's wire writer and no engine.
SCENE = """\
import sys
from palladion import mobject as M
from palladion import timeline as TL
s = TL.Scene(fps=30)
sq = M.VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 0]])
s.add(sq)
s.timeline = TL.Sequential(sq.animate.shift((1.0, 0.0, 0.0)))
s.write_wire(sys.argv[1])
"""
# The same scene, changing directory to its second argument before it writes.
MOVING = SCENE.replace("s.write_wire(", "import os\nos.chdir(sys.argv[2])\ns.write_wire(")


def built(script, cwd, out: FsPath, *args) -> bytes:
    """The wire `python3 <script> <out> [args]` writes, started in `cwd`."""
    p = subprocess.run([sys.executable, str(script), str(out), *map(str, args)], cwd=cwd, capture_output=True,
                       text=True)
    assert p.returncode == 0, p.stderr
    return out.read_bytes()


def sites(wire: bytes) -> set[str]:
    """Every file the wire names: the script's (BuildInfo) and each node's provenance."""
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    comp = pkg.Composition()
    provenance = (comp.Nodes(i).Provenance() for i in range(comp.NodesLength()))
    return {p.File().decode() for p in provenance if p is not None} | {pkg.BuildInfo().Script().decode()}


def digests(wires: dict) -> dict:
    return {k: hashlib.sha256(w).hexdigest() for k, w in wires.items()}


def in_a_repository(path: FsPath) -> bool:
    return any((d / ".git").exists() for d in FsPath(os.path.realpath(path)).parents)


def test_a_scene_outside_every_repository_builds_one_wire_from_any_directory(tmp_path) -> None:
    """The issue's two commands, from the repository's root and from `python/`."""
    here = tmp_path / "outside-287"
    here.mkdir()
    if in_a_repository(here):
        pytest.skip(f"the temporary directory is inside a repository: {here}")
    (here / "scene.py").write_text(SCENE)
    wires = {cwd: built(here / "scene.py", ROOT / cwd, tmp_path / f"{i}.wire") for i, cwd in enumerate([".", "python"])}
    assert len(set(digests(wires).values())) == 1, digests(wires)
    wire = wires["."]
    assert sites(wire) == {"scene.py"}
    assert b"outside-287" not in wire and b"../" not in wire  # no directory above the file's own


def test_a_scene_in_the_repository_names_its_file_from_the_root_however_it_is_reached(tmp_path) -> None:
    """This file run as the scene: from the root (the bytes a build there always wrote), from
    `python/`, from outside the repository, through a link, and in another case where the file
    system folds case."""
    me = FsPath(__file__).resolve()
    rel = me.relative_to(ROOT).as_posix()
    link = tmp_path / "link.py"
    link.symlink_to(me)
    runs = {"root": (rel, ROOT), "python/": (me.relative_to(ROOT / "python"), ROOT / "python"),
            "outside": (me, tmp_path), "link": (link, tmp_path)}
    other_case = FsPath(str(me).swapcase())
    if other_case.exists() and os.path.samefile(other_case, me):
        runs["other case"] = (other_case, tmp_path)
    wires = {name: built(script, cwd, tmp_path / f"{i}.wire") for i, (name, (script, cwd)) in enumerate(runs.items())}
    assert len(set(digests(wires).values())) == 1, digests(wires)
    assert sites(wires["root"]) == {rel}


def test_the_root_is_the_nearest_repository(tmp_path, monkeypatch) -> None:
    outer = tmp_path / "outer"
    (outer / "sub").mkdir(parents=True)
    (outer / "inner" / "pkg").mkdir(parents=True)
    (outer / ".git").mkdir()
    (outer / "inner" / ".git").write_text("gitdir: elsewhere\n")  # a worktree's
    for f in (outer / "sub" / "a.py", outer / "inner" / "pkg" / "b.py"):
        f.write_text("")
    monkeypatch.chdir(outer / "inner" / "pkg")
    assert S._site_path(str(outer / "sub" / "a.py")) == "sub/a.py"
    assert S._site_path(str(outer / "inner" / "pkg" / "b.py")) == S._site_path("b.py") == "pkg/b.py"


def test_a_name_that_is_no_file_names_no_directory(tmp_path, monkeypatch) -> None:
    """A label is kept (no separator: what tests give; in angle brackets: the string its maker
    gave); a missing path, relative or absolute, is its last component."""
    monkeypatch.chdir(tmp_path)
    for name in ("dash_fixture.py", "author.py", "base_outcomes.py", "-c", "", "<string>", "<unknown>",
                 "<stdin>", "<frozen runpy>"):
        assert S._site_path(name) == name
    assert S._site_path("../local-author/missing.py") == S._site_path(str(tmp_path / "gone" / "missing.py")) \
        == "missing.py"


def test_a_link_is_followed_before_the_directory_above_it(tmp_path, monkeypatch) -> None:
    """`else/dirlink/..` is `actual`, where the link leads, not `else`."""
    repo = tmp_path / "repo"
    (repo / "actual" / "sub").mkdir(parents=True)
    (repo / "else").mkdir()
    (repo / ".git").mkdir()
    (repo / "actual" / "scene.py").write_text("")
    (repo / "else" / "dirlink").symlink_to(repo / "actual" / "sub")
    monkeypatch.chdir(repo)
    assert S._site_path("else/dirlink/../scene.py") == S._site_path(str(repo) + "/else/dirlink/../scene.py") \
        == "actual/scene.py"


def test_one_file_under_two_spellings_writes_one_provenance(tmp_path, monkeypatch) -> None:
    repo = tmp_path / "repo"
    repo.mkdir()
    (repo / ".git").mkdir()
    (repo / "a.py").write_text("")
    monkeypatch.chdir(repo)

    def wire(*sites) -> bytes:
        s = Scene(fps=30)
        s.timeline = s.beat(1, site=sites[0])
        paths = [Path([0, 1], [[0, 0], [1, i]], key=f"p{i}") for i in range(len(sites))]
        s.add(Group(*paths, key="g"))
        todo = [s.root]
        while todo:
            n = todo.pop()
            n.site = sites[0]
            todo.extend(n.children)
        for p, site in zip(paths, sites, strict=True):
            p.site = site
        return s.to_wire()

    assert wire((str(repo / "a.py"), 3), (str(repo / "a.py"), 3)) == wire((str(repo / "a.py"), 3), ("a.py", 3))


def test_another_case_of_a_name_is_the_entry_it_folds_to(tmp_path, monkeypatch) -> None:
    """Two hard links in one directory: `ZZ.PY` is `zz.py`, not the other link listed first."""
    repo = tmp_path / "repo"
    (repo / "d").mkdir(parents=True)
    (repo / ".git").mkdir()
    (repo / "d" / "aaa.py").write_text("")
    os.link(repo / "d" / "aaa.py", repo / "d" / "zz.py")
    if not (repo / "d" / "ZZ.PY").exists():
        pytest.skip("the file system does not fold case")
    listdir = os.listdir
    monkeypatch.setattr(os, "listdir", lambda p=".": sorted(listdir(p)))  # aaa.py first
    assert S._site_path(str(repo / "d" / "ZZ.PY")) == "d/zz.py"


def test_the_script_is_the_file_python_started_on_wherever_the_wire_is_written(tmp_path) -> None:
    """`python3 app/scene.py` from the project and `python3 scene.py` from `app/`, each changing
    directory before it writes: one script, named from the project's root."""
    proj, away = tmp_path / "proj", tmp_path / "away"
    (proj / "app").mkdir(parents=True)
    (proj / ".git").mkdir()
    away.mkdir()
    (proj / "app" / "scene.py").write_text(MOVING)
    wires = {"proj": built("app/scene.py", proj, tmp_path / "0.wire", away),
             "app": built("scene.py", proj / "app", tmp_path / "1.wire", away)}
    assert len(set(digests(wires).values())) == 1, digests(wires)
    assert fb.ScenePackage.GetRootAs(container.read(wires["app"]).ir, 0).BuildInfo().Script() == b"app/scene.py"


def test_the_tree_the_sdk_runs_from_is_a_root_without_git(tmp_path, monkeypatch) -> None:
    """`tools/on`'s synced checkouts hold no `.git`: the gate's hosts build there from the root."""
    copy = tmp_path / "copy"
    (copy / "examples" / "x").mkdir(parents=True)
    (copy / "examples" / "x" / "scene.py").write_text("")
    assert os.path.samefile(S._TREE, ROOT) and (S._TREE / "examples" / "SUPPORTED").is_file()  # as found
    monkeypatch.setattr(S, "_TREE", copy)
    monkeypatch.chdir(copy / "examples")
    assert S._site_path(str(copy / "examples" / "x" / "scene.py")) == "examples/x/scene.py"


if __name__ == "__main__":  # the scene of the in-repository test, compiled as this file: <out>
    exec(compile(SCENE, __file__, "exec"), {"__name__": "scene"})  # noqa: S102
