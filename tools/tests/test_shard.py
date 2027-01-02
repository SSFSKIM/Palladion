"""The slices that a landing's two cards take of a suite (tools/lib/shard.py; gate.py take_shares): disjoint and together the
whole, by weight, and what each says it ran."""

import json
import os
import stat
import subprocess
import sys
import textwrap

import pytest
from conftest import REPO

sys.path.insert(0, str(REPO / "tools/lib"))
import shard  # noqa: E402


@pytest.mark.parametrize("n", [1, 2, 3, 5])
def test_slices_are_disjoint_and_together_the_whole(n):
    names = [f"t{i:03}" for i in range(97)]
    weights = {"t005": 1200.0, "t017": 800.0, "t042": 780.0, "t050": 700.0}
    slices = [shard.by_weight(names, weights, 2.0, k, n) for k in range(1, n + 1)]
    assert sorted(x for s in slices for x in s) == names
    assert [shard.by_weight(names[::-1], weights, 2.0, k, n) for k in range(1, n + 1)] == slices  # a pure function of the list
    found = {k: [shard.manifest("s", k, n, names[::-1], s)] for k, s in enumerate(slices, 1)}
    assert shard.check(n, found) == []


def test_weighted_slices_put_the_heaviest_tests_apart():
    names = ["a", "b", "c", "d", "e", "f"]
    weights = {"a": 100, "b": 90, "c": 80, "d": 10, "e": 10, "f": 10}
    slices = [shard.by_weight(names, weights, 1, k, 3) for k in (1, 2, 3)]
    assert slices == [["a"], ["b", "e"], ["c", "d", "f"]]  # each to the lightest so far, the first on a tie


def test_check_names_what_shards_got_wrong():
    names = ["a", "b", "c"]
    good = {1: [shard.manifest("s", 1, 2, names, ["a", "b"])], 2: [shard.manifest("s", 2, 2, names, ["c"])]}
    assert shard.check(2, good) == []
    lost = {1: good[1], 2: [shard.manifest("s", 2, 2, names, [])]}
    assert shard.check(2, lost) == ["s: the shards ran 2 distinct tests, and the suite has 3"]
    other = {1: good[1], 2: [shard.manifest("s", 2, 2, ["a", "b", "c", "d"], ["c", "d"])]}
    assert shard.check(2, other) == ["s: the shards saw different lists of tests (3, 4 tests)"]
    half = {1: good[1] + [shard.manifest("t", 1, 2, ["x"], ["x"])], 2: good[2]}
    assert shard.check(2, half) == ["t: shard 2 of 2 did not run it"]
    assert "shard 2 of 2 wrote no manifest" in shard.check(2, {1: good[1], 2: []})[0]


@pytest.fixture
def fake_ctest(tmp_path):
    """A ctest that lists three tests and records how it was called."""
    bin_dir = tmp_path / "bin"
    bin_dir.mkdir()
    log = tmp_path / "calls"
    script = bin_dir / "ctest"
    script.write_text(textwrap.dedent(f"""\
        #!/bin/sh
        echo "$@" >> {log}
        case " $* " in
          *" --show-only=json-v1 "*) echo '{{"tests": [{{"name": "pld_big"}}, {{"name": "pld_a"}}, {{"name": "pld_b"}}]}}' ;;
          *" --tests-from-file "*) eval f=\\${{$#}}; cat "$f" >> {log} ;;
        esac
        """))
    script.chmod(script.stat().st_mode | stat.S_IXUSR)
    return bin_dir, log


def run_shard_ctest(fake_ctest, tmp_path, env_extra):
    bin_dir, log = fake_ctest
    env = {"PATH": f"{bin_dir}:{os.environ['PATH']}", "PALLADION_ARTIFACTS": str(tmp_path / "art"), **env_extra}
    r = subprocess.run([sys.executable, str(REPO / "tools/lib/shard.py"), "ctest", "--preset", "nope", "-LE", "gpu"],
                       env=env, capture_output=True, text=True)
    return r, log.read_text().splitlines()


def test_ctest_outside_a_shard_is_plain_ctest(fake_ctest, tmp_path):
    r, calls = run_shard_ctest(fake_ctest, tmp_path, {})
    assert r.returncode == 0, r.stderr
    assert calls == ["--preset nope -LE gpu -N --show-only=json-v1", "--preset nope -LE gpu"]  # what there is, and all of it
    assert not (tmp_path / "art").exists()


def test_ctest_in_a_shard_lists_with_the_same_filters_and_runs_its_slice(fake_ctest, tmp_path):
    seen = []
    for k in (1, 2):
        (tmp_path / "bin/../calls").unlink(missing_ok=True)
        r, calls = run_shard_ctest(fake_ctest, tmp_path, {"PALLADION_GATE_SHARD": str(k), "PALLADION_GATE_SHARDS": "2"})
        assert r.returncode == 0, r.stderr
        assert calls[0] == "--preset nope -LE gpu -N --show-only=json-v1"
        assert calls[1].startswith("--preset nope -LE gpu --tests-from-file ")
        seen.append(calls[2:])
        [m] = [json.loads(p.read_text()) for p in (tmp_path / "art").glob("shard-*.json")]
        assert (m["suite"], m["shard"], m["shards"], m["count"]) == ("ctest --preset nope -LE gpu", k, 2, 3)
        assert m["mine"] == sorted(calls[2:])
        assert f"shard {k}/2: {len(calls) - 2} of 3 tests" in r.stdout
    assert sorted(seen[0] + seen[1]) == ["pld_a", "pld_b", "pld_big"]
