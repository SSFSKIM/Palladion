"""Test the draw and measurements without the private reference set."""
import numpy as np
import pytest

from perf.c11.panel import sample


def test_chapters_not_variants_or_anchors():
    assert sample.cohort("amc10-u3c01-multiply-or-add") == "holdout"
    assert sample.cohort("linalg-u1c02-elimination") == "development"
    for project in ("calcab-u8c05-disc-method", "calcab-u8c05-disc-method-alt",
                    "ap2-u15c01-blackbody-photoelectric", "precalc-unit-circle-voiceB",
                    "pilot-amc10-u3c01-multiply-or-add", "local-calcab-u3c01-a"):
        assert sample.cohort(project) is None


def test_source_is_not_executed_and_layout_alone_is_not_motion():
    code = b"""
raise RuntimeError("must not import")
class Helper:
    pass
class A(Beat):
    def construct(self):
        eq = MathTex('x').move_to(ORIGIN)
        assert_scene_clear(self, exempt=[self.camera.frame])
        self.play(Write(eq))
        self.wait(3)
        self.play(FadeOut(eq))
class B(Beat):
    def body(self):  # Beat's inherited construct calls body
        eq = MathTex('x').set_color(BLUE)
        frame = self.camera.frame
        self.play(frame.animate.scale(2), eq.animate.shift(UP))
        self.play(TransformMatchingTex(eq, other))
class C(Beat):
    def construct(self):
        self.play(Create(always_redraw(lambda: axes.plot(f))))
        self.move_camera(theta=1)
"""
    a, b, c = sample.scenes("calcab-u1c01-a", code)
    assert a.scene == "A" and a.plays == 2 and a.tags == ("ordinary",)
    assert set(b.tags) == {"camera", "moving_label", "matching"}
    assert set(c.tags) == {"camera", "redraw", "plot"}


def test_draw_separates_series_and_never_reuses_a_chapter():
    pool = [sample.Shot(f"{series}-u1c{i:02}-a", scene, 1, 4, ("camera", "plot"))
            for series in ("amc10", "calcab") for i in range(1, 5) for scene in ("A", "B")]
    slots = ("camera", "plot")
    draw = sample.choose(pool, slots)
    assert draw == sample.choose(pool[::-1], slots)
    assert len({shot.project for _, shot in draw}) == 4
    for series in ("amc10", "calcab"):
        assert [slot for slot, shot in draw if shot.project.startswith(series)] == list(slots)
    with pytest.raises(ValueError, match="plot"):
        sample.choose(pool[:2] + pool[8:], slots)


def test_motion_counts_adjacent_samples_not_changed_pixels_or_uint8_wrap():
    # First interval: only sub-threshold noise. Second: one darkening cell.
    # Third: exactly 1% of the area changes, in the opposite direction.
    y = np.full((4, 20, 20), 220, dtype=np.uint8)
    y[1:] -= 1
    y[2:, 0, 0] -= 16
    y[3, 0, :4] += 16
    assert sample.changes(y) == {"quiet": 1, "local": 1, "broad": 1}


def test_pool_requires_a_matching_scene_movie_and_rejects_duplicate_chapters(tmp_path):
    project = "amc10-u3c01-multiply-or-add"
    source = tmp_path / project / "source"
    movie_dir = source / "media/videos/scenes/1080p30"
    movie_dir.mkdir(parents=True)
    (source / "scenes.py").write_text(
        "class A(Beat):\n    def construct(self): pass\n"
        "class B(Beat):\n    def construct(self): self.play(Create(dot))\n"
    )
    (movie_dir / "B.mp4").touch()
    (movie_dir / "Unmatched.mp4").touch()
    (tmp_path / "index.json").write_text('[{"id": "' + project + '"}]')
    pool = sample.inventory(tmp_path)
    assert [s.scene for s in pool] == ["B"]
    (tmp_path / "index.json").write_text(
        '[{"id": "' + project + '"}, {"id": "' + project + '-v2"}]'
    )
    with pytest.raises(ValueError, match="duplicate"):
        sample.inventory(tmp_path)
