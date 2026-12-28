"""Jobs on a machine with a card: a folder each, found by its name, and a worker that takes them one after another.

    python3 jobs.py put <root> <id>       a tar on standard input: job.json and in/<n>; whole, or not at all
    python3 jobs.py state <root> <id> [lane]    {"state": "queued" | "running" | "done" | "absent", ...}; keeps a worker
                                          going. A lane told anew (JSON) is that of a job which nobody has begun, and
                                          this code makes it
    python3 jobs.py find <root> <id> [lane]     the same; one that isn't there never will be from now on
    python3 jobs.py get <root> <id>       a tar of what came out, on standard output
    python3 jobs.py drop <root> <id>      its result is kept elsewhere: the folder goes
    python3 jobs.py has <root> <model>    {"lacks": why it can't be used there, or null}
    python3 jobs.py about <root>          what is there: files, programs, jobs, the card
    python3 jobs.py work <root> <lane> <minutes> <idle seconds> <GB of the card, or 0 for all>

``<root>/jobs/<id>`` holds ``job.json`` and ``in/`` from the start, ``taken.json`` once a worker has it (who, since when,
the how-manieth time), ``beat`` while it is at work, and ``done.json`` last, whole. A name is given once: ``put`` renames
a finished folder into place, so a second one of the same name changes nothing, and ``find`` leaves a mark where nothing
is, so that a sending which was still on its way when its sender was killed can't begin what was already given up.

A **lane** is one way of getting at the card (a queue's command line, a share of its memory, a time); another way is
another lane, though it be for the same kinds. It has one worker at most,
which ends when nothing has come for a while, so the card isn't held (it stays while a result is fetched); whoever asks
after a job starts one again where it is needed. A worker that died leaves a job without ``done.json``: the next one makes it once more, then says it failed.
Seconds are counted from a worker's start, or from the end of the job before, to the job's end, those of a dead worker
up to its last beat; the wait for more work after the last job is nobody's. The price is the one that the job came with.
"""

from __future__ import annotations

import contextlib
import fcntl
import hashlib
import importlib.util
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tarfile
import threading
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,99}")
TRIES = 2  # how often a job is begun whose worker dies
STARTS = 3  # how often a lane's worker is started that then takes nothing
LEAVES_S = 15  # how long before its lane's time is up a worker lets go
FETCHING_S = 240  # how long a worker stays for a result that is being fetched, over a slow line
KEPT_S = 14 * 86400  # what failures were made from and marks lie so long


def write(path: Path, data) -> None:
    data = data if isinstance(data, bytes) else json.dumps(data).encode()
    part = path.with_name(f".{path.name}.{os.getpid()}.{threading.get_ident()}")
    with open(part, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(part, path)


def read(path: Path):
    try:
        return json.loads(path.read_bytes())
    except FileNotFoundError:
        return None


@contextlib.contextmanager
def locked(path: Path):
    with open(path, "a") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        yield


def held(path: Path) -> bool:
    """Whether a process holds this lock now."""
    with open(path, "a") as f:
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return True
    return False


class Jobs:
    def __init__(self, root: str):
        self.root = Path(root).expanduser().resolve()
        self.dir = self.root / "jobs"
        self.dir.mkdir(parents=True, exist_ok=True)
        (self.root / "lanes").mkdir(exist_ok=True)
        self.claims = self.root / "claims"  # locked by whoever begins a job, or says anew how it is to be made

    def folder(self, name: str) -> Path:
        if not NAME.fullmatch(name):
            raise SystemExit(f"no name for a job: {name!r}")
        return self.dir / name

    # --- what is asked from outside -----------------------------------------------------------

    def put(self, name: str, stream) -> dict:
        folder = self.folder(name)
        if not folder.exists():
            part = self.dir / f".{name}.{os.getpid()}"
            shutil.rmtree(part, ignore_errors=True)
            (part / "in").mkdir(parents=True)
            try:
                with tarfile.open(fileobj=stream, mode="r|") as tar:
                    for member in tar:
                        if not member.isreg() or not re.fullmatch(r"job\.json|in/[0-9]+", member.name):
                            raise SystemExit(f"unexpected in a job: {member.name!r}")
                        with open(part / member.name, "wb") as out:
                            shutil.copyfileobj(tar.extractfile(member), out)
                job = read(part / "job.json")
                for i, item in enumerate(job["inputs"]):
                    if sha256(part / "in" / str(i)) != item["sha256"]:
                        raise SystemExit(f"input {i} arrived broken")
                write(part / "at", str(time.time()).encode())
                with contextlib.suppress(OSError):  # it is there by now, or given up: what is there stays
                    os.rename(part, folder)
            finally:
                shutil.rmtree(part, ignore_errors=True)
        return self.state(name)

    def state(self, name: str, *, give_up: bool = False, lane: dict | None = None) -> dict:
        folder = self.folder(name)
        if not folder.exists():
            if not give_up:
                return {"state": "absent"}
            part = self.dir / f".{name}.void.{os.getpid()}"
            part.mkdir()
            write(part / "void", b"")
            try:
                os.rename(part, folder)
                return {"state": "absent"}
            except OSError:  # it arrived this moment
                shutil.rmtree(part, ignore_errors=True)
        if (folder / "void").exists():
            return {"state": "absent"}
        if (done := read(folder / "done.json")) is not None:
            return {"state": "done", **done}
        if lane is not None:
            with locked(self.claims):
                job = read(folder / "job.json")
                now = {**job, "code": HERE.name, "lane": lane}
                if now != job and not (folder / "taken.json").exists() and not (folder / "done.json").exists():
                    write(folder / "job.json", now)
        self.keep_going(folder)
        if (done := read(folder / "done.json")) is not None:
            return {"state": "done", **done}
        return {"state": "running"} if (folder / "taken.json").exists() else {"state": "queued", **self.waits(folder)}

    def waits(self, folder: Path) -> dict:
        """What there is to say of a job that nobody has begun: how many of its lane come before it, or, while the lane's
        command itself waits for the card, the last line that it printed."""
        job = read(folder / "job.json")
        if job is None:
            return {}
        lane = job["lane"]["name"]
        if held(self.locks(lane)[1]):
            jobs = [f for f, _ in self.open(lane)]
            return {"before": jobs.index(folder)} if folder in jobs else {}
        log = self.root / "lanes" / f"{lane}.log"
        said = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", log.read_text(errors="replace")[-2000:]).split("\n") if log.exists() else []
        lines = [part for line in said for part in line.split("\r") if part.strip()]
        return {"said": lines[-1].strip()[:160]} if lines else {}

    def get(self, name: str, stream) -> None:
        folder = self.folder(name)
        with open(self.root / "fetching", "a") as hold:
            fcntl.flock(hold, fcntl.LOCK_SH)
            with tarfile.open(fileobj=stream, mode="w|") as tar:
                for row in read(folder / "done.json")["files"]:
                    tar.add(folder / "out" / row["path"], row["path"], recursive=False)

    def drop(self, name: str) -> dict:
        folder, gone = self.folder(name), self.dir / f".{name}.gone.{os.getpid()}"
        with contextlib.suppress(FileNotFoundError):
            os.rename(folder, gone)
            shutil.rmtree(gone, ignore_errors=True)
        return {"state": "absent"}

    # --- workers ------------------------------------------------------------------------------

    def locks(self, lane: str) -> tuple[Path, Path]:
        """Held by the command that a worker was started with (a queue's, while it waits), and by the worker itself."""
        at = self.root / "lanes"
        return at / f"{lane}.started", at / f"{lane}.working"

    def keep_going(self, folder: Path) -> None:
        """Sees to it that a worker is there for this job, or waits in the queue."""
        job = read(folder / "job.json")
        lane = job["lane"]
        started, working = self.locks(lane["name"])
        with locked(self.root / "lanes" / f"{lane['name']}.starting"):
            if held(started) or held(working) or (folder / "done.json").exists():
                return
            taken = read(folder / "taken.json") or {"tries": 0, "lost": 0.0}
            count = self.root / "lanes" / f"{lane['name']}.starts"  # taken away by a worker that begins a job
            n = (read(count) or 0) + 1
            log = self.root / "lanes" / f"{lane['name']}.log"
            if n > STARTS:
                said = log.read_text(errors="replace")[-600:].strip() if log.exists() else ""
                count.unlink()
                finish(folder, ok=False, seconds=lost(folder, taken), reason=f"no worker came up in {STARTS} starts: {said}")
                return
            write(count, n)
            code = self.root / "code" / job["code"] / "jobs.py"
            command = " ".join(filter(None, [
                lane["run"].replace("{minutes}", str(lane["minutes"])), "python3 -B", quoted(code), "work", quoted(self.root),
                lane["name"], str(lane["minutes"]), str(lane["idle_s"]), str(lane["card_gb"])]))
            with open(started, "a") as hold, open(log, "wb") as out:
                fcntl.flock(hold, fcntl.LOCK_EX)  # the command inherits it, and it is free when that has ended
                subprocess.Popen(["sh", "-c", "exec " + command], stdin=subprocess.DEVNULL, stdout=out, stderr=out,
                                 start_new_session=True, pass_fds=(hold.fileno(),), cwd=self.root)

    def open(self, lane: str) -> list[tuple[Path, dict]]:
        """The jobs of a lane that aren't done, the oldest first, with what each was told."""
        found = []
        for folder in self.dir.iterdir():
            if folder.name.startswith(".") or (folder / "done.json").exists() or (folder / "void").exists():
                continue
            job = read(folder / "job.json")
            if job is not None and job["lane"]["name"] == lane:
                with contextlib.suppress(FileNotFoundError):  # done, fetched and cleared away this moment
                    found.append((float((folder / "at").read_text()), folder.name, folder, job))
        return [(folder, job) for _, _, folder, job in sorted(found, key=lambda f: f[:2])]

    def next(self, lane: str, code: str) -> tuple[Path | None, bool]:
        """The oldest job of this lane that this code is to make, and whether other code's jobs wait."""
        jobs = self.open(lane)
        return next((f for f, job in jobs if job["code"] == code), None), any(job["code"] != code for _, job in jobs)

    def work(self, lane: str, minutes: float, idle_s: float, card_gb: float) -> None:
        since, over = time.time(), time.monotonic() + minutes * 60 - LEAVES_S
        for _ in range(50):  # whoever looks whether it is held holds it for a moment
            hold = open(self.locks(lane)[1], "a")
            try:
                fcntl.flock(hold, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                hold.close()
                time.sleep(0.1)
        else:
            return print("another worker is at work in this lane")
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # a queue that ends the job: the models go, too
        me, models, last, made = f"{os.getpid()}-{int(since)}", None, time.monotonic(), 0
        ended = last  # the last job
        self.sweep()
        try:
            while True:
                folder, others = self.next(lane, HERE.name)
                if folder is None:
                    if held(self.root / "fetching") and time.monotonic() - ended < FETCHING_S:
                        last = time.monotonic()  # whoever is at that will want the next thing made
                    if others or time.monotonic() - last > idle_s or time.monotonic() > over:
                        return
                    time.sleep(0.2)
                    continue
                with locked(self.claims):
                    job = read(folder / "job.json")
                    if job is None or job["lane"]["name"] != lane or job["code"] != HERE.name or (folder / "done.json").exists():
                        continue  # it was told anew, or fetched and cleared away, since it was found
                    if made and time.monotonic() + job["usual_s"] * 2 > over:
                        return  # it wouldn't end within this worker's time: whoever asks after it starts the next one
                    taken = read(folder / "taken.json") or {"tries": 0, "lost": 0.0}
                    gone = lost(folder, taken)
                    if taken["tries"] >= TRIES:
                        finish(folder, ok=False, seconds=gone, reason=f"its worker died {TRIES} times while it was at work")
                        continue
                    write(folder / "taken.json", {"worker": me, "tries": taken["tries"] + 1, "from": since, "lost": gone})
                (self.root / "lanes" / f"{lane}.starts").unlink(missing_ok=True)
                until = time.monotonic() + job["most_s"]
                if models is None:
                    models = the_models()(self.root, card_gb)
                began = time.time()
                with beating(folder, models) as most:
                    try:
                        shutil.rmtree(folder / "out", ignore_errors=True)
                        (folder / "out").mkdir()
                        made_with = models.made_with(job["model"])
                        made_of = models.run(job, folder, min(until, over))
                        done = {"ok": True, "made_with": made_with, "files": [{"path": p, "size": (folder / "out" / p).stat().st_size,
                                                       "sha256": sha256(folder / "out" / p)} for p in made_of]}
                    except Exception as e:  # noqa: BLE001 - said with the job; the next one gets new processes
                        traceback.print_exc()
                        late = f" (its lane has {minutes:g} minutes)" if time.monotonic() > over else ""
                        done = {"ok": False, "reason": f"{type(e).__name__}: {e}"[:2000] + late}
                        models.close()
                        models = None
                now = time.time()
                finish(folder, seconds=gone + now - since, own=now - began, card_mb=most[0], **done)
                with open(self.root / "done.jsonl", "a") as f:
                    f.write(json.dumps({"id": folder.name, "model": job["model"], "ok": done["ok"], "seconds": round(gone + now - since, 1),
                                        "own": round(now - began, 1), "card_mb": most[0], "at": int(now)}) + "\n")
                since, last, made = now, time.monotonic(), made + 1
                ended = last
        finally:
            if models is not None:
                models.close()

    def sweep(self) -> None:
        for folder in self.dir.iterdir():
            old = time.time() - folder.stat().st_mtime > KEPT_S
            if old and (folder.name.startswith(".") or (folder / "void").exists()):
                shutil.rmtree(folder, ignore_errors=True)
            elif old and (done := read(folder / "done.json")) and not done["ok"]:
                for part in ("in", "out"):  # what it cost stays to be read: its asker may come back late
                    shutil.rmtree(folder / part, ignore_errors=True)

    def about(self) -> dict:
        import weights

        there = {}
        for name, f in weights.FILES.items():
            at = self.root / f.place
            there[name] = at.with_name(at.name + ".checked").exists() and at.exists() and at.stat().st_size == f.size
        programs = {n: read_text(self.root / p.folder / ".palladion") == p.commit for n, p in weights.PROGRAMS.items()}
        jobs = {f.name: self.state_of(f) for f in self.dir.iterdir() if not f.name.startswith(".")}
        lanes = {p.stem: "at work" if held(p.with_suffix(".working")) else "waits or starts" if held(p) else "ended"
                 for p in (self.root / "lanes").glob("*.started")}
        rows = (self.root / "done.jsonl").read_text().splitlines()[-10:] if (self.root / "done.jsonl").exists() else []
        card = subprocess.run(["sh", "-c", "nvidia-smi --query-gpu=name,memory.total,memory.used --format=csv,noheader"],
                              capture_output=True, text=True).stdout.strip()
        return {"files": there, "programs": programs, "environment": (self.root / "venv/.palladion").exists(), "card": card or None,
                "models": {n: all(there[f] for f in m.files) and programs[m.program] for n, m in weights.MODELS.items()},
                "free_gb": round(shutil.disk_usage(self.root).free / 1e9, 1), "lanes": lanes, "last": [json.loads(r) for r in rows],
                "jobs": {k: v for k, v in jobs.items() if v is not None}}

    def has(self, model: str) -> dict:
        try:
            the_models()(self.root, 0).made_with(model)
        except Exception as e:  # noqa: BLE001 - what the worker would fail with
            return {"lacks": str(e)}
        return {"lacks": None}

    def state_of(self, folder: Path) -> str | None:
        if (folder / "void").exists():
            return None
        if (done := read(folder / "done.json")) is not None:
            return "made" if done["ok"] else f"failed: {done['reason'][:200]}"
        return "taken" if (folder / "taken.json").exists() else "waits"


def read_text(path: Path) -> str | None:
    return path.read_text().strip() if path.exists() else None


def quoted(path: Path) -> str:
    import shlex

    return shlex.quote(str(path))


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        while part := f.read(1 << 20):
            digest.update(part)
    return digest.hexdigest()


def lost(folder: Path, taken: dict) -> float:
    """The seconds of workers that died over this job, the last one's up to its last beat."""
    if "from" not in taken:
        return taken["lost"]
    beat = read_text(folder / "beat")
    return taken["lost"] + (max(0.0, float(beat) - taken["from"]) if beat else 0.0)


def finish(folder: Path, *, ok: bool, seconds: float, reason: str = "", files=(), own: float = 0.0, card_mb: int = 0,
           made_with: dict | None = None) -> None:
    job = read(folder / "job.json")
    write(folder / "done.json", {"ok": ok, "code": job["code"], "price": job["price"], "made_with": made_with or {}, "reason": reason, "seconds": round(seconds, 1), "own": round(own, 1),
                                 "card_mb": card_mb, "files": list(files)})


@contextlib.contextmanager
def beating(folder: Path, models):
    """While a job is made: a beat each second, and the most of the card's memory that its processes had."""
    most, stop = [0], threading.Event()

    def beat() -> None:
        while not stop.is_set():
            write(folder / "beat", str(time.time()).encode())
            most[0] = max(most[0], on_card(models.pids()))
            stop.wait(1)

    write(folder / "beat", str(time.time()).encode())
    thread = threading.Thread(target=beat, daemon=True)
    thread.start()
    try:
        yield most
    finally:
        stop.set()
        thread.join(10)


def on_card(pids: list[int]) -> int:
    if not pids:
        return 0
    try:
        said = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,used_memory", "--format=csv,noheader,nounits"],
                              capture_output=True, text=True, timeout=10).stdout
        return sum(int(m) for p, m in (row.split(",") for row in said.splitlines() if row.strip()) if int(p) in pids)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return 0


def the_models():
    """``models.Models``, or that of the file which ``PALLADION_CARD_MODELS`` names (the tests')."""
    if other := os.environ.get("PALLADION_CARD_MODELS"):
        spec = importlib.util.spec_from_file_location("card_models", other)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module.Models
    from models import Models

    return Models


def main(argv: list[str]) -> None:
    verb, jobs = argv[0], Jobs(argv[1])
    if verb == "work":
        return jobs.work(argv[2], float(argv[3]), float(argv[4]), float(argv[5]))
    if verb == "get":
        return jobs.get(argv[2], sys.stdout.buffer)
    if verb == "put":
        said = jobs.put(argv[2], sys.stdin.buffer)
    elif verb == "about":
        said = jobs.about()
    elif verb == "has":
        said = jobs.has(argv[2])
    elif verb == "drop":
        said = jobs.drop(argv[2])
    else:
        said = jobs.state(argv[2], give_up=verb == "find", lane=json.loads(argv[3]) if len(argv) > 3 else None)
    print(json.dumps(said))


if __name__ == "__main__":
    main(sys.argv[1:])
