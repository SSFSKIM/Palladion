"""tools/bootstrap's lock: one hash over deps.lock and its fragments, agreed by
tools/env and the bootstrap, and recipe hashes that move only with their inputs."""

import importlib.util
import subprocess

import pytest
from conftest import REPO, write

spec = importlib.util.spec_from_file_location("bootstrap", REPO / "tools/lib/bootstrap.py")
bootstrap = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bootstrap)


def env_hash(root):
    return subprocess.run([str(root / "tools/env"), "--lock-hash"], capture_output=True, text=True,
                          check=True).stdout.strip()


def test_tools_env_and_bootstrap_agree_and_a_fragment_moves_the_hash(checkout):
    before = env_hash(checkout)
    assert before == bootstrap.lock_hash_of(bootstrap.lock_bytes(checkout))
    write(checkout, "deps.d/k7.lock", '[[dep]]\nname = "zstd"\nversion = "1"\nkind = "archive"\n')
    after = env_hash(checkout)
    assert after != before
    assert after == bootstrap.lock_hash_of(bootstrap.lock_bytes(checkout))


def test_the_real_lock_parses_and_agrees():
    snap = bootstrap.lock_bytes(REPO)
    assert env_hash(REPO) == bootstrap.lock_hash_of(snap)
    lock = bootstrap.load_lock(snap)
    for plat in bootstrap.PLATFORMS:
        deps = [d for d in (bootstrap.resolve(x, plat) for x in lock["deps"]) if d]
        assert {"ffmpeg", "opencolorio", "slang", "vulkan-sdk", "venv"} <= {d["name"] for d in deps}
        bootstrap.recipe_hashes(deps, plat)


def deps_of(text):
    return [d for d in (bootstrap.resolve(x, "linux-x86_64")
                        for x in bootstrap.load_lock([("deps.lock", text.encode())])["deps"]) if d]


BASE = """
[[dep]]
name = "a"
version = "1"
kind = "archive"
[[dep]]
name = "b"
version = "1"
kind = "archive"
[[dep]]
name = "c"
version = "1"
kind = "cmake"
after = ["a"]
"""


def test_a_recipe_hash_moves_with_itself_and_its_declared_inputs_only():
    h0 = bootstrap.recipe_hashes(deps_of(BASE), "linux-x86_64")
    h1 = bootstrap.recipe_hashes(deps_of(BASE.replace('name = "b"\nversion = "1"', 'name = "b"\nversion = "2"')),
                                 "linux-x86_64")
    assert h1["a"] == h0["a"] and h1["c"] == h0["c"] and h1["b"] != h0["b"]
    h2 = bootstrap.recipe_hashes(deps_of(BASE.replace('name = "a"\nversion = "1"', 'name = "a"\nversion = "2"')),
                                 "linux-x86_64")
    assert h2["c"] != h0["c"]  # c builds against a


@pytest.mark.parametrize("text, message", [
    (BASE + '[[dep]]\nname = "a"\nversion = "1"\nkind = "archive"\n', "already defined"),
    ('[[dep]]\nname = "a"\nversion = "1"\nkind = "archive"\nshaa256 = "x"\n', "unknown keys"),
])
def test_lock_mistakes_are_named(text, message):
    with pytest.raises(SystemExit, match=message):
        bootstrap.load_lock([("deps.lock", text.encode())])
