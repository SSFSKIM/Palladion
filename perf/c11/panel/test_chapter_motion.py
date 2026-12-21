"""Native decoded transitions, keeping chroma and short blocks."""
import os
from pathlib import Path
import subprocess

import pytest


@pytest.mark.skipif(not os.getenv("C11_CHAPTER_MOTION"), reason="opt-in native motion decoder")
def test_native_probe_handles_overlaps_thresholds_and_partial_tile():
    # Three frames: Cr only, then Cb overlapping one Y and touching another tile.
    probe = Path(os.environ["C11_CHAPTER_MOTION"]).resolve(strict=True)
    n = 1920*1080
    a = bytearray([100])*(n*3//2)
    b = a.copy()
    b[-1] -= 16
    c = b.copy()
    c[n] += 16
    c[1921] -= 17
    c[32] += 16
    c[64] -= 15
    raw = a + b + c
    result = subprocess.run([probe, "--raw"], input=raw, capture_output=True, check=True)
    assert result.stdout.splitlines() == [b"0 4 0 1", b"2 5 2 2"]
    assert subprocess.run([probe, "--raw"], input=raw[:-1], capture_output=True).returncode


def test_boundaries_keep_transition_from_the_previous_block():
    from perf.c11.panel.chapter_motion import blocks
    raw = [b"0 0 0 0"]*299 + [b"0 20736 0 21", b"20735 20735 22 22"]
    assert blocks(raw, 302) == [
        [300, 0, 0, 0, 0, 1, 1, 20736, 21],
        [1, 1, 0, 20735, 22, 1, 0, 20735, 22]]
    for bad in [raw[:-1], raw+raw[:1], raw[:-1]+[b"4 3 1 1"], raw[:-1]+[b"1 1 0 1"]]:
        with pytest.raises(ValueError):
            blocks(bad, 302)
