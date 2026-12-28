"""`P.project`: the assets that all scenes of a film share, declared in the one script that `palladion.json` names as `"assets"`.

    # assets.py, with "assets": "assets.py" in palladion.json
    import palladion as P
    P.project.person("nurse", "a night nurse of fifty with tired, kind eyes, in blue scrubs", height=1.68)

    # in any scene
    nurse = P.Figure(P.project["nurse"])

It is made once for the film: its lock directory stands beside that script, and every scene reads it there."""

from __future__ import annotations

import difflib
import hashlib
import importlib.util
import os
import sys
from fractions import Fraction
from pathlib import Path

from palladion.expr import call_site
from palladion.generation.generation import RequestRefused


class Book:
    """What one assets script declares, with a scene's ways of declaring (`GeneratedImage` and `Asset` ask no more of a scene)."""

    def __init__(self, root: Path, project: str, script: Path, digest: str):
        self.root, self.project, self.script, self.digest = root, project, script, digest
        self.generated: list = []
        self._declared: list = []
        self._dir = script.parent
        self.lock_dir = script.with_suffix(".lock")
        self.used: dict[str | None, set[str]] = {}  # by the scene that reads it, the ids that it shows

    @property
    def _pixel_aspect(self) -> Fraction:
        return Fraction(1)  # a scene's frame is none of its business: say aspect= for another

    def _lock_sources(self):
        from palladion.core.invocation import build_scope
        from palladion_materializer.blobstore.local import BlobStore

        scope = build_scope.get()
        return self.lock_dir, BlobStore.default(scope.blob_root if scope is not None else None)

    def _lock_sources_read(self, lock_dir, store) -> None:
        pass

    def _unique(self, asset_id: str) -> None:
        if any(d.asset_id == asset_id for d in self._declared):
            raise RequestRefused("MANIFEST_INVALID", f"asset {asset_id!r} is declared twice in {self.script.name}: give each its own id",
                                 *call_site())

    def _source_for(self, scene, asset, name: str) -> dict:
        """Its asset as an input of a scene's request, which reads this script then, whether or not it shows anything of it."""
        self.used.setdefault(_reader(), set())
        return {"kind": "asset", "id": asset.asset_id, "scope": "project"}

    def _used(self, asset) -> None:
        self.used.setdefault(_reader(), set()).add(asset.asset_id)

    def manifest(self, scene: str) -> dict:
        return {"format": "palladion.requests/1", "project": self.project, "scene": self.script.stem,
                "requests": [d.request for d in self._declared], "declared": {"script": self.digest, "by": scene}}


def _reader() -> str | None:
    """The scene that runs now, by the path that the runner names its things after: one scene of a film's script has its own."""
    from palladion.core.invocation import named, scene_script

    script = scene_script()
    return os.path.realpath(named(script)) if script is not None else None


def _readers() -> set[str | None]:
    """That scene, and the script it is in, whose lines outside of any scene are every scene's."""
    from palladion.core.invocation import scene_script

    return {None, _reader(), scene_script() and os.path.realpath(scene_script())}


class Project:
    """The film's own assets: `P.project["nurse"]` in a scene; in the assets script `person`, `creature`, `thing`, `image`,
    `sound` and `music` declare them, with the arguments of a scene's."""

    def __init__(self):
        self._books: dict[str, Book] = {}
        self._loading: Book | None = None

    # -- in a scene ---------------------------------------------------------------------
    def __getitem__(self, asset_id: str):
        book = self._book(call_site()[0])
        for d in book._declared:
            if d.asset_id == asset_id:
                return d
        there = [d.asset_id for d in book._declared if "for" not in d.request]
        near = difflib.get_close_matches(asset_id, there, 3, .5) or there[:8]
        raise KeyError(f"{book.script.name} declares no {asset_id!r}" + (f"; there is {', '.join(map(repr, near))}" if near else ": it is empty"))

    def _book(self, site: str) -> Book:
        """The assets of the project that the scene belongs to, its script run once."""
        from palladion import files
        from palladion_materializer.codes import PROJECT_MISMATCH, MaterializerError
        from palladion_materializer.formats.project import assets_script, find_project, made_by, project_of_directory

        at = files.beside(site).parent
        found = project_of_directory(at)
        script = assets_script(found.root)
        if script is None:
            raise RequestRefused("PROJECT_NOT_FOUND", f'{found.root / "palladion.json"} names no script of the film\'s assets: add "assets": '
                                 '"assets.py", and declare them there with P.project.person(...), .creature(...), .thing(...)', *call_site())
        if not script.is_file():
            raise RequestRefused("PROJECT_NOT_FOUND", f"{script}, which palladion.json names as the script of the film's assets, isn't there",
                                 *call_site())
        key = os.path.realpath(script)
        source = script.read_bytes()
        # What it declares follows from who makes the film's solids, too
        digest = "sha256:" + hashlib.sha256(source + (f"\n# made_by {who}".encode() if (who := made_by(found.root)) else b"")).hexdigest()
        book = self._books.get(key)
        if book is None or book.digest != digest:
            if find_project(script) != found:  # which refuses a lock directory that was copied from elsewhere, too
                raise MaterializerError(PROJECT_MISMATCH, f"the assets of project {found.id} are declared under another palladion.json", str(script))
            used = book.used if book is not None else {}
            book = self._books[key] = Book(found.root, found.id, script, digest)
            book.used = used
            before, self._loading = self._loading, book
            try:
                _run(script, source)
            except BaseException:
                del self._books[key]
                raise
            finally:
                self._loading = before
        return book

    # -- in the assets script ---------------------------------------------------------------
    def _declares(self) -> Book:
        site = call_site()
        if self._loading is not None:
            return self._loading
        book = self._book(site[0])
        if os.path.realpath(site[0]) != os.path.realpath(book.script):
            raise RequestRefused("MANIFEST_INVALID", f"an asset of the project is declared in {book.script.name}, where every scene finds it; "
                                 "one of this scene alone with scene.person(...), scene.creature(...) or scene.thing(...)", *site)
        return book

    def person(self, asset_id: str, words: str | None = None, **more):
        return self._declared_as("person", asset_id, words, more)

    def creature(self, asset_id: str, words: str | None = None, **more):
        return self._declared_as("creature", asset_id, words, more)

    def thing(self, asset_id: str, words: str | None = None, **more):
        return self._declared_as("thing", asset_id, words, more)

    def image(self, asset_id: str, prompt: str, *, model, **more):
        from palladion.generation.generation import GeneratedImage

        return self._once(asset_id) or GeneratedImage(self._declares(), asset_id, prompt, model=model, **more)

    def sound(self, asset_id: str, words: str, **more):
        """A sound that several scenes play: `scene.sound`'s arguments."""
        from palladion.timeline import Scene

        return self._once(asset_id) or Scene.sound(self._declares(), asset_id, words, **more)

    def music(self, asset_id: str, words, **more):
        """Music for the film, `P.Music(P.project["theme"])`: `scene.music`'s arguments."""
        from palladion.timeline import Scene

        return self._once(asset_id) or Scene.music(self._declares(), asset_id, words, **more)

    def _declared_as(self, kind, asset_id, words, more):
        from .asset import Asset

        return self._once(asset_id) or Asset(self._declares(), kind, asset_id, words, **more)

    def _once(self, asset_id: str):
        """The assets script imported by a scene as well (`from cast import nurse`) gives what it declared the first time."""
        book = self._declares()
        if self._loading is None:
            return next((d for d in book._declared if d.asset_id == asset_id), None)
        return None

    # -- for the scene and the runner -----------------------------------------------------
    def write(self, script: str, to: str) -> None:
        """The manifest of all that the assets script declares, for `palladion-materializer run assets.py`, which builds no scene."""
        from palladion_materializer.codes import MaterializerError
        from palladion_materializer.durable import write_atomic
        from palladion_materializer.formats.manifest import dump_manifest

        try:
            write_atomic(Path(to), dump_manifest(self._book(script).manifest(Path(script).stem)))
        except (RequestRefused, MaterializerError) as e:  # it names the author's line
            raise SystemExit(str(e)) from None

    def shown(self) -> list:
        """The project's assets that this script's scenes show."""
        return [d for b in self._books.values() for d in b._declared if any(d.asset_id in b.used.get(k, ()) for k in _readers())]

    def shown_in(self, script: str | os.PathLike) -> list[tuple[Book, list[str]]]:
        """The assets of the project that a scene's script shows, by the script that declares them; none of one that only its requests
        are made from."""
        keys = {os.path.realpath(script), *_readers()}
        return [(b, sorted(set().union(*(b.used.get(k, ()) for k in keys)))) for b in self._books.values() if keys & b.used.keys()]


def _run(script: Path, source: bytes) -> None:
    """Runs the assets script as a module of its own name, so that a scene which imports it as well gets the same one. What runs is
    the very bytes that its manifest names, never a `.pyc` of an edit before."""
    name = script.stem
    held = sys.modules.get(name)
    if held is not None and os.path.realpath(getattr(held, "__file__", None) or "") != os.path.realpath(script):
        name = f"palladion project assets {script}"
    spec = importlib.util.spec_from_file_location(name, script)
    module = importlib.util.module_from_spec(spec)
    before, sys.modules[name] = sys.modules.get(name), module
    try:
        exec(compile(source, str(script), "exec", dont_inherit=True), module.__dict__)
    except BaseException:
        if before is None:
            sys.modules.pop(name, None)
        else:
            sys.modules[name] = before
        raise


project = Project()
