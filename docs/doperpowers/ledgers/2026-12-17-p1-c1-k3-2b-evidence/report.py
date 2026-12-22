#!/usr/bin/env python3
"""The four-class report over the frozen set: each case set before 2b and after it,
each against LaTeX.

    python3 report.py FROZEN AFTER BEFORE BEFORE_REQUESTS LATEX [--json OUT] [--failures]

FROZEN is `tex-frozen.jsonl`; AFTER and BEFORE are `pld-typeset-corpus items` output
(AFTER: each case as its kind-4 request at 2b's head; BEFORE: each case's source as the
SDK sent it before 2b, a math request, through the library before 2b, and BEFORE_REQUESTS
those requests, whose sources the items' ranges index); LATEX is
oracle.py's output. `--failures` lists each case the head fails on standard error.

A side succeeds on a case when it typesets, its lines are LaTeX's (as many, each with
LaTeX's letters and digits from the text fonts), its width is LaTeX's within 0.1pt and
each gap between baselines is LaTeX's within 0.3pt. Widths: the union of the lines'
material against LaTeX's widest natural line (a `\\parbox` or `minipage` case: the
box's width). Lines: each item's line index against LaTeX's lines, with the baseline of
a line the median of its text items' (a math request has no line index, so before 2b
every case is one line); a box case's lines that hold text against the text items
grouped by baseline (an item's line index is the paragraph's, which holds the box). A
line with no text item has no baseline, and its gaps are not compared. A reply of 2b's
without line indices is unmeasured, a failure; before 2b a math reply is one line whose
text is not read, so a one-line case's success then rests on its width. Text: the letters and digits of the text items (words and runs
in a text font) against those of LaTeX's text-font characters outside mathematics."""
import json
import re
import statistics
import sys
from collections import Counter

TEXT_KINDS = ("Word", "ItemCmd", "TextRun")
LONE_REL = re.compile(r"\$\s*\\?(?:=|<|>|\\?Rightarrow|\\?Leftarrow|\\?to|\\?leq?|\\?geq?|\\?neq|\\?approx|"
                      r"\\?longleftrightarrow|\\?rightarrow|\\?leftarrow|\\?iff|\\?implies|\\?sim|\\?equiv)\s*\$")
DISPLAY = re.compile(r"\$[^$]*\\(?:frac|sum|int|prod|lim|binom)")


def load(path):
    return {json.loads(line)["id"]: json.loads(line) for line in open(path)}


def text_font(item):
    f = item.get("font") or ""
    return f.startswith("CM") and f[:4] not in ("CMMI", "CMSY", "CMEX")


def lines_of(case, res):
    """A non-box case's lines: per line index, its text and its baseline (the median of its
    text items' baselines)."""
    src = res.get("_source", case["source"]).encode()
    items = res["all_items"]
    if not items or all(i.get("line") is None for i in items):
        return None
    n = max((i.get("line") or 0) for i in items) + 1
    texts, base = [""] * n, [[] for _ in range(n)]
    for i in items:
        if i["s0"] is None:
            continue
        k = i.get("line") or 0
        piece = src[i["s0"]:i["s1"]].decode(errors="replace")
        if text_font(i) and i["kind"] in TEXT_KINDS and not piece.startswith("\\"):
            texts[k] += "".join(ch for ch in piece if ch.isalnum())
            base[k].append(-i["y"] * 10)
    return [(statistics.median(b) if b else None, t) for b, t in zip(base, texts)]


def rows_of(case, res):
    """A box's lines (an item's line index is the paragraph's, which holds the box): its text
    items grouped by baseline, each with its text in reading order."""
    src = res.get("_source", case["source"]).encode()
    # before 2b a text run is math's `\text{...}`, set in the bundled text face, whose items have
    # no text kind: there any item outside the math fonts
    kinded = any(i["kind"] in TEXT_KINDS for i in res["all_items"])
    rows = {}
    for i in res["all_items"]:
        if i["s0"] is None:
            continue
        piece = src[i["s0"]:i["s1"]].decode(errors="replace")
        texty = text_font(i) and i["kind"] in TEXT_KINDS if kinded else (i["font"] or "")[:4] not in ("CMMI", "CMSY", "CMEX")
        if texty and not piece.startswith("\\"):
            rows.setdefault(round(-i["y"] * 10, 1), []).append((i["x"], "".join(ch for ch in piece if ch.isalnum())))
    return [(y, "".join(t for _, t in sorted(v))) for y, v in sorted(rows.items())]


def judge(case, res, latex, paragraph: bool):
    """(success, why, width delta, worst baseline gap delta, lines ours, lines LaTeX).
    `paragraph`: the side is 2b's, whose every item has a line; a reply without them is
    unmeasured, a failure, never a one-line success."""
    if res is None or res.get("status") != "ok":
        return False, "refused", None, None, None, None
    if paragraph and (not res["all_items"] or any(i.get("line") is None for i in res["all_items"])):
        reference = [ln for ln in latex["box"]["lines"] if ln["text"]] if latex.get("box") else latex["lines"]
        return False, "unmeasured", None, None, None, len(reference)
    if latex.get("box"):  # the box's lines that hold text, and the box's width
        want = [ln for ln in latex["box"]["lines"] if ln["text"]]
        ours = [r for r in rows_of(case, res) if r[1]]
        lw = latex["box"]["width"]
    else:
        want = latex["lines"]
        ours = lines_of(case, res)
        if ours is None and paragraph:
            return False, "unmeasured", None, None, None, len(latex["lines"])
        if ours is None:  # a math request before 2b: one line, its text not read
            ours = [(None, None)]
        lw = max(ln["natural"] for ln in latex["lines"])
    lt = [ln["text"] for ln in want]
    lb = [ln["baseline"] for ln in want]
    dw = res["box"][0] * 10 - lw
    nl = len(ours)
    gaps = None
    if nl == len(lt) and nl > 1:
        d = [abs((ours[k + 1][0] - ours[k][0]) - (lb[k + 1] - lb[k])) for k in range(nl - 1)
             if ours[k][0] is not None and ours[k + 1][0] is not None]
        gaps = max(d) if d else None
    if nl != len(lt) or not ours:
        return False, "lines", dw, gaps, nl, len(lt)
    if ours[0][1] is not None and [t for _, t in ours] != lt:
        return False, "wrap", dw, gaps, nl, len(lt)
    if abs(dw) > 0.1:
        return False, "width", dw, gaps, nl, len(lt)
    if gaps is not None and gaps > 0.3:
        return False, "baselines", dw, gaps, nl, len(lt)
    return True, "ok", dw, gaps, nl, len(lt)


def main(argv):
    frozen = load(argv[1])
    after, before, latex = load(argv[2]), load(argv[3]), load(argv[5])
    for cid, req in load(argv[4]).items():
        before[cid]["_source"] = req["tex"]
    rows = []
    for cid, case in frozen.items():
        a = judge(case, after.get(cid), latex[cid], True)
        b = judge(case, before.get(cid), latex[cid], False)
        rows.append((cid, case, a, b))
        if "--failures" in argv and not a[0]:
            print("FAIL", cid, sorted(case["sets"]), a[1:], json.dumps(case["source"][:90]), file=sys.stderr)
    out = {}
    for name in ("before300", "boxes53", "marker", "all"):
        sel = [r for r in rows if name == "all" or name in r[1]["sets"]]
        cls = Counter()
        news = []
        for cid, case, a, b in sel:
            k = {(True, True): "shared successes", (False, False): "shared failures",
                 (False, True): "new failures", (True, False): "new successes"}[(a[0], b[0])]
            cls[k] += 1
            if k == "new failures":
                news.append((cid, a[1], a[2], a[3], a[4], a[5], case["source"][:100]))
        ws = sorted(abs(a[2]) for _, _, a, _ in sel if a[2] is not None and a[1] not in ("lines", "wrap", "refused"))
        wd = [a[2] for _, _, a, _ in sel if a[2] is not None and a[1] not in ("lines", "wrap", "refused")]
        gs = [a[3] for _, _, a, _ in sel if a[3] is not None]
        bws = sorted(abs(b[2]) for _, _, _, b in sel if b[2] is not None and b[5] == 1)
        lone = [(cid, round(a[2], 4) if a[2] is not None else None, round(b[2], 4) if b[2] is not None else None)
                for cid, case, a, b in sel if LONE_REL.search(case["source"])]
        disp = [(cid, round(a[2], 4) if a[2] is not None else None, round(b[2], 4) if b[2] is not None else None)
                for cid, case, a, b in sel if DISPLAY.search(case["source"])]
        res = {
            "cases": len(sel),
            "classes": dict(cls),
            "after": dict(Counter(a[1] for _, _, a, _ in sel)),
            "before": dict(Counter(b[1] for _, _, _, b in sel)),
            "new_failures": news,
            "width_after": {"n": len(ws), "median": statistics.median(wd) if wd else None,
                            "p95": ws[int(0.95 * (len(ws) - 1))] if ws else None, "max": ws[-1] if ws else None},
            "width_before_one_line": {"n": len(bws), "p95": bws[int(0.95 * (len(bws) - 1))] if bws else None,
                                      "max": bws[-1] if bws else None},
            "baseline_gap_after": {"n": len(gs), "max": max(gs) if gs else None},
            "lines_equal_after": sum(1 for _, _, a, _ in sel if a[4] is not None and a[4] == a[5]),
            "latex_multiline": sum(1 for _, _, a, _ in sel if a[5] is not None and a[5] > 1),
            "lone_relation": {"cases": len(lone),
                              "over_0.1pt_after": [x for x in lone if x[1] is None or abs(x[1]) > 0.1],
                              "over_0.1pt_before": sum(1 for x in lone if x[2] is None or abs(x[2]) > 0.1)},
            "display_style": {"cases": len(disp),
                              "over_0.1pt_after": [x for x in disp if x[1] is None or abs(x[1]) > 0.1],
                              "over_0.1pt_before": sum(1 for x in disp if x[2] is None or abs(x[2]) > 0.1)},
        }
        out[name] = res
    text = json.dumps(out, indent=1, ensure_ascii=False)
    if "--json" in argv:
        open(argv[argv.index("--json") + 1], "w").write(text + "\n")
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
