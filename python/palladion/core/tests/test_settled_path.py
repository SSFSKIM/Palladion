"""Late-bound path geometry has the wire form of an expression path."""

from palladion import expr as X
from palladion.core import Dash, ExprPath, Path, Scene


def test_settling_geometry_preserves_path_identity_trim_and_dash():
    def wire(cls):
        scene = Scene(fps=30)
        pts = [(0., 0.), (X.time(), 1.)]
        line = cls([0, 1], pts if cls is ExprPath else [(0., 0.), (0., 1.)],
                   type_name="link", key="edge", dash=Dash(count=4, ratio=.5))
        scene.add(line)
        line.trim_end = .75
        if cls is Path:
            line.points = tuple(X.lift(c) for p in pts for c in p)
        return scene.to_wire()

    assert wire(Path) == wire(ExprPath)
