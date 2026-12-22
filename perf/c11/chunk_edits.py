"""How much of a finished video an edit encodes again, under the shipped chunk cuts. Frames, never times. See chunk-edits.md."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import gzip
import hashlib
import json
from pathlib import Path
import subprocess

from . import native_panel, suite
from .evidence import require

TOOL = suite.BIN/"pld-chunk-ranges"
SCENE = suite.BIN/"pld-scene"
HOLD = 10  # frames: the length one of the owner's real chapter repairs added


def shipped(video):
    """media/chunks.h, the code `palladion master` runs."""
    lines = [f"{video['fps']} 1 {len(video['keys'])} {len(video['beats'])}", *video["keys"], *map(str, video["beats"])]
    out = subprocess.run([TOOL], input="\n".join(lines), capture_output=True, text=True, check=True).stdout
    return [tuple(map(int, line.split())) for line in out.splitlines()]


def fixed(video):
    """The control: a cut every eight seconds from the start, the rule's own longest stretch."""
    n, step = len(video["keys"]), 8*video["fps"]
    return [(i, min(step, n - i)) for i in range(0, n, step)]


def cost(before, after, plan):
    """`after` with only `before`'s chunks kept. A chunk is its frames' keys in order, wherever it stands."""
    def chunks(video):
        ranges = plan(video)
        require([a for a, _ in ranges] == [sum(n for _, n in ranges[:i]) for i in range(len(ranges))]
                and sum(n for _, n in ranges) == len(video["keys"]), "the chunks do not cover the video once")
        return [tuple(video["keys"][a:a + n]) for a, n in ranges]
    kept, cut = set(chunks(before)), chunks(after)
    fresh = {c for c in cut if c not in kept}
    a, b, old = before["keys"], after["keys"], set(before["keys"])
    drawn = [k for c in fresh for i, k in enumerate(c) if not i or k != c[i - 1]]
    return dict(frames=len(b), chunks=len(cut), encoded=sum(map(len, fresh)), made=len(fresh),
                changed=sum(i >= len(a) or a[i] != k for i, k in enumerate(b)), novel=sum(k not in old for k in b),
                drawn=len(drawn), drawn_old=sum(k in old for k in drawn), distinct=len(old))


def hold(video, *, at, frames):
    """The frame before a beat shown longer. Everything after it is the same and later."""
    require(at in video["beats"] and 0 < at < len(video["keys"]), "a hold is lengthened at a beat")
    keys = video["keys"]
    return dict(video, keys=[*keys[:at], *[keys[at - 1]]*frames, *keys[at:]],
                beats=[b + frames if b >= at else b for b in video["beats"]])


def early_beat(video):
    """The first beat past a tenth of the video, so that nearly all of it moves."""
    n = len(video["keys"])
    return next((b for b in video["beats"] if n/10 < b < n), None)


def _beats(package):
    """The solved ends of the intervals that hold no others: chunks.cpp's beats_of."""
    from palladion.ir import container, schema_fb as fb
    pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir, 0)
    timing, baked = pkg.Composition().Timing(), pkg.Baked()
    require(timing.IntervalsLength() == baked.SolvedLength(), "incomplete solve")
    spans = [baked.Solved(i) for i in range(baked.SolvedLength()) if not timing.Intervals(i).ChildrenLength()]
    return sorted({f for s in spans for f in (s.Start(), s.End())})


def shown(package, frames, jobs=1):
    """What every frame shows, by its description's digest: what the chunk plan keys frames by from #735 on. A stretch to a process."""
    edges = sorted({frames*i//(4*jobs) for i in range(4*jobs + 1)})
    def stretch(at):
        out = subprocess.run([SCENE, "keys", package, "--frames", f"{at[0]}:{at[1]}"], capture_output=True, text=True, check=True).stdout
        return [line.split()[:2] for line in out.splitlines()]
    with ThreadPoolExecutor(jobs) as pool:
        rows = [r for part in pool.map(stretch, zip(edges, edges[1:])) for r in part]
    require([r[0] for r in rows] == [str(i) for i in range(frames)] and all(len(r[1]) == 64 for r in rows), "a frame has no digest")
    return [r[1] for r in rows]


def _video(shot, script, out, env):
    info, keys = suite._build(shot, script, out, env)
    return dict(keys=shown(out/"scene.pldn", len(keys)), beats=_beats(out/"scene.pldn"), fps=shot["fps"], package=info["package_hash"])


def _library(name):
    shot, = suite.catalog([name])["shots"]
    with suite.private_build(shot) as (root, script, env):
        before = _video(shot, script, root/"first", env)
        suite.edit(shot, script)
        return dict(project=shot["project"], family=shot["family"], edit=shot["edit"], before=before,
                    after=_video(shot, script, root/"edit", env))


def _example(name):
    """native_panel's revisions, four of which change the length."""
    first, second, args = native_panel.EDITS[name]
    path = suite.ROOT/"examples"/name/"scene.py"
    inputs = {str(p.relative_to(suite.ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in suite._inputs(path)}
    shot = dict(script=str(path.relative_to(suite.ROOT)), inputs=inputs, fps=30, frames=first)
    with suite.private_build(shot) as (root, script, env):
        before = _video(shot, script, root/"first", env)
        source = script.read_text()
        require(source.count(".run(build())") == 1, "changed native entry point")
        script.write_text(source.replace(".run(build())", f".run(build({args}))"))
        return dict(project="examples", family="native", edit="arguments", before=before,
                    after=_video(dict(shot, frames=second), script, root/"edit", env))


def panel():
    """Every development timeline of the library, its native cut where it has one. No A1 anchor."""
    names = [n for n in suite.SHOTS if n not in suite.NATIVE_CUTS.values()] + list(suite.NATIVE_CUTS)
    data = suite.catalog(names)
    require(not data["gaps"], "incomplete library")
    return [s["name"] for s in data["shots"] if s["split"] == "development"]


def record(jobs):
    work = [(n, _library) for n in panel()] + [(n, _example) for n in native_panel.EDITS]
    with ThreadPoolExecutor(jobs) as pool:
        return dict(zip((n for n, _ in work), pool.map(lambda w: w[1](w[0]), work), strict=True))


def pack(rows):
    """Each key as its rank among the shot's keys, since the rule compares them, and the ranges the shipped rule gave."""
    out = {}
    for name, r in rows.items():
        ids = {k: i for i, k in enumerate(sorted({*r["before"]["keys"], *r["after"]["keys"]}))}
        def version(v):
            return dict(v, keys=[ids[k] for k in v["keys"]])
        at = early_beat(r["before"])
        videos = dict(before=r["before"], after=r["after"])
        if at:
            videos["held"] = hold(r["before"], at=at, frames=HOLD)
        out[name] = dict({k: r[k] for k in ("project", "family", "edit")}, at=at,
                         **{k: dict(version(v), ranges=shipped(v)) for k, v in videos.items()})
    return out


def unpack(video):
    return dict(video, keys=[f"{k:064x}" for k in video["keys"]])


def unlike_the_rule(packed):
    """Recorded plans the shipped rule does not give for the recorded frames and beats."""
    return [(name, k) for name, r in packed.items() for k in ("before", "after", "held")
            if k in r and shipped(unpack(r[k])) != [tuple(c) for c in r[k]["ranges"]]]


def study(packed):
    def recorded_plan(video):
        return [tuple(r) for r in video["ranges"]]
    out = {}
    for name, r in packed.items():
        out[name] = dict(project=r["project"], family=r["family"])
        for change, key in (("edit", "after"), ("hold", "held")):
            if key in r:
                out[name][change] = {rule: cost(r["before"], r[key], plan)
                                     for rule, plan in (("shipped", recorded_plan), ("fixed", fixed))}
    return out


def total(rows, change, rule):
    got = [r[change][rule] for r in rows.values() if change in r]
    return dict(videos=len(got), **{k: sum(g[k] for g in got) for k in ("frames", "encoded", "changed", "novel", "drawn", "drawn_old", "distinct")})


ARCHIVE = Path(__file__).with_name("chunk-edits.json.gz")
RECORD = "6775a63fca082d88a22a75afc0fff3b4904b57aac01f7ec71112605afdcad2ba"


def recorded():
    raw = gzip.decompress(ARCHIVE.read_bytes())
    require(hashlib.sha256(raw).hexdigest() == RECORD, "not the recorded panel")
    return json.loads(raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, help="write a fresh record instead of reading the archive")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    if args.build:
        packed = pack(record(args.jobs))
        with args.build.open("xb") as f:
            f.write(gzip.compress(json.dumps(packed, separators=(",", ":")).encode(), mtime=0))
        packed = json.loads(gzip.decompress(args.build.read_bytes()))
    else:
        packed = recorded()
    rows = study(packed)
    for name, r in rows.items():
        print(name, json.dumps(r))
    for change in ("edit", "hold"):
        for rule in ("shipped", "fixed"):
            print(change, rule, json.dumps(total(rows, change, rule)))
