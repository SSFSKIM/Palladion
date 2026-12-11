"""What `examples/camera_pixels` registers (C3 V10), imported by the pinned Manim's generator and
by the comparison alike: it imports nothing but the standard library.

The scene has COUNT frames at 30 fps. Its registered frames are FRAMES, and at each one the
registered measure (`tests/parity/measure.py`) reads one quantity per colour of COLOURS, with no
window. Frame k of a play of n frames shows progress k/n (the composed set's convention,
`tests/parity/scenes/registry.py`).
"""

COUNT = 180  # rest 15, zoom 45, morph 30, pan 30, follow 45, rest 15
FRAMES = {
    0: "rest",
    37: "mid-zoom",
    60: "at 4x",
    75: "mid-morph",
    105: "mid-pan",
    142: "while following",
    179: "end",
}
COLOURS = ("red", "green", "blue", "white")


def constants() -> dict:
    """The example's module-level constants (its layout and timeline), read from its source,
    which imports Palladion and so cannot be imported under the pinned Manim."""
    import ast
    from pathlib import Path

    tree = ast.parse((Path(__file__).resolve().parents[3] / "examples/camera_pixels/scene.py").read_text())
    out: dict = {}
    for node in tree.body:
        if not (isinstance(node, ast.Assign) and len(node.targets) == 1):
            continue
        target = node.targets[0]
        try:
            value = eval(compile(ast.Expression(node.value), "scene.py", "eval"), {"__builtins__": {}}, dict(out))
        except NameError:
            continue
        if isinstance(target, ast.Name):
            out[target.id] = value
        elif isinstance(target, ast.Tuple) and all(isinstance(e, ast.Name) for e in target.elts):
            out.update(zip((e.id for e in target.elts), value))
    return out
