"""For every test under `python/palladion/`: the measure provider's slot is emptied for
the test and restored after it, so a factory registered at `import palladion` (the
runner's, which reaches a daemon) is never asked by accident, and a provider a test sets
does not outlive it. A test that needs the import-time factory asks for
`import_time_factory`."""

from __future__ import annotations

import pytest

from palladion.mobject import typeset as _typeset


@pytest.fixture(autouse=True)
def _measure_slot_emptied(request):
    saved = (_typeset._factory, _typeset._provider)
    _typeset._factory, _typeset._provider = None, None
    request.node._import_time_factory = saved[0]
    try:
        yield
    finally:
        _typeset._factory, _typeset._provider = saved


@pytest.fixture
def import_time_factory(request, _measure_slot_emptied):
    """The default factory registered when the session began (None when none was)."""
    return request.node._import_time_factory
