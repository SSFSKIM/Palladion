#!/usr/bin/env python3
"""The twelve videos translated first (C3 composite, child V10; parent-level item 2).

    python3 -I tests/parity/registration/twelve.py FEATURES.json OUT.json

`FEATURES.json` is the per-video record `features.py` writes; `OUT.json` is the
registration: it names videos, so both stay outside the repository, and this script
prints only numbers over the set and the registration's SHA-256. Standard library only.

The rule, fixed with its seed before any video was opened:

  (a) The hard constructs, by a seeded draw. Each kind in `kinds()` is a construct the
      design had to be shaped around. Kinds are taken rarest first (fewest videos holding
      one). While the selection holds no video of a kind, one is drawn among the videos
      that hold it, with probability proportional to how many instances each holds
      (a class definition pasted into several files of a video is one instance).
  (b) The weight of the vocabulary, greedily. Every name with a Use count in the coverage
      table (`usage.json`: names, methods, `.animate` methods) is carried by a selection
      in proportion to the selection's share of that name's uses across the set, and in
      full once it holds twelve 337ths of them; names weigh their owner count. Videos
      are added one at a time, each the one that raises the carried weight most, until
      there are twelve; ties go to the seeded order.
  No two of the twelve share a file that defines a scene (the set holds re-renders).
"""
from __future__ import annotations

import hashlib
import json
import random
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from private import private  # noqa: E402

SEED = 20261207
COUNT = 12
REPO = Path(__file__).resolve().parents[3]
USAGE = REPO / "docs/doperpowers/ledgers/p1-c3-coverage/usage.json"
TYPESET = {"MathTex", "Tex", "Text", "MarkupText", "Paragraph"}


def step_kind(u) -> str:
    k = set(u["dt_kinds"])
    if "delegate" in k:
        return "time step handed to the author's own code"
    if "accumulate" in k:
        return "time step into stepped state, with a branch" if "branch" in k else "time step into stepped state"
    if "rate_of_value" in k:
        return "time step scaled by another tracker's value"
    if "rate_of_state" in k:
        return "time step scaled by other state"
    if "rate" in k:
        return "time step at a constant rate"
    return "time step under a branch only" if "branch" in k else "time step in local arithmetic"


def kinds(video) -> Counter:
    """How many instances of each hard construct a video holds."""
    c = Counter()
    for u in video["updaters"]:
        if not u.get("resolved"):
            continue
        if u["sink"] == "add_updater" and u["uses_dt"]:
            c[step_kind(u)] += 1
            m = u["moved_reads"]
            if m["lower_tracker"] or m["lower_other"]:
                c["time step that reads what the scene moves, and traces" if not u["step"]
                  else "time step that reads what the scene moves, and does not trace"] += 1
        if u["sink"] == "add_updater" and not u["uses_dt"] and (u["state_write"] or u["appends"]):
            c["updater that keeps state without a time step"] += 1
        if u["sink"] == "always_redraw" and u["gate_on_value"]:
            c["always_redraw that chooses its objects by a value"] += 1
        if {"max", "min", "int"} & set(u["concrete_of_value"]):
            c["max, min or int of a tracker's value"] += 1
        if TYPESET & set(u["manim_of_value"]):
            c["typeset class built from a tracker's value"] += 1
    written = {cl["body"]: cl for cl in video["classes"]}  # a class pasted into several files counts once
    for cl in written.values():
        if cl["category"] == "mobject":
            c["own subclass of a mobject base"] += 1
            if cl["dt_methods"]:
                c["own mobject subclass with a method that takes a time step"] += 1
        if cl["category"] == "animation":
            c["own subclass of an animation"] += 1
    n = sum(v for k, v in video["rates"].items() if k.startswith("own:"))
    if n:
        c["rate function of the author's own"] += n
    return c


def vocabulary(video) -> Counter:
    use = video["use"]
    c = Counter()
    for field, prefix in (("names", ""), ("methods", "."), ("animate", ".animate.")):
        for name, n in use[field].items():
            if name != "(other)":
                c[prefix + name] += n
    return c


def main() -> None:
    features_path, out = Path(sys.argv[1]).expanduser(), private(sys.argv[2], "twelve: the registration")
    raw = features_path.read_bytes()
    videos = sorted(json.loads(raw)["videos"], key=lambda v: v["id"])
    owner = json.loads(USAGE.read_text())["owner"]
    weight = Counter()
    for field, prefix in (("names", ""), ("methods", "."), ("animate", ".animate.")):
        for name, (n, _files) in owner[field].items():
            if name != "(other)":
                weight[prefix + name] = n

    rng = random.Random(SEED)
    order = [v["id"] for v in videos]
    for i in range(len(order) - 1, 0, -1):  # Fisher-Yates on our own draws: no library shuffle to drift
        j = int(rng.random() * (i + 1))
        order[i], order[j] = order[j], order[i]
    rank = {vid: i for i, vid in enumerate(order)}

    hard = {v["id"]: kinds(v) for v in videos}
    vocab = {v["id"]: vocabulary(v) for v in videos}
    scene_files = {v["id"]: {f["sha1"] for f in v["files"] if f["path"] in {s["file"] for s in v["scenes"]}}
                   for v in videos}
    total = Counter()
    for c in vocab.values():
        total.update(c)
    cap = {f: total[f] * COUNT / len(videos) for f in total}

    chosen: list[tuple[str, str]] = []

    def eligible(vid):
        return all(vid != c and not (scene_files[vid] & scene_files[c]) for c, _ in chosen)

    # (a) the hard constructs
    holders = Counter(k for c in hard.values() for k in c)
    for kind in sorted(holders, key=lambda k: (holders[k], k)):
        if any(hard[c][kind] for c, _ in chosen):
            continue
        pool = [(v["id"], hard[v["id"]][kind]) for v in videos if hard[v["id"]][kind] and eligible(v["id"])]
        if not pool:
            continue
        at, acc = rng.random() * sum(n for _, n in pool), 0.0
        for vid, n in pool:
            acc += n
            if at < acc:
                break
        chosen.append((vid, "hard construct: " + kind))
    drawn = len(chosen)

    # (b) the weight of the vocabulary
    def carried(ids):
        have = Counter()
        for vid in ids:
            have.update(vocab[vid])
        return sum(weight[f] * min(1.0, have[f] / cap[f]) for f in have if weight[f] and cap[f])

    while len(chosen) < COUNT:
        ids = [c for c, _ in chosen]
        base = carried(ids)
        best = max((v["id"] for v in videos if eligible(v["id"])),
                   key=lambda vid: (round(carried(ids + [vid]) - base, 6), -rank[vid]))
        chosen.append((best, "vocabulary"))
    if len(chosen) > COUNT:
        raise SystemExit(f"twelve: the hard constructs alone drew {len(chosen)} videos")

    ids = [c for c, _ in chosen]
    registration = {
        "rule": "C3 V10 twelve, version 1", "seed": SEED, "count": COUNT,
        "features_sha256": hashlib.sha256(raw).hexdigest(),
        "videos": [{"order": i + 1, "id": vid, "step": step} for i, (vid, step) in enumerate(chosen)],
    }
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(registration, indent=1, sort_keys=True) + "\n")

    # What may be said anywhere: numbers over the set and over the twelve as a whole.
    have, hard12 = Counter(), Counter()
    for vid in ids:
        have.update(vocab[vid])
        hard12.update(hard[vid])
    all_hard = Counter()
    for c in hard.values():
        all_hard.update(c)
    full = sum(weight[f] for f in total if weight[f])
    print(f"videos {len(videos)}; drawn for hard constructs {drawn}; filled by vocabulary {COUNT - drawn}")
    print(f"vocabulary weight carried {carried(ids) / full:.4f} of {full}; "
          f"names used by the twelve {sum(1 for f in have if weight[f])} of {sum(1 for f in total if weight[f])}; "
          f"weight of names the twelve use at least once {sum(weight[f] for f in have) / full:.4f}")
    print(f"scenes in the twelve {sum(len(v['scenes']) for v in videos if v['id'] in ids)} "
          f"of {sum(len(v['scenes']) for v in videos)}; a twelve of average videos would hold "
          f"{COUNT / len(videos):.4f} of each count below")
    for name in ("always_redraw", "ValueTracker", ".get_value", ".set_value", ".move_to", ".next_to", ".arrange",
                 "MathTex", "FadeIn", "Write", "Create", "Indicate", "ReplacementTransform", ".add_updater"):
        print(f"  {name}: {have[name]} of {total[name]} uses ({have[name] / max(total[name], 1):.3f})")
    for kind in sorted(all_hard, key=lambda k: (holders[k], k)):
        print(f"  {kind}: {holders[kind]} videos hold {all_hard[kind]}; the twelve: "
              f"{sum(1 for vid in ids if hard[vid][kind])} videos, {hard12[kind]} instances")
    print("registration sha256", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
