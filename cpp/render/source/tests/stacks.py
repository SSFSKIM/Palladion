"""Reads stacks.c's samples: what the encode job's thread waits for, and which stage uses the CPU."""
from bisect import bisect_right
from collections import defaultdict
from pathlib import Path
import struct
import subprocess

HEAD = struct.Struct("<QQIHH")
JOB, LOOP = "::encode_job(", "delegate::render_frames("
# The first stage any of whose names is anywhere in the stack. Pool threads carry the stage of the
# work item they run, so the same list serves both.
STAGES = (
    ("evaluate the scene", ("SceneEvaluator::snapshot",)),
    ("hash the frame and render keys", ("ir::frame_key", "ir::render_key")),
    ("check the snapshot", ("ir::validate_snapshot",)),
    ("list the draws and flatten curves", ("tier0::overlay_lists",)),
    ("coverage: segments and rows' buckets", ("::flatten_all", "::bucket_all", "Impl::prepare")),
    ("coverage: strip rows", ("::process_row", "Impl::sweep", "::analytic_exact")),
    ("coverage: the rest of the build", ("StripBuilder::",)),
    ("pack and upload the strips", ("GpuResolve::",)),
    ("encoder sink", ("NvencSink::", "createNvencSink", "createHardwareSink")),
    ("wait for a drawn frame", ("FrameRenderer::finish", "FrameSlots::acquire")),
    ("record and submit the frame", ("FrameRenderer::submit",)),
    ("create the device or renderer", ("createVulkanDevice", "createDevice", "RenderDelegate::RenderDelegate",
                                      "FrameRenderer::FrameRenderer", "delegate_for")),
)
OTHER = "not named"


def stage(names):
    for name, keys in STAGES:
        if any(k in n for n in names for k in keys):
            return name
    return OTHER


def read(path):
    data, at, result = Path(path).read_bytes(), 0, []
    while at + HEAD.size <= len(data):
        wall, cpu, tid, depth, running = HEAD.unpack_from(data, at)
        end = at + HEAD.size + 8 * depth
        if end > len(data):
            break  # the process ended while this one was written
        result.append((wall, cpu, tid, running, struct.unpack_from(f"<{depth}Q", data, at + HEAD.size)))
        at = end
    return result


def defined(program):
    result = []
    listing = subprocess.run(["nm", "-C", "--defined-only", program], capture_output=True, text=True).stdout
    for line in listing.splitlines():
        parts = line.split(" ", 2)
        if len(parts) == 3 and parts[1] in "tTwW":
            result.append((int(parts[0], 16), parts[2]))
    return result


class Symbols:
    """Names for one process, from its last memory map: functions of its program, files of its libraries."""

    def __init__(self, maps, programs, functions=None):
        self.regions, program = [], None
        bases = {}
        for line in Path(maps).read_text().splitlines():
            parts = line.split(maxsplit=5)
            if len(parts) < 6 or not parts[5].startswith("/"):
                continue
            low, high = (int(x, 16) for x in parts[0].split("-"))
            # By name: a driver may map files of its own below the program.
            if Path(parts[5]).name in programs:
                program = program or parts[5]
            bases[parts[5]] = min(low - int(parts[2], 16), bases.get(parts[5], low))
            self.regions.append((low, high, parts[5]))
        if not program:
            raise ValueError(f"none of {programs} in {maps}")
        self.regions.sort()
        self.starts = [r[0] for r in self.regions]
        self.program, self.base = program, bases[program]
        self.names = sorted(functions if functions is not None else defined(program))
        self.addresses = [a for a, _ in self.names]
        self.known = {}

    def __call__(self, pc):
        if pc not in self.known:
            i = bisect_right(self.starts, pc) - 1
            name = "?"
            if i >= 0 and pc < self.regions[i][1]:
                name = f"[{Path(self.regions[i][2]).name}]"
                if self.regions[i][2] == self.program:
                    j = bisect_right(self.addresses, pc - self.base) - 1
                    name = self.names[j][1] if j >= 0 else name
            self.known[pc] = name
        return self.known[pc]


def threads(samples, names):
    """Per thread, intervals (start, end, running, CPU clock's growth, stack): each belongs to the sample that ended it.

    Time in a stage is the sum of its intervals, which is right on average however short the stage is. The clock's
    growth is not: it belongs to everything the thread did since its last sample, so only its total is used."""
    last, result = {}, defaultdict(list)
    for wall, cpu, tid, running, pcs in sorted(samples):
        if tid in last:
            # Every address but the first is a return address: look up the call before it.
            stack = [names(pc - (i > 0)) for i, pc in enumerate(pcs)]
            result[tid].append((last[tid][0], wall, bool(running), max(0, cpu - last[tid][1]), stack))
        last[tid] = (wall, cpu)
    return result


def split(by_thread, drawn):
    """Per stage in the frame loop: the job thread's wall time and waits, and every thread's running time."""
    inside = {tid: [r for r in rows if any(LOOP in n for n in r[4])] for tid, rows in by_thread.items()}
    job = max(inside, key=lambda tid: len(inside[tid]))
    if not inside[job]:
        raise ValueError("no thread was seen in the frame loop")
    start, end = inside[job][0][0], inside[job][-1][1]
    rows = defaultdict(lambda: dict(wall_ns=0, waits_ns=0, busy_ns=0))
    before, seen, clock = defaultdict(int), 0, 0
    for tid, intervals in by_thread.items():
        for a, b, running, cpu, stack in intervals:
            if start <= a and b <= end:
                row = rows[stage(stack)]
                row["busy_ns"] += (b - a) * running
                seen, clock = seen + (b - a) * running, clock + cpu
                if tid == job:
                    row["wall_ns"] += b - a
                    row["waits_ns"] += (b - a) * (not running)
            elif tid == job and any(JOB in n for n in stack):
                before[stage(stack)] += b - a
    result = {}
    for name, r in rows.items():
        result[name] = dict(wall_ms_per_drawn=r["wall_ns"] / drawn / 1e6, cpu_ms_per_drawn=r["busy_ns"] / drawn / 1e6,
                            job_waits_ms_per_drawn=r["waits_ns"] / drawn / 1e6,
                            cpus=r["busy_ns"] / r["wall_ns"] if r["wall_ns"] else None)
    return dict(loop_seconds=(end - start) / 1e9, loop_start_ns=start, loop_end_ns=end, job_thread=job, stages=result,
                seen_running_over_cpu_clock=seen / clock if clock else None,
                outside_loop_seconds={k: v / 1e9 for k, v in before.items()})


def hot(by_thread, count=25):
    """Running time by the innermost named function of the program, over the process."""
    used = defaultdict(int)
    for rows in by_thread.values():
        for a, b, running, _, stack in rows:
            used[next((n for n in stack if not n.startswith("[")), stack[0] if stack else "?")[:160]] += (b - a) * running
    return {k: v / 1e9 for k, v in sorted(used.items(), key=lambda x: -x[1])[:count]}


def leaves(rows, start, end, count=40):
    """The job thread's wall time in the loop by its two innermost functions, and whether it was running there."""
    used = defaultdict(int)
    for a, b, running, _, stack in rows:
        if start <= a and b <= end:
            inner = [n[:110] for n in stack if not n.startswith("[libc")][:2]
            used[("runs: " if running else "waits: ") + stage(stack) + ": " + " < ".join(inner)] += b - a
    return {k: v / 1e9 for k, v in sorted(used.items(), key=lambda x: -x[1])[:count]}


def unnamed(by_thread, start, end, count=8):
    """Running time in the frame loop that no stage claims."""
    used = defaultdict(int)
    for rows in by_thread.values():
        for a, b, running, _, stack in rows:
            if start <= a and b <= end and running and stage(stack) == OTHER:
                used[" < ".join(n[:60] for n in stack[:3])] += b - a
    return {k: v / 1e9 for k, v in sorted(used.items(), key=lambda x: -x[1])[:count]}


def analyse(folder, prefix, drawn, take, programs, daemon=None):
    """`daemon`: the same build of palladiond somewhere else, when the one that ran is not on this machine."""
    result = dict(others=[])
    for path in sorted(Path(folder).glob(f"{prefix}.*.stacks")):
        if not path.with_suffix(".maps").exists():
            continue  # gone before its first sample
        maps = path.with_suffix(".maps")
        elsewhere = daemon if "/palladiond\n" in maps.read_text() else None
        names = Symbols(maps, programs, defined(elsewhere) if elsewhere else None)
        by_thread = threads(read(path), names)
        if not by_thread:
            continue
        rows = [r for t in by_thread.values() for r in t]
        life = dict(program=Path(names.program).name, first_s=(min(r[0] for r in rows) - take["start_ns"]) / 1e9,
                    last_s=(max(r[1] for r in rows) - take["start_ns"]) / 1e9, threads=len(by_thread),
                    cpu_s=sum(r[3] for r in rows) / 1e9, hot=hot(by_thread))
        # The daemon starts itself again to name its build and to detach: only one of them serves.
        if life["program"] == "palladiond" and any(LOOP in n for r in rows for n in r[4]):
            loop = split(by_thread, drawn)
            window = loop["loop_start_ns"], loop["loop_end_ns"]
            result["daemon"] = dict(life, **loop, unnamed=unnamed(by_thread, *window),
                                    job_thread_leaves=leaves(by_thread[loop["job_thread"]], *window))
        else:
            result["others"].append(life)
    if "daemon" not in result:
        raise ValueError("no daemon was seen in the frame loop")
    return result


def table(video):
    daemon = video["daemon"]
    lines = [f"  {'stage':40} {'wall':>7} {'CPU':>7} {'waits':>7} {'CPUs':>5}  (ms per drawn frame)"]
    for name, r in sorted(daemon["stages"].items(), key=lambda x: -x[1]["wall_ms_per_drawn"]):
        lines.append(f"  {name:40} {r['wall_ms_per_drawn']:7.2f} {r['cpu_ms_per_drawn']:7.2f} "
                     f"{r['job_waits_ms_per_drawn']:7.2f} {r['cpus'] or 0:5.1f}")
    lines.append(f"  running time seen is {daemon['seen_running_over_cpu_clock'] or 0:.2f} of the threads' CPU clocks")
    lines.append(f"  loop {daemon['loop_seconds']:.2f} s; in the job outside it: " + ", ".join(
        f"{k} {v:.2f} s" for k, v in sorted(daemon["outside_loop_seconds"].items(), key=lambda x: -x[1])))
    return "\n".join(lines)
