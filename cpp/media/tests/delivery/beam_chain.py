"""Single-guest COLD -> PATCH1 -> PATCH2, sealed before both independent references.
Use the same environment as beam_revision.py. Verify the ordered arguments
with --verify [COLD PATCH1 PATCH2 FRESH1 FRESH2] before handing them off.
Pass --crop first, both at generation and at verification, for the fixed
180x90 panel instead of the dispersed 1/128 population. --crop --clip
restricts the patch gather and sweep. Add --stream after --clip to
stream the two patches. Playback still uses exactly the crop grid.
"""
import json
import os
from pathlib import Path
import re
import resource
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

from beam_revision import (CPU, ROOT, DAEMON, IR, SCRIPT, SOURCE, SETTINGS, EXPORT,
                           build, digest, fingerprint, need)

FILES = ("COLD", "PATCH1", "PATCH2", "FRESH1", "FRESH2")
BIND = "BEAM-CHAIN.json"
# fb5f9e368:revision.counts, before either lane or second-edit code existed.
OLD = [416281, "b1e4fc72d83a71a5fd910bbdb9c80b78ccc49be9ea40982b2e5fb470f57906df"]
FIRST = [48730, "881f0eadb1cd0fa4715ba994c60529cf549b34daa2ad2a5b6655d7fe7ad33d89"]
# 43fa21563:compact.counts. Only sampling changes; the full-scene
# support (including the B update) must repeat regardless of population.
SUPPORT = {
    "support.bin": [159643, "a7cd180afc61f4b47b4bd26224ab9285d7b118bc343e7b2ef34f178d8abd3295"],
    "hop.bin": [2590, "e9e393ac04439ebd6b4d87b7a81cbc1f736e1948691af90b21fc1ee17d236a71"],
}
WINDOW = dict(frames=[200, 201], poses=8, resolution=[1920, 1080],
              absolute_xy_half_open=[[896, 1076], [344, 434]], order="x,y", sites=16200,
              raster="Hybrid64", fans="ChangesOnly", lift=[35, 105, 70])
# fba7efefe:window.counts, without preparation clipping. These files
# are not inputs to the patch sender. Require the same bytes either way.
WINDOW_PINS = {
    "COLD": [593841, "fc40a57028e7f8b3bf664d05febba1af86dbfe235c849842a868d5714fe92080"],
    "PATCH1": [913911, "2452ad07efd6b444cb21fe410bf57abe9864b9334923f0c7e70a731caf9738a5"],
    "PATCH2": [886938, "5c8bd7c76f151c1e88a1273bb4009931b03e03b439697646e5444d5d8c060f27"],
    "FRESH1": [637928, "5fc0fe5d2ff990be54916c98c03c779a253c437910f5d749317f395a5eabf2c3"],
    "FRESH2": [601578, "bd5d0a9ed6dc76c646e445a128bc2dd5c80924694d8f0b598f11c08b13dc1509"],
}
FULL_DAMAGE = {  # old, new, departures, arrivals, union tiles, union rows
    "PATCH1": (964, 960, 136, 132, 1096, 191),
    "PATCH2": (960, 961, 69, 70, 1030, 180),
}


def context(crop):
    return dict(settings=WINDOW if crop else SETTINGS,
                directory=[EXPORT.stat().st_dev, EXPORT.stat().st_ino],
                sender=digest(CPU), driver=digest(Path(__file__)),
                helper=digest(Path(__file__).with_name("beam_revision.py")), source=SOURCE)


def edges(pins, packages):
    # Exact prior state after each prefix. Never substitute FRESH1 as B.
    return [[packages[0], packages[1], pins["COLD"], pins["PATCH1"]],
            [packages[1], packages[2], pins["COLD"], pins["PATCH1"], pins["PATCH2"]]]


def ordered(paths):
    need([Path(p).absolute() for p in paths] == [(EXPORT/name).absolute() for name in FILES],
         "wrong order or export instance")


class WrongPopulation(ValueError):
    pass


def verify(paths, *, crop=False, clip=None, stream=None):
    ordered(paths)
    need((EXPORT/BIND).is_file() and not (EXPORT/BIND).is_symlink(), "missing binding")
    manifest = json.loads((EXPORT/BIND).read_bytes())
    if manifest["context"]["settings"] != (WINDOW if crop else SETTINGS):
        raise WrongPopulation("different sampling settings")
    need(manifest["context"] == context(crop), "different directory, sender or driver")
    need(manifest["support"] == SUPPORT, "different support")
    clipped = manifest["clip"]
    need(type(clipped) is bool and (crop or not clipped) and
         (clip is None or clipped is clip), "different preparation")
    streamed = manifest["stream"]
    need(type(streamed) is bool and (clipped or not streamed) and
         (stream is None or streamed is stream), "different history producer")
    pins = {name: fingerprint(EXPORT/name) for name in FILES}
    if crop:
        need(pins == WINDOW_PINS, "window wire drift")
    else:
        need(pins["COLD"] == OLD and pins["PATCH1"] == FIRST, "dispersed wire drift")
    need(pins == manifest["streams"] and
         manifest["edges"] == edges(pins, manifest["packages"]), "wrong stream or donor")
    print("CHAIN BOUND", *FILES, "manifest_sha256", digest(EXPORT/BIND),
          "manifest_B", (EXPORT/BIND).stat().st_size,
          "recheck_B", sum(p[0] for p in pins.values()), "grid", "window" if crop else "strata",
          "clip", clipped, "stream", streamed)


def main(root, *, crop=False, clip=False, stream=False):
    need(not clip or crop, "clipping requires the crop grid")
    need(not stream or clip, "streaming trial requires clipping")
    sender = [CPU, "--crop"] if crop else [CPU]
    patch_sender = sender + (["--clip"] if clip else []) + (["--stream"] if stream else [])
    for name in (*FILES, BIND):
        need(not os.path.lexists(EXPORT/name), "existing chain output "+name)
    need(digest(SCRIPT) == SOURCE, "wrong illustration")
    src = SCRIPT.read_bytes()
    script = root/"scene.py"
    rt = root/"r"
    rt.mkdir(mode=0o700)
    os.environ.update(PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(root/"cache"),
                      PALLADION_BLOB_ROOT=str(root/"blobs"), PALLADION_DAEMON=str(DAEMON),
                      PALLADION_DAEMON_IDLE_EXIT="60", PALLADION_SELF_CHECK="1", PALLADION_PLD_IR=str(IR),
                      TMPDIR=str(root), PYTHONDONTWRITEBYTECODE="1",
                      OMP_NUM_THREADS="1", MKL_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1")
    sys.path.insert(0, str(ROOT/"python"))
    from palladion.client import Client
    client = Client(daemon=DAEMON)
    need(client.socket.parent == rt, "private runtime")

    def staged(name, data):
        script.write_bytes(data)
        try:
            return build(root, script, name)
        finally:
            client.stop(wait=30)

    pins, support, proofs = {}, {}, {}

    def send(mode, version, prior=(), *, wrong=False):
        pkg, (identity, sha, keys) = version
        need(digest(pkg) == sha, "package changed")
        cmd = patch_sender if mode in FULL_DAMAGE else sender
        result = sp.run([*cmd, mode, pkg, identity, *keys, *prior], cwd=root,
                        text=True, stdout=sp.PIPE, timeout=120)
        out = result.stdout
        print(out, end="")
        if wrong:
            need(result.returncode == 3 and "REFUSED wrong predecessor" in out and
                 not os.path.lexists(Path(os.environ["PLD_CUT_EXPORT"])/mode), "incorrect A as predecessor of C accepted")
            return
        result.check_returncode()
        if crop:
            need("beamGrid window x=896:1076 y=344:434 order=x,y sites=16200" in out.splitlines(),
                 "wrong contiguous population")
            if not stream or mode not in FULL_DAMAGE:
                need(" grid=window " in out, "missing window history")
        else:
            need(" grid=strata " in out, "wrong dispersed population")
        if mode.startswith("PATCH"):
            need("beamLanes available=" in out and "resolve_peak_B=0 " in out,
                 "missing lane sender; assemble beam_lanes.h before the build")
            if crop:
                line, = [s for s in out.splitlines() if s.startswith("beamDamage ")]
                bill = dict(field.split("=") for field in line.split()[1:])
                fields = ("old_tiles", "new_tiles", "old_only", "new_only", "union_tiles", "union_rows")
                need(tuple(int(bill[k]) for k in fields) == FULL_DAMAGE[mode], "full support changed")
                need(int(bill["streamed"]) == int(stream), "wrong history producer")
                tiles, rows = (138, 46) if clip else FULL_DAMAGE[mode][-2:]
                need(int(bill["clipped"]) == int(clip) and int(bill["output_headers"]) == tiles*8 and
                     int(bill["processed_rows"]) == rows*8 and int(bill["stock_pixel_poses"]) == 259200,
                     "wrong packed coverage or sweep")
        need([int(p) for p in re.findall(r"^beamPosition=(\d+)", out, re.M)] == [200, 201] and
             "PASS "+mode in out, "incomplete handoff")
        if mode in ("PATCH1", "PATCH2", "FRESH1"):
            hashes = re.findall(r"^supportB position=(\d+) digest=([0-9a-f]{64})$", out, re.M)
            need([p for p, _ in hashes] == ["200", "201"], "missing intermediate proof")
            proofs[mode] = hashes
        pins[mode] = fingerprint(EXPORT/mode)
        if crop:
            need(pins[mode] == WINDOW_PINS[mode], "changed contiguous wire "+mode)

    a = staged("original", src)
    send("COLD", a)
    if not crop:
        need(pins["COLD"] == OLD, "cold baseline changed")
    support["support.bin"] = fingerprint(root/"support.bin")
    token = b"APPROACH_LIFT = 35"
    need(src.count(token) == 1, "ambiguous lift")
    b_src = src.replace(token, b"APPROACH_LIFT = 105")
    b = staged("first", b_src)
    send("PATCH1", b, a[1][2])
    if not crop:
        need(pins["PATCH1"] == FIRST, "first packet differs from one-shot")
    support["hop.bin"] = fingerprint(root/"hop.bin")
    need(support == SUPPORT, "grid affected full-scene support")
    c_src = src.replace(token, b"APPROACH_LIFT = 70")
    c = staged("second", c_src)
    packages = [a[1], b[1], c[1]]
    need(len({k for p in packages for k in p[2]}) == 6, "not six distinct exposure keys")
    send("PATCH2", c, b[1][2])
    need(pins["PATCH2"] != pins["PATCH1"], "repeated patch")
    need(proofs["PATCH1"] == proofs["PATCH2"], "B support changed on restore")
    need(all(fingerprint(root/name) == pin for name, pin in support.items()), "support drift")
    need(all(fingerprint(EXPORT/name) == pin for name, pin in pins.items()) and
         not any(os.path.lexists(EXPORT/name) for name in FILES[3:]), "premature reference or mutation")
    meta = dict(context=context(crop), clip=clip, stream=stream, packages=packages, streams=pins, support=support,
                edges=edges(pins, packages), intermediate=proofs["PATCH1"])
    print("CHAIN SEALED before fresh", json.dumps(meta, sort_keys=True), flush=True)

    # Wrong donor control: same immutable support, same C input, wrong
    # expected predecessor keys. No writes to the real handoff directory.
    wrong_dir = root/"negative"
    wrong_dir.mkdir()
    os.environ["PLD_CUT_EXPORT"] = str(wrong_dir)
    try:
        send("PATCH2", c, a[1][2], wrong=True)
        need(not any(wrong_dir.iterdir()), "negative published data")
    finally:
        os.environ["PLD_CUT_EXPORT"] = str(EXPORT)
    paths = [EXPORT/name for name in FILES]
    for i, j in ((1, 2), (0, 3)):
        bad = paths.copy()
        bad[i], bad[j] = bad[j], bad[i]
        try:
            ordered(bad)
        except ValueError:
            print("REFUSED wrong order", FILES[i], FILES[j])
        else:
            raise AssertionError("alias or order guard")

    for i, data in enumerate((src, b_src, c_src)):
        ref = staged("repeat-"+str(i), data)
        need(ref[1] == packages[i], "non-deterministic SDK package, SHA or keys")
        if i:
            send("FRESH"+str(i), ref)
    need(proofs["PATCH1"] == proofs["FRESH1"], "sparse support differs from fresh B metadata")
    sp.run([*patch_sender, "controls"], cwd=root, timeout=60, check=True)
    with (EXPORT/BIND).open("x") as out:
        json.dump(meta, out, sort_keys=True)
    try:
        verify(paths, crop=not crop)
    except WrongPopulation:
        print("REFUSED wrong grid")
    else:
        raise AssertionError("wrong population accepted")
    verify(paths, crop=crop, clip=clip, stream=stream)
    print("PASS chain sender wire_B", *(pins[k][0] for k in FILES),
          "support_A_and_A_to_B_B", *(p[0] for p in support.values()),
          "verification_hash_stream_support_B", 2*sum(p[0] for p in support.values()) +
          sum(pins[k][0] for k in FILES[:3]) + 2*sum(p[0] for p in pins.values()),
          "children_maxrss_KiB", resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)


if __name__ == "__main__":
    need(EXPORT.is_absolute() and EXPORT.is_dir() and not EXPORT.is_symlink() and
         EXPORT.resolve() != Path("/tmp"), "private absolute export directory")
    need(sys.platform == "linux" and len(os.sched_getaffinity(0)) == 1 and
         os.getpriority(os.PRIO_PROCESS, 0) >= 18, "one pinned CPU and nice 18 required")
    args = sys.argv[1:]
    crop = args[:1] == ["--crop"]
    if crop:
        args = args[1:]
    clip = crop and args[:1] == ["--clip"]
    if clip:
        args = args[1:]
    stream = clip and args[:1] == ["--stream"]
    if stream:
        args = args[1:]
    if args[:1] == ["--verify"]:
        verify(args[1:] or [EXPORT/name for name in FILES], crop=crop, clip=clip, stream=stream)
    else:
        need(not args, "usage: beam_chain.py [--crop [--clip [--stream]]] [--verify [ordered paths]]")
        tmp = Path(os.environ["TMPDIR"])
        need(tmp.is_absolute() and tmp.is_dir() and tmp.resolve() != Path("/tmp"), "private TMPDIR")
        need(all(tool.is_file() for tool in (CPU, DAEMON, IR)), "missing binaries")
        with TemporaryDirectory(prefix="bc-", dir=tmp.resolve()) as scratch:
            main(Path(scratch), crop=crop, clip=clip, stream=stream)
