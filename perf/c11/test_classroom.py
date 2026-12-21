"""Opaque authored geometry, not an extra take of the cube scene."""
import gzip
import json

import pytest

from perf.c11 import evidence, revision, suite


def test_classroom_is_a_distinct_development_origin_with_a_staged_material_edit(tmp_path):
    plan = evidence.make_plan(revision.spec("palladion-l4-spot2", "classroom", "master-1080p", verified=True))
    case = revision._check_plan(plan)
    assert case["family"] == "3d" and case["split"] == "development"
    assert case["frames"] == 300 and case["rate"] == [30, 1]
    selection = suite.catalog(["cube_shell", "expr_surface", "classroom"])
    assert selection["projects"] == selection["asset_families"] == 3
    shot = selection["shots"][-1]
    path = suite.stage(shot, tmp_path)
    assert path.with_name("geometry.json.gz").is_file()
    before = path.read_text()
    suite.edit(shot, path)
    assert before != path.read_text() and before == (suite.ROOT / shot["script"]).read_text()


@pytest.fixture(scope="module")
def packages():
    from perf.c11 import classroom_visibility as visibility
    if not all(p.is_file() for p in suite.TOOLS):
        pytest.skip("needs release CPU tools")
    shot = revision._shot("classroom")
    with suite.private_build(shot) as (root, script, env):
        meshes = json.loads(gzip.decompress(script.with_name("geometry.json.gz").read_bytes()))
        assert len(meshes) == len({m["name"] for m in meshes}) == 79
        assert sum(len(m["indices"]) for m in meshes) == 103832
        yield visibility.build(root, script, env)


def test_material_edit_keeps_the_camera_path_and_changes_the_draw_section(packages):
    import subprocess
    versions = []
    for phase in ("first", "edit"):
        item = packages[phase]
        keys = item["keys"]
        assert item["cpu"]["nodes"]["Surface"] == 79
        assert keys[:31] == keys[:1]*31 and keys[-30:] == keys[-1:]*30
        assert len(set(keys[30:271])) == 241
        raw = subprocess.check_output([suite.IR, "keys", item["package"], "--steps", "8"])
        versions.append([json.loads(line) for line in raw.splitlines()])
    a, b = versions
    assert len(a) == len(b) == 300
    assert all(x["view"] == y["view"] and x["tier1"] != y["tier1"]
               for x, y in zip(a, b, strict=True))


@pytest.fixture(scope="module")
def probe(tmp_path_factory):
    from perf.c11 import classroom_visibility as visibility
    return visibility.compile_probe(tmp_path_factory.mktemp("centers"))


def test_nearest_center_hits_are_two_sided_clipped_and_perspective_correct(probe):
    import numpy as np
    from perf.c11 import classroom_visibility as visibility
    # x/z,y/z are normalized image coordinates. The center hit on the
    # sloping triangle is at 1/(.5/1 + .5/9) = 1.8, not (.5*1+.5*9).
    sloped = [[-1, -1, 1], [1, -1, 1], [0, 9, 9]]
    flat = [[-3, -3, 3], [3, -3, 3], [0, 3, 3]]
    behind = [[-1, -1, -1], [1, -1, -1], [0, 1, -1]]
    for surfaces, expected in (([flat, sloped, behind], 2), ([sloped[::-1], flat], 1)):
        ids = visibility.hit_ids(probe, np.array(surfaces), 5, 5, .1)
        assert ids[2, 2] == expected and ids[0, 0] == 0
    # A vertex behind the near plane must not discard the visible base
    # or let the part before the near plane hide the farther surface.
    crossing = [[-2, -2, 2], [2, -2, 2], [0, 2, 0]]
    ids = visibility.hit_ids(probe, np.array([flat, crossing]), 5, 5, 1.1)
    assert ids[2, 2] == 1 and ids[4, 2] == 2


def test_visibility_measures_occlusion_not_just_projected_area(probe):
    import numpy as np
    from perf.c11 import classroom_visibility as visibility
    near = np.array([[-1, -1, 1], [1, -1, 1], [0, 1, 1]])
    same_projection = np.stack([near, 2*near])
    counts = visibility.sample(probe, same_projection, np.array([0, 1, 2]), 2, 9, .1)
    assert counts["target_alone"] > 0 and counts["target_visible"] == 0
    assert counts["meshes"] == counts["triangles"] == 1
    counts = visibility.sample(probe, same_projection[::-1], np.array([0, 1, 2]), 2, 9, .1)
    assert counts["target_alone"] == counts["target_visible"] > 0


def test_camera_space_uses_view_relative_models_and_retains_the_single_edit(packages, probe):
    import numpy as np
    from perf.c11 import classroom_visibility as visibility
    data, ids, target, near = visibility.project(packages, 0)
    assert data.shape == (103832, 3, 3) and target > 0 and near == pytest.approx(.1)
    assert len(np.unique(ids[1:])) == 79 and ids[0] == 0
    depths = data[ids[1:] == target, :, 2]
    assert 10 < depths.min() < depths.max() < 11
    opening = visibility.sample(probe, data, ids, target, 180, near)
    assert opening["target_alone"] > 0 and opening["target_visible"] == 0
    end, ids, target, near = visibility.project(packages, 270)
    final = end[ids[1:] == target, :, 2]
    assert .8 < final.min() < final.max() < 1.2
    assert visibility.sample(probe, end, ids, target, 180, near)["target_visible"] > 0
