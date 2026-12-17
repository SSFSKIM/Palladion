"""Can the two independently collected hardware summaries reproduce the forecast score?"""
import gzip
import hashlib
import json
from pathlib import Path

from perf.c11 import evidence


ROOT = Path(__file__).with_name("metal")


def test_both_policies_and_all_three_clocks_against_frozen_ratios():
    raw = (ROOT/"forecast.json").read_bytes()
    assert hashlib.sha256(raw).hexdigest() == "ca8732e86236e426546bac99b2986648341f35b9b006a4009ae96c5b12fdad17"
    spec = json.loads(raw)
    data = json.loads((ROOT/"transfer.json").read_bytes())
    assert data["mini"]["commit"] == spec["target"]["pin"]
    assert data["l4"]["observations_sha256"] == spec["source_observations_sha256"]
    for host in ("l4", "mini"):
        d = data[host]
        for k in ("workload", "preset", "extent", "steps", "frames", "rate"):
            assert d["case"][k] == spec["target"][k]
        takes = d["takes"]
        assert [r["index"] for r in takes] == list(range(8))
        for i in (0, 4):
            a, b, c, e = [r["arm"] for r in takes[i:i+4]]
            assert a == e and b == c and a != b
        for i in (0, 1):
            assert len({r["files"][i]["decoded"] for r in takes}) == 1
        assert d["verification"]["decoded"] == takes[0]["files"][0]["decoded"]
        arms = [[dict(r, case=d["case"], link_mode="fixed") for r in takes if r["arm"] == key]
                for key in ("redraw", "write-cache")]
        assert all(len(arm) == 4 for arm in arms)
        for key, metric in (("first_file", lambda r: r["first_ns"]),
                            ("edit", lambda r: r["wall_ns"]),
                            ("two_files", lambda r: r["first_ns"] + r["wall_ns"])):
            obs = evidence._estimate(*arms, metric)
            a, b = obs["control_ns"], obs["candidate_ns"]
            prediction = spec["forecast"][key]
            assert prediction["policy"] == "redraw"
            ratio = prediction["write_over_redraw"]
            if host == "l4":
                assert ratio == b/a
            assert d["scores"][key] == dict(
                redraw_ns=a, cache_ns=b, observed_ratio=b/a, error=abs(ratio-b/a),
                null_error=abs(1-b/a), difference_range_ns=obs["difference_range_ns"],
                regret_ns=None if obs["status"] == "indistinguishable" else max(0, a-b))


def test_camera_chroma_changes_on_identical_sources_are_not_dropped():
    d = json.loads((ROOT/"camera.json").read_bytes())
    raw = (ROOT/"camera.frames.json.gz").read_bytes()
    assert hashlib.sha256(raw).hexdigest() == d["frame_metrics_sha256"]
    metrics = json.loads(gzip.decompress(raw))
    for key in ("first", "edit"):
        q = [r["quality"] for r in metrics[key]]
        assert len(q) == d[key]["clip"]["committed"]
        held = [i for i, f in enumerate(q) if f["source_held"]]
        changed = [i for i in held if any(q[i]["residual_delta_rms"])]
        assert len(held) == d[key]["temporal"]["source_holds"]
        assert changed == d[key]["temporal"]["held_drift_positions"]
        assert any(not q[i]["residual_delta_rms"][0] for i in changed)
