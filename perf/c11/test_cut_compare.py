"""Cross-version reuse is not the edit cost on either version."""
import pytest

from perf.c11 import cut_compare


def test_new_keys_can_hide_a_hold_a_relocation_and_a_repeated_old_picture():
    # C stays put but its key changes. B moves and repeats under
    # two keys. Only N needs content not present in the first film.
    with pytest.raises(ValueError, match="same key"):
        cut_compare.reuse("ab", "AB", "ba", "BB")
    result = cut_compare.reuse("abcdq", "ABCDQ", "zcyxb", "NCCBB")
    assert result == {
        "keys": dict(changed=5, novel_positions=3, novel_distinct=3),
        "pictures": dict(changed=4, novel_positions=1, novel_distinct=1),
        "novel_key_old_picture": 2,
    }
    with pytest.raises(ValueError):
        cut_compare.reuse("ab", "AB", "a", "A")
