"""Drives one instrument over the owner's unique files that define a construct, in a seeded order, WIDTH at a
time, each unit in the owner-set driver's sandbox (`tests/parity/registration/owner_set.py`: `shadow`, `attend`)
on a shadow copy of its video's scripts (V10's census, 2026-12-11). Runs under the pinned release's venv
(`tests/parity/README.md`); REPO is a checkout whose tests/parity holds the driver; the reference set is read at
$REFROOT (default ~/.local/share/palladion-manim-ref/); TeX from $TEXBIN; scratch under $SCRATCHDIR; $LOADMAX, if
set, holds each start while the host's one-minute load is above it.

    <venv>/bin/python -I drive.py REPO OUT.jsonl MODE WIDTH [LIMIT] [PICK.json]

MODE: census or full (instrument.py), track (track.py), lists or listsfull (lists.py, skipping or every frame),
waits (waits.py), leaves (leaves.py), removes (removes.py), steps (steps.py, every frame), playlist (playlist.py; with
DT0=1 in the environment its dt-0 rider is on, DT0_LIMIT bounding it; with SUCC_EXACT=1 the exact Succession follow-up's children run), steps2 (steps2.py, the bake amendment's counting pass, landed with that pass), steps3 (steps3.py, that pass's decisive count, landed with it; BAKE_FILE, PROBE_CAP and PROBE_OBJS pass through to it, and each unit's video as BAKE_VIDEO). With WRITERS=1 in the environment the playlist instrument's writers rider is on. DT0_DUMP and PREV_TEST pass through to the instrument. Budgets: 300 s of processor and 900 s by the clock
a unit for census, lists, waits, leaves, removes and playlist (900 s and 2,700 s for playlist with the rider); 5,400 s and 9,000 s for steps3; 1,800 s
and 3,600 s otherwise. Each unit runs with one numeric thread (OPENBLAS, OMP, MKL, VECLIB). PICK.json, if given, is a list of [video, file, [scene, ...]]: only those, one unit per
entry. Writes the instrument's lines with video and unit added, one `unit` line per unit, and a progress log on
stdout.

This copy (V10, 2026-12-12; extended-writers.out) is the driver as run for WRITERS=3: run 2, extended writers and reads: playlist mode runs
playlist-wr.py in place of playlist.py; the code is otherwise drive.py's."""
import concurrent.futures as CF, hashlib, json, os, random, re, shutil, sys, threading, time
from pathlib import Path

REPO = Path(sys.argv[1]); OUTF = Path(sys.argv[2]); MODE = sys.argv[3]; WIDTH = int(sys.argv[4])
LIMIT = int(sys.argv[5]) if len(sys.argv) > 5 else 10 ** 9
PICK = json.load(open(sys.argv[6])) if len(sys.argv) > 6 else None
sys.path[:0] = [str(REPO / "tests/parity/registration"), str(REPO / "tests/parity")]
import owner_set as O  # noqa: E402

HERE = Path(__file__).resolve().parent
ROOT = Path(os.environ.get("REFROOT", "~/.local/share/palladion-manim-ref")).expanduser()
SCRATCH = HERE / os.environ.get("SCRATCHDIR", "scratch")
C = re.compile(r"def construct\(self")
names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))
units, copies, seen = [], {}, set()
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
            if h in seen:
                continue
            seen.add(h)
            units.append((v, str(f.relative_to(sd)), h, ()))
if PICK is not None:
    byname = {(v, rel): (v, rel, h, ()) for v, rel, h, _ in units}
    units = [(v, rel, byname[(v, rel)][2] + ":" + ",".join(sc), tuple(sc)) for v, rel, sc in PICK]
done = set()
if OUTF.exists():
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


def run(u):
    v, rel, h, only = u
    while LOADMAX and os.getloadavg()[0] > LOADMAX:  # start nothing while the host is loaded past the cap
        time.sleep(15)
    with lock:
        box = free.pop()
    try:
        shutil.rmtree(box, ignore_errors=True)
        box.mkdir()
        work, media = O.shadow(ROOT / v / "source", box, ROOT)
        res = box / "out.jsonl"
        env = {"PATH": os.environ.get("TEXBIN", "/Library/TeX/texbin") + ":/usr/bin:/bin:/usr/sbin:/sbin", "HOME": str(box / "home"),
               "TMPDIR": str(box / "tmp"), "LANG": "en_US.UTF-8", "PYTHONDONTWRITEBYTECODE": "1",
               "DT0": os.environ.get("DT0", "0"), "DT0_LIMIT": os.environ.get("DT0_LIMIT", "60"), "DT0_DUMP": os.environ.get("DT0_DUMP", ""), "SUCC_EXACT": os.environ.get("SUCC_EXACT", "0"), "PREV_TEST": os.environ.get("PREV_TEST", "1"), "BAKE_FILE": os.environ.get("BAKE_FILE", ""), "WRITERS": os.environ.get("WRITERS", "0"), "BAKE_VIDEO": v, "PROBE_CAP": os.environ.get("PROBE_CAP", "800"), "PROBE_OBJS": os.environ.get("PROBE_OBJS", "32"),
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
                  else [str(HERE / "steps3.py"), str(work), str(media), rel, str(res), "full", *only] if MODE == "steps3"
                  else [str(HERE / "playlist-wr.py"), str(work), str(media), rel, str(res), "census", *only] if MODE == "playlist"
                  else [str(HERE / "instrument.py"), str(work), str(media), rel, str(res), MODE, *only])]
        budget = ({"processor": 5400.0, "deadline": time.monotonic() + 9000} if MODE == "steps3"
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
                for d in lines:
                    d.update(video=v, unit=rel)
                    o.write(json.dumps(d) + "\n")
                o.write(json.dumps({"t": "unit", "video": v, "unit": rel, "hash": h, "copies": copies[h.split(":")[0]], "only": list(only),
                                    "late": late, "code": code, "seconds": round(time.monotonic() - t0, 1)}) + "\n")
            n[0] += 1
            print(n[0], v, rel, late, code, round(time.monotonic() - t0, 1), flush=True)
    finally:
        with lock:
            free.append(box)


with CF.ThreadPoolExecutor(WIDTH) as ex:
    list(ex.map(run, todo))
