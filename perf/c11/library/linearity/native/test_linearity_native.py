"""The release zoom, room for the question, cancellation and handoff."""
import pytest

from palladion.ir import container, schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline.tests.wiremodel import Model
from palladion.timeline.view import VIEW_TYPE
from perf.c11 import suite


def test_zoom_preserves_fractional_travel_inside_the_84_frame_play():
    from perf.c11.library.linearity.native.scene import build

    with using_measure_provider(FakeStructures()):
        scene = build()
        assert scene.frame_clock == "exact"
        model = Model(scene.to_wire())
    zoom, restore = model.clips(model.types.index(VIEW_TYPE), fb.PropertyId.Scale)
    # Width interpolates from 128/9 to .15 over 83 + 8/19 frames.
    # Stretching that to 84 or easing magnification instead moves the curves.
    for frame, scale in [(536, 2.01379745), (570, 49.95606416), (577, 91.81128945), (578, 94.81481481)]:
        close = model.clip_value(zoom, (frame-494)/84, (1., 1., 1.))
        assert close == pytest.approx((scale, scale, 1.))
    assert model.clip_value(restore, 1., close) == pytest.approx((1., 1., 1.))


@pytest.mark.skipif(not all(p.exists() for p in suite.TOOLS), reason="release tools")
def test_question_holds_until_division_and_box_survives_to_cut():
    shot, = suite.catalog(["linearity_native"])["shots"]
    with suite.private_build(shot) as (root, script, env):
        _, keys = suite._build(shot, script, root/"first", env)
        data = container.read((root/"first/scene.pldn").read_bytes())
        pkg = fb.ScenePackage.GetRootAs(data.ir)
        timing, baked = pkg.Composition().Timing(), pkg.Baked()
        spans = {(timing.Intervals(i).Label() or b"").decode():
                 (baked.Solved(i).Start(), baked.Solved(i).End())
                 for i in range(timing.IntervalsLength())}
        assert {
            "zoom": (494, 578), "tangent": (578, 667), "restore": (974, 1046),
            "approx-g": (1195, 1273), "divide": (1524, 1572), "strike": (1572, 1617),
            "cancel": (1723, 1753), "box": (1789, 1816), "clear": (2131, 2182),
            "circle": (2311, 2368), "handoff": (2368, 2394),
        }.items() <= spans.items()
        for start, end in [(1273, 1524), (1617, 1723), (2182, 2311), (2368, 2394)]:
            assert len(set(keys[start:end])) == 1
        assert keys[2182] == keys[-1] != keys[0]
