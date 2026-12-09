"""For every test under `python/palladion/`: the measure provider's slot is emptied for
the test and restored after it. No runner registers a default factory at `import
palladion` today; the fixture guards against the one a runner will register (which
reaches a daemon, and must never be asked by accident), and against a provider a test
sets outliving it. A test that needs the import-time factory asks for
`import_time_factory`."""

from __future__ import annotations

import pytest

from palladion.mobject import typeset as _typeset

# What importing the SDK registered, read once here, before any test module is collected
# (a test module importing something that registers later cannot pass for it).
_IMPORT_TIME_FACTORY = _typeset._factory


@pytest.fixture(autouse=True)
def _measure_slot_emptied():
    saved = (_typeset._factory, _typeset._provider)
    _typeset._factory, _typeset._provider = None, None
    try:
        yield
    finally:
        _typeset._factory, _typeset._provider = saved


@pytest.fixture
def import_time_factory(_measure_slot_emptied):
    """The default factory importing the SDK registered (None when it registered none)."""
    return _IMPORT_TIME_FACTORY
