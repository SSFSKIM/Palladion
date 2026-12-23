"""C11: generate a comparison, judge it offline, or inspect historical evidence."""
import argparse
import json
import math
import re
import sys
from pathlib import Path
from statistics import median

import delivery
import executor
import evidence
import history
import quality
import reuse
import revision
import screen
import validity
from pressure import pressure, replication, transfer

DESIGN = Path(__file__).resolve().parents[2] / "docs/doperpowers/specs/2026-12-11-below-package-design.md"


def _unique(pairs):
    result = dict(pairs)
    evidence.require(len(result) == len(pairs), "duplicate JSON key")
    return result


def parse(line):
    return json.loads(line, object_pairs_hook=_unique)


def section5():
    """Read the actual table: projections and component figures must stay labelled as such."""
    text = DESIGN.read_text().split("\n## 5. ", 1)[1].split("\n## 6. ", 1)[0].split("\n### ", 1)[0]
    rows = {}
    for line in text.splitlines():
        if line.startswith("| ") and not line.startswith("| Workload |"):
            key, today, target, route = map(str.strip, line.strip("|").split("|"))
            evidence.require(key not in rows, "duplicate design row")
            rows[key] = dict(id=key, historical=today, spike_or_projection=target, route=route,
                             implementation_cases=[])
    evidence.require(rows, "no design rows")
    return rows


def _records(directory):
    plan = parse((directory / "plan.json").read_text())
    path = directory / "observations.jsonl"
    rows = [parse(line) for line in path.read_text().splitlines()] if path.exists() else []
    return plan, rows


def _report(directory):
    plan, rows = _records(directory)
    result = evidence.judge(plan, rows)
    table = section5()
    for case in plan["spec"]["cases"]:
        if "id" in case:
            entry = table[case["id"]]
            if any(pair["case"] == case and pair["provenance"] == "implementation"
                   for pair in result["comparisons"]):
                entry["implementation_cases"].append(case["name"])
    result.update(baseline=history.baseline(), section5=list(table.values()))
    return result


def slice_rows(directory, workload, steps, arms, seeds):
    """N1 qslice audit only. Old files lack the per-observation provenance for a C11 pair."""
    evidence.require(steps > 0 and seeds > 0 and len(set(arms)) == 2, "invalid slice")
    evidence.require(all(re.fullmatch(r"[\w-]+", s) for s in [workload, *arms]), "bad slice label")
    keys = ("n1_first_frame", "n1_after_first", "snapshot")
    raw = {arm: {key: [] for key in keys} for arm in arms}
    count = None
    for seed in range(1, seeds+1):
        for arm in arms:
            path = directory / f"s{seed}-{arm}-{workload}-s{steps}.json"
            row, = (parse(line) for line in path.read_text().splitlines() if '"ms_per_frame"' in line)
            if count is None:
                count = row["frames"]
            evidence.require(row["complete"] is True and row["steps"] == steps and row["frames"] == count
                             and count > 1 and all(row["frames_timed"][k] == count
                             for k in ("snapshot", "snapshot_and_frame_key", "n1_describe")), "incomplete slice")
            for k in keys:
                t = row["ms_per_frame"][k]
                evidence.require(type(t) in (int, float) and math.isfinite(t) and t > 0, "invalid interval")
                raw[arm][k].append(t)
    return dict(provenance="legacy N1 diagnostic only", workload=workload, steps=steps, frames=count,
                common_seeds=list(range(1, seeds+1)),
                arms={a: {k: dict(median_ms=median(v), by_seed_ms=v) for k, v in cols.items()}
                      for a, cols in raw.items()})


def main():
    p = argparse.ArgumentParser(description=__doc__)
    commands = p.add_subparsers(dest="command", required=True)
    plan = commands.add_parser("plan", help="freeze an ordered experiment in a new directory")
    plan.add_argument("spec", type=Path)
    plan.add_argument("directory", type=Path)
    forecast = commands.add_parser("forecast", help="freeze predicted costs into a new holdout plan")
    forecast.add_argument("training", type=Path)
    forecast.add_argument("spec", type=Path)
    forecast.add_argument("directory", type=Path)
    score = commands.add_parser("score", help="price decisions on independent completed holdouts")
    score.add_argument("training", type=Path)
    score.add_argument("directory", type=Path)
    report = commands.add_parser("report", help="recompute the record without running producers")
    report.add_argument("directory", type=Path)
    report.add_argument("--strict", action="store_true", help="exit 1 for gaps in the frozen plan")
    commands.add_parser("baseline", help="read C1 historical controls")
    compare = commands.add_parser("screen", help="flag separated direct-file ranges across two collected pilots")
    compare.add_argument("base", type=Path)
    compare.add_argument("head", type=Path)
    for name, help_text in (("size-forecast", "predict 4K file time from 720p and 1080p"),
                            ("size-score", "score frozen same-shot predictions against 4K")):
        size = commands.add_parser(name, help=help_text)
        size.add_argument("low", type=Path)
        size.add_argument("mid", type=Path)
        if name == "size-score":
            size.add_argument("prediction", type=Path)
            size.add_argument("high", type=Path)
    work = commands.add_parser("reuse", help="untimed matched traces: incremental work vs optimized redraw")
    work.add_argument("control", type=Path)
    work.add_argument("candidate", type=Path)
    commands.add_parser("replay-audit", help="test GPU and resolution proxies on C1's second replay")
    clips = commands.add_parser("quality", help="read K9's hardware encode-check and K4 scene comparisons")
    clips.add_argument("directory", type=Path)
    clips.add_argument("--host", choices=("mac", "l4"), required=True)
    clip = commands.add_parser("quality-clip", help="reduce one time-aligned K4 YUV record without a new verdict")
    clip.add_argument("report", type=Path)
    clip.add_argument("--option", type=Path, help="active preset, encoder settings and artifact digests")
    coverage = commands.add_parser("coverage", help="audit preview work actually done before and during encode")
    coverage.add_argument("directory", type=Path)
    coverage.add_argument("--host", choices=("mac", "l4"), required=True)
    counts = commands.add_parser("pressure", help="N4 counts from a completed gate run; never throughput")
    counts.add_argument("directory", type=Path)
    counts.add_argument("--host", choices=("mac", "l4"), required=True)
    paired = commands.add_parser("transfer", help="match accepted 320 and 4K W-3d demands")
    paired.add_argument("forecast", type=Path)
    paired.add_argument("capacity", type=Path)
    later = commands.add_parser("replication", help="check transfer errors on later W-3d positions")
    later.add_argument("--policy", type=Path, help="also verify the later counts against the original gate")
    links = commands.add_parser("slice", help="inspect a legacy N1 seed distribution")
    links.add_argument("directory", type=Path)
    links.add_argument("workload")
    links.add_argument("steps", type=int)
    links.add_argument("--arms", nargs=2, required=True)
    links.add_argument("--seeds", type=int, default=12)
    check = commands.add_parser("verify-file", help="decode a scene.py --encode output directory")
    check.add_argument("directory", type=Path)
    pilot = commands.add_parser("revision-spec", help="emit a paired first-file and revision experiment")
    pilot.add_argument("host", choices=executor.pilot_hosts())
    pilot.add_argument("workload", choices=revision.EDITS)
    pilot.add_argument("preset", choices=revision.PRESETS)
    pilot.add_argument("--height", type=int, choices=revision.suite.HEIGHTS, help="16:9 size override at fixed preset")
    pilot.add_argument("--isolate-cache", action="store_true", help="compare edits with identical cache seeding")
    pilot.add_argument("--verified-original", action="store_true", help="include a final direct file through verification")
    collect = commands.add_parser("revision-collect", help="pair verified gate artifacts after a quiet sitting")
    collect.add_argument("directory", type=Path)
    collect.add_argument("out", type=Path)
    collect.add_argument("--summary", type=Path, required=True)
    collect.add_argument("--checked", type=Path, required=True)
    collect.add_argument("--check-summary", type=Path, required=True, help="completed validation gate summary")
    collect.add_argument("--quiet-run", required=True, help="attest exclusive use for this timed gate run ID")
    args = p.parse_args()
    try:
        status = 0
        if args.command in ("plan", "forecast"):
            spec = parse(args.spec.read_text())
            plan = (validity.freeze(*_records(args.training), spec) if args.command == "forecast"
                    else evidence.make_plan(spec))
            ids = section5()
            for c in plan["spec"]["cases"]:
                evidence.require("id" not in c or c["id"] in ids, "unknown section 5 id")
            result = dict(jobs=len(plan["jobs"]), plan_sha256=evidence.digest(plan))
            args.directory.mkdir()
            with (args.directory / "plan.json").open("x") as f:
                json.dump(plan, f, indent=2, allow_nan=False)
                f.write("\n")
        elif args.command == "verify-file":
            result = delivery.verify(args.directory)
            result.pop("timeline")
        elif args.command == "revision-spec":
            result = revision.spec(args.host, args.workload, args.preset,
                                   verified=args.verified_original, height=args.height,
                                   isolate_cache=args.isolate_cache)
        elif args.command == "revision-collect":
            plan = parse((args.directory / "plan.json").read_text())
            rows = parse((args.directory / "pending.json").read_text())
            gate = parse(args.summary.read_text())
            validated = parse(args.checked.read_text())
            executor.check_gate(parse(args.check_summary.read_text()), "c11-revision-check",
                                validated["host"], validated["commit"], validated["run_id"])
            executor.attest(rows, gate, args.quiet_run)
            evidence.require(validated["parity"] is True and validated["validation"] is True and
                             validated["run_id"] and validated["run_id"] != gate["run_id"], "need validated control")
            for row in rows:
                evidence.require(all(row[key] == validated[key] for key in
                                     ("host", "binary", "commit", "driver", "plan_sha256", "parity_ref")), "wrong validation pin")
                executor.check_boot(row, validated)
                row["validated_run"] = validated["run_id"]
            result = evidence.judge(plan, rows)
            evidence.require(not result["gaps"], "incomplete pilot")
            args.out.mkdir()
            (args.out / "plan.json").write_text(json.dumps(plan, indent=2) + "\n")
            (args.out / "observations.jsonl").write_text("".join(json.dumps(r) + "\n" for r in rows))
        elif args.command == "report":
            result = _report(args.directory)
            status = int(args.strict and bool(result["gaps"]))
        elif args.command == "score":
            result = validity.score(*_records(args.training), *_records(args.directory))
        elif args.command == "screen":
            result = screen.compare(_records(args.base), _records(args.head))
        elif args.command == "size-forecast":
            result = screen.size_forecast(_records(args.low), _records(args.mid))
        elif args.command == "size-score":
            result = screen.size_score(_records(args.low), _records(args.mid),
                                       parse(args.prediction.read_text()), _records(args.high))
        elif args.command == "reuse":
            result = reuse.compare(parse(args.control.read_text()), parse(args.candidate.read_text()))
        elif args.command == "replay-audit":
            result = history.replay_audit()
        elif args.command == "quality":
            result = quality.quality(args.directory, args.host)
        elif args.command == "quality-clip":
            raw = args.report.read_bytes()
            option = parse(args.option.read_text()) if args.option else None
            evidence.require(not args.option or isinstance(option, dict), "expected an option object")
            result = quality.identify(quality.reduce_clip(parse(raw)), raw, option)
        elif args.command == "coverage":
            result = delivery.coverage(args.directory, args.host)
        elif args.command == "pressure":
            result = pressure(args.directory, args.host)
        elif args.command == "replication":
            result = replication(args.policy)
        elif args.command == "transfer":
            result = transfer(args.forecast, args.capacity)
        elif args.command == "slice":
            result = slice_rows(args.directory, args.workload, args.steps, args.arms, args.seeds)
        else:
            result = history.baseline()
        print(json.dumps(result, indent=2, allow_nan=False))
        return status
    except OSError as exc:
        p.error(exc.strerror)
    except (KeyError, ValueError, TypeError, IndexError, OverflowError, AttributeError) as exc:
        p.error(f"invalid evidence: {exc}")


if __name__ == "__main__":
    sys.exit(main())
