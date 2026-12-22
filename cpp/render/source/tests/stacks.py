"""Reads stacks.c's samples: what the encode job's thread waits for, and which stage uses the CPU."""
from bisect import bisect_right
from collections import defaultdict
from pathlib import Path
import struct
import subprocess

HEAD = struct.Struct("<QQII")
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
        wall, cpu, tid, depth = HEAD.unpack_from(data, at)
        end = at + HEAD.size + 8 * depth
        if end > len(data):
            break  # the process ended while this one was written
        result.append((wall, cpu, tid, struct.unpack_from(f"<{depth}Q", data, at + HEAD.size)))
        at = end
    return result


class Symbols:
    """Names for one process, from its last memory map: functions of its program, files of its libraries."""

    def __init__(self, maps):
        self.regions, program = [], None
        bases = {}
        for line in Path(maps).read_text().splitlines():
            parts = line.split(maxsplit=5)
            if len(parts) < 6 or not parts[5].startswith("/"):
                continue
            low, high = (int(x, 16) for x in parts[0].split("-"))
            program = program or parts[5]  # the kernel lists the program's own image first
            bases[parts[5]] = min(low - int(parts[2], 16), bases.get(parts[5], low))
            self.regions.append((low, high, parts[5]))
        self.regions.sort()
        self.starts = [r[0] for r in self.regions]
        self.program, self.base, self.names = program, bases[program], []
        listing = subprocess.run(["nm", "-C", "--defined-only", program], capture_output=True, text=True).stdout
        for line in listing.splitlines():
            parts = line.split(" ", 2)
            if len(parts) == 3 and parts[1] in "tTwW":
                self.names.append((int(parts[0], 16), parts[2]))
        self.names.sort()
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
    """Per thread, intervals (start, end, CPU used in it, the names on the stack that ended it)."""
    last, result = {}, defaultdict(list)
    for wall, cpu, tid, pcs in sorted(samples):
        if tid in last:
            # Every address but the first is a return address: look up the call before it.
            stack = [names(pc - (i > 0)) for i, pc in enumerate(pcs)]
            result[tid].append((last[tid][0], wall, max(0, cpu - last[tid][1]), stack))
        last[tid] = (wall, cpu)
    return result


def split(by_thread, drawn):
    """The job thread's wall and CPU time per stage, and every other thread's CPU per stage, in the frame loop."""
    inside = {tid: [r for r in rows if any(LOOP in n for n in r[3])] for tid, rows in by_thread.items()}
    job = max(inside, key=lambda tid: len(inside[tid]))
    if not inside[job]:
        raise ValueError("no thread was seen in the frame loop")
    start, end = inside[job][0][0], inside[job][-1][1]
    rows = defaultdict(lambda: dict(wall_ns=0, job_cpu_ns=0, other_cpu_ns=0))
    for a, b, cpu, stack in by_thread[job]:
        if start <= a and b <= end:
            row = rows[stage(stack)]
            row["wall_ns"] += b - a
            row["job_cpu_ns"] += min(cpu, b - a)
    for tid, intervals in by_thread.items():
        if tid != job:
            for a, b, cpu, stack in intervals:
                if start <= a and b <= end:
                    rows[stage(stack)]["other_cpu_ns"] += cpu
    before = defaultdict(int)
    for a, b, _, stack in by_thread[job]:
        if any(JOB in n for n in stack) and not (start <= a and b <= end):
            before[stage(stack)] += b - a
    result = {}
    for name, r in rows.items():
        busy = r["job_cpu_ns"] + r["other_cpu_ns"]
        result[name] = dict(wall_ms_per_drawn=r["wall_ns"] / drawn / 1e6, cpu_ms_per_drawn=busy / drawn / 1e6,
                            job_waits_ms_per_drawn=(r["wall_ns"] - r["job_cpu_ns"]) / drawn / 1e6,
                            cpus=busy / r["wall_ns"] if r["wall_ns"] else None)
    return dict(loop_seconds=(end - start) / 1e9, loop_start_ns=start, loop_end_ns=end, stages=result,
                outside_loop_seconds={k: v / 1e9 for k, v in before.items()})


def hot(by_thread, count=25):
    """CPU by the innermost named function of the program, over the process."""
    used = defaultdict(int)
    for rows in by_thread.values():
        for _, _, cpu, stack in rows:
            used[next((n for n in stack if not n.startswith("[")), stack[0] if stack else "?")[:160]] += cpu
    return {k: v / 1e9 for k, v in sorted(used.items(), key=lambda x: -x[1])[:count]}


def unnamed(by_thread, job_start, job_end, count=8):
    """What the frame loop's unnamed stage is made of."""
    used = defaultdict(int)
    for rows in by_thread.values():
        for a, b, cpu, stack in rows:
            if job_start <= a and b <= job_end and stage(stack) == OTHER and cpu:
                used[" < ".join(n[:60] for n in stack[:3])] += cpu
    return {k: v / 1e9 for k, v in sorted(used.items(), key=lambda x: -x[1])[:count]}


def analyse(folder, prefix, drawn, take):
    result = dict(others=[])
    for path in sorted(Path(folder).glob(f"{prefix}.*.stacks")):
        if not path.with_suffix(".maps").exists():
            continue  # gone before its first sample
        names = Symbols(path.with_suffix(".maps"))
        by_thread = threads(read(path), names)
        if not by_thread:
            continue
        rows = [r for t in by_thread.values() for r in t]
        life = dict(program=Path(names.program).name, first_s=(min(r[0] for r in rows) - take["start_ns"]) / 1e9,
                    last_s=(max(r[1] for r in rows) - take["start_ns"]) / 1e9, threads=len(by_thread),
                    cpu_s=sum(r[2] for r in rows) / 1e9, hot=hot(by_thread))
        # The daemon starts itself again to name its build and to detach: only one of them serves.
        if life["program"] == "palladiond" and any(LOOP in n for r in rows for n in r[3]):
            loop = split(by_thread, drawn)
            result["daemon"] = dict(life, **loop, unnamed=unnamed(by_thread, loop["loop_start_ns"], loop["loop_end_ns"]))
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
    lines.append(f"  loop {daemon['loop_seconds']:.2f} s; in the job outside it: " + ", ".join(
        f"{k} {v:.2f} s" for k, v in sorted(daemon["outside_loop_seconds"].items(), key=lambda x: -x[1])))
    return "\n".join(lines)
