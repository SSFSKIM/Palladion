"""The offline extract preserves joins, clip identity and unfavorable K4 windows."""
import hashlib
import json

import pytest

from perf.c11 import revision_archive as archive
from perf.c11.test_cube_transfer import sitting


def test_offline_join_keeps_temporal_edges_and_failed_windows(tmp_path):
    from fractions import Fraction
    from perf.c11 import paired_clip, suite
    if not (suite.BIN/"pld-compare").exists():
        pytest.skip("needs release pld-compare with --quality-detail")
    a, b = tmp_path/"a", tmp_path/"b"
    # Record different residuals on both sides of position 2. A last-wins
    # merge at position 2 would replace its incoming delta with null.
    a.write_bytes(bytes(5*12))
    b.write_bytes(bytes(2*12) + bytes([255]) + bytes(3*12-1))
    folder = tmp_path/"windows"
    record = paired_clip.compare(a, b, [4, 2], [60, 1], [Fraction(i, 60) for i in range(5)],
                                 [1, 2, 3, 4], folder, budget=3*12)
    record["clip"] = dict(committed=5)
    frames = archive.frames(folder, record)
    assert len(frames) == 5 and record["all_windows_pass"] is False
    assert [f["nv12_sha256"] for f in frames] == record["pictures"]
    with pytest.raises(ValueError, match="picture"):
        archive.frames(folder, dict(record, pictures=record["pictures"][:-1]))
    with pytest.raises(ValueError, match="hold"):
        archive.frames(folder, dict(record, pictures=[record["pictures"][0]] * 5))
    legacy = dict(record)
    del legacy["pictures"]
    assert all("nv12_sha256" not in f for f in archive.frames(folder, legacy))
    assert [f["quality"]["residual_delta_rms"][0] > 0 for f in frames[1:]] == [False, True, True, False]
    with pytest.raises(ValueError, match="verdict"):
        archive.frames(folder, dict(record, all_windows_pass=True))
    with pytest.raises(ValueError, match="incomplete"):
        archive.frames(folder, dict(record, windows=record["windows"][:1]))
    second = folder/"2.json"
    data = json.loads(second.read_bytes())
    data["frames"][0]["quality"]["peak_sample"][0] += 1
    second.write_text(json.dumps(data))
    with pytest.raises(ValueError, match="digest"):
        archive.frames(folder, record)
    record["windows"][1]["sha256"] = hashlib.sha256(second.read_bytes()).hexdigest()
    with pytest.raises(ValueError, match="overlap"):
        archive.frames(folder, record)


def test_do_not_attach_quality_to_a_different_edit_or_sitting():
    plan, rows = sitting(2160)
    first = rows[0]
    pair = {k: first[k] for k in ("host", "device", "driver", "boot", "commit", "binary", "parity_ref",
                                   "plan_sha256", "index")}
    pair.update(hold=first["validated_run"], validation_level="on",
                first=dict(clip=first["files"][0]), edit=dict(clip=first["files"][1]))
    for r in rows:
        for f in r["files"]:
            f["file_bytes"] = 456
    archive.match(plan, rows, pair)
    for field in ("boot", "hold", "plan_sha256", "parity_ref", "validation_level"):
        with pytest.raises(ValueError):
            archive.match(plan, rows, dict(pair, **{field: "different"}))
    for field in ("package_hash", "decoded_sha256", "keys_sha256", "rate", "extent", "preset_key"):
        with pytest.raises(ValueError):
            archive.match(plan, rows, dict(pair, edit=dict(clip=dict(first["files"][1], **{field: "other"}))))
    rows[-1]["files"][1]["keys_sha256"] = "0"*64
    with pytest.raises(ValueError):
        archive.match(plan, rows, pair)


def test_direct_plus_seeded_controls_are_archivable_not_a_two_arm_size_screen():
    from copy import deepcopy
    from perf.c11 import evidence, screen
    old, examples = sitting(1080)
    plan = evidence.make_plan(dict(old["spec"], arms=["redraw", "seed-redraw", "seed-read"],
                                   extra_pairs=[["seed-redraw", "seed-read"]]))
    rows = []
    for job in plan["jobs"]:
        arm = job["arm"]
        row = dict(deepcopy(examples[0]), **job, plan_sha256=evidence.digest(plan), actual_route=arm)
        if job["index"]:
            del row["verified_original"]
        if arm != "redraw":
            row["files"][0] = deepcopy(examples[1]["files"][0])
        if arm == "seed-read":
            row["files"][1].update(cache=True, sources={"cached": 121, "reused": 59})
        rows.append(row)
    first = rows[0]
    pair = {k: first[k] for k in ("host", "device", "driver", "boot", "commit", "binary", "parity_ref",
                                   "plan_sha256", "index")}
    pair.update(hold=first["validated_run"], validation_level="on",
                first=dict(clip=first["files"][0]), edit=dict(clip=first["files"][1]))
    assert archive.match(plan, rows, pair) == evidence.digest(rows)
    with pytest.raises(ValueError):
        screen._size_point((plan, rows), 1080)
    with pytest.raises(ValueError):
        archive.match(plan, rows[:-1], pair)
    rows[2]["files"][1] = first["files"][1]  # valid redraw, not a read
    with pytest.raises(ValueError, match="policy"):
        archive.match(plan, rows, pair)
