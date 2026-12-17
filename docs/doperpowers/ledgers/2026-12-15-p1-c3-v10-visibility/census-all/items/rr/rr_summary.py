"""The restoring-remover-in-a-group records, read against the predicate as V10 relayed it for V3 (M1 for V10 and V3, C3,
2026-12-17); measured (census mirror), each scene at its own fps. A scene meets when one play holds a restoring
remover (a FadeOut, ShowPassingFlash, FadeTransform, FadeTransformPieces or TransformMatchingShapes leaf, or a
ChangeSpeed over one, whose is_remover() is True) nested in a group, whose real interval ends before its outermost
group ends, and either (a) another leaf of the same outermost group animates its subject or a member of its family
after its end, or (b) the subject is used later: a later play with a leaf whose family meets it, or a later author
scene.add of a mobject whose family meets it. The recorder (rr_hooks.py) decides nothing; this file applies the
predicate as stated.

    python3 -I rr_summary.py rr.jsonl s605.jsonl s589.jsonl OUT.md        (or --dry rr.jsonl: every scene's records)"""
import json
import sys

DRY = sys.argv[1] == "--dry"
RR = sys.argv[2] if DRY else sys.argv[1]
if not DRY:
    L605, L589, OUTM = sys.argv[2:5]
    s605 = {json.loads(x)["scene"] for x in open(L605)}
    s589 = {json.loads(x)["scene"] for x in open(L589)}


def recs(path):
    out_, buf = [], None
    for line in open(path):
        if '"t": "rr"' not in line and '"t": "unit"' not in line:
            continue
        d = json.loads(line)
        if d["t"] == "rr":
            buf = d
            continue
        if buf is not None:
            buf["key"] = "|".join((d["video"], d["unit"], d["only"][0]))
            out_.append(buf)
        buf = None
    return out_


def f6(x):
    return f"{float(x):.4f}"


def frames(fr):
    return f"play frames {fr[0]}-{fr[1]} (scene frames {fr[2]}-{fr[3]})" if fr else "no frame"


def judge(r):
    a = bool(r.get("siblings_after"))
    b = bool(r.get("later_play")) or bool(r.get("later_adds"))
    return r["restoring"] and r["ends_before_outer"] and (a or b), a, b


def lines_of(r):
    g = r["groups"]
    chain = " > ".join(f"{x['cls']} ({x['site']}; {f6(x['start'])}-{f6(x['end'])} s, rate {x['rate']}, lag "
                       f"{x['lag_ratio']})" for x in g)
    L = [f"  - play {r['play']} at {r['line']} (scene frame {r['play_frame']}, {r['play_frames']} frames at "
         f"{r['fps']:g} fps, {f6(r['play_duration'])} s): {r['leaf']}"
         + (f" over {r['inner']}" if r["inner"] else "") + f" of {r['subject']} (family {r['subject_family']}), built "
         f"at {r['leaf_site']}, path {r['path']}, is_remover {r['is_remover']}; real interval {f6(r['interval'][0])}-"
         f"{f6(r['interval'][1])} s, {frames(r['frames'])}",
         f"    groups: {chain}; outermost group ends {f6(r['outer_group_end'])} s, its own group "
         f"{f6(r['own_group_end'])} s; play frames after its end and before the outermost group's end: "
         + (f"{r['gap_frames_to_outer_end'][0]} (play frames {r['gap_frames_to_outer_end'][1]}-"
            f"{r['gap_frames_to_outer_end'][2]}, scene frames {r['gap_frames_to_outer_end'][3]}-"
            f"{r['gap_frames_to_outer_end'][4]})" if r["gap_frames_to_outer_end"][0] else "0")]
    for s in r.get("siblings_after") or []:
        L.append(f"    (a) {s['leaf']} of {s['subject']} at {s['site']} ({s['relation']}; common group "
                 f"{s.get('common_group')}), real {f6(s['interval'][0])}-{f6(s['interval'][1])} s, "
                 f"{frames(s['frames'])}; starts after its end: {s['starts_after_its_end']}")
    for s in r.get("others_after") or []:
        L.append(f"    same play, another top-level animation (not the group): {s['leaf']} of {s['subject']} at "
                 f"{s['site']} ({s['relation']}), real {f6(s['interval'][0])}-{f6(s['interval'][1])} s")
    lp = r.get("later_play")
    if lp:
        L.append(f"    (b) first later play: play {lp['play']} at {lp['line']} (scene frame {lp['frame']}), "
                 f"{lp['leaf']} of {lp['subject']} built at {lp['leaf_site']} ({lp['relation']}); later plays using "
                 f"it: {r.get('later_plays')}")
    for ad in r.get("later_adds") or []:
        L.append(f"    (b) later author add at {ad['line']} (scene frame {ad['frame']}, after play {ad['after_play']}, "
                 f"in a play: {ad['inplay']}): {ad['added']} ({ad['relation']})")
    return L


rows = recs(RR)
OUT = ["# A restoring remover inside a group, with the gap used (measured (census mirror), own fps)", ""]
for d in rows:
    rs = d["removers"]
    rest = [r for r in rs if r["restoring"]]
    before = [r for r in rest if r["ends_before_outer"]]
    met = [r for r in before if judge(r)[0]]
    grp = "dry" if DRY else ("589" if d["key"] in s589 else "605" if d["key"] in s605 else "rest of the 793")
    verdict = "meets" if met else "does not meet"
    OUT += [f"## `{d['key']}` ({grp}): {verdict}", "",
            f"Plays {d['plays']}; nested leaves of a listed class {d['nested_listed_leaves']}; restoring {len(rest)}; "
            f"ending before their outermost group {len(before)}; meeting (a) "
            f"{sum(judge(r)[1] for r in before)}, (b) {sum(judge(r)[2] for r in before)}; error {d['error']}; "
            f"recorder errors {d['errors'] or 'none'}.", ""]
    for r in (before if not DRY else rs):  # every restoring remover ending before its outermost group, met or not
        OUT += lines_of(r)
    if not DRY:
        no = [r for r in before if not judge(r)[0]]
        if no:
            OUT += ["", f"Restoring removers ending before their outermost group with neither (a) nor (b): {len(no)}, "
                    "at " + ", ".join(sorted({f"play {r['play']} {r['line']}" for r in no}))]
        nonrest = [r for r in rs if not r["restoring"]]
        if nonrest:
            OUT += ["", "Nested leaves of a listed class that are not removers (is_remover() False): "
                    + ", ".join(sorted({f"{r['leaf']} at {r['line']}" for r in nonrest}))]
    OUT.append("")
text = "\n".join(OUT) + "\n"
if not DRY:
    open(OUTM, "w").write(text)
print(text)
