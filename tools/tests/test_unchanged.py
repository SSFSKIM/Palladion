"""tools/lib/unchanged.py: a test is left out only on a machine where it passed with everything it reads as it
is now. A small CMake build in a checkout of its own, run through tools/lib/shard.py as `unit` runs ctest."""

import json
import os
import shutil
import subprocess

import pytest
from conftest import write

pytestmark = pytest.mark.skipif(not all(map(shutil.which, ("cmake", "ctest", "ninja", "c++"))), reason="no CMake, Ninja or compiler here")

LISTS = """
cmake_minimum_required(VERSION 3.28)
project(t CXX)
enable_testing()
file(WRITE "${CMAKE_BINARY_DIR}/places.h" "// ${CMAKE_SOURCE_DIR}/pure.cpp\n")
add_library(pure STATIC pure.cpp)
target_include_directories(pure PUBLIC "${CMAKE_BINARY_DIR}")
add_executable(pure_test pure_test.cpp)
target_link_libraries(pure_test pure)
add_test(NAME pure.One COMMAND pure_test one)
add_test(NAME pure.Two COMMAND pure_test two)
add_executable(other_test other_test.cpp)
add_test(NAME other COMMAND other_test)
"""
PRESETS = {"version": 6, "configurePresets": [{"name": "rel", "generator": "Ninja", "binaryDir": "${sourceDir}/build/${presetName}"}],
           "buildPresets": [{"name": "rel", "configurePreset": "rel"}],
           "testPresets": [{"name": "rel", "configurePreset": "rel", "environment": {"SELF": "1"}}]}


@pytest.fixture
def tree(checkout, tmp_path):
    for rel, text in (("CMakeLists.txt", LISTS), ("CMakePresets.json", json.dumps(PRESETS)), ("pure.h", '#include "places.h"\nint pure();\n'),
                      ("pure.cpp", '#include "pure.h"\nint pure() { return 1; }\n'),
                      # a gtest assertion names its file: by the checkout's own place
                      ("pure_test.cpp", '#include "pure.h"\n#include <cstdlib>\n#include <cstdio>\n'
                                        'int main(int, char** a) { std::puts(__FILE__); return pure() == 1 && !std::getenv("BREAK") ? 0 : a[1][0]; }\n'),
                      ("other_test.cpp", "int main() { return 0; }\n"),
                      ("ci/unchanged.toml", '[programs]\npure_test = "reads nothing"\n')):
        write(checkout, rel, text)
    return checkout, tmp_path


def ctest(tree, *args, root=None, build=True, **env):
    checkout, tmp = tree
    root = root or checkout
    art = tmp / "artifacts"
    shutil.rmtree(art, ignore_errors=True)
    art.mkdir()
    base = {k: v for k, v in os.environ.items() if not k.startswith(("PALLADION", "GITHUB", "PLD_"))}
    base.update({"HOME": str(tmp / "home"), "PALLADION_GATE_RUN_ID": "r1", "PALLADION_GATE_JOB": "unit",
                 "PALLADION_ARTIFACTS": str(art), "PALLADION_NO_SCCACHE": "1", **env})
    for cmd in (["cmake", "--preset", "rel"], ["cmake", "--build", "--preset", "rel"]) if build else ():
        r = subprocess.run(cmd, cwd=root, env=base, capture_output=True, text=True)
        assert r.returncode == 0, r.stdout + r.stderr
    r = subprocess.run([str(root / "tools/lib/py"), str(root / "tools/lib/shard.py"), "ctest", *args, "--preset", "rel"],
                       cwd=root, env=base, capture_output=True, text=True)
    left = json.loads((art / "left-out.json").read_text()) if (art / "left-out.json").exists() else []
    ran = {x for x in ("pure.One", "pure.Two", "other") if any(x in y and ("Passed" in y or "***" in y) for y in r.stdout.splitlines())}
    return r, ran, [x["test"] for x in left]


ALL, OTHER, PURE = {"pure.One", "pure.Two", "other"}, {"other"}, ["pure.One", "pure.Two"]


def test_a_test_that_passed_here_is_left_out_until_something_it_reads_changes(tree):
    checkout, _ = tree
    r, ran, left = ctest(tree)
    assert (r.returncode, ran, left) == (0, ALL, []), r.stdout + r.stderr
    assert "=== notice: unit runs 2 tests that it may leave out" in r.stdout and "no pass of theirs is recorded" in r.stdout
    r, ran, left = ctest(tree)
    assert (r.returncode, ran, left) == (0, OTHER, PURE), r.stdout + r.stderr
    assert "=== notice: unit leaves out 2 tests of pure_test: they passed on this machine at" in r.stdout
    write(checkout, "other_test.cpp", "int main() { return 0; } // not theirs\n")
    assert ctest(tree)[1:] == (OTHER, PURE)
    # a header, the source of a library it links, a flag, the test's own command: each is something it reads
    flagged = LISTS + "target_compile_definitions(pure PRIVATE X=1)\n"
    for rel, text, says in (("pure.h", '#include "places.h"\nint pure();  // now\n', "<checkout>/pure.h changed"),
                            ("pure.cpp", '#include "pure.h"\nint pure() { return 2 - 1; }\n', "<checkout>/pure.cpp changed"),
                            ("CMakeLists.txt", flagged, "its commands"),
                            ("CMakeLists.txt", flagged.replace("pure_test two", "pure_test twice"), "have not passed here as they are"),
                            # a limit it might not keep, whatever the property is
                            ("CMakeLists.txt", flagged + 'set_tests_properties(pure.Two PROPERTIES TIMEOUT 9)\n', "have not passed here as they are")):
        write(checkout, rel, text)
        r, ran, left = ctest(tree)
        assert r.returncode == 0 and "pure.Two" in ran and "pure.Two" not in left and says in r.stdout, (rel, r.stdout)
        assert ctest(tree)[2] == PURE, rel


def test_another_checkout_of_the_same_files_reads_the_same(tree):
    checkout, tmp = tree
    ctest(tree)
    twin = tmp / "another-name"
    shutil.copytree(checkout, twin, ignore=shutil.ignore_patterns("build"))
    r, _, left = ctest(tree, root=twin)
    assert left == PURE, r.stdout


def test_a_failure_takes_away_an_older_pass(tree):
    ctest(tree)
    assert ctest(tree)[2] == PURE
    r, ran, _ = ctest(tree, PALLADION_ALL_TESTS="1", BREAK="1")
    assert r.returncode and ran == ALL and "the run was asked for every test" in r.stdout, r.stdout
    assert ctest(tree)[1:] == (ALL, [])  # the older pass does not stand for it
    assert ctest(tree)[2] == PURE


def test_a_failure_where_nothing_can_be_told_takes_away_an_older_pass_too(tree):
    checkout, _ = tree
    ctest(tree)
    assert ctest(tree)[2] == PURE
    header = (checkout / "pure.h").read_text()
    write(checkout, "pure.h", header + "// newer than the program\n")
    r, ran, _ = ctest(tree, build=False, BREAK="1")
    assert r.returncode and ran == ALL and "is not built from the checkout" in r.stdout, r.stdout
    write(checkout, "pure.h", header)
    assert ctest(tree)[1:] == (ALL, [])


def test_a_program_that_is_not_built_from_the_files_as_they_are_records_nothing(tree):
    """A checkout that holds another commit's build (a resumed build's pass) and this commit's files."""
    checkout, _ = tree
    ctest(tree)
    write(checkout, "pure.cpp", '#include "pure.h"\nint pure() { return 2; }\n')
    r, ran, left = ctest(tree, build=False)
    assert (r.returncode, ran, left) == (0, ALL, []) and "pure_test is not built from the checkout as it is" in r.stdout, r.stdout
    r, ran, left = ctest(tree)
    assert r.returncode and ran == ALL and left == []


def test_what_has_not_passed_or_cannot_be_told_or_is_asked_for_runs(tree):
    checkout, tmp = tree
    r, ran, _ = ctest(tree, BREAK="1")
    assert r.returncode and ran == ALL
    assert ctest(tree)[1:] == (ALL, [])  # a failure is no pass
    for env in ({"PALLADION_ALL_TESTS": "1"}, {"PALLADION_GATE_RUN_ID": ""}, {"GITHUB_ACTIONS": "true"},
                {"GTEST_FILTER": "x"}):  # the last is read
        assert ctest(tree, **env)[1:] == (ALL, []), env
    store = tmp / "home/.local/share/palladion-gate/unchanged/rel/pure_test.json"
    rec = json.loads(store.read_text())
    for p in rec["passed"].values():
        p["at"] -= 15 * 86400
    store.write_text(json.dumps(rec))
    assert ctest(tree)[1:] == (ALL, [])  # too long ago
    store.write_text("{")
    assert ctest(tree)[1:] == (ALL, [])
    deps = checkout / "build/rel/.ninja_deps"
    assert ctest(tree)[2] == PURE
    # the build has no record of what its objects read: ninja would build them again, so only the question is put
    import sys
    sys.path.insert(0, str(checkout / "tools/lib"))
    deps.unlink()
    r = subprocess.run([sys.executable, "-c", "import sys; sys.path.insert(0, 'tools/lib'); import unchanged as u; from pathlib import Path\n"
                        "t = [{'name': 'pure.One', 'command': [str(u.ROOT / 'build/rel/pure_test'), 'one']}]\n"
                        "x = u.Unchanged(t, u.ROOT / 'build/rel', 'rel', {'PALLADION_GATE_RUN_ID': 'r'}); print(x.left_out, x.lines)"],
                       cwd=checkout, env={**os.environ, "HOME": str(tmp / "home")}, capture_output=True, text=True)
    assert r.stdout.startswith("{}") and "runs 1 tests whatever passed here before" in r.stdout, r.stdout + r.stderr


def test_a_log_apart_shows_only_what_did_not_pass(tree):
    _, tmp = tree
    log = tmp / "ctest.log"
    r, _, _ = ctest(tree, "--log", str(log), BREAK="1")
    assert r.returncode and [x.split()[3] for x in r.stdout.splitlines() if "***" in x] == PURE, r.stdout
    assert "Passed" not in r.stdout and "tests passed" in log.read_text()
