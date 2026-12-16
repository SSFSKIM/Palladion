"""Guards against false speedups; timings in these tests are invented."""
import copy
import hashlib

import pytest

from perf.c11 import evidence as e


def sha(s):
    return hashlib.sha256(str(s).encode()).hexdigest()


def case(**kw):
    return dict(dict(name="orbit", workload="W-3d", project="geometry", split="development",
                     suite="representative", extent=[3840, 2160], preset="master-4k", steps=8,
                     endpoint="file", method="wall", sink="hardware", cache="cold", budget_bytes=2**30,
                     frames=60, input_sha256=sha("timeline")), **kw)


def spec(**kw):
    return dict(dict(cases=[case()], arms=["before", "after"], host="mini",
                     mode="same-executable", repetitions=2), **kw)


def trial(**kw):
    plan = e.make_plan(spec(**kw))
    rows = []
    for job in plan["jobs"]:
        seed = job["seed"]
        arm = job["arm"]
        rows.append(dict(job, format=e.OBS, plan_sha256=e.digest(plan), provenance="implementation",
                         host="mini", driver="Metal test", device="adapter A", boot="one", sitting="morning", hold="a",
                         dirty=False, alone=True, validation=False, binary=sha((seed, arm) if seed else 1),
                         commit=sha(arm if seed else 1)[:40], actual_route=arm, parity=True, parity_ref="test",
                         success=True, committed=60, drained=True, profiled=False,
                         wall_ns=100 if arm == "before" else 80))
    return plan, rows


def test_schedule_and_complete_report():
    plan, rows = trial(arms=["old", "stored", "recycled"])
    blocks = [[r["arm"] for r in rows if r["block"] == n] for n in range(4)]
    assert blocks == [["old", "stored", "recycled"], ["recycled", "stored", "old"],
                      ["stored", "recycled", "old"], ["old", "recycled", "stored"]]
    plan, rows = trial()
    result = e.judge(plan, rows)
    assert not result["gaps"]
    pair, = result["comparisons"]
    assert pair["speedup"] == 1.25
    assert pair["pairs"] == 4
    assert pair["projects"] == 1
    assert pair["method"] == "wall"


def test_paired_direction_and_rate_agree_under_within_block_drift():
    plan, rows = trial()
    times = {"before": iter([100, 100, 100, 130]), "after": iter([90, 108, 112, 116])}
    for row in rows:
        row["wall_ns"] = next(times[row["arm"]])
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["status"] == "faster" and pair["speedup"] == 107.5 / 106.5
    assert pair["control_ns"] == 107.5 and pair["candidate_ns"] == 106.5


@pytest.mark.parametrize("endpoint", ["file", "master"])
def test_file_rate_accounts_for_every_take_even_if_the_median_hides_a_stall(endpoint):
    plan, rows = trial(cases=[case(endpoint=endpoint)], repetitions=3)
    # One slow candidate file is outside the median but part of the delivered work.
    rows[1]["wall_ns"] = 2000
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["candidate_ns"] == 80
    assert pair["speedup"] == 1.25
    assert pair["status"] == "indistinguishable"
    assert pair["candidate_counters"]["delivery"] == dict(
        committed=360, elapsed_ns=2400, fps=360*1e9/2400)
    assert pair["control_counters"]["delivery"]["fps"] == 360*1e9/600
    assert pair["candidate_fps"] == pair["candidate_counters"]["delivery"]["fps"]
    assert pair["control_fps"] == pair["control_counters"]["delivery"]["fps"]
    assert pair["candidate_fps"] < pair["control_fps"]


@pytest.mark.parametrize("field", ["device", "parity_ref"])
def test_same_driver_and_successful_checks_do_not_prove_a_common_device_or_reference(field):
    plan, rows = trial()
    rows[1][field] = "other"
    result = e.judge(plan, rows)
    assert result["gaps"] and not result["comparisons"]


@pytest.mark.parametrize("work", [
    case(), case(endpoint="master"), case(sink="cpu-only"),
    case(endpoint="slice", sink="cpu-only", method="whole-node"),
    case(endpoint="slice", sink="cpu-only", method="bracket"),
    case(endpoint="slice", sink="cpu-only", method="slope"),
])
def test_missing_device_on_every_take_is_a_gap_for_hardware(work):
    plan, rows = trial(cases=[work])
    for r in rows:
        del r["device"]
        if work["method"] != "wall":
            r.update(gpu_ns=100_000, control_ns=50_000, extra_work=10)
    result = e.judge(plan, rows)
    assert not result["comparisons"]
    assert "device" in result["gaps"]["orbit"][0]["reason"]


def test_cpu_only_wall_measurement_can_omit_device():
    plan, rows = trial(cases=[case(endpoint="slice", sink="cpu-only")])
    for r in rows:
        del r["device"]
    assert e.judge(plan, rows)["comparisons"]
    rows[0]["device"] = "adapter A"
    assert not e.judge(plan, rows)["comparisons"]


def test_seed_medians_not_lucky_link_or_one_observation():
    s = spec(host="palladion-cpu")
    s.pop("mode")
    plan = e.make_plan(s)
    assert len({j["seed"] for j in plan["jobs"]}) == 12
    with pytest.raises(ValueError):
        e.make_plan(dict(s, seeds=[1]*12))
    with pytest.raises(ValueError):
        e.make_plan(dict(s, seeds=list(range(1, 7))))
    plan, rows = trial(mode="shuffled")
    for r in rows:
        r["wall_ns"] += r["seed"] * 10
    rows[1]["wall_ns"] = 10000
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["status"] == "indistinguishable"
    assert len(pair["control_seed_medians"]) == 12
    assert pair["candidate_seed_medians"][0] == 90
    for r in rows:
        if r["seed"] == 2:
            r["binary"] = sha((1, r["arm"]))
    with pytest.raises(ValueError, match="binary"):
        e.judge(plan, rows)


@pytest.mark.parametrize("changes", [
    dict(boot="other"), dict(sitting="other"), dict(host="other"), dict(driver="other"),
    dict(actual_route="fallback"), dict(alone=False), dict(success=False)])
def test_gap_never_selects_just_the_fast_pairs(changes):
    plan, rows = trial()
    rows[1].update(changes)
    result = e.judge(plan, rows)
    assert result["gaps"] and not result["comparisons"]


@pytest.mark.parametrize("changes", [
    dict(validation=True), dict(validation=0), dict(dirty=True), dict(parity=False),
    dict(wall_ns=0), dict(wall_ns=True), dict(wall_ns=float("nan")), dict(profiled=True),
    dict(committed=59), dict(drained=False), dict(binary=sha("different")),
    dict(link_mode="lld-shuffled"), dict(plan_sha256="wrong"), dict(arm="before")])
def test_invalid_timed_record(changes):
    plan, rows = trial()
    rows[1].update(changes)
    with pytest.raises(ValueError):
        e.judge(plan, rows)


def test_loss_corruption_reordering():
    plan, rows = trial()
    for broken in (rows[:-1], rows[:1] + rows[2:]):
        assert e.judge(plan, broken)["gaps"]
    for broken in (rows + rows[:1], rows[::-1]):
        with pytest.raises(ValueError):
            e.judge(plan, broken)
    plan["jobs"][0]["block"] = 2
    with pytest.raises(ValueError):
        e.judge(plan, [])


def test_arm_cannot_relabel_case_or_drop_holdouts():
    plan, rows = trial(cases=[case(), case(name="second", project="other", split="holdout",
                                          input_sha256=sha("other"))])
    bad = copy.deepcopy(rows)
    bad[0]["case"]["extent"] = [320, 180]
    with pytest.raises(ValueError):
        e.judge(plan, bad)
    assert len(e.judge(plan, rows[:-1])["comparisons"]) == 1
    with pytest.raises(ValueError):
        e.make_plan(spec(cases=[case(), case(name="leak", split="holdout")]))
    with pytest.raises(ValueError):
        e.make_plan(spec(cases=[case(method="bracket")]))


def revision_trial(**kw):
    plan, rows = trial(cases=[case(suite="revision", cache="cold-then-revise")], **kw)
    for row in rows:
        row["first_ns"] = 100 if row["arm"] == "before" else 150
    return plan, rows


def test_revision_speedup_can_cost_more_through_both_files():
    plan, rows = revision_trial()
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["status"] == "faster" and pair["speedup"] == 100/80
    assert pair["first_file"]["difference_range_ns"] == [-50, -50]
    net = pair["two_files"]
    assert net["status"] == "slower"
    assert net["speedup"] == 200/230
    assert net["difference_range_ns"] == [-30, -30]


def test_slow_original_counts_in_first_and_combined_delivery_but_not_the_edit():
    plan, rows = revision_trial(repetitions=3)
    for row in rows:
        if row["arm"] == "after":
            row["first_ns"] = 80
    rows[1]["first_ns"] = 2000
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["two_files"]["speedup"] == 1.25
    candidate, control = pair["candidate_counters"], pair["control_counters"]
    assert candidate["delivery"] == dict(committed=360, elapsed_ns=480, fps=360*1e9/480)
    assert candidate["first_file_delivery"] == dict(committed=360, elapsed_ns=2400, fps=360*1e9/2400)
    assert candidate["two_files_delivery"] == dict(committed=720, elapsed_ns=2880, fps=720*1e9/2880)
    assert control["first_file_delivery"] == dict(committed=360, elapsed_ns=600, fps=360*1e9/600)
    assert control["two_files_delivery"] == dict(committed=720, elapsed_ns=1200, fps=720*1e9/1200)


def test_joint_cost_uses_matched_takes_before_summarizing():
    plan, rows = revision_trial(mode="shuffled", repetitions=1)
    # The slowest edit in rotation 1 is also the cheapest first file.
    for r in rows:
        if r["arm"] == "after":
            r["wall_ns"], r["first_ns"] = [(20, 160), (160, 20)][r["block"] % 2]
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["two_files"]["candidate_seed_medians"] == [180] * 12
    assert pair["two_files"]["speedup"] == 200/180
    plan, rows = revision_trial(repetitions=3)
    costs = iter([(180, 20), (180, 20), (60, 120), (60, 120), (10, 150), (10, 150)])
    for r in rows:
        if r["arm"] == "after":
            r["first_ns"], r["wall_ns"] = next(costs)
    pair, = e.judge(plan, rows)["comparisons"]
    assert pair["two_files"]["candidate_ns"] == 180
    assert pair["two_files"]["difference_range_ns"] == [0, 40]
    assert pair["two_files"]["status"] == "indistinguishable"


def test_revision_cannot_drop_first_file_cost():
    plan, rows = revision_trial()
    del rows[0]["first_ns"]
    with pytest.raises(ValueError, match="first-file"):
        e.judge(plan, rows)
