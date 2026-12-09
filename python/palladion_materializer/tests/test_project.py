"""Where a scene's project id comes from (C6-D6): the nearest ``palladion.json`` above the script.

The id is part of the ledger key, so it is read from one committed file, never from
the environment, and a lock directory that names another project is refused.
"""

from __future__ import annotations

import json

import pytest

from palladion_materializer import codes
from palladion_materializer.codes import MaterializerError
from palladion_materializer.formats import LockDirectory, find_project

from conftest import FIXTURE

pytestmark = pytest.mark.own_project


def _project_file(directory, project="calculus-series", **extra):
    directory.mkdir(parents=True, exist_ok=True)
    doc = {"format": "palladion.project/1", "project": project, **extra}
    (directory / "palladion.json").write_text(json.dumps(doc), encoding="utf-8")


def _scene(directory, stem="riemann"):
    directory.mkdir(parents=True, exist_ok=True)
    script = directory / f"{stem}.py"
    script.write_text("", encoding="utf-8")
    return script


def test_the_nearest_ancestor_with_a_project_file_names_the_project_and_its_root(tmp_path):
    _project_file(tmp_path / "repo")
    _project_file(tmp_path / "repo" / "examples", "examples")
    assert find_project(_scene(tmp_path / "repo" / "videos" / "ch1")) == ("calculus-series", tmp_path / "repo")
    assert find_project(_scene(tmp_path / "repo" / "examples" / "a")) == ("examples", tmp_path / "repo" / "examples")


def test_a_script_given_by_a_relative_path_resolves_from_the_working_directory(tmp_path, monkeypatch):
    _project_file(tmp_path)
    _scene(tmp_path / "videos")
    monkeypatch.chdir(tmp_path / "videos")
    assert find_project("riemann.py") == ("calculus-series", tmp_path)


def test_the_walk_stops_at_a_repository_root_and_never_reads_a_file_above_it(tmp_path):
    _project_file(tmp_path)  # a stray file above the repository
    for marker in ("dir", "file"):  # a checkout has a .git directory, a worktree a .git file
        repo = tmp_path / f"repo-{marker}"
        script = _scene(repo / "videos")
        (repo / ".git").mkdir() if marker == "dir" else (repo / ".git").write_text("gitdir: elsewhere\n")
        with pytest.raises(MaterializerError) as e:
            find_project(script)
        assert e.value.code == codes.PROJECT_NOT_FOUND
        assert "palladion.json" in e.value.message and str(repo) in str(e.value)


def test_a_repository_root_that_holds_the_project_file_is_the_project(tmp_path):
    _project_file(tmp_path / "repo")
    (tmp_path / "repo" / ".git").mkdir()
    assert find_project(_scene(tmp_path / "repo" / "videos")).id == "calculus-series"


def test_the_environment_never_names_the_project(tmp_path, monkeypatch):
    script = _scene(tmp_path / "repo")
    (tmp_path / "repo" / ".git").mkdir()
    monkeypatch.setenv("PALLADION_PROJECT", "from-the-shell")
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.PROJECT_NOT_FOUND


@pytest.mark.parametrize(
    "text",
    [
        "not json",
        "[]",
        '{"format": "palladion.project/2", "project": "x"}',
        '{"format": "palladion.project/1"}',
        '{"format": "palladion.project/1", "project": "Has-Capitals"}',
        '{"format": "palladion.project/1", "project": "two/segments"}',
        '{"format": "palladion.project/1", "project": 7}',
    ],
)
def test_an_unreadable_project_file_is_refused_and_not_skipped_for_one_higher_up(tmp_path, text):
    _project_file(tmp_path)  # a valid file higher up must not be used instead
    script = _scene(tmp_path / "inner")
    (tmp_path / "inner" / "palladion.json").write_text(text, encoding="utf-8")
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.PROJECT_NOT_FOUND
    assert str(tmp_path / "inner" / "palladion.json") in str(e.value)


def test_other_keys_of_the_project_file_are_left_to_their_owners(tmp_path):
    _project_file(tmp_path, theme="dark", defaults={"frame_rate": [60, 1]})
    assert find_project(_scene(tmp_path)).id == "calculus-series"


def test_a_fresh_project_needs_no_lock_directory(tmp_path):
    _project_file(tmp_path)
    script = _scene(tmp_path)
    assert find_project(script) == ("calculus-series", tmp_path)
    assert not (tmp_path / "riemann.lock").exists()  # the lookup creates nothing


def test_a_lock_directory_naming_another_project_or_scene_is_refused(tmp_path):
    _project_file(tmp_path)
    script = _scene(tmp_path)
    LockDirectory.create(tmp_path / "riemann.lock", "another-project", "riemann")
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.PROJECT_MISMATCH
    assert "another-project" in e.value.message and "calculus-series" in e.value.message

    other = _scene(tmp_path, "limits")
    LockDirectory.create(tmp_path / "limits.lock", "calculus-series", "riemann")
    with pytest.raises(MaterializerError) as e:
        find_project(other)
    assert e.value.code == codes.PROJECT_MISMATCH


def test_a_lock_directory_that_agrees_passes(tmp_path):
    _project_file(tmp_path)
    script = _scene(tmp_path)
    LockDirectory.create(tmp_path / "riemann.lock", "calculus-series", "riemann")
    assert find_project(script).id == "calculus-series"


def test_the_speech_fixture_is_its_own_project():
    project = find_project(FIXTURE / "riemann.py")  # the script need not exist: only its place and stem matter
    assert project == ("palladion-fixtures", FIXTURE)


def test_a_script_reached_through_a_symlinked_directory_has_the_project_of_its_real_place(tmp_path):
    _project_file(tmp_path / "series", "series")
    _project_file(tmp_path / "other", "other")
    script = _scene(tmp_path / "series" / "videos")
    (tmp_path / "other" / "borrowed").symlink_to(tmp_path / "series" / "videos", target_is_directory=True)
    assert find_project(tmp_path / "other" / "borrowed" / "riemann.py") == find_project(script) == ("series", tmp_path / "series")


@pytest.mark.parametrize("kind", ["directory", "dangling-symlink", "symlink", "misspelled"])
def test_a_project_file_that_is_not_a_regular_file_of_that_exact_name_is_refused_where_it_is(tmp_path, kind):
    _project_file(tmp_path)  # a valid file higher up must not be used instead
    inner = tmp_path / "inner"
    script = _scene(inner)
    marker = inner / "palladion.json"
    if kind == "directory":
        marker.mkdir()
    elif kind == "dangling-symlink":
        marker.symlink_to(inner / "nowhere.json")
    elif kind == "symlink":
        marker.symlink_to(tmp_path / "palladion.json")
    else:  # found on a case-folding file system, invisible on a case-sensitive one: refused on both
        (inner / "Palladion.json").write_text((tmp_path / "palladion.json").read_text(), encoding="utf-8")
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.PROJECT_NOT_FOUND
    assert str(inner) in str(e.value)


def test_a_lock_directory_without_its_header_is_refused(tmp_path):
    _project_file(tmp_path)
    script = _scene(tmp_path)
    (tmp_path / "riemann.lock" / "assets").mkdir(parents=True)
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.LOCK_INVALID


def test_a_number_too_long_to_parse_is_a_format_error(tmp_path):
    script = _scene(tmp_path)
    (tmp_path / "palladion.json").write_text(
        '{"format": "palladion.project/1", "project": ' + "7" * 5000 + "}", encoding="utf-8"
    )
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.PROJECT_NOT_FOUND


def test_a_plain_file_where_the_lock_directory_belongs_is_refused(tmp_path):
    _project_file(tmp_path)
    script = _scene(tmp_path)
    (tmp_path / "riemann.lock").write_text("", encoding="utf-8")
    with pytest.raises(MaterializerError) as e:
        find_project(script)
    assert e.value.code == codes.LOCK_INVALID
