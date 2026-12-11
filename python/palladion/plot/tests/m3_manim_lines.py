"""The pinned Manim's lines for V7 M3's registered stability test (criterion 6's golden):
each plane's background lines and its two axis lines, as Manim CE 0.20.1 makes them, printed
as the lines between `GOLDEN BEGIN` and `GOLDEN END` in `cpp/eval/tests/lattice_lines_test.cpp` (hex doubles, Manim's
order). Run under the pinned Manim, not under pytest:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I python/palladion/plot/tests/m3_manim_lines.py

`test_plane_stability.py` checks the block against the SDK's fixed lines (a port of Manim's,
operation for operation) and, for the planes it holds, against `v7_number_plane.json`."""

from __future__ import annotations

# The registration's planes with Manim's arguments (probe/m3-stability-registration-2.md).
PLANES = {
    "A": {},
    "B": {"x_range": [-5, 5, 1], "y_range": [-3, 3, 1]},
    "E": {"x_range": [0, 2.4, 0.3], "y_range": [0, 1, 0.5], "x_length": 6, "y_length": 3},
    "H": {"x_range": [2, 5, 1], "y_range": [-3, -1, 1]},
    "I": {"x_range": [1.5, 5.2, 1], "y_range": [-3, 3, 1]},
}


def main() -> None:
    from manim import NumberPlane

    def ends(m) -> str:
        s, e = m.get_start(), m.get_end()
        return "{" + ", ".join(float(v).hex() for v in (s[0], s[1], e[0], e[1])) + "}"

    for name, kw in PLANES.items():
        p = NumberPlane(**kw)
        lines = ", ".join(ends(m) for m in p.background_lines)
        print(f'    {{"{name}", {ends(p.x_axis)}, {ends(p.y_axis)}, {{{lines}}}}},')


if __name__ == "__main__":
    main()
