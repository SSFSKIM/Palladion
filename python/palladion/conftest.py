"""For every test under `python/palladion/`: the measure provider's slot is emptied for
the test and restored after it, so the factory `import palladion` registers (the runner's
`default_measure_provider`, which reaches a daemon) is never asked by accident, and a
provider a test sets does not outlive it. A test that needs the import-time factory asks for
`import_time_factory`. And a script that a test began and did not hand over ends with the test, so
the next one's reads are not answered from it; and so does the note that something stands at a
distance, by which a value of what the camera sees is written otherwise; and the current theme, its frame with it,
is what it was: a scene that is given one makes it current."""

from __future__ import annotations

import pytest

from palladion.mobject import plain_reads as _plain_reads, typeset as _typeset, world as _world
from palladion.theme import default as _theme

# What importing the SDK registered, read once here, before any test module is collected
# (a test module importing something that registers later cannot pass for it).
_IMPORT_TIME_FACTORY = _typeset._factory


@pytest.fixture(autouse=True)
def _measure_slot_emptied():
    saved, theme = (_typeset._factory, _typeset._provider), _theme._current
    _typeset._factory, _typeset._provider = None, None
    try:
        yield
    finally:
        _typeset._factory, _typeset._provider = saved
        _plain_reads.HOOK[0] = None
        _world._ANY[0] = False
        _theme._current = theme


@pytest.fixture
def import_time_factory(_measure_slot_emptied):
    """The default factory importing the SDK registered (None when it registered none)."""
    return _IMPORT_TIME_FACTORY
