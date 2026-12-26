"""`Asset`: a thing asked for by words, its steps, and what stands for it until it is there."""

from __future__ import annotations

import os
from collections.abc import Mapping
from dataclasses import replace
from pathlib import Path

from palladion.expr import call_site
from palladion.generation.generation import RequestRefused, _encodable, _Generated, _status
from palladion.generation.lock import Malformed, read_lock_entry, relpath

from . import chains

_SIDES = {"width": 0, "depth": 1, "height": 2}


class Step(_Generated):
    """One request of a thing's chain; what a scene shows is the thing."""

    def __init__(self, owner, request: dict, site: tuple[str, int]):
        self.scene, self.request, self.asset_id, self.declared_at = owner, request, request["id"], site
        lock_dir, store = owner._lock_sources()
        entry, self.malformed = read_lock_entry(owner, self.asset_id, lock_dir)
        if self.malformed is not None:
            self.status, self.entry = Malformed(self.malformed), None
            return
        self.status = _status(request, entry, lock_dir, store)
        self.entry = entry if self.status.bound else None

    def __repr__(self) -> str:
        return f"{type(self).__name__}({self.asset_id!r}, {self.status.status})"


class Asset(Step):
    """A person, a creature or a thing of a film: `kettle = scene.thing("kettle", "an old cream enamel kettle", width=.24)`.

    `P.Model(kettle)` puts it into a scene, and a person as `P.Figure(nurse)` acts. Before it is there, a stand-in has the
    room, the origin and the names of parts that were stated, so a scene is written and timed before anything is made, and
    nothing in it moves when the thing arrives. `print(kettle.asked())` says how far it is and what to do next.

    `bound`: whether it is there. `size`: width, depth and height as stated, in metres."""

    def __init__(self, owner, kind: str, asset_id: str, words: str | None, *, height=None, width=None, depth=None, size=None,
                 origin="ground", parts=(), like=(), picture=None, mesh=None, style=None, stands=None, takes=4, triangles=60_000,
                 pictures=2048, seed=None, tier="draft"):
        site = call_site()
        self._site = site
        if words is None and picture is None and mesh is None:
            self._refuse(asset_id, "say what it is, or give picture= or mesh=")
        sides = {k: v for k, v in (("height", height), ("width", width), ("depth", depth)) if v is not None}
        if len(sides) != 1:
            self._refuse(asset_id, "one of height=, width= and depth=, in metres: what it is scaled to; size=(width, depth, height) "
                                   "says the room it takes besides")
        (side, long), = sides.items()
        extent = _room(kind, _SIDES[side], float(long), size)
        limits = {"triangles": triangles, "picture": pictures}
        form = {"extent": [chains.number(v) for v in extent], "exact": "xyz"[_SIDES[side]], "origin": origin, "front": "-y",
                "parts": _parts(parts, asset_id), "limits": limits}
        if kind == "person":
            form["card"] = "person"
        like = [self._given(owner, s, "like") for s in ([like] if isinstance(like, (str, os.PathLike, _Generated)) else like)]
        given = {"picture": self._given(owner, picture, "picture"), "mesh": self._given(owner, mesh, "mesh")}
        stands = dict(chains.STANDS[kind] if mesh is None and stands is None else stands or {})
        said = {"kind": kind, "words": words, "style": style, "like": like, "seed": seed, **given}
        whole = {**said, side: chains.number(long), "size": None if size is None else [chains.number(v) for v in size],
                 "origin": origin, "parts": form["parts"], "limits": limits, "stands": stands}

        def asked(step: str) -> dict:
            from palladion_materializer.formats.jsonio import canonical_bytes
            from palladion_materializer.formats.manifest import sha256_id

            return {"way": kind, "version": chains.VERSION, "words": sha256_id(canonical_bytes(said if step else whole))}

        requests = chains.steps(kind, asset_id, words=words or "", style=style, like=like, form=form, tier=tier, takes=takes,
                                seed=seed, stands=stands, asked=asked, **given)
        for r in requests:
            owner._unique(r["id"])
            _encodable(r, asset_id, *site)
            if site[1] > 0:
                r["origin"] = {"file": relpath(site[0]), "line": site[1]}
        _validated(owner, requests, asset_id, site)
        self.kind, self.form, self.size = kind, form, tuple(extent)
        self.steps = [Step(owner, r, site) for r in requests[:-1]]
        super().__init__(owner, requests[-1], site)
        for s in self.steps:  # as the materializer has it: a thing is stale when one of its steps is
            if self.bound and self.status.status == "LOCKED" and s.status.status == "STALE_CONDITIONING":
                self.status = replace(self.status, status="STALE_CONDITIONING", reason=f"its step {s.asset_id}: {s.status.reason}")
        if self.status.status == "STALE_CONDITIONING":
            self._warn("STALE_CONDITIONING", f"{self.status.reason}, and what was made before is still shown: `materialize --renew "
                       f"{asset_id}` makes it anew, `accept` keeps it", *site)
        owner._lock_sources_read(*owner._lock_sources())
        owner.generated.extend([*self.steps, self])
        owner._declared.extend([*self.steps, self])

    def _refuse(self, asset_id, message: str):
        raise RequestRefused("MANIFEST_INVALID", f"{asset_id}: {message}", *self._site)

    def _given(self, owner, what, name: str) -> dict | None:
        """What the author brings: another asset, a blob by its id, or a file beside the script, which goes into the store."""
        if what is None:
            return None
        if isinstance(what, _Generated):
            if what.scene is not owner:
                if not hasattr(what.scene, "_source_for"):
                    self._refuse(name, f"{name}= is {what.asset_id!r}, an asset of another scene: declare it in the assets script of "
                                       "the project, where every scene finds it (P.project)")
                return what.scene._source_for(owner, what, name)
            return {"kind": "asset", "id": what.asset_id}
        if isinstance(what, str) and what.startswith("sha256:"):
            return {"kind": "blob", "blob": what}
        from palladion import files

        try:
            blob = owner._lock_sources()[1].put_bytes(files.found(what, self._site[0]).read_bytes())
        except files.FileUnread as e:
            self._refuse(name, f"{name}={os.fspath(what)!r}: {e}")
        return {"kind": "blob", "blob": blob}

    # -- what a scene shows ---------------------------------------------------------------
    def file(self) -> tuple[bytes, dict[str, Path]]:
        """The GLB that stands for it now, and the files beside it by their paths: the thing, or its stand-in."""
        if self.bound:
            from palladion_materializer.formats import files as lists

            store = self.scene._lock_sources()[1]
            if not lists.is_list(self.entry["media"]):
                return Path(store.get(self.entry["blob"])).read_bytes(), {}
            doc = lists.read_files(self.entry["blob"], store)
            at = {r["path"]: Path(store.get(r["blob"])) for r in doc["files"]}
            return at.pop(doc["main"]).read_bytes(), at
        from palladion_materializer.standins import standin

        return standin(self.form), {}

    @property
    def scaled(self) -> float:
        """What the file is scaled by to the size that is stated now: 1, unless that changed since the thing was made."""
        if not self.bound:
            return 1.0
        k = "xyz".index(self.form["exact"])
        was = (self.entry.get("form") or {}).get("exact") == self.form["exact"] and self.entry["form"]["extent"][k]
        has = float(was or self.entry["media"]["extent"][k])
        return float(self.form["extent"][k]) / has if has else 1.0

    def _shown(self) -> tuple[bytes, dict[str, Path]]:
        """`file()`, for a scene that shows it: the project's assets are made for the scenes that do."""
        if used := getattr(self.scene, "_used", None):
            used(self)
        return self.file()

    def asked(self) -> str:
        """How far it is, as text to print: its steps, what stands, what waits for a choice."""
        words = {"LOCKED": "there", "PLACEHOLDER": "not made yet", "STALE_CONDITIONING": "there, made before a change"}
        rows = [f"{s.asset_id}: {words.get(s.status.status, s.status.status)}"
                + (f" ({s.status.reason})" if s.status.reason else "") for s in [*self.steps, self]]
        w, d, h = self.size
        return "\n".join([f"{self.asset_id}, a {self.kind}, {w:g} wide, {d:g} deep, {h:g} high", *("  " + r for r in rows)])


def _room(kind: str, axis: int, long: float, size) -> list[float]:
    if size is not None:
        room = [float(v) for v in size]
        if len(room) != 3:
            raise ValueError(f"size={size!r}: width, depth and height, in metres")
        room[axis] = long
        return room
    across, deep = chains.ROOM[kind]
    each = (across, deep, 1.0)
    return [round(long * v / each[axis], 4) if i != axis else long for i, v in enumerate(each)]


def _parts(parts, asset_id: str) -> list[dict]:
    """`parts=("lid", "spout")`, or what each is of, `{"lid": "enamel"}`, or both of these and where it is, `{"lid": {"of": "enamel",
    "box": ((x, y, z), (x, y, z))}}`; a place that something hangs on is a point, `{"hook": (0, 0, .3)}`."""
    if isinstance(parts, str):
        parts = (parts,)
    out = []
    for name, about in (parts.items() if isinstance(parts, Mapping) else ((p, None) for p in parts)):
        row = {"name": name}
        if isinstance(about, str):
            row["of"] = about
        elif isinstance(about, Mapping):
            if "of" in about:
                row["of"] = about["of"]
            if "box" in about:
                row["box"] = [[chains.number(v) for v in c] for c in about["box"]]
        elif about is not None:
            at = [chains.number(v) for v in about]
            row["box"] = [at, list(at)]
        out.append(row)
    return out or [{"name": asset_id.rsplit("/", 1)[-1]}]


def _validated(owner, requests: list[dict], asset_id: str, site) -> None:
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats import validate_requests

    before = [g.request for g in owner.generated]
    try:
        validate_requests([*before, *requests])
    except MaterializerError as e:
        where = e.where or ""
        for i, r in enumerate(requests):
            where = where.replace(f"$.requests[{len(before) + i}]", r["id"])
        raise RequestRefused(e.code, f"{asset_id}: {where + ': ' if where else ''}{e.message}", *site) from None
