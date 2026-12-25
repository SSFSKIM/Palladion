"""What `scene.camera` says of its lens, its film and the developing: bloom, halation, the grade, grain and exposure, done to
all of the picture (docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md, "The finish in a package, and its words").
Each word is a value of its own that a script sets, animates or lets follow another, as the camera's others are; together they
are one node (`core/finish.py`), which a scene that says none of them doesn't have."""

from __future__ import annotations

from palladion.core.finish import TINTS, WORDS, checked, hue, say
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.theme.colors import color


class Said:
    """What one camera says of the finish."""

    def __init__(self):
        self._of: dict[str, list[ValueTracker]] = {}  # by word, once it is asked for: three for a tint
        self._said: set[str] = set()

    def of(self, word: str) -> list[ValueTracker]:
        got = self._of.get(word)
        if got is None:
            first = WORDS[word]
            got = self._of[word] = [ValueTracker(v) for v in (first if word in TINTS else (first,))]
        return got

    def trackers(self) -> list[ValueTracker]:
        return [t for of in self._of.values() for t in of]

    def value(self, word: str):
        got = tuple(t.value for t in self.of(word))
        return got if word in TINTS else got[0]

    def stated(self, word: str, value) -> list[tuple[ValueTracker, object]]:
        """Each tracker of `word` and what it is given, checked."""
        if word in TINTS:
            given = zip(self.of(word), (0.0, 0.0, 0.0) if value is None else hue(tuple(color(value))), strict=True)
        else:
            v = fold(value)
            given = [(self.of(word)[0], v if is_expr(v) else checked(word, v, "camera."))]
        self._said.add(word)
        return list(given)

    def write(self, core, moves) -> None:
        """Puts what is said into the scene, before it is handed over. `moves`: the camera's, by which a word goes on."""
        moving = {id(t) for m in moves for t in m._ends}

        def of(t):
            base = t.node.base("value")[0]
            return t.value if id(t) in moving or is_expr(base) else base  # a number is one: the engine then knows it never moves

        if self._said:
            say(core, {word: tuple(map(of, self.of(word))) if word in TINTS else of(self.of(word)[0]) for word in self._said})


def word(name: str, doc: str) -> property:
    """The property of a camera for one of them."""
    return property(lambda self: self._finish.value(name), lambda self, v: self.set(**{name: v}), doc=doc)


__all__ = ["Said", "word"]
