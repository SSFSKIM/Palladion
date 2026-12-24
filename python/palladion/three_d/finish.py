"""What `scene.camera` says of its lens, its film and the developing: bloom, halation, the grade, grain and exposure, done to
all of the picture (docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md, "The finish in a package, and its words").
Each word is a value of its own that a script sets, animates or lets follow another, as the camera's others are; together they
are one node (`core/finish.py`), which a scene that says none of them doesn't have."""

from __future__ import annotations

from palladion.core.finish import TINTS, WORDS, checked, finish_of, hue
from palladion.theme.colors import color
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr


class Said:
    """What one camera says of the finish."""

    def __init__(self):
        self.trackers: dict[str, list[ValueTracker]] = {}  # by word, once it is asked for: three for a colour
        self.words: set[str] = set()  # those that are said

    def of(self, word: str) -> list[ValueTracker]:
        got = self.trackers.get(word)
        if got is None:
            first = WORDS[word]
            got = self.trackers[word] = [ValueTracker(v) for v in (first if word in TINTS else (first,))]
        return got

    def value(self, word: str):
        """What it is, for a script that reads it: of a tint, what it adds."""
        got = tuple(t.value for t in self.of(word))
        return got if word in TINTS else got[0]

    def stated(self, word: str, value) -> list[tuple[ValueTracker, object]]:
        """Each tracker of `word` and what it is given, checked."""
        self.words.add(word)
        if word in TINTS:
            return list(zip(self.of(word), (0.0, 0.0, 0.0) if value is None else hue(color(value)), strict=True))
        v = fold(value)
        return [(self.of(word)[0], v if is_expr(v) else checked(word, v, "camera."))]

    def write(self, core, moves) -> None:
        """Puts what is said into the scene, before it is handed over. `moves`: the camera's, by which a word goes on."""
        if not self.words:
            return
        moving = {id(t) for m in moves for t in m._ends}

        def of(t):
            base = t.node.base("value")[0]
            return t.value if id(t) in moving or is_expr(base) else base

        finish_of(core, make=True).say({
            word: tuple(map(of, self.of(word))) if word in TINTS else of(self.of(word)[0]) for word in sorted(self.words)})


def words_doc(word: str, doc: str) -> property:
    """The property of a camera for `word`."""
    return property(lambda self: self._finish.value(word), lambda self, v: self.set(**{word: v}), doc=doc)


__all__ = ["Said", "words_doc"]
