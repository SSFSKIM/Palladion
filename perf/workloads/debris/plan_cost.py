"""What planning a frame costs: reads what `pld-frame-stages plan` or a daemon with PLD_PROBE=FILE wrote (graph/probe.h).

    python3 perf/workloads/debris/plan_cost.py [--frames] OUT ...

One table a file, in microseconds of the thread that did it: the median of the frames whose plan was found, and each frame that was
planned anew. What a span costs to read is taken off first. `--frames`: every frame whose shape nobody had checked, too.
"""
import argparse
from collections import defaultdict
from statistics import median

# (row of the table, phase or None for any, names)
STEPS = [
    ("the scene described", "describe", ("describe",)),
    ("the frame's data", "describe", ("frame data",)),
    ("graph", "describe", ("graph",)),
    ("plan, from the memo", "describe", ("plan: memo",)),
    ("plan, cold: the walk", "describe", ("plan: canonical",)),
    ("plan, cold: lowering", "describe", ("plan: lower",)),
    ("plan, cold: its hash", None, ("plan: hash",)),
    ("keys (frame, products)", "describe", ("frame key", "product keys")),
    ("the first walk, with the nodes' input", "ahead", None),
    ("instance: walk", "instantiate", ("inst: walk",)),
    ("instance: sizes", "instantiate", ("sizes*", "fits*", "outputs*", "region")),
    ("instance: asking for the products", "instantiate", ("resolve",)),
    ("instance: products made", "instantiate", ("make textures*", "make bytes*", "destroy")),
    ("instance: running totals", "instantiate", ("count totals",)),
    ("instance: cuts", "instantiate", ("inst: cut",)),
    ("instance: units", "instantiate", ("inst: unit",)),
    ("instance: L5 seen before", "instantiate", ("inst: check",)),
    ("L5 and validate, new", None, ("inst: check new", "layer: validate")),
    ("layer: need (derivation, layout)", "instantiate", ("layer: need",)),
    ("the frame made again (retry)", "retry", None),
    ("what the passes read, written", "prepare", None),
    ("layer: places", "record", ("layer: place",)),
    ("encoding", "record", ("encode",)),
    ("submitting", "submit", None),
    ("the engine round these", None, ("engine",)),
]
SELF, OUTER = 250., 350.  # of a span, by its own clock, where the file doesn't say (a daemon's): `plan` measures them (K)
PLANNING = {"graph", "plan, from the memo", "plan, cold: the walk", "plan, cold: lowering", "plan, cold: its hash", "keys (frame, products)"}
INSTANCE = {s for s, *_ in STEPS if s.startswith("instance:")} | {"layer: need (derivation, layout)", "L5 and validate, new"}


def read(path):
    head, own, outer = None, 0., 0.
    rounds, jobs, plans, made = defaultdict(lambda: defaultdict(lambda: defaultdict(float))), {}, {}, {}
    loop = defaultdict(lambda: defaultdict(float))
    totals = defaultdict(float)
    for line in open(path):
        t, *x = line.rstrip("\n").split("\t")
        if t == "D":
            head = x
        elif t == "K":
            own, outer = map(float, x)
        elif t == "P":
            plans[int(x[0]), int(x[1])] = x[2:]
        elif t == "I" and x[2] == "0":
            made[int(x[0]), int(x[1])] = list(map(int, x[3:]))
        elif t == "C":
            jobs[int(x[0])] = list(map(float, x[1:]))
        elif t == "R":
            if len(x) == 7:  # a daemon's: of no round
                x = ["0", *x]
            r, pos, phase, name, ns, spans = int(x[0]), int(x[1]), x[2], x[3], float(x[4]), int(x[5])
            us = (ns - own - spans * outer) / 1000
            totals[r] += us
            (loop[r] if pos < 0 else rounds[r][pos])[phase, name] += us
    return head, rounds, jobs, plans, made, loop, totals


def steps_of(frame):
    out = {}
    for step, phase, names in STEPS:
        v = [us for (p, n), us in frame.items() if (phase is None or p == phase) and (names is None or n in names or n.split(' ')[0] + '*' in names or ' '.join(n.split(' ')[:2]) + '*' in names) and not (p == "ahead" and phase != "ahead")
             and not (names is None and n == "engine")]
        out[step] = sum(v) if v else 0.
    return out


def daemon(walls, *files):
    """A daemon's pictures, by what was edited: between two marks one request. Its planning, and what that is of the wait outside."""
    wall = defaultdict(list)
    for line in open(walls):
        if line.startswith("W "):
            wall[line.split()[1]].append(int(line.split()[2]) / 1000)
    print(f"{'us of a thread, medians':38}{'graph':>7}{'memo':>6}{'walk':>6}{'lower':>7}{'hash':>7}{'keys':>6}{'instance':>9}{'write':>7}{'record':>8}{'describe':>9}{'data':>7}{'all timed':>10}{'wait ms':>9}{'n':>4}  planned anew")
    for file in files:
        arm = file.rsplit("/", 1)[-1].split(".")[1]
        asked, now = defaultdict(list), None
        for line in open(file):
            t, *x = line.rstrip("\n").split("\t")
            if t == "M":
                now = defaultdict(float)
                asked[x[0]].append(now)
            elif now is not None:
                now[x[1], x[2]] += (float(x[3]) - SELF - int(x[4]) * OUTER) / 1000
        for of, frames in asked.items():
            frames = [f for f in frames if ("describe", "graph") in f]
            if not frames:
                continue
            all_of = [steps_of(f) for f in frames]
            m = lambda *names: median(sum(o[n] for n in names) for o in all_of)
            cold = sum(("describe", "plan: lower") in f for f in frames)
            w = wall.get(f"{arm}.{of}", [0])
            print(f"{arm + '.' + of:38}{m('graph'):7.0f}{m('plan, from the memo'):6.0f}{m('plan, cold: the walk'):6.0f}{m('plan, cold: lowering'):7.0f}{m('plan, cold: its hash'):7.0f}{m('keys (frame, products)'):6.0f}"
                  f"{m(*INSTANCE):9.0f}{m('what the passes read, written'):7.0f}{m('layer: places', 'encoding', 'submitting'):8.0f}{m('the scene described'):9.0f}{m('the frame' + chr(39) + 's data'):7.0f}"
                  f"{median(sum(f.values()) for f in frames):10.0f}{median(w):9.1f}{len(frames):4}  {cold} of {len(frames)}")


def edits(files):
    """An author's pictures, one a round: what each step took, the median of all but the first."""
    print(f"{'us of a thread':44}{'graph':>7}{'plan':>8}{'keys':>7}{'1st walk':>9}{'instance':>9}{'write':>8}{'record':>8}{'describe':>9}{'data':>8}{'all timed':>10}{'cpu ms':>8}{'wall ms':>9}  planned anew")
    for path in files:
        head, rounds, jobs, plans, made, loop, _ = read(path)
        rs = [r for r in sorted(rounds) if r and 0 in rounds[r]]
        of = [steps_of(rounds[r][0]) for r in rs]
        m = lambda *names: median(sum(o[n] for n in names) for o in of)
        cold = sum(("describe", "plan: lower") in rounds[r][0] for r in rs)
        name = path.rsplit("/", 1)[-1].removesuffix(".tsv")
        print(f"{name:44}{m('graph'):7.0f}{m('plan, from the memo', 'plan, cold: the walk', 'plan, cold: lowering', 'plan, cold: its hash'):8.0f}{m('keys (frame, products)'):7.0f}"
              f"{m('the first walk, with the nodes' + chr(39) + ' input'):9.0f}{m(*INSTANCE):9.0f}{m('what the passes read, written'):8.0f}{m('layer: places', 'encoding', 'submitting'):8.0f}"
              f"{m('the scene described'):9.0f}{m('the frame' + chr(39) + 's data'):8.0f}{median(sum(rounds[r][0].values()) + sum(loop[r].values()) for r in rs):10.0f}"
              f"{median(jobs[r][2] for r in rs):8.1f}{median(jobs[r][1] for r in rs):9.1f}  {cold} of {len(rs)}")


def main():
    a = argparse.ArgumentParser()
    a.add_argument("files", nargs="+")
    a.add_argument("--frames", action="store_true")
    a.add_argument("--edits", action="store_true", help="files of edit:N, one line each: the median over the rounds but the first")
    a.add_argument("--daemon", action="store_true", help="WALLS ROWS ..., of .n3rows_daemon.sh")
    a = a.parse_args()
    if a.daemon:
        return daemon(*a.files)
    if a.edits:
        return edits(a.files)
    for path in a.files:
        head, rounds, jobs, plans, made, loop, totals = read(path)
        print(f"\n== {path}  {' '.join(head or ['a daemon'])}")
        for r in sorted(rounds):
            frames = {p: f for p, f in rounds[r].items() if ("describe", "graph") in f}
            cold = [p for p in sorted(frames) if ("describe", "plan: lower") in frames[p]]
            unseen = [p for p in sorted(frames) if any(n == "inst: check new" for _, n in frames[p])]
            again = [p for p in sorted(frames) if any(ph == "retry" for ph, _ in frames[p])]
            warm = [steps_of(frames[p]) for p in frames if p not in cold and p not in unseen and p not in again]
            shapes = {plans[r, p][0] for p in frames if (r, p) in plans}
            j = jobs.get(r)
            print(f"-- round {r}: {len(frames)} frames, {len(shapes)} plans; planned anew at {cold[:24]}; a shape of units nobody had checked at "
                  f"{len(unseen)} frames {unseen[:24]}; made again {again[:12]}" + (f"; {j[2] / j[0]:.3f} ms of processors and {j[1] / j[0]:.3f} ms of wall a frame, the first out after {j[3]:.1f} ms" if j else ""))
            if (some := [made[r, p] for p in frames if (r, p) in made]):
                print("   units, works, passes, slots (median): " + ", ".join(f"{median(x):.0f}" for x in zip(*some)))
            show = cold[:6] + ([p for p in unseen if p not in cold][:40] if a.frames else [])
            print(f"   {'us of a thread':40}{'found':>9}" + "".join(f"{'frame ' + str(p):>11}" for p in show))
            each = {p: steps_of(frames[p]) for p in show}
            base = {s: median(w[s] for w in warm) if warm else 0. for s, *_ in STEPS}
            for s, *_ in STEPS:
                if base[s] or any(e[s] for e in each.values()):
                    print(f"   {s:40}{base[s]:9.1f}" + "".join(f"{each[p][s]:11.1f}" for p in show))
            for name, of in (("graph, plan and keys", PLANNING), ("the instance, once its input is there", INSTANCE)):
                print(f"   = {name:38}{sum(base[s] for s in of):9.1f}" + "".join(f"{sum(each[p][s] for s in of):11.1f}" for p in show))
            print(f"   = {'all of the frame that was timed':38}{median(sum(f.values()) for f in rounds[r].values()):9.1f}")
            print(f"   the engine's own thread, a frame: {sum(loop[r].values()) / max(len(frames), 1):.1f} (admitting {sum(v for (p, n), v in loop[r].items() if n == 'layer: admit') / max(len(frames), 1):.1f})")


if __name__ == "__main__":
    main()
