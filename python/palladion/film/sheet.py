"""Which pictures of a film its contact sheet shows, and what is under each."""

from __future__ import annotations

from fractions import Fraction

PAGE = 24  # cells
LABEL = 39  # characters a cell's strip has room for


def frame_at_or_after(frame: int, rate: Fraction) -> str:
    """The shortest decimal of seconds, from two places on, that is inside `frame` and nearer to its
    start than to the next one's: `--at` shows that frame at it, and `until` cuts there."""
    for places in range(2, 12):
        units = -(-frame * 10**places * rate.denominator // rate.numerator)
        if (Fraction(units, 10**places) * rate - frame) * 2 < 1:
            break
    return f"{units // 10**places}.{units % 10**places:0{places}d}"


def label(name: str, frame: int, rate: Fraction) -> str:
    """The scene's name and the time in it, which `--scene` and `--at` take."""
    at = f" {frame_at_or_after(frame, rate)} s"
    return name[:LABEL - len(at)] + at


def pages(shots: list[tuple[str, int, int]], rate: Fraction) -> list[list[tuple[int, list[int], list[str]]]]:
    """For each page, `(shot's index, frames, labels)` in order. `shots` are `(scene's name, first,
    end)`: as many pictures of each, from the middles of equal parts of what it shows."""
    count = min(6, max(1, PAGE // len(shots)))
    parts = []
    for i, (name, first, end) in enumerate(shots):
        n = min(count, end - first)
        frames = [first + (2 * k + 1) * (end - first) // (2 * n) for k in range(n)]
        parts.append((i, frames, [label(name, f, rate) for f in frames]))
    return [parts[at:at + PAGE // count] for at in range(0, len(parts), PAGE // count)]
