"""Extrapolate delivered files, preserving arm, phase and startup boundaries."""
import pytest


def _sitting(shot):
    from perf.c11 import evidence, revision
    from perf.c11.panel.transfer import HOST
    from perf.c11.test_transfer30 import observed
    spec = revision._shot_spec(HOST, shot, "master-1080p", verified=True)
    plan = evidence.make_plan(spec)
    _, rows = observed(noto=True)
    n, name = shot["frames"], shot["name"]
    for row, job in zip(rows, plan["jobs"], strict=True):
        row.update(job, host=HOST, plan_sha256=evidence.digest(plan), committed=n,
                   sitting=name, validated_run="check-"+name, quiet_run=name, hold=name)
        for clip, p in zip(row["files"], ("first", "edit"), strict=True):
            clip.update(committed=n, sources={"rendered": n}, readbacks=n if clip["cache"] else 0,
                        package_hash=shot["cpu"][p]["package_hash"])
        if name == "worked":
            row["wall_ns"] += 2_000_000_000
    return plan, rows


def test_paired_order_needs_both_movies_on_the_same_device_boot():
    from perf.c11.panel import transfer
    _, shots = transfer.frozen()
    a, b = map(_sitting, shots.values())
    report = transfer.campaign(b, a)
    assert report["shorter"] == ["gears", "gears"]
    assert report["mean_absolute_error"]["runs"] == pytest.approx(
        ((21.70982/8-1)+(31.45523/6-1)+(14.45758/10-1)+(20.94751/8-1))/4)
    with pytest.raises(ValueError):
        transfer.campaign(a, a)
    for row in b[1]:
        row["boot"] = "later"
    with pytest.raises(ValueError, match="boot"):
        transfer.campaign(a, b)


def test_same_chapter_opposite_order_by_positions_and_runs():
    from perf.c11.panel import transfer
    predictions, shots = transfer.frozen()
    gear, worked = shots.values()
    assert gear["project"] == worked["project"]
    for model, shorter in (("positions", "gears"), ("runs", "worked"), ("staged", "worked")):
        for start in (0, 2):
            times = {n: sum(v[model+"_ns"][start:start+2]) for n, v in predictions["target"].items()}
            assert min(times, key=times.get) == shorter


def test_repeated_positions_do_not_repeat_the_build_or_force_another_key_run():
    from perf.c11.panel.transfer import scale
    # All four files double in length. Only the edit doubles its key runs.
    assert scale([11, 13, 17, 19], [10, 9, 15, 14], 2, [1, 2]) == {
        "positions": [22, 26, 34, 38],
        "runs": [11, 26, 17, 38],
        "staged": [11, 22, 17, 33],
    }
    with pytest.raises(ValueError):
        scale([11, 13, 17, 19], [10, 9], 2, [1, 2])


def test_price_is_for_a_whole_delivery_and_binds_both_clip_devices():
    from perf.c11 import transfer30
    from perf.c11.test_transfer30 import observed
    plan, rows = observed(noto=True)
    _, shots = transfer30._frozen(noto=True)
    predictions = {"runs_ns": [4e9, 3e9, 6e9, 3e9]}

    def price():
        return transfer30.price_shot(plan, rows, shots["recap"], predictions, models=("runs",))

    result = price()
    assert result["both"]["runs"]["predicted_ns"] == [7e9, 9e9]
    assert result["both"]["runs"]["regret_ns"] == 2e9
    for row in rows:
        row["files"][1]["device"] = "other"
    with pytest.raises(ValueError, match="device"):
        price()


def test_source_deliveries_never_score_as_targets():
    from perf.c11.panel import transfer
    from perf.c11.test_transfer30 import observed
    plan, rows = observed(noto=True)
    with pytest.raises(ValueError, match="outside"):
        transfer.score(plan, rows)


def test_cross_check_is_not_the_prospective_test():
    from perf.c11.panel import transfer
    diagnostics = transfer.cross_check()
    assert set(diagnostics) == {"recap", "physics"}
    # Extrapolating from the longer but mostly held recap underprices physics.
    misses = diagnostics["physics"]
    assert misses["positions"] == pytest.approx([-0.5536, -0.5376], abs=0.0001)
    assert misses["runs"] == pytest.approx([-0.1774, -0.1480], abs=0.0001)
    assert misses["staged"] == pytest.approx([-0.2506, -0.1992], abs=0.0001)
