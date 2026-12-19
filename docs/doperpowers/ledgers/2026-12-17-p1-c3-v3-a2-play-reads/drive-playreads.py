"""C3 V3 (a2) wave, 2026-12-17: V10/M1's drive-census.py with one mode added, `playreads` (playreads.py, the
script state's two rules mirrored over the release), and two guards before each unit starts: a PAUSE file beside
the driver (a host-alone START) and half the workers above a load of 40; nothing else changed. Since run 5, where
ROWSLOCK names a lock file, each unit takes it for its own run alone (so other short rows interleave), and where
HOLDCHECK names a copy of tools/lib/host_hold.py, a unit starts only while `check HOLDHOST` finds no hold.

The whole-set census (M1 for V10, 2026-12-16): P1's drive-admit.py with three changes, nothing else changed:
mode `census` runs admit-census.py (mode `plain`, plain.py: the bare release for the rider's errors); a PICK entry may name any copy of a file, not only the first file with its bytes
(the census runs each distinct scene's latest copy, and a copy's data files are its own video's); and the record is
resumable after a preemption (each unit's lines are written in one write and fsynced, and a partial last line is cut
on restart, so that unit reruns).

P1 (V10, 2026-12-15): drive-reads.py with mode `admit` (admit.py) added; nothing else changed.

Drives reads.py, reads4.py, reads5.py, redraw.py, held.py, held3.py (modes `reads`, `reads4`, `reads5`, `redraw`, `held`, `held3`, `held4`) or instrument.py over the owner's unique files that define a construct, in a seeded order,
WIDTH at a time, each in the owner-set driver's sandbox (V10, local; not committed).

    <manim venv>/bin/python -I drive.py REPO OUT.jsonl MODE WIDTH [LIMIT] [PICK.json]

PICK.json, if given, is a list of [video, file, [scene, ...]]: only those, one unit per entry."""
import concurrent.futures as CF, fcntl, hashlib, json, os, random, re, shutil, subprocess, sys, threading, time
from pathlib import Path

REPO = Path(sys.argv[1]); OUTF = Path(sys.argv[2]); MODE = sys.argv[3]; WIDTH = int(sys.argv[4])
LIMIT = int(sys.argv[5]) if len(sys.argv) > 5 else 10 ** 9
PICK = json.load(open(sys.argv[6])) if len(sys.argv) > 6 else None
sys.path[:0] = [str(REPO / "tests/parity/registration"), str(REPO / "tests/parity")]
import owner_set as O  # noqa: E402
if os.environ.get("LINK_JSONL") == "1":  # the census's rerun batch only: link .jsonl data files too (a harness gap)
    O.LINKED = set(O.LINKED) | {".jsonl"}

HERE = Path(__file__).resolve().parent
ROOT = Path(os.environ.get("REFROOT", "~/.local/share/palladion-manim-ref")).expanduser()
SCRATCH = HERE / os.environ.get("SCRATCHDIR", "scratch")
C = re.compile(r"def construct\(self")
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))
units, copies, seen, every = [], {}, set(), {}
for v in names:
    sd = ROOT / v / "source"
    if not sd.is_dir():
        continue
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in Path(dp).relative_to(sd).parts:
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py") or fn == "scene_checks.py":
                continue
            f = Path(dp) / fn
            src = f.read_text(errors="replace")
            if not C.search(src):
                continue
            h = hashlib.sha1(src.encode()).hexdigest()
            copies[h] = copies.get(h, 0) + 1
            every[(v, str(f.relative_to(sd)))] = h
            if h in seen:
                continue
            seen.add(h)
            units.append((v, str(f.relative_to(sd)), h, ()))
if PICK is not None:
    units = [(v, rel, every[(v, rel)] + ":" + ",".join(sc), tuple(sc)) for v, rel, sc in PICK]
done = set()
if OUTF.exists():
    raw = OUTF.read_bytes()
    if raw and not raw.endswith(b"\n"):  # a write cut by a preemption: drop the partial line (its unit reruns)
        cut = raw.rfind(b"\n") + 1
        with open(OUTF, "r+b") as o:
            o.truncate(cut)
        print(f"cut a partial last line of {len(raw) - cut} bytes", flush=True)
    for line in open(OUTF):
        d = json.loads(line)
        if d.get("t") == "unit":
            done.add(d["hash"])
SCRATCH.mkdir(exist_ok=True)
policy = SCRATCH / "suspension.sb"
policy.write_text(O.PROFILE)
random.Random(20261211).shuffle(units) if PICK is None else None  # a seeded order: any prefix is a random sample of units
todo = [u for u in units if u[2] not in done][:LIMIT]
print(f"units {len(units)}, done {len(done)}, to run {len(todo)}", flush=True)
lock = threading.Lock()
slots = [SCRATCH / f"box{i}" for i in range(WIDTH)]
free = list(slots)
n = [0]


LOADMAX = float(os.environ.get("LOADMAX", "0"))
DFMIN = float(os.environ.get("DFMIN_GB", "50")) * 1024 ** 3  # the host's disk floor, read before each unit


PAUSE = HERE / "PAUSE"  # a host-alone START: while it exists no unit starts (those in flight finish)
active = [0]
ROWSLOCK, HOLDCHECK = os.environ.get("ROWSLOCK"), os.environ.get("HOLDCHECK")


def held():
    """Whether a host hold is in force (tools/lib/host_hold.py `check`, exit 0 to go on)."""
    if not HOLDCHECK:
        return False
    return subprocess.run(["/usr/bin/python3", HOLDCHECK, "check", os.environ.get("HOLDHOST", "palladion-cpu")],
                          capture_output=True).returncode != 0


def run(u):
    v, rel, h, only = u
    rows = None
    while True:
        # the rows lock for this unit alone, then: start nothing while a hold is on, the host is loaded past the cap,
        # the disk is under the floor, a pause is asked, or, above a load of 40, while half the workers already run
        if ROWSLOCK:
            rows = open(ROWSLOCK, "a")
            fcntl.flock(rows, fcntl.LOCK_EX)
        load = os.getloadavg()[0]
        hold = held()
        with lock:
            ok = not hold and not PAUSE.exists() and not (LOADMAX and load > LOADMAX) \
                and shutil.disk_usage(HERE).free >= DFMIN and not (load > 40 and active[0] >= max(1, WIDTH // 2))
            if ok:
                active[0] += 1
                box = free.pop()
                break
        if rows is not None:
            rows.close()
            rows = None
        time.sleep(15)
    try:
        shutil.rmtree(box, ignore_errors=True)
        box.mkdir()
        work, media = O.shadow(ROOT / v / "source", box, ROOT)
        res = box / "out.jsonl"
        env = {"PATH": os.environ.get("TEXBIN", "/Library/TeX/texbin") + ":/usr/bin:/bin:/usr/sbin:/sbin", "HOME": str(box / "home"),
               "TMPDIR": str(box / "tmp"), "LANG": "en_US.UTF-8", "PYTHONDONTWRITEBYTECODE": "1",
               "DT0": os.environ.get("DT0", "0"), "DT0_LIMIT": os.environ.get("DT0_LIMIT", "60"), "DT0_DUMP": os.environ.get("DT0_DUMP", ""), "SUCC_EXACT": os.environ.get("SUCC_EXACT", "0"), "PREV_TEST": os.environ.get("PREV_TEST", "1"), "BAKE_FILE": os.environ.get("BAKE_FILE", ""), "WRITERS": os.environ.get("WRITERS", "0"), "BAKE_VIDEO": v, "PROBE_CAP": os.environ.get("PROBE_CAP", "800"), "PROBE_OBJS": os.environ.get("PROBE_OBJS", "32"), "DIAG": os.environ.get("DIAG", "0"), "UNK_CAP": os.environ.get("UNK_CAP", "200"), "REL": os.environ.get("REL", "0"), "WATCH_CAP": os.environ.get("WATCH_CAP", "200"), "WATCH_EXTRA": os.environ.get("WATCH_EXTRA", "0"), "PTSROW": os.environ.get("PTSROW", "0"), "R25": os.environ.get("R25", "0"), "PINCELLS": os.environ.get("PINCELLS", ""), "PIN_N": os.environ.get("PIN_N", "3"), "OTHERDIAG": os.environ.get("OTHERDIAG", "0"), "R2PATH": os.environ.get("R2PATH", "0"), "RERUN_N": os.environ.get("RERUN_N", "4"), "PTGEO": os.environ.get("PTGEO", "0"), "PINS2": os.environ.get("PINS2", "0"), "PTGEO2": os.environ.get("PTGEO2", "0"), "R2TAG4": os.environ.get("R2TAG4", "0"), "T4_N": os.environ.get("T4_N", "40"), "UPDROW": os.environ.get("UPDROW", "0"),
               **{k: "1" for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS", "VECLIB_MAXIMUM_THREADS")}}
        for d in ("home", "tmp"):
            (box / d).mkdir(exist_ok=True)
        guard = (["sandbox-exec", "-D", f"BOX={box}", "-D", f"HOME={Path.home()}", "-f", str(policy)]
                 if sys.platform == "darwin" else ["unshare", "-rn"])  # Linux: no network; writes are not fenced
        cmd = ["nice", "-n", "10", *guard,
               sys.executable, "-I", "-B", *( [str(HERE / "track.py"), str(work), str(media), rel, str(res), *only] if MODE == "track"
                  else [str(HERE / "lists.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "lists"
                  else [str(HERE / "lists.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "listsfull"
                  else [str(HERE / "waits.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "waits"
                  else [str(HERE / "leaves.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "leaves"
                  else [str(HERE / "removes.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "removes"
                  else [str(HERE / "steps.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "steps"
                  else [str(HERE / "steps2.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "steps2"
                  else [str(HERE / "reads.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "reads"
                  else [str(HERE / "reads3.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "reads3"
                  else [str(HERE / "reads4.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "reads4"
                  else [str(HERE / "reads5.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "reads5"
                  else [str(HERE / "redraw.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "redraw"
                  else [str(HERE / "held.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "held"
                  else [str(HERE / "held3.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "held3"
                  else [str(HERE / "held4.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "held4"
                  else [str(HERE / "admit.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "admit"
                  else [str(HERE / "admit-census.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "census"
                  else [str(HERE / "plain.py"), str(work), str(media), rel, str(res), *only] if MODE == "plain"
                  else [str(HERE / "playreads.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "playreads"
                  else [str(HERE / "playlist.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "playlist"
                  else [str(HERE / "instrument.py"), str(work), str(media), rel, str(res), MODE, *only])]
        BM = float(os.environ.get("BUDGET_MULT", "1"))  # the reads modes' budget scale (the diagnostic's write log is slower)
        budget = ({"processor": 5400.0 * BM, "deadline": time.monotonic() + 9000 * BM} if MODE in ("reads", "reads3", "reads4", "reads5", "redraw", "held", "held3", "held4", "admit", "census", "plain", "playreads")
                  else {"processor": 900.0, "deadline": time.monotonic() + 2700} if MODE == "playlist" and os.environ.get("DT0") == "1"
                  else {"processor": 300.0, "deadline": time.monotonic() + 900} if MODE in ("census", "lists", "waits", "leaves", "removes", "playlist")
                  else {"processor": 1800.0, "deadline": time.monotonic() + 3600})
        t0 = time.monotonic()
        late, code = O.attend(cmd, env, box, box / "last.log", budget)
        if MODE == "track":
            lines = [dict(json.load(open(res)), t="track")] if O.produced(res) else []
        else:
            lines = [json.loads(x) for x in open(res)] if O.produced(res) else []
        with lock:
            with open(OUTF, "a") as o:
                buf = []
                for d in lines:
                    d.update(video=v, unit=rel)
                    buf.append(json.dumps(d) + "\n")
                buf.append(json.dumps({"t": "unit", "video": v, "unit": rel, "hash": h, "copies": copies[h.split(":")[0]], "only": list(only),
                                       "late": late, "code": code, "seconds": round(time.monotonic() - t0, 1)}) + "\n")
                o.write("".join(buf))
                o.flush()
                os.fsync(o.fileno())
            n[0] += 1
            print(n[0], v, rel, late, code, round(time.monotonic() - t0, 1), flush=True)
    finally:
        with lock:
            free.append(box)
            active[0] -= 1
        if rows is not None:
            rows.close()


with CF.ThreadPoolExecutor(WIDTH) as ex:
    list(ex.map(run, todo))
