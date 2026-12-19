"""tools/lib/shard.py seeds ctest's cost data from ci/shards.toml's weights, so a hosted slice starts
its heaviest test first: the file's format, the merge with a file already there, and the start order
ctest takes from it for a two-test slice (and that a COST property outranks the file)."""

import re
import shutil
import subprocess
import sys

import pytest
from conftest import REPO, write

sys.path.insert(0, str(REPO / "tools/lib"))
import shard  # noqa: E402


def test_the_seed_is_ctests_format_and_keeps_what_the_slice_does_not_run(tmp_path):
    f = tmp_path / "Testing/Temporary/CTestCostData.txt"
    f.parent.mkdir(parents=True)
    f.write_text("other_test 3 7.5\nheavy 9 1\n---\nflaky\n")  # a developer's history
    shard.seed_costs(f, ["light", "heavy"], {"heavy": 100.0, "light": 1}, 2.0)
    # <name> <previous runs> <cost>, `---`, then the tests that failed last; a line for a test the
    # slice does not run stays as it was, and the slice's tests cost their weights
    assert f.read_text() == "other_test 3 7.5\nheavy 0 100\nlight 0 1\n---\nflaky\n"
    shard.seed_costs(f, ["unweighed"], {}, 2.0)  # a test with no weight costs the default
    assert "unweighed 0 2\n" in f.read_text() and "heavy 0 100\n" in f.read_text()


def started(build, jobs=2) -> list[str]:
    out = subprocess.run(["ctest", "--test-dir", str(build), "-j", str(jobs)], capture_output=True, text=True,
                         check=True).stdout
    return re.findall(r"Start +\d+: (\S+)", out)


@pytest.mark.skipif(not (shutil.which("cmake") and shutil.which("ctest")), reason="needs cmake and ctest")
def test_a_two_test_slice_starts_its_heavier_test_first(tmp_path):
    src, build = tmp_path / "src", tmp_path / "build"
    write(src, "CMakeLists.txt", """
        cmake_minimum_required(VERSION 3.25)
        project(order LANGUAGES NONE)
        enable_testing()
        add_test(NAME light COMMAND ${CMAKE_COMMAND} -E true)
        add_test(NAME heavy COMMAND ${CMAKE_COMMAND} -E true)
        if(LIGHT_COST)
          set_tests_properties(light PROPERTIES COST ${LIGHT_COST})
        endif()
    """)
    subprocess.run(["cmake", "-S", str(src), "-B", str(build)], capture_output=True, check=True)
    costs = build / "Testing/Temporary/CTestCostData.txt"
    assert started(build) == ["light", "heavy"]  # no cost data: by test number
    costs.unlink()
    shard.seed_costs(costs, ["light", "heavy"], {"heavy": 100.0, "light": 1.0}, 2.0)
    assert started(build) == ["heavy", "light"]  # seeded: the heavier first
    # ctest takes the file's cost only for a test with no COST property, so a test that sets COST
    # must set it from the same weights (the loop model's shards do)
    subprocess.run(["cmake", "-DLIGHT_COST=1000", str(build)], capture_output=True, check=True)
    shard.seed_costs(costs, ["light", "heavy"], {"heavy": 100.0, "light": 1.0}, 2.0)
    assert started(build) == ["light", "heavy"]
