"""Sampled functions as expressions (C3 B2): the table's identity and validation, the
graph's tables and their refusal in a bare graph, the constant evaluator at the ends of
the domain, and the one resource builder that a SampledCurve shares."""

from __future__ import annotations

import contextlib
import math
import warnings

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op


def table(values=((0.0,), (1.0,), (4.0,)), lo=0.0, hi=2.0) -> E.SampledTable:
    return E.SampledTable(lo, hi, values)


def test_a_table_is_immutable_and_its_identity_is_its_content() -> None:
    a, b = table(), table([0.0, 1.0, 4.0])  # (n, 1) and (n,) store the same bytes
    assert a == b and hash(a) == hash(b) and a.resource_bytes() == b.resource_bytes()
    assert a != table([0.0, 1.0, 5.0]) and a != table(lo=-1.0)
    x = E.param(0)
    assert E.sampled(a, x) is E.sampled(b, x)  # interning merges equal tables
    with pytest.raises(AttributeError):
        a.dims = 2
    with pytest.raises(ValueError):
        a.values[0, 0] = 1.0
    # Nothing reachable from the table makes what it evaluates differ from what it stores.
    with pytest.raises(ValueError):
        a.values.setflags(write=True)
    src = np.array([0.0, 1.0, 4.0])
    c = table(src)
    src[0] = 9.0
    assert float(E.sampled(c, 0.0)) == 0.0
    d = E.SampledTable(0.0, 1.0, [[0.0, 10.0], [1.0, 11.0], [2.0, 12.0]])
    with warnings.catch_warnings(), contextlib.suppress(AttributeError):  # deprecated in NumPy 2.5
        warnings.simplefilter("ignore", DeprecationWarning)
        d.values.shape = (2, 3)  # reshapes a view, not the table
    assert d.values.shape == (3, 2) and float(E.sampled(d, 0.5)) == 1.0
    folded, near = (E.SampledTable(0.0, 2.0, [0.0, 1.0, 4.0], **kw) for kw in (dict(corners=True), dict(smooth=False)))
    assert len({table(), folded, near}) == 3 and folded == E.lookup(0.0, 2.0, [0.0, 1.0, 4.0])


@pytest.mark.parametrize("make", [
    lambda: E.SampledTable(0.0, 1.0, [1.0]),               # one sample
    lambda: E.SampledTable(1.0, 1.0, [1.0, 2.0]),          # an empty domain
    lambda: E.SampledTable(0.0, math.inf, [1.0, 2.0]),     # an infinite one
    lambda: E.SampledTable(0.0, 1.0, [1.0, math.nan]),     # a sample that is not finite
    lambda: E.SampledTable(0.0, 1.0, np.zeros((2, 0))),    # no component
    lambda: E.SampledTable(-1e308, 1e308, [1.0, 2.0]),     # a width that overflows
    lambda: E.SampledTable(0.0, 1.0, [-1e308, 1e308]),     # neighbours whose difference overflows
])
def test_malformed_tables_are_refused(make) -> None:
    with pytest.raises(ValueError):
        make()


def test_sampled_traces_one_node_per_component() -> None:
    t = E.SampledTable(0.0, 1.0, [[0.0, 1.0], [2.0, 3.0]])
    x = E.time() * 2
    e = E.sampled(t, x, 1)
    assert e.op == Op.Sampled and e.args == (x,) and e.index == 1 and e.owner is t
    assert e.has_time and not e.has_param  # the argument's binding time
    for bad in (2, -1, 0.5, 1.9, True):
        with pytest.raises(ValueError):
            E.sampled(t, x, bad)
    assert E.sampled(t, x, np.int64(1)) is e
    with pytest.raises(TypeError):
        E.sampled(np.zeros(3), x)


def test_the_constant_evaluator_holds_the_ends() -> None:
    t = table()
    up, down = (lambda v: math.nextafter(v, math.inf)), (lambda v: math.nextafter(v, -math.inf))
    assert float(E.sampled(t, 0.0)) == 0.0 and float(E.sampled(t, down(0.0))) == 0.0
    assert float(E.sampled(t, 2.0)) == 4.0 and float(E.sampled(t, up(2.0))) == 4.0
    assert 0.0 <= float(E.sampled(t, up(0.0))) < 1e-15
    assert 4.0 - 1e-14 < float(E.sampled(t, down(2.0))) <= 4.0
    assert float(E.sampled(t, 1.5)) == 2.5 - (3 - 2) / 8  # its slope is 2 in the middle, and 3 at the end, that of the last step
    folded, near = E.lookup(0.0, 2.0, t.values), E.SampledTable(0.0, 2.0, t.values, smooth=False)
    assert float(E.sampled(folded, 1.5)) == 2.5 and [float(E.sampled(near, x)) for x in (1.49, 1.5)] == [1.0, 4.0]
    assert math.isnan(float(E.sampled(t, math.nan)))
    assert math.isnan(float(E.sampled(t, math.inf))) and math.isnan(float(E.sampled(t, -math.inf)))


def test_a_graph_keeps_its_tables_and_a_bare_graph_refuses_them() -> None:
    t1, t2 = table(), table(lo=-1.0)
    x = E.param(0)
    g = E.Graph()
    g.index(E.sampled(t2, x) + E.sampled(t1, x) + E.sampled(t2, x * 2))
    assert g.tables == [t2, t1]
    with pytest.raises(ValueError, match="bare graph"):
        g.to_bytes()
    assert g.to_bytes({t2: 0, t1: 1})


def test_a_sampled_curve_stores_the_bytes_it_stored_before() -> None:
    """The resource bytes of a SampledCurve are what scene.py's inline builder wrote
    before it moved to sampled_function_bytes: no package's resources or hashes move."""
    from palladion.core import SampledCurve
    from palladion.core.scene import _Emitter
    from palladion.ir import schema_fb as fb

    def before(n) -> bytes:  # the emitter's code as it stood
        vals = n.values.reshape(n.values.shape[0], -1)
        return _Emitter._flat_resource(fb.SampledFunctionStart, [
            (fb.SampledFunctionAddDomainMin, n.x_range[0]), (fb.SampledFunctionAddDomainMax, n.x_range[1]),
            (fb.SampledFunctionAddDims, vals.shape[1]), (fb.SampledFunctionAddValues, vals.reshape(-1))],
            fb.SampledFunctionEnd)

    for n in (SampledCurve(lambda x: x * x, (-2.0, 2.0), 81), SampledCurve(lambda x: (x, -x), (0.0, 1.0), 2),
              SampledCurve(math.sin, (0.0, 3.0), 1000)):
        assert E.sampled_function_bytes(n.x_range[0], n.x_range[1], n.values) == before(n)


def test_what_lies_between_the_samples_is_part_of_a_table() -> None:
    given = {"curve": {}, "straight": dict(corners=True), "nearest": dict(smooth=False)}
    for how, kw in given.items():
        t = E.SampledTable(0, 1, [0, 1, 0], **kw)
        assert t.between == how and t.resource_bytes() == E.sampled_function_bytes(0, 1, [0, 1, 0], how)
    assert E.lookup(0, 1, [0, 1, 0]).resource_bytes() == E.sampled_function_bytes(0, 1, [0, 1, 0])  # and as a plotted function's
    with pytest.raises(ValueError, match="say one of the two"):
        E.SampledTable(0, 1, [0, 1, 0], corners=True, smooth=False)


def test_a_table_read_at_many_places_at_once_is_what_it_is_at_each() -> None:
    rng = np.random.default_rng(3)
    for n in (2, 3, 9):
        for kw in ({}, dict(corners=True), dict(smooth=False)):
            t = E.SampledTable(-1.0, 2.0, rng.normal(size=(n, 2)), **kw)
            x = np.r_[rng.uniform(-2, 3, 200), np.linspace(-1, 2, n), math.inf, math.nan]
            np.testing.assert_array_equal(E.sampled_values(t, 1, x), [float(E.sampled(t, v, 1)) for v in x])


@pytest.mark.parametrize(("given", "says"), [
    (((0, 0), (1, 2), np.ones((3, 4))), "P.Field(values, x=(0, 1), y=(0, 2))"),
    ((0, 1, np.ones((3, 4, 2))), "P.Field(values, x=(0, 1), y=(0, 1), z=(0, 1))"),
    (([-1, 0, 2], [1, 5, 3], np.ones((3, 4, 2))), "P.Field(values, x=(-1, 1), y=(0, 5), z=(2, 3))"),
])
def test_a_table_over_a_grid_is_a_field(given, says) -> None:
    import palladion as P

    with pytest.raises(TypeError, match="runs along one axis") as info:
        E.SampledTable(*given)
    said = str(info.value)
    assert f"`{says}`" in said
    if hasattr(P, "Field"):  # the advice itself, once there is one
        names = {"P": P, "values": given[2]}
        field = eval(says, names)  # noqa: S307
        place = said.rsplit("`", 2)[1]
        assert eval(place, {"field": field, "x": .5, "y": .5, "z": .5}) == pytest.approx(1)  # noqa: S307
