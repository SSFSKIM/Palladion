"""`Asset`: a thing asked for by words, its steps, and what stands for it until it is there."""

from __future__ import annotations

import os
import re
import warnings
from collections.abc import Mapping
from dataclasses import replace
from decimal import Decimal
from pathlib import Path

from palladion.expr import call_site
from palladion.generation.generation import RequestRefused, _encodable, _Generated, _status
from palladion.generation.lock import Malformed, read_lock_entry, relpath

from . import chains

_SIDES = {"width": 0, "depth": 1, "height": 2}
LIBRARIES = ("polyhaven",)
ORIGINS = ("ground", "middle", "top")  # where one is by a word, whatever a thing or a part is called


#: Words for which a four-legged one is asked whether it goes on hooves, which its stand-in and its mesh don't say.
_HOOFED = re.compile(r"\b(horse|pony|foal|mare|stallion|donkey|mule|zebra|cow|bull|ox|calf|cattle|bison|buffalo|yak|sheep|lamb|ram|goat|deer|stag|fawn|moose|elk|reindeer|antelope|gazelle|giraffe|pig|boar|unicorn|hoof|hoofed|hooves)s?\b", re.I)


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

    It is no object of the scene: `P.Model(kettle)` puts one there, as often as you like, and a person or a creature acts as
    `P.Figure(nurse)`. Before it is there, a stand-in has the room, the origin and the names of parts that were stated, so a
    scene is written and timed before anything is made. `print(kettle)` says how far it is.

    `bound`: whether it is there. `size`: the width, depth and height that it takes, in metres."""

    def __init__(self, owner, kind: str, asset_id: str, words: str | None, *, height=None, width=None, depth=None, size=None,
                 body=None, wings=None, lands=None, hooves=None, origin=None, front=None, parts=None, places=None, made_of=None, references=(), based_on=None, picture=None,
                 mesh=None, library=None, turned=None, style=None, near=None, limits=None, takes=None, seed=None, tier="draft", attempt_cap=None, made_by=None, unlit=False):
        site = call_site()
        self._called, self._site = asset_id, site
        if words is None and picture is None and mesh is None and library is None:
            self._refuse("say what it is, or give picture=, mesh= or library=")
        if library is not None and (kind != "thing" or not isinstance(library, str) or library.partition("/")[0] not in LIBRARIES or not library.partition("/")[2]):
            self._refuse(f"library={library!r}: a thing's name in " + " or ".join(f'"{n}/<name>"' for n in LIBRARIES))
        if based_on is not None:  # what isn't said is as the other one has it
            if not (isinstance(based_on, Asset) and based_on.kind == kind):
                self._refuse(f"based_on= is another {kind} that was asked for, not {based_on!r}")
            was = based_on._told
            if lands is None and wings != 0:
                lands = was["lands"]
            if height is width is depth is size is None:
                height, width, depth, size = (was[k] for k in ("height", "width", "depth", "size"))
            if near is limits is None:
                near, limits = was["near"], was["limits"]
            body, wings, hooves, origin, front, parts, places, made_of, style = (was[k] if v is None else v for k, v in (
                ("body", body), ("wings", wings), ("hooves", hooves), ("origin", origin), ("front", front), ("parts", parts), ("places", places), ("made_of", made_of), ("style", style)))
            if made_by is None and mesh is library is None:
                made_by, unlit = was["made_by"], unlit or was["unlit"]
            if isinstance(made_of, Mapping):  # the whole goes by the thing's own name
                theirs, mine = (n.rsplit("/", 1)[-1] for n in (based_on.asset_id, asset_id))
                made_of = {mine if k == theirs else k: v for k, v in made_of.items()}
        self._told = dict(height=height, width=width, depth=depth, size=size, near=near, limits=limits, body=body, wings=wings, lands=lands, hooves=hooves, origin=origin, front=front,
                          parts=parts, places=places, made_of=made_of, style=style, made_by=made_by, unlit=unlit)
        self.kind = kind
        brought = None if mesh is library is None else "mesh=" if mesh is not None else "library="
        if unlit and brought:
            self._refuse(f"unlit=True with {brought}: that is a mesh already, and none is made of a picture")
        made_by = _maker(self, owner, made_by, brought)
        by = {**({"made_by": made_by} if made_by else {}), **({"unlit": True} if unlit else {})}
        if kind == "creature":
            if body not in chains.BODIES:
                self._refuse(f"body={body!r}: say which kind of body it has, which its stand-in acts with before it is there: "
                             + ", ".join(map(repr, chains.BODIES)))
            if wings and (wings not in (2, True) or body not in chains.WINGED):
                self._refuse(f"wings={wings!r}: a creature with body=" + " or ".join(map(repr, chains.WINGED)) + " may have wings=2, a pair that opens")
            if hooves is not None and not isinstance(hooves, bool):
                self._refuse(f"hooves={hooves!r}: True or False for a creature with body='four-legged'")
            if hooves and body != "four-legged":
                self._refuse(f"hooves={hooves!r}: a creature with body='four-legged' has them; this one is {body!r}")
            if hooves is None and body == "four-legged" and (its := _HOOFED.search(words or "")):  # asked and not taken for granted: a cow may be a toy on wheels
                warnings.warn_explicit(f"{asset_id}: {its[0]!r}, and nobody says whether it goes on hooves: it sits and lies down as one on paws does. Say hooves=True, or hooves=False where that is right", UserWarning, *site)
        elif hooves:
            self._refuse(f"hooves= is a creature's; this is a {kind}")
        elif wings:
            self._refuse(f"wings= is a creature's; this is a {kind}")
        elif body is not None:
            self._refuse(f"body= is a creature's; this is a {kind}")
        wings = 2 if wings else 0
        if lands is not None and (not wings or not isinstance(lands, bool)):
            self._refuse(f"lands={lands!r}: True or False for a creature with wings=2; False if it only flies")
        if parts and mesh is None and library is None:
            name = parts if isinstance(parts, str) else next(iter(parts))
            self._refuse(f"parts= names {name!r}, and what is made from words or a picture comes as one piece: ask for {name!r} as a thing of "
                         f"its own, or bring a file that has a node of that name (mesh=)")
        if seed is not None and takes not in (None, 1):
            self._refuse(f"takes={takes!r} with seed={seed!r}: a seed gives the same picture every time, so leave one of them out")
        extent, exact, self.guessed = _room(self, kind, body, wings, {"width": width, "depth": depth, "height": height}, size)
        self.limits = _limits(self, extent, near, limits)
        if kind == "person" and mesh is None:
            from palladion_materializer.formats.recipes import FACE_LEAST

            if self.limits["triangles"] < FACE_LEAST:  # said before anything is paid
                self._refuse(f"limits={limits!r}: a person speaks, blinks and looks, and a face for that takes {FACE_LEAST} triangles at least, however far off it is")
        rows, of = _parts(self, parts or (), places or {}, made_of)
        origin = f"part:{origin}" if origin not in ORIGINS and origin in {r["name"] for r in rows} else origin or "ground"
        form = {"extent": [chains.number(v) for v in extent], "exact": exact, "origin": origin, "front": "-y", "parts": rows,
                "limits": self.limits, **({"of": of} if of else {})}
        if kind != "thing":
            form["card"] = body or "person"
        if wings:
            form["wings"] = wings
            if lands is False:
                form["lands"] = False
        if hooves:
            form["hooves"] = True
        references = [self._given(owner, s, "references") for s in
                      ([references] if isinstance(references, (str, os.PathLike, _Generated)) else references)]
        given = {"picture": self._given(owner, picture, "picture"), "mesh": self._given(owner, mesh, "mesh"),
                 "base": None if based_on is None else self._picture_of(owner, based_on)}
        stands = chains.stands(kind, body, wings) if mesh is None and library is None else dict(chains.AS_IT_IS) if library is not None else {}
        if turned is not None:
            stands = {k: v for k, v in stands.items() if k != "faced"} | {"turned": chains.number(turned)}  # told, so not sought
        said = {"kind": kind, "body": body, "words": words, "style": style, "front": front, "references": references, "seed": seed, "library": library, **given, **({"wings": wings} if wings else {})}
        # Flight alone changes the picture we ask for, but not an author's mesh or picture, or its skeleton.
        flight = {"lands": False} if lands is False else {}
        if mesh is picture is None:
            said.update(flight)
        whole = {**said, **flight, **({"hooves": True} if hooves else {}), "room": [None if v is None else chains.number(v) for v in (width, depth, height)],
                 "size": None if size is None else [chains.number(v) for v in size],
                 "origin": origin, "parts": rows, "of": of, "limits": self.limits, "stands": stands, **by}

        def asked(step: str, **its) -> dict:
            from palladion_materializer.formats.jsonio import canonical_bytes
            from palladion_materializer.formats.manifest import sha256_id

            return {"way": kind, "version": chains.VERSION, "words": sha256_id(canonical_bytes({**said, **its} if step else whole))}

        requests = chains.steps(kind, asset_id, words=words or "", body=body, wings=wings, style=style, front=front, references=references, form=form,
                                tier=tier, takes=chains.takes(tier, seed, attempt_cap) if takes is None else takes, seed=seed,
                                attempt_cap=attempt_cap, stands=stands, library=library, asked=asked, by=by, **given)
        for source in (c["source"] for r in requests if r["kind"] == "mesh" and made_by for c in r["conditioning"]):
            if source["kind"] == "blob":  # the author's own, sent as it is
                _taken(self, owner, made_by, source["blob"])
        for r in requests:
            owner._unique(r["id"])
            _encodable(r, asset_id, *site)
            if site[1] > 0:
                r["origin"] = {"file": relpath(site[0]), "line": site[1]}
        _validated(owner, requests, asset_id, site)
        self.form, self.size = form, tuple(extent)
        self.steps = [Step(owner, r, site) for r in requests[:-1]]
        super().__init__(owner, requests[-1], site)
        for s in self.steps:  # as the materializer has it: a thing is stale when one of its steps is
            if self.bound and self.status.status == "LOCKED" and s.status.status == "STALE_CONDITIONING":
                self.status = replace(self.status, status="STALE_CONDITIONING", reason=f"its step {s.asset_id}: {s.status.reason}")
        self._only_flies = not ((self.entry or {}).get("form") or form).get("lands", True)
        if self.status.status == "STALE_CONDITIONING":
            note = " (it cannot land; for that show the legs apart down to the feet)" if self._only_flies and lands is not False else ""
            self._warn("STALE_CONDITIONING", f"{self.status.reason}, and what was made before is still shown{note}: `materialize --renew "
                       f"{asset_id}` makes it anew, `accept` keeps it", *site)
        owner._lock_sources_read(*owner._lock_sources())
        owner.generated.extend([*self.steps, self])
        owner._declared.extend([*self.steps, self])

    def _refuse(self, message: str):
        raise RequestRefused("MANIFEST_INVALID", f"{self._called}: {message}", *self._site)

    def _picture_of(self, owner, other: "Asset") -> dict:
        """The picture that the other one was made from, all of it and not its face from near: the same one, changed, is drawn from it."""
        source = next((c["source"] for s in reversed(other.steps) for c in s.request.get("conditioning", ()) if c["role"] == "view_front"), None)
        if source is None:
            self._refuse(f"based_on={other.asset_id!r} was made from no picture")
        for s in reversed(other.steps):  # what was done to it for the solid's sake alone
            if s.asset_id == source.get("id") and s.asset_id in (f"{other.asset_id}/unlit", f"{other.asset_id}/shorn"):
                source = (s.request.get("conditioning") or s.request["inputs"])[0]["source"]
        if source["kind"] != "asset" or "scope" in source:
            return source
        return self._given(owner, next(g for g in other.scene.generated if g.asset_id == source["id"]), "based_on")

    def _given(self, owner, what, name: str) -> dict | None:
        """What the author brings: another asset, a blob by its id, or a file beside the script, which goes into the store."""
        if what is None:
            return None
        if isinstance(what, _Generated):
            if what.scene is not owner:
                if not hasattr(what.scene, "_source_for"):
                    self._refuse(f"{name}= is {what.asset_id!r}, an asset of another scene: declare it in the assets script of "
                                       "the project, where every scene finds it (P.project)")
                return what.scene._source_for(owner, what, name)
            return {"kind": "asset", "id": what.asset_id}
        if isinstance(what, str) and what.startswith("sha256:"):
            return {"kind": "blob", "blob": what}
        from palladion import files

        try:
            at = files.found(what, self._site[0])
            data = at.read_bytes()
            if at.suffix.lower() == ".gltf":  # with the files beside it, as one
                from palladion_materializer.gathered import gathered
                from palladion_materializer.standins import pack

                data = pack(*gathered(data, lambda beside: (at.parent / beside).read_bytes()))
            blob = owner._lock_sources()[1].put_bytes(data)
        except (files.FileUnread, OSError, ValueError, KeyError, IndexError, TypeError) as e:
            self._refuse(f"{name}={os.fspath(what)!r}: {e}")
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
        form = (self.entry.get("form") or {}) if self.bound else {}
        axes = range(3) if self.form["exact"] == "room" else ["xyz".index(self.form["exact"])]
        if not form or form.get("exact") == self.form["exact"] and all(form["extent"][k] == self.form["extent"][k] for k in axes):
            return 1.0
        has, now = [float(v) for v in self.entry["media"]["extent"]], [float(v) for v in self.form["extent"]]
        return min((now[k] / has[k] for k in axes if has[k] > 0), default=1.0)

    def _shown(self) -> tuple[bytes, dict[str, Path]]:
        """`file()`, for a scene that shows it: the project's assets are made for the scenes that do."""
        if used := getattr(self.scene, "_used", None):
            used(self)
        return self.file()

    @property
    def _not_drawn(self) -> str:
        return f"{self.asset_id!r} is what was asked for and no object of the scene: " + (
            f"P.Model({self._called_so}) is one" if self.kind == "thing" else f"P.Figure({self._called_so}) is one that acts, P.Model({self._called_so}) one that stands still")

    @property
    def _called_so(self) -> str:
        return self.asset_id.rsplit("/", 1)[-1].replace("-", "_").replace(".", "_")

    def __getitem__(self, name):
        raise TypeError(f"{self.asset_id!r} is what was asked for; its parts are the model's: model = P.Model({self._called_so}); model[{name!r}]")

    def __str__(self) -> str:
        """How far it is: its size, its steps, what stands and what waits for a choice."""
        said = {"LOCKED": "there", "PLACEHOLDER": "not made yet", "STALE_CONDITIONING": "there, made before a change"}
        rows = [f"{s.asset_id}: {said.get(s.status.status, s.status.status)}" + (f" ({s.status.reason})" if s.status.reason else "")
                + (f", {_dollars(costs)} at {s.request['spec']['provider']}" if not s.bound and (costs := _price(s)) else "") for s in [*self.steps, self]]
        if costs := sum(_price(s) for s in self.steps if not s.bound):
            rows.append(f"still to be bought: {_dollars(costs)}")
        if self._only_flies:
            rows.append("flies only; cannot land or walk. To land, leave out lands=False and show the legs apart down to the feet.")
        if self.bound:
            w, d, h = (float(v) * self.scaled for v in self.entry["media"]["extent"])
            room = f"{w:.3g} wide, {d:.3g} deep, {h:.3g} high"
        else:
            w, d, h = self.size
            sides = " and ".join(("width", "depth", "height")[i] for i in self.guessed)
            guess = f" ({sides} are a guess until it is there: size=(width, depth, height) says the room it has)" if self.guessed else ""
            room = f"a stand-in {w:.3g} wide, {d:.3g} deep, {h:.3g} high{guess}"
        return "\n".join([f"{self.asset_id}, a {self.kind}: {room}", *("  " + r for r in rows)])


def _price(step: Step):
    """What a step costs that is bought, in dollars; 0 for one that we make."""
    from palladion_materializer.formats.capabilities import SERVICES, price

    spec = step.request.get("spec", {})
    caps = SERVICES.get((spec.get("provider"), spec.get("model")))
    return Decimal(price(caps, spec)) if caps else Decimal(0)


def _dollars(amount) -> str:
    return f"${amount:.2f}"


def _maker(asset, owner, made_by, brought: str | None) -> str | None:
    """Who makes the solid, None for our own card: as this one says, else, for a person or a creature, as `palladion.json` says for the film."""
    who = "made_by=" + repr(made_by)
    if made_by is None:
        if brought or asset.kind == "thing":
            return None
        from palladion_materializer.codes import MaterializerError
        from palladion_materializer.formats.project import made_by as said, project_of_directory

        try:
            root = project_of_directory(Path(owner._lock_sources()[0]).parent).root
        except MaterializerError:
            return None  # there is no project yet; whoever makes anything says so
        if (made_by := said(root)) is None:
            return None
        who = f'"made_by": "{made_by}" in {root / "palladion.json"}'
    elif brought:
        asset._refuse(f"{who} with {brought}: that is a mesh already, so nobody has to make one")
    if made_by not in ("card", *chains.MAKERS):
        asset._refuse(f"{who}: " + ", ".join(f'"{n}" ({_dollars(Decimal(_each(n)))} a mesh)' for n in chains.MAKERS) + ', or "card", our own, which costs nothing')
    return None if made_by == "card" else made_by


def _each(maker: str) -> str:
    from palladion_materializer.formats.capabilities import price

    return price(chains.maker(maker), chains.MAKERS[maker][0])


def _taken(asset, owner, made_by: str, blob: str) -> None:
    """Refuses a picture of the author's own that the maker wouldn't take, while it costs nothing."""
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats.capabilities import unfit

    try:
        at = owner._lock_sources()[1].path(blob)
        with open(at, "rb") as f:
            why = unfit(chains.maker(made_by), f.read(16), os.stat(at).st_size)
    except (OSError, MaterializerError):
        return  # it isn't here: the materializer looks once it has it
    if why:
        asset._refuse(f"picture=: {made_by} {why}")


def _room(asset, kind: str, body, wings, one: dict, size) -> tuple[list[float], str, tuple]:
    """The room that it takes, which of it is met exactly, and which sides nobody said."""
    one = {k: float(v) for k, v in one.items() if v is not None}
    if len(one) > 1 or not one and size is None:
        asset._refuse("one of height=, width= and depth=, in metres, which it is scaled to; or size=(width, depth, height), the room that it is to fit into")
    if any(not v > 0 for v in [*one.values(), *(size or ())]):
        asset._refuse("a length above 0, in metres")
    if size is not None:
        room = [float(v) for v in size]
        if len(room) != 3:
            asset._refuse(f"size={size!r}: width, depth and height, in metres")
        if not one:
            return room, "room", ()
    (side, long), = one.items()
    axis = _SIDES[side]
    if size is not None:
        room[axis] = long
        return room, "xyz"[axis], ()
    if kind == "thing":  # said by its height it is mostly a tree, a lamp, a bottle, by its width a table, a boat: half as large the other ways
        return [long if i == axis else round(long / 2, 4) for i in range(3)], "xyz"[axis], tuple(i for i in range(3) if i != axis)
    each = chains.room(kind, body, wings)
    return [long if i == axis else round(long * v / each[axis], 4) for i, v in enumerate(each)], "xyz"[axis], (
        () if kind == "person" else tuple(i for i in range(3) if i != axis))


def _limits(asset, extent, near, limits) -> dict:
    """How many triangles and how large pictures it may have: said, or worked out from how near a camera comes, so that a
    texel is about a pixel of a frame 2160 high there and an edge of a triangle doesn't show in its outline."""
    if near is not None and limits is not None:
        asset._refuse("near= or limits=, not both: near= is what limits are worked out from")
    if limits is not None:
        if set(limits) - {"triangles", "picture"}:
            asset._refuse(f"limits={limits!r}: triangles and picture")
        return {"triangles": 60_000, "picture": 2048, **limits}
    if near is None:
        return {"triangles": 60_000, "picture": 2048}
    if not near > 0:
        asset._refuse(f"near={near!r}: how near a camera comes to it, in metres")
    w, d, h = extent
    if asset.guessed and asset._told["body"] is None:  # a thing's sides that nobody said are the stand-in's; it may be as large as this
        w = d = h = max(extent)
    seen = 2160 / (.5 * float(near))  # pixels a metre through a lens of 28 degrees
    side = seen * (1.2 * (w * d + d * h + h * w)) ** .5  # its skin is about that of its box, laid out with gaps
    picture = next((p for p in (512, 1024, 2048) if p >= side), 4096)
    return {"triangles": min(max(round(30 * side, -3), 8_000), 250_000).__int__(), "picture": picture}


def _parts(asset, parts, places, made_of) -> tuple[list[dict], str | None]:
    """The rows of its parts and points, and what the whole is of. `parts=("lid", "knob")`: what can be moved by its name, so
    that its file has to have it (`moves`); where none is named, a row of the thing's own name stands for the whole.
    `places={"hook": (0, 0, .3)}`: where something hangs on it. `made_of="enamel"`, or where a part is of something else,
    `{"kettle": "enamel", "knob": "wood"}`, the whole by the thing's own name."""
    parts = (parts,) if isinstance(parts, str) else tuple(parts)
    whole = asset._called.rsplit("/", 1)[-1]
    if taken := [p for p in (*parts, *places) if p in ORIGINS]:
        asset._refuse(f"{taken[0]!r} says where an origin is, so no part is called that")
    names = (*parts, *places)
    if twice := [p for i, p in enumerate(names) if p in names[:i]]:
        asset._refuse(f"{twice[0]!r} is named twice in parts= and places=")
    of = {whole: made_of} if isinstance(made_of, str) else dict(made_of or {})
    if unknown := [p for p in of if p not in (*parts, whole)]:
        asset._refuse(f"made_of= names {unknown[0]!r}: a part that parts= names, or the whole, {whole!r}")
    rows = [{"name": p, **({"moves": True} if p != whole else {}), **({"of": of[p]} if p in of else {})} for p in parts or (whole,)]
    for name, at in places.items():
        at = [chains.number(v) for v in at]
        rows.append({"name": name, "box": [at, list(at)]})
    return rows, of.get(whole)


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
