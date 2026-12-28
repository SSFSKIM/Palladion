"""Height and depth in space, and the same words of a drawing."""

import pytest

import palladion as P


def sides(m):
    return tuple(m.length_over_dim(i) for i in range(3))


def test_a_box_is_as_high_and_as_deep_as_said():
    box = P.Box(1, 2, 3)
    assert (box.get_height(), box.get_depth()) == pytest.approx((3, 2))
    box.height = 6
    assert sides(box) == pytest.approx((2, 4, 6))
    box.set(depth=2).stretch_to_fit_height(5).stretch_to_fit_depth(4)
    assert sides(box) == pytest.approx((1, 4, 5))
    box.set_height(10).set_depth(12)
    assert sides(box) == pytest.approx((3, 12, 15))
    box.rescale_to_fit(2, 1, stretch=True).match_dim_size(P.Box(1, 3, 4), 2, stretch=True)
    assert sides(box) == pytest.approx((3, 2, 4))


def test_up_is_the_scenes_up_even_for_a_flat_mesh_or_a_turned_solid():
    sheet = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 2, 0)], [(0, 1, 2)])
    assert (sheet.height, sheet.depth) == pytest.approx((0, 2))
    ramp = P.ParametricSurface(lambda u, v: (u, 2 * v, 3 * u))
    assert (ramp.height, ramp.depth) == pytest.approx((3, 2))
    tower = P.Cylinder(radius=.5, height=3)
    assert tower.height == pytest.approx(3)
    tower.rotate(P.PI / 2, axis=P.RIGHT)
    assert tower.depth == pytest.approx(3)


def test_a_rope_and_a_tube_stand_in_space():
    for m in (P.Rope((0, 0, 1), (0, 0, 3)), P.Curve3D([(0, 0, 1), (0, 0, 3)], thickness=.01)):
        assert 2 <= m.height < 2.03 and m.depth < .03


def test_copies_measure_the_way_their_members_do():
    rows = P.Rows(place=[(0, 0, 0), (0, 3, 0)])
    solid = P.Copies(P.Group(P.Box(1, 1, 2)), rows)
    flat = P.Copies(P.Rectangle(width=1, height=2), rows)
    assert (solid.height, solid.depth) == pytest.approx((2, 4))
    assert (flat.height, flat.depth) == pytest.approx((5, 0))


def test_a_group_asks_what_it_holds_now():
    inside = P.Group()
    assert inside.height == 0
    group = P.Group(P.Rectangle(height=4), inside)
    assert (group.height, group.depth) == pytest.approx((4, 0))
    box = P.Box(1, 1, 3)
    inside.add(box)
    assert (group.height, group.depth) == pytest.approx((3, 4))
    inside.remove(box)
    assert (group.height, group.depth) == pytest.approx((4, 0))


def test_a_drawing_keeps_its_axes_wherever_it_is_laid():
    card = P.InWorld(P.Rectangle(width=1, height=3)).rotate(P.PI / 2, axis=P.RIGHT)
    assert (card.height, card.depth) == pytest.approx((0, 3))
    assert P.Rectangle(height=2).at_distance(4).height == pytest.approx(2)


def test_each_matches_the_others_own_height_and_depth():
    label, box = P.Rectangle(height=1, width=2), P.Box(2, 3, 4)
    label.match_height(box)
    assert sides(label) == pytest.approx((8, 4, 0))
    box.match_height(label.scale(.5), stretch=True)
    assert sides(box) == pytest.approx((2, 3, 2))
    box.match_depth(label.rotate(P.PI / 2, axis=P.RIGHT), stretch=True)
    assert sides(box) == pytest.approx((2, 2, 2))


def test_a_frame_in_the_picture_still_fits_x_and_y():
    box = P.Box(3, 4, 8)
    assert P.SurroundingRectangle(box, buff=0).height == pytest.approx(4)
    assert P.Circle().surround(box, buffer_factor=1).width == pytest.approx(5)
    assert sides(P.Box().replace(box, stretch=True)) == pytest.approx((3, 4, 1))
    assert P.Square().next_to(box, P.UP, buff=0).get_bottom()[1] == pytest.approx(2)


def test_a_screen_keeps_its_proportions_when_a_solid_joins_it():
    screen = P.ScreenRectangle(aspect_ratio=2, height=4).add(P.Box(1, 1, 8))
    assert screen.aspect_ratio == pytest.approx(2)
    screen.aspect_ratio = 3
    assert screen.width == pytest.approx(12)


def test_a_point_keeps_its_artificial_size_in_the_picture():
    p = P.VectorizedPoint(artificial_width=3, artificial_height=4)
    assert sides(P.Square().replace(p, stretch=True)) == pytest.approx((3, 4, 0))
    assert P.View(p, width=3).height == pytest.approx(4)
    assert P.Circle().surround(p, stretch=True, buffer_factor=1).width == pytest.approx(5)
    assert P.LabeledDot(p, buff=0).width == pytest.approx(5)


def test_become_matches_the_height_not_the_depth():
    s, box = P.Scene(), P.Box(1, 2, 3)
    s.add(box)
    s.play(box.animate.become(P.Box(1, 4, 5), match_height=True))
    assert sides(box) == pytest.approx((.6, 2.4, 3))


def test_the_script_reads_the_size_the_play_left():
    s, box = P.Scene(), P.Box(1, 2, 3)
    s.add(box)
    s.play(box.animate.set(height=6))
    assert sides(box) == pytest.approx((2, 4, 6))
    s.play(box.animate.stretch_to_fit_depth(5))
    assert (box.height, box.depth) == pytest.approx((6, 5))
    box.height = 3
    assert sides(box) == pytest.approx((1, 2.5, 3))
