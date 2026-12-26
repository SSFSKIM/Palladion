"""Random tests with many times the seeds that the suite runs, as a plugin:

    SEEDS=20 pytest -p palladion.mobject.tests.more_seeds -n 16 python/palladion/timeline python/palladion/mobject

Every test with a `seed` or a `block` goes on past its own numbers until it has that many times as many, and the others
are left out. A number that fails is mended, and kept in the test's own list.
"""

from __future__ import annotations

import os

import pytest

_NAMES = ("seed", "block")


@pytest.hookimpl(tryfirst=True)
def pytest_generate_tests(metafunc) -> None:
    times, marks = int(os.environ.get("SEEDS", 10)), metafunc.definition.own_markers
    for i, mark in enumerate(marks):
        if mark.name == "parametrize" and mark.args[0] in _NAMES:
            its = [*mark.args[1]]
            step = its[1] - its[0]
            more = (n for n in range(its[0], its[0] + step * times * len(its), step) if n not in its)
            marks[i] = pytest.mark.parametrize(mark.args[0], [*its, *more], **mark.kwargs).mark


def pytest_collection_modifyitems(items) -> None:
    items[:] = [x for x in items if any(n in getattr(getattr(x, "callspec", None), "params", ()) for n in _NAMES)]
