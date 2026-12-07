"""Regenerates `table.py`, the SDK's rows of the coverage classification (C3 AD3).

    python3 python/palladion/compat/regen.py

Reads the classification files, the release's inventory and method owners from
`docs/doperpowers/ledgers/p1-c3-coverage/` and this directory's `owners.py`, and writes
one row per C3 entry the SDK answers for: a `same` or `better` class or rate function
under its counterpart name, and each `general` name at each place it can be written
(a name of `from palladion import *`, a method or attribute of a handle, of the scene, of
an animation, a key of `config`, a hook a subclass defines). The table is committed, so
the SDK needs nothing outside `python/` at run time; a test fails when it no longer
matches what this generates. Standard library only.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[2] / "docs" / "doperpowers" / "ledgers" / "p1-c3-coverage"
TARGET = HERE / "table.py"

if __package__:
    from . import owners as O
    from .row import Row
else:  # run as a script: this directory's two modules, without importing the SDK
    sys.path.insert(0, str(HERE))
    import owners as O  # noqa: E402
    from row import Row  # noqa: E402

    sys.path.pop(0)

BASES = {"Mobject", "OpenGLMobject", "VMobject", "OpenGLVMobject"}
INSTALLED = {"top", "Mobject", "Scene", "Animation", "config", "subclass:Scene", "subclass:Animation",
             "subclass:Mobject"}


def _lines(name: str):
    """(section, family, fields, where) for each entry line of a classification file."""
    section, family = None, ""
    for n, line in enumerate((SOURCE / name).read_text().splitlines(), 1):
        if line.startswith("## "):
            section, family = line[3:].strip(), ""
        elif line.startswith("# -- "):
            family = line[5:].split(" (")[0].strip()
        elif line.strip() and not line.startswith("#"):
            yield section, family, [f.strip() for f in line.split("|")], f"{name}:{n}"


def _c3(builder: str) -> bool:
    return "C3" in builder.split("+")


def _kept(section: str, family: str, name: str):
    return O.KEPT.get((section, family, name)) or O.KEPT.get((section, family, None))


def _form(section: str, family: str, note: str) -> str:
    example = O.EXAMPLES.get((section, family))
    return f"{note} For example: {example}" if example else note


def _class_child(section: str, family: str, name: str) -> str:
    return O.NAME_CHILD.get(name) or O.FAMILY_CHILD[(section, family)]


def generate() -> list[Row]:
    rows: list[Row] = []
    inv = json.loads((SOURCE / "inventory.json").read_text())
    owners_of = json.loads((SOURCE / "usage.json").read_text())["method_owners"]

    # -- classes and rate functions -----------------------------------------------------
    explicit: dict[str, tuple] = {}
    for section, family, f, where in _lines("classification-classes.txt"):
        name, cls, builder, counterpart, note = f
        explicit[name] = (section, family, cls, builder, counterpart, note, where)
    # The release's classes that are idioms here: a name the SDK has no class of.
    idiom_classes = {n for n, e in explicit.items() if e[2] == "general" and not _kept(e[0], e[1], n)}
    for name, (section, family, cls, builder, counterpart, note, where) in explicit.items():
        if not _c3(builder) or cls == "excluded":
            continue
        child = _class_child(section, family, name)
        if cls in ("same", "better"):
            access = "call" if section == "rate_functions" else "construct"
            rows.append(Row(name, section, family, cls, counterpart, "construct", "top", access, child, note, where))
        elif (k := _kept(section, family, name)) is not None:
            rows.append(Row(name, section, family, cls, counterpart, "kept", "top", "construct", k[0], k[1], where))
        else:
            check = "bare" if name == "Mobject" else "raise"
            rows.append(Row(name, section, family, cls, counterpart, check, "top", "call", "V3", note, where))
    for c in inv["classes"]:  # every other OpenGL class: its Cairo twin's (render.py's rule)
        name = c["name"]
        if c["category"] != "mobject" or not name.startswith("OpenGL") or name in explicit:
            continue
        twin = explicit.get(name[len("OpenGL"):])
        if twin is None or twin[2] == "excluded" or not _c3(twin[3]):
            continue
        serves = twin[4] if twin[2] != "general" else name[len("OpenGL"):]
        form = (f"the OpenGL renderer's twin of `{name[len('OpenGL'):]}`; one renderer here, so `{serves}` serves "
                "and the prefixed name raises the diagnostic that says so")
        idiom_classes.add(name)
        rows.append(Row(name, "mobjects", "OpenGL twin", twin[2], serves, "raise", "top", "call", "V3", form,
                        "rule: OpenGL twin"))
    for r in inv["rate_functions"]:  # every ease_* function (render.py's rule)
        if r["name"].startswith("ease_") and r["name"] not in explicit:
            rows.append(Row(r["name"], "rate_functions", "", "same", r["name"], "construct", "top", "call", "V3", "",
                            "rule: ease_*"))

    # -- camera and scene classes, and their own methods -----------------------------
    scene_own: dict[str, str] = {}
    cam_rows = list(_lines("classification-cameras.txt"))
    for _, _, f, _ in cam_rows:
        if f[0].startswith("Scene:"):
            for n in f[5].split():
                scene_own[n] = f[0]
    for section, _, f, where in cam_rows:
        head, cls, builder, counterpart, note = f[:5]
        if not _c3(builder) or cls != "general":
            continue
        if ":" not in head:
            if (k := _kept(section, head, None)) is not None:
                rows.append(Row(head, section, "", cls, counterpart, "kept", "top", "construct", k[0], k[1], where))
            else:
                idiom_classes.add(head)
                rows.append(Row(head, section, "", cls, counterpart, "raise", "top", "call", "V3", note, where))
            continue
        cname = head.split(":")[0]
        if cname != "Scene":
            continue  # the methods of a class that is itself an idiom raise with it
        for n in f[5].split():
            rows.append(_method_row(section, head, n, cls, counterpart, _form(section, head, note), where, "Scene"))

    # -- the supporting vocabulary --------------------------------------------------------
    def class_receivers(n: str) -> list[str]:
        owned = set(owners_of.get(n, []))
        out = []
        if owned & BASES:
            out.append("Mobject")
        if "Scene" in owned or n in scene_own:
            out.append("Scene")
        if "Animation" in owned:
            out.append("Animation")
        if not out:
            out = [f"class:{o}" for o in sorted(owned) if o in explicit and o not in idiom_classes
                   and explicit[o][2] != "excluded" and _c3(explicit[o][3])]
        return out

    for section, _, f, where in _lines("classification-vocabulary.txt"):
        family, cls, builder, counterpart, note, names = f[0], f[1], f[2], f[3], f[4], f[5].split()
        if not _c3(builder) or cls != "general":
            continue
        form = _form(section, family, note)
        for n in names:
            if (section, family, n) in O.SKIP:
                continue
            if section == "methods":
                recv = class_receivers(n) or [O.FAMILY_RECEIVER.get(family)]
                for r in recv:
                    if r is not None:
                        rows.append(_method_row(section, family, n, cls, counterpart, form, where, r))
            elif section == "animate":
                rows.append(_row(section, family, n, cls, counterpart, form, where, "animate", "call", "V3-M3"))
            elif section == "names":
                rows.append(_row(section, family, n, cls, counterpart, form, where, "top",
                                 "get" if n == "config" else "call", "V3"))
            elif section == "config":
                rows.append(_row(section, family, n, cls, counterpart, form, where, "config", "get", "V3"))
            elif section == "hooks":
                base, hook = n.split(".")
                recv = {"scene": "Scene", "animation": "Animation", "mobject": "Mobject"}[base]
                rows.append(_row(section, family, hook, cls, counterpart, form, where, f"subclass:{recv}", "define",
                                 "V3", kept_name=n))
    for section, family, n, recv, child, form in O.EXTRA:
        rows.append(Row(n, section, family, "same", "same name", "raise", recv, "call", child, form, "owners.py"))
    return _dedupe(rows)


def _row(section, family, n, cls, counterpart, form, where, receiver, access, child, kept_name=None) -> Row:
    k = _kept(section, family, kept_name or n)
    if k is not None:
        return Row(n, section, family, cls, counterpart, "kept", receiver, access, k[0], k[1], where)
    return Row(n, section, family, cls, counterpart, "raise", receiver, access,
               child if receiver in INSTALLED else _pending(receiver), form, where)


def _method_row(section, family, n, cls, counterpart, form, where, receiver) -> Row:
    access = O.ATTRIBUTES.get(n, "call")
    return _row(section, family, n, cls, counterpart, form, where, receiver, access, "V3")


def _pending(receiver: str) -> str:
    if receiver.startswith("class:"):
        name = receiver[len("class:"):]
        for section, family, f, _ in _lines("classification-classes.txt"):
            if f[0] == name:
                return _class_child(section, family, name)
    return {"animate": "V3-M3", "tracker": "V3-M3", "camera": "V7"}[receiver]


def _dedupe(rows: list[Row]) -> list[Row]:
    """One row per name and receiver: the first, in file order (a name a later file or
    family lists again, such as a Scene method both files classify, is answered once)."""
    seen, out = set(), []
    for r in rows:
        k = (r.receiver, r.name)
        if k in seen:
            continue
        seen.add(k)
        out.append(r)
    return out


def render(rows: list[Row]) -> str:
    out = [
        '"""The SDK\'s rows of the C3 coverage classification. Generated by',
        "python/palladion/compat/regen.py from docs/doperpowers/ledgers/p1-c3-coverage/ and",
        'compat/owners.py; do not edit: regenerate."""',
        "",
        "from palladion.compat.row import Row",
        "",
        "ROWS = (",
    ]
    for r in rows:
        out.append(f"    Row({r.name!r}, {r.section!r}, {r.family!r}, {r.cls!r}, {r.counterpart!r}, {r.check!r}, "
                   f"{r.receiver!r}, {r.access!r}, {r.child!r},")
        out.append(f"        {r.form!r},")
        out.append(f"        {r.where!r}),")
    out += [")", ""]
    return "\n".join(out)


if __name__ == "__main__":
    TARGET.write_text(render(generate()))
    print(f"wrote {TARGET}")
