"""A still camera is not proof that a mixed frame can be held."""
import pytest


def test_record_keeps_view_and_overlay_work_separate_from_the_3d_revision():
    import json
    from perf.c11 import revision, suite
    shot = revision._shot("volume")
    record = json.loads((suite.ROOT/shot["script"]).with_name("keys.json").read_bytes())
    assert record["input_sha256"] == shot["edit_sha256"]
    assert [s["steps"] for s in record["series"]] == [1, 8]
    for row in record["series"]:
        assert row["changed"] == [511, 798]
        assert row["new"] + row["shared"] == row["edit"]["layers"]["frame_key"]["distinct"]
        for role in ("first", "edit", "window"):
            span = 911 if role == "window" else shot["frames"]
            changes = row[role]["changes"]
            assert sum(changes.values()) == span-1
            assert row[role]["layers"]["frame_key"]["runs"] == span-changes["hold"]
            for layer in ("view", "tier1", "overlay"):
                assert row[role]["layers"][layer]["runs"] == 1+sum(
                    count for key, count in changes.items() if layer in key.split("+"))


def test_layer_changes_include_activity_hidden_by_whole_frame_churn():
    from perf.c11.panel.volume_compare import profile
    rows = [dict(frame=i, frame_key=k, tier1=t, view=v, overlay=o)
            for i, (k, t, v, o) in enumerate(zip("abbcd", "00010", "01111", "aabbb"))]
    # A broken frame key would hide an overlay change.
    with pytest.raises(ValueError):
        profile(rows)
    rows[2]["frame_key"] = "p"
    data = profile(rows)
    assert data["changes"] == {"view": 1, "overlay": 1, "tier1": 2}
    assert data["layers"]["tier1"] == {"distinct": 2, "runs": 3}
    assert data["layers"]["frame_key"]["runs"] == 5
    with pytest.raises(ValueError):
        profile(rows[::-1])
