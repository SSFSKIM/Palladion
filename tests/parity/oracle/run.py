"""The oracle's host driver and comparator (C3 V10, oracle step 2, 2026-12-13).

The comparator (`compare`, pure: no Manim, no SDK) takes a case's release record (`release.py`) and its SDK record
(`adapter.py`) and gives one row:

- `equal`; `differs` (a concrete SDK answer the release contradicts; `kind` says how); `unknown` (the SDK answers
  `Unknown`, or the comparison cannot be made: `frame-count`, the SDK's frames not the release's, counted apart);
- `failure`: the compile aborted (`TIME_VARYING_READ`, a `RuntimeError`, any undeclared exception) or the engine
  rejected a wire the SDK accepted (V3's 1c);
- `refused` (a declared SDK refusal, by its type), `refused-undeclared` (a refusal raised as an undeclared type
  whose message `UNDECLARED` names, by its label) and `unspellable` (a constructor refusing an argument of the
  release spelling), each reported apart; `release-refused` where both sides refuse; `harness` where either
  recorder failed (never a refusal).

A row's `key` is its mismatch kind (`differs:order`, `failure:RuntimeError`, ...); its `signature` adds a
failure's message (masked), and is what pick.py groups by, the shrinker keeps and a golden is checked against.

The list adapter's names: the release's drawn mobjects by the case's names (a copy `x'n` as `x'`, an unnamed
mobject `?`), the SDK's drawn nodes by key, a morph's own node (`<key>.morph`) as its subject (Manim morphs the
subject itself) and a fade-transform's copy (`<key>.target.<i>`, a matching transform's `<key>.part.<i>.target.<j>`)
as its target's copy (`t'`); a family morph's pairs (`<key>.morph.<i>`, the adapter's `morph_groups`) as the
subject's members in order, `unknown:morph-pairs` where they cannot be matched; `?` entries are left out on both
sides. Frames compared: every frame, inside plays too, on what paints (`shown`). Where the two
sides draw different counts of frames (the SDK on the exact clock against Manim's arithmetic), each item of the root
`Sequential` is compared from its own start over the frames both draw (`_segments`): a difference there is
`differs`; items of unequal length and no difference are `unknown:frame-count`.

Driver (on palladion-cpu, every start through the gate script):
    python3 run.py pipeline --cases c.jsonl --head <tree>/python --adapter list --out <dir> \
        --manim <venv python> --sdk-python "<tools/env> python3" --pld-ir <exe> [--workers 16]
    python3 run.py compare --release r.jsonl --sdk s.jsonl --cases c.jsonl --adapter list --out rows.jsonl
    python3 pick.py rows.jsonl pick.jsonl keys.json      (one case per (row, message) signature, the lowest seed)
    python3 run.py goldens --shrunk shrunk.jsonl --cases c.jsonl --release r.jsonl --sdk s.jsonl --adapter list \
        --head <sha> --seeds 1-50000 --tally tally.json --pick pick.jsonl --keys keys.json \
        [--root <tree>/python=python ...]
        (shrink.py's cases re-recorded by both sides at the head: one golden per signature; refuses a golden that
        lost its signature or still holds a host path)
    python3 run.py replay --head <tree>/python --sdk-python "<tools/env> python3" --pld-ir <exe> [--adapter list]
        (each golden's case recorded fresh at a head against its stored release record: a report, exits 0)

The pipeline reuses `<out>/release.jsonl` only where its sidecar `release.jsonl.meta` binds it to these cases, this
grammar version and this recorder.
"""

from __future__ import annotations

import argparse
import collections
import hashlib
import json
import re
import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import grammar  # noqa: E402


# ---- names
def _release_name(n: str) -> str:
    if "#" in n:
        return "?"
    return n.split("'")[0] + "'" if "'" in n else n


def _sdk_name(k: str, case: dict, keys: dict) -> str:
    if k in case["objects"]:
        return k
    parts = k.split(".")
    if parts[0] in keys:  # `<key>.morph`, `<key>.target.<i>`, and a matching transform's `<key>.part.<i>.<...>`
        _cls, src, tgt = keys[parts[0]]
        if "target" in parts[1:]:
            return tgt + "'"
        if parts[-1] == "morph":
            return src
    return "?"


def _frames(rle, n):
    out, cur = [], ""
    it = {f: v for f, v in rle}
    for k in range(n):
        cur = it.get(k, cur)
        out.append(cur)
    return out


def kind_of(got: list, want: list) -> str:
    if got == want:
        return "match"
    return "order" if sorted(got) == sorted(want) else "presence"


# ---- the comparator
# Refusals the SDK raises as an undeclared type (C3, 2026-12-13): a closed map from the exception's type and a
# signature of its message to the row's label. Anything of these types outside the map is a failure.
UNDECLARED = (
    ("ValueError", "which is never on screen: add it", "Manim's implicit add on play (AD17's territory)"),
    ("TypeError", "in a Succession that maps its members' time", "a Succession that maps its members' time"),
)


def undeclared(type_: str | None, msg: str | None) -> str | None:
    """The label of a refusal of an undeclared type that `UNDECLARED` names, else None."""
    for t, sig, label in UNDECLARED:
        if type_ == t and sig in (msg or ""):
            return label
    return None


def compare(case: dict, rel: dict, sdk: dict, adapter: str) -> dict:
    row = {"id": case["id"], "label": sdk.get("label")}
    rs, ss = rel.get("status"), sdk.get("sdk")
    if rs == "harness" or ss == "harness":
        return {**row, "row": "harness", "key": "harness", "why": rel.get("error") if rs == "harness" else sdk.get("msg")}
    if ss == "failure" and sdk.get("phase") != "build":
        label = undeclared(sdk.get("type"), sdk.get("msg"))
        if label is not None:
            ss = "refused-undeclared"
            sdk = {**sdk, "type": label}
    if ss in ("failure", "refused", "unspellable", "refused-undeclared"):
        why = {"type": sdk.get("type"), "phase": sdk.get("phase"), "msg": sdk.get("msg")}
        if ss != "failure" and rs == "refused":
            return {**row, "row": "release-refused", "key": "release-refused", **why}
        return {**row, "row": ss, "key": f"{ss}:{sdk.get('type')}", **why}
    if rs == "refused":
        return {**row, "row": "differs", "key": "differs:the release refuses", "why": rel.get("error")}
    if ss == "unknown":
        return {**row, "row": "unknown", "key": "unknown", "why": sdk.get("why")}
    return (_compare_list if adapter == "list" else _compare_spans)(case, rel, sdk, row)


def _segments(case, rel, sdk):
    """Pairs of frame ranges `(release [a, b), SDK [c, d))`, one per item of the root `Sequential`, each aligned
    at its own start; None where the release's steps and the SDK's root children do not pair up.

    The compile puts a hold child of its own before every `.at`-pinned item of a `Sequential`. A play's root pin
    is the release's leading wait (`pin-wait`), paired with that hold, or, for a pin already passed (`pin-late`,
    no wait), the release's empty step, against which the hold (empty too, where the two agree) is consumed. A
    play of one item pinned `.at` is pinned on the root too (`grammar.sdk_text`), while the release waits inside
    its play: the hold and the item pair with the play's one step. A root `.until` has no hold to pair with."""
    steps = rel["steps"][len(case.get("setup", [])):]
    kids = sdk.get("children")
    if kids is None:
        return None
    out, i, j, prev = [], 0, 0, 0

    def take(ops, n_kids):
        nonlocal i, j, prev
        if i >= len(steps) or steps[i][0] not in ops or j + n_kids > len(kids):
            return False
        (a, b), (c, d) = steps[i][1:], (kids[j][0], kids[j + n_kids - 1][1])
        if c != prev or any(kids[k][1] != kids[k + 1][0] for k in range(j, j + n_kids - 1)):
            return False  # an SDK child the release has no step for
        out.append(((a, b), (c, d)))
        i, j, prev = i + 1, j + n_kids, d
        return True
    for st in case["timeline"]:
        if st["op"] != "play":
            if not take((st["op"],), 1):
                return None
            continue
        pin, items = st.get("pin"), st["items"]
        if pin:
            if "at" not in pin or not take(("pin-wait", "pin-late"), 1) or not take(("play",), 1):
                return None
            continue
        inner = items[0].get("pin") if len(items) == 1 else None
        if not take(("play",), 2 if inner and "at" in inner else 1):
            return None
    if case.get("tail") and not take(("wait",), 1):
        return None
    return out if i == len(steps) and j == len(kids) else None


def _leaves(name: str, objects: dict) -> list:
    """A named object's family members that draw, in family order (a VGroup's members, recursively)."""
    sp = objects.get(name)
    if sp is None:
        return []
    if sp["cls"] == "VGroup":
        return [x for c in sp["of"] for x in _leaves(c, objects)]
    return [name]


def _morph_pairs(case, sdk, keys) -> tuple[dict, set]:
    """The SDK's family morphs drawn pair by pair (`<key>.morph.<i>`, the adapter's `morph_groups`) by the
    release's names: pair i is the subject's i-th drawing member, as Manim morphs the subject's family member by
    member; and the drawn keys whose correspondence cannot be established (a pair count that is not the subject's
    member count, or a group `<key>.morph` drawn whole under a subject of several members), which make the row
    `unknown`."""
    names, unsure = {}, set()
    groups = sdk.get("morph_groups") or {}
    for key, (_cls, src, _tgt) in keys.items():
        leaves = _leaves(src, case["objects"])
        g = f"{key}.morph"
        kids = groups.get(g)
        if kids is not None:
            if len(kids) == len(leaves):
                names.update(zip(kids, leaves))
            else:
                unsure.update(kids)
            unsure.add(g)  # the group itself is never drawn by the adapter; drawn whole, it is not a leaf
        elif len(leaves) != 1:
            unsure.add(g)
    return names, unsure


def _compare_list(case, rel, sdk, row):
    n, e = rel["frames"], sdk["frames"]
    keys = grammar.morph_keys(case)
    pairs, unsure = _morph_pairs(case, sdk, keys)
    want = [[x for x in (_release_name(y) for y in f.split(",") if y) if x != "?"] for f in _frames(rel["shown"], n)]
    sdk_frames = _frames(sdk["shown"], e)
    odd = sorted({y for f in sdk_frames for y in f.split(",") if y in unsure})
    if odd:
        return {**row, "row": "unknown", "key": "unknown:morph-pairs", "why": f"the SDK draws {odd}, whose pairs "
                "the release's family members cannot be matched with"}
    got = [[x for x in (pairs.get(y) or _sdk_name(y, case, keys) for y in f.split(",") if y) if x != "?"]
           for f in sdk_frames]
    segs = _segments(case, rel, sdk) if n != e else [((0, n), (0, e))]
    if segs is None:
        return {**row, "row": "unknown", "key": "unknown:frame-count", "why": f"the release draws {n} frames, the "
                f"SDK {e}, and its items do not pair with the release's steps"}
    short = []
    for (a, b), (c, d) in segs:
        if b - a != d - c:
            short.append([a, b, c, d])
        for i in range(min(b - a, d - c)):
            kd = kind_of(got[c + i], want[a + i])
            if kd != "match":
                return {**row, "row": "differs", "key": f"differs:{kd}", "frame": a + i, "sdk_frame": c + i,
                        "release": want[a + i], "sdk": got[c + i], "segments_of_another_length": short}
    if short:
        return {**row, "row": "unknown", "key": "unknown:frame-count", "why": f"items drawn for another count of "
                f"frames (release [a, b), SDK [c, d)): {short}"}
    return {**row, "row": "equal", "key": "equal"}


def _runs(v):
    return {f for a, b in v for f in range(a, b)}


def _compare_spans(case, rel, sdk, row):
    ans = sdk.get("answers") or {}
    calls = rel["v3"]["calls"]
    parts, bad = [], []
    for n, a in ans.items():
        r = calls.get(n)
        if r is None:
            continue
        checks = []
        if not isinstance(a["spans"], dict):
            checks.append(("spans", [list(s[:2]) for s in a["spans"]], [s[:2] for s in rel["v3"]["spans"][n]]))
        if not isinstance(a["original"], dict):
            got = _runs(a["original"])
            want = set(r["pass"]) | set(r["zero"])
            checks.append(("original", sorted(got), sorted(want)))
            checks.append(("firsts", sorted(got & set(a["firsts"])), sorted(r["zero"])))
        if not isinstance(a["copies"], dict):
            checks.append(("copies", sorted(_runs(a["copies"])), sorted(r["copies"])))
        for what, g, w in checks:
            parts.append((n, what))
            if g != w:
                bad.append({"object": n, "part": what, "sdk": g, "release": w})
    unknown = [(n, p, a[p]["unknown"]) for n, a in ans.items() for p in ("spans", "original", "copies")
               if isinstance(a[p], dict)]
    base = {**row, "concrete": len(parts), "unknown_parts": len(unknown),
            "unknown_why": sorted({u[2][:120] for u in unknown})[:3]}
    if bad:
        return {**base, "row": "differs", "key": "differs:" + ",".join(sorted({b["part"] for b in bad})), "diffs": bad}
    if not parts:
        return {**base, "row": "unknown", "key": "unknown"}
    return {**base, "row": "equal", "key": "equal"}


def _load(path):
    out = {}
    for line in open(path):
        if not line.strip():
            continue
        d = json.loads(line)
        if "record" in d:
            d = d["record"]
        out[d["id"]] = d
    return out


def compare_files(cases_path, rel_path, sdk_path, adapter):
    cases = [json.loads(line) for line in open(cases_path) if line.strip()]
    rel, sdk = _load(rel_path), _load(sdk_path)
    return [compare(c, rel[c["id"]], sdk[c["id"]], adapter) for c in cases]


def signature(r: dict) -> str:
    """A row's (row, message) signature, what pick.py groups by and the shrinker keeps: a differing row's key; a
    failure's adds its message's signature (an engine rejection's diagnostic code; else the exception type and its
    first line with quoted names, numbers and sites masked)."""
    if r["row"] != "failure":
        return r["key"]
    msg = (r.get("msg") or "").strip()
    if r.get("type") == "engine rejection":
        m = re.search(r'"code"\s*:\s*"([A-Z_]+)"', msg)
        return f"{r['key']} | {m.group(1) if m else msg[:80]}"
    line = msg.splitlines()[-1] if r.get("phase") == "harness" else (msg.splitlines() or [""])[0]
    line = re.sub(r"\S*/\S*\.py:\d+:?\s*", "", line)
    line = re.sub(r"'[^']*'", "'_'", line)
    line = re.sub(r'"[^"]*"', '"_"', line)
    line = re.sub(r"<[^>]*>:\d+|\d+(\.\d+)?", "N", line)
    return f"{r['key']} | {line[:140]}"


CANDIDATES = "rows are candidates: check the case spells the same on both sides before filing"


def tally(rows):
    return dict(collections.Counter(r["key"] for r in rows).most_common())


# ---- the pipeline
def _sha256(path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:  # streamed: a release's records run to gigabytes
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def release_meta(cases_path) -> dict:
    """What a release records file is a function of: the cases, the grammar version, and the recorder."""
    return {"cases_sha256": _sha256(cases_path), "grammar": grammar.GRAMMAR_VERSION,
            "recorder_sha256": _sha256(HERE / "release.py")}


def release_cached(rel: Path, meta: dict) -> bool:
    """Whether `rel` holds the release's records of these cases: complete (release.py renames it into place only
    once every case is written) and bound to them by its sidecar `<rel>.meta`, which holds `meta` and the records'
    own digest (so records another run wrote over the path are not taken for these)."""
    side = rel.with_name(rel.name + ".meta")
    if not (rel.exists() and side.exists()):
        return False
    try:
        stored = json.loads(side.read_text())
    except ValueError:
        return False
    if not isinstance(stored, dict):
        return False
    return {k: stored.get(k) for k in meta} == meta and stored.get("records_sha256") == _sha256(rel)


def release_step(a, rel: Path) -> bool:
    """The release's records of `a.cases` at `rel`, recorded unless cached; True where recorded now."""
    meta = release_meta(a.cases)
    if release_cached(rel, meta):
        return False
    side = rel.with_name(rel.name + ".meta")
    side.unlink(missing_ok=True)
    subprocess.run([a.manim, "-I", "-W", "ignore", str(HERE / "release.py"), "--cases", a.cases, "--out",
                    str(rel), "--workers", str(a.workers)], check=True)
    side.write_text(json.dumps({**meta, "records_sha256": _sha256(rel)}) + "\n")
    return True


def pipeline(a):
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    rel, sdk, rows = out / "release.jsonl", out / f"sdk.{a.adapter}.jsonl", out / f"rows.{a.adapter}.jsonl"
    t0 = time.perf_counter()
    recorded = release_step(a, rel)
    t1 = time.perf_counter()
    cmd = shlex.split(a.sdk_python) + ["-W", "ignore", str(HERE / "adapter.py"), "--head", a.head, "--adapter",
                                       a.adapter, "--cases", a.cases, "--out", str(sdk), "--workers",
                                       str(a.workers), "--clock", a.clock]
    if a.pld_ir:
        cmd += ["--pld-ir", a.pld_ir]
    subprocess.run(cmd, check=True)
    t2 = time.perf_counter()
    got = compare_files(a.cases, rel, sdk, a.adapter)
    with open(rows, "w") as f:
        for r in got:
            f.write(json.dumps(r, separators=(",", ":")) + "\n")
    print(json.dumps({"release": "recorded" if recorded else "cached", "release_wall": round(t1 - t0, 2),
                      "sdk_wall": round(t2 - t1, 2), "rows": tally(got), "note": CANDIDATES}))


# ---- replaying the goldens at another head
def replay_report(goldens: list, fresh: dict, roots=None) -> list:
    """Per golden, its stored row's key and signature against the row its stored release record gives with the SDK
    record `fresh[case id]` (recorded at another head; scrubbed with `roots` as the goldens were)."""
    out = []
    for g in goldens:
        cid = g["case"]["id"]
        was = (g["row"]["key"], signature(g["row"]))
        sdk = fresh.get(cid)
        if sdk is None:
            now = ("missing", "the adapter wrote no record")
        else:
            row = compare(g["case"], g["release"], scrub(sdk, roots), g["adapter"])
            now = (row["key"], signature(row))
        out.append({"golden": g["id"], "adapter": g["adapter"], "key": was[0], "signature": was[1],
                    "new_key": now[0], "new_signature": now[1], "changed": now != was})
    return out


def replay(a, goldens_dir: Path | None = None) -> list:
    """Every golden's case recorded fresh on the SDK side at `a.head` (adapter.py), compared with the golden's stored
    release record: a report of each golden's row then and now, not an assertion."""
    gs = [json.loads(p.read_text()) for p in sorted((goldens_dir or GOLDENS).glob("oracle_*.json"))]
    if a.adapter:
        gs = [g for g in gs if g["adapter"] == a.adapter]
    groups: dict = {}
    for g in gs:  # the clock each was recorded on, where its record says
        groups.setdefault((g["adapter"], g["sdk"].get("clock") or a.clock), []).append(g)
    fresh = {}
    with tempfile.TemporaryDirectory() as d:
        for n, ((adapter, clock), group) in enumerate(sorted(groups.items())):
            cp, sp = Path(d) / f"c{n}.jsonl", Path(d) / f"s{n}.jsonl"
            cp.write_text("".join(json.dumps(g["case"]) + "\n" for g in group))
            cmd = shlex.split(a.sdk_python) + ["-W", "ignore", str(HERE / "adapter.py"), "--head", a.head,
                                               "--adapter", adapter, "--cases", str(cp), "--out", str(sp),
                                               "--workers", str(a.workers), "--clock", clock]
            if a.pld_ir:
                cmd += ["--pld-ir", a.pld_ir]
            subprocess.run(cmd, check=True)
            fresh.update(_load(sp))
    report = replay_report(gs, fresh, default_roots() + [(str(Path(a.head).resolve()), "python")])
    for r in report:
        print(f"{r['golden']:22s} {'CHANGED' if r['changed'] else 'same   '}  stored {r['key']} || {r['signature']}")
        if r["changed"]:
            print(f"{'':31s}now    {r['new_key']} || {r['new_signature']}")
    print(json.dumps({"head": a.head, "goldens": len(report), "changed": sum(r["changed"] for r in report),
                      "note": CANDIDATES}))
    return report


def _tally_rows(t: dict) -> dict:
    """A tally as `compare` and `pipeline` print it ({"rows": ..., "note": ...}) or bare ({row key: count})."""
    rows = t["rows"] if isinstance(t.get("rows"), dict) else t
    if not all(isinstance(v, int) for v in rows.values()):
        raise SystemExit("--tally: not a tally of row keys to counts")
    return rows


# ---- the goldens' writer
GOLDENS = HERE / "goldens"
MANIFEST = HERE / "manifest.json"
REPO = HERE.parents[2]
# what a host path leaves behind, by its shape, not its first directory's name (refused in a golden): an absolute
# path of two segments or more after a boundary (a space, a quote, a backtick, a bracket, `=`, `:`, `,`, `;`), a
# home-relative one, a file:// URI. A ratio `a/b` or a URL's `//host/...` is not one.
_LEAK = re.compile(r"(?:(?:^|(?<=[\s\"'`(\[{=:,;]))(?:/[^\s/\"'`]+/|~/)[^\s\"'`]*)|file://[^\s\"'`]*"
                   # quoted or backticked: an absolute path to the closing delimiter, spaces and one segment included;
                   # the opening delimiter (or a Python literal prefix such as bytes' `b` before it) follows no word
                   # character, so `'dir'/f` is not one, and a `//host` URL is not one
                   r"|(?<!\w)(?:[bBrRuUfF]{1,2})?(?:\"/(?!/)[^\"\n]+\"|'/(?!/)[^'\n]+'|`/(?!/)[^`\n]+`)", re.M)
_SEG = r"(?:[^\s/\"'()]+/)*?"  # a path's leading segments (no spaces: a root with spaces is named in `roots`)
_START = r"(?:(?<![\w.~/-])/|^)"  # a path's start, or the text's start where a diagnostic was cut from its front
_GENERIC = [
    (re.compile(_START + r"(?:private/)?(?:tmp|var/folders/[^\s/]+/[^\s/]+/T)/tmp[^\s/\"']*"), "<tmp>"),
    (re.compile(_START + _SEG + r"(tests/parity/oracle)(?=/|$|[^\w.-])"), r"\1"),
    (re.compile(_START + _SEG + r"(site-packages)(?=/)"), r"\1"),
    (re.compile(_START + _SEG + r"(lib/python\d+(?:\.\d+)?)(?=/)"), r"\1"),
    (re.compile(_START + _SEG + r"(python)(?=/palladion(?:/|$|[^\w.-]))"), r"\1"),
]


def default_roots() -> list:
    """This checkout's oracle directory and `python/` tree, as the repository's paths."""
    return [(str(HERE), "tests/parity/oracle"), (str(REPO / "python"), "python")]


def _root_rules(roots) -> list:
    rules = []
    for root, label in sorted(roots, key=lambda r: -len(r[0])):  # the longest first: a tree inside another
        root = root.rstrip("/")
        rules.append((re.compile(r"(?<![\w.~/-])" + re.escape(root) + r"(?=/|$|[^\w.-])"), label))
    return rules


def _cut(v: str, roots) -> str:
    """A known root cut off by a diagnostic's truncation: the text's end a prefix of it, or its start a suffix."""
    for root, label in roots:
        root = root.rstrip("/")
        for k in range(len(root) - 1, 1, -1):
            head = root[:k]
            if v.endswith(head) and "/" in head[1:] and (len(v) == k or v[-k - 1] in " \t\n\"'(=:,["):
                return v[:-k] + "<path cut>"
        for k in range(len(root) - 1, 1, -1):
            tail = root[-k:]
            if v.startswith(tail) and "/" in tail and (len(v) == k or v[k] == "/" or not re.match(r"[\w.-]", v[k])):
                return label + v[k:]
    return v


def scrub(v, roots=None):
    """Host paths as the repository's (goldens are public): each known root (`roots`, `[(path, label)]`, this
    checkout's by default: `default_roots`) at a path boundary as its label; then, wherever a path holds them, the
    oracle's directory as `tests/parity/oracle`, a `python/palladion` tree as `python/palladion`, a library's
    `site-packages` and `lib/pythonX.Y`, and a temporary directory as `<tmp>`; a root a truncation cut as
    `<path cut>`. What this does not reach, `host_path` finds."""
    roots = default_roots() if roots is None else list(roots)
    if isinstance(v, str):
        for rx, label in _root_rules(roots):
            v = rx.sub(lambda _m, label=label: label, v)
        for rx, rep in _GENERIC:
            v = rx.sub(rep, v)
        return _cut(v, roots)
    if isinstance(v, list):
        return [scrub(x, roots) for x in v]
    if isinstance(v, dict):
        return {k: scrub(x, roots) for k, x in v.items()}
    return v


def host_path(v) -> str | None:
    """The first string in `v` (any JSON value) still holding an absolute host path, or None."""
    if isinstance(v, str):
        m = _LEAK.search(v)
        return v[max(0, m.start() - 20):m.end() + 40] if m else None
    if isinstance(v, list):
        return next((h for h in map(host_path, v) if h), None)
    if isinstance(v, dict):
        return next((h for h in map(host_path, [*v.keys(), *v.values()]) if h), None)
    return None


# account and host names that identify no one, and that a golden's own vocabulary uses (`root` is a grammar term,
# `build` a phase): not checked as a host's words
_GENERIC_NAMES = {"root", "build", "runner", "admin", "user", "localhost", "localhost.localdomain"}


def host_literals(roots=()) -> tuple[list, list]:
    """What this host's bytes look like, taken from the running environment: (substrings, words).

    The substrings are the prefixes `/Users/` and `/home/`, and, each without a trailing slash and both as written
    and resolved: $HOME, the checkout (as this file was reached, and resolved), the temp directory and every
    --root given. The words are the user name, the host name (short and full) and the FQDN, matched as whole tokens,
    case-insensitively; a word under 3 characters, all digits, or generic (`_GENERIC_NAMES`) is left out, as it
    would match ordinary text and identifies no one."""
    import getpass
    import os
    import socket
    paths = {os.path.expanduser("~"), str(REPO), str(Path(os.path.abspath(__file__)).parents[3]),
             tempfile.gettempdir(), *(r for r, _ in roots)}
    subs = {"/Users/", "/home/"}
    for p in paths:
        for q in (p, os.path.realpath(p) if p else p):
            q = (q or "").rstrip("/")
            if q:
                subs.add(q)
    words = set()
    try:
        words.add(getpass.getuser())
    except Exception:  # no user name to be had: nothing to check
        pass
    host = socket.gethostname()
    words |= {host, host.split(".")[0], socket.getfqdn()}
    words = {w for w in words if len(w) >= 3 and not w.replace(".", "").isdigit() and w.lower() not in _GENERIC_NAMES}
    return sorted(subs), sorted(words)


def exact_leak(v, literals) -> str | None:
    """The first of this host's literal values (`host_literals`) held by `v`, with its context, or None. `v` is the
    text to be written, or a JSON value (every string in it, keys included, as decoded, so an escape in the written
    form cannot split a literal). This, not `_LEAK`, is the guarantee that no host path or name reaches a committed
    byte: the regex is a best-effort normaliser that makes paths host-independent; it can miss a path's shape, but
    no host path is written without one of these literals in it."""
    if isinstance(v, list):
        return next((h for h in (exact_leak(x, literals) for x in v) if h), None)
    if isinstance(v, dict):
        return next((h for h in (exact_leak(x, literals) for x in [*v.keys(), *v.values()]) if h), None)
    if not isinstance(v, str):
        return None
    subs, words = literals
    for x in subs:
        i = v.find(x)
        if i >= 0:
            return v[max(0, i - 20):i + len(x) + 40]
    low = v.lower()
    for w in words:
        m = re.search(r"(?<![A-Za-z0-9_-])" + re.escape(w.lower()) + r"(?![A-Za-z0-9_-])", low)
        if m:
            return v[max(0, m.start() - 20):m.end() + 40]
    return None


def golden_id(cid: str) -> str:
    return re.sub(r"[^A-Za-z0-9_-]", "_", cid)


def write_goldens(a, goldens_dir: Path = GOLDENS, manifest: Path = MANIFEST) -> None:
    """One golden per shrunk case: its case re-recorded by both sides at `--head`, the row the comparator gives
    (recomputed here, so a test can ask the comparator for it again), and the shrink's provenance; the manifest
    gains the seeds run, the counts per row and the goldens. A golden whose recomputed row does not carry the
    (row, message) signature it was picked for (`pick_key`) is refused, as is any file still holding a host path."""
    shrunk = [json.loads(x) for x in open(a.shrunk) if x.strip()]
    picked = {r["id"]: r["pick_key"] for r in map(json.loads, open(a.pick)) } if a.pick else {}
    counts = json.load(open(a.keys)) if a.keys else {}
    cases, rels, sdks = (_load(p) for p in (a.cases, a.release, a.sdk))
    roots = default_roots() + [tuple(r.rsplit("=", 1)) for r in (getattr(a, "root", None) or [])]
    made, files = [], {}
    for sh in shrunk:
        cid = sh["case"]["id"]
        pick_key = sh.get("pick_key") or picked.get(sh["from"])
        if pick_key is None:
            raise SystemExit(f"{cid}: no pick_key (give --pick, or shrink.py's records, which carry it)")
        case = cases[cid]
        got = signature(compare(case, rels[cid], sdks[cid], a.adapter))
        if got != pick_key:
            raise SystemExit(f"{cid}: re-recorded signature {got!r}, picked for {pick_key!r}")
        rel, sdk = scrub(rels[cid], roots), scrub(sdks[cid], roots)
        row = compare(case, rel, sdk, a.adapter)
        if row["key"] != got.split(" | ")[0]:
            raise SystemExit(f"{cid}: the scrub changed the row: {row['key']!r}, not {got!r}")
        pick_key = signature(row)  # the picked signature, its paths as the scrubbed records write them
        g = {"id": golden_id(sh["from"]), "generator": "tests/parity/oracle/run.py", "grammar": case["version"],
             "head": a.head, "adapter": a.adapter, "from": sh["from"], "key": row["key"], "pick_key": pick_key,
             "cases_with_pick_key": counts.get(sh.get("pick_key") or picked.get(sh["from"])), "rounds": sh["rounds"],
             "case": case, "release": rel, "sdk": sdk, "row": row}
        name = f"oracle_{g['id']}.json"
        files[goldens_dir / name] = (g, json.dumps(g, indent=1, sort_keys=True) + "\n")
        made.append({"file": f"goldens/{name}", "from": sh["from"], "pick_key": g["pick_key"],
                     "cases": g["cases_with_pick_key"]})
    m = json.loads(manifest.read_text())
    lo, hi = (int(x) for x in a.seeds.split("-"))
    run_ = {"seeds": [lo, hi], "grammar": cases[next(iter(cases))]["version"], "head": a.head, "adapter": a.adapter,
            "rows": _tally_rows(json.load(open(a.tally))) if a.tally else {}}
    m["seeds_run"] = [r for r in m.get("seeds_run", []) if (r.get("seeds"), r.get("head"), r.get("grammar")) != ([lo, hi], a.head, run_["grammar"])]
    m["seeds_run"].append({k: v for k, v in run_.items() if k != "rows"})
    m["counts"] = {**m.get("counts", {}), f"{run_['grammar']} {a.head} {a.adapter} seeds {lo}-{hi}": run_["rows"]}
    m["goldens"] = sorted({g["file"]: g for g in m.get("goldens", []) + made}.values(), key=lambda g: g["file"])
    files[manifest] = (m, json.dumps(m, indent=1, ensure_ascii=False) + "\n")
    literals = host_literals(roots)
    for path, (obj, text) in files.items():  # every file checked, byte for byte, before any is written
        exact = exact_leak(text, literals) or exact_leak(obj, literals)
        if exact:
            raise SystemExit(f"{path.name}: a host path or name (a literal of this host) survives the scrub "
                             f"({exact!r}): name its root with --root PATH=LABEL; nothing written")
        leak = host_path(obj)
        if leak:
            raise SystemExit(f"{path.name}: a host path survives the scrub ({leak!r}): name its root with --root "
                             "PATH=LABEL; nothing written")
    goldens_dir.mkdir(exist_ok=True)
    for path, (_obj, text) in files.items():
        path.write_text(text)
    print(json.dumps({"goldens": len(made), "keys": sorted(g["pick_key"] or "-" for g in made)}, ensure_ascii=False))


# ---- acceptance of v1 (plan-v1 with V3's changes 1b, 1c, 3f): heads by role
OLD_A, OLD_B, SHRUNK = "148d2d75c", "2ff4674cd", "8f5b9cf0b"  # reads a17c742f and afeee00fb's heads; the shrunk head
STAGE_C, FIXED = "efeb50ef9", "3bbc16e96"  # stage C's head the read reviewed; its fix wave's tip


def acceptance(rows: dict) -> list:
    """[(ok, head, case, what)] from the named cases' rows at each head: `rows[(adapter, head)] = {id: row}`."""
    out = []

    def chk(adapter, head, cid, pred, what):
        r = rows.get((adapter, head), {}).get(cid)
        out.append((r is not None and pred(r), head, cid, what + ("" if r else " (no row)"), (r or {}).get("key")))
    for c in ("c1-subframe-remover-after-parallel", "c2a-subframe-then-fade-of-absent"):
        chk("list", STAGE_C, c, lambda r: r["row"] == "failure", "a failure (compile abort or engine rejection)")
    for c in ("c2b-replacement-then-subframe-remover", "c3a-unequal-introducers", "c3b-introducer-beside-remover",
              "c4-fadetransform-key-beside-introducer", "c5-foreground-reappend"):
        chk("list", STAGE_C, c, lambda r: r["row"] == "differs", "differs")
    for c in ("c1-subframe-remover-after-parallel", "c2a-subframe-then-fade-of-absent",
              "c2b-replacement-then-subframe-remover", "c3a-unequal-introducers", "c3b-introducer-beside-remover",
              "c4-fadetransform-key-beside-introducer", "c5-foreground-reappend"):
        chk("list", FIXED, c, lambda r: r["row"] == "equal", "equal, not refused")
    for c in ("s1-lagged-animate", "s2a-fadeout-unsuspended", "s2b-fadeout-in-branch", "s3-rotate-beside",
              "s4-ReplacementTransform", "s4-TransformMatchingShapes", "s4-FadeTransform", "s5-changespeed-fadein",
              "s5-changespeed-fadein-unsuspended", "s6-zero-duration-group"):
        chk("spans", OLD_A, c, lambda r: r["row"] == "differs", "differs on the head the read reviewed")
    chk("spans", OLD_A, "s7-time-varying-rate", lambda r: r["row"] == "failure", "a failure (TIME_VARYING_READ)")
    chk("spans", SHRUNK, "s7-time-varying-rate", lambda r: r["row"] == "unknown", "Unknown, the compile going on")
    chk("spans", OLD_A, "s8-harness-injected", lambda r: r["row"] == "harness", "a harness failure, not a refusal")
    chk("spans", OLD_A, "s9-valid-after-refused", lambda r: r["row"] != "harness", "played after a refused case")
    for c in ("s10-wrapper-root", "s11-my-parallel", "s11-my-sequential", "s12-alias"):
        chk("spans", OLD_B, c, lambda r: (r.get("concrete") or 0) > 0, "admission: concrete on the old head")
        chk("spans", SHRUNK, c, lambda r: r["row"] == "unknown", "admission: Unknown on the shrunk head")
    for c in ("s13-novel", "s14-rotate-vgroup", "s14-indicate-vgroup", "s15-nested-parallel", "s16-pinned-root",
              "s17a-pinned-first", "s17b-pinned-after-wait"):
        chk("spans", OLD_B, c, lambda r: r["row"] == "differs", "differs on the head the read reviewed")
    for cid, r in rows.get(("spans", SHRUNK), {}).items():
        if cid.startswith("s"):
            out.append((r["row"] != "differs", SHRUNK, cid, "no differing row on the shrunk head", r["key"]))
    return out


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    acc = sub.add_parser("accept", help="acceptance from named rows: --rows adapter:head:path ...")
    acc.add_argument("--rows", nargs="+", required=True)
    p = sub.add_parser("pipeline")
    for k in ("--cases", "--head", "--out", "--manim", "--sdk-python"):
        p.add_argument(k, required=True)
    p.add_argument("--adapter", choices=("list", "spans"), required=True)
    p.add_argument("--pld-ir")
    p.add_argument("--clock", choices=("exact", "manim", "auto"), default="auto",
                   help="the SDK side's frame clock (adapter.py's --clock); auto: manim unless the case pins an item")
    p.add_argument("--workers", type=int, default=16)
    c = sub.add_parser("compare")
    for k in ("--cases", "--release", "--sdk", "--out"):
        c.add_argument(k, required=True)
    c.add_argument("--adapter", choices=("list", "spans"), required=True)
    g = sub.add_parser("goldens", help="one golden per shrunk key, and the manifest's seeds and counts")
    for k in ("--shrunk", "--cases", "--release", "--sdk", "--head", "--seeds"):
        g.add_argument(k, required=True)
    g.add_argument("--adapter", choices=("list", "spans"), required=True)
    g.add_argument("--tally")
    g.add_argument("--pick", help="pick.py's picks: each golden's (row, message) key")
    g.add_argument("--keys", help="pick.py's counts per key")
    g.add_argument("--root", action="append", default=[], metavar="PATH=LABEL",
                   help="a host root the records name, written as LABEL (e.g. <tree>/python=python); this "
                        "checkout's oracle directory and python/ tree are known")
    rp = sub.add_parser("replay", help="each golden's case recorded fresh at a head, against its stored release "
                                       "record: a report (exits 0)")
    for k in ("--head", "--sdk-python"):
        rp.add_argument(k, required=True)
    rp.add_argument("--pld-ir")
    rp.add_argument("--adapter", choices=("list", "spans"), help="only the goldens of this adapter")
    rp.add_argument("--clock", default="exact", help="for a golden whose SDK record names no clock (recorded before "
                                                      "records named one, on the adapter's then default, exact)")
    rp.add_argument("--workers", type=int, default=4)
    a = ap.parse_args()
    if a.cmd == "replay":
        replay(a)
    elif a.cmd == "accept":
        rows = {}
        for spec in a.rows:
            adapter, head, path = spec.split(":", 2)
            rows[(adapter, head)] = {json.loads(x)["id"]: json.loads(x) for x in open(path) if x.strip()}
        res = acceptance(rows)
        for ok, head, cid, what, key in res:
            print(f"{'PASS' if ok else 'FAIL'}  {head}  {cid:42s} {what}  [{key}]")
        print("failures:", sum(not r[0] for r in res))
    elif a.cmd == "pipeline":
        pipeline(a)
    elif a.cmd == "goldens":
        write_goldens(a)
    else:
        rows = compare_files(a.cases, a.release, a.sdk, a.adapter)
        with open(a.out, "w") as f:
            for r in rows:
                f.write(json.dumps(r, separators=(",", ":")) + "\n")
        print(json.dumps({"rows": tally(rows), "note": CANDIDATES}))


if __name__ == "__main__":
    main()
