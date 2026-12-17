"""For every test under `python/palladion/`: the measure provider's slot is emptied for
the test and restored after it, so the factory `import palladion` registers (the runner's
`default_measure_provider`, which reaches a daemon) is never asked by accident, and a
provider a test sets does not outlive it. A test that needs the import-time factory asks for
`import_time_factory`. Under the suite the Python bake ledger's capture defaults on
(`palladion.animation.ledger.self_check`); an explicit PALLADION_SELF_CHECK of 0 or 1 wins, and
the engine's own self-check is untouched."""

from __future__ import annotations

import os

import pytest

from palladion.animation import ledger as _ledger
from palladion.mobject import typeset as _typeset

# The bake's ledger (C3 boundary execution) captures every step only under its switch, off in a
# build; the suite runs it on unless PALLADION_SELF_CHECK says otherwise, for this process alone (the
# engine's own self-check in a child process is left as the environment has it).
if "PALLADION_SELF_CHECK" not in os.environ:
    _ledger.set_self_check(True)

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
