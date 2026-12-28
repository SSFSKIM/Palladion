"""Ready ones by name: `P.Figure("nurse")`, `P.Model("fern")`. Persons, creatures, plants and things that come with the engine.

`python3 -m palladion.library` lists them with a picture of each; `credits` gives the lines that a film's end titles owe them.

The list is `entries/`, a file for each, in the repository; their files are not. Those are named by their sha256, fetched from
`SOURCES` when a script first asks for one, and kept in the blob store, where a package's own files are kept. A name means the same
files for good, so that a finished film stays as it is: a better one is another entry, with `better_than` in it, and the list
leaves the older one out. `adding.py` makes an entry."""

from __future__ import annotations

import ast
import difflib
import functools
import json
import os
import re
import sys
from pathlib import Path

#: Where the files are fetched from, tried in this order: addresses or folders that hold each file under its sha256 in hex. The first is
#: a release of this repository that is no version of the engine; a release takes 1000 files, some 170 entries, and then the next is
#: `library-2`, beside it here. `PALLADION_LIBRARY`, an address or a folder too, is asked before them.
SOURCES: tuple[str, ...] = ("https://github.com/SSFSKIM/Palladion/releases/download/library-1",)

ENTRIES = Path(__file__).parent / "entries"
KINDS = {"person": "Persons", "creature": "Creatures", "plant": "Plants", "thing": "Things"}
NAME = re.compile(r"[a-z][a-z0-9]*(-[a-z0-9]+)*")
PATIENCE = 30  # seconds without a byte from a source, after which the next is asked
LISTS = "python3 -m palladion.library"


class NotThere(FileNotFoundError):
    """Why a ready one can't be had, and what to do."""

    def __init__(self, why: str, fix: str):
        super().__init__(why)
        self.why, self.fix = why, fix

    def __str__(self) -> str:
        return f"{self.why}. {self.fix}"


# -- the list ------------------------------------------------------------------------------
@functools.lru_cache(4)
def _read(folder: Path, _when) -> dict[str, dict]:
    return {p.stem: {"name": p.stem, **json.loads(p.read_text())} for p in sorted(folder.glob("*.json"))}


def entries() -> dict[str, dict]:
    """Every entry by its name, the older ones too."""
    return _read(ENTRIES, ENTRIES.stat().st_mtime_ns) if ENTRIES.is_dir() else {}


def newest() -> list[dict]:
    """Those that are shown: none that a better one stands in for."""
    there = entries()
    old = {e.get("better_than") for e in there.values()}
    return [e for kind in KINDS for n, e in there.items() if e["kind"] == kind and n not in old]


def found(words: str, among: list[dict]) -> list[dict]:
    """Those of which every one of some words is said."""
    said = [w for w in re.split(r"[^\w]+", words.casefold()) if w]
    return [e for e in among if all(w in " ".join([e["name"], e["kind"], e["words"], *e["can"]]).casefold() for w in said)]


def near(name: str, among: list[dict]) -> list[dict]:
    """Those whose names are spelled nearly so, then those of which one of its words is said."""
    names = {e["name"]: e for e in among}
    by_name = [names[n] for n in difflib.get_close_matches(name.casefold(), names, 4, .6)]
    words = [w for w in re.split(r"[^a-z0-9]+", name.casefold()) if len(w) > 2 and not w.isdigit()]
    return (by_name + [e for e in among if e not in by_name and any(found(w, [e]) for w in words)])[:4]


def instead(name: str, *, acts: bool) -> str:
    """What an author is told who asked for one that isn't there."""
    fit = [e for e in newest() if (e["acts"] if acts else not _is_figure(e))]
    new = (f'A new one is made from words, and a stand-in is there at once: `P.Figure(scene.person("{name}", "who it is and what it wears", height=1.7))`, an animal by scene.creature(...).'
           if acts else f'A new one is made from words, and a stand-in is there at once: `P.Model(scene.thing("{name}", "what it is", height=.3))`.')
    if not fit:
        return f"None {'that acts' if acts else 'that is a model'} comes with the engine yet. {new}"
    close = "; ".join(f"{e['name']!r}, {e['words']}" for e in near(name, fit))
    return f"{'Nearest to it: ' + close + '.' if close else 'None is like it.'} `{LISTS}` lists all with pictures. {new}"


def _is_figure(e: dict) -> bool:
    """Whether its files are a figure's folder, and no GLB."""
    return "rig.json" in e["files"]


# -- its files -----------------------------------------------------------------------------
def kept(e: dict, row: dict, what: str) -> Path:
    """A file of an entry, from the store, or else from the first source that has it whole."""
    from palladion_materializer.blobstore import BlobStore
    from palladion_materializer.codes import MaterializerError

    store, blob = _store(), "sha256:" + row["sha256"]
    try:
        return store.check(blob, size=row["bytes"])
    except MaterializerError:  # it isn't here, or not whole
        pass
    here, why = f"{what} of the ready one {e['name']!r} ({_large(row['bytes'])}) isn't on this computer", []
    sources = [s for s in (os.environ.get("PALLADION_LIBRARY"), *SOURCES) if s]
    if not sources:
        raise NotThere(f"{here}, and no place is set to fetch it from", f"PALLADION_LIBRARY may name one, an address or a folder that holds the file {row['sha256']}.")
    for source in sources:
        try:
            data = _from(source, row)
            if len(data) != row["bytes"]:
                raise ValueError(f"it broke off after {len(data)} of {row['bytes']} bytes" if len(data) < row["bytes"] else "what lies there is larger")
            BlobStore(store.root).put_bytes(data, expect=blob)
            return store.get(blob)
        except MaterializerError as x:
            why.append(f"{source}: " + ("what lies there is another file" if x.code == "LOCK_BLOB_MISMATCH" else str(x)))
        except (OSError, ValueError) as x:
            why.append(f"{source}: {x}")
    raise NotThere(f"{here}, and could not be fetched, the file {row['sha256']} from {'; from '.join(why)}",
                   "Nothing was kept of it: run this again when the place can be reached. What was fetched once needs no network.")


def _from(source: str, row: dict) -> bytes:
    """What a source has under a digest, up to a byte more than it should be."""
    import http.client
    import time
    import urllib.error
    import urllib.request

    if "://" not in source:
        with open(Path(source).expanduser() / row["sha256"], "rb") as f:
            return f.read(row["bytes"] + 1)
    for last in (False, True):  # a line that drops once is asked again
        data = b""
        try:
            with urllib.request.urlopen(f"{source.rstrip('/')}/{row['sha256']}", timeout=PATIENCE) as f:
                data = f.read(row["bytes"] + 1)
        except urllib.error.HTTPError:  # it answered
            raise
        except (OSError, http.client.HTTPException) as x:
            if last:
                raise OSError(str(getattr(x, "reason", x)) or type(x).__name__) from None
        if last or len(data) >= row["bytes"]:
            return data
        time.sleep(1)


def files_of(e: dict) -> dict[str, Path]:
    """All its files by their names in the entry, fetched where they aren't here."""
    store = _store()
    lacks = [r for r in e["files"].values() if not store.has("sha256:" + r["sha256"])]
    if lacks:
        print(f"palladion: fetching {e['name']!r}, {_large(sum(r['bytes'] for r in lacks))}, once; it is kept", file=sys.stderr, flush=True)
    return {n: kept(e, r, n) for n, r in e["files"].items()}


def _store():
    from palladion.core.invocation import build_scope
    from palladion_materializer.blobstore import BlobStore

    scope = build_scope.get()
    return BlobStore.default(scope.blob_root if scope is not None else None)


def _large(n: float) -> str:
    return f"{n / 1e6:.1f} MB" if n >= 1e5 else f"{n / 1e3:.0f} kB"


# -- what `P.Figure` and `P.Model` take -----------------------------------------------------
class Ready:
    """An entry where `P.Model` takes a thing asked for by words: its GLB, and the files beside it by their paths."""

    scaled = 1.0

    def __init__(self, e: dict):
        self.asset_id, self.entry = e["name"], e

    def _shown(self) -> tuple[bytes, dict[str, Path]]:
        at = files_of(self.entry)
        return at.pop("model.glb").read_bytes(), at


def model(name: str) -> Ready | None:
    """The ready one of that name for `P.Model`; None where there is none."""
    if (e := entries().get(name)) is None:
        return None
    if _is_figure(e):
        raise NotThere("this ready one is a figure that acts", f"Write P.Figure({name!r}); with alive=0 it stands like a statue.")
    return Ready(e)


def figure(name: str):
    """The ready one of that name for `P.Figure`, a `figures.files.Record`; None where there is none."""
    from palladion.figures.files import FigureFile

    if (e := entries().get(name)) is None:
        return None
    if not e["acts"]:
        raise NotThere(f"{name!r} is a {e['kind']} that doesn't act", f"P.Model({name!r}) puts it into the scene.")
    at = files_of(e)
    if _is_figure(e):
        return FigureFile(name, at)
    import tomllib

    from palladion.assets.figures import _made

    card = tomllib.loads(at["card.toml"].read_text()) if "card.toml" in at else {}
    return FigureFile(_made(name, at["model.glb"].read_bytes(), card, 1.0, {}, name))


# -- what a film owes them ------------------------------------------------------------------
#: What is asked for by words goes by a name of the author's own, and a text is a text: a name said to these is no ready one's.
_OTHERS = {"person", "creature", "thing", "image", "video", "Text", "MarkupText", "Tex", "MathTex"}


def credits(*of: str | os.PathLike) -> str:  # noqa: A001
    """The lines for a film's end titles, one for each ready one whose licence asks that somebody is named, as text:

        P.Text(P.library.credits(__file__), font_size=24)

    `of`: scripts, whose text is searched for the names of ready ones, or such names themselves."""
    there, used = entries(), set()
    for x in map(str, of):
        if x in there:
            used.add(x)
        elif x.endswith(".py"):
            used |= _named_in(Path(x).read_text()) & there.keys()
        else:
            raise NotThere(f"credits({x!r}): neither a script nor the name of a ready one", f"`{LISTS}` lists them.")
    return "\n".join(dict.fromkeys(there[n]["credit"] for n in sorted(used) if there[n]["credit"]))


def _named_in(text: str) -> set[str]:
    """The strings that a script spells out, but for what its calls to `_OTHERS` are given."""
    tree = ast.parse(text)
    theirs = {id(a) for n in ast.walk(tree) if isinstance(n, ast.Call) and getattr(n.func, "attr", getattr(n.func, "id", "")) in _OTHERS for a in n.args}
    return {n.value for n in ast.walk(tree) if isinstance(n, ast.Constant) and isinstance(n.value, str) and id(n) not in theirs}


__all__ = ["credits"]
