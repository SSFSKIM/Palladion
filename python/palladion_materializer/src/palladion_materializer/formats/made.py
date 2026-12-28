"""``made``: what a recipe did here to things that were bought or brought (assets in 3D; the lock's ``made`` entry).

A purchase keeps its bytes as they came, for ever; everything done to them afterwards is a made entry: a recipe with
its version and parameters, over named entries. So a better recipe costs no new purchase, which would be another person.
The entry's ``key`` is the identity hash of the recipe, the form and the inputs' bytes. It says what the entry was made
of; two makings of one key may differ in their bytes, and the lock is the truth. Standard library only.
"""

from __future__ import annotations

from typing import Any, Iterable, Mapping

from . import capabilities as caps
from ._check import CLIENT_ID_RE, Checker
from .form import check_form, check_number
from .jsonio import canonical_bytes
from .recipes import DEFAULT, PROVIDER, RecipeSpec

KIND = "made"
SOURCES = ("asset", "blob", "render")
_ENTRY = ("kind", "recipe", "form", "inputs", "key", "blob", "size", "media", "sheet", "approval", "provenance")


def _hash(value: Any) -> str:
    from .manifest import sha256_id

    return sha256_id(canonical_bytes(value))


def made_key(recipe: Mapping[str, Any], form: Mapping[str, Any] | None, inputs: Iterable[Mapping[str, Any]]) -> str:
    """The identity hash of a making: each input counts by its role and bytes, not by the id it was found under."""
    return _hash({"recipe": recipe, "form": form, "inputs": [{"role": i["role"], "blob": i["blob"]} for i in inputs]})


def call_spec(request: Mapping[str, Any]) -> Mapping[str, Any]:
    """What an attempt of a request asks its adapter: its ``spec``; of a made one, its recipe and form."""
    if request["kind"] != KIND:
        return request["spec"]
    return {"provider": PROVIDER, "model": request["recipe"]["name"], "recipe": request["recipe"], "form": request.get("form")}


def sources(request: Mapping[str, Any]) -> list:
    """A request's inputs in order, ``[{"role", "source"}]``: a made one's are its ``inputs``."""
    return list(request.get("inputs" if request["kind"] == KIND else "conditioning", ()))


def _recipe(ck: Checker, recipe: Any, where: str) -> dict:
    ck.obj(recipe, where, required=("name", "version", "parameters"))
    ck.segment(recipe["name"], f"{where}.name")
    ck.integer(recipe["version"], f"{where}.version", lo=1)
    ck.open_obj(recipe["parameters"], f"{where}.parameters")
    return recipe


def check_request(ck: Checker, r: Mapping[str, Any], w: str, recipes: Mapping[str, RecipeSpec] = DEFAULT) -> RecipeSpec:
    """The recipe's own part of a request: that there is such a recipe, and that it takes what it is given."""
    recipe = _recipe(ck, r["recipe"], f"{w}.recipe")
    spec = recipes.get(recipe["name"])
    if spec is None:
        raise ck.fail(f"{w}.recipe.name", f"no recipe {recipe['name']!r} (there is {', '.join(sorted(recipes))})")
    if recipe["version"] != spec.version:
        raise ck.fail(f"{w}.recipe.version", f"{recipe['name']} is at version {spec.version} here, not {recipe['version']}")
    for name, value in recipe["parameters"].items():
        at, kind = f"{w}.recipe.parameters.{name}", spec.parameters.get(name)
        if kind is None:
            raise ck.fail(at, f"{recipe['name']} takes no parameter {name!r} (it takes {', '.join(sorted(spec.parameters)) or 'none'})")
        if kind == "boolean":
            ck.enum(value, at, (True, False))
        else:
            {"string": ck.string, "integer": ck.integer, "decimal": lambda v, x: check_number(ck, v, x)}[kind](value, at)
    if spec.form != (r.get("form") is not None):
        raise ck.fail(f"{w}.form", f"{recipe['name']} {'needs what the thing is fitted to' if spec.form else 'fits to nothing'}")
    if spec.form:
        check_form(ck, r["form"], f"{w}.form")
    roles = []
    for j, item in enumerate(ck.lst(r["inputs"], f"{w}.inputs")):
        at = f"{w}.inputs[{j}]"
        ck.obj(item, at, required=("role", "source"))
        ck.enum(item["role"], f"{at}.role", spec.inputs)
        ck.enum(ck.open_obj(item["source"], f"{at}.source").get("kind"), f"{at}.source.kind", SOURCES)
        roles.append(item["role"])
    for role, (_, low, high) in spec.inputs.items():
        if not low <= roles.count(role) <= high:
            raise ck.fail(f"{w}.inputs", f"{recipe['name']} takes {low if low == high else f'{low} to {high}'} {role}, got {roles.count(role)}")
    return spec


def identity(request: Mapping[str, Any]) -> dict:
    """What is asked, as the ledger hashes it: a newer version of a recipe is another request."""
    return {"kind": KIND, "recipe": request["recipe"], "form": request.get("form"),
            "inputs": [{"role": i["role"], "kind": i["source"]["kind"]} for i in request["inputs"]]}


def check_asked(ck: Checker, asked: Any, where: str) -> None:
    ck.obj(asked, where, required=("way", "version", "words"))
    ck.segment(asked["way"], f"{where}.way")
    ck.integer(asked["version"], f"{where}.version", lo=1)
    ck.blob_id(asked["words"], f"{where}.words")


def check_machine(ck: Checker, machine: Any, where: str) -> None:
    ck.obj(machine, where, required=("seconds", "per_hour", "unit"))
    ck.decimal(machine["seconds"], f"{where}.seconds")
    ck.decimal(machine["per_hour"], f"{where}.per_hour")
    ck.string(machine["unit"], f"{where}.unit")


def check_solid_media(ck: Checker, media: Mapping[str, Any]) -> None:
    """``media`` of a solid: measured on arrival; what could not be read is null, with the reason in ``unread``."""
    ck.obj(media, "$.media", required=("container", "gives", "extent", "triangles", "parts", "pictures", "joints", "shapes", "unread"), optional=("signs",))
    for i, sign in enumerate(ck.lst(media.get("signs", []), "$.media.signs")):
        for key, value in ck.open_obj(sign, f"$.media.signs[{i}]").items():
            ck.string(value, f"$.media.signs[{i}].{key}")
    ck.string(media["container"], "$.media.container")
    ck.enum(media["gives"], "$.media.gives", ("solid",))
    ck.opt_string(media["unread"], "$.media.unread")
    if media["extent"] is not None:
        if len(ck.lst(media["extent"], "$.media.extent")) != 3:
            raise ck.fail("$.media.extent", "expected three lengths")
        for i, v in enumerate(media["extent"]):
            check_number(ck, v, f"$.media.extent[{i}]")
    for k in ("triangles", "joints"):
        if media[k] is not None:
            ck.integer(media[k], f"$.media.{k}", lo=0)
    for i, p in enumerate(ck.lst(media["parts"], "$.media.parts")):
        w = f"$.media.parts[{i}]"
        ck.obj(p, w, required=("name", "triangles", "closed", "crosses_itself"))
        ck.string(p["name"], f"{w}.name")
        ck.integer(p["triangles"], f"{w}.triangles", lo=0)
        for k in ("closed", "crosses_itself"):
            ck.enum(p[k], f"{w}.{k}", (True, False, None))
    for i, p in enumerate(ck.lst(media["pictures"], "$.media.pictures")):
        w = f"$.media.pictures[{i}]"
        ck.obj(p, w, required=("name", "width", "height", "colour_space", "per_metre"))
        ck.string(p["name"], f"{w}.name")
        ck.string(p["colour_space"], f"{w}.colour_space")
        for k in ("width", "height"):
            ck.integer(p[k], f"{w}.{k}", lo=1)
        if p["per_metre"] is not None:
            ck.integer(p["per_metre"], f"{w}.per_metre", lo=0)
    for i, s in enumerate(ck.lst(media["shapes"], "$.media.shapes")):
        ck.string(s, f"$.media.shapes[{i}]")


def _pins(ck: Checker, inputs: Any, where: str) -> None:
    for i, item in enumerate(ck.lst(inputs, where)):
        w = f"{where}[{i}]"
        ck.obj(item, w, required=("role", "kind", "id", "key", "blob"), optional=("width", "height", "frame", "index", "container"))
        if "container" in item:
            ck.enum(item["container"], f"{w}.container", ("files",))
        ck.segment(item["role"], f"{w}.role")
        ck.enum(item["kind"], f"{w}.kind", SOURCES)
        if (item["id"] is None) != (item["kind"] != "asset"):
            raise ck.fail(f"{w}.id", "an asset's id, and null for anything else")
        if item["id"] is not None:
            ck.asset_id(item["id"], f"{w}.id")
        ck.string(item["key"], f"{w}.key")
        ck.blob_id(item["blob"], f"{w}.blob")


def check_entry(ck: Checker, entry: dict, record: Any) -> dict:
    """A made entry's structure, and that its key is the hash of what it says it was made of. ``record`` checks an
    approval's ``{"by", "at", <what it names>}``."""
    ck.obj(entry, "$", required=_ENTRY, optional=("asked", "accepted"))
    _recipe(ck, entry["recipe"], "$.recipe")  # not against the table: an entry outlives the recipe's version
    if entry["form"] is not None:
        check_form(ck, entry["form"], "$.form")
    _pins(ck, entry["inputs"], "$.inputs")
    ck.blob_id(entry["key"], "$.key")
    if entry["key"] != made_key(entry["recipe"], entry["form"], entry["inputs"]):
        raise ck.fail("$.key", "is not the hash of the recipe, the form and the inputs")
    ck.blob_id(entry["blob"], "$.blob")
    ck.integer(entry["size"], "$.size", lo=0)
    media = ck.open_obj(entry["media"], "$.media")
    if ck.enum(media.get("gives"), "$.media.gives", ("solid", "picture")) == "solid":
        check_solid_media(ck, media)
    else:
        ck.string(media.get("container"), "$.media.container")
        for k in ("width", "height"):
            ck.integer(media.get(k), f"$.media.{k}", lo=1)
    if entry["sheet"] is not None:
        ck.blob_id(entry["sheet"], "$.sheet")
    if "asked" in entry:
        check_asked(ck, entry["asked"], "$.asked")
    for i, acc in enumerate(ck.lst(entry.get("accepted", []), "$.accepted")):
        w = f"$.accepted[{i}]"  # what was asked when somebody kept the entry for it
        ck.obj(acc, w, required=("by", "at", "recipe", "form", "inputs"), optional=("asked",))
        if "asked" in acc:
            check_asked(ck, acc["asked"], f"{w}.asked")
        ck.string(acc["by"], f"{w}.by")
        ck.utc_time(acc["at"], f"{w}.at")
        _recipe(ck, acc["recipe"], f"{w}.recipe")
        if acc["form"] is not None:
            check_form(ck, acc["form"], f"{w}.form")
        _pins(ck, acc["inputs"], f"{w}.inputs")
    record(ck, entry["approval"], "$.approval", "blob")
    prov = ck.obj(entry["provenance"], "$.provenance",
                  required=("attempt", "client_request_id", "made_at", "tools", "machine", "cost"))
    ck.integer(prov["attempt"], "$.provenance.attempt", lo=1)
    ck.match(prov["client_request_id"], "$.provenance.client_request_id", CLIENT_ID_RE, "pldn-<32 hex>")
    ck.utc_time(prov["made_at"], "$.provenance.made_at")
    for k, v in ck.open_obj(prov["tools"], "$.provenance.tools").items():
        ck.string(v, f"$.provenance.tools.{k}")
    if prov["machine"] is not None:
        check_machine(ck, prov["machine"], "$.provenance.machine")
    ck.obj(prov["cost"], "$.provenance.cost", required=("amount", "unit"))
    ck.decimal(prov["cost"]["amount"], "$.provenance.cost.amount")
    ck.string(prov["cost"]["unit"], "$.provenance.cost.unit")
    return entry


def gives(kind: str, media: Mapping[str, Any] | None = None, recipe: str | None = None,
          recipes: Mapping[str, RecipeSpec] = DEFAULT) -> str:
    """What an entry (by its ``media``) or a request (by its recipe) gives: "picture", "film", "solid", "speech" or "sound"."""
    if kind != KIND:
        return caps.GIVES[kind]
    return media["gives"] if media is not None else recipes[recipe].gives
