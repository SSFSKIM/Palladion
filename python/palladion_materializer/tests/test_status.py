"""Binding status from the shared function, and a plan with no side effect."""

from __future__ import annotations

import json

from palladion_materializer.adapters.mock import MODELS
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import read_lock
from palladion_materializer.formats.status import binding_status

from helpers import Env, image, manifest, outcomes, speech


def test_statuses_and_a_draft_bound_where_final_is_wanted(tmp_path):
    env = Env(tmp_path)
    m, lock = env.checkout("a", manifest(speech(), image()))
    env.materialize(m, lock)
    blob = [r["blob"] for r in env.rows() if r["asset"] == "gen/sketch"][0]
    env.cli("approve", "--lock-dir", lock, "gen/sketch", blob, "--by", "owner")
    edited = manifest(speech(text="Here is x, cubed."), image(tier="final"), image("gen/new"))
    m.write_bytes(json.dumps(edited).encode())
    plan = {i["id"]: i for i in json.loads(env.cli("plan", "--manifest", m, "--lock-dir", lock).stdout)}
    assert plan["narr/intro"]["status"] == "UNBOUND" and plan["narr/intro"]["would"] == "call"
    assert plan["gen/sketch"]["status"] == "LOCKED" and plan["gen/sketch"]["diagnostic"] == "DRAFT_ASSET_BOUND"
    assert (plan["gen/sketch"]["would"], plan["gen/sketch"]["code"]) == ("refused", "GO_AHEAD_REQUIRED")
    assert plan["gen/new"]["status"] == "PLACEHOLDER" and plan["gen/new"]["estimate"] == {"amount": "0.01", "unit": "USD"}
    caps = {k: spec.capabilities for k, spec in MODELS.items()}
    store = BlobStore(env.home / "blobs")
    st = binding_status(edited["requests"][1], read_lock(lock).assets["gen/sketch"], store, caps)
    assert st.status == "LOCKED" and st.draft_bound and st.bound


def test_plan_writes_nothing(tmp_path):
    env = Env(tmp_path)
    m, lock = env.checkout("a", manifest(speech(), image(tier="final")))
    p = env.cli("plan", "--manifest", m, "--lock-dir", lock)
    assert p.returncode == 0, p.stderr
    plan = json.loads(p.stdout)
    assert [(i["status"], i["would"]) for i in plan] == [("UNBOUND", "call"), ("PLACEHOLDER", "refused")]
    assert not env.home.exists() and not lock.exists() and not env.mock_dir.exists()
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
