"""Two-file payload accounting on closed FFV1 cuts, including unchanged spans and holds."""
from fractions import Fraction

import pytest

from perf.c11 import cut_study as cuts


def test_previous_picture_crosses_a_cut_but_not_a_skipped_part():
    # Cold original has 4 non-holds; edit has 3. Only the last part changes.
    # The edit begins that part on a hold of an unpiped picture: draw it.
    shot = cuts.account("aabbccdd", "aabbbbyy",
                        {4: ("hold", 0), 5: ("hold", 0), 6: ("local", 100), 7: ("hold", 0)},
                        cut=4, layout="rgba8", price=0, startup=0, reset=0)
    frame = 1920*1080*4
    assert shot["cold_readback"] == 4*frame
    assert shot["rewrite_readback"] == 3*frame
    assert shot["cold_pipe"] == shot["rewrite_pipe"] == 8*frame
    assert shot["edit_pipe"] == shot["decode_bytes"] == 4*frame
    assert shot["fresh_readback"] == 2*frame
    assert shot["selected_readback"] == frame + 100*1024
    assert shot["pair_selected_cost"] == 5*frame + 100*1024
    assert shot["output_parts"] == 3
    assert shot["stream_buffer"] == frame
    assert shot["part_buffer"] == 4*frame


def test_a_short_final_part_and_an_unprofitable_old_source():
    kwargs = dict(cut=6, layout="nv12", startup=0, reset=0)
    frame = 1920*1080*3//2
    # The selected tail has one copy and one patch. Reset/launch zero.
    row = cuts.account("abcdefgh", "abcdefgx", {7: ("local", 81)}, price=Fraction(1, 2), **kwargs)
    assert row["decode_bytes"] == row["part_buffer"] == 2*frame
    assert row["pair_selected_cost"] == 9*frame + 81*384
    assert row["output_parts"] == 3
    fresh = cuts.account("abcdefgh", "abcdefgx", {7: ("local", 81)}, price=1, **kwargs)
    assert fresh["part_buffer"] == fresh["stream_buffer"] == fresh["decode_bytes"] == 0
    assert fresh["pair_selected_cost"] == fresh["pair_fresh_cost"] == 10*frame


def test_serial_panel_takes_maximum_buffer_not_sum_and_keeps_layouts_separate():
    rgba, nv12 = (cuts.panel(6, fmt, Fraction(1, 2), 6, 1) for fmt in ("rgba8", "nv12"))
    assert rgba["totals"]["part_buffer"] == 6*1920*1080*4
    assert rgba["totals"]["cold_readback"] == 117_352_800*1024  # independent producer cold accounting
    assert rgba["totals"]["edit_pipe"] == 11_390*1920*1080*4
    assert nv12["totals"]["selected_readback"] == 2_267_074_944  # selected-only pricing replay
    assert rgba["totals"]["pair_selected_cost"]*3 == nv12["totals"]["pair_selected_cost"]*8
    with pytest.raises(ValueError):
        cuts.panel(6, "hevc", 0, 0, 0)
