"""Regenerates `table.py`, the SDK's rows of the coverage classification (C3 AD3).

    python3 python/palladion/compat/regen.py

Reads the classification files, the release's inventory and method owners from
`docs/doperpowers/ledgers/p1-c3-coverage/` and this directory's `owners.py`, and writes
one row for each C3 name at each place it is written. Every in-scope row of the
classification (builder C3, class not `excluded`) ends with a check:

- `construct`: a `same` or `better` class under its counterpart name constructs;
- `call`: a rate function, called; `name`: a supporting name, importable;
- `has`: a `same` method or attribute is at its receiver;
- `raise`: a `general` name raises MANIM_IDIOM where it is written; `bare`: `Mobject()`, an
  empty `Group`, beside `Mobject(node)`, the wrapper;
- `hook`: a `general` hook raises where its subclass is used;
- `kept`: a `general` name the SDK keeps for its counterpart is at its receiver;
- `covered`: a method only an idiom class defines, answered by that class's raise (a
  class another composite builds answers through that composite, the row's child);
- `interim`: a name whose counterpart is not built yet raises MANIM_FORM_UNSUPPORTED where
  it is written, naming the form that builds today (`owners.INTERIM`).

A row this cannot place (no receiver, no child, a raising row with no form) is an error,
so the table cannot silently leave a row out. The table is committed, so the SDK reads
nothing outside `python/` at run time; a test fails when it no longer matches.
Standard library only.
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

BASES = {"Mobject": "Mobject", "VMobject": "Mobject", "Scene": "Scene", "Animation": "Animation"}
INSTALLED = {"top", "Mobject", "Scene", "Animation", "config", "subclass:Scene", "subclass:Animation",
             "subclass:Mobject"}


class Unplaced(Exception):
    """A row of the classification that owners.py does not place."""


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


def _form(section: str, family: str, name: str, note: str) -> str:
    example = O.EXAMPLES.get((section, family, name)) or O.EXAMPLES.get((section, family))
    if not example:
        return note
    return f"{note.rstrip('.')}. For example: {example}" if note else example


class _Classes:
    """The release's classes as the classification places them."""

    def __init__(self):
        self.rows: dict[str, tuple] = {}
        for section, family, f, where in _lines("classification-classes.txt"):
            self.rows[f[0]] = (section, family, *f[1:5], where)
        self.idioms = {n for n, e in self.rows.items() if e[2] == "general" and not _kept(e[0], e[1], n)}

    def child(self, name: str) -> str:
        if name in O.NAME_CHILD:
            return O.NAME_CHILD[name]
        section, family = self.rows[name][:2]
        return O.FAMILY_CHILD[(section, family)]

    def receiver_class(self, name: str) -> str | None:
        """A vocabulary class standing for the release's `name`: a C3 class, not an idiom."""
        name = name[len("OpenGL"):] if name.startswith("OpenGL") else name
        name = O.CLASS_ALIAS.get(name, name)
        e = self.rows.get(name)
        if e is None or e[2] == "excluded" or not _c3(e[3]) or name in self.idioms:
            return None
        return name


def generate() -> list[Row]:
    rows: list[Row] = []
    inv = json.loads((SOURCE / "inventory.json").read_text())
    owners_of = json.loads((SOURCE / "usage.json").read_text())["method_owners"]
    C = _Classes()

    def child_of(receiver: str, default: str) -> str:
        if receiver.startswith("class:") and receiver in O.RECEIVER_CHILD:
            return O.RECEIVER_CHILD[receiver]
        if receiver.startswith("class:"):
            return C.child(receiver[len("class:"):])
        return O.RECEIVER_CHILD.get(receiver, default)

    def add(name, section, family, cls, counterpart, check, receiver, access, child, form, where):
        child = O.ROW_CHILD.get((receiver, name), (child,))[0]
        if check in ("raise", "bare", "hook") and not form.strip():
            raise Unplaced(f"{where}: {name} raises with no form to write (owners.EXAMPLES)")
        rows.append(Row(name, section, family, cls, counterpart, check, receiver, access, child, form, where))

    # -- classes and rate functions -----------------------------------------------------
    for name, (section, family, cls, builder, counterpart, note, where) in C.rows.items():
        if not _c3(builder) or cls == "excluded":
            continue
        child = C.child(name)
        if cls in ("same", "better"):
            check = "call" if section == "rate_functions" else "construct"
            add(name, section, family, cls, counterpart, check, "top", "call", child, note, where)
        elif (k := _kept(section, family, name)) is not None:
            add(name, section, family, cls, counterpart, "kept", "top", "call", k[0], k[1], where)
        else:
            check = "bare" if name == "Mobject" else "raise"
            add(name, section, family, cls, O.COUNTERPART.get(name, counterpart), check, "top", "call", "V3",
                _form(section, family, name, note), where)
    for c in inv["classes"]:  # every other OpenGL class: its Cairo twin's (render.py's rule)
        name = c["name"]
        if c["category"] != "mobject" or not name.startswith("OpenGL") or name in C.rows:
            continue
        twin = C.rows.get(name[len("OpenGL"):])
        if twin is None or twin[2] == "excluded" or not _c3(twin[3]):
            continue
        serves = twin[4] if twin[2] != "general" else name[len("OpenGL"):]
        form = (f"the OpenGL renderer's twin of `{name[len('OpenGL'):]}`; one renderer here, so `{serves}` serves "
                "and the prefixed name raises the diagnostic that says so")
        add(name, "mobjects", "OpenGL twin", twin[2], serves, "raise", "top", "call", "V3", form, "rule: OpenGL twin")
    for r in inv["rate_functions"]:  # every ease_* function (render.py's rule)
        if r["name"].startswith("ease_") and r["name"] not in C.rows:
            add(r["name"], "rate_functions", "", "same", r["name"], "call", "top", "call", "V3", "", "rule: ease_*")

    # -- where a method is written --------------------------------------------------------
    scene_own: set[str] = set()
    cam_rows = list(_lines("classification-cameras.txt"))
    for _, _, f, _ in cam_rows:
        if f[0].startswith("Scene:"):
            scene_own.update(f[5].split())

    def receivers(n: str, family: str, where: str) -> list[str]:
        owned = {o for o in owners_of.get(n, []) if o != "..."}
        out = [BASES[o[len("OpenGL"):] if o.startswith("OpenGL") else o] for o in sorted(owned)
               if (o[len("OpenGL"):] if o.startswith("OpenGL") else o) in BASES]
        if n in scene_own:
            out.append("Scene")
        out = list(dict.fromkeys(out))
        if out:
            return out
        if n in O.ATTRIBUTE_RECEIVER:
            r = O.ATTRIBUTE_RECEIVER[n]
            return [r] if isinstance(r, str) else list(r)
        classes = sorted({c for o in owned if (c := C.receiver_class(o)) is not None})
        if classes:
            return [f"class:{c}" for c in classes]
        if family in O.FAMILY_RECEIVER:
            return [O.FAMILY_RECEIVER[family]]
        idiom_owners = sorted((o for o in owned if o in C.idioms), key=lambda o: (o.startswith("OpenGL"), o))
        if idiom_owners:  # written only on a class that is itself an idiom: its raise covers it
            return [f"covered:{idiom_owners[0]}"]
        raise Unplaced(f"{where}: no receiver for {n!r} (owners.ATTRIBUTE_RECEIVER or FAMILY_RECEIVER)")

    def access(n: str) -> str:
        return O.ACCESS.get(n) or ("get" if not owners_of.get(n) else "call")

    def vocab_row(section, family, n, cls, counterpart, note, where, receiver):
        if receiver.startswith("covered:"):
            owner = receiver[len("covered:"):]
            builder = C.rows[owner][3]
            add(n, section, family, cls, owner, "covered", "top", "call", "V3" if _c3(builder) else builder,
                f"a method of `{owner}`, which raises itself", where)
            return
        k = _kept(section, family, n)
        if k is not None:
            add(n, section, family, cls, counterpart, "kept", receiver, access(n), child_of(receiver, k[0]), k[1],
                where)
        elif cls == "general":
            child = "V3" if receiver in INSTALLED else child_of(receiver, "V3")
            add(n, section, family, cls, counterpart, "raise", receiver, access(n), child,
                _form(section, family, n, note), where)
        else:
            default = O.NAME_CHILD.get(n) or O.FAMILY_CHILD.get((section, family))
            if default is None:
                raise Unplaced(f"{where}: no child for family {family!r} (owners.FAMILY_CHILD)")
            child = O.NAME_CHILD.get(n) or child_of(receiver, default)
            add(n, section, family, cls, counterpart, "has", receiver, access(n), child, note, where)

    # -- camera and scene classes, and their own methods ---------------------------------
    for section, _, f, where in cam_rows:
        head, cls, builder, counterpart, note = f[:5]
        if not _c3(builder) or cls == "excluded":
            continue
        if ":" not in head:
            if (k := _kept(section, head, None)) is not None:
                add(head, section, "", cls, counterpart, "kept", "top", "call", k[0], k[1], where)
            else:
                C.idioms.add(head)
                add(head, section, "", cls, counterpart, "raise", "top", "call", "V3", note, where)
            continue
        cname = head.split(":")[0]
        receiver = O.CAMERA_RECEIVER.get(cname)
        if receiver is None:
            raise Unplaced(f"{where}: no receiver for {cname}'s methods (owners.CAMERA_RECEIVER)")
        for n in f[5].split():
            vocab_row(section, head, n, cls, counterpart, note, where, receiver)

    # -- the supporting vocabulary --------------------------------------------------------
    for section, _, f, where in _lines("classification-vocabulary.txt"):
        family, cls, builder, counterpart, note, names = f[0], f[1], f[2], f[3], f[4], f[5].split()
        if not _c3(builder) or cls == "excluded":
            continue
        for n in names:
            if section == "methods":
                for r in receivers(n, family, where):
                    vocab_row(section, family, n, cls, counterpart, note, where, r)
            elif section == "animate":
                vocab_row(section, family, n, cls, counterpart, note, where, "animate")
            elif section == "names":
                if cls == "general":
                    vocab_row(section, family, n, cls, counterpart, note, where, "top")
                else:
                    target = n if counterpart == "same name" else counterpart
                    add(n, section, family, cls, target, "name", "top", "get", O.FAMILY_CHILD[(section, family)],
                        note, where)
            elif section == "config":
                vocab_row(section, family, n, cls, counterpart, note, where, "config")
            elif section == "hooks":
                base, hook = n.split(".")
                recv = f"subclass:{ {'scene': 'Scene', 'animation': 'Animation', 'mobject': 'Mobject'}[base] }"
                k = _kept(section, family, n)
                if k is not None:
                    add(hook, section, family, cls, counterpart, "kept", recv, "define", k[0], k[1], where)
                elif n in O.HOOKS_AT_USE:
                    add(hook, section, family, cls, counterpart, "hook", recv, "define", "V3",
                        _form(section, family, n, note), where)
                else:
                    raise Unplaced(f"{where}: hook {n} is neither kept nor diagnosed at use (owners.py)")
    for section, family, n, recv, child, form in O.EXTRA:
        add(n, section, family, "same", "same name", "raise", recv, "call", child, form, "owners.py")
    return _interim(_dedupe(rows), _places(C, cam_rows))


def _places(C: _Classes, cam_rows: list) -> dict[tuple[str, str], Row]:
    """Where the classification puts each name another child builds (its builder not C3): a
    class or scene class at `top`, a scene or camera class's own method at `Scene` (an author's
    scene is the SDK's `Scene`; the scene class's family where both list it), each as an
    `interim` row whose child is that builder."""
    out: dict[tuple[str, str], Row] = {}
    for name, (section, family, cls, builder, counterpart, _, where) in C.rows.items():
        if cls != "excluded" and not _c3(builder):
            out[("top", name)] = Row(name, section, family, cls, counterpart, "interim", "top", "call", builder, "",
                                     where)
    for section, _, f, where in cam_rows:
        head, cls, builder, counterpart = f[:4]
        if cls == "excluded" or _c3(builder):
            continue
        if ":" not in head:
            out[("top", head)] = Row(head, section, "", cls, counterpart, "interim", "top", "call", builder, "", where)
        else:  # a scene class's family places its method before a camera's of the same name
            scene = head.split(":")[0].endswith("Scene")
            for n in f[5].split():
                if scene or ("Scene", n) not in out:
                    out[("Scene", n)] = Row(n, section, head, cls, counterpart, "interim", "Scene", "call", builder,
                                            "", where)
    return out


def _interim(rows: list[Row], places: dict[tuple[str, str], Row]) -> list[Row]:
    """Each row `owners.INTERIM` names, refused until built: its check `interim`, its form the
    entry's. A name with no row of C3's (another child builds it) gets one where the
    classification places it (`_places`), after C3's rows. An entry that names neither is an
    error, as is one on a row that already raises."""
    left = dict(O.INTERIM)
    out = []
    for r in rows:
        form = left.pop((r.receiver, r.name), None)
        if form is not None:
            if r.check not in ("construct", "has"):
                raise Unplaced(f"{r.where}: owners.INTERIM names {r.name!r} at {r.receiver!r}, whose row is "
                               f"{r.check!r}, not one that builds")
            r = r._replace(check="interim", form=form)
        out.append(r)
    for key, form in list(left.items()):
        if key in places:
            out.append(places[key]._replace(form=left.pop(key)))
    if left:
        raise Unplaced(f"owners.INTERIM names no row: {sorted(left)}")
    return out


def _dedupe(rows: list[Row]) -> list[Row]:
    """One row per name and receiver: the first, in file order (a Scene method both the
    cameras and the vocabulary file classify is answered once, as the cameras file has it)."""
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
        out.append(f"    Row({r.name!r}, {r.section!r}, {r.family!r}, {r.cls!r}, {r.counterpart!r}, {r.check!r},")
        out.append(f"        {r.receiver!r}, {r.access!r}, {r.child!r},")
        out.append(f"        {r.form!r},")
        out.append(f"        {r.where!r}),")
    out += [")", ""]
    for name, text in O.TEXTS.items():  # texts exported beside the rows (owners.TEXTS)
        out += ["", f"{name} = {text!r}", ""]
    return "\n".join(out)


if __name__ == "__main__":
    TARGET.write_text(render(generate()))
    print(f"wrote {TARGET}")
