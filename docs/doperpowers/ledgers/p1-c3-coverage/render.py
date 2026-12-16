#!/usr/bin/env python3
"""Join inventory.json, the three classification files and usage.json into the coverage
table, and refuse to write it unless the classification is complete and consistent.

    python3 -I render.py            # writes ../2026-12-05-p1-c3-coverage.md; exit 1 on any gap
    python3 -I render.py --check    # the checks alone

The checks are C3's acceptance clause "no entry is unclassified", made mechanical:
  1. every class and rate function of the inventory has exactly one classification;
  2. every classified name exists in the inventory (nothing stale, nothing invented);
  3. every own method of every camera and scene class is in exactly one family;
  4. every supporting name in use (usage.json) is in exactly one family of its section,
     and every name a family lists is one the pinned release defines;
  5. a class is one of same, better, general, excluded; `better` and `excluded` carry a
     note, `general` names a mechanism this file defines, and a builder is a Phase 1
     child that can be routed to.
Standard library only; reads nothing outside this directory.
"""
from __future__ import annotations

import json
import sys
from collections import Counter, defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "2026-12-05-p1-c3-coverage.md"
CLASSES = ("same", "better", "general", "excluded")
BUILDERS = {"C3", "C2", "C5", "C3+C5", "C2+C5", "C2+C4", "-"}

# The general Palladion mechanisms a `general` entry may name, with what each is.
MECHANISMS = {
    "expr": "traced expressions: a property, a control point or a plotted function is an expression over trackers, time, runtime inputs and other nodes' values, evaluated by the engine; no Python runs per frame (root I2)",
    "bake": "build-time bake: a Python function that cannot be traced is sampled once at build into a resource of the package (root I2, closure)",
    "tween": "property tweens: `mob.animate.<method>(...)`, a leaf of the timeline that takes a node from its value at that time to the state the method describes",
    "timeline": "the timeline: a tree of sequential and parallel groups anchored to narration cues, whose leaves are animations with Manim's default run times (root I1, I3)",
    "morph": "the morph: `ReplacementTransform` and its kin, their points aligned by Manim's rule, computed at build from static geometry (a morph of glyphs differs from Manim's between its ends: the `ReplacementTransform` row); presence passes from the source node to the target",
    "warp": "the pointwise map: a function of a point (and of progress) traced into an expression and applied to a path's control points as Manim applies it",
    "trim": "the path range: the visible stretch of a path by Manim's proportion of curves (arc length is opt-in)",
    "path": "the path API: Manim's point-building methods on a path node, which keep its curve segmentation; points may be expressions",
    "layout": "placement and containers: Manim's placement arithmetic on base values, `mob.always.<placement>` to follow a node the timeline moves (continuous anchoring), and flex and grid containers solved at build",
    "group": "a collection: an ordered set of nodes that owns nothing, as Manim's groups are, so a node may be in several; what it is told, its members do",
    "points": "a point-cloud node: many dots drawn from one array. They are 2D marks (`C2`); a point cloud placed in a 3D scene is drawn through Tier 1 (`C5`)",
    "camera": "the camera node: a 2D frame or a 3D camera whose position, size, orientation and lens are properties with tracks",
    "embed": "embedding and radiometric domain (root I4): where a node is drawn (`Screen`, in the world, as a curve in 3D) and whether it is lit, as properties of the node",
    "view": "an inset view. For 2D content it is an instance of the same draws, transformed and clipped to the inset's frame (`C2`), so vectors are drawn sharp at any zoom where Manim copies pixels: deliberately better. A 3D scene through a second camera is a second view rendered into a layer (`C4`, with `C5`'s renderer)",
    "theme": "scene arguments and theme tokens: frame size, background, default styles, fonts",
    "compose": "a composition written in the scene from entries of this table: shapes, paths, text and their animations",
}


def fail(errors: list[str]) -> None:
    for e in errors:
        print("coverage:", e, file=sys.stderr)
    raise SystemExit(1)


def rows(path: Path):
    """(section, fields) for each entry line of a classification file."""
    section = None
    for n, line in enumerate(path.read_text().splitlines(), 1):
        if line.startswith("## "):
            section = line[3:].strip()
        elif line.strip() and not line.startswith("#"):
            yield section, [f.strip() for f in line.split("|")], f"{path.name}:{n}"


def judged(fields, where, errors, family=False):
    """Validates class, builder, counterpart and note of one entry or family."""
    need = 6 if family else 5
    if len(fields) != need:
        errors.append(f"{where}: {len(fields)} fields, expected {need}")
        return None
    _, cls, builder, counterpart, note = fields[:5]
    if cls not in CLASSES:
        errors.append(f"{where}: class {cls!r}")
    if builder not in BUILDERS or (cls == "excluded") != (builder == "-"):
        errors.append(f"{where}: builder {builder!r} for class {cls!r}")
    if cls in ("better", "excluded") and not note:
        errors.append(f"{where}: a {cls} entry states its difference or reason")
    if cls == "general" and counterpart not in MECHANISMS and not counterpart[:1].isupper():
        errors.append(f"{where}: general entry names no mechanism or counterpart ({counterpart!r})")
    if cls == "excluded" and counterpart != "-":
        errors.append(f"{where}: an excluded entry has no counterpart")
    return {"class": cls, "builder": builder, "counterpart": counterpart, "note": note, "where": where}


def main() -> None:
    errors: list[str] = []
    inv = json.loads((HERE / "inventory.json").read_text())
    usage = json.loads((HERE / "usage.json").read_text())
    for s in ("public", "owner"):
        if s not in usage:
            fail([f"usage.json has no {s!r} record: run census.py over both sets"])
    P, O = usage["public"], usage["owner"]

    def used(field, name):
        return P[field].get(name, [0, 0]), O[field].get(name, [0, 0])

    # ---- 1, 2: classes and rate functions
    by_name = defaultdict(list)
    for c in inv["classes"]:
        by_name[c["name"]].append(c)
    explicit: dict[str, dict] = {}
    for section, f, where in rows(HERE / "classification-classes.txt"):
        j = judged(f, where, errors)
        if j is None:
            continue
        if f[0] in explicit:
            errors.append(f"{where}: {f[0]} classified twice")
        explicit[f[0]] = {**j, "section": section}
    inv_names = set(by_name) | {r["name"] for r in inv["rate_functions"]}
    for name in explicit:
        if name not in inv_names:
            errors.append(f"{explicit[name]['where']}: {name} is not in the inventory")

    def classify_class(c):
        name = c["name"]
        if name in explicit:
            return explicit[name]
        if c["category"] == "mobject" and name.startswith("OpenGL"):
            twin = name[len("OpenGL"):]
            if twin in explicit and explicit[twin]["class"] != "excluded":
                t = explicit[twin]
                return {**t, "note": f"the OpenGL renderer's twin of `{twin}`; one renderer here, so `{t['counterpart'] if t['class'] != 'general' else twin}` serves and the prefixed name raises the diagnostic that says so",
                        "where": "rule: OpenGL twin"}
        return None

    def classify_rate(r):
        name = r["name"]
        if name in explicit:
            return explicit[name]
        if name.startswith("ease_"):
            return {"class": "same", "builder": "C3", "counterpart": name, "note": "", "where": "rule: ease_*"}
        return None

    table = {"mobject": [], "animation": [], "rate": []}
    for c in inv["classes"]:
        if c["category"] in ("mobject", "animation"):
            j = classify_class(c)
            if j is None:
                errors.append(f"unclassified {c['category']}: {c['module']}.{c['name']}")
                continue
            table[c["category"]].append((c, j))
    for r in inv["rate_functions"]:
        j = classify_rate(r)
        if j is None:
            errors.append(f"unclassified rate function: {r['name']}")
            continue
        table["rate"].append((r, j))

    # ---- 3: cameras and scenes with their own methods
    cam = {c["name"]: c for c in inv["classes"] if c["category"] in ("camera", "scene")}
    cam_class: dict[str, dict] = {}
    cam_family: dict[str, list] = defaultdict(list)
    for section, f, where in rows(HERE / "classification-cameras.txt"):
        head = f[0]
        if ":" in head:
            cname, fam = (x.strip() for x in head.split(":", 1))
            j = judged(f, where, errors, family=True)
            if j is None:
                continue
            names = f[5].split()
            cam_family[cname].append({**j, "family": fam, "names": names})
        else:
            j = judged(f, where, errors)
            if j is not None:
                cam_class[head] = {**j, "section": section}
    for cname in set(cam_class) | set(cam_family):
        if cname not in cam:
            errors.append(f"classification-cameras.txt: {cname} is not a camera or scene class of the inventory")
    for cname, c in cam.items():
        if cname not in cam_class:
            errors.append(f"unclassified {c['category']} class: {cname}")
        own = {m["name"] for m in c["methods"]}
        seen = Counter(n for fam in cam_family.get(cname, []) for n in fam["names"])
        for n in sorted(own - set(seen)):
            errors.append(f"unclassified method: {cname}.{n}")
        for n, k in sorted(seen.items()):
            if n not in own:
                errors.append(f"{cname}.{n} is classified but {cname} defines no such public method")
            if k > 1:
                errors.append(f"{cname}.{n} is in {k} families")

    # ---- 4: supporting vocabulary in use
    kinds = usage["top_level_kinds"]
    cat = {}
    for c in inv["classes"]:
        cat.setdefault(c["name"], c["category"])
    rates = {r["name"] for r in inv["rate_functions"]}
    in_use = {
        "methods": {n for n in set(P["methods"]) | set(O["methods"])},
        "animate": {n for n in set(P["animate"]) | set(O["animate"]) if n != "(other)"},
        "config": {n for n in set(P["config"]) | set(O["config"]) if n != "(other)"},
        "hooks": set(P["hooks"]) | set(O["hooks"]),
        "names": {n for n in set(P["names"]) | set(O["names"]) if n not in cat and n not in rates},
    }
    defined = {
        "methods": set(usage["method_owners"]),
        "animate": set(usage["method_owners"]),
        "config": None,   # the census wrote only keys the release's config object has
        "hooks": None,    # fixed list, keyed by Manim's class categories
        "names": set(kinds),
    }
    families: dict[str, list] = defaultdict(list)
    for section, f, where in rows(HERE / "classification-vocabulary.txt"):
        j = judged(f, where, errors, family=True)
        if j is None:
            continue
        if section not in in_use:
            errors.append(f"{where}: unknown section {section!r}")
            continue
        families[section].append({**j, "family": f[0], "names": f[5].split()})
    for section, want in in_use.items():
        seen = Counter(n for fam in families[section] for n in fam["names"])
        for n in sorted(want - set(seen)):
            errors.append(f"unclassified {section} name in use: {n}")
        for n, k in sorted(seen.items()):
            if k > 1:
                errors.append(f"{section}: {n} is in {k} families")
            if n not in want:
                if defined[section] is not None and n not in defined[section]:
                    errors.append(f"{section}: {n} is listed but the pinned release defines no such name")
                elif defined[section] is None:
                    errors.append(f"{section}: {n} is listed but is not in use in either set")

    if errors:
        fail(errors)
    counts = {k: Counter(j["class"] for _, j in v) for k, v in table.items()}
    print("classified:", {k: dict(v) for k, v in counts.items()},
          "| cameras and scenes:", len(cam), "classes,", sum(len(c["methods"]) for c in cam.values()), "methods",
          "| in use:", {k: len(v) for k, v in in_use.items()})
    if "--check" in sys.argv:
        return
    write(inv, usage, table, cam, cam_class, cam_family, families, in_use, used)


def write(inv, usage, table, cam, cam_class, cam_family, families, in_use, used) -> None:
    P, O = usage["public"], usage["owner"]

    def cell(s: str) -> str:
        return s.replace("|", "\\|")

    def use(field, name) -> str:
        (p, pf), (o, of) = used(field, name)
        return f"{p:,} | {o:,}"

    L: list[str] = []
    a = L.append
    a("# C3 — Manim CE coverage table (generated)")
    a("")
    a("> **Cites:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C3`, "
      "`parent-pin: bf6a92ff22769076a5c2358c0e332e0dcc0ecef1 "
      "(sha256:0d0ff7c9d4dcffb3fb738f078c65a888f620ccd98862aa09aa13e1a2de129122)`. "
      "This file is generated by `p1-c3-coverage/render.py`; edit the classification files there, never this file.")
    a("")
    a("## What this is")
    a("")
    a(f"Every public `Mobject` and `Animation` subclass, rate function, camera class and scene class of "
      f"**Manim CE {inv['manim_version']}**, each with one classification, as `C3`'s acceptance asks "
      f"(root `I1`, Coverage; owner's ruling of 2026-12-07). The list is read from the release itself: "
      f"`inventory.py` imports every module of the installed wheel ({inv['modules_imported']} modules; "
      f"wheel `RECORD` SHA-256 `{inv['wheel_record_sha256']}`, each `.py` file checked against it) and lists "
      f"what it defines. Modules that did not import there: "
      + (", ".join(f"`{m}`" for m in sorted(inv["modules_failed"])) or "none")
      + " (documentation and test helpers that need packages a render does not; none defines a class listed here).")
    a("")
    a("**Classes of entry.**")
    a("")
    a("- **same** — a counterpart of the same name gives the same result in the default theme: the look and the motion Manim CE gives, judged as `A3`'s parity bullet says.")
    a("- **better** — a counterpart gives a deliberately different result; the note names the difference.")
    a("- **general** — no class of that name; a general Palladion mechanism expresses it, named in the Counterpart column and defined below. The Manim name raises a diagnostic that names the form to write.")
    a("- **excluded** — it puts nothing in a video; the note gives the reason.")
    a("")
    a("**Naming rule.** A Palladion name equals Manim's where the picture and what the Python handle stands for are both the same. "
      "Where Manim's meaning rests on mutable state (`Transform` leaving the first object wearing the second's shape, targets, saved states, updaters, `play`), "
      "the mechanism has its own name and the Manim name is a diagnosed idiom (root `I1`: a call that looks like Manim's and means something else invites wrong assumptions).")
    a("")
    a("**Builder** is the Phase 1 child that builds the entry: `C3` here; `C2` for text, SVG, image and point-cloud entries, planar booleans and 2D inset views; "
      "`C5` for 3D entries and the 3D camera; `C4`, with `C5`'s renderer, for a 3D scene shown through a second camera (rulings of the Phase 1 composite's session, 2026-12-07). "
      "`C3`'s coverage acceptance closes when the routed entries have landed there.")
    a("")
    a("**Signature defaults** in the animation table are what the constructor declares. Some constructors compute their defaults from the subject "
      "(`Write` runs 1 s for fewer than 15 drawn members and 2 s otherwise); a counterpart takes what Manim computes, not what it declares.")
    a("")
    a(f"**Use** is how often a name occurs in real scenes: the public corpus of `S2` ({P['units']:,} Manim CE source units from {len(json.loads((HERE / 'public-repos.json').read_text())['repos'])} repositories at the commits `public-repos.json` lists) "
      f"and the owner's {O['stats']['videos']} videos ({O['units']:,} units), as totals over each set. It orders the work and the parity scenes, not the extent. "
      "A method name is counted wherever it is reached, whatever the receiver, so a name several classes share carries one count.")
    a("")
    a("**Mechanisms** a `general` entry names:")
    a("")
    for k, v in MECHANISMS.items():
        a(f"- `{k}` — {v}.")
    a("")

    def summary(rowsets):
        c = Counter(j["class"] for _, j in rowsets)
        b = Counter(j["builder"] for _, j in rowsets if j["builder"] != "-")
        return (", ".join(f"{c[k]} {k}" for k in CLASSES if c[k]) + "; built by "
                + ", ".join(f"`{k}` {v}" for k, v in sorted(b.items())))

    a("## Summary")
    a("")
    a("| Section | Entries | Classification |")
    a("|---|---|---|")
    a(f"| Mobjects | {len(table['mobject'])} | {summary(table['mobject'])} |")
    a(f"| Animations | {len(table['animation'])} | {summary(table['animation'])} |")
    a(f"| Rate functions | {len(table['rate'])} | {summary(table['rate'])} |")
    nm = sum(len(c['methods']) for c in cam.values())
    a(f"| Camera and scene classes | {len(cam)} classes, {nm} own methods | every class and method classified below |")
    a(f"| Supporting vocabulary in use | {len(in_use['methods'])} method and attribute names, {len(in_use['names'])} other top-level names, "
      f"{len(in_use['animate'])} `.animate` methods, {len(in_use['config'])} `config` keys, {len(in_use['hooks'])} overridden hooks | every name in a family below |")
    a("")
    a("No entry is unclassified: `render.py` refuses to write this file otherwise, and refuses a classified name the release does not define.")
    a("")

    def class_table(title, key, field_use=True):
        a(f"## {title}")
        a("")
        a("| Name | Class | Builder | Counterpart | Public use | Owner use | Note |")
        a("|---|---|---|---|---|---|---|")
        rs = sorted(table[key], key=lambda cj: (-(used("names", cj[0]["name"])[0][0] + used("names", cj[0]["name"])[1][0]), cj[0]["name"]))
        for c, j in rs:
            extra = ""
            if key == "animation":
                extra = f"signature defaults: rate `{c['rate_func']}`" + (f", run time {c['run_time']}" if c.get("run_time") else "") + \
                    (f", lag ratio {c['lag_ratio']}" if c.get("lag_ratio") not in (None, "0", "0.0") else "")
            if key == "mobject" and not c["top_level"]:
                extra = f"reached as `{c['module']}.{c['name']}`"
            if key == "rate" and not c["top_level"]:
                extra = "reached as `rate_functions." + c["name"] + "`"
            note = "; ".join(x for x in (j["note"], extra) if x)
            cp = "—" if j["counterpart"] == "-" else f"`{j['counterpart']}`"
            a(f"| `{c['name']}` | {j['class']} | {'—' if j['builder'] == '-' else j['builder']} | {cp} | {use('names', c['name'])} | {cell(note)} |")
        a("")

    class_table("A. Mobjects", "mobject")
    class_table("B. Animations", "animation")
    class_table("C. Rate functions", "rate")

    a("## D. Cameras and scenes")
    a("")
    a("Each camera and scene class, then every public method or property the class itself defines, by family.")
    a("")
    for cname in sorted(cam, key=lambda n: (cam[n]["category"], n)):
        c, j = cam[cname], cam_class[cname]
        cp = "—" if j["counterpart"] == "-" else f"`{j['counterpart']}`"
        a(f"### `{cname}` ({c['category']}) — {j['class']}, {j['builder']}, {cp}")
        a("")
        a(cell(j["note"]) + f" Public use {use('names', cname).replace(' | ', ', owner use ')}.")
        a("")
        if cam_family.get(cname):
            a("| Family | Class | Builder | Counterpart | Methods | Note |")
            a("|---|---|---|---|---|---|")
            for fam in cam_family[cname]:
                cp = "—" if fam["counterpart"] == "-" else f"`{fam['counterpart']}`"
                a(f"| {fam['family']} | {fam['class']} | {'—' if fam['builder'] == '-' else fam['builder']} | {cp} | "
                  + ", ".join(f"`{n}`" for n in fam["names"]) + f" | {cell(fam['note'])} |")
            a("")

    a("## E. Supporting vocabulary in use")
    a("")
    a("The names real scenes use beside the classes above, so that translating a scene meets no construct without a counterpart. "
      "Listed: every such name that occurs in either set. Use is public, then owner.")
    a("")
    titles = {"methods": "Methods and attributes", "animate": "Methods called on `.animate`", "names": "Other top-level names",
              "config": "`config` keys", "hooks": "Overridden hooks"}
    for section in ("methods", "animate", "names", "config", "hooks"):
        a(f"### {titles[section]}")
        a("")
        a("| Family | Class | Builder | Counterpart | Names (public use / owner use) | Note |")
        a("|---|---|---|---|---|---|")
        for fam in families[section]:
            names = sorted(fam["names"], key=lambda n: (-(used(section, n)[0][0] + used(section, n)[1][0]), n))
            shown = ", ".join(f"`{n}` {used(section, n)[0][0]:,}/{used(section, n)[1][0]:,}" for n in names)
            cp = "—" if fam["counterpart"] == "-" else f"`{fam['counterpart']}`" if fam["counterpart"] != "same name" else "same name"
            a(f"| {fam['family']} | {fam['class']} | {'—' if fam['builder'] == '-' else fam['builder']} | {cp} | {shown} | {cell(fam['note'])} |")
        a("")
        other = (P[section].get("(other)", [0, 0])[0], O[section].get("(other)", [0, 0])[0]) if section in ("animate", "config") else None
        if other and any(other):
            a(f"Not listed: {other[0]:,} public and {other[1]:,} owner occurrences of names the pinned release does not define "
              "(methods of classes the scenes define themselves), counted without their names.")
            a("")

    a("## Reproduce")
    a("")
    a("From `docs/doperpowers/ledgers/p1-c3-coverage/`, with an interpreter that has exactly `manim==0.20.1`:")
    a("")
    a("```")
    a("<venv>/bin/python -I inventory.py                      # the release's vocabulary -> inventory.json")
    a("./fetch_public.sh public-repos.json <dir>              # the public corpus at S2's commits, read only")
    a("C3_SOURCES=<dir> OWNER_ROOT=<owner set> <venv>/bin/python -I census.py   # totals -> usage.json")
    a("python3 -I render.py                                   # checks, then this file")
    a("```")
    a("")
    a("`census.py` writes only names the pinned release defines, as totals over a whole set, and refuses to write a record holding any other name; "
      "the owner's scripts are read where they lie and nothing of them is copied.")
    a("")
    OUT.write_text("\n".join(L))
    print("wrote", OUT.relative_to(HERE.parent.parent.parent.parent), f"({len(L)} lines)")


if __name__ == "__main__":
    main()
