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
