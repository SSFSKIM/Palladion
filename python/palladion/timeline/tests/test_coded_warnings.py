"""A coded warning rebuilt from its args (`type(w)(*w.args)`, as pytest-xdist carries a
worker's warning to the controller, and as pickling does) prints its code once."""

import pickle

import pytest

from palladion.generation.generation import GenerationWarning
from palladion.mobject.edits import BaseEditWarning
from palladion.mobject.plain_reads import PlainReadWarning
from palladion.timeline.clock_fallback import FrameClockWarning
from palladion.timeline.scene import ScriptDroppedWarning

CASES = [
    (ScriptDroppedWarning("the script's reads answer the bases"), "SCENE_SCRIPT_DROPPED: "),
    (FrameClockWarning("built on the exact clock"), "FRAME_CLOCK_FALLBACK: "),
    (BaseEditWarning("an edit after an item"), "BASE_EDIT_AFTER_ITEM: "),
    (PlainReadWarning("PLAIN_READ_IS_BASE", "a read of the base"), "PLAIN_READ_IS_BASE: "),
    (GenerationWarning("DRAFT_ASSET_BOUND", "clip-1", "a draft is bound"), "DRAFT_ASSET_BOUND: clip-1: "),
]


@pytest.mark.parametrize("w,prefix", CASES, ids=[type(w).__name__ for w, _ in CASES])
def test_a_coded_warning_rebuilt_from_its_args_names_its_code_once(w, prefix):
    for again in (type(w)(*w.args), pickle.loads(pickle.dumps(w))):
        assert str(again) == str(w)
        assert str(again).startswith(prefix) and not str(again)[len(prefix):].startswith(prefix)
        assert (again.code, again.text) == (w.code, w.text)
