"""A take that nobody chose and that the recipe can't use: another is asked for, under the cap, and nothing is paid for twice."""

from __future__ import annotations

import contextlib
import json
import shlex
import shutil
import subprocess

import pytest
from helpers import Env, image, manifest, outcomes, tree, with_reader
from test_assets_3d import FORM, approve, asset, solid, thing, words
from test_figures_made import _one_leg, rig
from test_run_says import film  # noqa: F401  (a fixture)

from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.core import Materializer
from palladion_materializer.formats import dump_bytes, read_lock
from palladion_materializer.formats.recipes import DEFAULT
from palladion_materializer.standins import Box, boxes_glb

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
    m, lock = begun(env, "bg")
    p = env.materialize(m, lock)
    got = outcomes(p)
    assert [line.partition(" after ")[0] for line in p.stderr.splitlines()][2:] == [
        "nurse/skeleton is asked for", "nurse/skeleton is there", "nurse is being made here", f"nurse/skeleton can't be used: {WHY}",
        "nurse/skeleton, take 2 is asked for", "nurse/skeleton, take 2 is there", "nurse, take 2 is being made here", "nurse, take 2 is there"]
    assert got["nurse"]["outcome"] == "candidate" and got["nurse/skeleton"]["outcome"] == "locked" and p.returncode == 0
    assert len(json.loads(p.stdout)["outcomes"]) == 4  # one for each, the last that was made of it
    entry = read_lock(lock).assets["nurse/skeleton"]
    assert entry["blob"] == got["nurse/skeleton"]["blob"] and entry["provenance"]["attempt"] == 2 == bought(env)


def test_after_a_second_look_at_the_same_mesh_the_author_can_choose_a_better_picture(film):  # noqa: F811
    env, d, run = film
    doc = json.loads((d / "cast.json").read_bytes())
    picture, mesh, skeleton, figure = chain(env, "bbg")["requests"]
    picture["takes"] = 2
    figure["recipe"]["parameters"]["body"] = figure["form"]["card"] = "four-legged"
    store = BlobStore(env.home / "blobs")
    skeleton["spec"]["gives"] = [store.put_bytes(rig(body, seed=i)) for i, body in enumerate(("bird", "bird", "four-legged"))]
    doc["requests"] = [picture, mesh, skeleton, figure]
    (d / "cast.json").write_bytes(dump_bytes(doc))
    run("cast.py")
    other, chosen = (r["blob"] for r in env.rows() if r["asset"] == "nurse/picture")
    approve(env, d / "cast.lock", "nurse/picture", chosen)
    for _ in range(2):
        failed = run("cast.py")
        assert bought(env) == 2 and "four legs" in failed.stderr and "gap" in failed.stderr
        for name in ("mesh", "picture"):
            page = f"cast.out/looks/unfit/nurse/{name}.png"
            assert (d / page).exists() and page in failed.stderr
    line, = [s.strip() for s in failed.stderr.splitlines() if "approve nurse/picture " in s]
    assert other in line and chosen not in line
    assert env.cli(*shlex.split(line)[1:], cwd=d).returncode == 0
    renew, = [s.strip() for s in failed.stderr.splitlines() if s.strip().endswith("--renew nurse")]
    assert outcomes(env.cli(*shlex.split(renew)[1:], cwd=d))["nurse"]["outcome"] == "candidate"
    assert bought(env, "mesh") == 2 and bought(env) == 3


def test_where_none_will_do_it_stops_and_says_where_to_look_and_what_to_type(env):
    m, lock = begun(env, "b")
    for _ in range(2):  # and a second run buys none
        got = outcomes(env.materialize(m, lock))["nurse"]
        assert got["outcome"] == "failed" and bought(env) == 2
    why, spent, look, mesh, picture = got["message"].replace("riemann.lock", "LOCK").split(". ")
    assert (why, spent) == (WHY, "2 takes of nurse/skeleton were refused") and "look there" in look and "nurse/picture and nurse/mesh" in look
    assert picture.startswith("For another nurse/picture: approve one, then palladion-materializer materialize ") and picture.endswith(" --renew nurse")
    line = shlex.split(mesh.replace("LOCK", "riemann.lock").partition(": ")[2])
    assert line[-4:] == ["--regenerate", "nurse/mesh", "nurse/skeleton", "nurse"]
    assert outcomes(env.cli(*line[1:]))["nurse"]["outcome"] == "failed"
    assert (bought(env, "mesh"), bought(env)) == (2, 4)  # another mesh has as many


def test_a_run_that_was_killed_goes_on_counting(env):
    m, lock = begun(env, "bbbbg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    assert env.materialize(m, lock, faults="mock:accepted=kill").returncode == -9
    assert bought(env) == 2
    assert outcomes(env.materialize(m, lock))["nurse"]["outcome"] == "failed" and bought(env) == 2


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
    assert got["outcome"] == "failed" and got["message"].endswith("--regenerate nurse/skeleton nurse") and bought(env) == 1
    assert WHY in got["message"] and read_lock(lock).assets["nurse/skeleton"]["approval"]["by"] == "owner"


def test_what_somebody_accepted_is_kept_and_what_to_type_is_said(env):
    m, lock = begun(env, "bg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    env.materialize(m, lock, "nurse/mesh", extra=("--regenerate",))
    p = env.cli("accept", "--manifest", m, "--lock-dir", lock, "nurse/skeleton", "--by", "owner")
    assert outcomes(p)["nurse/skeleton"]["outcome"] == "accepted", p.stdout + p.stderr
    kept = tree(lock)
    got = outcomes(env.materialize(m, lock))["nurse"]
    assert got["outcome"] == "failed" and got["message"].endswith("--regenerate nurse/skeleton nurse")
    assert bought(env) == 1 and tree(lock) == kept


@pytest.mark.parametrize("beneath", ["nurse/mesh", "nurse/picture"])
def test_nothing_is_bought_for_or_from_what_is_stale(env, beneath):
    m, lock = begun(env, "bg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    env.materialize(m, lock, beneath, extra=("--regenerate",))
    old = "nurse/skeleton"
    if beneath == "nurse/picture":  # the mesh is stale then, and the skeleton is still that mesh's
        approve(env, lock, beneath)
        old = "nurse/mesh"
    got = outcomes(env.materialize(m, lock))
    assert got[old]["code"] == "STALE_CONDITIONING" and f"{old} is stale: " in got["nurse"]["message"]
    assert got["nurse"]["message"].endswith(" --renew nurse") and bought(env) == 1
    line = shlex.split(got["nurse"]["message"].partition("is stale: ")[2])
    assert outcomes(env.cli(*line[1:]))["nurse"]["outcome"] == "candidate" and bought(env) == 2


def test_nothing_is_bought_of_an_input_that_a_free_step_could_not_use(env):
    """What that step made of the mesh before is still bound, and says nothing of the new one."""
    said = chain(env, "g")
    mesh = next(r for r in said["requests"] if r["id"] == "nurse/mesh")
    whole = next(r for r in said["requests"] if r["id"] == "nurse")
    mesh["spec"]["gives"] = [BlobStore(env.home / "blobs").put_bytes(b) for b in (rig("person"), boxes_glb([Box("a", (0, 0, 0), (1, 1, 1))]))]
    said["requests"].append({**whole, "id": "nurse/look", "for": "nurse", "approve": "on-delivery", "inputs": [asset("nurse/mesh", "mesh")]})
    whole["recipe"], whole["inputs"] = {"name": "person", "version": DEFAULT["person"].version, "parameters": {}}, [*whole["inputs"], asset("nurse/look", "near")]
    m, lock = env.checkout("a", manifest(*said["requests"]))
    env.materialize(m, lock)
    approve(env, lock, "nurse/picture")
    assert outcomes(env.materialize(m, lock, "nurse/mesh", "nurse/look"))["nurse/look"]["outcome"] == "locked"
    env.materialize(m, lock, "nurse/mesh", extra=("--regenerate",))
    got = outcomes(env.materialize(m, lock, "nurse", extra=("--renew",)))
    assert got["nurse/look"]["outcome"] == "failed" and got["nurse/skeleton"]["outcome"] == "waiting" and bought(env) == 0


def test_nothing_is_bought_of_what_is_stale_where_none_of_it_was_fetched_yet(env):
    m, lock = begun(env, "g")
    env.materialize(m, lock, "nurse/mesh")
    env.materialize(m, lock, "nurse/picture", extra=("--regenerate",))
    approve(env, lock, "nurse/picture")
    assert env.cli("closure", "push", "--lock-dir", lock).returncode == 0
    shutil.rmtree(env.home)
    got = outcomes(env.materialize(m, lock, extra=("--kind", "skeleton")))["nurse/skeleton"]
    assert got["outcome"] == "waiting" and "nurse/mesh is stale" in got["message"] and bought(env) == 0


def test_a_take_that_another_checkout_paid_for_is_tried_first(env):
    m, lock = begun(env, "bgg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    m2, lock2 = env.checkout("b", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    assert outcomes(env.materialize(m, lock))["nurse"]["outcome"] == "candidate" and bought(env) == 2
    assert outcomes(env.materialize(m2, lock2))["nurse"]["outcome"] == "candidate" and bought(env) == 2


@pytest.fixture
def host(env, monkeypatch):
    """Runs on the state of ``env`` in this process, so that one can act while another is at work."""
    for k, v in env.env().items():
        if k.startswith("PALLADION_"):
            monkeypatch.setenv(k, v)
    with contextlib.ExitStack() as several:
        yield lambda **more: several.enter_context(Materializer(home=env.home, store=BlobStore(env.home / "blobs"), **more))


@pytest.fixture
def judged(env, host, monkeypatch):
    """A portrait drawn from a picked picture and judged before anything is made of it: ``said`` is what is wrong with each take in turn, None nothing.
    Its recipe runs in this process, for the nets that see a face are fetched."""
    from palladion_materializer import recipes
    from palladion_materializer.recipes.person import portrait

    left, other = [], subprocess.run
    monkeypatch.setattr(portrait, "fault", lambda picture, picked: left.pop(0) if len(left) > 1 else left[0])
    monkeypatch.setattr(subprocess, "run", lambda args, **more: recipes.run(args[-1]) if "palladion_materializer.recipes" in args else other(args, **more))
    step = {"for": "nurse", "asked": {"way": "person", "version": 1, "words": words("a nurse")}}

    def of(judge=True, prompt="from near", steps=False):
        made = lambda rid, name, *inputs, **more: {"id": rid, "kind": "made", "recipe": {"name": name, "version": DEFAULT[name].version, "parameters": {}},  # noqa: E731
                                                   "inputs": list(inputs), "asked": step["asked"], **more}
        return manifest({**image("nurse/picture"), **step},
                        {**image("nurse/near", prompt=prompt, conditioning=[asset("nurse/picture", "base")]), **step, "approve": "on-delivery"},
                        *([made("nurse/portrait", "portrait", asset("nurse/near", "picture"), asset("nurse/picture", "picked"), approve="on-delivery", **{"for": "nurse"})] if judge else []),
                        *([{**image("nurse/near-unlit", conditioning=[asset("nurse/portrait" if judge else "nurse/near", "base")]), **step, "approve": "on-delivery"},
                           solid("nurse/near-mesh", conditioning=[asset("nurse/near-unlit", "view_front")], approve="on-delivery", **step),
                           thing("nurse", "nurse/near-mesh", asked=step["asked"])] if steps else
                          [made("nurse", "shorn", asset("nurse/portrait" if judge else "nurse/near", "picture"))]))

    def run(m, lock, *said, **more):
        left[:] = said or [None]
        heard, shows = [], []
        at = host(say=heard.append)
        at.show_taken = lambda lock, rid: shows.append(rid)
        return {o.asset: o for o in at.materialize(m, lock, **more).outcomes}, " | ".join(heard), shows

    lock = env.root / "a" / "riemann.lock"
    lock.parent.mkdir()
    (lock.parent / "palladion.toml").write_text('project = "demo"\n')
    run(of(), lock)
    approve(env, lock, "nurse/picture")
    return of, run, lock


@with_reader
def test_a_portrait_that_is_none_is_drawn_again_and_the_one_taken_is_shown(env, judged):
    of, run, lock = judged
    got, heard, shows = run(of(), lock, "no face is seen in it", None)
    held = read_lock(lock).assets
    assert "nurse/near can't be used" in heard and "no face is seen in it" in heard and "all the same" not in heard
    assert got["nurse/portrait"].outcome == "locked" and got["nurse"].outcome == "candidate" and shows == ["nurse/portrait"]
    assert held["nurse/portrait"]["blob"] == held["nurse/near"]["blob"] and held["nurse/near"]["provenance"]["attempt"] == 2  # the very file


@with_reader
def test_where_every_portrait_has_a_fault_the_last_is_taken_and_it_is_said(env, judged):
    of, run, lock = judged
    got, heard, shows = run(of(), lock, "a small figure")
    assert "is used all the same" in heard and "a small figure" in heard and "--regenerate nurse/near, and then --renew nurse" in heard
    assert got["nurse"].outcome == "candidate" and shows == ["nurse/portrait"]
    many = bought(env, "image")
    approve(env, lock, "nurse")
    for more in ({}, {"ids": ["nurse"], "renew": True}):  # and it answers for that picture: nothing is judged or drawn again
        got, heard, shows = run(of(), lock, "a small figure", **more)
        assert got["nurse"].outcome == "locked" and bought(env, "image") == many and not shows and "can't be used" not in heard


def test_somebody_who_was_made_before_portraits_were_judged_is_made_again_from_the_one_there(env, judged):
    of, run, lock = judged
    run(of(judge=False), lock)
    approve(env, lock, "nurse")
    got, heard, _ = run(of(), lock, "a small figure", ids=["nurse"], regenerate=True)
    assert got["nurse"].outcome in ("candidate", "locked") and "nurse/portrait" not in got and bought(env, "image") == 2


def test_a_step_of_somebody_who_was_made_before_portraits_were_judged_is_made_again_and_nothing_of_two_pictures(env, judged):
    of, run, lock = judged
    run(of(judge=False, steps=True), lock)
    approve(env, lock, "nurse")
    was = read_lock(lock).assets["nurse/near-mesh"]["blob"]
    for step in ("nurse/near-mesh", "nurse/near-unlit"):  # in the middle of the chain nothing waits for the judge that it has got
        got, *_ = run(of(steps=True), lock, ids=[step], regenerate=True)
        assert list(got) == [step] and got[step].outcome in ("candidate", "locked"), got[step].message
    assert read_lock(lock).assets["nurse/near-mesh"]["blob"] != was
    got, *_ = run(of(steps=True), lock, ids=["nurse"], regenerate=True)  # what was made of the other step before isn't joined to it
    assert got["nurse"].outcome == "waiting" and "nurse/near-mesh is stale" in got["nurse"].message
    got, *_ = run(of(steps=True), lock, ids=["nurse/near-mesh", "nurse"], regenerate=True)
    assert got["nurse"].outcome in ("candidate", "locked") and "nurse/portrait" not in read_lock(lock).assets
    got, *_ = run(of(steps=True), lock, ids=["nurse/near"], regenerate=True)
    assert got["nurse/near"].outcome in ("candidate", "locked")
    got, *_ = run(of(steps=True), lock, ids=["nurse"], regenerate=True)  # nor a head made of the picture before
    assert got["nurse"].outcome == "waiting" and "nurse/near-unlit is stale" in got["nurse"].message


@with_reader
def test_somebody_who_was_made_before_portraits_were_judged_stands_and_is_renewed_from_the_one_there(env, judged):
    of, run, lock = judged
    run(of(judge=False), lock)
    approve(env, lock, "nurse")
    many = bought(env, "image")
    got, heard, _ = run(of(prompt="from near, the head and shoulders alone"), lock, "a small figure")
    assert got["nurse"].outcome == "locked" and not heard
    got, heard, _ = run(of(prompt="from near, the head and shoulders alone"), lock, "a small figure", ids=["nurse"], renew=True)
    assert got["nurse"].outcome in ("candidate", "locked") and "is used all the same" in heard and bought(env, "image") == many


@pytest.mark.parametrize("when, paid", [("can't be used", 1), ("take 2 is asked for", 2)])
def test_what_somebody_approves_meanwhile_stands(env, host, when, paid):
    m, lock = begun(env, "bg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    blob, by = read_lock(lock).assets["nurse/skeleton"]["blob"], []

    def say(line):
        if when in line and not by:
            by.append(host().approve("nurse/skeleton", blob, "owner", lock).outcome)

    got = {o.asset: o for o in host(say=say).materialize(json.loads(m.read_bytes()), lock).outcomes}
    held = read_lock(lock).assets["nurse/skeleton"]
    assert by == ["locked"] and (held["blob"], held["approval"]["by"]) == (blob, "owner") and bought(env) == paid
    assert got["nurse"].outcome == "failed" and got["nurse"].message.endswith("--regenerate nurse/skeleton nurse")


def test_a_take_that_another_checkout_finishes_meanwhile_is_not_paid_for_again(env, host):
    m, lock = begun(env, "bgg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    m2, lock2 = env.checkout("b", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    late, first = host(), []
    reserve = late.ledger.reserve

    def after_another(r, **more):
        if r.asset == "nurse/skeleton" and not first:
            first.append(outcomes(env.materialize(m, lock))["nurse"]["outcome"])
        return reserve(r, **more)

    late.ledger.reserve = after_another
    got = {o.asset: o.outcome for o in late.materialize(json.loads(m2.read_bytes()), lock2).outcomes}
    assert first == ["candidate"] == [got["nurse"]] and got["nurse/skeleton"] == "adopted" and bought(env) == 2


def test_a_take_whose_checkout_is_gone_is_not_paid_for_again(env):
    m, lock = begun(env, "bgg")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    m2, lock2 = env.checkout("b", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    assert env.materialize(m, lock, faults="DELIVERED:after-commit=kill").returncode == -9
    shutil.rmtree(lock.parent)
    got = outcomes(env.cli("--home", env.home, "materialize", "--manifest", m2, "--lock-dir", lock2))
    assert got["nurse/skeleton"]["code"] == "LOCK_WRITE_PENDING" and got["nurse"]["outcome"] == "waiting" and bought(env) == 2
    line = shlex.split(got["nurse"]["message"].partition("is paid for: ")[2])
    assert line[1:3] == ["--home", str(env.home)]
    assert outcomes(env.cli(*line[1:]))["nurse/skeleton"]["outcome"] == "locked"
    assert outcomes(env.materialize(m2, lock2))["nurse"]["outcome"] == "candidate" and bought(env) == 2


def test_a_new_take_that_was_asked_for_does_not_fall_back_to_the_old_one(env):
    m, lock = begun(env, "gbg")
    assert outcomes(env.materialize(m, lock))["nurse"]["outcome"] == "candidate"
    got = outcomes(env.materialize(m, lock, "nurse/skeleton", "nurse", extra=("--regenerate",)))
    assert got["nurse"]["outcome"] == "candidate" and read_lock(lock).assets["nurse/skeleton"]["provenance"]["attempt"] == 3 == bought(env)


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


def test_a_clone_counts_the_skeleton_it_brought_with_it_as_the_first_look(env):
    m, lock = begun(env, "b")
    env.materialize(m, lock, "nurse/mesh", "nurse/skeleton")
    clone = Env(env.root / "clone")
    clone.remote, clone.mock_dir = env.remote, env.mock_dir
    m2, lock2 = clone.checkout("a", json.loads(m.read_bytes()))
    shutil.copytree(lock, lock2)
    for _ in range(2):
        p = clone.materialize(m2, lock2)
        assert outcomes(p)["nurse"]["outcome"] == "failed" and bought(env) == 2
        mesh = m2.parent / "looks/unfit/nurse/mesh.glb"
        assert str(mesh) in p.stderr and mesh.read_bytes().startswith(b"glTF")


def test_each_scene_has_its_own_evidence_of_an_unfit_mesh(env):
    from test_run_says import _film

    d, run = _film(env, *chain(env, "b")["requests"])
    run()
    for row in env.rows():
        if row["asset"] == "nurse/picture":
            approve(env, d / f"{row['scene']}.lock", row["asset"], row["blob"])
    failed = run()
    for scene in ("intro", "outro"):
        page = f"lesson.out/{scene}/looks/unfit/nurse/picture.png"
        assert page in failed.stderr and (d / page).is_file(), failed.stderr
