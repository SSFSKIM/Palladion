"""Which pictures of a film its contact sheet shows, and what is under each."""

from __future__ import annotations

from fractions import Fraction

PAGE = 24  # cells


def frame_at_or_after(frame: int, rate: Fraction) -> str:
    """The shortest decimal of seconds, from two places on, that is inside `frame` and nearer to its
    start than to the next one's: `--at` shows that frame at it, and `until` cuts there."""
    for places in range(2, 12):
        units = -(-frame * 10**places * rate.denominator // rate.numerator)
        if (Fraction(units, 10**places) * rate - frame) * 2 < 1:
            break
    return f"{units // 10**places}.{units % 10**places:0{places}d}"


def label(name: str, frame: int, rate: Fraction) -> str:
    """The time in the scene and its name, which `--at` and `--scene` take. The time first: the
    sheet cuts a caption at about 39 characters."""
    return f"{frame_at_or_after(frame, rate)} s  {name}"


def mixed_label(names: list[str], mix, rate: Fraction) -> str:
    """Under a passage's picture (run.py's `Mix`): the time in each of its two shots, or in the one, and the colour."""
    second = mix.over if isinstance(mix.over, str) else label(names[mix.over[0]], mix.over[1], rate)
    return f"{label(names[mix.shot], mix.frame, rate)} > {second}"


def pages(shots: list[tuple[str, int, int]], rate: Fraction, middles: dict = {}) -> list[list[tuple]]:
    """For each page, `(shot's index, frames, labels)` in order. `shots` are `(scene's name, first,
    end)`: as many pictures of each, from the middles of equal parts of what it shows. `middles` has a passage's own
    picture by the index of the shot before it, -1 for none: `(it, [None], None)` stands there."""
    count = min(6, max(1, PAGE // len(shots)))
    out, room = [[]], PAGE

    def put(cells: int, part: tuple) -> None:
        nonlocal room
        if cells > room:
            out.append([])
            room = PAGE
        out[-1].append(part)
        room -= cells

    for i in range(-1, len(shots)):
        if i >= 0:
            name, first, end = shots[i]
            n = min(count, end - first)
            frames = [first + (2 * k + 1) * (end - first) // (2 * n) for k in range(n)]
            put(count, (i, frames, [label(name, f, rate) for f in frames]))
        if i in middles:
            put(1, (middles[i], [None], None))
    return out
