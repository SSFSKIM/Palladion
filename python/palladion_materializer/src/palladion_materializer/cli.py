"""``palladion-materializer``: the command line over ``core.Materializer``.

Exit status: 0 when every outcome is clean, 1 when any carries a diagnostic code
(refused, unknown, stale, rejected, pending) or did not finish (failed, error,
pending-remote, busy, skipped, blocked) -- or when the walk that resumes earlier work
hit a retryable failure --, 2 for a usage or configuration error (including a ledger
written by an earlier development build).
``--json`` prints machine-readable output.
"""

from __future__ import annotations

import argparse
import getpass
import json
import os
import shlex
import shutil
import subprocess
import sys
from decimal import Decimal
from functools import partial
from pathlib import Path
from typing import Any, Callable, Mapping

from .blobstore.local import BlobStore, blob_root
from .blobstore.remote import RemoteError, hydrate, open_remote, push
from .codes import MaterializerError
from .config import ConfigError, _remote_from_url, load_config
from .core import RETRYABLE, Materializer, Outcome, UsageError
from .ledger import LedgerSchemaError
from .formats.lockfile import lock_dir_for
from .formats.manifest import KINDS, load_manifest
from .formats.files import copy_out


def _lock_dir(args: argparse.Namespace, manifest: Mapping[str, Any] | None = None) -> Path:
    if getattr(args, "lock_dir", None):
        return Path(args.lock_dir)
    if getattr(args, "scene", None):
        script = Path(args.scene)
        if manifest is not None and manifest["scene"].startswith(script.stem + "."):  # one scene of a film's script
            script = script.with_name(manifest["scene"] + ".py")
        return lock_dir_for(script)
    raise UsageError("name the checkout's lock directory with --lock-dir or --scene")


def _by(args: argparse.Namespace) -> str:
    """Who approves: as told, or whoever git commits as in the checkout that the approval is written into."""
    if args.by:
        return args.by
    at = Path(os.path.abspath(_lock_dir(args))).parent
    try:
        name = subprocess.run(["git", "config", "user.name"], cwd=at, capture_output=True, text=True).stdout.strip()
    except OSError:
        name = ""
    return name or getpass.getuser()


def _scene_args(p: argparse.ArgumentParser, manifest: bool = False) -> None:
    g = p.add_mutually_exclusive_group()
    g.add_argument("--lock-dir", help="the scene's lock directory (<scene>.lock)")
    g.add_argument("--scene", help="the scene script; its lock directory is <scene>.lock beside it (one scene "
                                     "of a film's script: the script with --manifest, else <stem>.NAME.py)")
    if manifest:
        p.add_argument("--manifest", required=True, help="the build's request manifest (requests.json)")


def _package_args(p: argparse.ArgumentParser) -> None:
    p.add_argument("--package", help="a built .pldn: the closure is exactly the blobs it names (palladion blobs)")
    p.add_argument("--palladion", help="the native palladion binary (default $PALLADION_CLI, else the repository's "
                                       "release build)")


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="palladion-materializer", description=__doc__.splitlines()[0])
    p.add_argument("--home", help="state directory (default $PALLADION_HOME)")
    p.add_argument("--blob-root", help="local blob store root")
    p.add_argument("--remote", help="blob remote: file:///path, s3://bucket or none (default: configuration)")
    p.add_argument("--json", action="store_true", help="machine-readable output")
    sub = p.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("plan", help="statuses and what a run would spend; no side effect")
    _scene_args(s, manifest=True)
    s.add_argument("--renew", nargs="+", metavar="ID", default=(), help="what `materialize --renew` of these would do and cost")
    s = sub.add_parser("materialize", help="make what the manifest needs")
    _scene_args(s, manifest=True)
    s.add_argument("ids", nargs="*")
    s.add_argument("--kind", action="append", choices=KINDS)
    s.add_argument("--regenerate", action="store_true", help="a new take of each named asset, under the cap")
    s.add_argument("--renew", action="store_true", help="take again what is stale under each named thing, and what a newer "
                   "recipe makes; purchases under go-ahead and cap")
    s = sub.add_parser("go-ahead", help="allow a final-tier generation of an asset's current request")
    _scene_args(s, manifest=True)
    s.add_argument("asset")
    s.add_argument("--by", required=True)
    s = sub.add_parser("candidates", help="delivered results awaiting approval")
    s.add_argument("--project")
    s.add_argument("--scene-name", dest="scene_name")
    s.add_argument("--export", nargs=2, metavar=("BLOB", "PATH"), help="copy any delivered take out for viewing, even after a choice")
    s.add_argument("--look", metavar="DIR", help="write a page of pictures there for each asset that waits: the takes of a picture side by "
                                                 "side, a mesh or a figure drawn by the engine all around, near and in motion")
    s.add_argument("--python", help="with --look, the interpreter that has the SDK (default as in `run`)")
    for name, help_ in (("approve", "bind a candidate by its hash"), ("reject", "decline a candidate by its hash")):
        s = sub.add_parser(name, help=help_)
        _scene_args(s)
        s.add_argument("asset")
        s.add_argument("blob", help="the candidate's hash, typed out (sha256:…)")
        s.add_argument("--by", help="who says so, as the lock then has it (default: the name that git commits with there)")
        if name == "reject":
            s.add_argument("--note", default="")
    s = sub.add_parser("accept", help="re-pin a stale asset to its current conditioning, without spending")
    _scene_args(s, manifest=True)
    s.add_argument("asset")
    s.add_argument("--by", required=True)
    sub.add_parser("reconcile", help="walk open attempts forward; never charges")
    s = sub.add_parser("resolve", help="a person's ruling on an unknown outcome")
    s.add_argument("asset")
    g = s.add_mutually_exclusive_group(required=True)
    g.add_argument("--not-created", dest="outcome", action="store_const", const="not-created")
    g.add_argument("--charged-lost", dest="outcome", action="store_const", const="charged-lost")
    g.add_argument("--found", metavar="JOB", help="the job as it was found at the provider, by the id that it has there: its result is fetched")
    s.add_argument("--by", required=True)
    s.add_argument("--note", required=True)
    s.add_argument("--attempt", help="the attempt's client request id, when several match")
    s.add_argument("--cost", help="with --charged-lost (required there): what the provider charged, a decimal in the "
                                  "attempt's unit (USD, credits), read off the account")
    s = sub.add_parser("ledger", help="spend per provider account and period; settle a lost attempt's charge")
    ls = s.add_subparsers(dest="ledger_cmd", required=True)
    ls.add_parser("report")
    t = ls.add_parser("settle", help="set the measured charge of a LOST attempt (an audited event)")
    t.add_argument("--attempt", required=True, help="the attempt's client request id")
    t.add_argument("--cost", required=True, help="what the provider charged, a decimal in the attempt's unit")
    t.add_argument("--by", required=True)
    t.add_argument("--note", required=True)

    s = sub.add_parser("blob", help="the blob store")
    bs = s.add_subparsers(dest="blob_cmd", required=True)
    b = bs.add_parser("put")
    b.add_argument("file")
    b = bs.add_parser("get")
    b.add_argument("id")
    b.add_argument("--out")
    for name in ("verify", "push", "hydrate"):
        b = bs.add_parser(name)
        b.add_argument("ids", nargs="+")
    b = bs.add_parser("presign")
    b.add_argument("id")
    b.add_argument("--ttl", type=int, default=3600)

    s = sub.add_parser("run", help="take a scene script to locked speech and a closed package (root I2's order)")
    s.add_argument("script", help="the scene script; its lock directory is <script stem>.lock beside it. A film's: "
                                  "each of its scenes in turn, a scene's output in <out>/<scene>. The script of the project's "
                                  "assets (palladion.json's \"assets\"): all that it declares")
    s.add_argument("--scene", dest="film_scene", metavar="NAME",
                   help="one scene of a film's script only; everything named after the script's stem is then named after "
                        "<stem>.NAME")
    s.add_argument("--out", help="the build's output directory (default <script stem>.out beside the script)")
    s.add_argument("--python", help="the interpreter of the scene script (default $PALLADION_PYTHON, else the first "
                                    "python3 on PATH outside this tool's environment)")
    s.add_argument("--palladion", help="the native palladion binary (default $PALLADION_CLI, else the repository's "
                                       "release build)")
    s.add_argument("--conditioning-preset", default="master-1080p",
                   help="the render preset conditioning frames are rendered under (default master-1080p)")

    s = sub.add_parser("closure", help="the blobs a render reads")
    cs = s.add_subparsers(dest="closure_cmd", required=True)
    c = cs.add_parser("export")
    _scene_args(c)
    _package_args(c)
    c.add_argument("out")
    c = cs.add_parser("push")
    _scene_args(c)
    _package_args(c)

    s = sub.add_parser("import", help="put a file from outside the project into the store and the lockfile")
    _scene_args(s)
    s.add_argument("file")
    s.add_argument("--as", dest="name")
    s.add_argument("--by", required=True)

    s = sub.add_parser("card", help="the machine for the models that we run ourselves (config.json's \"card\")")
    cs = s.add_subparsers(dest="card_cmd", required=True)
    cs.add_parser("status", help="which models are ready there, what it is at, its last jobs")
    c = cs.add_parser("setup", help="bring the programs and the models' files; goes on where it stopped")
    c.add_argument("--from", dest="others", action="append", default=[], metavar="FOLDER",
                   help="a folder there that may hold some of the files already")
    c.add_argument("models", nargs="*", help="only these")

    s = sub.add_parser("lock", help="lock directory maintenance")
    ls = s.add_subparsers(dest="lock_cmd", required=True)
    c = ls.add_parser("verify")
    _scene_args(c)
    c = ls.add_parser("push", help="push every blob the lock names (tex SVGs included) to the remote")
    _scene_args(c)
    c = ls.add_parser("prune")
    _scene_args(c)
    c.add_argument("asset")
    return p


def _out(args: argparse.Namespace, data: Any, text: str) -> None:
    print(json.dumps(data, sort_keys=True) if args.json else text)


# Outcomes that need another run or a person, besides those that carry a diagnostic code.
_NOT_DONE = frozenset({"failed", "error", "pending-remote", "busy", "skipped", "blocked", "refused"})


def _outcomes(args: argparse.Namespace, outcomes: list[Outcome], walked: list[Outcome] = ()) -> int:
    lines = [f"{o.asset:32} {o.outcome:14} {o.code or '':28} {o.message}".rstrip() for o in outcomes]
    lines += [f"(resumed) {o.of} {o.asset} {o.outcome} {o.message}".rstrip() for o in walked]
    _out(args, {"outcomes": [o.as_json() for o in outcomes], "walked": [o.as_json() for o in walked]}, "\n".join(lines))
    failed = any(o.code or o.outcome in _NOT_DONE for o in outcomes) or any(o.outcome in RETRYABLE for o in walked)
    return 1 if failed else 0


def run(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    env = dict(os.environ)
    if args.home:
        env["PALLADION_HOME"] = args.home
    store = BlobStore(blob_root(args.blob_root, env))
    remote: Any = "config"
    if args.remote:
        remote = open_remote(_remote_from_url(args.remote, env))

    if args.cmd == "blob":
        return _blob(args, store, remote, env)  # closes the remote
    if args.cmd == "card":
        return _card(args)
    readonly = args.cmd == "plan"
    try:
        with Materializer(home=args.home, store=store, remote=remote, readonly=readonly) as m:
            m.command = _me(args)
            if args.cmd in ("run", "materialize"):
                m.say = m.say_aside = _say
            return _command(args, m)
    finally:
        if remote not in ("config", None):
            remote.close()


def _card(args: argparse.Namespace) -> int:
    from .adapters.open_models import Unreachable, card_command

    config = load_config(args.home)
    if config.card is None:
        raise ConfigError(f"{config.home / 'config.json'} names no \"card\" (see palladion_materializer/config.py)")
    try:
        if args.card_cmd == "setup":
            card_command(config.card, "setup", [w for o in args.others for w in ("--from", o)] + args.models)
            return 0
        said = card_command(config.card, "status", [])
    except Unreachable as e:
        print(f"palladion-materializer: {e}", file=sys.stderr)
        return 1
    _out(args, said, "\n".join(f"{k:12} {json.dumps(v)}" for k, v in said.items()))
    return 0


def _command(args: argparse.Namespace, m: Materializer) -> int:
    if args.cmd == "run":
        return _run(args, m)
    if args.cmd == "plan":
        manifest = load_manifest(args.manifest, m.capabilities)
        items = m.plan(manifest, _lock_dir(args, manifest), args.renew)
        costs = sum(Decimal(i["estimate"]["amount"]) for i in items if "estimate" in i and i["estimate"]["unit"] == "USD")
        _out(args, items, "\n".join(
            f"{i['id']:32} {i['status']:20} would {i['would']}"
            + (f" {i['tier']} attempt {i['attempt']} est {i['estimate']['amount']} {i['estimate']['unit']}" + (f" for {i['calls']}" if "calls" in i else "") if i["would"] == "call" else f", then {i['estimate']['amount']} {i['estimate']['unit']}" if "estimate" in i else "")
            + (f" ({i['code']})" if "code" in i else "")
            for i in items
        ) + (f"\nin all at most {costs:f} USD" if costs else ""))
        return 0
    if args.cmd == "materialize":
        from .looks import show_taken, show_unfit

        manifest = load_manifest(args.manifest, m.capabilities)
        pages = Path(args.manifest).resolve().parent / "looks"
        m.where_to_look = _where_to_look(args, pages)
        m.show_unfit, m.show_taken = partial(show_unfit, m, pages, None, {}), partial(show_taken, m, pages)
        m.typed = lambda lock_dir: _materialize_again(args, lock_dir, Path(args.manifest))
        rep = m.materialize(manifest, _lock_dir(args, manifest),
                            ids=args.ids or None, kinds=args.kind, regenerate=args.regenerate, renew=args.renew)
        return _outcomes(args, rep.outcomes, rep.walked)
    if args.cmd == "go-ahead":
        rec = m.go_ahead(load_manifest(args.manifest, m.capabilities), args.asset, args.by)
        _out(args, rec, f"go-ahead for {args.asset}: {rec['request_hash']} at {json.dumps(rec['rendition'])} by {rec['by']}")
        return 0
    if args.cmd == "candidates":
        if args.export:
            blob, dest = args.export
            rows = m.ledger.find("blob = ? AND state IN ('DELIVERED', 'LOCKED', 'SUPERSEDED', 'REJECTED')", (blob,))
            if not rows:
                raise UsageError(f"no delivered take has blob {blob}")
            copy_out(blob, rows[0].media, m.store, Path(dest))
            _out(args, {"blob": blob, "path": dest}, dest)
            return 0
        rows = m.candidates(args.project, args.scene_name)
        if args.look:
            from .engine import script_python
            from .looks import looks

            seen = looks(m, rows, Path(args.look).resolve(), script_python(args.python))
            _out(args, [s.as_json() for s in seen], "\n".join(s.line() for s in seen))
            _say_how_to_choose(args, seen)
            return 0
        data = [{"project": r.project, "scene": r.scene, "asset": r.asset, "tier": r.tier, "blob": r.blob,
                 "size": r.size, "media": r.media, "attempt": r.client_request_id,
                 "cost": {"amount": r.cost_amount, "unit": r.cost_unit}} for r in rows]
        _out(args, data, "\n".join(f"{d['project']}/{d['scene']} {d['asset']} {d['tier']} {d['blob']}" for d in data))
        return 0
    if args.cmd == "approve":
        return _outcomes(args, [m.approve(args.asset, args.blob, _by(args), _lock_dir(args))])
    if args.cmd == "reject":
        return _outcomes(args, [m.reject(args.asset, args.blob, _by(args), _lock_dir(args), args.note)])
    if args.cmd == "accept":
        manifest = load_manifest(args.manifest, m.capabilities)
        return _outcomes(args, [m.accept(manifest, args.asset, args.by, _lock_dir(args, manifest))])
    if args.cmd == "reconcile":
        rep = m.walk()
        return _outcomes(args, rep.walked)
    if args.cmd == "resolve":
        return _outcomes(args, [m.resolve(args.asset, args.outcome or "found", args.by, args.note, client_request_id=args.attempt, cost=args.cost, job=args.found)])
    if args.cmd == "ledger" and args.ledger_cmd == "settle":
        row = m.settle_lost(args.attempt, args.cost, args.by, args.note)
        _out(args, {"attempt": row.client_request_id, "state": row.state, "cost": {"amount": row.cost_amount, "unit": row.cost_unit}},
             f"{row.client_request_id} {row.state} {row.cost_amount} {row.cost_unit}")
        return 0
    if args.cmd == "ledger":
        rows = m.ledger.report()
        _out(args, rows, "\n".join(
            f"{r['provider']:12} {r['account']:24} {r['period']} settled {r['settled']}" + (f" by the list, not measured {r['listed']}" if "listed" in r else "") + f" reserved {r['reserved']} {r['states']}" for r in rows
        ))
        return 0
    if args.cmd == "closure":
        if args.package:
            if args.lock_dir or args.scene:
                raise UsageError("closure takes a package or a scene, not both")
            ids = _package_ids(args, m)
        else:
            ids = m.closure_ids(_lock_dir(args))
        if args.closure_cmd == "export":
            ids = m.closure_export(ids, args.out)
        else:
            ids = m.closure_push(ids)
        _out(args, ids, "\n".join(ids))
        return 0
    if args.cmd == "import":
        name, entry = m.import_file(args.file, _lock_dir(args), args.by, args.name)
        _out(args, {"name": name, "entry": entry}, f"imports/{name}.json {entry['blob']}")
        return 0
    if args.cmd == "lock":
        if args.lock_cmd == "verify":
            res = m.lock_verify(_lock_dir(args))
            _out(args, res, "\n".join(f"{r['section']}/{r['id']} {r['status']}" for r in res))
            return 0 if all(r["status"] == "ok" for r in res) else 1
        if args.lock_cmd == "push":
            ids = m.lock_push(_lock_dir(args))
            _out(args, ids, "\n".join(ids))
            return 0
        p = m.lock_prune(_lock_dir(args), args.asset)
        _out(args, {"removed": str(p)}, f"removed {p}")
        return 0
    raise AssertionError(args.cmd)


def _say(line: str) -> None:
    """What happens, as it happens: standard output has the report alone."""
    print(line, file=sys.stderr, flush=True)


def _me(args: argparse.Namespace) -> str:
    """This command as it is typed again: with the state and the stores that this one was told."""
    told = [w for name in ("home", "blob_root", "remote") if (v := getattr(args, name)) for w in (f"--{name.replace('_', '-')}", v)]
    return shlex.join(["palladion-materializer", *told])


def _python(args: argparse.Namespace) -> str:
    """The interpreter that this command was told, for the subcommands that take one."""
    return f" --python {shlex.quote(told)}" if (told := getattr(args, "python", None)) else ""


def _where_to_look(args: argparse.Namespace, looks: Path) -> Callable[[str], str]:
    from .looks import shown

    return lambda project: f"{_me(args)} candidates --project {shlex.quote(project)} --look {shown(looks)}{_python(args)}"


def _materialize_again(args: argparse.Namespace, lock_dir: Path, manifest: Path) -> str:
    from .looks import shown, where

    return f"{_me(args)} materialize {where(Path(os.path.abspath(lock_dir)))} --manifest {shown(Path(os.path.abspath(manifest)))}"


def _say_how_to_choose(args: argparse.Namespace, looks: list, then: Mapping[tuple, str] = {}) -> None:
    for look in looks:
        for line in look.to_choose(_me(args)):
            _say(line)
        if look.of in then:
            _say(f"  {then[look.of]}")


def _engine_env(args: argparse.Namespace, m: Materializer) -> dict:
    """The environment of an engine command or a scene build: the store this invocation uses."""
    env = dict(os.environ)  # absolute: the builder runs in the script's directory, the engine in /
    env["PALLADION_HOME"] = str(Path(m.home).resolve())
    env["PALLADION_BLOB_ROOT"] = str(Path(m.store.root).resolve())
    return env


def _package_ids(args: argparse.Namespace, m: Materializer) -> list[str]:
    from .engine import package_blobs, palladion_cli

    cli = palladion_cli(args.package, args.palladion)
    return sorted({b["id"] for b in package_blobs(cli, os.path.abspath(args.package), _engine_env(args, m))})


def _run(args: argparse.Namespace, m: Materializer) -> int:
    import fcntl

    script = Path(os.path.realpath(args.script))
    if not script.is_file():
        raise UsageError(f"no scene script at {args.script}")
    # What the scene's things are named after: under --scene a path that need not exist, as the builder's.
    named = script if args.film_scene is None else script.with_name(f"{script.stem}.{args.film_scene}.py")
    out = Path(args.out).resolve() if args.out else named.with_name(f"{named.stem}.out")
    out.mkdir(parents=True, exist_ok=True)
    # One run per output directory: its manifest, report and package authorize what the run
    # spends, from the first build to the last step.
    held = open(out / ".materialize.lock", "a")
    try:
        fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        held.close()
        raise UsageError(f"another palladion-materializer run is using {out}; wait for it, or name another --out")
    try:
        return _run_locked(args, m, script, named, out)
    finally:
        held.close()


def _run_locked(args: argparse.Namespace, m: Materializer, script: Path, named: Path, out: Path) -> int:
    from .engine import EXIT_OK, EXIT_UNBOUND, EngineError, PackageFrames, ScriptBuilder, declared_assets, film_scenes, \
        palladion_cli, script_python
    from .formats.jsonio import dump_bytes
    from .formats.lockfile import lock_dir_for
    from .formats.project import assets_script, project_of_directory
    from .looks import looks, show_taken, show_unfit, shown
    from .orchestrate import RunLog, run, run_assets

    env = _engine_env(args, m)
    try:
        own = assets_script(project_of_directory(script.parent).root)
    except MaterializerError:  # the build says it, where it needs one
        own = None
    m.where_to_look = _where_to_look(args, out / "looks")
    choose: dict[tuple, Any] = {}

    def look(log: RunLog, script: Path, out: Path, env: Mapping[str, str]) -> None:
        if waits := {o["asset"]: o["attempt"] for s in log.steps for o in s.get("outcomes", ()) if o["outcome"] == "candidate"}:
            rows = m.candidates()
            whose = {(r.project, r.scene, r.asset) for r in rows if waits.get(r.asset) == r.client_request_id}
            seen = looks(m, [r for r in rows if (r.project, r.scene, r.asset) in whose], out / "looks", script_python(args.python), env, script.parent)
            log.look(seen)
            for x in seen:  # what the scenes of a film share waits in each of them
                choose.setdefault((x.lock_dir, x.asset, x.blobs), x)

    def one(script: Path, scene: str | None, named: Path, out: Path, env: Mapping[str, str]) -> RunLog:
        m.show_unfit = partial(show_unfit, m, out / "looks", script_python(args.python), env)
        m.show_taken = partial(show_taken, m, out / "looks")
        builder = ScriptBuilder(script, out, script_python(args.python), env, scene=scene)
        m.typed = lambda lock_dir: _materialize_again(  # what the project shares has a manifest of its own beside the scene's
            args, lock_dir, out / ("requests.json" if Path(lock_dir).name == lock_dir_for(named).name else "project-requests.json"))
        log = run(builder, m, lock_dir_for(named), frames=lambda package: PackageFrames(
            palladion_cli(script, args.palladion), package, args.conditioning_preset, env))
        look(log, script, out, env)
        return log

    def keep(where: Path, report: dict) -> None:
        where.mkdir(parents=True, exist_ok=True)
        (where / "materialize.json").write_bytes(dump_bytes(report))

    def last(logs: list[RunLog]) -> None:
        """What is typed next, and what nobody asked for here."""
        _say_how_to_choose(args, list(choose.values()), m.once_chosen)
        its = [x.left for x in logs if x.left is not None] if all(x.package for x in logs) else []  # one that wasn't built shows who knows what
        if its and (left := set.intersection(*its)):
            _say(f"{own.name} also declares {', '.join(sorted(left))}: not shown here, so not made; `{_me(args)} run {shown(own)}{_python(args)}` makes all")

    if own is not None and os.path.realpath(own) == str(script):
        m.show_unfit = partial(show_unfit, m, out / "looks", script_python(args.python), env)
        m.show_taken = partial(show_taken, m, out / "looks")
        m.typed = lambda lock_dir: _materialize_again(args, lock_dir, out / "requests.json")
        try:
            log = run_assets(declared_assets(script, out, script_python(args.python), env), m, lock_dir_for(script))
        except EngineError as e:
            log = RunLog().stop(str(e))
        look(log, script, out, env)
        scenes = []
    else:
        log = one(script, args.film_scene, named, out, env)
        scenes = film_scenes(script, out) if args.film_scene is None and log.package is None and \
            log.builds and log.builds[-1]["status"] in (EXIT_OK, EXIT_UNBOUND) else []
    if not scenes:
        keep(out, log.as_json())
        _out(args, log.as_json(), "\n".join(log.lines()))
        last([log])
        return 0 if log.ok else 1
    # A film: each scene has a lock directory of its own, so each is a run of its own. One that has to wait, for a
    # person's go-ahead say, holds up none of the others.
    logs: dict[str, RunLog] = {}
    for s in scenes:
        m.say = lambda line, name=s.name: _say(f"{name}: {line}")
        try:
            logs[s.name] = one(s.script, s.scene, s.named, out / s.name, {**env, **s.environment})
        except (UsageError, ConfigError, EngineError, MaterializerError, RemoteError) as e:
            logs[s.name] = RunLog(code=getattr(e, "code", None)).stop(str(e))
        keep(out / s.name, logs[s.name].as_json())
        keep(out, {"ok": all(x.ok for x in logs.values()) and len(logs) == len(scenes),
                   "scenes": {name: x.as_json() for name, x in logs.items()}})
        if not args.json:
            print("\n".join(f"{s.name}: {line}" for line in logs[s.name].lines()), flush=True)
    if args.json:
        print((out / "materialize.json").read_text())
    last(list(logs.values()))
    return 0 if all(x.ok for x in logs.values()) else 1


def _blob(args: argparse.Namespace, store: BlobStore, remote: Any, env: dict) -> int:
    from .config import load_config

    if remote == "config":
        remote = open_remote(load_config(args.home, env).remote)
    try:
        return _blob_cmd(args, store, remote)
    finally:
        if remote is not None:
            remote.close()


def _blob_cmd(args: argparse.Namespace, store: BlobStore, remote: Any) -> int:
    c = args.blob_cmd
    if c == "put":
        blob = store.put_file(args.file)
        _out(args, {"blob": blob}, blob)
        return 0
    if c == "get":
        if remote is not None:
            hydrate(store, remote, [args.id])
        path = store.check(args.id)
        if args.out:
            shutil.copyfile(path, args.out)
        _out(args, {"path": str(args.out or path)}, str(args.out or path))
        return 0
    if c == "verify":
        res = {i: store.verify(i) for i in args.ids}
        _out(args, res, "\n".join(f"{i} {'ok' if ok else 'BAD'}" for i, ok in res.items()))
        return 0 if all(res.values()) else 1
    if remote is None:
        raise UsageError("no blob remote is configured")
    if c == "push":
        ids = push(store, remote, args.ids)
    elif c == "hydrate":
        ids = hydrate(store, remote, args.ids)
    else:
        url = remote.presign(args.id, args.ttl)
        _out(args, {"url": url}, url)
        return 0
    _out(args, ids, "\n".join(ids))
    return 0


def main(argv: list[str] | None = None) -> None:
    try:
        code = run(argv)
    except (UsageError, ConfigError, LedgerSchemaError) as e:
        print(f"palladion-materializer: {e}", file=sys.stderr)
        code = 2
    except (MaterializerError, RemoteError) as e:
        print(f"palladion-materializer: {e}", file=sys.stderr)
        code = 1
    sys.exit(code)


if __name__ == "__main__":
    main()
