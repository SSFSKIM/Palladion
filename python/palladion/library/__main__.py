"""The ready ones that come with the engine: persons, creatures, plants and things, by name.

    python3 -m palladion.library                   all of them, and a picture of each on one page
    python3 -m palladion.library old man           those of which this is said; a kind too: person, creature, plant, thing
    python3 -m palladion.library nurse             one of them, and its page: from all round, near, and acting
    python3 -m palladion.library credits fern      the line for the end titles, where its licence asks for one; of film.py, what its text
                                                   names, which is a help and no proof: a script prints P.library.credits() to know

A script writes P.Figure("nurse") or P.Model("fern"); its files are fetched then, once."""

from __future__ import annotations

import ast
import hashlib
import os
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from palladion import library

ACROSS, DOWN = 6, 4  # pictures on a page, which whoever looks at it still sees whole
MADE = 'A new one is made from words: scene.person("name", "who it is ..."), scene.creature(...), scene.thing(...); a stand-in is there at once.'


def main(argv: list[str]) -> int:
    if argv[:1] == ["add"]:
        from .adding import main as adding

        return adding(argv[1:])
    if argv[:1] == ["check"]:
        from .adding import check

        return check(argv[1:])
    if argv[:1] == ["credits"]:
        return _credits(argv[1:])
    if set(argv) & {"-h", "--help"}:
        print(__doc__)
        return 0
    shown = library.newest()
    if len(argv) == 1 and (e := library.entries().get(argv[0])):
        print(_one(e, shown))
        return 0
    if not shown:
        print(f"No ready ones come with the engine yet. {MADE}")
        return 0
    words = " ".join(argv)
    of = [e for e in shown if e["kind"] == words.removesuffix("s")] or library.found(words, shown)
    if not of:
        close = ", ".join(e["name"] for e in library.near(words, shown))
        print(f"None of the {len(shown)} ready ones is said to be {words!r}{f'; near it: {close}' if close else ''}. {MADE}")
        return 0
    for kind, called in library.KINDS.items():
        if rows := [e for e in of if e["kind"] == kind]:
            wide = max(len(_written(e)) for e in rows)
            print(called)
            for e in rows:
                print(f"  {_written(e):{wide}}  {_how_large(e)}, {e['words']}" + (f" ({', '.join(e['can'])})" if e["can"] else ""))
    for page in _pages(of):
        print(f"Their pictures: {page}")
    print(f"One of them from all round, near and acting: {library.LISTS} {of[0]['name']}")
    print(MADE)
    return 0


#: What is asked for by words goes by a name of the author's own, and a text is a text: a name said to these is no ready one's.
_OTHERS = {"person", "creature", "thing", "image", "video", "sound", "music", "Text", "MarkupText", "Tex", "MathTex"}


def _named_in(text: str) -> set[str]:
    """The strings that a script spells out, but for what its calls to `_OTHERS` are given."""
    tree = ast.parse(text)
    theirs = {id(a) for n in ast.walk(tree) if isinstance(n, ast.Call) and getattr(n.func, "attr", getattr(n.func, "id", "")) in _OTHERS for a in n.args}
    return {n.value for n in ast.walk(tree) if isinstance(n, ast.Constant) and isinstance(n.value, str) and id(n) not in theirs}


def _credits(given: list[str]) -> int:
    there, names = library.entries(), []
    for x in given:
        if x.endswith(".py"):
            names += sorted(_named_in(Path(x).read_text()) & there.keys())
            print(f"{x}: by the names that its text spells out. One that code puts together is missed, and a file or a figure of your own by such a name "
                  "is taken for ours; in the script, P.library.credits() goes by what was really taken", file=sys.stderr)
        else:
            names.append(x)
    print(library.credits(*names) if names else "nobody has to be named")
    return 0


def _written(e: dict) -> str:
    return f"P.{'Figure' if e['acts'] else 'Model'}(\"{e['name']}\")"


def _how_large(e: dict) -> str:
    w, d, h = e["size"]
    return f"{h:.3g} m high" if h >= max(w, d) / 2 else f"{max(w, d):.3g} m {'wide' if w >= d else 'long'}"


def _one(e: dict, shown: list[dict]) -> str:
    w, d, h = e["size"]
    better = next((x["name"] for x in library.entries().values() if x.get("better_than") == e["name"]), None)
    still = f", or P.Model(\"{e['name']}\") where it stands still" if e["acts"] and "model.glb" in e["files"] else ""
    rows = [f"{_written(e)}{still}: {e['words']}",
            *([f"There is a better one now: {better}"] if better else []),
            f"{w:.3g} wide, {d:.3g} deep, {h:.3g} high, in metres; {e['triangles']:,} triangles; {library._large(sum(r['bytes'] for r in e['files'].values()))}",
            *([f"It has {', '.join(e['can'])}. print({_written(e)}.words()) says all that its poses may say"] if e["acts"] and e["can"] else []),
            f"Licence: {e['licence']}, from {e['source']}. " + (f"The end titles say: {e['credit']}" if e["credit"] else "Nobody has to be named"),
            *([f"Its limits: {e['limits']}"] if e.get("limits") else []),
            f"Made: {e['made']}"]
    try:
        rows.append(f"Its page: {_laid(e['page'], e['name'] + '.jpg', library.kept(e, e['page'], 'the page'))}")
    except library.NotThere as x:
        rows.append(f"Its page can't be shown: {x}")
    return "\n".join(rows)


def _pages(of: list[dict]) -> list[str]:
    """One picture for each `ACROSS` x `DOWN` of them, with their names, made once."""
    from palladion.figures import draft, sheet

    many, out = ACROSS * DOWN, []
    for part in (of[i:i + many] for i in range(0, len(of), many)):
        name = f"ready-{hashlib.sha256(''.join(e['name'] + e['small']['sha256'] for e in part).encode()).hexdigest()[:12]}.png"
        try:
            at = _home() / name
            if not at.exists():
                with ThreadPoolExecutor(8) as pool:
                    small = list(pool.map(lambda e: draft.read_png(library.kept(e, e["small"], "the picture").read_bytes()), part))
                at.parent.mkdir(parents=True, exist_ok=True)
                new = at.with_name(f".{os.getpid()}.{name}")
                draft.write_png(new, sheet.page(small, [f"{e['name']}\n{_how_large(e)}" for e in part], min(ACROSS, len(part))))
                new.replace(at)
            out.append(str(at))
        except library.NotThere as x:
            out.append(f"can't be shown: {x}")
            break
    return out


def _laid(row: dict, name: str, blob: Path) -> Path:
    """A picture of the store under a name that says what it is, for whoever opens files by their endings."""
    from palladion_materializer.durable import write_atomic

    at = _home() / name
    if not at.exists() or at.stat().st_size != row["bytes"]:
        write_atomic(at, blob.read_bytes())
    return at


def _home() -> Path:
    from palladion_materializer.blobstore.local import default_home

    return default_home() / "library"


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except library.NotThere as x:
        sys.exit(str(x))
