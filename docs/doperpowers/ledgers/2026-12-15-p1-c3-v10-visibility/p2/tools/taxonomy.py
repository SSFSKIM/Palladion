"""Builds classes.json: every raise site of python/palladion grouped into refusal classes.

Usage: python3 -I taxonomy.py <checkout> <raises.json> <out.json>
A class is (file, function qualname, exception type, code or clause): the key the census
reads from an exception's traceback (the last frame inside palladion) and the exception
object itself. `kind` names the family; `admit` the drawing path behind the guard (the
measurement switch's form) or null with `why`."""
import json, re, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import shape  # noqa: E402

INFRA = ("client/", "runner/", "ir/", "generation/", "narration/", "vocabulary.py")
ARG_TYPES = {"ValueError", "TypeError", "KeyError", "AttributeError", "LookupError", "OverflowError",
             "IndexError", "AssertionError", "RuntimeError", "Exception", "FileNotFoundError", "ImportError",
             "SystemExit", "Warning"}
GUARD_FN = re.compile(r"(^|[._])(_?check|_?refuse|refuse_|_?guard|_admit|admitted|_?validate|_reject|keeps_z|"
                      r"uncollapsed|_stands_alone|_one_band|_end_node|_framed|own_scale|_placed_by|depth)", re.I)
NO_ADMIT_CODES = {
    "MANIM_IDIOM": "a Manim idiom the SDK names instead of drawing: the call has no SDK meaning to draw",
    "BAKE_MAKES_MOBJECT": "a baked call makes an object the package has no node for: nothing would draw it",
    "BAKE_NEEDS_RUNNER": "a harness state, not a case: the census builds bake scenes with both builder runs",
    "BAKE_EDITS_UPDATERS": "a baked call edits the updater lists the bake itself runs: no recorded value stands for it",
    "TYPESET_INVALID": "the typesetter has no measure for the request: no glyphs exist to draw",
}


def exc_type(row):
    c = row["callee"] or ""
    if c.startswith("WAITING["):
        return "WaitsForV3_" + c[9:-2]
    if c == "_inadmissible":
        return "Inadmissible"
    if c in ("_diagnostic", "bake._diagnostic"):
        return "DiagnosticError"
    if c in ("idioms.IdiomError",):
        return "IdiomError"
    if row["form"] == "reraise":
        return "<re-raise>"
    if row["form"] == "object" and c[:1].isupper() and "." not in c and "[" not in c:
        return c
    if row["form"] == "object" or c.endswith("(...)") or c[:1].islower() or c.startswith("self.") or c.startswith("_"):
        return "<built elsewhere: " + c + ">"
    return c.split(".")[-1]


def kind_of(row, t):
    f = row["file"]
    if t == "DiagnosticError" and f in ("palladion/runner/measure.py",):  # the typesetter's verdicts on a scene
        return f"diagnostic:{row['code']}"
    if f.startswith(tuple("palladion/" + p for p in INFRA)):
        return "infrastructure"
    if f.startswith("palladion/compat/") or row["code"] == "MANIM_IDIOM" or t == "IdiomError":
        return "idiom"
    if t.startswith("WaitsForV3"):
        return "waits-for-v3"
    if t == "Inadmissible":
        return f"updater-admission-clause-{row['clause']}"
    if t in ("DiagnosticError", "SolveRefused", "RequestRefused"):
        return f"diagnostic:{row['code']}"
    if t == "UpdaterRefused":
        return "updater-refused"
    if t in ("OwnerRefused", "ModelStopped", "OrderRefused", "Unmodelled", "ManimRaises"):
        return f"scene-list:{t}"
    if t in ("NotImplementedError", "_ZRefused", "_NotAFrameMethod"):
        return "not-implemented"
    if t == "<re-raise>" or (row["form"] == "object" and not (row["callee"] or "").endswith("(...)")
                             and not (row["callee"] or "").startswith(("self.", "_"))):
        return "re-raise"
    if t.startswith("<"):
        return "built-elsewhere"
    if t in ARG_TYPES:
        return "argument-or-internal"
    return "other:" + t


def admit_of(row, k, sh):
    fn = row["qualname"]
    if k == "infrastructure":
        return None, "infrastructure or asset/request validation: not a refusal of drawn content"
    if k == "idiom":
        return None, NO_ADMIT_CODES["MANIM_IDIOM"]
    if k == "waits-for-v3":
        return None, "a seam whose answer needs a read of V3's compile that is not built: nothing computes the value"
    if k == "updater-admission-clause-2":
        return None, "the updater's carrier has no node on a written tree: nothing would draw its writes"
    if k.startswith("diagnostic:") and row["code"] in NO_ADMIT_CODES:
        return None, NO_ADMIT_CODES[row["code"]]
    if k == "re-raise":
        return None, ("re-raises a caught exception (its traceback keeps the original raise site, whose class it lands "
                      "in) or raises a held object (the census reads its class at runtime)")
    if "a bake does not draw yet" in row["template"]:
        return None, "live play copies: a bake does not draw them yet"
    if sh is None:
        return None, "no shape read"
    if sh["jump"] is not None:
        form = f"jump to line {sh['jump']} (the statement after the guard's {sh['via']} block)"
    elif sh["via"] == "For":
        form = "continue the enclosing loop (jump to its header)"
    elif sh["via"] in ("function",) and not sh["returns_value"]:
        form = f"return None from {fn} (the raise ends it, and it returns no value)"
    else:
        return None, f"no statement follows the raise inside {sh['via']}, and {fn} returns a value: nothing to take"
    if k == "argument-or-internal":
        return {"switch": form, "static": True}, ("an argument or internal-state check: Manim raises too or the value "
                                                  "has no meaning; switchable, presumed no drawing path until measured")
    if k == "not-implemented" and not GUARD_FN.search(fn):
        return {"switch": form, "static": True}, ("a lowering's refusal inside the lowering: the switch tests whether "
                                                  "the code after it draws; presumed none until measured")
    return {"switch": form, "static": True}, "a guard in front of a drawing path: the switch takes the path it protects"


def main(root, raises, out):
    rows = json.load(open(raises))
    shapes = shape.sites(root)
    classes = {}
    for r in rows:
        t = exc_type(r)
        disc = r["code"] if r["code"] is not None else (r["clause"] if r["clause"] is not None else "")
        cid = f"{r['file']}::{r['qualname']}::{t}" + (f"[{disc}]" if disc != "" else "")
        k = kind_of(r, t)
        sh = shapes.get((r["file"], r["line"]))
        admit, why = admit_of(r, k, sh)
        c = classes.setdefault(cid, {"id": cid, "file": r["file"], "function": r["qualname"], "type": t,
                                     "code": r["code"], "clause": r["clause"], "kind": k, "sites": []})
        c["sites"].append({"line": r["line"], "template": r["template"], "admit": admit, "why": why})
    for c in classes.values():
        adm = [s for s in c["sites"] if s["admit"]]
        c["admit_path"] = "switch per site" if adm else None
        c["why"] = c["sites"][0]["why"] if len({s["why"] for s in c["sites"]}) == 1 else \
            "; ".join(sorted({s["why"] for s in c["sites"]}))
        c["measured"] = None  # filled by the census and the sample
    doc = {"head": "b60c79f4b2afe792c97d384d2b0f03a6495f7ad6",
           "key": "file (under python/) :: function qualname :: exception type [code | admission clause]; a case's "
                  "class is read from its exception: the last traceback frame inside palladion gives file, "
                  "function and line, the object gives type, code (DiagnosticError) and clause (Inadmissible)",
           "admit": "null: no drawing path sits behind the guard (verdict 'no admit path'); otherwise each site's "
                    "switch form, a harness monkeypatch at the raise site (a line jump or a return), static until "
                    "the census reaches the class",
           "classes": sorted(classes.values(), key=lambda c: c["id"])}
    import tomllib
    doc["engine_note"] = ("engine rejections are classed by the registry code pld-ir build prints; every registry "
                          "code of severity error is listed (an SDK-raised DiagnosticError uses the same registry)")
    for f in sorted((Path(root) / "cpp" / "ir" / "diagnostics").glob("*.toml")):
        for code, e in tomllib.loads(f.read_text()).items():
            if e["severity"] != "error":
                continue
            why = "the check is in the C++ engine: a Python switch cannot pass it"
            doc["classes"].append({"id": f"engine::pld-ir build::{code}", "file": f"cpp/ir/diagnostics/{f.name}",
                                   "function": "pld-ir build", "type": "engine rejection", "code": code,
                                   "clause": None, "kind": "engine",
                                   "sites": [{"line": None, "template": e["summary"], "admit": None, "why": why}],
                                   "admit_path": None, "why": why, "measured": None})
    Path(out).write_text(json.dumps(doc, indent=1))
    import collections
    print(len(classes), "classes;", collections.Counter(c["kind"].split(":")[0] for c in classes.values()))
    print("admit path:", sum(1 for c in classes.values() if c["admit_path"]), "none:",
          sum(1 for c in classes.values() if not c["admit_path"]))


if __name__ == "__main__":
    main(*sys.argv[1:])
