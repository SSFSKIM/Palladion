"""Whether something is in sight as an animation begins, asked while the timeline is being planned: `presence.py` says it of
every node once the plan stands, and a replacement has to know it of its target before (`Shapes.beside`)."""

from __future__ import annotations

from palladion.ir.diagnostics import DiagnosticError

from .animation import Animation


class OnStage:
    def __init__(self, compiler):
        self.compiler, self.entries, self.seen = compiler, {}, set()  # node id -> [(item, its edge, on or off)]

    def shows(self, item, node) -> bool:
        """Whether the scene shows `node` as `item` begins, by what the items that began before it put on and take off."""
        self._read(item)
        c, shapes, top = self.compiler, self.compiler.shapes, node
        while top.parent is not None and top.parent is not c.core.root:
            top = top.parent
        on = id(top) in c.present
        for play, edge, put in self.entries.get(id(node), ()):
            if shapes.began(play, item) if edge == "start" else shapes.over(play, item):
                on = put
        return on

    def _read(self, item) -> None:
        c, shapes = self.compiler, self.compiler.shapes
        for it in c.items:
            if it is item:
                return
            if not isinstance(it, Animation) or id(it) in self.seen or not shapes.began(it, item):
                continue
            self.seen.add(id(it))
            swaps, at = c.replacements.of(it), "end" if shapes.beside(it) else "start"
            for edge, put, handles in ((at, False, [source for _, source in swaps]), (at, True, [h for h, _ in swaps]),
                                       ("start", True, lambda: [*it.introduces(), *getattr(it, "_comes_on", tuple)()]),
                                       ("end", True, lambda: [h for h, _ in it.introduces_at_end()]),
                                       ("end", False, lambda: list(it.removes()))):
                try:
                    for h in handles if isinstance(handles, list) else handles():
                        for top in c._nodes_at(it, h):
                            stack = [top]
                            while stack:
                                n = stack.pop()
                                self.entries.setdefault(id(n), []).append((it, edge, put))
                                stack.extend(n.children)
                except (DiagnosticError, NotImplementedError):  # said where the item is asked for it
                    pass
