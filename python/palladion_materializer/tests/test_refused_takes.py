"""A take that nobody chose and that the recipe can't use: another is asked for, under the cap, and nothing is paid for twice."""

from __future__ import annotations

import json
import shlex
import shutil

import pytest
from helpers import Env, image, manifest, outcomes
from test_assets_3d import FORM, approve, asset, solid, words
from test_figures_made import _one_leg, rig
from test_run_says import film  # noqa: F401  (a fixture)

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import dump_bytes, read_lock
from palladion_materializer.formats.recipes import DEFAULT

WHY = "its bones can't be told apart: none reaches the ground on its right"


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


def chain(env, said, **more):
    """A nurse, whose skeletons come out as ``said`` in turn: g good, b with one leg alone."""
    store = BlobStore(env.home / "blobs")
    gives = [store.put_bytes(rig("person", seed=i, spoil=None if c == "g" else _one_leg)) for i, c in enumerate(said)]
    step = {"for": "nurse", "asked": {"way": "person", "version": 1, "words": words("a nurse")}}
    form = {**FORM, "extent": ["0.9", "0.4", "1.7"], "card": "person", "parts": [{"name": "body"}]}
    return manifest(
        {**image("nurse/picture"), **step},
        solid("nurse/mesh", conditioning=[asset("nurse/picture", "view_front")], approve="on-delivery", **step),
        solid("nurse/skeleton", "skeleton", [asset("nurse/mesh", "mesh")], approve="on-delivery", spec={"gives": gives}, **step, **more),
        {"id": "nurse", "kind": "made", "recipe": {"name": "figure", "version": DEFAULT["figure"].version, "parameters": {"body": "person"}},
         "form": form, "inputs": [asset("nurse/skeleton", "mesh")], "asked": step["asked"]})


def begun(env, said, name="a", **more):
    m, lock = env.checkout(name, chain(env, said, **more))
    env.materialize(m, lock)
    approve(env, lock, "nurse/picture")
    return m, lock


def bought(env, kind="skeleton"):
    return sum(c["kind"] == kind for c in env.calls())


def test_another_skeleton_is_asked_for_and_the_figure_made_of_it(env):
    m, lock = begun(env, "bbg")
    p = env.materialize(m, lock)
    got = outcomes(p)
    assert [line.partition(" after ")[0] for line in p.stderr.splitlines()][2:] == [
        "nurse/skeleton is asked for", "nurse/skeleton is there", "nurse is being made here", f"nurse/skeleton can't be used: {WHY}",
        "nurse/skeleton, take 2 is asked for", "nurse/skeleton, take 2 is there", "nurse, take 2 is being made here", f"nurse/skeleton, take 2, can't be used: {WHY}",
        "nurse/skeleton, take 3 is asked for", "nurse/skeleton, take 3 is there", "nurse, take 3 is being made here", "nurse, take 3 is there"]
    assert got["nurse"]["outcome"] == "candidate" and got["nurse/skeleton"]["outcome"] == "locked" and p.returncode == 0
    assert len(json.loads(p.stdout)["outcomes"]) == 4  # one for each, the last that was made of it
    entry = read_lock(lock).assets["nurse/skeleton"]
    assert entry["blob"] == got["nurse/skeleton"]["blob"] and entry["provenance"]["attempt"] == 3 == bought(env)


def test_where_none_will_do_it_stops_and_says_where_to_look_and_what_to_type(env):
    m, lock = begun(env, "b")
    for _ in range(2):  # and a second run buys none
        got = outcomes(env.materialize(m, lock))["nurse"]
        assert got["outcome"] == "failed" and bought(env) == 4
    why, spent, look, mesh, picture = got["message"].replace("riemann.lock", "LOCK").split(". ")
    assert (why, spent) == (WHY, "4 takes of nurse/skeleton were refused") and "look there" in look and "nurse/picture and nurse/mesh" in look
    assert picture.startswith("For another nurse/picture: approve one, then palladion-materializer materialize ") and picture.endswith(" --renew nurse")
    line = shlex.split(mesh.replace("LOCK", "riemann.lock").partition(": ")[2])
    assert line[-4:] == ["--regenerate", "nurse/mesh", "nurse/skeleton", "nurse"]
    assert outcomes(env.cli(*line[1:]))["nurse"]["outcome"] == "failed"
    assert (bought(env, "mesh"), bought(env)) == (2, 8)  # another mesh has as many


def test_a_run_that_was_killed_goes_on_counting(env):
    m, lock = begun(env, "bbbbg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    assert env.materialize(m, lock, faults="mock:accepted=kill").returncode == -9
    assert bought(env) == 2
    assert outcomes(env.materialize(m, lock))["nurse"]["outcome"] == "failed" and bought(env) == 4


def test_the_cap_is_kept_with_an_empty_ledger_too(env):
    m, lock = begun(env, "bbg", attempt_cap={"draft": 2})
    got = outcomes(env.materialize(m, lock))["nurse"]
    assert got["outcome"] == "failed" and "attempt_cap= allows 2" in got["message"] and bought(env) == 2
    clone = Env(env.root / "clone")
    clone.remote, clone.mock_dir = env.remote, env.mock_dir
    m2, lock2 = clone.checkout("a", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    got = outcomes(clone.materialize(m2, lock2))["nurse"]
    assert "attempt_cap= allows 2" in got["message"] and bought(env) == 2


def test_what_somebody_chose_or_did_not_name_is_not_bought_again(env):
    m, lock = begun(env, "bg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    got = outcomes(env.materialize(m, lock, "nurse", extra=("--regenerate",)))["nurse"]
    assert got["outcome"] == "failed" and got["message"].endswith("--regenerate nurse/skeleton nurse") and bought(env) == 1
    approve(env, lock, "nurse/skeleton", read_lock(lock).assets["nurse/skeleton"]["blob"])
    got = outcomes(env.materialize(m, lock))["nurse"]
    assert got["outcome"] == "failed" and got["message"] == WHY and bought(env) == 1


def test_a_take_that_another_checkout_paid_for_is_tried_first(env):
    m, lock = begun(env, "bgg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    m2, lock2 = env.checkout("b", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    assert outcomes(env.materialize(m, lock))["nurse"]["outcome"] == "candidate" and bought(env) == 2
    assert outcomes(env.materialize(m2, lock2))["nurse"]["outcome"] == "candidate" and bought(env) == 2


def test_what_a_run_says_to_type_is_right_for_the_projects_assets(film):  # noqa: F811
    env, d, run = film
    said = {k: v for k, v in json.loads((d / "cast.json").read_bytes()).items() if k in ("scene", "declared")}
    (d / "cast.json").write_bytes(dump_bytes(chain(env, "bbbb") | said))
    (d / "scene.json").write_bytes(dump_bytes(manifest() | {"uses": ["nurse"]}))
    run("riemann.py")
    approve(env, d / "cast.lock", "nurse/picture")
    p = run("riemann.py")
    log = json.loads(p.stdout)
    assert log["ids"] == ["nurse"] and "nurse: failed, as no take of nurse/skeleton can be used" in p.stderr
    (message,) = (o["message"] for o in log["steps"][-1]["outcomes"])
    line = message.partition("For another nurse/mesh: ")[2].partition(". For another")[0]
    assert line == ("palladion-materializer materialize --scene cast.py --manifest riemann.out/project-requests.json"
                    " --regenerate nurse/mesh nurse/skeleton nurse")
    assert outcomes(env.cli(*shlex.split(line)[1:], cwd=d))["nurse/mesh"]["outcome"] == "locked"
