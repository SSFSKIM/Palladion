"""What `scene.camera` says of its lens, its film and the developing: bloom, halation, the grade, grain and exposure, done to
all of the picture (docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md, "The finish in a package, and its words").
Each word is a value of its own that a script sets, animates or lets follow another, as the camera's others are; together they
are one node (`core/finish.py`), which a scene that says none of them doesn't have."""

from __future__ import annotations

from palladion.core import finish, lighting
from palladion.core.finish import TINTS, WORDS, checked, hue, say
from palladion.core.nodes import Node
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.theme.colors import color


class Said:
    """What one camera says of the finish."""

    def __init__(self):
        self._of: dict[str, list[ValueTracker]] = {}  # by word, once it is asked for: three for a tint
        self._said: set[str] = set()
        self._own: set[str] = set()  # of these, what a line outside a play said
        self._named_words: set[str] = set()  # of these, what a finish said by its name and no line since
        self.name: str | None = None
        self._named = False

    def of(self, word: str) -> list[ValueTracker]:
        got = self._of.get(word)
        if got is None:
            first = WORDS[word]
            got = self._of[word] = [ValueTracker(v) for v in (first if word in TINTS else (first,))]
        return got

    def opened(self, values: dict, played: bool = False) -> dict:
        """What `camera.set(**values)` says, or a play of it, a `finish` in it as the words that it is.

        A word of the author's own goes before a finish that is named, whichever of the two lines stands first, for both
        say how the picture is. A play goes from what was to what it says: there a finish that is named takes each word that
        it names, and None all but the exposure. What neither names stays, but for what an earlier name had said."""
        words = {}
        if "finish" in values:
            values = dict(values)
            words = finish.of_name(name := values.pop("finish"), "camera.")
            self.name, self._named = name, True
            if name is None:
                words = {w: v for w, v in words.items() if w in self._said and w != "exposure"}
            if not played:
                words = {w: v for w, v in words.items() if w not in self._said or w in self._named_words}
            rest = finish.of_name(None, "")
            words = {**{w: rest[w] for w in self._named_words}, **words}
        self._named_words = (self._named_words | words.keys()) - values.keys()
        values = {**words, **values}
        if not played:
            self._own.update(w for w in values if w in WORDS)
        return values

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

    def _none(self, moving: set[int]) -> bool:
        """Whether all that is said is what a picture without a finish has, and stays so: `bloom = 0`, `finish = None`."""
        return not any(id(t) in moving for t in self.trackers()) and all(
            t.node.base("value")[0] == v for word, of in self._of.items() for t, v in zip(of, WORDS[word] if word in TINTS else (WORDS[word],), strict=True))

    def write(self, core, moves) -> None:
        """Puts what is said into the scene as it is handed over. `moves`: the camera's, by which a word goes on."""
        moving = {id(t) for m in moves for t in m._ends}
        for w in (self._said - self._own) & core.lit_finish.keys():  # a play moves it, from what the scene has of itself
            self.of(w)[0].node.value = core.lit_finish[w], 0.0

        def of(t):
            base = t.node.base("value")[0]
            return t.value if id(t) in moving or is_expr(base) else base  # a number is one: the engine then knows it never moves

        if self._said and (core.film_finish or core.lit_finish or not self._none(moving)):
            say(core, {word: tuple(map(of, self.of(word))) if word in TINTS else of(self.of(word)[0]) for word in self._said})


def hand_over(scene, camera) -> None:
    """Writes the finish of `scene` once all of its things are in its tree: what `camera`, None where the script has asked for
    none, and the film say, over what a picture of lit things has of itself."""
    core, said = scene.core, None if camera is None else camera._finish
    core.lit_finish = {}
    order = lighting.preorder(core.root)
    # With what a play brings, of a wire for one frame what later ones do (`timeline/later.py`): the whole film has it.
    for h in (*scene._timeline_handles(), *scene.__dict__.get("_left_out", ())):
        if isinstance(node := getattr(h, "node", None), Node) and not any(n is node for n, _ in order):
            order += [(n, parent + len(order) if parent >= 0 else parent) for n, parent in lighting.preorder(node)]
    core.clean = lighting.clean_mathematics(order)
    if finish.OF_A_LIT_SCENE and not (said and said._named) and not core.effects:  # who has effects of his own on the whole picture finishes it himself
        if core.default_camera is not None and (posed := core.default_camera(order)) is not None:
            order.append((posed, 0))
        eye = camera.node if camera is not None and any(n is camera.node for n, _ in order) else None
        if lighting.is_a_picture(order, eye, core.frame_size):
            core.lit_finish = dict(finish.of_name(finish.OF_A_LIT_SCENE, ""))
            if lighting.on_a_pale_page(order, core.background, eye, core.frame_size):  # there darker corners look like dirt
                core.lit_finish.pop("vignette", None)
    if said:
        said.write(core, camera._own_moves())
    if core.lit_finish and core.finish is None or core.film_finish:
        say(core, core.own_finish)
    if core.finish is not None:  # in one place, however often the scene is written
        core.root.children.remove(core.finish)
        core.root.children.insert(0, core.finish)


def word(name: str, doc: str) -> property:
    """The property of a camera for one of them."""
    return property(lambda self: self._finish.value(name), lambda self, v: self.set(**{name: v}), doc=doc)


__all__ = ["Said", "hand_over", "word"]
