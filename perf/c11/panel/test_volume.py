"""Development geometry workload; no daemon, GPU or reference archive."""
from collections import Counter

import numpy as np
import pytest

from palladion.ir import container
from palladion.ir import schema_fb as fb
from perf.c11.panel import volume


def test_authored_matrix_beat_grid_and_final_camera_hold():
    for fps in (30, 60):
        scene = volume.scene(fps=fps)
        wire = container.read(scene.to_wire())
        package = fb.ScenePackage.GetRootAs(wire.ir, 0)
        assert (package.FrameRate().Num(), package.FrameRate().Den()) == (fps, 1)
        assert sum(iv.preferred for iv in scene.timeline.children) == 911 * (fps//30) * scene.frame
        comp = package.Composition()
        kinds = Counter(comp.Nodes(i).KindType() for i in range(comp.NodesLength()))
        assert kinds[fb.NodeKind.Surface] == 6
        assert kinds[fb.NodeKind.Camera] == 1
        assert kinds[fb.NodeKind.Tracker] == 9
    with pytest.raises(ValueError):
        volume.scene(fps=24)  # would put some transitions off the grid


def test_controls_keep_the_rig_and_isolate_camera_and_geometry():
    for mode in ("held", "orbit", "deform", "both"):
        s = volume.scene(mode=mode)
        camera, = (n for n in s.root.children if n.key == "orbit")
        assert getattr(camera.translation[0], "has_time", False) == (mode in ("orbit", "both"))
        tracks = [n for n in s.root.children if n.key == "r0c0"]
        assert len(tracks) == 1
        first = tracks[0].clips("value")[0]
        assert first.end[0] == (1. if mode in ("deform", "both") else 2.)
    with pytest.raises(ValueError):
        volume.scene(mode="missing")


def test_transposed_basis_and_checkpoint_volumes():
    matrices = [np.array(m) for _, m in volume.TARGETS]
    assert [at for at, _ in volume.TARGETS] == [430, 474, 510, 558, 888]
    np.testing.assert_allclose(np.linalg.det(matrices), [1, 2, 4, 6, 6])
    np.testing.assert_allclose(matrices[-1], matrices[-2].T)
    # The rows-to-columns morph is not a rigid rotation.
    assert np.linalg.det((matrices[-1]+matrices[-2])/2) != pytest.approx(6)


def test_motion_record_separates_revisits_from_holds_and_changes():
    def frames(keys):
        return [dict(frame=i, frame_key=k, tier1=k, view="held", overlay="held") for i, k in enumerate(keys)]

    out = volume.profile(frames("aaabbbaa"), 8)
    assert out["frame_key"] == dict(distinct=2, runs=3)
    assert out["view"] == dict(distinct=1, runs=1)
    with pytest.raises(ValueError):
        volume.profile(frames("ab"), 3)
    with pytest.raises(ValueError):
        volume.profile(frames("abc")[::-1], 3)


def test_face_parameterization_closes_the_box_for_sheared_rows_and_columns():
    for matrix in (volume.ROWS, volume.COLUMNS):
        vertices = Counter()
        for face in volume.faces(matrix):
            corners = [tuple(np.round(face(u, v), 9)) for u in (0, 1) for v in (0, 1)]
            assert len(set(corners)) == 4
            vertices.update(corners)
        assert len(vertices) == 8 and set(vertices.values()) == {3}
        np.testing.assert_allclose(np.ptp(list(vertices), axis=0), 1.4*np.sum(matrix, axis=0))
