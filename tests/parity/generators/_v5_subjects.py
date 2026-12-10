"""Subjects the indication goldens share (`v5_indication.py`, `v5_indication_flash.py`):
program steps (`tests/parity/programs.py`) composed for the mechanism, nothing more."""

BLUE, RED = {"color": "#58C4DD"}, {"color": "#FC6255"}

# A square with a fill at half opacity and a coloured stroke: a recolour shows in both.
SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.5, "stroke_width": 6}],
          ["do", "sq", "set_fill", [BLUE]], ["do", "sq", "set_stroke", [RED]],
          ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
# Members on different objects, a filled one among them.
PAIR = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
        ["new", "g", "VGroup", "$a", "$b"]]
DOT = [["new", "d", "Square", {"side_length": 0.4}], ["do", "d", "shift", [[-2.5, 1.5, 0.0]]]]


def rate(name: str) -> list:
    """The step naming rate function `name` as `$<name>`."""
    return [["new", name, f"rate_{name}"]]


def case(name, frames, steps, play_step, watch, add=()):
    """One play of `f`, made by `play_step`, of `frames` frames at 30 fps."""
    return dict(name=name, frames=frames, play="f", watch=list(watch), add=list(add), steps=steps + [play_step])
