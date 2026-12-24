"""A shot is an authored timeline, not each configuration, pose or edit."""
import json
import os
import tomllib

import pytest


def test_variants_do_not_inflate_project_or_asset_family_coverage():
    from perf.c11 import suite
    data = suite.catalog(["expr_surface", "vertex_form", "camera_pixels", "illustration"])
    assert len(data["shots"]) == 4
    assert data["projects"] == 2
    assert data["by_family"]["math"] == 2
    assert data["by_family"]["illustration"] == 1
    assert data["positions"] == 540+522+180+360
    assert data["missing_families"]
    assert all(not shot["visual_match"] for shot in data["shots"])
    with pytest.raises(ValueError):
        suite.catalog(["illustration", "illustration"])
    with pytest.raises(ValueError):
        suite.catalog(["../../examples"])


def test_a_native_cut_is_one_shot_under_two_names(tmp_path):
    from perf.c11 import suite
    from perf.c11.panel import motion_pair
    for second, name in suite.NATIVE_CUTS.items():
        first, = suite.catalog([name])["shots"]
        other, = suite.catalog([second])["shots"]
        assert other == dict(first, name=second) and motion_pair.reference(other) == motion_pair.reference(first)
        with pytest.raises(ValueError):
            suite.catalog([name, second])
        script = suite.stage(other, tmp_path)
        before = script.read_bytes()
        suite.edit(other, script)
        assert script.read_bytes() != before


def test_stale_input_is_a_gap_without_erasing_other_shots(tmp_path, monkeypatch):
    from perf.c11 import suite
    monkeypatch.setattr(suite, "ROOT", tmp_path)
    for name, script in (("expr_surface", "stale"), ("vertex_form", "set_value(-1.9)")):
        folder = tmp_path / "examples" / name
        folder.mkdir(parents=True)
        (folder / "scene.py").write_text(script)
    result = suite.catalog(["expr_surface", "camera_pixels", "vertex_form"])
    assert set(result["gaps"]) == {"expr_surface", "camera_pixels"}
    assert [s["name"] for s in result["shots"]] == ["vertex_form"]
    assert result["positions"] == 522


def test_one_revision_changes_only_the_private_script(tmp_path):
    from perf.c11 import suite
    shot, = suite.catalog(["foundation_seams"])["shots"]
    path = suite.ROOT / shot["script"]
    before = path.read_bytes()
    dest = suite.stage(shot, tmp_path)
    assert dest.read_bytes() == before and dest.parent != path.parent
    assert (dest.parent / "scene.lock/lock.json").is_file()
    assert (dest.parent.parent / "palladion.json").is_file()
    suite.edit(shot, dest)
    assert path.read_bytes() == before and dest.read_bytes() != before
    with pytest.raises(ValueError):
        suite.edit(shot, dest)


@pytest.mark.parametrize("name,sidecar", [("flask", "input.json"), ("discs", "geometry.json.gz"),
                                           ("classroom", "geometry.json.gz")])
def test_required_data_is_staged_and_binds_both_versions(name, sidecar, tmp_path, monkeypatch):
    from perf.c11 import suite
    shot, = suite.catalog([name])["shots"]
    scene = suite.stage(shot, tmp_path)
    data = scene.with_name(sidecar)
    assert data.read_bytes() == (suite.ROOT / shot["script"]).with_name(sidecar).read_bytes()
    monkeypatch.setattr(suite, "ROOT", tmp_path)
    data.write_bytes(data.read_bytes() + b" ")
    changed, = suite.catalog([name])["shots"]
    for field in ("input_sha256", "edit_sha256"):
        assert changed[field] != shot[field]
    with pytest.raises(ValueError, match="input changed"):
        suite.stage(shot, tmp_path / "stale")
    data.unlink()
    assert name in suite.catalog([name])["gaps"]


def test_reference_shots_enter_delivery_at_their_full_length_in_one_origin():
    from perf.c11 import evidence, revision, suite
    origins = set()
    for path in (suite.ROOT / "perf/c11/library").glob("*/source.json"):
        ref = json.loads(path.read_text())
        plan = revision.spec("mini", path.parent.name, "master-1080p")
        case, = evidence.make_plan(plan)["spec"]["cases"]
        assert case["project"] == ref["project"]
        anchor = path.parent.name in {"unit_circle", "experiment", "discs", "formula"}
        assert case["split"] == ("anchor" if anchor else "development")
        assert not case["project"].startswith("amc10-")
        if anchor:
            for split in ("development", "holdout"):
                with pytest.raises(ValueError, match="anchor"):
                    evidence.make_plan(dict(plan, cases=[dict(case, split=split)]))
        assert (case["frames"], case["rate"]) == (ref["frames"], [ref["fps"], 1])
        key = case["project"], ref["scene"]
        assert key not in origins
        origins.add(key)


def test_integration_checks_the_built_package_not_declared_length():
    from perf.c11 import suite
    if not all(p.is_file() for p in suite.TOOLS):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release binaries")
        pytest.skip("requires the CPU scene builder")
    shot, = suite.catalog(["vertex_form"])["shots"]
    measured = suite.check(shot, edits=True, retention=True)
    def one_gib(r):
        row, = (p for p in r["payloads"] if p["extent"] == [1920, 1080] and p["format"] == "srgb8a")
        return next(b for b in row["budgets"] if b["bytes"] == 2**30)

    late = one_gib(measured["retention"])
    assert late["lru"] == 0 and late["keep_first"] == 129 > late["keep_recent"]
    early = one_gib(measured["early_draw"]["retention"])
    assert early["keep_first"] < early["keep_recent"] == 129
    assert measured["early_draw"]["last"] < 132
    assert measured["first"]["positions"] == 522
    schema = tomllib.loads((suite.ROOT/"cpp/ir/schema/version.toml").read_text())
    assert measured["first"]["schema_version"] == measured["edit"]["schema_version"] == schema["version"]
    assert measured["first"]["nodes"]["Equation"] > 0
    assert measured["first"]["package_hash"] != measured["edit"]["package_hash"]
    assert measured["revision"]["shared_distinct"] == 391
    assert measured["revision"]["new_distinct"] == 96
    with pytest.raises(ValueError, match="timeline"):
        suite.check(dict(shot, frames=521), edits=False)
