"""The materialization order of root I2 for one scene script (C6-D11; the note "Orchestration
and its two ports").

``run`` drives the build loop through the builder port (``engine.ScriptBuilder`` against
``C1``'s runner, a fake in tests):

1. build; the manifest lists the speech the script declared, and the build exits with the
   unbound status (4) while the lock directory does not bind it;
2. on that status, materialize the manifest's speech (locked on delivery, C6-D1) and
3. build again, until a build succeeds (0). Steps 4-6 happen inside that build's package.

Every build's speech set is checked against what earlier builds of the run declared before
anything is spent (``SpeechDrift``, ``SPEECH_REQUEST_DRIFT``). A script that reads a
narration's length at module level stops there, and the exit hook writes a partial manifest;
such a script needs one build per place it reads a length, so additions before the first
complete build are how it proceeds, and a request a partial manifest held that the complete
build does not is reported as materialized and not used, with its cost. So is a video the
complete build declares and its package does not play: no ``GeneratedClip`` of that key, from
the runner's report ``generated``, read only when that report names the manifest served
(``requests_manifest``, ``Build.generated``); otherwise nothing is said of use.

The loop stops, naming the ids, when a build reports unbound a request this run's speech
step found or made locked (the script reads another lock directory or blob store than the
materializer writes), and with nothing spent on any other failing status. One of those it
mends itself: where a blob that a lock names isn't here (a fresh clone), it fetches what the
scene, or each scene of a film, shows from the remote and builds again. After the
successful build, 7 and 8: conditioning frames are rendered from its package through the
frame-source port and image and video requests are materialized.
"""

from __future__ import annotations

import os
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Protocol

from .blobstore.remote import RemoteError
from .codes import ASSET_SCOPE_CONFLICT, LOCK_BLOB_MISSING, PROJECT_MISMATCH, MaterializerError
from .conditioning import FrameSource
from .core import RETRYABLE, Materializer, Outcome, Report, bindings, depends_on, long
from .engine import EXIT_OK, EXIT_UNBOUND, Build
from .formats.drift import SpeechDrift, speech_requests
from .formats.lockfile import LockDirectory
from .formats.manifest import KINDS, sha256_id, under, validate_manifest
from .formats.jsonio import canonical_bytes
from .formats.made import sources
from .formats.lockfile import lock_dir_for
from .formats.project import assets_script, project_of_directory
from .formats.recipes import DEFAULT as RECIPES

# Outcomes of the speech step after which the request is bound in this checkout.
_BOUND = frozenset({"locked", "adopted"})
_DONE = _BOUND | {"candidate"}  # and of generation: nothing is left but to choose


@dataclass
class _Shared:
    """The project's own assets, as one scene's build uses them: what the project's script declares, all of it, and
    the ids that this scene shows."""

    manifest: dict
    scene: dict
    uses: list[str]
    lock_dir: Path
    scene_lock: Path | None  # none: no scene is built, all of them are made
    materializer: Materializer

    @classmethod
    def of(cls, b: Build, m: Materializer, lock_dir: str | os.PathLike[str]) -> "_Shared | None":
        if b.manifest is None:
            return None
        # What the scene shows of the project's, and what its own requests are made from.
        uses = {*b.manifest.get("uses", ()), *(i["source"]["id"] for r in b.manifest["requests"] for i in sources(r) if "scope" in i["source"])}
        if b.project_manifest is None:
            if not uses:
                return None
            raise MaterializerError(PROJECT_MISMATCH, f"{', '.join(sorted(uses))}: of the project, and the build left no "
                                    "project-requests.json that declares it", ids=tuple(sorted(uses)))
        manifest = validate_manifest(b.project_manifest, m.capabilities)
        own = assets_script(project_of_directory(Path(os.path.realpath(lock_dir)).parent).root)
        if own is None or own.stem != manifest["scene"]:
            raise MaterializerError(PROJECT_MISMATCH, f"the build declares assets of the project in {manifest['scene']}.py, and "
                                    f"palladion.json names {own.name if own else 'no script of its assets'}")
        return cls(manifest, b.manifest, sorted(uses), lock_dir_for(own), Path(lock_dir), m)

    def check(self) -> None:
        """Before anything is spent in either scope: no id is both's, and the script says the same to every scene."""
        def all_of(manifest: dict, lock: LockDirectory) -> set[str]:
            return {r["id"] for r in manifest["requests"]} | set(lock.asset_ids() if lock.header_path.is_file() else ())

        by_id = {r["id"]: r for r in self.manifest["requests"]}
        if self.scene_lock is not None and (both := sorted(all_of(self.manifest, LockDirectory(self.lock_dir)) & all_of(self.scene, LockDirectory(self.scene_lock)))):
            raise MaterializerError(ASSET_SCOPE_CONFLICT, f"{', '.join(both)}: declared by {self.manifest['scene']}.py for the "
                                    f"project and by scene {self.scene['scene']}; give the scene's another id", ids=tuple(both))
        if steps := sorted(i for i in self.uses if by_id.get(i, {}).get("approve") == "on-delivery"):
            raise MaterializerError(PROJECT_MISMATCH, f"{', '.join(steps)}: a step that is bound as it comes, which nobody approves by "
                                    "name: use the thing that it is a step of", ids=tuple(steps))
        if lost := sorted(set(self.uses) - set(by_id)):
            raise MaterializerError(PROJECT_MISMATCH, f"{', '.join(lost)}: used, and not declared by {self.manifest['scene']}.py",
                                    ids=tuple(lost))
        d = self.manifest.get("declared")
        if d is None:
            raise MaterializerError(PROJECT_MISMATCH, "project-requests.json doesn't say which script declared it, and for which scene")
        # All of each declaration but where it stands in the script: another source, tier or number of takes is paid for, too.
        said = {i: sha256_id(canonical_bytes({k: v for k, v in r.items() if k != "origin"})) for i, r in by_id.items()}
        # Newer chains and recipes write the same script's requests otherwise, so only what one version of them wrote is compared.
        script = sha256_id(canonical_bytes({"script": d["script"], "recipes": {n: s.version for n, s in RECIPES.items()},
                                            "chains": max((r["asked"]["version"] for r in by_id.values() if "asked" in r), default=0)}))
        other = self.materializer.ledger.declare(self.manifest["project"], self.manifest["scene"], script, d["by"], said)
        if other:
            rid, who = next(iter(sorted(other.items())))
            raise MaterializerError(PROJECT_MISMATCH, f"{self.manifest['scene']}.py declares {rid} otherwise in scene {d['by']} than "
                                    f"in scene {who}: an asset of the project is the same in every scene, so nothing in it may "
                                    "depend on the scene that reads it", ids=tuple(sorted(other)))

    def needed(self) -> set[str]:
        """What this scene uses and all that it is made from."""
        deps = depends_on(self.manifest)
        return {x for i in self.uses for x in (i, *under(i, deps))}

    def left(self) -> set[str]:
        """The things that are declared, not there yet, and nothing to this scene."""
        return {r["id"] for r in self.manifest["requests"] if "for" not in r} - self.needed() - bindings(self.lock_dir).keys()

    def speech(self) -> dict[str, str]:
        needed = self.needed()
        return {i: h for i, h in speech_requests(self.manifest).items() if i in needed}

    def materialize(self, kinds: list[str]) -> Report:
        needed = self.needed()  # a step is named by a thing alone, its own or one made from it, so that one which stands costs nothing
        ids = [r["id"] for r in self.manifest["requests"] if r["id"] in needed and ("for" not in r or r["id"] in self.uses)]
        return self.materializer.materialize(self.manifest, self.lock_dir, ids=ids, kinds=kinds) if ids else Report()


class Builder(Protocol):
    """The builder port: one run of the scene script per call."""

    def build(self) -> Build: ...


@dataclass
class RunLog:
    """What a run did, in order. ``steps`` are JSON objects; ``ok`` is whether it ended with a
    closed package and nothing left to do or to decide."""

    steps: list[dict] = field(default_factory=list)
    ok: bool = False
    package: str | None = None
    stopped: str | None = None  # why the run stopped short
    retry: bool = False  # the resume walk left work to retry (a remote that did not take a result)
    code: str | None = None  # the diagnostic code that stopped it (SPEECH_REQUEST_DRIFT)
    ids: list[str] = field(default_factory=list)  # the ids that stopped it
    outcomes: list[Outcome] = field(default_factory=list)  # the outcomes that stopped it
    unused: list[dict] = field(default_factory=list)  # materialized and not used, with their cost
    left: set[str] | None = None  # the project's things that this scene doesn't show and nobody made yet; none: it shows none of them

    def step(self, kind: str, **fields: Any) -> dict:
        s = {"step": kind, **fields}
        self.steps.append(s)
        return s

    def stop(self, why: str, ids: list[str] = (), outcomes: list[Outcome] = ()) -> "RunLog":
        self.stopped, self.ids, self.outcomes = why, sorted(ids), list(outcomes)
        self.step("stop", reason=why, ids=self.ids, outcomes=[o.as_json() for o in self.outcomes])
        return self

    @property
    def builds(self) -> list[dict]:
        return [s for s in self.steps if s["step"] == "build"]

    def look(self, looks: list) -> None:
        """The pages of what waits for a person (``looks.looks``)."""
        self.step("look", pages=[x.as_json() for x in looks], lines=[x.line() for x in looks])

    def as_json(self) -> dict:
        return {"format": "palladion.materializer-run/0", "ok": self.ok, "package": self.package,
                "stopped": self.stopped, "code": self.code, "retry": self.retry, "ids": self.ids, "unused": self.unused, "steps": self.steps}

    def lines(self) -> list[str]:
        out, failed = [], ""
        for s in self.steps:
            k = s["step"]
            if k == "build":
                state = "complete" if s["complete"] else "partial"
                out.append(f"build {s['n']}: status {s['status']}, {state} manifest, speech "
                           f"{', '.join(s['speech']) or 'none'}"
                           + (f"; unbound {', '.join(s['unbound'])}" if s["unbound"] else ""))
                failed = s.get("output", "")
            elif k == "restore":
                failed = ""  # it failed for want of these
                out.append(f"restore: {', '.join(s['ids'])}, from the store that the project shares; nothing was spent")
            elif k in ("speech", "generation", "resume"):
                for o in s["outcomes"]:
                    out.append(f"{k}: " + (f"{o['of']} " if o.get("of") else "") + f"{o['asset']} {o['outcome']}" + (f" {o['code']}" if o.get("code") else "")
                               + (f" ({o['message']})" if o.get("message") else ""))
                if not s["outcomes"]:
                    out.append(f"{k}: nothing to do")
            elif k == "unused":
                cost = s["cost"]
                why = ("and not used: no clip of the built package plays it" if s.get("request_kind") == "video"
                       else "for a scene the script made and did not run")
                out.append(f"unused: {s['id']} was materialized {why}"
                           + (f"; it cost {cost['amount']} {cost['unit']}" if cost else ""))
            elif k == "stop":
                out += [f"  {line}" for line in failed.splitlines()]  # what the script itself said, last
                out.append(f"stopped: {s['reason']}" + (f" ({', '.join(s['ids'])})" if s["ids"] else ""))
            elif k == "push":
                out.append(f"push: the remote holds the lock's {len(s['ids'])} blobs")
            elif k == "look":
                out += s["lines"]
            elif k == "done":
                out.append(f"done: {s['package']}" if s["package"] else "done")
        return out


def run(
    builder: Builder,
    materializer: Materializer,
    lock_dir: str | os.PathLike[str],
    *,
    frames: Callable[[Path], FrameSource] | None = None,
) -> RunLog:
    """Take a scene script to locked speech and a closed package, then steps 7 and 8, and end by
    pushing every blob the lock names when a remote is configured (none is not an error).

    ``frames`` makes the frame source over the successful build's package; without it a
    render conditioning source waits. A drift stops the run with ``code``
    ``SPEECH_REQUEST_DRIFT`` and the differing ids, before anything is spent on them.
    """
    log = RunLog()
    drift = SpeechDrift()
    bound_here: dict[str, Outcome] = {}  # ids this run's speech steps found or made bound
    blockers: list[str] = []  # the ids the last build reported unbound, which this run then bound
    _resumed(log, materializer)
    for d in _locks_read(lock_dir):
        materializer.restore_letters(d)
    while True:
        lock_before = bindings(lock_dir)  # what this build's package can show
        n, began = len(log.builds) + 1, time.monotonic()
        materializer.say(f"build {n} begins")
        b = builder.build()
        how = {EXIT_OK: "is there", EXIT_UNBOUND: "stopped for speech that isn't there yet,"}.get(b.status, f"failed with status {b.status}")
        materializer.say(f"build {n} {how} after {long(time.monotonic() - began)}")
        try:
            current = speech_requests(validate_manifest(b.manifest, materializer.capabilities)) if b.manifest else {}
            shared = _Shared.of(b, materializer, lock_dir)
            if shared is not None:
                shared.check()
                log.left = shared.left()
                current.update(shared.speech())
        except MaterializerError as e:  # an asset ring (CONDITIONING_CYCLE), a manifest the formats refuse
            log.code = e.code
            return log.stop(f"{e.code}: {e.message}", list(e.ids))
        log.step("build", n=len(log.builds) + 1, status=b.status, complete=b.complete, speech=sorted(current),
                 unbound=b.unbound, **({"output": b.output} if b.status not in (EXIT_OK, EXIT_UNBOUND) else {}))
        if b.status not in (EXIT_OK, EXIT_UNBOUND):
            try:
                got = _restored(b, materializer, lock_dir)
            except MaterializerError as e:
                log.code = e.code
                return log.stop(f"{e.code}: {e.message}", list(e.ids))
            if got:
                log.step("restore", ids=got)
                continue
            return log.stop(f"build {len(log.builds)} exited with status {b.status}; nothing was spent on it")
        if b.status == EXIT_UNBOUND and b.manifest is None:
            return log.stop(f"build {len(log.builds)} reported unbound speech but wrote no requests.json")
        if b.status == EXIT_OK and b.package is None:
            return log.stop(f"build {len(log.builds)} exited 0 with no package of its own: the script did not reach "
                            "palladion.run")
        if b.status == EXIT_OK and b.unbound:  # the runner's --rehearse: silence over estimated words
            return log.stop(f"build {len(log.builds)} is a rehearsal, whose speech is estimated: run the script "
                            "without --rehearse; nothing was spent on it", b.unbound)
        try:
            drift.check(current, complete=b.complete)
        except MaterializerError as e:
            log.code = e.code
            return log.stop(f"{e.code}: {e.message}", list(e.ids))
        if b.status == EXIT_OK:
            break
        dropped = [i for i in blockers if i not in current] if not b.complete else []
        if dropped:  # a partial build advances past what stopped the last one; this one replaced it
            return log.stop("the build no longer declares what stopped the previous one, which this run bound: the "
                            "script declares other requests on each run, and would spend on every build", dropped)
        stuck = [i for i in b.unbound if i in bound_here]
        if stuck:
            return log.stop("the build reports unbound what this run's speech step bound: the script reads another "
                            "lock directory or blob store than the materializer writes", stuck)
        if not b.unbound:
            return log.stop(f"build {len(log.builds)} exited with the unbound status naming no request")
        rep = shared.materialize(["speech"]) if shared is not None else Report()
        its = materializer.materialize(b.manifest, lock_dir, kinds=["speech"])
        rep.outcomes += its.outcomes
        rep.walked += its.walked
        log.step("speech", outcomes=[o.as_json() for o in rep.outcomes], walked=[o.as_json() for o in rep.walked])
        open_ = [o for o in rep.outcomes if o.outcome not in _BOUND]
        if open_:
            return log.stop("speech is not bound: a later run, or a person, has to act first",
                            [o.asset for o in open_], open_)
        for o in rep.outcomes:  # the first outcome is the one that bound it (a call, or none)
            bound_here.setdefault(o.asset, o)
        blockers = list(b.unbound)

    log.package = str(b.package) if b.package is not None else None
    lock = LockDirectory(lock_dir)
    for rid in drift.unused():
        entry = lock.read_asset(rid) if lock.header_path.is_file() else None
        o = bound_here.get(rid)
        item = {"id": rid, "cost": entry["provenance"]["cost"] if entry else None,
                "attempt": entry["provenance"]["client_request_id"] if entry else None,
                "paid_this_run": bool(o and o.outcome == "locked" and o.attempt)}  # adopted: no call
        log.unused.append(item)
        log.step("unused", **item)

    calls = [k for k in KINDS if k != "speech"]
    if shared is not None:  # the project's assets first: a scene's own may be made from them
        if not _shared_made(log, shared, calls):
            return log
    generation = [r for r in (b.manifest or {}).get("requests", []) if r["kind"] in calls]
    if generation:
        # A frame source of this build's package alone: a new one for every run's last build.
        if frames is not None:
            materializer.conditioner.frame_source = frames(b.package) if b.package is not None else None
        try:
            rep = materializer.materialize(b.manifest, lock_dir, kinds=calls, bound_before=lock_before)
        except MaterializerError as e:  # CONDITIONING_CYCLE, a project check: refused before anything is spent
            log.code = e.code
            return log.stop(f"{e.code}: {e.message}", list(e.ids))
        log.step("generation", outcomes=[o.as_json() for o in rep.outcomes], walked=[o.as_json() for o in rep.walked])
        _unused_videos(log, b, lock, materializer, rep.outcomes)
        waiting = [o for o in rep.outcomes if o.code or o.outcome not in _DONE]
        if waiting:
            return log.stop("generation is not done", [o.asset for o in waiting], waiting)
    return _closed(log, materializer, [lock.path, *([shared.lock_dir] if shared is not None else [])])


def _locks_read(lock_dir: str | os.PathLike[str]) -> list[Path]:
    """The lock directories that a scene's build reads: its own, and that of the project's assets."""
    try:
        own = assets_script(project_of_directory(Path(os.path.realpath(lock_dir)).parent).root)
    except MaterializerError:  # the build says it, where it needs a project
        own = None
    return [Path(lock_dir), *([lock_dir_for(own)] if own is not None else [])]


def _restored(b: Build, materializer: Materializer, lock_dir: str | os.PathLike[str]) -> list[str]:
    """Fetches what a build failed for want of, or each scene of a film: in a fresh clone what the locks name is in the remote, and was paid
    for. The names of what is here now and was not; none where it failed for something else."""
    got: set[str] = set()
    for lock, its in ((Path(lock_dir), b), *b.scenes):
        if its.code == LOCK_BLOB_MISSING:
            shared = _Shared.of(its, materializer, lock)
            got.update(materializer.restore(lock), materializer.restore(shared.lock_dir, shared.uses) if shared is not None else ())
    return sorted(got)


def _resumed(log: RunLog, materializer: Materializer) -> None:
    """Resume is free (C6-D9): open rows walk forward before the first build reads the lock, even
    when that build then needs nothing materialized."""
    walked = materializer.walk()
    if walked.walked:
        log.step("resume", outcomes=[o.as_json() for o in walked.walked])
        log.retry = any(o.outcome in RETRYABLE for o in walked.walked)


def run_assets(manifest: dict, materializer: Materializer, lock_dir: str | os.PathLike[str]) -> RunLog:
    """Makes all that the project's own script declares (``manifest``), with no scene and no build."""
    log = RunLog()
    try:
        manifest = validate_manifest(manifest, materializer.capabilities)
        things = [r["id"] for r in manifest["requests"] if "for" not in r]
        shared = _Shared(manifest, {}, things, Path(lock_dir), None, materializer)
        shared.check()
        _resumed(log, materializer)
        return _closed(log, materializer, [shared.lock_dir]) if _shared_made(log, shared, list(KINDS)) else log
    except MaterializerError as e:
        log.code = e.code
        return log.stop(f"{e.code}: {e.message}", list(e.ids))


def _shared_made(log: RunLog, shared: _Shared, kinds: list[str]) -> bool:
    rep = shared.materialize(kinds)
    log.step("generation", scope="project", outcomes=[o.as_json() for o in rep.outcomes], walked=[o.as_json() for o in rep.walked])
    if waiting := [o for o in rep.outcomes if o.code or o.outcome not in _DONE]:
        log.stop("the project's assets are not done", [o.asset for o in waiting], waiting)
    return not waiting


def _closed(log: RunLog, materializer: Materializer, locks: list[Path]) -> RunLog:
    """A clone builds from the lock: the remote holds what it names (C6-D7). No lock names nothing."""
    held = [d for d in locks if LockDirectory(d).header_path.is_file()]
    if materializer.remote is not None and held:
        try:
            pushed = sorted({i for d in held for i in materializer.lock_push(d)})
        except MaterializerError as e:  # LOCK_BLOB_MISSING: a blob in neither the store nor the remote
            log.code = e.code
            return log.stop(f"{e.code}: {e.message}", list(e.ids))
        except (RemoteError, OSError) as e:  # the remote, or a lock entry that cannot be read
            return log.stop(f"the lock's blobs did not all reach the remote: {e}")
        log.step("push", ids=pushed)
    log.step("done", package=log.package)
    log.ok = not log.retry  # a recovery left to retry is not success, though the package is built
    return log


def _unused_videos(log: RunLog, b: Build, lock: LockDirectory, materializer: Materializer, outcomes) -> None:
    """Each video the build's manifest declares that its package plays in no ``GeneratedClip``
    (``Build.generated``, the keys the runner read from the package) and that has a result, as
    an ``unused`` step with what it cost, as speech's (C6-D11). Its cost and attempt are one
    attempt's ledger row: the attempt this invocation sent (``Outcome.called``, whatever came of
    it, so ``paid_this_run``), or else a delivered candidate's; with neither, the take the lock
    binds, at its provenance, not paid this run. A report without ``generated``, or one that
    does not name the manifest served, says nothing of use."""
    played = b.generated
    if played is None:
        return
    by_asset = {o.asset: o for o in outcomes}
    for r in (b.manifest or {}).get("requests", []):
        rid = r["id"]
        if r["kind"] != "video" or rid in played:
            continue
        o = by_asset.get(rid)
        called = bool(o is not None and o.called)
        if o is not None and o.attempt and (called or o.outcome == "candidate"):
            cost, attempt = _attempt_cost(materializer, o.attempt), o.attempt
        else:
            entry = lock.read_asset(rid) if lock.header_path.is_file() and lock.asset_path(rid).is_file() else None
            if entry is None:
                continue  # nothing sent or bound for it (refused before a call, waiting for its go-ahead)
            cost, attempt = entry["provenance"]["cost"], entry["provenance"]["client_request_id"]
        item = {"id": rid, "request_kind": "video", "cost": cost, "attempt": attempt, "paid_this_run": called}
        log.unused.append(item)
        log.step("unused", **item)


def _attempt_cost(materializer: Materializer, attempt: str) -> dict | None:
    rows = materializer.ledger.find("client_request_id = ?", (attempt,))
    if not rows or rows[0].cost_amount is None:
        return None
    return {"amount": rows[0].cost_amount, "unit": rows[0].cost_unit}
