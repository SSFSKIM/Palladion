"""What a path and its members do the quick way where nothing asks for more (numbers alone, no owner, no class's own
way), against the long way that answers for everything else: the same to the bit, and not taken where it would not be."""

from __future__ import annotations

import itertools

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import meshes, nodes
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup, VMobject, frame, style, values, vmobject
from palladion.mobject.collection import projection
from palladion.mobject.membership import looking, reading
from palladion.theme import colors

from .long_way import long_way

T, Q = X.time(), X.param(0)
SPECIAL = [0.0, -0.0, 1.0, -1.0, 2.5, np.inf, np.nan]
VARYING = [T, T * 2, Q, Q + T, X.const(1.0), X.const(-0.0), X.const(2.0) * 3]


def same(a, b) -> bool:
    """One expression, or one number to the bit (any NaN is any other)."""
    if isinstance(a, X.Expr) or isinstance(b, X.Expr):
        return a is b
    return repr(float(a)) == repr(float(b))


def all_same(a, b) -> bool:
    a, b = np.asarray(a), np.asarray(b)
    return a.shape == b.shape and a.dtype == b.dtype and all(map(same, a.reshape(-1).tolist(), b.reshape(-1).tolist()))


def points_of(rng, n: int, varying: bool) -> np.ndarray:
    pool = SPECIAL + VARYING if varying else SPECIAL
    out = np.empty((n, 3), dtype=object)
    for i in np.ndindex(n, 3):
        out[i] = pool[rng.integers(len(pool))] if rng.random() < .7 else float(rng.normal())
    return out


# -- rows of expressions, a column at a time ----------------------------------------------

def rows_by_the_loop(a, M, c):
    out = np.empty(a.shape, dtype=object)
    for r in range(a.shape[0]):
        row = [values.fold(x) for x in a[r]]
        for i in range(3):
            v = row[i]
            if M is not None:
                v = 0.0
                for j in range(3):
                    v = frame.add(v, frame.mul(M[i, j], row[j]))
            out[r, i] = v if c is None else frame.add(v, c[i])
    return out


@pytest.mark.parametrize("seed", range(20))
def test_mapped_rows_are_each_components_sum_of_products(seed) -> None:
    rng = np.random.default_rng(seed)
    a = points_of(rng, 12, True)
    turned = np.array([[.6, -.8, 0], [.8, .6, 0], [0, 0, 1.0]])
    with np.errstate(all="ignore"):
        for M, c in itertools.product((None, np.eye(3), turned, points_of(rng, 3, True)),
                                      (None, [0.0, -0.0, 2.0], points_of(rng, 1, True)[0])):
            assert all_same(frame.map_rows(a, M, c), rows_by_the_loop(a, M, c))
        for i, c in enumerate((0.0, -1.5, -0.0)):
            moved, want = a.copy(), rows_by_the_loop(a, None, [c if j == i else 0.0 for j in range(3)])[:, i]
            frame.add_column(moved, i, c)
            assert all_same(moved[:, i], want)


# -- a read of a path of numbers alone ----------------------------------------------------

READS = {
    **{f"at {d}": lambda m, d=d: m.get_critical_point(np.array(d, dtype=float)) for d in itertools.product((-1, 0, 1), repeat=3)},
    "width": lambda m: m.width, "height": lambda m: m.height, "depth": lambda m: m.length_over_dim(2),
    "center": lambda m: m.get_center(), "top": lambda m: m.get_top(), "corner": lambda m: m.get_corner(P.UR),
}


def read(m) -> dict:
    return {k: f(m) for k, f in READS.items()}


def the_same_reads(a: dict, b: dict) -> bool:
    return all(type(a[k]) is type(b[k]) and all_same(a[k], b[k]) for k in READS)


def read_the_long_way(monkeypatch, m) -> dict:
    with monkeypatch.context() as patch:
        patch.setattr(VMobject, "_plain_points", lambda self: None)
        return read(m)


@pytest.mark.parametrize("n", [0, 1, 2, 3, 4, 5, 7, 8, 12, 14])
@pytest.mark.parametrize("seed", range(3))
def test_a_plain_paths_box_is_the_long_ways(monkeypatch, n, seed) -> None:
    rng = np.random.default_rng(seed)
    finite = np.array([v for v in SPECIAL if np.isfinite(v)])
    m = VMobject()._set_points(np.where(rng.random((n, 3)) < .5, rng.choice(finite, (n, 3)), rng.normal(size=(n, 3))))
    assert m._plain_points() is not None
    assert the_same_reads(read(m), read_the_long_way(monkeypatch, m))


@pytest.mark.parametrize("change", [
    lambda m: setattr(m.node, "translation", (1.0, 2.0, 0.0)),
    lambda m: setattr(m.node, "scale", (2.0, 1.0, 1.0)),
    lambda m: setattr(m.node, "angle", 1.0),
    lambda m: m.shift(P.RIGHT * T),
    lambda m: m.add(P.Square().shift(5 * P.UP)),
    lambda m: P.InWorld(m).shift(P.RIGHT),
], ids=["moved", "scaled", "turned", "follows", "has a member", "in an owner"])
def test_a_path_with_more_to_it_is_read_the_long_way(monkeypatch, change) -> None:
    m = P.Circle()
    before = read(m)
    kept = change(m)  # an owner lives while it is held  # noqa: F841
    assert m._plain_points() is None
    now = read(m)
    assert the_same_reads(now, read_the_long_way(monkeypatch, m)) and not the_same_reads(now, before)


def test_a_path_is_not_plain_in_a_baked_call(monkeypatch) -> None:
    """The call's own values place it there, whatever its node states."""
    m = P.Circle()
    monkeypatch.setattr(nodes, "_ANY", 1)
    assert m._plain_points() is not None and m._takes_points()
    token = nodes._STEPPING.set(object())
    try:
        assert m._plain_points() is None and not m._takes_points()
    finally:
        nodes._STEPPING.reset(token)


def test_a_class_that_reads_its_own_way_is_asked() -> None:
    class Wide(P.Square):
        def _boundary_groups(self, *args):
            return [(a * 3, off) for a, off in super()._boundary_groups(*args)]

    assert P.Square().get_right()[0] == 1.0 and Wide().get_right()[0] == 3.0


# -- the subpaths ---------------------------------------------------------------------------

def corners(*xy):
    ends = np.array([(*p, 0.0) for p in xy])
    return np.concatenate([[a, a + (b - a) / 3, a + (b - a) * 2 / 3, b] for a, b in itertools.pairwise(ends)])


def broken(at: int, by) -> np.ndarray:
    out = corners((0, 0), (1, 0), (1, 1), (0, 1), (0, 0))
    out[at, :len(by)] += by
    return out


@pytest.mark.parametrize("points", [
    corners((0, 0), (1, 0), (1, 1)), broken(4, (.5,)), broken(12, (0, 1e-9)), broken(8, (0, 1e-3)), broken(8, (0, 0, 1)),
    broken(4, (np.inf,)), broken(4, (np.nan,)), np.where(np.arange(48).reshape(16, 3) // 3 % 4 % 3 == 0, np.inf, 1.0),
    corners((0, 0), (-0.0, 0)), corners((0, 0), (1, 0), (1, 1))[:7], np.zeros((3, 3)),
], ids=["one", "apart", "apart by less than counts", "apart by a little", "apart in depth", "an end at infinity", "no number",
        "all at infinity", "a null curve", "a curve begun", "no curve"])
@pytest.mark.parametrize("breaks", [(), (4,)])
def test_the_subpaths_of_an_unbroken_path_are_found_as_any_others(monkeypatch, points, breaks) -> None:
    breaks = breaks if len(points) > 4 else ()
    with np.errstate(all="ignore"):
        got = vmobject._subpaths(points, breaks, 1e-6)
        verbs, xy = vmobject._lowered(points, lambda: got)
        monkeypatch.setattr(vmobject, "_unbroken", lambda P: False)
        assert got == vmobject._subpaths(points, breaks, 1e-6)
    want = [points[i:i + 1, :2] if j == 0 else points[i + 1:i + 4, :2] for i1, i2 in got
            for j, i in enumerate([i1, *range(i1, i2, 4)])]
    assert list(verbs) == [k for i1, i2 in got for k in [0] + [vmobject.V.CubicTo] * ((i2 - i1) // 4)]
    assert all_same(xy, np.concatenate(want).reshape(-1) if want else np.zeros(0))


def test_a_class_that_joins_its_curves_its_own_way() -> None:
    class Apart(VMobject):
        def consider_points_equals(self, p0, p1):
            return False

    given = corners((0, 0), (1, 0), (1, 1)).astype(object)
    given[0, 0] = T
    assert [len(kind(expression_points=True)._set_points(given).get_subpaths()) for kind in (VMobject, Apart)] == [1, 2]


def test_a_path_keeps_its_verbs_from_another_of_as_many_curves() -> None:
    a, b = P.Square(), P.Square()
    a.node.verbs[0] = 9
    assert b.node.verbs[0] == P.Square().node.verbs[0] == vmobject.V.MoveTo


# -- points of expressions ------------------------------------------------------------------

@pytest.mark.parametrize("seed", range(6))
def test_given_points_come_into_the_paths_frame_as_each_alone(seed) -> None:
    rng = np.random.default_rng(seed)
    m = VMobject(expression_points=True)
    given = points_of(rng, 9, True)
    plain = np.vectorize(lambda v: isinstance(values.fold(v), X.Expr) or bool(np.isfinite(values.fold(v))), otypes=[bool])(given)
    given[~plain] = 3.0
    got = m._local_array(given)
    assert type(got) is values.Vector
    assert all_same(got, np.array([[values.fold(v) for v in m._local(p)] for p in given], dtype=object))
    given[2, 1] = np.nan  # a number no point has: said as it is said of one point
    said = []
    for ask in (lambda: m._local_array(given), lambda: [m._local(p) for p in given]):
        try:
            said.append([[repr(v) for v in p] for p in ask()])
        except Exception as e:
            said.append((type(e), str(e)))
    assert said[0] == said[1]


# -- a node's values, and arrays of them ----------------------------------------------------

class Whole(int):
    pass


@pytest.mark.parametrize("components, values", [
    (1, [1.0, -0.0, np.nan, 2, True, np.float64(2.0), Whole(2), (1.0,), (1,), [1.0], (1.0, 2.0), (), X.const(2.0), T, "1", None, len]),
    (3, [(1.0, -0.0, np.nan), (1, 2.0, 3), (1, True, 0), (Whole(1), 0, 0), (1.0, 2.0), 2.0, (2.0,), [1.0, 2, 3], np.ones(3),
         nodes.Components((1.0, 2.0, 3.0)), nodes.Components((T, 0.0, 0.0)), (T, 1, X.const(2.0)), (10**400, 0, 0), ("a", 0, 0),
         values.point((1, 2, 3)), nodes.FROM_CURRENT]),
])
def test_a_property_takes_a_value_as_coerce_does(components, values) -> None:
    prop = {1: nodes.Group.angle, 3: nodes.Group.scale}[components]

    def way(f):
        try:
            return f()
        except Exception as e:
            return type(e), str(e)

    for v in values:
        node = nodes.Group()

        def give(node=node, v=v):
            prop.__set__(node, v)
            return node.stored(prop.name)

        got, want = way(give), way(lambda v=v: nodes.coerce(v, components, f"Group.{prop.name}"))
        assert type(got) is type(want), v
        assert got is want if want is nodes.FROM_CURRENT else [(type(x), repr(x)) for x in got] == [(type(x), repr(x)) for x in want], v


LISTS = [[(0, 1, 2), (2, 1, 3)], [[0, 1, 2], [2.0, 1, 3]], [0, 1, 2, 2, 1, 3], [0.5, -0.0, 1.0], [(0, 1), (2, 3), (4, 5)], [], [()], [[]],
         [True, False, True], [(0, 1, 2), (1, 2)], [2**63, 0, 1], [2**64, 0, 1], [T, 0, 1], ["a", "b", "c"], [None] * 3, [1j, 0, 0],
         ((0, 1, 2), (2, 1, 3)), np.arange(6).reshape(2, 3), np.arange(3, dtype=np.uint8), 5, [np.arange(3), (1, 2, 3)],
         np.arange(6).astype("m8[s]"), np.arange(6).astype("M8[s]")]


@pytest.mark.filterwarnings("ignore::DeprecationWarning", "ignore::numpy.exceptions.ComplexWarning")
@pytest.mark.parametrize("read", [
    lambda v: meshes.numbers(v, "x", 3, "of three"), lambda v: meshes.triangles(v, 4), lambda v: nodes._array(v, np.float32, "x"),
], ids=["numbers", "triangles", "an array"])
def test_a_list_of_numbers_is_read_as_numpy_reads_it(monkeypatch, read) -> None:
    def way(v):
        try:
            a = read(v)
            return a.dtype, a.shape, a.tobytes(), a.flags.writeable, a.flags.c_contiguous
        except Exception as e:
            return type(e), str(e)

    got = [way(v) for v in LISTS]
    with monkeypatch.context() as patch:
        patch.setattr(meshes, "packed", lambda rows, width: None)
        assert got == [way(v) for v in LISTS]
    assert sum(len(g) > 2 for g in got) >= 3


@pytest.mark.parametrize("value, kept", [
    ([True, True], True), (np.ones(2, dtype=np.uint8), True), (np.ones(2, dtype=np.float16), True), ([], True), (np.ones(2, "m8[s]"), True), ([T, 0.0], False),
    (["a"], False), ([None], False), (np.zeros(2, "M8[s]"), False), (np.zeros(2, "V4"), False)])
def test_a_stored_array_is_of_numbers_and_bools(value, kept) -> None:
    if kept:
        got = nodes._array(value, np.float32, "x")
        assert got.dtype == np.float32 and got.tolist() == [1.0] * len(value)
    else:
        with pytest.raises(TypeError, match="x: a numeric array"):
            nodes._array(value, np.float32, "x")


def test_a_colour_is_live_where_a_part_of_it_is_an_expression() -> None:
    live = colors.color((T, 0.0, 1.0))
    assert [colors._live(v) for v in (live, (T, 0.0, 1.0), [0.0, 1.0, T], np.array([0.0, T, 1.0]))] == [True] * 4
    assert not any(colors._live(v) for v in (P.RED, colors.Color((0.0, 0.0, 1.0)), "RED", "abc", (0.0, 1.0, 0.0), (T, T), T, None, 3))


# -- the paint a path is made with -----------------------------------------------------------

COLORS = [None, P.RED, "#00ff80", "BLUE", (0.1, 0.2, 0.3), [1, 0, 0], T, (T, 0.0, 1.0), X.where(T > 1, P.RED, P.BLUE), [P.RED, P.BLUE], "no colour",
          (300.0, 0, 0), iter([P.RED]), np.array([.1, .2, .3])]
NUMBERS = [None, 0, 0.0, 1, .25, T, X.const(0.0), 2.0, "1", [1.0], (0.5, 0.5)]


def made(cls, how, monkeypatch, quick: bool):
    how = {k: (iter([P.RED]) if hasattr(v, "__next__") else v) for k, v in how.items()}
    with monkeypatch.context() as patch:
        if not quick:
            patch.setattr(style, "_own_setters", lambda cls: True)
        try:
            m = cls(**how)
        except Exception as e:
            return type(e), str(e)
    kept = {k: v for k, v in m.__dict__.items() if "fill" in k or "stroke" in k or k in ("_background", "sheen_direction")}
    return {k: [x if isinstance(x, X.Expr) else (type(x), repr(x)) for x in v] for k, v in m.node.stated_properties().items()}, repr(kept)


@pytest.mark.parametrize("cls", [VMobject, P.Square, P.Dot, P.Line, P.Annulus])
def test_a_path_is_made_with_the_paint_its_setters_give(monkeypatch, cls) -> None:
    ways = [{k: v} for k in ("color", "fill_color", "stroke_color") for v in COLORS]
    ways += [{k: v} for k in ("fill_opacity", "stroke_width", "stroke_opacity") for v in NUMBERS]
    ways += [{"color": a, "fill_color": b, "stroke_color": c, "fill_opacity": d} for (a, b, c), d in
             zip(itertools.product([None, P.RED, "nothing"], repeat=3), itertools.cycle([0, .5, T, "x"]), strict=False)]
    refused = 0
    for how in ways:
        got = made(cls, how, monkeypatch, True)
        assert got == made(cls, how, monkeypatch, False), how
        refused += isinstance(got[0], type)
    assert 5 < refused < len(ways) / 2


@pytest.mark.parametrize("name", style._SETTERS)
def test_a_class_that_sets_its_paint_its_own_way_is_asked(name) -> None:
    asked = []

    def own(self, *args, **kwargs):
        asked.append(name)
        return getattr(VMobject, name)(self, *args, **kwargs)

    type("Own", (P.Square,), {name: own})()
    assert asked or name == "_fills"  # which a shape in the making has nothing to ask of


def test_paint_a_theme_does_not_state_is_left_alone(monkeypatch) -> None:
    def told(m) -> dict:
        m._first_paint(P.RED, None, None, None, None, None)
        return m.node.stated_properties()

    got = told(P.Square())
    monkeypatch.setattr(style, "_own_setters", lambda cls: True)
    assert got == told(P.Square())


def _corners() -> VMobject:
    return VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])


@pytest.mark.parametrize("quick", [True, False])
def test_a_shape_made_a_second_time_is_an_edit_of_what_an_item_has(monkeypatch, quick) -> None:
    """Python lets a script call `__init__` again: the paint it gives is an edit like any other."""
    if not quick:
        monkeypatch.setattr(style, "_own_setters", lambda cls: True)
    m = _corners()
    P.Scene(fps=10).play(P.Create(m))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        m.__init__(color=P.RED)
    assert e.value.file == __file__


def test_a_shape_made_a_second_time_tells_the_item_that_named_it(monkeypatch) -> None:
    def edits() -> list:
        m = _corners()
        fade = P.FadeOut(m)
        m.__init__(color=P.RED)
        assert fade.mobjects[0] is m
        return [(e.method, e.members, e.prop) for e in m._edits]

    got = edits()
    monkeypatch.setattr(style, "_own_setters", lambda cls: True)
    assert got == edits()


def test_each_paths_sheen_is_its_own() -> None:
    a = P.Square()
    a.sheen_direction[0] = 5.0
    assert P.Square().sheen_direction.tolist() == [-1.0, 1.0, 0.0]


# -- where a node's groups are drawn --------------------------------------------------------

@pytest.mark.parametrize("place", [(0.0, -0.0, 0.0), (1.5, 0.0, -2.0), (T, 1.0, 0.0), (T * 2 + 1.5, Q - 3, X.const(2.0))])
def test_groups_are_placed_as_each_alone(place) -> None:
    node = nodes.Group()
    node.translation, node.angle, node.scale = place, .7, (2.0, -1.0, 1.0)
    f, rng = frame.Frame(node), np.random.default_rng(1)
    groups = [(points_of(rng, 4, varying), offs) for varying in (False, True)
              for offs in ((None, None, None), (T, None, None), (None, None, None), (None, None, Q))]
    groups = [(np.where(np.vectorize(lambda v: isinstance(v, X.Expr) or np.isfinite(v), otypes=[bool])(a), a, 1.0), o) for a, o in groups]
    groups = [(a.astype(float) if not any(isinstance(v, X.Expr) for v in a.reshape(-1)) else a, o) for a, o in groups]
    for (a, off), (b, given) in zip(f.map_groups(groups), groups, strict=True):
        want = rows_by_the_loop(b, f.M, None) if b.dtype == object else b @ f.M.T
        for i in range(3):  # the place, and what of the offset the transform brings there
            v = f.t[i]
            for j in range(3):
                if given[j] is not None and f.M[i, j] != 0:
                    v = frame.add(v, f.M[i, j] * given[j])
            e, c = values.split_constant(v)
            assert off[i] is e and all(map(same, a[:, i], [frame.add(x, c) for x in want[:, i]] if c else want[:, i]))


# -- members that join at the end -----------------------------------------------------------

def test_a_members_parents_are_the_groups_that_have_it() -> None:
    rng = np.random.default_rng(5)
    shapes = [VMobject() for _ in range(8)]
    groups = [VGroup() for _ in range(3)]
    lists = [[] for _ in groups]
    for _ in range(600):
        k, some = rng.integers(3), [shapes[i] for i in rng.integers(0, 8, rng.integers(1, 4))]
        g, held = groups[k], lists[k]
        if (what := rng.integers(5)) < 3:
            g.add(*some)
            last = [m for i, m in enumerate(some) if m not in some[i + 1:]]
            lists[k] = [m for m in held if m not in some] + last
        elif what == 3:
            g.remove(*some)
            lists[k] = [m for m in held if m not in some]
        else:
            lists[k] = [m for i, m in enumerate(some) if m not in some[:i]]
            g.submobjects = lists[k]
        for g, held in zip(groups, lists, strict=True):
            assert [id(m) for m in g.submobjects] == [id(m) for m in held]
        for m in shapes:
            assert set(m._parents) == {id(g) for g in groups if any(m is x for x in g.submobjects)}
            assert all(ref() is not None and id(ref()) == key for key, ref in m._parents.items())


def test_a_member_added_to_a_group_that_was_not_its_parent_makes_it_one() -> None:
    a, b, c = VMobject(), VMobject(), VMobject()
    shown = projection(VGroup(a, b), [a, b])
    assert id(shown) not in a._parents
    shown.add(c)
    assert all(id(shown) in m._parents for m in (a, b, c))
    shown = projection(VGroup(a, b), [a, b])
    shown.add(a, c)  # a is there already, and moves to the end
    assert [id(m) for m in shown.submobjects] == [id(b), id(a), id(c)]
    assert all(id(shown) in m._parents for m in (a, b, c))


# -- an edit of a new path alone ----------------------------------------------------------------

EDITS = {
    "shift": lambda m: m.shift(P.RIGHT, .3 * P.UP), "shift by a value": lambda m: m.shift(P.RIGHT * T),
    "scale": lambda m: m.scale(1.7), "turn about a corner": lambda m: m.rotate(.4, about_edge=P.UR),
    "stretch": lambda m: m.stretch(-2, 1, about_point=(1, 2, 0)), "turn by a value": lambda m: m.rotate(T, about_point=P.ORIGIN),
    "warp": lambda m: m.apply_function(lambda p: p + np.sin(p)), "width": lambda m: m.stretch_to_fit_width(.7),
}


@pytest.mark.parametrize("edit", EDITS.values(), ids=EDITS)
@pytest.mark.parametrize("make", [P.Circle, lambda: P.Dot((1, T, 0)), lambda: P.Square().set_z(1), VMobject], ids=range(4))
def test_an_edit_of_a_new_path_is_the_long_ways(monkeypatch, make, edit) -> None:
    def edited():
        m = make()
        try:
            edit(m)
        except Exception as e:  # noqa: BLE001 - both ways say the same
            return m, str(e).replace(hex(id(m)), "")
        return m, None

    got, said = edited()
    monkeypatch.setattr(VMobject, "_is_alone", lambda self: False)
    want, meant = edited()
    assert said == meant and all_same(got._pts, want._pts) and vars(got).keys() == vars(want).keys()
    assert all_same(got.node.points, want.node.points) and np.array_equal(got.node.verbs, want.node.verbs)
    assert all_same(got.node.translation, want.node.translation)


def test_a_path_that_is_not_alone_is_edited_the_long_way() -> None:
    with_member, placed, held, empty = P.Circle().add(P.Dot()), P.Circle(), P.Circle(), VMobject()
    placed.node.translation = (1.0, 0.0, 0.0)
    owner = P.InWorld(held)  # noqa: F841

    class Mine(P.Circle):
        def _shift_own(self, v):
            super()._shift_own(2 * v)

    assert P.Circle()._is_alone() and not any(m._is_alone() for m in (with_member, placed, held, empty, Mine()))
    assert not P.Circle().live._is_alone()


@pytest.mark.parametrize("n", [1, 4, 6, 8])
def test_a_plain_paths_ends_are_the_long_ways(monkeypatch, n) -> None:
    m = VMobject()._set_points(np.random.default_rng(n).normal(size=(n, 3)))
    got = m.get_start(), m.get_end()
    monkeypatch.setattr(VMobject, "_plain_end", lambda self, i: None)
    want = m.get_start(), m.get_end()
    assert all(type(a) is type(b) and a.flags.writeable == b.flags.writeable and all_same(a, b) for a, b in zip(got, want))
    with pytest.raises(Exception, match="get_start for a Mobject with no points"):
        VMobject().get_start()


@pytest.mark.parametrize("size", [dict(), dict(width=3, height=np.float64(.1)), dict(width=0), dict(width=-2.0, height=1 / 3)], ids=str)
@pytest.mark.parametrize("make", [P.Rectangle, P.Ellipse, lambda **k: P.RoundedRectangle(corner_radius=.05, **k)], ids=range(3))
def test_a_shape_sized_at_once_is_its_two_stretches(monkeypatch, make, size) -> None:
    got = make(**size)
    monkeypatch.setattr(VMobject, "_size_at_once", lambda self, *_: False)
    want = make(**size)
    assert got._pts.tobytes() == want._pts.tobytes() and got.node.points.tobytes() == want.node.points.tobytes()
    assert vars(got).keys() == vars(want).keys()


def test_a_shape_sized_with_a_paint_that_goes_with_it_has_it_where_the_stretches_leave_it() -> None:
    def made():
        s = P.Scene()
        s.add(P.Rectangle(width=-3, height=.5, fill_opacity=1, fill_color=P.LinearGradient(P.RED, P.BLUE, direction=P.UR)))
        return s.to_wire()

    quick = made()
    with long_way():
        assert made() == quick


def test_a_class_that_stretches_its_own_way_is_asked() -> None:
    class Mine(P.Rectangle):
        def stretch(self, factor, dim, **kwargs):
            return super().stretch(2 * factor, dim, **kwargs)

    assert Mine(width=3, height=1).width == pytest.approx(6)


def test_a_class_that_reads_its_own_way_is_asked_for_its_size() -> None:
    class Doubled(P.Rectangle):
        def _point_groups(self, anchors):
            return [(2 * a, off) for a, off in super()._point_groups(anchors)]

    assert Doubled(width=4, height=1).width == pytest.approx(4)


def test_a_masked_point_is_read_component_by_component() -> None:
    v = np.ma.array([1.0, 3.0, 2.0], mask=[False, True, False])
    with pytest.warns(UserWarning, match="masked element"):
        assert np.isnan(values.as_point(v)[1])


# -- several reads of one object by one asker -----------------------------------------------

def test_what_one_asker_looks_at_is_worked_out_once_and_not_kept(monkeypatch) -> None:
    asked, of = [], VMobject._placed_groups
    monkeypatch.setattr(VMobject, "_placed_groups", lambda self, anchors: asked.append(self) or of(self, anchors))
    group = VGroup(P.Circle(), P.Square().shift(3 * P.RIGHT))
    with looking():
        assert (group.width, group.height) == (pytest.approx(5), pytest.approx(2)) and len(asked) == 2
        group.add(P.Dot((9, 0, 0)))  # its members change, as an equation's do when a read declares its glyphs
        assert group.get_right()[0] == pytest.approx(9.08)
    group[0].scale(2)
    assert group.height == pytest.approx(4) and reading.groups is None


@pytest.mark.parametrize("edit", [lambda m: m.shift(3 * P.RIGHT), lambda m: setattr(m.node, "translation", (3., 0., 0.))], ids=["handle", "node"])
def test_a_read_that_edits_is_seen_by_the_next_one(edit) -> None:
    class Shy(VGroup):
        def get_critical_point(self, direction):
            if super().get_critical_point(P.ORIGIN)[0] < 3:
                edit(self[0])
            return super().get_critical_point(direction)

    low, _, high = Shy(P.Square()).get_bounding_box()
    assert (low[0], high[0]) == (pytest.approx(2), pytest.approx(4))


def test_a_tip_that_a_class_finds_its_own_way_is_a_tip() -> None:
    class Mine(P.Line):
        def __getattr__(self, name):
            if name == "tip" and "mine" in self.__dict__:
                return self.mine
            return super().__getattr__(name)

    line = Mine()
    assert not line.has_tip()
    line.mine = P.Triangle()
    line.add(line.mine)
    assert line.has_tip() and not line.has_start_tip()


# -- whole films --------------------------------------------------------------------------------

@pytest.mark.parametrize("seed", range(6))
def test_a_film_is_the_same_package_with_every_quick_way_off(seed) -> None:
    """More films than these, and what else the suite builds: `long_way.py`."""
    from palladion.timeline.tests.test_moved_bindings_random import film

    def made():
        return film(seed, owned=bool(seed % 2), turns=seed % 3 == 0)[0].to_wire()

    quick = made()
    with long_way():
        assert P.Square()._plain_points() is None and not P.Square()._is_alone()
        assert made() == quick


# -- numbers among numbers --------------------------------------------------------------------

@pytest.mark.parametrize("kind", [float, np.float64])
def test_a_sum_and_a_product_of_floats_are_the_general_ones(kind) -> None:
    def general(op, a, b):  # what `add` and `mul` say of any other numbers
        if op is frame.add:
            return b if a == 0 else a if b == 0 else a + b
        return 0.0 if a == 0 else b if a == 1 else 0.0 if b == 0 else a if b == 1 else a * b

    with np.errstate(all="ignore"):
        for a, b in itertools.product(SPECIAL, SPECIAL):
            for op in (frame.add, frame.mul):
                assert same(op(kind(a), kind(b)), general(op, a, b))
    assert frame.is_live(1.0, T) and frame.is_live(X.const(1.0) * T) and not frame.is_live(1.0, 2, kind(3.0), X.const(2.0))
